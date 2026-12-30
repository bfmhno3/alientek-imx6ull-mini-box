# 04-ethernet：让 SR8201F 工作

## 目标

在 U-Boot 里 `dhcp` 拿到地址、`ping` 通电脑。做完后你应该能说清：一个网口能工作需要 SoC 侧和 PHY 侧各准备什么，为什么不能照抄 EVK。

- 硬件：开发板、网线接到路由器，电脑和路由器在同一局域网。没有板子也能完成 QEMU 部分。
- 资料：SR8201F 数据手册（`just refs`），[底板原理图总结](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)“以太网”一节，参考手册的 IOMUXC_GPR、CCM_ANALOG、ENET 章节。

## 动手前先想

1. RMII 的 50 MHz 参考时钟谁给谁？
2. PHY 复位释放后，过多久才能访问它的寄存器？

## 背景

| 项目 | 本板 | NXP EVK |
| --- | --- | --- |
| PHY | SR8201F | KSZ8081 |
| 使用的 MAC | ENET2 | ENET2（以及 ENET1） |
| MDIO 地址 | 1 | 1（ENET2） |
| 复位脚 | GPIO5_IO08（`SNVS_TAMPER8`） | 经移位寄存器扩展的 IO |
| 参考时钟 | SoC 经 `ENET2_TX_CLK` 输出给 PHY | SoC 输出给 PHY |
| 寄存器 31 | **页选择** | EVK 代码写 `0x8190` 配置时钟模式 |

数据手册给出的约束：

- Table 9：复位脚低电平至少 10 ms；拉高后等 150 ms 才能访问寄存器。
- 寄存器 2/3 读出 `0x001c`/`0xc816`，和 RTL8201F 相同，所以用 U-Boot 的 Realtek 驱动。
- 寄存器 31 是页选择。把 EVK 的 `0x8190` 写进去，会切到第 0x90 页，之后读到的不再是标准寄存器。

SoC 侧：`IOMUXC_GPR1` 位 14 清零（时钟来自内部 PLL），位 18 置一（从 pad 输出）。复位脚在 SNVS 电源域，它的 pad 寄存器在另一个控制器（`0x02290000`），设备树里是 `iomuxc_snvs`。

## 步骤

```sh
just u-boot start 04-ethernet
```

本实验以外的文件来自 `bsp/u-boot/`（参考答案）；想用自己 03 的代码，从 03 的 `work/u-boot/` 复制过来。

1. `-enet.dtsi`：`&fec2`、MDIO 总线上的 PHY、缺的三个引脚、复位脚的 pad。
2. `enet.c`：参考时钟。
3. 配置片段：从设备树创建 PHY 设备，以及 PHY 驱动。

## 检查

```sh
just u-boot check 04-ethernet
```

检查脚本看不出这些：

- QEMU 的 PHY 是 LAN9118 型，不需要时钟，也不会切页。所以脚本改为查 U-Boot 往引脚、GPR、PHY 寄存器里写了什么。
- 真实链路协商和信号质量。

## 上板

参考答案只在 QEMU 里验证过。

1. 网线接路由器，拨码 USB 下载，`just board usb-boot labs/u-boot/04-ethernet/work/build/u-boot.imx`。
2. `mii info`：应在地址 1 看到一个 PHY。
3. ```text
   => setenv autoload no; dhcp
   => ping <电脑的 IP>
   ```

MAC 地址是随机的，每次上电不同，这是预期的：固定地址要写 OCOTP 熔丝，本课程不烧熔丝。

## 提示

<details>
<summary>提示 1：`mii info` 什么都没有</summary>

PHY 还在复位，或 MDIO/MDC 引脚没配。

</details>

<details>
<summary>提示 2：能读到 PHY ID，但 ping 不通</summary>

参考时钟：方向、`SION` 位（`0x4001b031` 的最高位部分）和 PLL 使能。

</details>

<details>
<summary>提示 3：`dhcp` 超时</summary>

先 `setenv ipaddr <同网段的空闲地址>` 再 `ping`，把 DHCP 和链路两个问题分开。

</details>

## 想一想

写进 `docs/notes/`：

1. 设备树里有两种写法：fec 节点里的 `phy-reset-gpios`，PHY 节点里的 `reset-gpios`。内核文档推荐哪个，为什么？
2. 复位时间写在设备树里而不是代码里，有什么好处？
