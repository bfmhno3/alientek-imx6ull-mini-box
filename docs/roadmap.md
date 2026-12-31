# 学习路线图

目标：能独立把一块陌生的板子从上电带到完整系统，并且说得清每一步内核在做什么。

节奏按每周 10 小时估算。周数是给自己学习用的粗估，每个阶段结束后按实际情况修正。阶段 0-6 是主干，约 42 周；之后的阶段可以按兴趣调整顺序。

| 阶段 | 主题 | 周数 | 结束时手里有什么 |
| --- | --- | --- | --- |
| 0 | 认板与环境 | 1 | 串口通了，出厂 eMMC 有备份 |
| 1 | 裸机 | 8 | 自己写的加载器能启动 Linux |
| 2 | U-Boot | 5 | 主线 U-Boot 移植到本板 |
| 3 | 内核移植与根文件系统 | 6 | 主线内核 + 自己写的设备树 + 手工 BusyBox 系统 |
| 4 | 驱动 | 14 | 一组能用的主线风格驱动 |
| 5 | 调试与追踪 | 4 | 能独立定位内核崩溃和性能问题 |
| 6 | Buildroot | 4 | 一条命令生成可启动的 SD 卡镜像，发布 v1.0.0 |
| 7 | Yocto | 5 | 自己的 machine 和 layer |
| 8 | 专题：产品化、图形、实时、Rust | 17 | 见下文 |
| 9 | 给上游提交设备树 | 4 | 邮件列表上的补丁 |
| 10 | Nix 与 Liminix | 8 | 用 Nix 描述并构建整个系统 |

## 每个实验怎么做

1. 读实验的 `README.md`，先回答里面的“动手前先想”。
2. `just <阶段> start <实验>` 复制骨架，在 `work/` 里写自己的实现。
3. `just <阶段> check <实验>`，直到通过。
4. 需要板子的实验再上板验证，把现象记进笔记。
5. 卡住时先看 README 里折叠的提示，再问 AI，最后才看 `solution/`。
6. 写完 `docs/notes/` 里的笔记，然后和参考答案对比。`work/` 只留在本地，不提交。

AI 助手负责写导读、骨架、检查脚本和参考答案，并且先把参考答案验证通过；你负责复现。默认每次只准备下一个实验；你要求时可以一次准备整个阶段。

## 版本基线

| 组件 | 版本 | 说明 |
| --- | --- | --- |
| Linux | 6.18 LTS | 主线。只有实时专题用更新的版本，原因见阶段 8 |
| U-Boot | 2026.10 | 主线，从 `mx6ull_14x14_evk_defconfig` 出发 |
| Buildroot | 2026.11 | 从 `imx6ullevk_defconfig` 出发 |
| Yocto | 6.0 wrynose | BSP 用 `meta-freescale`，从 `imx6ullevk` 出发 |
| nixpkgs | nixos-26.11 | 由 `flake.lock` 锁定 |

一个阶段做到一半时不升级基线，换阶段时再考虑。NXP 的 4.1.15 vendor 树只用来对比：同一个外设，vendor 怎么写，主线为什么换了写法。

## 配件

手上有 microSD 卡、网线和 JTAG 调试器。下面这些暂时没有，借到再做对应实验，不阻塞主线：

| 配件 | 用在 |
| --- | --- |
| 逻辑分析仪或示波器 | 阶段 1 看串口波形，阶段 4 看 I2C/SPI 时序，阶段 8 测实时抖动 |
| 正点原子 RGB LCD 触摸屏 | 阶段 1 裸机点屏，阶段 4 触摸驱动，阶段 8 图形 |
| OV5640 等摄像头模块 | 阶段 4 V4L2 |
| USB-CAN 适配器 | 阶段 4 SocketCAN |
| USB-RS485 适配器 | 阶段 4 串口与 RS485 |

## 阶段 0：认板与环境

- 把 PC 接到 `USB_TTL` 口，用 `just board console` 看出厂系统启动日志，逐行标注是 Boot ROM 之后的谁打印的。
- 从日志和 `/proc`、`/sys` 确认核心板：预期 512 MB DDR3L、8 GB eMMC。和[核心板原理图](imx6ull-core-v2.0-schematic.md)对照，并核对 SoC、DDR、eMMC 的丝印。
- 用拨码开关切换启动设备，观察没有有效镜像时 Boot ROM 怎样退回 USB 下载。
- **备份出厂 eMMC**，包括两个 boot 分区，并记录校验和。没有备份之前，任何实验都不写 eMMC。

