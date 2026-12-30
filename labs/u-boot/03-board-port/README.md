# 03-board-port：把 U-Boot 移植到本板

## 目标

写出本板自己的设备树、defconfig 和 board 目录，串口、SD 卡、LED、按键都能用。做完后你应该能说清：给一块新板子移植 U-Boot 要动哪些文件，每一处信息来自哪份原理图或手册。

- 硬件：开发板、两根 USB 线、一张 microSD 卡。没有板子也能完成 QEMU 部分。
- 资料：[底板原理图总结](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)，参考手册的 IOMUXC 章节，内核的 `gpio-leds`、`gpio-keys`、`fsl-imx-esdhc` binding。

**本实验的设备树里没有启用 eMMC**，U-Boot 读不到也写不到出厂系统。

## 动手前先想

1. U-Boot 从哪里知道内存有多大？
2. 设备树里的 `memory` 节点是给谁看的？

## 背景

### 移植涉及的文件

| 文件 | 作用 |
| --- | --- |
| `arch/arm/mach-imx/mx6/Kconfig`、`arch/arm/dts/Makefile` | 登记目标板和设备树（`bsp/u-boot/patches/0001`，读一遍） |
| `board/alientek/imx6ull-mini/Kconfig` | `SYS_BOARD`、`SYS_VENDOR`、`SYS_CONFIG_NAME` 决定去哪找代码和头文件 |
| `board/alientek/imx6ull-mini/Makefile`、`*.c` | 板级代码 |
| `board/alientek/imx6ull-mini/imximage.cfg` | DCD |
| `include/configs/alientek-imx6ull-mini.h` | 还没进 Kconfig 的常量 |
| `configs/imx6ull_alientek_mini_defconfig` | 默认配置 |
| `arch/arm/dts/imx6ull-alientek-mini.dts` | 硬件描述 |

`bsp/u-boot/` 是累积的参考答案，做之前不要看里面你要写的那几个文件。

设备树末尾包含的 `-enet.dtsi` 和 `-beeper.dtsi` 是 04 和 08 的内容，本实验的配置没有开启相应驱动，它们不起作用。

### 卡检测和 pad 配置

卡检测脚 `GPIO1_IO19` 在板上的上拉电阻 R24 **没有焊**，不开芯片内部上拉的话引脚悬空。pad 配置值 `0x17059` 逐位是：

| 位 | 字段 | 值 |
| --- | --- | --- |
| 16 | HYS | 1：施密特输入 |
| 15:14 | PUS | 01：47 kΩ 上拉 |
| 13 | PUE | 1：上下拉（而不是保持器） |
| 12 | PKE | 1：启用拉电阻/保持器 |
| 11 | ODE | 0：非开漏 |
| 7:6 | SPEED | 01 |
| 5:3 | DSE | 011：R0/3 |
| 0 | SRE | 1：快速翻转 |

## 步骤

```sh
just u-boot start 03-board-port
```

按这个顺序做，每一步都能看到结果：

1. 先只求串口出字：`memory` 节点、`&uart1`、`dram_init()`。用 `just u-boot run 03-board-port` 试。
2. 再让 SD 卡能读：`&usdhc1`、卡检测的 pad、defconfig 里的控制器驱动。
3. 最后 LED 和按键：设备树节点和 defconfig。

## 检查

```sh
just u-boot check 03-board-port
```

检查脚本看不出这些：

- pad 的驱动能力和翻转速度是否合适。
- 插拔检测是否真的工作。QEMU 里输入引脚恒为 0，所以按键显示“按下”。

## 上板

参考答案只在 QEMU 里验证过。

1. 拨码 USB 下载 `0 1 0 0 0 0 0 0`，然后：

   ```sh
   just board usb-boot labs/u-boot/03-board-port/work/build/u-boot.imx
   ```

2. 验证：`mmc list` 只有一项；插卡后 `fatls mmc 0:1`；`led user on` 点亮红灯；按住和松开 KEY0 时各执行一次 `button KEY0`。
3. DCD 里的 `MPDGCTRL0`、`MPRDDLCTL`、`MPWRDLCTL` 是在作者的板上用裸机 `05-ddr` 测的。把它们和你测到的对照；要换成自己的值，把 `imximage.cfg` 复制到 `work/u-boot/board/alientek/imx6ull-mini/` 再改。

## 提示

<details>
<summary>提示 1：完全没有输出</summary>

先看 `&uart1` 有没有 `status = "okay"`，再看引脚。

</details>

<details>
<summary>提示 2：内存大小</summary>

`arch/arm/mach-imx/cpu.c` 的 `imx_ddr_size()` 读 DDR 控制器的几何配置。

</details>

<details>
<summary>提示 3：查引脚状态</summary>

`gpio status -a` 列出被占用的引脚和占用者；`dm tree` 看哪些设备绑定了驱动。

</details>

## 想一想

写进 `docs/notes/`：

1. DCD 和 `imx_ddr_size()` 怎样配合，使 board 代码不用写死 512 MB？
2. `led-0` 的 `default-state` 在什么时候生效？如果没人 probe 这个 LED 会怎样？
