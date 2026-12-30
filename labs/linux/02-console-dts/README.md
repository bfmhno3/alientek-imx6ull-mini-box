# 02-console-dts：让主线内核在本板上开口

## 目标

写出本板的第一份内核设备树：根节点、内存、串口和它的引脚。做完后你应该能说清：内核从哪里知道控制台在哪、内存有多大，以及 `.dtsi` 和 `.dts` 的覆盖规则。

- 硬件：可选。开发板、两根 USB 线、一张装着阶段二 U-Boot 的 microSD 卡。
- 资料：[底板原理图总结](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)、[核心板总结](../../../docs/imx6ull-core-v2.0-schematic.md)，内核的 `Documentation/devicetree/usage-model.rst`，`arch/arm/boot/dts/nxp/imx/imx6ul.dtsi`。

## 动手前先想

1. 你在阶段二写过 U-Boot 的设备树。同一块板子，内核的这一份哪些内容可以照抄，哪些含义不同？
2. 不传 `console=`，内核还能往串口打印吗？

## 背景

### 文件是怎样叠起来的

```text
imx6ull.dtsi  →  imx6ul.dtsi      SoC 里有什么：控制器、地址、时钟、中断
imx6ull-alientek-mini.dts         这块板接了什么：启用哪些控制器、哪些引脚
```

SoC 的 `.dtsi` 里，多数外设写着 `status = "disabled"`。板级文件用 `&label { ... }` 引用同一个节点：同名属性被后写的覆盖，新属性和子节点追加进去。没有 `status` 属性的节点视为启用。

### 控制台

内核决定控制台的顺序：命令行的 `console=`，否则设备树 `/chosen` 的 `stdout-path`。`serial0` 由 `aliases` 节点指到某个 UART（在 `imx6ul.dtsi` 里查是哪一个）。

在串口驱动 probe 之前的输出看不到。加内核参数 `earlycon`（不带值时也按 `stdout-path` 找），就能看到更早的日志。启动卡死、屏幕一片空白时先试它。

### 引脚

```dts
MX6UL_PAD_UART1_TX_DATA__UART1_DCE_TX	0x1b0b1
```

宏在 `imx6ul-pinfunc.h` 里展开成 5 个数：mux 寄存器偏移、pad 配置寄存器偏移、输入选择寄存器偏移、mux 模式、输入选择值。后面跟着的是 pad 配置值，逐位含义见参考手册的 IOMUXC 章节。

### U-Boot 会改你的设备树

`bootz` 在跳转前修改内存里的设备树：按实际探测结果改写 `/memory`，把 `bootargs` 写进 `/chosen`。即使你的文件里内存大小写错了，经 U-Boot 启动时也可能看不出来。本实验用 QEMU 直接加载内核，改不了你的内存节点。

## 步骤

```sh
just linux start 02-console-dts
```

1. 补全 `work/dts/imx6ull-alientek-mini.dts`。
2. `just linux run 02-console-dts`。没有任何输出时，改用 `just linux run 02-console-dts work -append 'earlycon=ec_imx6q,0x02020000'`（UART1 的地址）再试；`stdout-path` 写对以后只写 `earlycon` 就够。
3. 看编译后的结果，确认覆盖是否如你所想：

   ```sh
   nix develop .#kernel -c dtc -I dtb -O dts labs/linux/02-console-dts/work/build/imx6ull-alientek-mini.dtb | less
   ```

## 检查

```sh
just linux check 02-console-dts
```

检查脚本看不出这些：

- 引脚配对了没有、pad 值合不合适：QEMU 不模拟引脚复用，串口引脚写错也照样出字。
- 看门狗能否真的让板子掉电重启。

## 上板

参考答案只在 QEMU 里验证过。

```sh
just board tftp labs/linux/02-console-dts/work/build    # 另开终端；zImage 要拷进这个目录
cp src/build-linux/arch/arm/boot/zImage labs/linux/02-console-dts/work/build/
```

U-Boot 里（网络设置见 `labs/u-boot/04-ethernet`）：

```text
dhcp ${kernel_addr_r} zImage
tftpboot ${fdt_addr_r} imx6ull-alientek-mini.dtb
setenv bootargs console=ttymxc0,115200
bootz ${kernel_addr_r} - ${fdt_addr_r}
```

内核会停在找不到根文件系统处。记录启动日志，和 QEMU 的对照。看门狗：`setenv bootargs console=ttymxc0,115200 panic=5`，5 秒后应当看到 U-Boot 从头启动。

读实际的 pad 值：在 U-Boot 里 `md.l <IOMUXC 基址 0x020e0000 + pad 配置偏移> 1`。

## 提示

<details>
<summary>提示 1：内存节点写法</summary>

节点名带地址 `memory@80000000`，属性 `device_type = "memory"` 和 `reg = <起始 长度>`。DDR 从 `0x80000000` 开始。

</details>

<details>
<summary>提示 2：串口引脚宏叫什么</summary>

在 `imx6ul-pinfunc.h` 里搜 `__UART1_DCE_TX` 和 `__UART1_DCE_RX`，pad 名要对上原理图里接到 USB 转串口芯片的那两个。

</details>

<details>
<summary>提示 3：有输出但 compatible 不知道写什么</summary>

先写板子（`厂商,板名`），再写 SoC。内核按这个列表匹配平台代码，前面的不认识就看下一个。

</details>

## 想一想

写进 `docs/notes/`：

1. `imx6ull.dtsi` 相对 `imx6ul.dtsi` 改了什么？为什么不把它们写成两份独立文件？
2. `compatible` 里的 `alientek,imx6ull-mini` 现在没有任何代码匹配它。为什么仍然要写？
