# 01-run-evk：在本板上运行 EVK 的 U-Boot

## 目标

编译主线 U-Boot 的 `mx6ull_14x14_evk_defconfig`，经 USB 下载到内存里运行，全程不写任何存储。做完后你应该能说清：从 defconfig 到 `.imx` 镜像经过了哪几步；这块板子和 NXP EVK 有多像，哪些地方不能照搬。

- 硬件：开发板、两根 USB 线（`USB_TTL` 和 `USB_OTG`）。没有板子也能完成 QEMU 部分。
- 资料：参考手册第 8 章（System Boot），U-Boot 的 [`doc/build`](https://docs.u-boot.org/en/v2026.10/build/index.html)。

**本实验不写 eMMC。** 出厂系统在那里，下面“背景”里的两处默认行为会碰到它。

## 动手前先想

1. 在 U-Boot 命令行里执行 `saveenv`，内容会写到哪里？由什么决定？
2. 本板和 EVK 的哪些硬件一样，哪些不一样？U-Boot 用错了会怎样？

## 背景

### 从 defconfig 到镜像

```text
mx6ull_14x14_evk_defconfig  →  .config
源码                        →  u-boot（ELF） →  u-boot-nodtb.bin
设备树                      →  dt.dtb
u-boot-nodtb.bin + dt.dtb   →  u-boot-dtb.bin
u-boot-dtb.bin + imximage.cfg（mkimage）  →  u-boot-dtb.imx
```

最后一步加上 IVT 和 DCD，和裸机阶段一样。对照 `labs/baremetal/lib/ddr.cfg` 与 U-Boot 的 `board/nxp/mx6ullevk/imximage.cfg`：DDR 部分的数据相同。

### 两个危险的默认值

- 环境变量存在哪个设备，由 `arch/arm/mach-imx/mx6/soc.c` 的 `mmc_get_env_dev()` 决定：从 SD 卡启动时用 mmc 0；**从 USB 启动时退回 `CONFIG_ENV_MMC_DEVICE_INDEX=1`，即 eMMC**。
- 默认的 `bootcmd` 在倒数结束后自动运行，它使用的 `mmcdev` 同样是 1，会去读 eMMC 上的东西。

所以本实验的配置片段要做两件事：环境变量不保存（`saveenv` 命令随之消失），关掉自动启动。

## 步骤

```sh
just u-boot start 01-run-evk
```

第一次运行会下载 U-Boot 源码（35 MB）到 `src/`，并编译打过补丁的 QEMU（在作者的电脑上约 6 分钟）。

1. `work/u-boot/configs/evk_safe.config`：写配置片段。构建时它接在 defconfig 后面。
2. `just u-boot build 01-run-evk`，在 `work/build/out/` 里找到上面流程图中的每个文件。
3. `work/answers.txt`：从 `work/build/u-boot.imx` 里读出各项的值。
4. `just u-boot run 01-run-evk` 在 QEMU 里启动它，`Ctrl-a x` 退出。

## 检查

```sh
just u-boot check 01-run-evk
```

检查脚本看不出这些：

- DDR 能不能用：QEMU 的内存不需要初始化。
- 真 Boot ROM 的行为：QEMU 里用的是一个替身（`labs/u-boot/qemu/bootrom.c`）。
- 网络。另外 QEMU 模拟的是 i.MX6UL，启动信息里的 CPU 型号和真板不同。

## 上板

参考答案只在 QEMU 里验证过。

**不要执行任何 `mmc write`、`mmc erase` 或 `fuse prog`。** EVK 的设备树能访问 eMMC，一条命令就能毁掉出厂系统；熔丝烧了不能恢复。

1. 拨码拨到 USB 下载：`0 1 0 0 0 0 0 0`。
2. 另开一个终端运行 `just board console`。
3. 下载运行：

   ```sh
   just board usb-boot labs/u-boot/01-run-evk/work/build/u-boot.imx
   ```

4. 记录 `bdinfo`、`mmc list`、`dm tree` 的输出，和预期对照。

## 提示

<details>
<summary>提示 1：配置片段怎么写</summary>

和 `.config` 的语法一样：`CONFIG_FOO=y`，关掉写成 `# CONFIG_FOO is not set`。构建后到 `work/build/out/.config` 里确认结果。

</details>

<details>
<summary>提示 2：怎么读 IVT</summary>

`od -A d -t x4 -N 64 work/build/u-boot.imx`。字段含义见参考手册 8.7.1。

</details>

<details>
<summary>提示 3：DCD 有几次写操作</summary>

DCD 的长度字段是**大端**的。整个表有一个头，写命令有一个头，之后每次写占 8 字节。

</details>

## 想一想

写进 `docs/notes/`：

1. `build/out/u-boot` 这个 ELF 为什么不能直接加载运行？（它缺什么？）
2. EVK 的 `board_phy_config()` 往 PHY 的寄存器 31 写了一个值。本板的 PHY 是 SR8201F，这样写会发生什么？（04 会回来。）
