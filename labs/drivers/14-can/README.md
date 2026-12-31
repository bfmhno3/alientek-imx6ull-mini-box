# 14-can：CAN 控制器

## 目标

给 i.MX6UL 的 FlexCAN 写一个 SocketCAN 驱动 `flexcan_mini.ko`，让板子的 CAN 口成为 `can0`。做完后你应该能说清：CAN 控制器为什么是一个网络设备；一帧从 `write()` 到总线、从总线到 `read()` 各经过什么；中断处理程序和 NAPI 怎样分工；总线出错时控制器和内核各做什么。

- 硬件：可选。上板需要一个 USB-CAN 适配器。
- 资料：参考手册的 FlexCAN 一章；内核源码 `include/linux/can/dev.h`、`drivers/net/can/dev/`、`Documentation/networking/can.rst`；`docs/imx6ull-mini-v2.2-baseboard-schematic.md` 的“CAN 与 RS485”。

## 动手前先想

1. CAN 总线上没有地址。一个节点怎么知道一帧是不是给它的？两个节点同时开始发送会怎样？
2. 一个控制器独自接在总线上（没有别的节点）时发送一帧，会发生什么？
3. `candump` 能看到本机发出的帧。这些帧是从总线上收回来的吗？
4. 接收硬件只能缓冲 6 帧。500 kbit/s 下最短的帧大约多久一帧？中断里做多少事才合适？

## 背景

### SocketCAN

CAN 控制器在内核里是一个 `struct net_device`，用户程序用套接字收发 `struct can_frame`。`ip link` 负责配置。CAN 核心层（`can-dev`）替驱动做了很多事：

| 内容 | 接口 |
| --- | --- |
| 分配和注册设备 | `alloc_candev()`、`register_candev()` |
| 由波特率算出时间段参数 | 驱动给出 `struct can_bittiming_const` 和时钟频率，结果在 `priv->can.bittiming` |
| 打开、关闭 | `open_candev()`、`close_candev()` |
| 丢掉非法帧，以及只听模式下要发的帧 | `can_dev_dropped_skb()` |
| 本地回送（echo） | `can_put_echo_skb()`、`can_get_echo_skb()` |
| 错误状态、总线关闭和重启 | `can_change_state()`、`can_bus_off()`、`do_set_mode` |

设置 `IFF_ECHO` 表示由驱动负责回送：发送时把 skb 存起来，硬件确认发送完成后再交给本机的其他套接字。这样本机看到的顺序和总线上一致。

### 控制器的几种状态

| 状态 | 进入方法 | 用途 |
| --- | --- | --- |
| 禁用 | `MCR.MDIS = 1`，等 `LPM_ACK` | 省电；只有这时能换时钟源 `CTRL.CLK_SRC` |
| 软复位 | `MCR.SOFTRST = 1`，等它读回 0 | 清状态；**不清**邮箱 RAM、位时序和过滤掩码 |
| 冻结 | `MCR.FRZ` 和 `HALT` 都置 1，等 `FRZ_ACK` | 配置位时序、模式、掩码 |
| 运行 | 清 `HALT`，等 `FRZ_ACK` 清零 | 要在总线上看到空闲（连续隐性位）才完成 |

每个“等”都要有超时：引脚或收发器不对时，硬件可能永远到不了。

位时序：一位由若干时间量子组成。

    波特率 = 时钟 / ((PRESDIV + 1) * (1 + (PROPSEG + 1) + (PSEG1 + 1) + (PSEG2 + 1)))

### 邮箱和接收 FIFO

控制器有 64 个 16 字节的邮箱。本实验打开接收 FIFO（`MCR.FEN`）：邮箱 0 是 FIFO 的出口，1～7 归 FIFO 和过滤表使用，发送只用邮箱 63。

- 读邮箱 0，然后向 `IFLAG1` 的第 5 位写 1，下一帧才会移到出口。
- 过滤掩码里为 0 的位表示“不关心”。全部写 0 就接收所有帧。邮箱 RAM 上电后内容不定，全局掩码的复位值是全 1（逐位匹配），软复位都不清它们，要自己初始化。
- 向邮箱 63 的控制字写 `CODE = 0xC` 就开始发送；完成后 `IFLAG2` 的最高位置 1。
- 数据字里，线上的第一个字节在最高位。
- 勘误 ERR005829：第一个普通邮箱（有 FIFO 时是邮箱 8）保持为发送 `INACTIVE`，每次启动发送后再写两遍。
- 正常模式下置 `MCR.SRX_DIS`，不接收自己发的帧；回环模式下必须清掉它。

