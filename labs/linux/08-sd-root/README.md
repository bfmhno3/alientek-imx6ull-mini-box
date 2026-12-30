# 08-sd-root：从 SD 卡上电启动

## 目标

做出一张能上电直接进 shell 的 SD 卡：分区、U-Boot、内核、设备树、ext4 根文件系统，全部自己生成。做完后你应该能说出卡上每一个字节区域是谁写的、谁读的。

- 硬件：开发板、一张 microSD 卡、读卡器。没有板子也能完成 QEMU 部分。
- 资料：内核 `Documentation/filesystems/ext4/`，U-Boot 的 [`doc/develop/distro.rst`](https://docs.u-boot.org/en/v2026.10/develop/distro.html)，`man sfdisk`、`man mke2fs`。

本实验和 07 一起达到路线图阶段三的完成标准。

## 动手前先想

1. Boot ROM、U-Boot、内核各自从卡的哪个位置读东西？它们靠什么知道位置？
2. 不用 root 权限，怎样做出一个文件属主全是 root 的文件系统镜像？

## 背景

### 卡的布局

| 偏移 | 内容 | 谁读 |
| --- | --- | --- |
| 0 | MBR 分区表 | U-Boot、内核 |
| 1 KiB | `u-boot.imx` | Boot ROM |
| 3 MiB | U-Boot 环境变量 | U-Boot |
| 4 MiB | 分区 1，FAT32：`zImage`、dtb、`extlinux/extlinux.conf` | U-Boot |
| 68 MiB | 分区 2，ext4：根文件系统 | 内核 |

分区表不知道 1 KiB 处有东西，所以第一个分区必须让开前 4 MiB。

### 内核怎样找到根

`root=/dev/mmcblk0p2`：`mmc0` 是 USDHC1（设备树的 `aliases`）。`rootwait` 让内核等卡被探测出来，MMC 探测是异步的。`rw` 让根以读写方式挂载。没有 initramfs 时，`/proc/mounts` 里根设备显示成 `/dev/root`。

### 属主

`mke2fs -d <目录>` 把目录内容直接写进新文件系统，不用挂载。属主取自目录里的文件，而你不是 root。`fakeroot` 拦截 `chown` 和 `stat`，只记账不改盘，同一个会话里的 `mke2fs` 看到的就是记下的属主。

### QEMU 里的 U-Boot

检查和 `run` 用的 U-Boot 是单独编译的（`labs/linux/firmware`），只多一个选项：每条读命令最多 1024 块。QEMU 在 U-Boot 一次读 1 MiB 时会卡死。上板用你自己在 `labs/u-boot/06-boot-methods` 里编译的那个。

## 步骤

```sh
just linux start 08-sd-root
```

1. `work/card/` 里的三个文件：`partitions.sfdisk`、`make-ext4.sh`、`extlinux/extlinux.conf`，补上 `TODO(lab)`。
2. `just linux run 08-sd-root`：U-Boot 倒数之后自己启动 Linux。每次构建都重新生成卡镜像。
3. 看分区和属主：

   ```sh
   nix develop .#kernel -c sfdisk -d labs/linux/08-sd-root/work/build/qemu-card.img
   ```

   进系统后 `ls -ln /`、`cat /proc/mounts`、`df -h`。

## 检查

```sh
just linux check 08-sd-root
```

检查脚本看不出这些：

- 真卡的速度和兼容性；写卡过程中断电会怎样。
- 真 Boot ROM：QEMU 里是一个替身。
- 你的 U-Boot 能否读这张卡：检查用的是另一个编译。

## 上板

参考答案只在 QEMU 里验证过。**写卡会清空整张卡**，先用 `lsblk` 确认设备。

```sh
just u-boot build 06-boot-methods
just linux card 08-sd-root
just board sd-write-disk labs/linux/08-sd-root/work/build/card.img /dev/sdX
```

拨码 SD 启动 `1 0 0 0 0 0 1 0`，上电应当不按任何键走到 shell。根分区只有约 188 MiB，卡的其余部分没有使用。

1. 记录从上电到出现提示符的时间。
2. `dmesg | grep mmcblk1` 和 `cat /sys/block/mmcblk1/force_ro`：eMMC 应当在，且为 1。
3. 用自己的话写下每个文件的来历：卡上的四样东西分别由哪条命令、哪份源码生成。这就是阶段三的完成标准。

U-Boot 的环境变量里如果存过别的启动设置（阶段二 `saveenv` 过），写整卡镜像会一并清掉。

## 提示

<details>
<summary>提示 1：`VFS: Unable to mount root fs on unknown-block(0,0)`</summary>

内核不知道根在哪，看启动日志里的 `Kernel command line`。`unknown-block(179,2)` 则是找到了设备但挂不上，看它列出的可用分区和文件系统。

</details>

<details>
<summary>提示 2：U-Boot 停在提示符</summary>

`bootflow scan -l` 列出找到了什么。`extlinux.conf` 要在 `extlinux/` 目录里；有可启动标志的分区才会被优先扫描。

</details>

<details>
<summary>提示 3：属主是 1000</summary>

`chown` 和 `mke2fs` 要在同一个 `fakeroot` 会话里，退出后记账就丢了。

</details>

## 想一想

写进 `docs/notes/`：

1. 根文件系统以只读挂载、可写部分放在内存里，需要改哪些地方？什么产品会这样做？
2. 为什么内核和设备树放在 FAT 分区，而不是让 U-Boot 从 ext4 里读？
