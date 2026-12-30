# 03-initramfs：第一个用户态程序

## 目标

静态编译 BusyBox，自己列出 initramfs 里的每个文件，写 `/init`，进到一个能用的 shell。做完后你应该能说清：内核启动的最后一步做了什么，PID 1 有什么特别。

- 硬件：可选。开发板、两根 USB 线、装着阶段二 U-Boot 的 microSD 卡、网线。
- 资料：内核的 `Documentation/filesystems/ramfs-rootfs-initramfs.rst`、`usr/gen_init_cpio.c` 开头的说明，[BusyBox](https://busybox.net/)。

## 动手前先想

1. 内核只会“挂载一个根文件系统，运行一个程序”。根文件系统在内存里时，内容是谁放进去的？
2. 静态链接和动态链接的程序，运行时各需要根文件系统里有什么？

## 背景

### initramfs

`initramfs` 是一个 cpio 归档（通常再压缩）。引导程序把它放进内存，内核解包到一个内存文件系统里，然后执行 `/init`。它和老的 initrd（一个块设备镜像）不是一回事，虽然很多地方还叫 initrd。

本实验不直接打包一个目录，而是用内核自带的 `gen_init_cpio` 按清单生成：不需要 root 权限就能声明设备节点和属主。清单里 `file` 一行的来源路径相对于 `work/build/initramfs/`，那里有 `busybox` 和 `init` 两个文件。

内核自身总带一个很小的内置 initramfs（`usr/default_cpio_list`），你的归档解包在它之上。

### BusyBox

一个二进制包含几百个命令（applet），按 `argv[0]` 决定做哪一个。`busybox --install -s /bin` 为每个命令建一个符号链接。

配置片段 [`bsp/linux/configs/busybox.config`](../../../bsp/linux/configs/busybox.config) 是参考答案。编译器是带 glibc 的 `armv7l-unknown-linux-gnueabihf-`（环境变量 `USER_CROSS_COMPILE`），不是编内核用的裸机工具链。

### PID 1

内核启动的第一个进程。它退出，内核就 panic；孤儿进程归它收养。直接 `exec sh` 得到的 shell 没有控制终端，按 `Ctrl-C` 无效，看一看 `setsid` 和 `cttyhack` 做了什么。

## 步骤

```sh
just linux start 03-initramfs
```

1. `work/configs/busybox.config`、`work/initramfs/list`、`work/initramfs/init`：补上 `TODO(lab)`。
2. `just linux build 03-initramfs`。改了配置片段会重新编译 BusyBox（约一分钟）。
3. `just linux run 03-initramfs work -append console=ttymxc0,115200`，`Ctrl-a x` 退出。
4. 进 shell 后看看 `cat /proc/1/comm`、`mount`、`ls /dev`、`free`。
5. 看归档里到底有什么：

   ```sh
   zcat labs/linux/03-initramfs/work/build/initramfs.cpio.gz | nix develop .#kernel -c cpio -tv
   ```

## 检查

```sh
just linux check 03-initramfs
```

检查脚本看不出这些：

- 清单里漏了 `/dev/console`：内置的 initramfs 已经带了一个，所以照样能启动。仍然要写上，内核配置可以把内置的那份换掉。
- `Ctrl-C` 和作业控制是否正常。

## 上板

参考答案只在 QEMU 里验证过。

U-Boot 的 `bootz` 需要知道 ramdisk 的长度。裸的 cpio 它不接受（`Wrong Ramdisk Image Format`），所以构建时还用 `mkimage` 包了一层头，生成 `uInitrd`。

```sh
cp src/build-linux/arch/arm/boot/zImage labs/linux/03-initramfs/work/build/
just board tftp labs/linux/03-initramfs/work/build
```

U-Boot 里（网络设置见 `labs/u-boot/04-ethernet`）：

```text
dhcp ${kernel_addr_r} zImage
tftpboot ${fdt_addr_r} imx6ull-alientek-mini.dtb
tftpboot ${ramdisk_addr_r} uInitrd
setenv bootargs console=ttymxc0,115200
bootz ${kernel_addr_r} ${ramdisk_addr_r} ${fdt_addr_r}
```

## 提示

<details>
<summary>提示 1：`Kernel panic - not syncing: No working init found`</summary>

内核找到了 `/init` 却执行不了。常见原因：脚本的第一行指向的解释器不存在，或者 BusyBox 是动态链接的。用 `arm-none-eabi-readelf -l work/build/busybox` 看有没有 `INTERP`。

</details>

<details>
<summary>提示 2：`mount: not found`</summary>

建链接之前只有 `/bin/busybox` 和 `/bin/sh`。用 `/bin/busybox mount ...` 调用。

</details>

<details>
<summary>提示 3：`Attempted to kill init`</summary>

`/init` 运行到末尾就退出了。最后一行要用 `exec` 把自己换成 shell。

</details>

## 想一想

写进 `docs/notes/`：

1. `devtmpfs` 和手工 `mknod` 有什么区别？没有 udev 时，设备节点的权限由谁决定？
2. 发行版的 initramfs 一般不停在 shell 里。它在交出控制权之前要做哪些事？`switch_root` 为什么不能用 `chroot` 代替？
