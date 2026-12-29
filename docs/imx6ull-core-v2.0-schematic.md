# 正点原子 I.MX6ULL 核心板原理图总结

来源：[`vendor/alientek-imx6ull-core-v2.0-schematic.pdf`](vendor/alientek-imx6ull-core-v2.0-schematic.pdf)
(ALIENTEK, 2022-04-14)。下载时的文件名标为 V2.0，图框里的工程名是 `CL6Y2CB_V1.9`。
手上核心板的版本和芯片丝印要在阶段 0 核对。

| 页 | 原理图文件 | 内容 |
|---|---|---|
| 1 | `CORE_POWER` | 各路电源、上电时序、复位与看门狗 |
| 2 | `CORE_CPUPWR` | SoC 电源引脚与去耦 |
| 3 | `CORE_LVDDR3` | DDR3L |
| 4 | `CORE_FLASH` | eMMC / NAND，CSI 引脚 |
| 5 | `CORE_LCDNET` | LCD、以太网、GPIO1 引脚 |
| 6 | `CORE_CONTROL` | 控制引脚、串口、USB、SD1、晶振、`POR_B` |
| 7 | `CORE_BOOT` | 启动配置电阻和 BOOT MAP |
| 8 | `CORE_PIN` | 两个 60 针板对板连接器 |

## 主要器件

| 位号 | 型号 | 说明 |
|---|---|---|
| U1 | MCIMX6Y2CVM05AB | SoC。按料号是工业级、528 MHz，应看工业级数据手册 |
| U5 | NT5CC256M16EP-EK | DDR3L，256M x 16 = 512 MB |
| U3 | KLM8G1GETF | eMMC，8 GB |
| U4 | MT29F4G08ABADAWP-IT | NAND，4 Gbit；与 eMMC 复用引脚，二选一焊接 |
| Y2 / Y1 | 24 MHz / 32.768 kHz | 主晶振 / RTC 晶振 |

图上 NAND 旁注明 `Flash Type: MLC`，是否与料号一致需查 NAND 数据手册。

## DDR3L

写 DCD 表和做 `05-ddr` 时用。

| 项目 | 值 |
|---|---|
| 位宽 | 16 bit，单颗 |
| 行地址 | `DRAM_ADDR0`-`ADDR14` (15 位) |
| Bank | `SDBA0`-`SDBA2` (8 个) |
| 片选 | 用 `CS0`；`CS1`、`SDCKE1`、`ODT1`、`ADDR15` 只接到颗粒的 NC 脚 |
| ZQ | SoC `ZQPAD` 和颗粒 ZQ 各接 240R 到地 |
| VREF | 两个 1.5K 电阻对 `DRAM_1V35` 分压 |
| 时钟端接 | `SDCLK0_P/N` 之间 470R |
| 下拉 | `DRAM_RESET`、`SDCKE0/1` 各 10K |

## eMMC 与 NAND

eMMC 接 **USDHC2**，8 位总线，用的是 SoC 的 `NAND_*` pad。

| eMMC 信号 | SoC pad | 说明 |
|---|---|---|
| `CLK` | `NAND_RE_B` | 串 10R |
| `CMD` | `NAND_WE_B` | 串 10R，10K 上拉 |
| `DATA0`-`DATA7` | `NAND_DATA00`-`DATA07` | `DATA0` 有 10K 上拉 |
| `RST` | `NAND_ALE` (`SD2_nRST`) | 10K 下拉 |

VCC 和 VCCQ 都是 3.3V，不支持 1.8V 高速模式。

## SD1 (底板的 TF 卡 / SDIO WiFi)

- `SD1_CLK` 串 10R；`CMD`、`DATA0` 有 10K 上拉到 `NVCC_SD`。
- `NVCC_SD` 可在 3.3V 和 1.8V 之间切换，由 `SD1_VSELECT` = `GPIO_5` (GPIO1_IO05) 控制：
  低电平 3.3V (默认)，高电平 1.8V。

## 电源

输入只有底板给的 `DC5V`，没有 PMIC 芯片，全部由分立的 DC-DC 和 LDO 组成。

| 电源轨 | 器件 | 电压 | 使能条件 |
|---|---|---|---|
| `VDD_SNVS_3V3` | U7 ME6209A33 (LDO) | 3.3V | 有 5V 就工作 |
| `DCDC_3V3` | U8 TMI3113 | 3.3V | `PMIC_ON_REQ` |
| `VDD_ARM_SOC_IN` | U6 MT3420B | 约 1.34V (固定) | 3V3 power good |
| `DRAM_1V35` | U11 MT3420B | 约 1.34V | 3V3 power good |
| `NVCC_SD` | U9 TMI6050 | 3.3V / 1.8V | 3V3 power good |
| `NVCC_CSI` | U12 XC6206P282 (LDO) | **2.8V** | 由 `DCDC_3V3` 供电 |

- 电压值按反馈电阻计算，未实测。
- `VDD_ARM_SOC_IN` 固定，调频调压只能靠 SoC 内部 LDO，设备树里没有外部稳压器可调。
- `CSI_*` 引脚是 2.8V 电平，接 3.3V 器件前要注意。
- 其余 I/O 域 (LCD、GPIO、ENET、UART、NAND) 和 ADC 参考都是 3.3V。
- `LED1` (`PWR`) 直接接 3V3，不可控。

## 复位与看门狗

```text
底板 RESET 按键 -> D3 --+
                        +--> U10 UM805RE /MR --> /RESET 拉低 U8 的 EN --> 3V3 及后级全部掉电
nWDOG (LCD_RESET pad) --+     (nWDOG 经 C100 交流耦合)

U2 MAX809R 监视 DCDC_3V3 --> POR_B
```

- RESET 按键和看门狗都是**整板断电再上电**，只有 SNVS 域保持供电。
- 看门狗输出走 `LCD_RESET` pad (经 0R 电阻 R45)。设备树要把它复用成看门狗功能，
  复用值查参考手册 IOMUXC 章节；这个脚因此不能当 LCD 复位用。

## 启动配置

`BOOT_CFG` 引脚就是 `LCD_DATA0`-`23`。核心板上只有 `LCD_DATA1` (`BOOT_CFG1[1]`)
焊了 47K 上拉 (R3)，其余为 47K 下拉。底板拨码在此基础上拉高部分位：

| 拨码 | 信号 | 配置位 |
|---|---|---|
| D1, D2 | `BOOT_MODE1`, `BOOT_MODE0` | `00` 熔丝，`01` 串行下载，`10` 内部启动 |
| D3 | `LCD_DATA11` | `BOOT_CFG2[3]`：SD/MMC 端口选 USDHC2 |
| D4-D8 | `LCD_DATA3`-`7` | `BOOT_CFG1[3]`-`[7]`：启动设备类型等 |

按图上的 BOOT MAP：

- `BOOT_CFG2[7:5] = 000`，从 eMMC 启动时 Boot ROM 用 1 位总线。
- `BOOT_CFG1[1] = 1`，SD/MMC 启动时 Boot ROM 会操作 USDHC 的 reset pad。

## 板对板连接器

`J1`、`J2` 各 2x30 针。对照 Mini 底板原理图，`J1` 1-60 对应底板 `IMX1` 的 A1-A60，
`J2` 1-60 对应 B1-B60。信号分配看
[Mini 底板总结](imx6ull-mini-v2.2-baseboard-schematic.md)。

核心板图上的别名 (`KEY1`、`LED1`、`SHIFT_*`、`9D_INT` 等) 与底板的实际接法不一定一致，
以底板原理图为准。