### 中断和 NAPI

硬中断里只做三件事：应答 `ESR` 的中断位，屏蔽控制器的中断，`napi_schedule()`。poll 函数里处理发送完成、按 budget 收帧、检查错误状态；收完了（`napi_complete_done()` 返回真）才重新打开中断。`ESR` 的错误位读一次就清掉，硬中断里读到的要记下来交给 poll。

### 错误状态

控制器维护发送和接收错误计数（`ECR`）。任一个到 96 是“警告”，到 128 是“错误被动”，发送计数超过 255 是“总线关闭”，从此不再参与通信。`CTRL.BOFF_REC = 1` 关掉硬件自动恢复，由内核决定何时重启（`restart-ms` 或手动 `restart`）。i.MX6 没有“进入错误被动”中断，需要在警告状态下打开总线错误中断；进入被动后再关掉，否则独自在总线上的节点会不停产生中断。

### 要实现的行为

- 匹配 `fsl,imx6q-flexcan`（SoC 的 CAN 节点带这个兼容串）。
- 支持标准帧和扩展帧、数据长度 0～8、回环、只听、错误计数查询（`do_get_berr_counter`，接口关闭时也会被调用）、总线错误上报。
- 时钟源用外设时钟（`CTRL.CLK_SRC = 1`，只能在禁用状态下改），位时序按设备树里的 `per` 时钟计算。
- 本机的其他套接字看到每个发出的帧恰好一次（本地回送）。
- `lab.dts`：启用 `&can1`，配置收发器用的两个引脚。

## 步骤

```sh
just drivers start 14-can
```

补全 `work/driver/flexcan_mini.c` 和 `work/dts/lab.dts`。寄存器定义在 `flexcan_mini.h`。建议顺序：

1. `lab.dts`；位时序常量、`IFF_ECHO`、时钟源。
2. 禁用、软复位、冻结的辅助函数，启动和停止控制器。此时 `ip link set can0 up` 应该成功。
3. 发送和发送完成中断；回环模式下的接收。
4. 正常接收和 NAPI，只听模式。
5. 错误状态、总线关闭、错误计数。

运行时默认只有 `can0`，可以用回环模式试：

```sh
just drivers run 14-can
```

```sh
insmod /modules/flexcan_mini.ko
ip link set can0 type can bitrate 500000 loopback on
ip link set can0 up
can-test info can0
can-test dump can0 &
can-test send can0 3
cat /proc/interrupts | grep can
```

回环模式下 `dump` 看到的每一帧是硬件收回来的那一份，加上本地回送的一份。

检查脚本会在设备树副本里再启用 `can2`，两个控制器在 QEMU 里接在同一条总线上。想手动做两节点实验，在 `lab.dts` 里临时给 `&can2` 加 `status = "okay";`，然后：

```sh
ip link set can0 type can bitrate 500000 loopback off
ip link set can0 up
ip link set can1 type can bitrate 500000
ip link set can1 up
can-test frames can0 can1
can-test burst can0 can1 2000
```

`devmem` 读 FlexCAN 寄存器会得到 `Bus error`：参考实现和主线驱动一样置了 `MCR.SUPV`，寄存器只允许特权访问。在 QEMU 里可以按 `Ctrl-a c` 进入监视器用 `xp /1wx 0x02090004` 读。

## 检查

```sh
just drivers check 14-can
```

检查脚本在两个实例上验证：引脚配置；波特率和时钟源写进了 `CTRL`；标准帧、扩展帧和长度 0～8 两个方向都原样到达，发送端的另一个套接字恰好看到一次；2000 帧按顺序不丢；回环模式单节点收得到、总线上看不到；只听模式收得到、发不出；错误计数能读出来；接口反复开关 10 次。

检查脚本看不出这些：

