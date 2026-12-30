# 10-vendor-dts：读懂厂商的设备树

## 目标

对照 NXP 4.1.15 内核和主线 6.18 的 EVK 设备树，说清每一处差异的原因。做完后你拿到一份厂商代码时，应该知道哪些能搬到主线、要改成什么样、哪些该丢掉。

- 硬件：可选。开发板（出厂系统仍在 eMMC 里）。
- 资料：脚本下载的两个文件 `src/linux-imx-4.1.15/imx6ull-14x14-evk.dts` 和 `imx6ull.dtsi`（只读，不提交，不复制进本仓库的代码）；主线的 `arch/arm/boot/dts/nxp/imx/imx6ul-14x14-evk.dtsi`、`imx6ul.dtsi`、`imx6ull.dtsi`。

开发板出厂系统用的就是这一系的内核。

## 动手前先想

1. 设备树据说是“描述硬件”的。同一块硬件，两份描述为什么会不一样？
2. 一个属性内核根本不认识时，会发生什么？你怎么发现？

## 背景

差异大致有四类：

| 类别 | 特征 | 处理办法 |
| --- | --- | --- |
| 改名 | 主线制定 binding 时换了属性名或节点名 | 按 `Documentation/devicetree/bindings/` 改 |
| 换单位或编码 | 同一个设置，写法不同 | 看驱动怎么换算 |
| 软件策略 | 不是硬件事实，只是厂商想要的行为 | 多半移到内核配置或命令行 |
| 厂商私有 | 主线没有对应驱动或框架 | 丢掉，或者找主线的做法 |

判断一个属性还有没有人用：在内核源码里搜它的名字，带引号搜（驱动用字符串读它）。

## 步骤

```sh
just linux start 10-vendor-dts
just linux check 10-vendor-dts     # 第一次运行会下载两个厂商文件
```

1. 回答 `work/answers.txt`。
2. 自己做一张表，放进 `docs/notes/`，至少包含下面这几项，每项写明厂商写法、主线写法、本板写法和原因：

   | 主题 | 从哪看起 |
   | --- | --- |
   | CMA 保留内存 | `reserved-memory`；主线靠 `CONFIG_CMA_SIZE_MBYTES` |
   | 看门狗复位输出 | `&wdog1`，`drivers/watchdog/imx2_wdt.c` |
   | UART 流控 | `&uart2`，`serial.yaml` |
   | GPIO 模拟 SPI | `spi4`，`spi/spi-gpio.yaml`；注意那个 `pinctrl-assert-gpios` |
   | USB PHY 校准 | `&usbphy1`，`drivers/usb/phy/phy-mxs-usb.c` |
   | eMMC / SD | `&usdhc2`，`&usdhc1` 的 `state_100mhz` |
   | 节点名和地址 | `imx6ull.dtsi` 与 `imx6ul.dtsi` 的关系 |

3. 想看编译展开后的主线树：

   ```sh
   nix develop .#kernel -c dtc -I dtb -O dts src/build-linux/arch/arm/boot/dts/nxp/imx/imx6ul-14x14-evk.dtb | less
   ```

## 检查

```sh
just linux check 10-vendor-dts
```

脚本只核对几个可以从文件里直接读出的值。它看不出你的解释对不对，而这才是本实验的内容。

## 上板

可选。出厂系统在运行时，内核把它实际用的设备树放在 `/proc/device-tree`。在出厂系统里（只读，不写 eMMC）：

```sh
dtc -I fs -O dts /proc/device-tree >/tmp/factory.dts
```

没有 `dtc` 时，把整个目录打包拷到电脑上再转换。拿它和 EVK 的文件对比，看正点原子改了什么，再和 `bsp/linux/dts/` 对照。

## 提示

<details>
<summary>提示 1：`tx-d-cal` 的两个值为什么差这么多</summary>

主线的值是百分比，驱动把它换算成寄存器字段。找到换算公式，代入 106。

</details>

<details>
<summary>提示 2：`fsl,wdog_b` 去哪了</summary>

在主线源码里搜 `ext-reset-output` 所在的驱动，读它设置的是哪一个寄存器位。

</details>

<details>
<summary>提示 3：CMA 为什么不在主线设备树里</summary>

留多少连续内存取决于要跑什么程序，不取决于电路板。

</details>

## 想一想

写进 `docs/notes/`：

1. 如果直接把厂商设备树交给主线内核启动，哪些功能会悄悄失效而不报错？
2. 本板的设备树里有没有哪一项其实是软件策略？
