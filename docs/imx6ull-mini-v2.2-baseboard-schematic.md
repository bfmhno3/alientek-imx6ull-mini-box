# 正点原子 I.MX6ULL MINI V2.2 底板原理图总结

来源：[`vendor/alientek-imx6ull-mini-v2.2-baseboard-schematic.pdf`](vendor/alientek-imx6ull-mini-v2.2-baseboard-schematic.pdf)
(ALIENTEK, 2022-12-17, 版本 V2.2)。

| 页 | 原理图文件 | 内容 |
|---|---|---|
| 1 | `IMX6ULL_MINI_CORE` | 核心板连接器、JTAG、启动拨码、I2C 上拉、SDIO WiFi |
| 2 | `IMX6ULL_MINI_DEVICE` | CAN、SD 卡、摄像头、ATK 模块、RS485、LED、按键、蜂鸣器、RGB LCD |
| 3 | `IMX6ULL_MINI_ENET2&PIN` | 以太网、48 针扩展排针 |
| 4 | `IMX6ULL_MINI_POWER` | 电源、USB Host/OTG、USB 串口、复位与 ON/OFF |
| 5 | (版图) | 器件布局与丝印，板子尺寸 130 mm x 100 mm |

这是**底板**原理图。SoC、DDR、eMMC/NAND 和 PMIC 时序在核心板上，本图只给出
核心板连接器 `IMX1` 的网络名 (pad 名)。
核心板见[核心板总结](imx6ull-core-v2.0-schematic.md)。

下文的 `GPIOx_IOy` 编号不在原理图上，是按 i.MX6ULL pad 复用关系换算的，
写设备树或驱动前请对照参考手册的 IOMUXC 章节。

## 写驱动时最常用的信号

| 功能 | 网络 (pad) | GPIO | 有效电平 / 说明 |
|---|---|---|---|
| 用户 LED (LED1, 红) | `GPIO_3` | GPIO1_IO03 | 低电平点亮，510R 上拉到 3V3 |
| 用户按键 KEY0 | `UART1_CTS` | GPIO1_IO18 | 按下为低，10K 上拉 |
| 蜂鸣器 | `SNVS_TAMPER1` | GPIO5_IO01 | 低电平响 (S8550 PNP 驱动) |
| SD 卡检测 | `UART1_RTS` | GPIO1_IO19 | `USDHC1_CD_B`；板上上拉电阻 R24 未焊 |

电源指示灯 `PWR` (蓝) 直接接 5V，不可控。

## 启动配置

拨码开关 `BOOT_CFG1`，拨到 ON 即接到 3V3。D1/D2 经 10K，D3-D8 经 4.7K。

| 拨码 | D1 | D2 | D3 | D4 | D5 | D6 | D7 | D8 |
|---|---|---|---|---|---|---|---|---|
| 网络 | BOOT_MODE1 | BOOT_MODE0 | LCD_DATA11 | LCD_DATA3 | LCD_DATA4 | LCD_DATA5 | LCD_DATA6 | LCD_DATA7 |

| 启动设备 | D1 D2 D3 D4 D5 D6 D7 D8 |
|---|---|
| USB 下载 | `0 1 0 0 0 0 0 0` |
| MicroSD | `1 0 0 0 0 0 1 0` |
| eMMC | `1 0 1 0 0 1 1 0` |
| NAND | `1 0 0 0 1 0 0 1` |

启动脚与 LCD 数据线复用。`LCD_DATA7/15/23` 经模拟开关 SGM3157 (U3/U2/U1)
与屏幕隔离，控制信号 `SGM_CTRL` 接 `LCD_VSYNC` (R11, 0R；R9 10K 下拉)。
`SGM_CTRL` 为低时屏幕侧断开，`LCD_DATA7` 接到拨码 D8。

## 电源

```text
DC_IN -> SS34 -> VM -> JW5060T (U6) -> VBTN ~5V --+
                                                  +--> 开关 K1 -> DCDC_5V
USB_TTL VBUS (VUSB) -> 2A 保险丝 F1 --------------+
DCDC_5V -> JW5060T (U4) -> DCDC_3V3      (EN = PMIC_ON_REQ)
DCDC_3V3 -> L3 磁珠 -> VENET_3V3         (以太网)
VUSB -> XC6206 (U7) -> UART_3V3          (仅 CH340C)
CR1 (1220 纽扣电池) -> VDD_COIN_3V       (RTC)
```

