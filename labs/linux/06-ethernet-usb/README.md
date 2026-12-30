# 06-ethernet-usb：网络和 USB

## 目标

在设备树里接上 ENET2、它的 PHY 和两个 USB 控制器，让内核拿到 IP 地址、读出 U 盘。做完后你应该能说清：MAC 和 PHY 分别由哪个驱动管，内核怎样找到 PHY；一个 USB 口怎样决定自己是主机还是设备。

- 硬件：可选。开发板、装着阶段二 U-Boot 的 microSD 卡、网线、U 盘。
- 资料：[底板原理图总结](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)，SR8201F 数据手册（`just refs`），binding `net/ethernet-phy.yaml`、`net/fsl,fec.yaml`、`usb/ci-hdrc-usb2.yaml`，阶段二的 [04-ethernet](../../u-boot/04-ethernet/README.md)。

## 动手前先想

1. PHY 在复位状态时，内核扫描 MDIO 总线能读到它的 ID 吗？先后顺序怎么保证？
2. 本板的网口没有存 MAC 地址的地方，熔丝里也没烧。内核会用什么地址？

## 背景

### 网络

```text
&fec2 (MAC)  --phy-handle-->  mdio/ethernet-phy@1 (PHY)
```

`fec` 驱动注册 MDIO 总线，总线上的子节点成为 PHY 设备，按 PHY ID 匹配驱动。SR8201F 的 ID 是 `0x001cc816`，由 `realtek` 驱动认领；`imx_v6_v7_defconfig` 没打开它，[`bsp/linux/configs/kernel.config`](../../../bsp/linux/configs/kernel.config) 里补上了。没有专用驱动时内核用 `Generic PHY`，能通但不会设置这颗芯片的特有寄存器。

节点里没有写明 PHY ID 时，内核先经 MDIO 读 ID、注册设备，之后才拿到 `reset-gpios`（`drivers/net/mdio/fwnode_mdio.c`）。也就是说扫描时内核还管不到复位脚。本板复位脚有 10 kΩ 上拉，上电后 PHY 处于工作状态，扫描能成功；复位脚默认拉低的板子要在 `compatible` 里直接写 `ethernet-phy-idXXXX.XXXX`。

50 MHz 参考时钟由 SoC 输出。方向位在 `IOMUXC_GPR1`，由内核的时钟驱动设置；时钟脚的 pad 要打开 SION，让 MAC 读得回自己发出的时钟。

启动参数 `ip=:::::eth0:dhcp` 让内核自己配地址，格式见 `Documentation/admin-guide/nfs/nfsroot.rst`，下一个实验用它。

### USB

`dr_mode` 取 `host`、`peripheral` 或 `otg`。`otg` 时控制器看 ID 脚：插 OTG 转接线（ID 接地）是主机，插到电脑上是设备。底板用同一根 ID 线开关 VBUS 电源（U14），软件不用管。`usbotg2` 固定为主机，过流信号没有接，要用 `disable-over-current` 说明。

## 步骤

```sh
just linux start 06-ethernet-usb
```

1. 补全 `work/dts/imx6ull-alientek-mini-net-usb.dtsi`。
2. 在 QEMU 里运行。第二张网卡在 ENET2 上，U 盘是一个文件：

   ```sh
   truncate -s 64M /tmp/usb.img
   just linux run 06-ethernet-usb work \
       -drive file=/tmp/usb.img,if=none,id=stick,format=raw \
       -device usb-storage,bus=usb-bus.1,drive=stick
   ```

3. 进 shell 后：`ip link set eth0 up; udhcpc -i eth0 -n -q`，再看 `dmesg | grep -i -e phy -e fec`、`cat /proc/partitions`。

## 检查

```sh
just linux check 06-ethernet-usb
```

检查脚本看不出这些：

- 真实的链路：QEMU 里 PHY 总是连着的，速率协商、网线插拔都测不到。
- 复位时间够不够，RMII 时钟的方向和质量（QEMU 不模拟 `IOMUXC_GPR`）。
- OTG 的角色切换：QEMU 里 `usbotg1` 没有可用的角色。脚本只看 ID 脚和 `dr_mode`。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../03-initramfs/README.md) 的方法启动本实验的 `zImage`、设备树和 `uInitrd`。

1. `ip link set eth0 up; udhcpc -i eth0` 后 ping 主机；`cat /sys/class/net/eth0/phydev/phy_id` 应为 `0x001cc816`。拔插网线看 `dmesg`。
2. `ip link show eth0` 记下 MAC 地址，重启再看：每次都不同。熔丝不烧，要固定地址就由引导程序传进来。
3. U 盘插 USB Host 口。OTG 口接一根 OTG 转接线再插 U 盘；换成普通线接电脑时看 `cat /sys/class/udc/*/state`。

## 提示

<details>
<summary>提示 1：`could not attach to PHY`</summary>

`cat /sys/bus/mdio_bus/devices/*/phy_id`。什么都没有：复位极性、引脚或 PHY 地址错了。

</details>

<details>
<summary>提示 2：有链路但收不到包</summary>

查参考时钟：时钟脚的 pad 值要带 SION（`0x40000000`），对照你在阶段二写过的 `-enet.dtsi`。

</details>

<details>
<summary>提示 3：复位时间</summary>

数据手册要求复位至少保持 10 ms，释放后等 150 ms 才能访问。属性名以 `reset-assert-us` 开头的那一对。

</details>

## 想一想

写进 `docs/notes/`：

1. 把 `phy-handle` 删掉，网络为什么可能仍然能用？
2. U 盘出现为 `/dev/sda` 比 USB 设备枚举晚一秒多。在启动脚本里挂载它要怎么写？