完成标准：能画出“上电 → Boot ROM → U-Boot → 内核 → init”的时间线，并在日志里指出每一段。

## 阶段 1：裸机（`labs/baremetal`）

不靠任何现成固件，理解 SoC 从复位到跑起 C 代码的全过程。这也是读懂 U-Boot 和内核早期汇编的基础。

| 实验 | 内容 |
| --- | --- |
| `01-led` | IVT、链接脚本、启动汇编、时钟门控、引脚复用、GPIO。镜像只用片内 RAM |
| `02-uart` | 时钟树、PLL、UART1 收发、最小 `printf` |
| `03-irq` | 异常向量表、各模式的栈、GIC、按键中断 |
| `04-timer` | GPT/EPIT、精确延时、系统节拍 |
| `05-ddr` | DCD、MMDC 初始化、DDR 校准、内存测试 |
| `06-mmu` | 页表、内存属性、I/D cache，测量开关前后的速度 |
| `07-sd` | USDHC 控制器，读 SD 卡扇区 |
| `08-boot-linux` | 综合：读入 zImage 和 dtb，按 ARM 启动协议跳进内核 |

选做：用 JTAG 单步调试 `01-led`；有屏幕时裸机驱动 eLCDIF。

对应的内核代码：`arch/arm/boot/compressed/head.S`、`arch/arm/kernel/head.S`、`Documentation/arch/arm/booting.rst`。

完成标准：`08-boot-linux` 让主线内核一路跑到找不到根文件系统的 panic。

## 阶段 2：U-Boot（`labs/u-boot`）

全程不写 eMMC。

| 实验 | 内容 |
| --- | --- |
| `01-run-evk` | 在本板上运行 EVK 的 U-Boot：编译 `mx6ull_14x14_evk_defconfig`，经 USB 下载到内存运行 |
| `02-boot-flow` | 跟踪 U-Boot 的启动：`start.S` → `board_init_f` → 重定位 → `board_init_r` |
| `03-board-port` | 把 U-Boot 移植到本板：设备树、defconfig、board 目录 |
| `04-ethernet` | 让 SR8201F 工作（ENET2，地址 1，复位脚 GPIO5_IO08），这是和 NXP EVK 差别最大的地方 |
| `05-spl` | 用 C 代码初始化 DDR：SPL 替换 DCD，和裸机 `05-ddr` 对照 |
| `06-boot-methods` | 从 SD 卡和网络启动内核：环境变量、extlinux、TFTP |
| `07-fit-signed` | FIT 镜像与签名校验 |
| `08-driver-model` | 写一个 DM 驱动，和内核的设备模型比较 |

完成标准：上电自动从 SD 卡启动自己的 U-Boot，能 `ping` 通主机并通过 TFTP 取内核。

## 阶段 3：内核移植与根文件系统（`labs/linux`）

内核用主线 6.18.71，每个实验都能在 QEMU 里检查。出厂 eMMC 已备份时，本阶段的设备树才启用它，实验里只读不写。

| 实验 | 内容 |
| --- | --- |
| `01-kbuild` | 加一个自己的文件进内核：Kconfig、Makefile、initcall |
| `02-console-dts` | 从零写本板设备树：内存、控制台、引脚 |
| `03-initramfs` | 静态 BusyBox、手写清单的 initramfs、`/init` |
| `04-boot-trace` | 用 GDB 跟踪：解压 → `start_kernel` → initcall → 第一个用户进程 |
| `05-gpio-mmc` | LED、按键、microSD 和 eMMC |
| `06-ethernet-usb` | ENET2 和 SR8201F，两个 USB 口 |
| `07-nfs-root` | 完整的根文件系统：BusyBox init，经 NFS 挂载 |
| `08-sd-root` | 分区、ext4 根、上电从 SD 卡启动到 shell |
| `09-trim-config` | 裁剪内核配置，记录体积和启动时间的变化 |
| `10-vendor-dts` | 对照 NXP 4.1.15 的设备树，解释差异 |

完成标准：板子用自己的 U-Boot、内核、设备树和根文件系统启动，每个文件都说得出来历。

## 阶段 4：驱动（`labs/drivers`）

