# 05-spl：用 C 代码初始化 DDR

## 目标

用 SPL 替换 DCD：一个小程序在片内 RAM 里初始化 DDR，再从 SD 卡把完整的 U-Boot 读进 DDR。做完后你应该能说清：DCD 和 SPL 各适合什么，DDR 控制器的参数从颗粒数据手册的哪里来。

- 硬件：开发板、一张可以清空的 microSD 卡。没有板子也能完成 QEMU 部分。
- 资料：参考手册第 8 章和 MMDC 章节，NT5CC256M16EP-EK 数据手册，U-Boot 的 `arch/arm/mach-imx/mx6/ddr.c`。

**本实验不写 eMMC**，但上板写卡会覆盖整张 microSD 卡。

## 动手前先想

1. SPL 自己放在哪里运行？有多大空间？
2. 哪些事 SPL 能做而 DCD 不能？反过来呢？

## 背景

### 镜像布局

| 内容 | 卡上位置 |
| --- | --- |
| SPL（IVT + 代码） | 1 KiB |
| U-Boot | 69 KiB（`SPL_PAD_TO=0x11000`） |

启动时片内 RAM 只有 `0x00907000`–`0x00918000` 空闲，SPL 从 `0x00908000` 链接。

### 从颗粒参数到寄存器

`mx6_dram_cfg()` 根据颗粒参数（`struct mx6_ddr3_cfg`）和板级参数（`struct mx6_ddr_sysinfo`）算出寄存器值。结构体里时间的单位是 10 ps。

下表是 `05-ddr` 用的 DCD 和本实验 SPL 写出的值。逐个字段解释差异：

| 寄存器 | DCD | SPL |
| --- | --- | --- |
| `MDCFG0` | `0x676B52F3` | `0x676B5333` |
| `MDCFG1` | `0xB66D0B63` | `0xB66D8B63` |
| `MDMISC` | `0x00201740` | `0x00001740` |
| `MDPDC` | `0x0002552D` | `0x000255ED` |
| `MDOTC` | `0x1B333030` | `0x00333040` |

## 步骤

```sh
just u-boot start 05-spl
```

1. 配置片段：SPL 镜像不能带 DCD。
2. `spl.c` 的颗粒参数：从数据手册查。
3. `spl.c` 的校准值：填 `05-ddr` 在你板上测到的。参考答案用的是 EVK 的值。
4. `spl.c` 的 `board_init_f()`。

其余文件来自 `bsp/u-boot/`；想用自己前面的代码，复制到 `work/u-boot/`。

## 检查

```sh
just u-boot check 05-spl
```

检查脚本看不出这些：

- 参数在真 DDR 上能不能工作。
- QEMU 的内存不需要初始化，漏掉 DDR 初始化只能靠读回 MMDC 寄存器发现。

## 上板

参考答案只在 QEMU 里验证过。SPL 版只支持从 SD 卡启动。

**下面的写卡命令会清空整张卡。** 先用 `lsblk` 确认 `/dev/sdX` 是那张 microSD 卡。

```sh
just u-boot card 05-spl
just board sd-write-disk labs/u-boot/05-spl/work/build/card.img /dev/sdX
```

插卡，拨码 SD 启动 `1 0 0 0 0 0 1 0`，上电。进入命令行后跑内存测试：

```text
=> mtest 80000000 87000000
```

启动失败就断电拔卡，板子不会坏。

## 提示

<details>
<summary>提示 1：SPL 没有任何输出</summary>

在 `preloader_console_init()` 之前，外设时钟门控和串口引脚要先就绪。

</details>

<details>
<summary>提示 2：清 `.bss` 的时机</summary>

SPL 的 `.bss` 在 DDR 里，DDR 可用之前不能清，也不能用里面的变量。

</details>

<details>
<summary>提示 3：参考哪块板子</summary>

在 U-Boot 源码里找调用 `mx6ul_dram_iocfg` 的 board 目录。

</details>

## 想一想

写进 `docs/notes/`：

1. 本配置的 SPL 不能经 USB 加载，缺什么？（`SPL_USB_SDP_SUPPORT`。）
2. Boot ROM 已经初始化过 SD 卡，SPL 为什么要重来一遍？
