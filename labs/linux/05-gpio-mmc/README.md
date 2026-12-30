# 05-gpio-mmc：LED、按键、SD 卡和 eMMC

## 目标

用设备树让内核现成的驱动管起本板的红灯、KEY0、microSD 卡和 eMMC。做完后你应该能说清：一行 `compatible` 怎样让驱动找上来，`pinctrl`、GPIO、电源三类引用各解决什么问题。

- 硬件：可选。开发板、装着阶段二 U-Boot 的 microSD 卡、网线。
- 资料：[底板原理图总结](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)、[核心板总结](../../../docs/imx6ull-core-v2.0-schematic.md)，内核 `Documentation/devicetree/bindings/` 下的 `leds/leds-gpio.yaml`、`leds/common.yaml`、`input/gpio-keys.yaml`、`mmc/mmc-controller.yaml`。

**eMMC 里是出厂系统。** 本实验在设备树里启用它，上板前先确认你有一份验证过的备份。

## 动手前先想

1. 阶段二的设备树里 LED 节点已经能在 U-Boot 里用。内核读同一个节点，还会多做什么？
2. eMMC 和 SD 卡接在同一种控制器上。内核怎么知道插着的是哪一种？你能告诉它什么，省掉哪些试探？

## 背景

### 三种引用

```dts
pinctrl-0 = <&pinctrl_leds>;               /* 引脚复用和电气属性 */
gpios = <&gpio1 3 GPIO_ACTIVE_LOW>;        /* 用哪个 GPIO，什么电平有效 */
vmmc-supply = <&reg_3v3>;                  /* 谁给它供电 */
```

驱动在 probe 之前，驱动核心先应用 `pinctrl-0`；`supply` 指向还没出现的稳压器时，probe 推迟。本板没有可控的电源开关，`reg_3v3` 只是如实描述“一直有电”，少了它驱动会打印用了假稳压器的提示。

### LED 的命名

新的 binding 不用 `label`，用 `color` 和 `function`，内核拼出名字，例如 `/sys/class/leds/red:heartbeat`。`linux,default-trigger` 指定没人管它时做什么。

### MMC

| 属性 | 含义 |
| --- | --- |
| `bus-width` | 实际接了几根数据线 |
| `non-removable` | 焊死的，不用检测插拔 |
| `no-1-8-v` | 信号电压切不到 1.8 V |
| `no-sd`、`no-sdio` | 不必尝试这两类卡的初始化命令 |
| `cd-gpios` | 卡检测脚 |

`mmcblk0`、`mmcblk1` 的编号来自 `imx6ul.dtsi` 的 `aliases`，和探测顺序无关。

## 步骤

```sh
just linux start 05-gpio-mmc
```

1. 补全 `work/dts/imx6ull-alientek-mini-gpio-mmc.dtsi`。主设备树来自 `bsp/linux/dts/`，末尾包含这个文件。
2. 在 QEMU 里运行，带一张空白卡：

   ```sh
   truncate -s 64M /tmp/card.img
   just linux run 05-gpio-mmc work -drive file=/tmp/card.img,if=sd,format=raw
   ```

3. 依次看看：`ls /sys/class/leds`、`cat /sys/kernel/debug/gpio`、`cat /sys/kernel/debug/pinctrl/*/pinmux-pins | grep -v UNCLAIMED`、`dmesg | grep mmc`。

## 检查

```sh
just linux check 05-gpio-mmc
```

检查脚本看不出这些：

- eMMC 的 8 位总线和引脚：QEMU 在 USDHC2 上只能放一张 SD 卡。脚本只核对属性，再去掉 `no-sd` 证明控制器本身工作。
- pad 的驱动能力、翻转速度是否合适，插拔检测是否真的工作。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../03-initramfs/README.md) 的方法经 TFTP 启动本实验的 `zImage`、设备树和 `uInitrd`。

1. 红灯应当按心跳闪烁。按住 KEY0 时 `cat /sys/kernel/debug/gpio` 里它的电平会变。
2. 插拔 TF 卡，看 `dmesg`。
3. eMMC：**先确认出厂系统的备份存在且能读**。启动后第一件事把整个设备设成只读，再看内容：

   ```sh
   echo 1 >/sys/block/mmcblk1/force_ro
   cat /proc/partitions
   dmesg | grep mmc1          # 应当是 8 bit
   mkdir /mnt; mount -o ro,noload /dev/mmcblk1p2 /mnt
   ```

   只写 `-o ro` 不够：ext4 在只读挂载时也可能回放日志，那是在写盘。`noload` 禁止回放。不要对 `mmcblk1` 做任何写操作，`boot0`、`boot1` 也一样。

核心板上 eMMC 的 `RST` 接在 `NAND_ALE` 并带下拉。eMMC 默认不启用这个复位脚；如果识别不到 eMMC，先查这里（需要上板确认）。

## 提示

<details>
<summary>提示 1：节点写了但 /sys 里什么都没有</summary>

`cat /sys/kernel/debug/devices_deferred` 列出还在等依赖的设备和原因。常见的是引用了不存在的 pinctrl 组或 supply。

</details>

<details>
<summary>提示 2：LED 名字不对</summary>

去掉 `label`。`color` 和 `function` 的常量在 `include/dt-bindings/leds/common.h`。

</details>

<details>
<summary>提示 3：pad 值</summary>

SD 总线的时钟脚不要上拉，数据和命令脚要。对照阶段二 `03-board-port` 里那张逐位表。

</details>

## 想一想

写进 `docs/notes/`：

1. 把 `non-removable` 写到 TF 卡的节点上会有什么现象？
2. KEY0 的驱动用中断还是轮询？从 `/proc/interrupts` 里找证据。
