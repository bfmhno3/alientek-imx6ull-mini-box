# 09-trim-config：裁剪内核

## 目标

把通用的 `imx_v6_v7_defconfig` 裁成只服务本板的配置，`zImage` 缩小到一半左右，前几个实验验证过的功能一个不少。做完后你应该能说清：每一组选项为什么可以删，删掉后体积和启动时间各变化多少。

- 硬件：可选。开发板、一张 microSD 卡。
- 资料：内核 `Documentation/admin-guide/README.rst` 里的配置目标，`Documentation/kbuild/kconfig.rst`。

## 动手前先想

1. `zImage` 的大小和运行时占的内存是一回事吗？
2. 一个驱动编进了内核，但板上没有对应硬件。它花掉哪些资源？

## 背景

### defconfig

`.config` 有几千行，大部分是默认值。`make savedefconfig` 只保留和默认值不同的部分，生成的 defconfig 才适合放进版本控制和代码审查。`work/configs/imx6ull_alientek_mini_defconfig` 一开始就是共享内核的 `savedefconfig` 结果。

### 从哪下手

- 先删大块：别的 SoC、整个子系统（声音、显示、无线……）。关掉一个顶层选项，下面的全部消失。
- 再看 `scripts/bloat-o-meter`（比较两个 `vmlinux`）和 `make ... drivers/built-in.a` 的大小。
- 删完跑检查。启动不了时二分法找回来。

### 必须保留

07、08 和本实验检查的功能：串口、GPIO 按键和 LED、两个 MMC、ext4 和 vfat、FEC 和 PHY 驱动、USB 主机和 U 盘、NFS 客户端和 NFS 根。后面阶段调试要用的：`DEVMEM`、`DEBUG_FS`、`IKCONFIG_PROC`、`MAGIC_SYSRQ`、`DEBUG_INFO`。板子运行要用的：cpufreq、温度、看门狗、RTC。

`DEBUG_INFO` 让 `vmlinux` 很大，但不进 `zImage`。

## 步骤

```sh
just linux start 09-trim-config
just linux build 09-trim-config
```

1. 裁剪前先记一行基线：

   ```sh
   nix develop .#kernel -c labs/linux/09-trim-config/measure.sh labs/linux/09-trim-config/work/build
   ```

2. 改配置。菜单退出时记得保存，配方会把最小的 defconfig 写回 `work/configs/`：

   ```sh
   just linux menuconfig 09-trim-config
   ```

3. 每删一组就 `just linux build 09-trim-config`，量一次，记进 `docs/notes/` 里的表格。改得少时只需增量编译。
4. 看当前和原来差了什么：`src/linux-6.18.71/scripts/diffconfig <旧 .config> <新 .config>`。

## 检查

```sh
just linux check 09-trim-config
```

`zImage` 的上限在 [`limit`](limit) 里。检查脚本看不出这些：

- 保留清单里脚本没有用到的项：eMMC、看门狗、RTC、cpufreq、温度。
- 真实启动时间。QEMU 的时间戳只能比较同一台电脑上的两次运行。
- 删掉 `SMP` 之类的选项在真板上是否有副作用。

## 上板

参考答案只在 QEMU 里验证过。

```sh
just u-boot build 06-boot-methods
just linux card 09-trim-config
just board sd-write-disk labs/linux/09-trim-config/work/build/card.img /dev/sdX
```

分别用基线配置和裁剪后的配置启动，记录从上电到提示符的时间、`free` 和 `dmesg` 里的 `Memory:` 行。再查 `cat /sys/class/thermal/thermal_zone0/temp`、`cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq`、`hwclock`、eMMC 是否仍然出现。

## 提示

<details>
<summary>提示 1：某个选项关不掉</summary>

它被别的选项 `select` 了。menuconfig 里按 `/` 搜索，看 `Selected by`。

</details>

<details>
<summary>提示 2：启动没有任何输出</summary>

删掉了串口或者本 SoC 需要的东西。用 `earlycon` 看停在哪（见 02），和上一次能启动的 `.config` 做 `diffconfig`。

</details>

<details>
<summary>提示 3：体积还是超</summary>

看看 `IPV6`、`NETFILTER`、用不到的文件系统、`CGROUPS`、`MODULES`、别家的网卡和 PMIC 驱动。

</details>

## 想一想

写进 `docs/notes/`：

1. 把压缩方式换成 XZ，`zImage` 和启动时间怎样变化？什么情况下值得？
2. 发行版为什么不做这种裁剪？