- TVS：D1 SMBJ5.0A (5V)，D2 SMBJ3.3A (3V3)。
- 排针供电：`JP1` 为 3V3/GND，`JP2` 为 5V/GND。

## 调试串口 (USB_TTL, Type-C)

CH340C 接 `UART1`。`UART1_TXD/RXD` 与 CH340 之间串有 SGM3157 (U12/U13)，
选通端由 `DCDC_3V3` 经 RC (10K/15K/100nF) 驱动：底板 3V3 建立后才接通。
`UART1` 同时引到排针 P4 的 12/13 脚。

## 以太网

板上只有一个网口，PHY 为 **SR8201F**，接 SoC 的 **ENET2** (RMII)。
原理图中 RJ45 侧网络和器件名带 `ENET1`，只是命名问题。

| 项目 | 值 |
|---|---|
| PHY 地址 | `0x01` (LED0 上拉，LED1 下拉) |
| 接口模式 | RMII (`RX_DV` 上拉) |
| 参考时钟 | `ENET2_TX_CLK` 由 SoC 输出给 PHY (`CLK_CTL` 上拉，TXC 为输入) |
| 复位 | `ENET2_RST` = `SNVS_TAMPER8` (GPIO5_IO08)，10K 上拉 + 100nF |
| 中断 | `ENET2_INT_B` = `SNVS_TAMPER6` (GPIO5_IO06)，10K 上拉 |
| MDIO / MDC | `GPIO_6` / `GPIO_7`，经 0R (R39/R22)，1K 上拉 |
| PHY 晶振 | 25 MHz |

核心板引出的 `ENET1_*` RMII 信号未接 PHY，只到排针 P4。

## RGB LCD (J1, 40 针)

| 引脚 | 信号 |
|---|---|
| 1-2 | 5V |
| 3-10 | R0-R7 = `LCD_DATA16`-`LCD_DATA23` |
| 12-19 | G0-G7 = `LCD_DATA8`-`LCD_DATA15` |
| 21-28 | B0-B7 = `LCD_DATA0`-`LCD_DATA7` |
| 30-33 | `LCD_PCLK`, `LCD_HSYNC`, `LCD_VSYNC`, `LCD_DE` |
| 34 | 背光 PWM `BLT_PWM` = `GPIO_8` |
| 35 | 触摸复位 `CT_RST` = `SNVS_TAMPER9` |
| 36, 38 | `I2C2_SDA`, `I2C2_SCL` (触摸屏) |
| 37 | `SP_TX` (R66 未焊) |
| 39 | 触摸中断 `CT_INT` = `GPIO_9` |
| 40 | `RESET` |
| 11, 20, 29 | GND |

## I2C

| 总线 | SCL / SDA pad | 上拉 | 底板上的设备 |
|---|---|---|---|
| I2C1 | `UART4_TXD` / `UART4_RXD` | 4.7K | 无 |
| I2C2 | `UART5_TXD` / `UART5_RXD` | 4.7K | 摄像头接口、LCD 触摸 |

`UART4`/`UART5` 同时引到排针 P4，用作 I2C 时不能再当串口。

## 存储与无线

TF 卡座和 SDIO WiFi 排针 `P2` **共用 USDHC1**，不能同时使用。
`USDHC1_CLK/CMD/DATA0-3` 各串 47R；卡座侧上拉电阻均未焊。

| P2 引脚 | 信号 | P2 引脚 | 信号 |
|---|---|---|---|
| 1 | 3V3 | 2 | GND |
| 3 | DATA0 | 4 | DATA1 |
| 5 | DATA2 | 6 | DATA3 |
| 7 | CMD | 8 | CLK |
| 9 | `WIFI_INT` (`SNVS_TAMPER2`) | 10 | `WIFI_REG_ON` (`SNVS_TAMPER0`) |
| 11 | `USDHC1_CD_B` | 12 | NC |

## CAN 与 RS485

两者都复用 `UART3` 的 pad。

| 接口 | 收发器 | 信号 | 说明 |
|---|---|---|---|
| CAN1 | TJA1050 (5V) | TX = `UART3_CTS`，RX = `UART3_RTS` | 板载 120R 终端电阻 |
| RS485 | SP3485 | `UART3_TXD/RXD`，经跳线 `JP3` | 硬件自动收发方向，无需 DE GPIO；板载 120R |

