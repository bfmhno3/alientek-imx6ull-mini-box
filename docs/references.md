# 参考资料

这些 PDF 的版权归各自的发布方，而本仓库是公开的，所以只提交下载地址和校验和。运行一次：

```sh
just refs
```

文件会下载到 `docs/vendor/downloads/`（git 忽略），已经下好且校验通过的会跳过。

## 芯片（NXP）

| 文件 | 内容 |
| --- | --- |
| `imx6ull-reference-manual.pdf` | 参考手册 Rev.1，寄存器和启动流程；第三方镜像，NXP 官网需要登录 |
| `imx6ull-datasheet-industrial.pdf` | 数据手册，工业级（型号含 CVM/CVK） |
| `imx6ull-datasheet-consumer.pdf` | 数据手册，消费级（型号含 DVM/DVK） |
| `imx6ull-errata.pdf` | 芯片勘误 |
| `imx6ull-hardware-development-guide.pdf` | 硬件设计指南 |

## 处理器架构（Arm）

| 文件 | 内容 |
| --- | --- |
| `armv7-a-architecture-reference-manual.pdf` | ARMv7-A 架构手册：指令、异常、MMU |
| `cortex-a7-mpcore-trm.pdf` | Cortex-A7 技术参考手册 |
| `cortex-a-programmers-guide.pdf` | Cortex-A 编程指南，比架构手册好读，入门先看它 |
| `gic-v2-architecture.pdf` | GICv2 中断控制器，03-irq 用 |
| `aapcs32.pdf` | 过程调用标准：寄存器和栈的约定 |

## 工具链（GNU）

| 文件 | 内容 |
| --- | --- |
| `gnu-ld.pdf` | 链接脚本语法 |
| `gnu-as.pdf` | 汇编器伪指令 |

## 底板外设

| 文件 | 内容 |
| --- | --- |
| `sr8201f-datasheet.pdf` | 以太网 PHY；第三方镜像 |
| `tja1050-datasheet.pdf` | CAN 收发器 |
| `sp3485-datasheet.pdf` | RS485 收发器 |

## 核心板器件

| 文件 | 内容 |
| --- | --- |
| `nt5cc256m16ep-datasheet.pdf` | DDR3L 颗粒 NT5CC256M16EP（256M×16），05-ddr 用；第三方镜像 |

## 原理图

正点原子的原理图提交在 `docs/vendor/`，不由 `just refs` 下载。

| 总结 | 内容 |
| --- | --- |
| [Mini V2.2 底板](imx6ull-mini-v2.2-baseboard-schematic.md) | 本仓库使用的底板 |
| [核心板](imx6ull-core-v2.0-schematic.md) | SoC、DDR、eMMC、电源；版本需在阶段 0 核对 |
| [ALPHA V2.4 底板](imx6ull-alpha-v2.4-baseboard-schematic.md) | 另一款板子，只作对照 |

## 没有收录的

- [Bootlin 培训材料](https://bootlin.com/training/) 和内核、U-Boot 文档：在线阅读，链接见[路线图](roadmap.md)。
