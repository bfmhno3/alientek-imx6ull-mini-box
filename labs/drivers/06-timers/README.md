# 06-timers：定时器、内核线程和延迟工作

## 目标

用软件在普通 GPIO 上做 PWM，让红色 LED 可调亮度、会“呼吸”、到点自动关掉。一个驱动里用到三种“以后再执行”的机制：hrtimer、内核线程和延迟工作。做完后你应该能说清：它们各自运行在什么上下文、能不能睡眠、怎样停下来，以及卸载模块时为什么必须先让它们全部停下。

- 硬件：可选（板载红色 LED，接在 GPIO1_IO03，低电平点亮）。看波形需要示波器或逻辑分析仪。
- 资料：内核源码里的 `Documentation/timers/hrtimers.rst`、`Documentation/core-api/workqueue.rst`、`include/linux/hrtimer.h`、`include/linux/kthread.h`。

## 动手前先想

1. 要在 1 ms 的周期里让 LED 亮 250 µs。本内核 `HZ=100`，`msleep()` 或 `mod_timer()` 能做到吗？
2. `while (1) { 开; udelay(250); 关; udelay(750); }` 也能出波形。它的代价是什么？
3. 定时器回调里能拿互斥锁吗？能调 `msleep()` 吗？
4. `rmmod` 时定时器还排着队，会发生什么？

## 背景

### 三种机制

| 机制 | 回调运行在 | 能睡眠 | 时间精度 | 怎样停 |
| --- | --- | --- | --- | --- |
| hrtimer | 硬中断上下文（默认） | 不能 | 由硬件定时器决定 | `hrtimer_cancel()` |
| 延迟工作 | 工作队列的内核线程 | 能 | jiffy（这里是 10 ms） | `cancel_delayed_work_sync()` |
| 内核线程 | 自己的进程上下文 | 能 | 睡眠按 jiffy 或 hrtimer | `kthread_stop()` |

“取消”有两种：只把它从队列里拿掉的，和还要**等正在运行的回调结束**的。释放内存之前必须用后一种。反过来，持有回调也要拿的锁时去等它，就是死锁。

### hrtimer 做 PWM

`hrtimer_setup()` 设定回调，`hrtimer_start()` 启动。回调返回 `HRTIMER_RESTART` 前要自己把到期时间向后移：`hrtimer_add_expires_ns()` 从**上一次到期时间**算起，`hrtimer_forward_now()` 从现在算起。想一想哪一种会让周期越来越长，以及落后很多时另一种会做什么。

一个周期有两个沿，占空比是 0 或 100 时一个也没有。回调和 sysfs 同时访问 `period_us`、`duty`：单个对齐的整数用 `READ_ONCE()`、`WRITE_ONCE()`；一个周期里要用两次的值，先读到局部变量里。

### 内核线程

`kthread_run()` 创建并启动。线程函数循环检查 `kthread_should_stop()`；`kthread_stop()` 置位、唤醒线程并等它返回。`msleep()` 被唤醒后发现时间没到会接着睡，`schedule_timeout_idle()` 则直接返回。

### 延迟工作

`INIT_DELAYED_WORK()`、`mod_delayed_work()`（已经在等时改到期时间）、`cancel_delayed_work()`。工作函数开始运行后，仍可能有人重新设置超时：拿到锁之后要确认自己没有过时。

### 要实现的行为

设备树：删掉 `leds` 节点；加一个 `compatible = "alientek,mini-breathe"` 的节点，带 `led-gpios` 和 pinctrl 状态。

驱动 `breathe.ko`，属性在 `/sys/devices/platform/mini-breathe/` 下：

| 属性 | 取值 | 默认 | 含义 |
| --- | --- | --- | --- |
| `period_us` | 100 到 100000 | 1000 | PWM 周期 |
| `duty` | 0 到 100 | 50 | 一个周期里 LED 亮的百分比 |
| `breathe` | 布尔 | 0 | 为 1 时一个名叫 `breathe` 的内核线程让 `duty` 在 0 和 100 之间来回变 |
| `timeout_ms` | 毫秒，0 表示永不 | 0 | 写入后开始倒计时，再次写入则重新计时；到点后停掉线程和定时器，灭灯 |
| `cycles` | 只读 | | 已经开始过的 PWM 周期数 |

