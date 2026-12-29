# 正点原子 I.MX6ULL ALPHA V2.4 底板原理图总结

> **这不是本仓库使用的板子。** 实验用的是 Mini V2.2，引脚一律以
> [Mini 底板总结](imx6ull-mini-v2.2-baseboard-schematic.md)为准。本文只作对照：
> ALPHA 和 Mini 用同一种核心板连接器，很多教程和设备树是按 ALPHA 写的。

来源：[`vendor/alientek-imx6ull-alpha-v2.4-baseboard-schematic.pdf`](vendor/alientek-imx6ull-alpha-v2.4-baseboard-schematic.pdf)
(ALIENTEK, 工程 `ATK-DL6Y2C_V2.4`, 2023-04-04)。图框标注共 6 页，PDF 里只有 5 页，缺第 4 页。

| 图框页码 | 内容 |
|---|---|
| 1 | RS232、TF 卡、摄像头、CAN、LED、按键、蜂鸣器、六轴传感器、RS485、RGB LCD |
| 2 | 4G 模块、ATK 模块座、光线距离传感器、USB HUB、音频 |
| 3 | 两路以太网 |
| 5 | 核心板连接器、扩展排针、启动拨码、SDIO WiFi、I2C 上拉 |
| 6 | 电源、USB OTG、USB 串口、纽扣电池、复位 |

## 与 Mini V2.2 的差异

| 项目 | ALPHA V2.4 | Mini V2.2 |
|---|---|---|
| 以太网 | 2 路 SR8201F (ENET1 + ENET2) | 1 路 (ENET2) |
| USB Host | OTG2 经 SL2.1A HUB 出 3 个口和 4G 模块 | OTG2 直连 1 个口 |
| 串口接口 | `UART3` 可接 DB9 RS232 (SP3232) 或 RS485 | 只有 RS485 |
| 音频 | WM8960 | 无 |
| 传感器 | ICM-20608、AP3216C | 无 |
| 4G | EC20 模块座 + Nano SIM | 无 |

两者相同：LED (`GPIO_3`)、KEY0 (`UART1_CTS`)、蜂鸣器 (`SNVS_TAMPER1`)、CAN (TJA1050)、
启动拨码表、LCD 背光和触摸引脚、SDIO WiFi 排针。

GPIO 换算：`GPIO_n` = GPIO1_IOn，`SNVS_TAMPERn` = GPIO5_IOn。

## 以太网

两个 PHY 共用 MDIO (`GPIO_6`) / MDC (`GPIO_7`)，都是 RMII，各有 25 MHz 晶振。

| 项目 | ENET1 | ENET2 |
|---|---|---|
| PHY 地址 | `0x02` | `0x01` |
| 复位 | `SNVS_TAMPER7` (GPIO5_IO07) | `SNVS_TAMPER8` (GPIO5_IO08) |
| 中断 | `SNVS_TAMPER5` (GPIO5_IO05) | `SNVS_TAMPER6` (GPIO5_IO06) |

## I2C 设备

| 总线 | SCL / SDA pad | 设备 | 其他信号 |
|---|---|---|---|
| I2C1 | `UART4_TXD` / `UART4_RXD` | AP3216C | 中断 `GPIO_1` |
| I2C1 | 同上 | WM8960 (控制口) | 中断 `SNVS_TAMPER4` |
| I2C2 | `UART5_TXD` / `UART5_RXD` | 摄像头、LCD 触摸 | 触摸复位 `SNVS_TAMPER9`，中断 `GPIO_9` |

总线上拉均为 4.7K。

## SPI：ICM-20608

接 `ECSPI3`。

| 信号 | pad |
|---|---|
| `SCLK` | `UART2_RXD` |
| `MOSI` | `UART2_CTS` |
| `MISO` | `UART2_RTS` |
| `SS0` | `UART2_TXD` |
| `INT` | `JTAG_MOD` |

## 音频：WM8960

数据走 `SAI2`，占用 `JTAG_*` pad，所以音频和 JTAG 不能同时用。

| `SAI2` 信号 | pad |
|---|---|
| `TX_BCLK` | `JTAG_TDI` |
| `TX_SYNC` | `JTAG_TDO` |
| `RX_DATA` | `JTAG_TCK` |
| `MCLK` | `JTAG_TMS` |
| `TX_DATA` | `JTAG_nTRST` |

## UART3、RS232 与 RS485

跳线 `JP1` 选择 `UART3` 接到哪里：`UART3_TXD/RXD` (3、4 脚) 接 1、2 脚为 RS232，
接 5、6 脚为 RS485。RS485 收发方向由三极管自动控制。`UART3` 同时接到 ATK 模块座。

## 电源与调试口

- `DC_IN` 和 `VUSB` 都能给 5V；插着 DC 电源时，MT9700 会断开 USB 供电支路。
- 两个 RY3825 分别产生 5V 和 3.3V，3.3V 由 `PMIC_ON_REQ` 使能。
- `USB_TTL` 是 CH340C 接 `UART1`，经模拟开关 SGM3157 和跳线 `JP5`。
- `USB_OTG` 的 VBUS 由 MT9700 控制，限流 1.3A。
