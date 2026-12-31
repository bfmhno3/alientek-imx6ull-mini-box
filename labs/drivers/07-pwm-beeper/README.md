# 07-pwm-beeper：PWM 控制器与蜂鸣器

## 目标

写两个驱动。`pwm_mini.ko` 把 SoC 的 PWM1 做成 PWM 框架里的一个 `pwm_chip`，别的驱动和 sysfs 都能用它；`beeper.ko` 把板上的蜂鸣器做成一个接收声音事件的输入设备。做完后你应该能说清：框架的提供者要实现什么，一个“周期是多少纳秒”的请求怎样变成两个寄存器的值，做不到时该怎么回答。

- 硬件：可选。
- 资料：参考手册的 PWM 一章，内核 `Documentation/driver-api/pwm.rst`、`include/linux/pwm.h`、`Documentation/input/event-codes.rst` 里的 `EV_SND`、[底板原理图总结](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)。

## 动手前先想

1. PWM 的计数时钟是几十 MHz，计数器只有 16 位。想要 1 秒的周期怎么办？
2. 输出正在运行时改占空比，和从关闭状态打开，驱动要做的事一样吗？
3. 蜂鸣器是低电平响。GPIO 申请到手的那一刻应当输出什么？在设备树和驱动里分别怎么表达？

## 背景

### PWM 框架

控制器驱动是提供者：`devm_pwmchip_alloc()`、填 `ops`、`devm_pwmchip_add()`。使用者（背光、风扇、`/sys/class/pwm`）只提交一个完整的状态 `struct pwm_state`：周期、高电平时间（纳秒）、极性、是否使能。

| 回调 | 要做什么 |
| --- | --- |
| `.apply` | 让硬件变成给定状态；做不到返回错误，不要改一半 |
| `.get_state` | 从寄存器读出当前状态，pwm 设备被申请时调用 |

输出关闭时，状态里的周期等字段没有意义，框架也不检查它们。

### 寄存器

| 偏移 | 寄存器 | 内容 |
| --- | --- | --- |
| `0x00` | `PWMCR` | 使能、软件复位、预分频（值为分频数减 1）、时钟源、输出极性、低功耗模式下是否继续 |
| `0x04` | `PWMSR` | FIFO 里还有几个采样值 |
| `0x0c` | `PWMSAR` | 采样值，即高电平的计数；写入 4 级 FIFO |
| `0x10` | `PWMPR` | 周期计数减 2，最大 `0xfffe` |

```text
周期 = (PWMPR + 2) * 分频数 / 时钟频率
```

分频数是 1 到 4096。取能让计数放得下的最小值，占空比的分辨率最高。时钟频率用 `clk_get_rate()` 读，不要写死：QEMU 里 `per` 时钟是 24 MHz，板上看 `/sys/kernel/debug/clk/clk_summary`。

PWM1 有两个时钟 `ipg` 和 `per`，访问寄存器和输出波形时要开着，其余时间关掉。

### 蜂鸣器

原理图上蜂鸣器由 `SNVS_TAMPER1`（GPIO5_IO01）经 PNP 三极管驱动，低电平响。这个 pad 在低功耗域，它的复用寄存器属于 `iomuxc_snvs`，不属于 `iomuxc`。

本实验按“给电平就响”的有源蜂鸣器处理，GPIO 发不出指定频率的声音，所以 `SND_TONE` 的频率只当作开或关。

用户程序往 `/dev/input/event*` 写一个 `struct input_event`，输入核心调用设备的 `->event` 回调。调用时持有自旋锁，回调里不能做可能睡眠的事，通用的做法是交给工作队列。虚拟终端的键盘处理器也会挂到带 `EV_SND` 的设备上，所以控制台响铃（`printf '\a' >/dev/tty0`）同样会让它响。

### 要实现的行为

- `pwm_mini`：匹配 `fsl,imx27-pwm`。请求的周期小于 2 个时钟周期，或超过 `4096 * 65536` 个时，返回 `-EINVAL`。关闭输出时清 `EN` 并关时钟。模块卸载时不留下开着的输出和时钟。
- `beeper`：匹配 `alientek,mini-beeper`，属性 `beeper-gpios`。输入设备名为 `mini-beeper`，支持 `SND_BELL` 和 `SND_TONE`。probe 之后不响，卸载后不响。