`JP3`：1-3 短接 (`UART3_TXD` - `RS485_RX`)，2-4 短接 (`UART3_RXD` - `RS485_TX`)。
`UART3_TXD/RXD` 同时接到 ATK 模块座，RS485 与串口模块不能同时使用。

原理图上 TJA1050 由 5V 供电，它的接收输出 `R` 直接连到 `CAN1_RX`（3.3V 的 pad），中间没有分压或限流电阻。按 TJA1050 数据手册，`R` 的高电平参照 5V，可能超过 i.MX6ULL pad 的绝对最大额定值。这是出厂设计，与软件配置无关；实际电平还没有在板上测过。

## USB

| 接口 | 控制器 | 说明 |
|---|---|---|
| USB_OTG (Type-C) | OTG1 | CC1/CC2 经 BAT54WS 接 `USB_OTG1_ID` (`GPIO_0`)；作 Host 时由 MT9700 供 VBUS，限流 1.3A |
| USB_HOST (Type-A) | OTG2 | VBUS 直接接 `DCDC_5V`，无开关 |

## 摄像头 / OLED (P1, 2x9)

| 引脚 | 信号 | 引脚 | 信号 |
|---|---|---|---|
| 1 | 3V3 | 2 | GND |
| 3 | `CSI_VSYNC` | 4 | `I2C2_SCL` |
| 5 | `CSI_HSYNC` | 6 | `I2C2_SDA` |
| 7 | `CSI_RESET` (`GPIO_2`) | 8 | D0 |
| 9 | D1 | 10 | D2 |
| 11 | D3 | 12 | D4 |
| 13 | D5 | 14 | D6 |
| 15 | D7 | 16 | `CSI_PIXCLK` |
| 17 | `CSI_MCLK` | 18 | `CSI_PWDN` (`GPIO_4`) |

`CSI_RESET` 和 `CSI_PWDN` 均有 10K 上拉。

## ATK 模块座 (U9)

| 引脚 | 丝印 | 网络 |
|---|---|---|
| 1 | LED | `GBC_LED` (`JTAG_MOD`) |
| 2 | KEY | `GBC_KEY` (`GPIO_1`) |
| 3 | RXD | `UART3_TXD` |
| 4 | TXD | `UART3_RXD` |
| 5 | GND | GND |
| 6 | VCC | 5V |

## JTAG 与按键

- `JTAG1` (2x5)：1 VDD，3 nTRST，5 TDI，7 TMS，9 TCK，6 TDO，8/10 GND。
  `JTAG_*` pad 还复用为 SAI2 (音频)。
- `KEY4`：`RESET`。`KEY5`：`ON_OFF`。

## 扩展排针 P4 (2x24)

| 奇数脚 | 信号 | 偶数脚 | 信号 |
|---|---|---|---|
| 1 | SNVS_TAMPER4 | 2 | ON_OFF |
| 3 | SNVS_TAMPER0 | 4 | SNVS_TAMPER8 |
| 5 | SNVS_TAMPER7 | 6 | SNVS_TAMPER5 |
| 7 | GPIO_1 | 8 | SNVS_TAMPER2 |
| 9 | GPIO_2 | 10 | GPIO_4 |
| 11 | GPIO_9 | 12 | UART1_TXD |
| 13 | UART1_RXD | 14 | GPIO_8 |
| 15 | GPIO_7 | 16 | GPIO_6 |
| 17 | UART2_TXD | 18 | UART2_RXD |
| 19 | UART2_RTS | 20 | UART2_CTS |
| 21 | UART3_CTS | 22 | UART3_RTS |
| 23 | NC | 24 | NC |
| 25 | NC | 26 | JTAG_TDI |
| 27 | JTAG_TDO | 28 | JTAG_TCK |
| 29 | JTAG_TMS | 30 | JTAG_nTRST |
| 31 | JTAG_MOD | 32 | ENET1_TXD0 |
| 33 | UART3_TXD | 34 | ENET1_RXD1 |
| 35 | UART3_RXD | 36 | ENET1_CRS_DV |
| 37 | ENET1_RXD0 | 38 | ENET1_TXEN |
| 39 | ENET1_TXD1 | 40 | ENET1_TX_CLK |
| 41 | ENET1_RXER | 42 | UART4_RXD |
| 43 | UART4_TXD | 44 | UART5_RXD |
| 45 | UART5_TXD | 46 | 5V |
| 47 | GND | 48 | 3V3 |

排针上很多 pad 已被板载外设占用，接外部电路前先查本文对应章节。
