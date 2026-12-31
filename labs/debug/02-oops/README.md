# 02-oops：读懂内核崩溃信息

## 目标

给五个不同原因的 oops，把每一个还原到出错的源码行。做完后你应该能说清：oops 里每一段是什么；`PC`、`LR` 和调用栈怎样对应到函数；地址本身能告诉你什么；模块里的地址怎样解析，内联函数怎样找出来。

- 硬件：可选。
- 资料：内核源码 `Documentation/admin-guide/bug-hunting.rst`、`Documentation/admin-guide/tainted-kernels.rst`、`scripts/decode_stacktrace.sh`、`scripts/faddr2line`、`include/linux/poison.h`、`include/linux/err.h`。

## 动手前先想

1. 解引用空指针时，报出的出错地址一定是 0 吗？
2. 模块每次加载的位置可能不同。崩溃信息里写什么，才能在事后对上源码？
3. 一个 `static inline` 函数里出错，调用栈上会有它吗？
4. oops 之后系统还在运行。能信任它吗？

## 背景

### oops 的组成

本板的内核上，一次空指针写大致长这样（节选）：

```text
8<--- cut here ---
Unhandled fault: page domain fault (0x81b) at 0x0000001c
Internal error: : 81b [#1] SMP ARM
Modules linked in: crash(O)
CPU: 0 UID: 0 PID: 74 Comm: sh Tainted: G           O        6.18.71 #1 PREEMPT
PC is at some_function+0x14/0x20 [crash]
LR is at its_caller+0x5c/0x68 [crash]
pc : [<bf000014>]    lr : [<bf0001a0>]    psr: a0010013
r3 : 00000000  r2 : 00000064  r1 : ffffffff  r0 : ffffffff
Call trace:
 some_function [crash] from its_caller+0x5c/0x68 [crash]
 its_caller [crash] from trigger_write+0x58/0x8c [crash]
 ...
Code: e59f3010 e5933000 e5933000 e92d4000 (e583001c)
---[ end trace 0000000000000000 ]---
```

| 部分 | 含义 |
| --- | --- |
| 第一行 | 哪种异常、出错的虚拟地址。访问用户空间地址（包括接近 0 的地址）时本内核报 `page domain fault`（PAN 生效），访问内核地址报 `Unable to handle kernel paging request` |
| `[#1]` | 第几次 oops。只有第一次可靠，后面的可能是它的后果 |
| `Comm` / `PID` | 崩溃时的当前进程 |
| `Tainted` | 污染标记：`O` 加载过树外模块，`D` 已经死过一次，`W` 有过警告 |
| `PC is at f+0x14/0x20` | 出错指令在 `f` 内偏移 0x14，`f` 共 0x20 字节 |
| `LR` | 最近一次调用的返回地址，指向调用之后的下一条指令 |
| `Call trace` | 本内核用 `CONFIG_UNWINDER_ARM`，靠 `.ARM.exidx` 里的展开表回溯，不需要帧指针 |
| `Code` | 出错处的机器码，括号里是出错的那条。`scripts/decodecode` 能反汇编 |

杀掉出错进程后内核继续运行（`panic_on_oops=0`），但出错时持有的锁和引用不会归还。

### 从偏移到行号

`函数+偏移` 配上**带调试信息**的目标文件就能解析：

```sh
CROSS_COMPILE=arm-none-eabi- bash scripts/faddr2line crash.ko some_function+0x14/0x20
```

内联函数会列出多层。内置代码用 `vmlinux`，模块用 `.ko`。initramfs 里的模块已经 `strip -g` 过，没有行号；要用 `<变体>/build/support/crash.ko`。

整段日志一起解析用 `scripts/decode_stacktrace.sh <vmlinux> auto <模块目录>`，它从标准输入读日志。`vmlinux` 在 `src/build-linux-trace/`。

它有一个局限：可重定位的 `.ko` 里每个代码段的地址都从 0 开始，脚本不区分段。放进 `.text.unlikely`、`.init.text` 的函数可能被解析到别处，这时用 `faddr2line`。

### 地址本身的线索

| 出错地址 | 常见原因 |
| --- | --- |
| 很小的数 | 空指针结构体的某个成员，地址就是成员偏移（`gdb` 的 `ptype /o`） |
| `0x100`、`0x122` 附近 | 链表节点删除后又被使用（`LIST_POISON1`、`LIST_POISON2`） |
| 接近 `0xffffffff` | 把 `ERR_PTR()` 当指针用了 |
| `0x6b6b6b6b` 附近 | 释放后使用（开了 SLUB 毒化时） |
| `PC is at 0x0` | 调用了空函数指针，要看 `LR` |

## 步骤

```sh
just debug start 02-oops
```

`support/crash.c` 是给定的：往 `/sys/kernel/debug/crash/trigger` 写 1 到 5，各触发一个缺陷。

1. 启动，逐个触发，保存日志：

   ```sh
   just debug run 02-oops
   ```

   ```sh
   insmod /modules/crash.ko
   sh -c 'echo 1 >/sys/kernel/debug/crash/trigger'
   dmesg
   ```

   用 `sh -c` 是因为出错的进程会被杀掉：直接 `echo` 会杀掉你正在用的 shell。把日志从终端复制到一个文件里。

2. 写 `work/decode.sh`：从标准输入读 oops 日志，两个参数是 `vmlinux` 和模块目录，输出带文件名和行号的回溯。
3. 填 `work/answers.txt`。先自己读 oops 和源码判断，再用工具验证。

## 检查

```sh
just debug check 02-oops
```

检查脚本依次触发五个缺陷，用你的 `decode.sh` 解析日志，要求输出里出现出错行；答案里的函数名、行号、成员名和错误码在运行时从 `crash.ko` 的调试信息推算，不是写死的。

两点约定：出错语句在内联函数里时，函数名填内联函数；第 3 个缺陷填做出调用的那个函数和调用所在行。`LR` 指向调用的下一条指令，解析出的行号可能落在下一行。

检查脚本看不出你是怎么得到答案的。直接读 `crash.c` 也能猜对，那就什么都没学到。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/02-oops/work/build/` 里的。串口上能直接看到完整的 oops。

## 提示

<details>
<summary>提示 1：<code>decode_stacktrace.sh</code> 输出里模块函数没有行号</summary>

看它的警告。第三个参数指向的目录里要有未剥离的 `crash.ko`。

</details>

<details>
<summary>提示 2：第 2 个缺陷的出错地址是 <code>0x10c</code></summary>

减去成员偏移后是多少？在 `include/linux/poison.h` 里找这个数。

</details>

<details>
<summary>提示 3：第 3 个缺陷的调用栈里看不到出错的函数</summary>

`PC` 是 0，展开器从 `LR` 所在的函数开始。`LR is at` 那一行就是答案。

</details>

## 想一想

写进 `docs/notes/`：

1. 找出第 5 个缺陷的 `Code:` 行，用 `scripts/decodecode` 反汇编。`BUG_ON()` 在 ARM 上编译成什么指令？异常处理怎么知道这是 `BUG` 而不是别的未定义指令？（见 `arch/arm/include/asm/bug.h`。）
2. 把 `panic_on_oops` 设为 1 再触发一次。产品设备上应该选哪个值？配合看门狗呢？
3. 读 `arch/arm/kernel/unwind.c` 开头。如果内核改用 `CONFIG_UNWINDER_FRAME_POINTER`，会多付出什么？
