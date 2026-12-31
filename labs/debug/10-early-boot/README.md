# 10-early-boot：串口没有一个字时怎么办

## 目标

一块“上电后毫无反应”的板子，不靠猜，找出内核停在哪里、为什么停、以及为什么连出错信息都看不到，然后修好设备树。做完后你应该能说清：正常的控制台出现之前，内核的输出去了哪里；`earlycon` 是什么；没有任何输出时怎样用调试器看内核日志。

- 硬件：可选。
- 资料：内核源码 `Documentation/admin-guide/kernel-parameters.txt`（`earlycon`、`keep_bootcon`）、`Documentation/process/debugging/gdb-kernel-debugging.rst`、`drivers/tty/serial/imx_earlycon.c`、`init/calibrate.c`、`drivers/clocksource/timer-probe.c`。

## 动手前先想

1. 从内核第一条指令到 `/dev/ttymxc0` 可用，中间很长一段。这期间的 `printk` 去哪儿了？
2. “没有输出”可能是哪几种完全不同的情况？怎样把它们分开？
3. 内核凭什么决定控制台是哪个串口？
4. 处理器没停，只是在某处空转。外面怎样看出它在哪？

## 背景

### 控制台是怎样出现的

`printk` 从第一行起就写进内存里的日志缓冲区，但要有控制台驱动注册之后才有东西被送到硬件。串口驱动在设备模型起来之后才探测，在那之前出事，串口上一个字都没有。

`earlycon` 是一个极简的、只会轮询发送的控制台，解析命令行时就启动。两种写法：

```text
earlycon                              按设备树 /chosen/stdout-path 找串口
earlycon=ec_imx6q,0x02020000          直接给驱动名和寄存器地址
```

正式控制台注册时，早期控制台会被关掉。`keep_bootcon` 让它留着。`console=ttymxc0,115200` 按名字选正式控制台；名字里的编号来自设备树 `aliases` 里的 `serialN`。

### 不靠串口看日志

日志缓冲区在内存里，停住处理器就能读。板上用 JTAG，QEMU 里用它的 GDB 桩，用法一样：连上、看在哪、读日志。`scripts/gdb` 的 `lx-dmesg` 直接打印缓冲区。连上时处理器停在哪就是哪，不需要断点。

### 本实验的对象

`skeleton/dts/lab.dts` 在正确的板级设备树上改坏了三处。用平常的命令行启动，串口上什么都没有。

### 要做的事

| 产物 | 内容 |
| --- | --- |
| `bootargs` | 一行内核命令行，让**坏**板子也能在串口上看到启动日志 |
| `early.gdb` | 连上调试器后打印 `early: stuck in <函数>` 和内核日志，不依赖串口 |
| `dts/lab.dts` | 三处错误全部改回来 |
| `answers.txt` | 停在哪个函数、缺了哪个设备、坏板子上 USB_TTL 口叫什么名字 |

## 步骤

```sh
just debug start 10-early-boot
just debug run 10-early-boot          # 什么都没有。Ctrl-a x 退出
```

先不要读 `lab.dts`，从现象查起。命令行可以用环境变量追加：

```sh
bootargs='earlycon=...' just debug run 10-early-boot
```

用调试器：终端 1 启动并打开 GDB 桩，终端 2 连上去。

```sh
just debug run 10-early-boot work -s      # 终端 1
just debug gdb 10-early-boot              # 终端 2
(gdb) bt
(gdb) lx-dmesg
(gdb) source ../early.gdb
```

## 检查

```sh
just debug check 10-early-boot
```

检查脚本自己把设备树重新弄坏（所以你修好之后，`bootargs` 和 `early.gdb` 仍然被测试），用你的 `bootargs` 启动它看日志，用你的 `early.gdb` 连上去；然后检查你的 `lab.dts` 三处是否恢复、能否用平常的命令行进 shell；最后核对答案。

检查脚本看不出这些：

- 你是先查现象还是直接读 `lab.dts` 的。后者学不到东西。
- `bootargs` 在别的坏法下是否还有用。
- JTAG：QEMU 的 GDB 桩不需要 OpenOCD、不会被看门狗复位、也没有时钟和引脚问题。

## 上板

参考答案只在 QEMU 里验证过，下面的步骤没有在板上试过。

坏设备树只经 TFTP 装进内存启动（见 [03-initramfs](../../linux/03-initramfs/README.md)），不要写进卡。`zImage` 用 `src/build-linux-trace/arch/arm/boot/zImage`。JTAG：

```sh
just board jtag <接口>                    # 启动 OpenOCD
```

另一个终端用同一个 GDB 连 `:3333`（`target extended-remote :3333`），之后同样 `bt`、`lx-dmesg`。注意看门狗：停住处理器后它可能复位板子。

## 提示

<details>
<summary>提示 1：加了 <code>earlycon</code> 还是什么都没有</summary>

不带参数的 `earlycon` 从设备树里找串口。设备树里有没有告诉它？换成带地址的写法，地址从参考手册或设备树的 `serial@...` 节点找。

</details>

<details>
<summary>提示 2：日志打到一半就没了</summary>

两种原因看起来一样：内核真的停了，或者早期控制台被关了。`keep_bootcon` 之后有没有变化？再用调试器确认处理器在哪。

</details>

<details>
<summary>提示 3：知道停在哪个函数了</summary>

那个循环在等什么变化？谁负责让它变化？看日志里在它之前的告警。

</details>

<details>
<summary>提示 4：修好定时器后还是没有输出</summary>

系统很可能已经在跑了。`console=ttymxc0` 指的是哪个寄存器地址的串口？日志里 `ttymxc` 开头的行怎么说？

</details>

## 想一想

写进 `docs/notes/`：

1. 比 `earlycon` 更早出错（解压内核时、打开 MMU 前后）怎么办？看 `CONFIG_DEBUG_LL` 和 `earlyprintk`。
2. ARM 架构定时器（`arm,armv7-timer`）在本芯片的设备树里是 `disabled` 的。为什么 i.MX6UL 用 GPT 而不用它？
3. 如果内核是在更早的地方 `panic` 了，串口同样没有字。只凭 `lx-dmesg`，两种情况有什么区别？
