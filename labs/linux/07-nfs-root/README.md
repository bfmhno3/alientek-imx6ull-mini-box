# 07-nfs-root：根文件系统在开发机上

## 目标

做出一个完整的小根文件系统：BusyBox init、启动脚本、`fstab`、登录 shell，并让内核经 NFS 挂载它。做完后你应该能说清：从 `/sbin/init` 到能敲命令之间每一步由谁决定；开发驱动时为什么用 NFS 根。

- 硬件：可选。开发板、网线、装着阶段二 U-Boot 的 microSD 卡。
- 资料：内核 `Documentation/admin-guide/nfs/nfsroot.rst`，BusyBox 源码里的 `examples/inittab` 和 `init/init.c` 开头。

## 动手前先想

1. 内核要先有网络才能挂载 NFS 根。地址由谁配置？用户态起来之后再跑一次 DHCP 会发生什么？
2. initramfs 里的 `/init` 和根文件系统里的 `/sbin/init`，谁来启动、各做什么？

## 背景

### BusyBox init

读 `/etc/inittab`，格式 `<终端>::<动作>:<命令>`：

| 动作 | 含义 |
| --- | --- |
| `sysinit` | 最先运行一次，init 等它结束 |
| `respawn` | 退出后重新启动 |
| `ctrlaltdel` | 收到 Ctrl-Alt-Del |
| `shutdown` | 关机、重启前 |

命令前的 `-` 表示作为登录 shell 启动。

`CONFIG_DEVTMPFS_MOUNT=y` 时，内核挂载根文件系统后会自己把 devtmpfs 挂到 `/dev`，所以 `ttymxc0` 在 init 运行前就存在。

### NFS 根

[`bsp/linux/bootargs-nfs`](../../../bsp/linux/bootargs-nfs) 是参考答案。服务器用用户态的 [`unfsd`](https://github.com/unfs3/unfs3)：不需要内核模块和 root 权限，只支持 NFSv3，没有 portmapper，所以端口要在启动参数里写明。检查和 `run` 会自己启动它，只接受 QEMU 的连接。

### 根文件系统怎样生成

`work/build/rootfs/` = BusyBox 的安装树 + 空的挂载点 + `bsp/linux/rootfs/` + `work/rootfs/`。后者覆盖前者，所以你只需要提供自己写的文件。每次构建都重新生成，在里面的手工改动会丢。

## 步骤

```sh
just linux start 07-nfs-root
```

1. `work/rootfs/etc/inittab`、`etc/init.d/rcS`、`etc/fstab` 和 `work/bootargs-nfs`：补上 `TODO(lab)`。`rcS` 要有执行权限。
2. `just linux run 07-nfs-root`。进系统后在 `/root` 里建个文件，到开发机的 `work/build/rootfs/root/` 里找它。
3. 改一下开发机上的 `rootfs/etc/hostname`，在目标机上 `cat` 一下：不用重启就能看到。

`udhcpc` 得到地址后调用的脚本 `usr/share/udhcpc/default.script` 是给定的，读一遍。

## 检查

```sh
just linux check 07-nfs-root
```

检查脚本看不出这些：

- `force_ro` 那一段：QEMU 里没有 `mmcblk1`。
- 不从 NFS 启动时的 DHCP（下一个实验用得到）。
- `ctrlaltdel` 和 `shutdown` 两行。

## 上板

参考答案只在 QEMU 里验证过。

1. 放行端口并启动服务（另开终端，`Ctrl-C` 结束）。`nfs` 配方用当前用户提供 NFSv3，只接受局域网地址：

   ```sh
   sudo nixos-firewall-tool open tcp 2049
   just board nfs labs/linux/07-nfs-root/work/build/rootfs
   ```

2. 经 TFTP 加载内核和设备树（`zImage` 从 `src/build-linux/arch/arm/boot/` 拷到 `work/build/`，`just board tftp labs/linux/07-nfs-root/work/build`）。
3. U-Boot 里，`<主机>` 换成开发机地址，`<目录>` 换成 `rootfs` 的绝对路径：

   ```text
   dhcp ${kernel_addr_r} <主机>:zImage
   tftpboot ${fdt_addr_r} <主机>:imx6ull-alientek-mini.dtb
   setenv bootargs console=ttymxc0,115200 root=/dev/nfs rw ip=dhcp nfsroot=<主机>:<目录>,vers=3,tcp,nolock,port=2049,mountport=2049
   bootz ${kernel_addr_r} - ${fdt_addr_r}
   ```

4. 进系统后执行 `reset` 之前先 `sync`；重启用 `reboot`。

## 提示

<details>
<summary>提示 1：`VFS: Unable to mount root fs via NFS`</summary>

看它上面几行：`IP-Config` 是否拿到了地址；端口、版本、协议是否和服务器一致。`nfsrootdebug` 打印解析出的挂载参数。

</details>

<details>
<summary>提示 2：挂上了根但卡住不动</summary>

`/etc/inittab` 里没有任何 `respawn` 行时，没有人打开控制台。`rcS` 没有执行权限时 init 会打印 `can't run`。

</details>

<details>
<summary>提示 3：网络起来后系统冻住</summary>

根在网络上时，别在 `rcS` 里重新配置 `eth0`。看 `/proc/mounts` 里 `/` 的类型再决定。

</details>

## 想一想

写进 `docs/notes/`：

1. 去掉 `nolock` 需要服务器提供什么？
2. `shutdown` 那行的 `umount -a -r` 对 NFS 根做了什么？
