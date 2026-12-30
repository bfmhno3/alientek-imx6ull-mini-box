# 06-boot-methods：从 SD 卡和网络启动内核

## 目标

上电后自动从 SD 卡启动主线内核；卡上没有内核时改从 TFTP 取。做完后你应该能说清：启动策略可以放在哪些地方，各有什么代价。

- 硬件：开发板、microSD 卡、网线。没有板子也能完成 QEMU 部分。
- 资料：U-Boot 的 [`doc/develop/bootstd`](https://docs.u-boot.org/en/v2026.10/develop/bootstd/index.html)、[`doc/usage/environment.rst`](https://docs.u-boot.org/en/v2026.10/usage/environment.html)。

**本实验不写 eMMC**，环境变量存在 microSD 卡上。

## 动手前先想

1. 内核、设备树、initrd 各放在内存哪里，才不会互相覆盖？
2. 环境变量存在卡的哪里，才不会压到 U-Boot 或分区？

## 背景

### 卡上布局

| 内容 | 位置 |
| --- | --- |
| 分区表 | 0 |
| U-Boot | 1 KiB |
| 环境变量（8 KiB） | 3 MiB |
| FAT32 分区 | 4 MiB 起 |

### 内存布局

| 变量 | 地址 |
| --- | --- |
| `kernel_addr_r` | `0x82000000` |
| `fdt_addr_r` | `0x88000000` |
| `scriptaddr` | `0x88100000` |
| `pxefile_addr_r` | `0x88200000` |
| `ramdisk_addr_r` | `0x88300000` |
| `fit_addr_r`（07 用） | `0x90000000` |

U-Boot 自己在内存顶端。

### 标准启动

`bootflow scan` 按设备和“启动方法”找能启动的东西，其中一种是读 FAT 里的 `/extlinux/extlinux.conf`。网络这边，`tftpboot <地址> <服务器>:<文件>` 可以指定服务器，绕过路由器 DHCP 给出的错误地址。

## 步骤

```sh
just u-boot start 06-boot-methods
```

1. 配置片段：环境变量存到卡上，启动命令先本地后网络。
2. `imx6ull-mini.env`：各加载地址和 `boot_tftp`。
3. `card/extlinux/extlinux.conf`。
4. 换成真内核：

   ```sh
   just baremetal kernel                 # 裸机阶段做过就跳过
   just u-boot card 06-boot-methods      # build/card.img，文件也在 build/files/
   ```

## 检查

```sh
just u-boot check 06-boot-methods
```

检查用的是假内核，看不出真内核能否启动。可以在 QEMU 里手工试：

```sh
just u-boot card 06-boot-methods
just u-boot run 06-boot-methods
```

```text
=> setenv tftp_server 10.0.2.2
=> run boot_tftp
```

应该走到 `Unable to mount root fs`。限制：QEMU 一次从卡读 1 MiB 会挂住，所以真内核在 QEMU 里只能走 TFTP；真板没有这个限制。

## 上板

参考答案只在 QEMU 里验证过。**写卡会清空整张卡**，先用 `lsblk` 确认设备。

1. ```sh
   just u-boot card 06-boot-methods
   just board sd-write-disk labs/u-boot/06-boot-methods/work/build/card.img /dev/sdX
   ```

   拨码 SD 启动 `1 0 0 0 0 0 1 0`，上电应自动走到 `Unable to mount root fs`。

2. 网络启动。电脑端：

   ```sh
   sudo nixos-firewall-tool open udp 69
   just board tftp labs/u-boot/06-boot-methods/work/build/files
   ```

   板子上按任意键中断倒数（或删掉卡上的 `zImage`）：

   ```text
   => setenv tftp_server <电脑的 IP>
   => saveenv
   => run boot_tftp
   ```

   做完运行 `sudo nixos-firewall-tool reset`。这一步通过，就达到了阶段二的完成标准。

## 提示

<details>
<summary>提示 1：TFTP 一直打印 `T`</summary>

数据没到。依次排除：电脑防火墙、代理软件（例如 dae）、路由器的无线隔离。

</details>

<details>
<summary>提示 2：`bad CRC, using default environment`</summary>

第一次启动时卡上还没有环境变量，这是正常的。`saveenv` 之后应该消失。

</details>

<details>
<summary>提示 3：板级变量 `board`、`board_rev` 等从哪来</summary>

看 `ENV_VARS_UBOOT_RUNTIME_CONFIG`。

</details>

## 想一想

写进 `docs/notes/`：

1. `extlinux.conf`、`boot.scr`、`bootcmd` 三种方式，各把启动策略放在哪里？
2. 现在 `root=/dev/mmcblk0p2` 为什么一定失败？