超出范围返回 `-EINVAL`。`probe()` 之后 PWM 就在运行。超时停止后，再写一次 `timeout_ms` 重新启动。卸载后 LED 是灭的，什么都不再运行。

## 步骤

```sh
just drivers start 06-timers
```

1. 改 `work/dts/lab.dts`。
2. 在 `work/driver/breathe.c` 里先做定时器、`duty`、`period_us` 和 `cycles`：

   ```sh
   just drivers run 06-timers
   ```

   ```sh
   insmod /modules/breathe.ko
   cd /sys/devices/platform/mini-breathe
   a=$(cat cycles); sleep 1; echo $(($(cat cycles) - a))
   echo 25 >duty
   grep -i breathe /proc/timer_list
   ```

3. 加上 `breathe` 和线程：

   ```sh
   echo 1 >breathe; cat duty; cat duty
   grep -x breathe /proc/[0-9]*/comm
   top -n 1 | head
   echo 0 >breathe
   ```

4. 加上 `timeout_ms`，并把 `breathe_remove()` 写完整。在呼吸、倒计时进行中直接 `rmmod breathe`，然后看 `dmesg`。

## 检查

```sh
just drivers check 06-timers
```

检查脚本用 QEMU 记录的 GPIO1 数据寄存器写入（带时间戳）来量占空比，量的时候把周期设成 10 ms。除了功能，每个驱动实验的检查都要求：`checkpatch.pl` 和 sparse 没有意见；反复加载卸载 20 次后 kmemleak 没有发现泄漏；内核日志里没有警告。

检查脚本看不出这些：

- 波形的抖动。占空比只看几秒内的平均值，容许 ±15 个百分点；QEMU 的时间也不是硬件的时间。
- 灯看起来是什么样：闪不闪、呼吸是否平滑。
- 你用的是不是 hrtimer、延迟工作。它只看行为。
- 竞争：停止和超时、写属性同时发生的情况没有专门压测。
- `remove()` 里漏掉取消时，不一定每次都能暴露。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/06-timers/work/build/` 里的。然后：

```sh
insmod /modules/breathe.ko
cd /sys/devices/platform/mini-breathe
echo 1 >breathe
```

有示波器的话，把周期和占空比与实测对比。模块只能装进和它一起编译的内核。

## 提示

<details>
<summary>提示 1：写了 duty，引脚没有变化</summary>

`cycles` 在涨吗？不涨说明定时器没启动，或回调返回了 `HRTIMER_NORESTART`。在涨就看回调里写的是逻辑值还是引脚电平。

</details>

<details>
<summary>提示 2：系统卡死或报 hrtimer interrupt took ... ns</summary>

回调返回 `HRTIMER_RESTART` 时到期时间还在过去，它就立刻又触发。占空比为 0 或 100 时，你有没有给出长度为 0 的一段？

</details>

<details>
<summary>提示 3：echo 0 >breathe 要很久，或者卡住</summary>

线程是否检查 `kthread_should_stop()`？它是否在等 `kthread_stop()` 调用者手里的锁？

</details>

<details>
<summary>提示 4：rmmod 之后 Oops 或者 ODEBUG: free active</summary>

有东西在内存释放后还在队列里。三样都取消了吗？顺序对吗：谁能把谁重新启动？

</details>

## 想一想

写进 `docs/notes/`：

1. 把 `period_us` 设成 100，用 `top` 看 CPU 花在中断上的时间。软件 PWM 的实际下限由什么决定？
2. 占空比线性增加时，人眼看到的亮度是线性的吗？想让呼吸看起来均匀，线程该怎么改？
3. `breathe` 为 1 时写 `duty` 会怎样？这个接口应该怎样定义才不让人意外？
4. 读 `drivers/pwm/pwm-gpio.c`：它用 `hrtimer_forward()`，新的周期和占空比什么时候生效，为什么不立即生效？它用自旋锁保护什么？占空比为 0 时定时器还在跑吗？
5. 读 `drivers/leds/trigger/ledtrig-timer.c` 和 `drivers/leds/led-core.c` 里的 `led_timer_function()`：`timer` 触发器用哪种定时器？为什么闪烁用它就够了，而 PWM 不行？