每个实验都用现役 API，设备信息来自设备树，不写死寄存器地址。能在 QEMU 或 KUnit 里测的先在那里测。

| 实验 | 内容 |
| --- | --- |
| `01-char-dev` | 模块、字符设备、`file_operations`、`ioctl` |
| `02-platform` | platform 驱动、regmap、延迟 probe、device link |
| `03-led` | pinctrl 与 GPIO descriptor，先用 sysfs 属性，再用 LED 子系统 |
| `04-key-input` | threaded IRQ、去抖、input 子系统 |
| `05-concurrency` | 自旋锁、互斥锁、RCU、等待队列、`poll` |
| `06-timers` | hrtimer、kthread、延迟工作 |
| `07-pwm-beeper` | PWM 控制器与蜂鸣器 |
| `08-rtc-watchdog` | SNVS 实时时钟与看门狗 |
| `09-i2c-regmap` | I2C 温度传感器、regmap、hwmon、KUnit |
| `10-spi` | SPI EEPROM 与 nvmem |
| `11-iio-adc` | 片内 ADC 与 IIO |
| `12-mmap-dma` | `mmap`、DMA 引擎、cache 一致性 |
| `13-rs485` | serdev、Modbus RTU、RS485 |
| `14-can` | SocketCAN 与 FlexCAN |
| `15-block` | 块设备与 blk-mq |
| `16-net` | 网络设备、NAPI；读 `fec` 驱动和 PHY 框架 |
| `17-touch` | GT911 多点触摸 |
| `18-camera` | V4L2 采集设备和摄像头链路 |

缺配件的实验（I2C/SPI 模块、USB-CAN、USB-RS485、触摸屏、摄像头）在 QEMU 里用虚拟设备完成，配件到手后再上板。

完成标准：自己的驱动通过 `checkpatch.pl` 和 `sparse`，反复加载卸载不泄漏，并且能说明它和主线同类驱动的差别。

## 阶段 5：调试与追踪（`labs/debug`）

工具实验一个工具一类问题，最后六个练习只给现象。每个实验都在 QEMU 里自动检查；32 位 ARM 没有 KCSAN，`08-kcsan` 用 x86-64 的 QEMU。

| 实验 | 内容 |
| --- | --- |
| `01-printk-debugfs` | 动态打印、debugfs |
| `02-oops` | 读 oops，`decode_stacktrace.sh` 和 `faddr2line` |
| `03-ftrace` | tracepoint、`function_graph`、`hist` 触发器、`irqsoff` |
| `04-kprobes` | kprobe、kretprobe、uprobe |
| `05-perf` | `perf` 采样找热点 |
| `06-ebpf` | libbpf CO-RE，32 位内核上的注意事项 |
| `07-sanitizers` | KASAN、UBSAN、KFENCE、kmemleak、lockdep |
| `08-kcsan` | KCSAN 与内存顺序 |
| `09-kgdb` | 经串口用 kgdb |
| `10-early-boot` | `earlycon`，没有输出时用调试器（板上用 JTAG） |
| `11-hunt-postbox` | 只给现象 |
| `12-hunt-sessions` | 只给现象 |
| `13-hunt-bank` | 只给现象 |
| `14-hunt-lookup` | 只给现象 |
| `15-hunt-recorder` | 只给现象 |
| `16-hunt-request` | 只给现象 |

完成标准：不看答案定位全部植入的缺陷，并写出分析过程。

## 阶段 6：Buildroot（`bsp/buildroot`）

- 从 `imx6ullevk_defconfig` 出发，用外部树（`BR2_EXTERNAL`）承载本板配置，不改 Buildroot 源码。
- 把阶段 2、3 的补丁、设备树和 defconfig 接进来。
- 写自己的软件包，加入 rootfs overlay、用户和服务。
- 用 genimage 生成完整 SD 卡镜像，验证可重复构建。

完成标准：一条 `just` 命令从零产出镜像，写卡就能启动到登录提示符。这时发布 v1.0.0。

## 阶段 7：Yocto（`bsp/yocto`）

- 用 wrynose + `meta-freescale` 构建 `imx6ullevk`，弄懂 recipe、layer、machine、distro。
- 写自己的 layer 和 machine，复用同一批补丁与设备树。
- `devtool`、SDK、许可证清单与 SBOM。

