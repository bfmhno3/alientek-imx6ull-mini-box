# 03-led：LED 驱动

## 目标

为板上的红色 LED 写两个平台驱动：先用自己定义的 sysfs 属性 `on` 控制它（`led_sysfs.ko`），再把它交给内核的 LED 子系统（`led_class.ko`）。做完后你应该能说清：设备树节点怎样匹配到驱动、pinctrl 状态由谁切换、`GPIO_ACTIVE_LOW` 在哪一层起作用、子系统框架替你省掉了什么。

- 硬件：可选（板载红色 LED，接在 GPIO1_IO03，低电平点亮）。
- 资料：内核源码里的 `Documentation/driver-api/gpio/consumer.rst`、`Documentation/driver-api/pin-control.rst`、`Documentation/leds/leds-class.rst`、`Documentation/filesystems/sysfs.rst`、`Documentation/devicetree/bindings/leds/common.yaml`；i.MX6ULL 参考手册 IOMUXC 章节的 `SW_PAD_CTL_PAD_GPIO1_IO03`。

## 动手前先想

1. 板子的设备树里已经有一个 `leds` 节点。如果保留它，再加一个描述同一个引脚的节点，会发生什么？
2. LED 低电平点亮。“写 1 表示亮”这件事应该写在驱动里还是设备树里？
3. 系统挂起后 LED 应该怎样？引脚应该怎样？谁来保证？
4. 用户执行 `rmmod` 时还有进程开着 sysfs 文件，属性的回调会不会访问已经释放的内存？

## 背景

### 节点和匹配

内核为设备树里带 `compatible` 的节点创建平台设备，`of_match_table` 里有同一个字符串的驱动就会被 `probe()`。本实验的两个驱动匹配同一个节点，所以一次只装一个：后装的那个绑定不上。

属性名决定取 GPIO 时用的名字：`devm_gpiod_get(dev, "led", ...)` 读的是 `led-gpios`。GPIO 库按节点里的 `GPIO_ACTIVE_LOW` 换算，`gpiod_set_value()` 的参数是**逻辑值**：1 表示“生效”。驱动里不该出现“低电平点亮”这件事。

### pinctrl 状态

`probe()` 之前，驱动核心已经选好了 `default` 状态。`sleep` 状态则要驱动自己在挂起回调里用 `pinctrl_pm_select_sleep_state()` 选，恢复时再选回 `default`。

`fsl,pins` 每一项的最后一个数是 pad 配置寄存器的值：

| 位 | 名字 | 含义 |
| --- | --- | --- |
| 15:14 | PUS | 上下拉电阻的方向和阻值，`10` 是 100 kΩ 上拉 |
| 13 | PUE | 选 pull 而不是 keeper |
| 12 | PKE | 打开 pull/keeper |
| 7:6 | SPEED | 速度 |
| 5:3 | DSE | 驱动能力，`000` 关闭输出驱动 |

`sleep` 状态要做到：关掉输出驱动，引脚上拉。为什么是上拉而不是下拉？

### sysfs 属性

`DEVICE_ATTR_RW(on)` 要求有 `on_show()` 和 `on_store()`。`show` 用 `sysfs_emit()`；`store` 返回用掉的字节数或错误码。把属性组交给驱动的 `dev_groups`，核心会在 `probe()` 成功后创建文件，在 `remove()` 之前删掉它，不用自己处理失败和清理。不要在 `probe()` 里调用 `device_create_file()`。

### LED class

填一个 `struct led_classdev`，用 `devm_led_classdev_register_ext()` 注册，`struct led_init_data` 里给出节点的 `fwnode`。名字由节点的 `color` 和 `function` 拼成。`brightness_set` 可能在定时器里被调用（`timer` 触发器就是这样），不能睡眠。

### 要实现的行为

设备树：删掉 `leds` 节点；加一个 `compatible = "alientek,mini-led"` 的节点，有 `led-gpios`、`color`（红）、`function = LED_FUNCTION_INDICATOR`，以及 `default` 和 `sleep` 两个 pinctrl 状态。

两个驱动都要做到：`probe()` 之后和卸载之后 LED 是灭的；挂起时 LED 灭、引脚进入 `sleep` 状态，恢复后回到挂起前的样子。

