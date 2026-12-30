# 08-driver-model：写一个 DM 驱动

## 目标

给本板蜂鸣器写一个 U-Boot 驱动，`sound play` 能响。做完后你应该能说清：U-Boot 的驱动模型和 Linux 的设备模型哪里像、哪里不像。

- 硬件：开发板、microSD 卡。没有板子也能完成 QEMU 部分。
- 资料：U-Boot 的 [`doc/develop/driver-model`](https://docs.u-boot.org/en/v2026.10/develop/driver-model/index.html)，内核的 `drivers/input/misc/gpio-beeper.c`。

**本实验不写 eMMC**，上板写卡会覆盖整张 microSD 卡。

## 动手前先想

设备的绑定（bind）和探测（probe）为什么分成两步？

## 背景

本板的蜂鸣器自带振荡电路，`GPIO5_IO01` 为低电平时响，所以驱动忽略频率参数。用现成的 `UCLASS_SOUND`，实现 `start_beep` 和 `stop_beep`；设备树沿用内核的 `gpio-beeper` binding。

| U-Boot | Linux |
| --- | --- |
| `struct udevice` | `struct device` |
| uclass | 子系统（input、sound……） |
| `priv_auto` | `devm_kzalloc()` |
| `of_match` | `of_device_id` 表 |
| `struct gpio_desc`、`dm_gpio_*` | `struct gpio_desc`、`gpiod_*` |

## 步骤

```sh
just u-boot start 08-driver-model
```

1. 读 `drivers/sound/i8254_beep.c` 作样板（在 `src/u-boot-2026.10/` 里）。
2. 设备树节点和 pad。
3. `gpio_beeper.c`。注意申请 GPIO 时的方向标志和 `GPIO_ACTIVE_LOW` 配合，要让初始状态是不响。

Kconfig 和 Makefile 的接入在 `bsp/u-boot/patches/0002`，读一遍。其余文件来自 `bsp/u-boot/`。

## 检查

```sh
just u-boot check 08-driver-model
```

检查只看引脚电平和设备状态，听不到真蜂鸣器的声音。

## 上板

参考答案只在 QEMU 里验证过。**写卡会清空整张卡。**

```sh
just u-boot card 08-driver-model
just board sd-write-disk labs/u-boot/08-driver-model/work/build/card.img /dev/sdX
```

SD 启动后按任意键停在命令行：

```text
=> sound init
=> sound play 200
```

## 提示

<details>
<summary>提示 1：`dm tree` 里没有设备</summary>

compatible 字符串对不上，或者节点没进设备树。

</details>

<details>
<summary>提示 2：`sound init` 失败</summary>

检查 `gpios` 属性名和 `gpio_request_by_name()` 的返回值。

</details>

## 想一想

写进 `docs/notes/`：

1. U-Boot 为什么惰性 probe？
2. U-Boot 里没有中断和并发，这对驱动的写法有什么影响？
3. 阶段二到此结束。写一篇从上电到内核第一行打印的过程，和裸机阶段那篇对照。
