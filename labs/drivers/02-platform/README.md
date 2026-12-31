# 02-platform：platform 驱动、regmap 和设备之间的依赖

## 目标

写两个 platform 驱动。`epit_counter.ko` 把 SoC 里闲置的 EPIT1 当成一个自由运行的计数器，用 regmap 访问寄存器；`epit_rate.ko` 不碰硬件，通过前者的 regmap 量出计数器每毫秒走多少。做完后你应该能说清：设备树节点怎样变成设备、设备怎样找到驱动、`probe` 时依赖还没准备好该怎么办、被依赖的驱动卸载时会发生什么。

- 硬件：可选。EPIT 在芯片内部，不用接线。
- 资料：i.MX 6ULL 参考手册的 EPIT 一章；内核源码里的 `Documentation/driver-api/driver-model/platform.rst`、`Documentation/driver-api/device_link.rst`、`include/linux/regmap.h`。

## 动手前先想

1. `imx6ul.dtsi` 里已经有 `epit1` 节点。为什么没有任何驱动、连 `/sys/bus/platform/devices/` 里都看不到它？
2. 两个模块谁先 `insmod` 不由你决定。后者先来时，它的 `probe` 能做什么？
3. 第二个驱动拿着第一个驱动的指针。第一个驱动被 `rmmod`，这个指针会怎样？

## 背景

### 节点、设备、驱动

内核启动时为带 `compatible` 的节点创建 platform 设备；驱动用 `of_match_table` 声明自己认哪些 `compatible`。两边对上，内核调用 `probe`。SoC 的 `.dtsi` 只给了 EPIT 的寄存器和中断，没有 `compatible` 和时钟，这两样由本实验的 `dts/lab.dts` 补上。`lab.dts` 先包含整个板子的设备树，再修改它。

时钟号在 `include/dt-bindings/clock/imx6ul-clock.h` 里。

### EPIT

EPIT 是一个 32 位向下计数器。本实验只用到控制、状态和计数三个寄存器，位定义见 `driver/epit.h`：

- 时钟源选“高频参考时钟”（设备树里的 `per` 时钟就是它）。
- 自由运行模式（`RLD` 为 0）：数到 0 后回到 `0xffffffff` 继续。
- `ENMOD` 决定使能时计数器从装载值开始还是从上次停下的地方继续。
- 时钟源和模式先设好，最后才置 `EN`。

### devres 和 regmap

`devm_` 开头的函数把资源挂在设备上，解绑时按相反顺序自动释放。`devm_regmap_init_mmio()` 给寄存器套上一层 `regmap_read()`、`regmap_write()` 接口；regmap 也挂在设备上，所以别的驱动拿到设备就能用 `dev_get_regmap()` 找到它。

计数器停下之前不能关时钟，想清楚 `remove` 和 devres 释放哪个在先。

sysfs 属性用 `driver.dev_groups` 交给驱动核心：`probe` 成功后创建，解绑时在 `remove` 之前删除。

### 依赖

- 依赖还没好时，`probe` 返回 `-EPROBE_DEFER`，内核在别的设备绑定成功后再试。`dev_err_probe()` 会顺便把原因记到 `/sys/kernel/debug/devices_deferred`。
- 从设备树节点找到设备用 `of_find_device_by_node()`。它会增加设备的引用计数，用完要还。
- 引用计数只保证 `struct device` 还在，不保证它的驱动还绑着。`device_link_add()` 加 `DL_FLAG_AUTOREMOVE_CONSUMER` 告诉驱动核心：我依赖它，它的驱动解绑之前先解绑我。
- 检查“对方已经绑定”和建立链接之间，对方可能正在解绑。`device_lock()` 对方的设备可以挡住这件事。

两个模块之间没有函数调用，`modprobe` 因此看不出依赖，`rmmod epit_counter` 也不会因为 `epit_rate` 还在而被拒绝。

### 要实现的行为

| 模块 | 节点 | sysfs 属性 |
| --- | --- | --- |
| `epit_counter.ko` | `&epit1`，`compatible = "alientek,epit-counter"`，时钟名 `per` | `count`：计数器当前值；`rate_hz`：时钟频率 |
| `epit_rate.ko` | 根节点下的 `rate-meter`，`compatible = "alientek,epit-rate"`，`alientek,counter = <&epit1>` | `ticks_per_ms`：实测每毫秒的计数 |