- `led_sysfs.ko`：节点目录下的 `on`。接受 `kstrtobool()` 认识的写法，其他返回 `-EINVAL`；读出 `0` 或 `1`。
- `led_class.ko`：出现 `/sys/class/leds/red:indicator`，`max_brightness` 为 1。

## 步骤

```sh
just drivers start 03-led
```

1. 改 `work/dts/lab.dts`。
2. 补全 `work/driver/led_sysfs.c`，运行并试一试：

   ```sh
   just drivers run 03-led
   ```

   ```sh
   insmod /modules/led_sysfs.ko
   cd /sys/devices/platform/mini-led
   echo 1 >on; cat on
   grep GPIO1_IO03 /sys/kernel/debug/pinctrl/20e0000.pinctrl/pinmux-pins
   cat /sys/kernel/debug/gpio
   rmmod led_sysfs
   ```

   QEMU 里看不到灯。`devmem 0x0209c000` 读出 GPIO1 的数据寄存器，第 3 位是这个引脚。

3. 补全 `work/driver/led_class.c`：

   ```sh
   insmod /modules/led_class.ko
   cd /sys/class/leds/red:indicator
   echo 1 >brightness
   cat trigger
   echo timer >trigger; echo 100 >delay_on; echo 100 >delay_off
   echo heartbeat >trigger
   ```

4. 不用真的睡下去也能走一遍挂起回调（5 秒后自动恢复）：

   ```sh
   echo devices >/sys/power/pm_test
   echo mem >/sys/power/state
   echo none >/sys/power/pm_test
   ```

## 检查

```sh
just drivers check 03-led
```

除了功能，每个驱动实验的检查都要求：`checkpatch.pl` 和 sparse 没有意见；反复加载卸载 20 次后 kmemleak 没有发现泄漏；内核日志里没有警告。

检查脚本看不出这些：

- LED 到底亮没亮。它只看 GPIO1 的方向和数据寄存器，以及写进 pad 配置寄存器的值；QEMU 没有模拟 IOMUXC，引脚复用和上下拉的电气效果完全没有验证。
- 真正的挂起和唤醒。检查只用 `pm_test` 走到设备挂起这一步。
- 定时器触发器闪烁的频率是否准确，只要求引脚在翻转。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/03-led/work/build/` 里的。然后：

```sh
insmod /modules/led_sysfs.ko
echo 1 >/sys/devices/platform/mini-led/on
rmmod led_sysfs
insmod /modules/led_class.ko
echo heartbeat >/sys/class/leds/red:indicator/trigger
```

模块只能装进和它一起编译的内核。

## 提示

<details>
<summary>提示 1：insmod 成功但没有 on 文件</summary>

`probe()` 可能根本没被调用。看 `/sys/bus/platform/devices/` 里有没有 `mini-led`，它的 `driver` 链接指向谁；再看 `dmesg` 和 `/sys/kernel/debug/devices_deferred`。

</details>

<details>
<summary>提示 2：rmmod 之后、或者保留了原来的 leds 节点，没有任何报错</summary>

本实验的内核没有编进 `leds-gpio`，原来的 `leds` 节点没有驱动去绑定，引脚也就没人占。换回通用内核，它就会和你的驱动抢这个引脚，后来者 `probe` 报 `pin ... already requested`。所以节点还是要删，检查脚本会查。

</details>

<details>
<summary>提示 3：LED 的逻辑是反的</summary>

检查 `led-gpios` 的标志。不要在驱动里取反来“修”它。

</details>

<details>
<summary>提示 4：timer 触发器下内核报 sleeping function</summary>

`brightness_set` 里调用了会睡眠的函数。

</details>

## 想一想

写进 `docs/notes/`：

1. 在 `led_sysfs.ko` 上 `cat /sys/kernel/debug/pinctrl/20e0000.pinctrl/pinmux-pins`，这个引脚的“占用者”是谁？是哪一步占用的？
2. `led_class.ko` 没有写 `remove()`。卸载时是谁把灯灭掉的？按什么顺序释放的？
3. 你的 sysfs 属性和 LED class 的 `brightness` 相比，用户程序换到另一块板子上时哪个还能用？
4. 读 `drivers/leds/leds-gpio.c`：它怎样用一个节点支持多个 LED？它怎样决定用 `brightness_set` 还是 `brightness_set_blocking`？`default-state` 和 `retain-state-suspended` 又是怎么实现的？
