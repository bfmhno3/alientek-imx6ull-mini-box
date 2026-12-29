# 03-irq：异常和 GIC

## 目标

建立异常向量表，配置 GICv2，让 KEY0 通过中断控制 LED；程序跑飞时能打印出事的地址。做完后你应该能说清：按下按键到 C 处理函数执行，中间经过了哪几级。

- 硬件：开发板、USB Type-C 线。没有板子也能完成 QEMU 部分。
- 资料：ARMv7-A 架构手册 B1.8（异常处理），GICv2 架构手册第 3、4 章，参考手册 3.2 节（中断号）和第 28 章（GPIO）。

## 动手前先想

1. 中断可能发生在任意两条指令之间。处理函数返回前，哪些寄存器必须原样放回？
2. AAPCS 规定 C 函数可以随便改哪些寄存器？汇编入口需要保存全部寄存器吗？
3. 按键中断的标志在 GPIO 里清一次，在 GIC 里还要做什么？

## 背景

### 从引脚到 C 函数

```text
KEY0 下降沿 -> GPIO1 (ISR 置位，IMR 放行) -> GIC 分发器 -> CPU 接口 -> IRQ 异常
           -> VBAR + 0x18 -> irq_entry -> irq_dispatch() -> key_handler()
```

每一级都有自己的开关，少开一个就什么都不发生。GIC 的中断号分三段：0–15 是软件中断，16–31 是每核私有中断，32 起是外设中断（SPI）。参考手册给的是 SPI 号，加 32 才是 GIC 中断号。GPIO1 的 16–31 号引脚共用 SPI 67，也就是 99。

### 异常模式

进入异常时，CPU 切换模式、把返回地址放进这个模式自己的 `lr`，原来的 `CPSR` 存进 `SPSR`。每个模式有自己的 `sp`，所以用之前必须先设好。

`lr` 里的值不是出事指令本身的地址：

| 异常 | 指令地址 |
| --- | --- |
| 未定义指令 | `lr - 4` |
| 预取中止 | `lr - 4` |
| 数据中止 | `lr - 8` |
| IRQ（返回到） | `lr - 4` |

### 向量表

`VBAR` 指向一张 8 项的表，每项一条指令，通常是跳转。`VBAR` 的低 5 位被忽略，所以表必须 32 字节对齐。

## 步骤

```sh
just baremetal start 03-irq
```

本实验新增 `vectors.S`、`exceptions.c`、`gic.c` 和接口 `lib/irq.h`，`main.c` 里还要写按键部分。时钟、串口、`printf` 默认用 `lib/` 的版本；想用自己 02-uart 的代码，把它复制到 `work/`。

1. `vectors.S`：填好向量表，修正各入口的 `lr`，写 `irq_entry`。
2. `exceptions.c`：设 `VBAR` 和三个异常模式的栈。打印函数已经写好。
3. `gic.c`：实现 `gic_init`、`gic_enable`、`irq_dispatch`。
4. `main.c`：配置 KEY0（复用、上拉、下降沿），写处理函数，填对中断号。

建议先做 1、2 步：在串口输入 `u` 能看到异常报告，之后调中断时出了错就有线索。

## 检查

```sh
just baremetal check 03-irq
```

脚本通过 QEMU 的测试接口模拟按键，再分别输入 `u` 和 `a` 触发两种异常。`a` 做的是一次非对齐的 `ldm`，MMU 关闭时必然触发对齐异常。

检查脚本看不出这些：

- 按键抖动。真板子上按一次可能计数好几次，下一个实验之后可以处理它。
- pad 的上拉是否打开：QEMU 里引脚电平完全由脚本决定。
- 缺少内存屏障之类的时序问题。
- `irq_entry` 漏存寄存器：主循环里恰好没用到时不会出错。

## 上板

这一步只把程序放进内存。参考答案只在 QEMU 里验证过。

1. 拨码拨到 USB 下载：`0 1 0 0 0 0 0 0`。
2. 一个终端运行 `just board console`，另一个终端运行：

   ```sh
   just board usb-boot labs/baremetal/03-irq/work/build/irq.imx
   ```

3. 按 KEY0，数一数按一次打印几次。再输入 `u` 和 `a`。

## 提示

<details>
<summary>提示 1：按键没有任何反应</summary>

从源头查：读 `GPIO1_ISR` 看位 18 有没有置位；再看 GIC 的 `GICD_ISPENDR3`（ID 99 在第 3 个字）；最后看 `CPSR` 的 I 位。哪一级断了就查哪一级的开关。

</details>

<details>
<summary>提示 2：只有第一次按键有反应</summary>

处理函数没清 `GPIO1_ISR`，或者 `irq_dispatch` 没写 `GICC_EOIR`。两者缺一个，表现分别是什么？

</details>

<details>
<summary>提示 3：中断一来就死机</summary>

检查 IRQ 模式的 `sp` 是否设了，以及 `irq_entry` 的返回指令：要同时恢复 `pc` 和 `CPSR`（`ldm` 带 `^`）。

</details>

<details>
<summary>提示 4：设栈指针时怎么切模式</summary>

`cps #mode` 指令。各模式号见 ARMv7-A 架构手册 B1.3.1。用内联汇编时注意 `lr` 也是分模式的，别让编译器把操作数放在里面。

</details>

## 想一想

写进 `docs/notes/`：

1. 本实验不支持中断嵌套。要支持的话，`irq_entry` 得多做什么？
2. `presses` 为什么要加 `volatile`？主循环里“读次数、打印”和中断同时发生会怎样？
3. 边沿触发和电平触发的中断，在 `EOIR` 之前清源头的要求有何不同？
4. 对照内核的 `arch/arm/kernel/entry-armv.S` 和 `drivers/irqchip/irq-gic.c`，找出对应你这三个函数的代码。
