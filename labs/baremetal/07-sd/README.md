# 07-sd：从 microSD 卡读数据

## 目标

驱动 USDHC1，完成卡的初始化，用轮询方式读出任意扇区。做完后你应该能说清：一张卡从上电到能读数据经历了什么。

- 硬件：开发板、USB Type-C 线、一张 microSD 卡。没有板子也能完成 QEMU 部分。
- 资料：参考手册第 58 章（uSDHC），[SD Physical Layer Simplified Specification](https://www.sdcard.org/downloads/pls/) 第 4 章（卡的状态机和命令）。

**本实验只读不写。** 驱动里故意没有写函数，也只碰 USDHC1。eMMC 在 USDHC2 上，里面是出厂系统。

## 动手前先想

1. 卡的容量、版本各不相同，主机怎么知道插进来的是哪一种？
2. 为什么识别阶段的时钟必须低于 400 kHz？
3. CPU 搬数据比卡送得慢会怎样？

## 背景

### 初始化流程

```text
CMD0 复位 -> CMD8 问电压/版本 -> ACMD41 反复问“好了吗”
          -> CMD2 读 CID -> CMD3 要地址 -> CMD7 选中
          -> ACMD6 切 4 位 -> CMD16 设块长 -> 提高时钟
```

`ACMD` 是应用命令，要先发 `CMD55`。每个命令的应答格式（R1、R2、R3……）决定 `CMD_XFR_TYP` 里的长度和校验位。

### 两种寻址

SDSC 卡的读命令参数是**字节**地址，SDHC/SDXC 是**扇区**号。ACMD41 应答的 CCS 位告诉你是哪一种。

### 时钟

根时钟是 198 MHz（PLL2 PFD2 二分频），卡时钟 = 198 MHz ÷ 预分频（`SDCLKFS`）÷ 分频（`DVS`）。识别阶段用约 387 kHz，之后 24.75 MHz。改时钟后要等 `PRES_STATE.SDSTB`。

### 读数据

CPU 轮询方式：设好块数和块长，发 CMD17（一块）或 CMD18（多块），每当 `BRR` 置位就从 `DATA_BUFF_ACC_PORT` 读 128 个字，最后等 `TC`。

## 步骤

```sh
just baremetal start 07-sd
```

本实验新增 `sd.c`（接口在 `lib/sd.h`），`main.c` 已经写好。引脚、时钟源和复位的代码已给出。其余模块默认用 `lib/`，镜像带 `ddr.cfg`；想用自己前面的代码，复制到 `work/`。

1. 写发命令的函数：等命令线空闲、清状态、写参数和命令、等完成或出错。
2. 写改卡时钟的函数。
3. `sd_init`：按上面的流程走到传输状态。空卡槽要返回 `SD_ERR_NO_CARD`，不能卡死。
4. `sd_read`：支持两种寻址、任意块数。每个等待都要有超时。

## 检查

```sh
just baremetal check 07-sd
```

脚本生成两张卡镜像（64 MB 是 SDSC，4 GB 稀疏文件是 SDHC），比较板上算出的 CRC32 和电脑算出的；再在不插卡时跑一次。

检查脚本看不出这些：

- 引脚复用和电气属性。
- 时钟频率：QEMU 不管卡时钟多快。
- 4 位总线是否真的生效，两端不一致时真卡会读出错误。

## 上板

这一步只把程序放进内存，只读卡，不写卡。参考答案只在 QEMU 里验证过，SD 时序需要你在板上确认。

1. 插入一张卡。先在电脑上算出对照值（把 `/dev/sdX` 换成这张卡，这条命令只读）：

   ```sh
   sudo dd if=/dev/sdX bs=512 skip=2048 count=128 status=none |
       gzip -c | tail -c 8 | od -A n -t x4 -N 4
   ```

2. 拨码拨到 USB 下载，一个终端运行 `just board console`。
3. 另一个终端运行：

   ```sh
   just board usb-boot labs/baremetal/07-sd/work/build/sd.imx
   ```

4. 对比 `lba 2048 count 128` 那一行的 CRC32。拔掉卡再运行一次。

## 提示

<details>
<summary>提示 1：第一个命令就超时</summary>

依次查：`CCGR6` 的门控、卡时钟是否稳定（`PRES_STATE` 位 3）、`INT_STATUS_EN` 是否打开了要看的状态位（不打开，`INT_STATUS` 永远是 0）。

`SYS_CTRL` 的低 4 位是保留位，复位值是 1，改时钟时别清掉。QEMU 也要靠位 0 才报告时钟稳定。

</details>

<details>
<summary>提示 2：读一块正常，读多块卡死</summary>

看 `BRR` 是什么时候清的。如果读完 128 个字才清，下一块可能已经到了，它的标志被你一起清掉。应该先清再读。

</details>

<details>
<summary>提示 3：SDSC 通过，SDHC 读出的数据不对（或反过来）</summary>

读命令参数的单位不同。

</details>

<details>
<summary>提示 4：出错一次之后，后面全部失败</summary>

命令或数据出错后要用 `RSTC`、`RSTD` 复位对应的状态机。

</details>

## 想一想

写进 `docs/notes/`：

1. 轮询读一块时 CPU 在做什么？用 DMA（ADMA2）要多做哪些事，缓存又要怎么处理？
2. Boot ROM 也做过这套初始化。它怎么知道从哪张卡、哪个扇区读？
3. 在 U-Boot 的 `drivers/mmc/fsl_esdhc_imx.c` 里找到和你对应的代码，它多处理了哪些情况？
4. 为什么 eMMC 的识别流程和 SD 卡不同？