- 远程帧（RTR）：QEMU 的 FlexCAN 不传递。
- 总线错误、错误状态变化、总线关闭和重启：QEMU 从不产生错误，这些代码一行都没有执行过。错误计数是由脚本直接写进寄存器的。
- 真实时序：QEMU 里发送是瞬时的，没有仲裁、应答和波特率。采样点错了、收发器接反了，检查照样通过。
- 过滤掩码、ID 过滤表和邮箱 RAM 没有初始化：QEMU 里掩码从 0 开始，接收 FIFO 也完全不做过滤；真芯片上全局掩码复位为全 1，漏掉初始化几乎什么都收不到。
- 寄存器的写入时机：例如在模块运行时改 `CLK_SRC`，QEMU 照样接受。
- 接收 FIFO 溢出、发送挂起时关闭接口。
- ERR005829 的处理，以及超时路径。
- 引脚的电气配置值。
- QEMU 不模拟 FlexCAN 的时钟，自由运行定时器和帧时间戳不走。本实验的驱动不用它们。
- 中断是否真的交给了 NAPI 处理。

## 上板

参考答案只在 QEMU 里验证过。

接线：适配器的 `CAN_H`、`CAN_L` 接板子 CAN 端子的 `H`、`L`（板上丝印）。端子上没有地线，适配器的 `GND` 从排针 P4 的 47 脚引出。板上有 120 Ω 终端电阻，总线另一端也要有一个；许多适配器用跳线或开关打开。

收发器的接收输出是 5 V 器件直连 3.3 V 的引脚，见底板摘要“CAN 与 RS485”。手头有示波器或万用表的话，上电后在总线空闲时量一下 U5 第 4 脚的电压。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/14-can/work/build/` 里的。然后：

```sh
insmod /modules/flexcan_mini.ko
ip link set can0 type can bitrate 500000 berr-reporting on restart-ms 100
ip link set can0 up
can-test dump can0 &
can-test send can0 10
can-test info can0
```

电脑上（需要 `can-utils`）：

```sh
sudo ip link set can0 type can bitrate 500000
sudo ip link set can0 up
candump can0
cansend can0 123#11223344
```

两边波特率必须一致。还可以试 QEMU 做不到的事：拔掉总线再发送，看 `can-test info` 里的状态和错误计数；把 `CAN_H` 和 `CAN_L` 短接，看总线关闭和自动重启（短接时间不要长）；`cansend can0 123#R` 发远程帧。

## 提示

<details>
<summary>提示 1：ip link set can0 up 超时</summary>

哪一步在等？软复位后控制器停在冻结状态。离开冻结要在接收引脚上看到隐性电平：上板时检查引脚复用和收发器。

</details>

<details>
<summary>提示 2：位时序写了却没有生效</summary>

`CTRL` 的大部分位只能在冻结模式下写，别的时候写会被忽略。

</details>

<details>
<summary>提示 3：发一帧之后接口再也发不出去</summary>

`ndo_start_xmit` 里停了队列，谁来唤醒？看 `IMASK2` 和 `IFLAG2`：邮箱 63 在高 32 个里。

</details>

<details>
<summary>提示 4：中断风暴，或者同一帧收了无数次</summary>

中断线是电平信号。标志位要写 1 清除；FIFO 不清标志就不会前进。

</details>

<details>
<summary>提示 5：回环模式下发送成功但收不到自己的帧</summary>

两个地方都要改：`CTRL.LPB` 和 `MCR.SRX_DIS`。

</details>

## 想一想

写进 `docs/notes/`：

1. 去掉 `ndo_start_xmit` 里的 `netif_stop_queue()`，运行 `can-test burst`。丢了什么？为什么？
2. 两个 CAN 节点 ID 相同、数据不同时同时发送，仲裁能分出胜负吗？接下来发生什么？
3. 只用一个发送邮箱，总线利用率受什么限制？用多个邮箱时，怎样保证帧按 `write()` 的顺序发出？
4. 读主线的 `drivers/net/can/flexcan/flexcan-core.c`。它在 i.MX6 上接收不用 FIFO 而用邮箱（`FLEXCAN_QUIRK_USE_RX_MAILBOX`），缓冲深度从 6 变成多少？邮箱没有顺序，`rx-offload.c` 靠什么排序？它还做了哪些本实验省掉的事（提示：runtime PM、收发器供电、挂起唤醒、CAN FD、ECC）？
