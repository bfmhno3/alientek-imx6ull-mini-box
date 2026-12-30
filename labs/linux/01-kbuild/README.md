# 01-kbuild：让内核编进一个自己的文件

## 目标

给主线内核加一个目录、一个 Kconfig 选项和一个十几行的源文件，让内核启动时打印板子的型号。做完后你应该能说清：`.config`、`Kconfig` 和 `Makefile` 三者怎样决定哪些目标文件进入 `zImage`。

- 硬件：不需要。
- 资料：内核源码里的 [`Documentation/kbuild`](https://docs.kernel.org/kbuild/index.html)，尤其是 `kconfig-language` 和 `makefiles`。

本实验用一个很小的内核（从 `allnoconfig` 起步），改一行后几秒就能重新链接。后面的实验用共享的完整内核。

## 动手前先想

1. `make menuconfig` 里勾掉一个选项，`Makefile` 里的哪一行因此失效？
2. 一个 `.c` 文件放进了源码树，但没有任何 `Makefile` 提到它。它会被编译吗？

## 背景

### 三个文件各管一件事

```text
Kconfig   声明选项、依赖关系     →  make *config 生成 .config
.config   每个选项的取值         →  include/config/auto.conf
Makefile  obj-$(CONFIG_X) += x.o →  obj-y 进 vmlinux，obj-m 成模块，obj- 被忽略
```

`obj-y += alientek/` 只表示“进这个目录看看”，目录里编什么由它自己的 `Makefile` 决定。

### 实验怎样改内核树

`src/linux-6.18.71` 保持原样。构建时在 `work/build/src/` 里做一棵符号链接树，打上 [`hook.patch`](hook.patch)（它把 `drivers/misc/alientek/` 挂进 `drivers/misc`），再把 `work/linux/` 里的文件放进去。[`mini.config`](mini.config) 和你的 `kernel.config` 一起作为 `allnoconfig` 的预设值。

### 启动时机

驱动模型还没讲，本实验只用 initcall：`device_initcall(fn)` 把 `fn` 的地址记进一张表，内核按级别依次调用。带 `__init` 的函数和带 `__initdata` 的数据集中在一段内存里，启动完就释放（启动日志里的 `Freeing unused kernel image (initmem) memory`）。

设备树的根节点在内核里是全局变量 `of_root`，读字符串属性用 `of_property_read_string()`。

## 步骤

```sh
just linux start 01-kbuild
```

1. `work/linux/drivers/misc/alientek/` 里的三个文件和 `work/kernel.config`：补上所有 `TODO(lab)`。
2. `just linux build 01-kbuild`。第一次会先编译共享内核，要几分钟。
3. `just linux run 01-kbuild`，在启动日志里找你的那一行。最后的 panic 是正常的：这个内核没有根文件系统。`Ctrl-a x` 退出。
4. 回答 `work/answers.txt` 里的问题。答案都在 `work/build/out/` 里。

想浏览菜单：

```sh
nix develop .#kernel -c make -C labs/linux/01-kbuild/work/build/out ARCH=arm CROSS_COMPILE=arm-none-eabi- menuconfig
```

在菜单里按 `/` 可以搜索符号，看它的依赖和定义位置。改动会在下次构建时被 `mini.config` 覆盖。

## 检查

```sh
just linux check 01-kbuild
```

检查脚本看不出这些：

- 帮助文本是否写清楚了。
- 你有没有理解为什么 `hello_init` 可以放在 `__init` 里。脚本只核对它在不在那段内存。

## 上板

可选，参考答案只在 QEMU 里验证过。这个内核能在真板上打印到找不到根文件系统为止：用阶段二的 U-Boot 经 TFTP 加载 `work/build/out/arch/arm/boot/zImage` 和 `work/build/imx6ull-alientek-mini.dtb`（`just board tftp <目录>`），然后：

```text
dhcp ${kernel_addr_r} zImage
tftpboot ${fdt_addr_r} imx6ull-alientek-mini.dtb
setenv bootargs console=ttymxc0,115200
bootz ${kernel_addr_r} - ${fdt_addr_r}
```

`dhcp` 和 `tftpboot` 的服务器地址见 `labs/u-boot/04-ethernet`。

## 提示

<details>
<summary>提示 1：选项在 .config 里消失了</summary>

依赖不满足时，符号根本不会写进 `.config`，`KCONFIG_ALLCONFIG` 给的值也被丢弃。用 menuconfig 的搜索看 `Depends on`。

</details>

<details>
<summary>提示 2：checkpatch 报什么</summary>

在仓库根目录运行 `src/linux-6.18.71/scripts/checkpatch.pl --no-tree -f <文件>`。新文件第一行要有 SPDX 标识；缩进用制表符。

</details>

<details>
<summary>提示 3：打印里没有 "hello: " 前缀</summary>

`pr_fmt` 要在 `#include <linux/printk.h>` 之前定义。`KBUILD_MODNAME` 由 Kbuild 按目标名给出。

</details>

## 想一想

写进 `docs/notes/`：

1. 把 `bool` 改成 `tristate`，还要改什么才能以模块形式加载？`device_initcall` 在模块里会变成什么？
2. `zImage` 比 `vmlinux` 小很多。解压代码自己在哪个目录，它和内核本体是什么关系？
