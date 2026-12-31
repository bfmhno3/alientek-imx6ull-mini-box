# 04-key-input：中断、去抖和 input 子系统

## 目标

为 KEY0 写一个驱动：按键中断进来，去抖，作为 input 事件交给用户程序。做完后你应该能说清：中断处理函数里为什么不能睡眠，threaded IRQ 怎样解决这个问题，触点抖动怎样过滤掉，以及没有人在读时为什么应该关掉中断。

- 硬件：可选。板上的 KEY0 接 `GPIO1_IO18`（焊盘 `UART1_CTS_B`），按下为低。
- 资料：内核源码 `Documentation/input/input-programming.rst`、`Documentation/core-api/genericirq.rst`、`Documentation/driver-api/gpio/consumer.rst`、`Documentation/timers/delay_sleep_functions.rst`、`Documentation/devicetree/bindings/input/gpio-keys.yaml`（属性名照它取）。

## 动手前先想

1. 按一下键，引脚上只有一个下降沿吗？
2. 中断处理函数里调用 `msleep(30)` 会发生什么？
3. 没有任何程序打开你的输入设备时，按键中断还需要处理吗？谁会告诉驱动“有人打开了”？

## 背景

### 从引脚到中断号

`gpiod_to_irq()` 给出这个 GPIO 的 Linux 中断号。GPIO 控制器自己是一级中断控制器：整个 bank 共用到 GIC 的中断线，`gpio-mxc` 再按引脚分发。按下和松开都要知道，所以触发方式是双边沿。

`GPIO_ACTIVE_LOW` 写在设备树里，`gpiod_get_value_cansleep()` 返回的是**逻辑值**：1 表示按下。驱动里不需要知道电平高低。

### threaded IRQ

`devm_request_threaded_irq()` 有两个处理函数：第一个在硬中断上下文里运行，不能睡眠；第二个在内核线程里运行，可以睡眠。本实验不需要第一个（传 `NULL`），这时必须加 `IRQF_ONESHOT`：线程处理完之前，这条中断线保持屏蔽。

### 去抖

机械触点闭合和断开时会弹跳几次。最简单的办法：第一个边沿唤醒线程，线程睡 `debounce-interval` 毫秒，然后读一次电平，报告它。

屏蔽期间来的边沿不会丢：GPIO 控制器照样把它记在状态寄存器里，解除屏蔽后线程再运行一次。input 核心会丢掉和上次相同的按键值，所以多运行一次没有坏处，短于去抖时间的毛刺也不产生事件。

### input 子系统

| 步骤 | 函数 |
| --- | --- |
| 分配设备 | `devm_input_allocate_device()` |
| 声明会发什么事件 | `input_set_capability()` |
| 注册 | `input_register_device()` |
| 报告 | `input_report_key()`，然后 `input_sync()` |

`input->open` 在第一个使用者打开设备时调用，`input->close` 在最后一个关闭时调用。中断用 `IRQF_NO_AUTOEN` 申请（申请后保持关闭），`open` 里 `enable_irq()`，`close` 里 `disable_irq()`。

“使用者”不一定是你的程序。`/dev/input/eventN` 背后是 `evdev` 这个 handler；内核里还有别的 handler，例如控制台的键盘处理（`drivers/tty/vt/keyboard.c`）。它会打开每一个带普通键盘键码的设备，而且一直开着。所以本实验的键码用 `BTN_0`（通用按钮），不用 `KEY_ENTER`。`cat /proc/bus/input/devices` 的 `Handlers=` 一行能看到谁接了你的设备。

### 要实现的行为

- 匹配 `compatible = "alientek,mini-key"`。GPIO 来自 `key-gpios`，键码来自 `linux,code`，去抖时间（毫秒）来自 `debounce-interval`。
- 输入设备和中断的名字都是 `mini-key`（测试程序和检查脚本按这个名字找）。
- 按下报告 1，松开报告 0，每次只报告一个事件，抖动不产生多余事件。
- 没有人打开设备时中断关闭。打开时报告一次当前状态。

## 步骤

```sh
just drivers start 04-key-input
```

1. 补全 `work/dts/lab.dts`：删掉板子原有的 `gpio-keys` 节点，描述你自己的节点（`linux,code = <BTN_0>`，`debounce-interval = <30>`）。删节点用 `/delete-node/`。
2. 补全 `work/driver/key_input.c`。
3. 运行并试一试：

   ```sh
   just drivers run 04-key-input
   ```

   ```sh
   insmod /modules/key_input.ko
   cat /proc/bus/input/devices
   grep mini-key /proc/interrupts
   key-events 60                  # programs/key-events.c
   ```

   在另一个终端按键和松开：

   ```sh
   just drivers pin 04-key-input 1 18 0
   just drivers pin 04-key-input 1 18 1
   ```

   QEMU 里的“按键”没有抖动。想看抖动的处理，只能靠检查脚本那样快速连续地改电平，或者上板。

## 检查

```sh
just drivers check 04-key-input
```

脚本从外部拉动引脚：按下和松开各得到一个事件；带十次弹跳的按下和松开各只得到一个事件；短脉冲不产生事件；没有人打开设备时中断计数不增加。为了让结果不受电脑负载影响，它把设备树里的 `debounce-interval` 临时改成 500、`linux,code` 改成 `BTN_1` 再启动，所以你的驱动必须真的读这两个属性。

检查脚本看不出这些：

- 30 毫秒对真实的 KEY0 是否够长：QEMU 里没有抖动的波形。
- 焊盘配置（上拉、迟滞）是否正确：QEMU 不模拟 IOMUXC。
- `open` 里是否报告了当前状态。
- 挂起和唤醒：本实验没有做。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/04-key-input/work/build/` 里的。然后：

```sh
insmod /modules/key_input.ko
key-events 60
grep mini-key /proc/interrupts
```

按 KEY0。把 `debounce-interval` 改成 0 再试，看看板上的按键抖不抖。

## 提示

<details>
<summary>提示 1：insmod 成功但没有输入设备</summary>

模块加载不等于 `probe` 运行了。看 `ls /sys/bus/platform/drivers/mini-key/` 和 `ls /proc/device-tree/`。`probe` 返回错误时 `dmesg` 里有 `dev_err_probe()` 打的原因。

</details>

<details>
<summary>提示 2：request_threaded_irq 返回 -EINVAL</summary>

没有主处理函数时少了 `IRQF_ONESHOT`。

</details>

<details>
<summary>提示 3：还没运行 key-events，中断计数就在涨</summary>

有别的 handler 打开了你的设备。看 `Handlers=`，再看你的键码。

</details>

<details>
<summary>提示 4：卸载模块时 Oops，或者 open 时中断号无效</summary>

`input_register_device()` 一返回，`open` 就可能被调用。想清楚申请中断和注册设备的先后；devm 资源按相反顺序释放。

</details>

## 想一想

写进 `docs/notes/`：

1. 本实验从第一个边沿起固定睡一段时间再读电平。如果触点抖动的时间比它长，会看到什么？
2. 用硬中断处理函数加 `mod_delayed_work()` 实现去抖，行为有什么不同？哪种在抖动很长时更好？
3. `disable_irq()` 为什么不能在这个中断自己的处理函数里调用？`close` 调用它时，线程正在睡眠会怎样？
4. 读主线驱动 `drivers/input/keyboard/gpio_keys.c`：它怎样去抖（`gpiod_set_debounce()`、hrtimer、delayed work 三者怎样选）？它在 `open` 和探测时做了哪些你没做的事？`gpio-keys` 节点已经能完成本实验的全部功能，什么情况下才值得自己写按键驱动？
