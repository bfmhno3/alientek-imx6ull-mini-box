# 08-boot-linux：用自己的加载器启动 Linux

## 目标

从 microSD 卡把主线内核和设备树读进 DDR，按内核要求的 CPU 状态跳过去，看到内核打印。做完后你应该能说清：引导器交给内核的“约定”是什么。这是一个能启动内核的最小引导器，下一阶段用 U-Boot 时可以逐项对照。

- 硬件：开发板、USB Type-C 线、一张可以清空的 microSD 卡。没有板子也能完成 QEMU 部分。
- 资料：内核文档 [`Documentation/arch/arm/booting.rst`](https://docs.kernel.org/arch/arm/booting.html)，参考手册第 8 章（System Boot）和第 59 章（WDOG）。

**本实验只读卡，不碰 eMMC。** 但上板写卡会覆盖整张 microSD 卡。

## 动手前先想

1. 内核启动的第一条指令执行时，MMU 应该开着还是关着？为什么？
2. 你用数据缓存读进来的内核，现在在 DDR 里吗？
3. 内核怎么知道内存有多大、串口在哪里？

## 背景

### 约定

`booting.rst` 要求跳转时：

| 项目 | 要求 |
| --- | --- |
| `r0` | 0 |
| `r1` | 机器类型号（用设备树时内核不看它） |
| `r2` | 设备树在内存中的物理地址 |
| CPU 模式 | SVC，IRQ 和 FIQ 屏蔽 |
| MMU、D-cache | 关闭 |
| 设备 | 不能有还在进行的 DMA 和中断 |

zImage 放在内存起始 32 MB 以上，设备树放在 128 MB 以上。

### 卡上和内存里的布局

| 内容 | 卡上位置 | 内存地址 |
| --- | --- | --- |
| 加载器 `.imx` | 1 KiB | OCRAM |
| 设备树 | 扇区 2048（1 MiB） | `0x88000000` |
| zImage | 扇区 4096（2 MiB） | `0x82000000` |

卡上没有分区表和文件系统，位置写死在 `lib/boot.h` 里。

### 怎么知道要读多少

两种文件的大小都写在自己的头部：

- 设备树：偏移 0 是魔数 `0xd00dfeed`，偏移 4 是总长度，都是**大端**。
- zImage：偏移 `0x24` 是魔数 `0x016F2818`，偏移 `0x28`、`0x2C` 是映像的起止地址，相减得长度。

### 假内核

检查用的不是真内核，而是 `payload/` 里的一个小程序。它有和 zImage 一样的头部，被跳转后打印自己看到的 CPU 状态，并核对读进来的 1.5 MB 图案。这样 `just check` 不需要编译内核。

## 步骤

```sh
just baremetal start 08-boot-linux
```

本实验新增 `main.c` 和 `handoff.S`。其余模块默认用 `lib/`，镜像带 `ddr.cfg`；想用自己前面的代码，复制到 `work/`。

1. `main.c`：解析两个头部，读完整个文件。
2. `main.c` 的 `shut_down`：跳转前收尾。想一想有哪些东西还在运行，顺序是什么。看门狗的掉电计数器参见手册第 59 章，U-Boot 里对应 `imx_wdog_disable_powerdown`。
3. `handoff.S`：进入内核。

检查通过后换成真内核：

```sh
just baremetal kernel                    # 下载并编译主线 6.18，一次即可
just baremetal boot-linux                # 在 QEMU 里用你的加载器启动它
```

## 检查

```sh
just baremetal check 08-boot-linux
```

`just baremetal boot-linux` 应该走到 `Unable to mount root fs`：内核启动完了，只是还没有根文件系统。这就是本实验的终点。

QEMU 里用的是 NXP EVK 的设备树，上板用的是 `imx6ull-mini-min.dts`。原因：QEMU 模拟的是 i.MX6UL，没有 i.MX6ULL 特有的 AIPS-3 外设，用本板的设备树启动会在内核里触发外部中止。

检查脚本看不出这些：

- 看门狗有没有关（要过 16 秒才见分晓）。
- 缓存有没有回写：QEMU 里内存永远一致。
- 内核对时钟、引脚的要求。

## 上板

参考答案只在 QEMU 里验证过，真机启动需要你确认。

**下面的写卡命令会破坏卡上的全部数据。** `/dev/sdX` 必须是那张 microSD 卡，绝不能是电脑的硬盘；先用 `lsblk` 确认。板上的 eMMC 全程不动。

1. 编出镜像（用 `solution` 代替可以试参考答案）：

   ```sh
   just baremetal image
   ```

2. 写卡：

   ```sh
   just board sd-write labs/baremetal/08-boot-linux/work/build/boot.img /dev/sdX
   ```

3. 插卡，拨码拨到 SD 启动：`1 0 0 0 0 0 1 0`。
4. 运行 `just board console`，上电。应该先看到加载器的几行，然后是内核日志，最后停在 `Unable to mount root fs`。
5. 停在那里超过一分钟，确认板子没有自己复位。

## 提示

<details>
<summary>提示 1：打印 starting kernel 之后什么都没有</summary>

内核很早期出错时没有任何输出。用假内核的检查逐项排除：它会告诉你哪条约定没满足。仍然不行就在 QEMU 里加 `-d int,guest_errors` 看异常。

</details>

<details>
<summary>提示 2：zImage 的数据不对</summary>

扇区数要向上取整。另外，读进缓存的数据要回写到 DDR，内核关着缓存读内存。

</details>

<details>
<summary>提示 3：真板子上启动十几秒后复位</summary>

看门狗。三个都要处理。

</details>

## 想一想

写进 `docs/notes/`：

1. 内核解压代码自己又打开了缓存。那为什么还要求引导器关掉再交给它？
2. 现在内核命令行从哪来？如果要改，有几种办法？
3. U-Boot 的 `bootz` 在跳转前做了什么？对照 `arch/arm/lib/bootm.c`。
4. 加载器把时钟设成了 396 MHz。内核启动后会改它吗？看启动日志和 `cpufreq`。
5. 阶段一到此结束。写一篇从上电到内核第一行打印的完整过程，每一步注明谁做的、依据哪份文档。