`ticks_per_ms` 要实测：读两次计数器，中间等一段时间，除以**实际**过去的时间。

计数器本身：时钟源是高频参考时钟，自由运行，不开比较中断；解绑时停下（`EN` 清零）。

## 步骤

```sh
just drivers start 02-platform
```

1. 在 `work/dts/lab.dts` 里修改 `epit1`、添加 `rate-meter`。
2. 补全 `work/driver/epit_counter.c`。
3. 运行并查看：

   ```sh
   just drivers run 02-platform
   ```

   ```sh
   insmod /modules/epit_counter.ko
   cd /sys/bus/platform/devices/20d0000.epit
   cat rate_hz count count
   cat /sys/kernel/debug/clk/epit1/clk_enable_count
   ```

4. 补全 `work/driver/epit_rate.c`，这次先加载它：

   ```sh
   insmod /modules/epit_rate.ko
   cat /sys/kernel/debug/devices_deferred
   insmod /modules/epit_counter.ko
   cat /sys/bus/platform/devices/rate-meter/ticks_per_ms
   ls /sys/class/devlink/ | grep rate-meter
   rmmod epit_counter
   ls /sys/bus/platform/devices/rate-meter/
   ```

## 检查

```sh
just drivers check 02-platform
```

它按两种顺序加载模块，并检查延迟探测、设备链接、计数方向、控制寄存器（时钟源、模式、中断、使能）、解绑后计数器停止、`ticks_per_ms` 与 `rate_hz` 相差不超过 20%、时钟使能计数和卸载行为；另外还有每个驱动实验都有的项目（`checkpatch.pl`、sparse、反复加载卸载、kmemleak、内核日志）。

检查脚本看不出这些：

- 时钟门控：QEMU 不模拟它，时钟关着时寄存器照样能用。`clk_enable_count` 只说明驱动调用过使能。
- `WAITEN` 之类低功耗位是否设置：QEMU 里计数器从不因为 CPU 休眠而停。
- `device_lock()` 防的那个竞争：脚本不会在 `probe` 的同时卸载对方。
- `ticks_per_ms` 是否除以实际过去的时间：除以名义上的等待时间，误差通常也在 20% 以内。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/02-platform/work/build/` 里的。然后：

```sh
insmod /modules/epit_rate.ko
insmod /modules/epit_counter.ko
cat /sys/bus/platform/devices/20d0000.epit/rate_hz
cat /sys/bus/platform/devices/rate-meter/ticks_per_ms
```

`rate_hz` 由实际的时钟树决定，不一定和 QEMU 里一样。记下板子和 QEMU 上的值，并在 `/sys/kernel/debug/clk/clk_summary` 里找出 `epit1` 的父时钟。

## 提示

<details>
<summary>提示 1：insmod 了但 probe 没被调用</summary>

`ls /sys/bus/platform/devices/ | grep -e epit -e rate`。设备不在，是设备树的问题（`compatible`）；设备在但没有 `driver` 链接，比较 `of_match_table` 和节点的 `compatible`。

</details>

<details>
<summary>提示 2：count 不变</summary>

依次确认：时钟源字段不是 0；时钟已使能；`EN` 已置位。`devmem 0x020d0000 32` 可以直接读控制寄存器。在板子上先确认 `clk_enable_count` 不是 0 再读：访问时钟被关掉的外设可能让系统挂住。

</details>

<details>
<summary>提示 3：rate-meter 一直停在 devices_deferred 里</summary>

读那一行后面的原因。如果计数器已经绑定却仍然推迟，检查你把哪个设备传给了 `dev_get_regmap()`。

</details>

## 想一想

写进 `docs/notes/`：

1. `rmmod epit_counter` 之后再 `insmod` 它，`rate-meter` 会自己重新绑定吗？为什么？试一下，再想想 `DL_FLAG_AUTOPROBE_CONSUMER` 是做什么的、它能不能和本实验的标志一起用。
2. 去掉 `device_link_add()`，卸载 `epit_counter` 后读 `ticks_per_ms`。内核的调试选项报告了什么？（只在 QEMU 里试。）
3. 读 `drivers/mfd/syscon.c`：它也是把一段寄存器做成 regmap 给别的驱动用。使用者怎样找到它？它为什么不需要模块卸载的那一套？
4. 读 `drivers/clocksource/timer-imx-gpt.c`：GPT 和 EPIT 很像，内核用它做什么？为什么它不是一个 platform 驱动？