完成标准：产出与 Buildroot 功能相同的镜像，并写一篇对比：构建时间、增量构建、镜像大小、维护成本。

## 阶段 8：专题

互相独立，可以任选顺序。

- **产品化（`labs/product`，5 周）**：只读根文件系统、A/B 分区、RAUC 签名升级、断电测试、看门狗回滚、启动时间优化。
- **图形（`labs/graphics`，5 周，需要屏幕）**：framebuffer 与 DRM/KMS 的关系，直接用 DRM dumb buffer 绘图，再到 LVGL 和 Qt。i.MX6ULL 没有 3D GPU，注意软件渲染的开销。
- **实时（`labs/rt`，3 周）**：PREEMPT_RT 原理，用 `cyclictest` 测延迟分布，示波器测 GPIO 抖动。主线从 7.1 起才支持 32 位 ARM 的 PREEMPT_RT，6.18 需要额外打 `-rt` 补丁，所以这个专题用 7.1 之后的稳定版。
- **Rust for Linux（`labs/rust`，4 周）**：ARMv7 小端已支持。先写最小模块，再用 Rust 重写阶段 4 的一个驱动，比较两边的安全保证。

## 阶段 9：给上游提交设备树

主线还没有这块板子，而 `alientek` 已经是登记过的厂商前缀，所以这是一个真实可做的贡献。可以在阶段 3 之后的任何时间开始。

- 清理设备树，让 `dt_binding_check` 和 `dtbs_check` 对本板零警告。
- 补上 `Documentation/devicetree/bindings/arm/fsl.yaml` 里的 compatible。
- 用 `b4` 准备系列补丁，用 `get_maintainer.pl` 找收件人，按评审意见发新版本。

内核对 AI 辅助有明确规定（`Documentation/process/coding-assistants.rst`）：AI 不能加 `Signed-off-by`，由提交者审查全部内容并承担责任。补丁由你自己签名、自己发送。

## 阶段 10：Nix 与 Liminix（`bsp/nix`）

前面已经亲手做过每一层，这时才看得出 Nix 替你做了什么。

1. 用 `pkgsCross` 交叉编译 U-Boot、内核和用户空间，弄懂 build、host、target 三个平台。
2. 把前面的补丁和设备树写成 derivation，让 `nix build` 产出 SD 卡镜像。
3. 用 Nix 模块系统描述这个小系统，在 QEMU 里做自动测试。
4. 学习 Liminix：它和 NixOS 一样用模块描述系统，但面向小型设备，用 s6 管理服务，用 musl 和 BusyBox 控制体积。先跑它自带的 `qemu-armv7l`，再读 `turris-omnia`，那是一台 ARMv7 真机。
5. 给本板写 Liminix 设备定义，启动到能通过以太网登录。
6. 写总结：Buildroot、Yocto、Liminix 三种方式的可重复性、缓存、体积和升级方式。

**Liminix 部分由你独立完成。** 它的仓库明确不接受 LLM 辅助的开发、修改或文档，所以 AI 助手不参与第 4、5 步的代码，也不参与任何提交给它的内容。

## 参考资料

- NXP《i.MX 6ULL Applications Processor Reference Manual》（IMX6ULLRM），裸机阶段的主要依据
- ARM《Architecture Reference Manual ARMv7-A and ARMv7-R edition》和《Cortex-A7 MPCore TRM》
- [Bootlin 培训材料](https://bootlin.com/training/)：嵌入式 Linux、内核驱动、Buildroot、Yocto
- [Linux 内核文档 6.18](https://www.kernel.org/doc/html/v6.18/)
- [U-Boot 文档 2026.10](https://docs.u-boot.org/en/v2026.10/)
- [Buildroot 手册](https://buildroot.org/downloads/manual/manual.html)
- [Linux Kernel Labs](https://linux-kernel-labs.github.io/refs/heads/master/)
- 《Mastering Embedded Linux Development》第 4 版（Packt，2025）
- [Linux Device Drivers 第 3 版](https://lwn.net/Kernel/LDD3/)：概念仍有价值，API 已过时，只用来理解原理
- 正点原子 i.MX6U 教程：查板级细节和中文讲解；其中的内核版本是 4.1.15，代码不能直接用在主线
- [nix.dev 交叉编译教程](https://nix.dev/tutorials/cross-compilation.html)
- [Liminix 手册](https://www.liminix.org/doc)