## 步骤

```sh
just drivers start 07-pwm-beeper
```

1. 改 `work/dts/lab.dts`：启用 `pwm1`，引脚 `GPIO1_IO08` 复用为 `PWM1_OUT`；加蜂鸣器节点。
2. 补全 `work/driver/pwm_mini.c`，再补全 `work/driver/beeper.c`。
3. 运行并试一试：

   ```sh
   just drivers run 07-pwm-beeper work -d unimp
   ```

   ```sh
   insmod /modules/pwm_mini.ko
   cd /sys/class/pwm/pwmchip0; echo 0 >export; cd pwm0
   echo 1000000 >period; echo 250000 >duty_cycle; echo 1 >enable
   insmod /modules/beeper.ko
   beep 200                       # programs/beep.c
   ```

   QEMU 没有模拟 PWM，`-d unimp` 让它把每次寄存器写入打印在终端上。自己按公式核对写进 `PWMSAR` 和 `PWMPR` 的值。GPIO 的电平可以用 `-trace imx_gpio_write` 看。

## 检查

```sh
just drivers check 07-pwm-beeper
```

脚本通过 sysfs 设置 PWM，从写入的寄存器值反算周期和占空比（其中有一个 1 µs 的周期，`PWMPR` 差一两个计数就看得出来），再检查蜂鸣器引脚的电平。

检查脚本看不出这些：

- 读回。QEMU 里 PWM 寄存器读出来总是 0，`.get_state` 写错了也不会发现。
- 波形本身：引脚上什么都没有，复用配置是否正确也无从得知。
- 运行中连续改占空比时 FIFO 写满的处理。
- 蜂鸣器节点用的电气属性是否合适，蜂鸣器会不会真的响。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/07-pwm-beeper/work/build/` 里的。然后：

```sh
insmod /modules/pwm_mini.ko
insmod /modules/beeper.ko
beep 200
```

- PWM1 的输出在原理图上是 `BLT_PWM`，接 RGB LCD 接口 J1 的第 34 脚（屏幕背光），同一个网络 `GPIO_8` 也引到排针 P4 的第 14 脚。用示波器或逻辑分析仪在 P4 上量周期和占空比；接着屏幕时改占空比会影响背光。
- 打开输出后读 `enable`、`period`，再 `echo 0 >../unexport`、`echo 0 >../export` 让 `.get_state` 重新读硬件，看读回的值是否一致。这一步 QEMU 做不了。
- `beep -t 1000 500`：听一下是不是有源蜂鸣器的行为。

## 提示

<details>
<summary>提示 1：/sys/class/pwm 是空的</summary>

`pwm1` 在 `imx6ul.dtsi` 里默认 `disabled`。看 `cat /sys/kernel/debug/devices_deferred` 和 `dmesg`。

</details>

<details>
<summary>提示 2：改 period 没有写任何寄存器</summary>

输出关闭时本来就不该写。框架记着你给的值，`enable` 时一起交给 `.apply`。

</details>

<details>
<summary>提示 3：加载 beeper 后蜂鸣器一直响</summary>

`GPIOD_OUT_LOW` 指的是逻辑“无效”。设备树里的 `GPIO_ACTIVE_LOW` 决定它对应哪个物理电平。

</details>

<details>
<summary>提示 4：出现 sleeping function called from invalid context</summary>

`->event` 在自旋锁里被调用。`gpiod_set_value_cansleep()` 放到工作函数里，`close` 里记得先取消它。

</details>

## 想一想

写进 `docs/notes/`：

1. PWM 框架约定 `.apply` 选不超过请求值的周期。`PWMPR` 的取整方向符合吗？`.get_state` 为什么要向上取整？
2. FIFO 空时写入更小的采样值，当前周期可能出现什么波形？
3. 对照 `drivers/pwm/pwm-imx27.c`：ERR051198 的规避做了什么？模块卸载时它对正在运行的输出怎么处理，和你的做法哪个更合适？
4. 对照 `drivers/input/misc/gpio-beeper.c`：它没有处理 `SND_TONE`，控制台响铃还能让它响吗？（看 `drivers/tty/vt/keyboard.c` 里的 `kd_sound_helper()`。）
