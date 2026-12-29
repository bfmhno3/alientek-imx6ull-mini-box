# 02-uart：时钟树和串口

## 目标

把 ARM、PERCLK 和 UART 的时钟配置到已知状态，驱动 UART1，并写一个够用的 `printf`。做完后你应该能说清：115200 这个数字是怎么从 24 MHz 晶振一步步算出来的。

- 硬件：开发板、USB Type-C 线。没有板子也能完成 QEMU 部分。
- 资料：参考手册第 18 章（CCM）、第 32 章（IOMUXC）、第 55 章（UART）。

## 动手前先想

1. 晶振只有 24 MHz，CPU 为什么能跑到几百 MHz？
2. 正在给 CPU 供时钟的 PLL，能直接改它的倍频系数吗？
3. 串口两端没有时钟线，接收方怎么知道一位有多长？时钟差多少就会收错？

## 背景

### 时钟树

```text
24 MHz 晶振 -+-> PLL1 (ARM PLL)  --> CACRR 分频 --> ARM 核
             +-> PLL2 (528 MHz)  --> AHB、IPG 分频 --> IPG
             +-> PLL3 (480 MHz)  --> /6 --> UART_CLK_ROOT (80 MHz)
             +------------------------> PERCLK (定时器用，24 MHz)
```

每一级都是“选来源、分频、门控”。`clock_arm_hz()` 这类函数要从寄存器反推频率，内核的 `clk` 框架做的是同一件事。

本实验把 ARM 时钟设成 396 MHz：

- PLL1 = 24 MHz × `DIV_SELECT` / 2，取 66 得 792 MHz，再由 `CACRR` 二分频。
- 改 PLL1 之前，先让 CPU 改用 24 MHz 晶振（`CCSR` 的 `PLL1_SW_CLK_SEL`），改完再切回来。
- USB 下载时 Boot ROM 正在用 PLL3，所以只打开它，不重新配置。

### 串口的三件事

和点灯一样：时钟门控、引脚复用和电气属性、外设寄存器。新的一点是**输入选择**（`SELECT_INPUT`，也叫 daisy chain）：`UART1_RX` 可以从几个不同的 pad 进来，要告诉 UART1 用哪一个。

波特率公式（手册 55 章 “Binary Rate Multiplier”）：

```text
baud = ref / (16 × (UBMR + 1) / (UBIR + 1))
```

`ref` 是 UART 根时钟除以 `UFCR` 的 `RFDIV`。

## 步骤

```sh
just baremetal start 02-uart
```

本实验新增 `clock.c`、`uart.c`、`printf.c` 三个文件，`main.c` 已经写好。启动代码、链接脚本和头文件在 `labs/baremetal/lib/`，编译时自动取用；`work/` 里有同名文件时优先用你的。想继续用自己 01-led 的 `start.S`，就把它复制到 `work/`。

`lib/start.S` 比 01 的启动代码多做了几步（打开 SMP 位、让 TLB 和 cache 失效、关掉 MMU），读一遍，原因写在注释里。

1. `clock.c`：按上面的顺序配置时钟，再实现四个查询函数。`CCM_ANALOG` 的寄存器在每个地址之后还有 `_SET`（+4）和 `_CLR`（+8）两个别名。
2. `uart.c`：配置引脚，复位 UART1，设置波特率和帧格式，实现收发。
3. `printf.c`：实现 `printf`。裸机没有 C 库，格式解析要自己写。

先做 `uart.c` 再做 `printf.c`，出问题时容易定位。

## 检查

```sh
just baremetal check 02-uart
```

在 QEMU 里自己玩：

```sh
qemu-system-arm -M mcimx6ul-evk -display none -monitor none -serial stdio \
    -kernel labs/baremetal/02-uart/work/build/uart.elf
```

检查脚本看不出这些：

- QEMU 不模拟波特率：UBIR、UBMR 写错了字符照样能收发，脚本只能按寄存器值计算。
- QEMU 不模拟 PLL 锁定（LOCK 位恒为 1），漏掉等待也能过。
- QEMU 不模拟时钟门控、pad 属性，也不管引脚有没有接对。
- 时钟切换的顺序是否安全。顺序错了，真板子会直接停住。

## 上板

这一步只把程序放进内存，断电就恢复原样。参考答案只在 QEMU 里验证过。

1. 拨码拨到 USB 下载：`0 1 0 0 0 0 0 0`。`USB_TTL` 和 `USB_OTG` 两根线都接上。
2. 打开串口终端：

   ```sh
   just board console
   ```

3. 另开一个终端下载：

   ```sh
   just board usb-boot labs/baremetal/02-uart/work/build/uart.imx
   ```

记录打印出的 `ipg` 频率，和 QEMU 里的对比。不一样的话，是谁在之前改过它？

## 提示

<details>
<summary>提示 1：完全没有输出</summary>

按三关排查：`CCGR5` 里 UART1 的门控、两个 pad 的复用值、`UCR1.UARTEN` 和 `UCR2.TXEN`。QEMU 里加 `-d unimp -trace imx_serial_write` 可以看到每次写寄存器。

</details>

<details>
<summary>提示 2：有输出，但收不到输入</summary>

看输入选择寄存器 `IOMUXC_UART1_RX_DATA_SELECT_INPUT`，以及 `UCR3` 里的 `RXDMUXSEL` 位（手册说这个芯片上必须置 1）。

</details>

<details>
<summary>提示 3：真板子上是乱码</summary>

波特率不对。先确认 `clock_uart_hz()` 读出来是不是你以为的值，再核对 `RFDIV` 的编码：它不是直接写分频系数。

</details>

<details>
<summary>提示 4：printf 里 INT_MIN 打印错了</summary>

`-n` 对 `INT32_MIN` 会溢出。先转成无符号数再取负。

</details>

## 想一想

写进 `docs/notes/`：

1. 为什么只升到 396 MHz？看内核 `arch/arm/boot/dts/nxp/imx/imx6ull.dtsi` 里的 `operating-points`：528 MHz 需要多少电压？谁来调这个电压？
2. `%d` 传了一个 `uint32_t` 会被编译器拒绝，这个检查从哪来？（看 `lib/printf.h`。）
3. 现在的 `uart_getc` 让 CPU 空转等待。下一个实验的中断能怎么改进它？
4. 在内核里找到 `drivers/tty/serial/imx.c` 设置波特率的代码。它怎么选 `UBIR` 和 `UBMR`？
