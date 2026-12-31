# 05-perf：用采样找热点

## 目标

一个结果正确但很慢的驱动，不许靠猜，用 `perf` 找出时间花在哪里，改掉后再测。做完后你应该能说清：采样分析的原理和盲区；`Self` 和 `Children` 两列的区别；为什么要先量再改，改完一个再量。

- 硬件：可选。
- 资料：内核源码 `tools/perf/Documentation/`（`perf-record.txt`、`perf-report.txt`、`perf-top.txt`、`perf-stat.txt`）、`Documentation/admin-guide/perf-security.rst`、`include/linux/hashtable.h`。

## 动手前先想

1. 每秒中断 4000 次、记下当时在执行哪条指令，凭什么能说明时间花在哪里？什么情况下它会说错？
2. 报告里最热的函数是 `memcpy`。该改的是 `memcpy` 吗？
3. 两处代码分别占 60% 和 39%。优化掉第一处后，整体能快多少？第二处的占比变成多少？

## 背景

### 采样

`perf record` 让一个事件每累积若干次就产生一次中断，中断里记下程序计数器和（加 `-g` 时）调用栈。事后按函数统计样本数。它是统计结果：很短、很少执行的代码可能一个样本都没有。

事件可以是硬件计数器（`cycles`、`instructions`、`cache-misses`），也可以是内核的软件时钟 `cpu-clock`。**QEMU 的这块板子没有接 PMU 中断，`-e cycles` 采不到任何样本，要用 `-e cpu-clock`。** 真板上两个都能用。

32 位 ARM 没有不可屏蔽的采样中断：关中断区间里的时间会记到重新开中断的那一行上。看到 `_raw_spin_unlock_irqrestore` 特别热时要想到这一点。

### 读报告

```sh
perf record -e cpu-clock -a -g -o /tmp/perf.data -- 要测的命令
perf report -i /tmp/perf.data --stdio
perf report -i /tmp/perf.data --stdio --no-children --percent-limit 5
```

| 列 | 含义 |
| --- | --- |
| `Self` | 样本落在这个函数自己的代码里 |
| `Children` | 加上它调用的函数 |
| `Shared Object` | `[kernel.kallsyms]`、模块名或用户程序 |

`Self` 高的函数是实际在烧 CPU 的地方；顺着调用链往上看，找出是谁、为什么调它这么多次。

内核和模块的符号来自 `/proc/kallsyms`。用户态的调用栈在 32 位 ARM 的 GCC 代码上不可靠（没有帧指针约定），本实验只看内核部分。

其他常用命令：`perf stat <命令>` 只计数不采样；`perf top` 实时看；`perf list` 列出事件。

### 火焰图（可选，不检查）

在板上 `perf script -i /tmp/perf.data > out.perf`，把文件拷到电脑上：

```sh
stackcollapse-perf.pl out.perf | flamegraph.pl > flame.svg
```

两个脚本在 `nix develop .#kernel` 里。

### 本实验的对象

模块 `scan.ko` 提供 `/dev/scan`，接口见 `scan.h`：一个请求把 64 KiB 文本转成小写并按块加权求和，再查 4096 次表。`scan-test verify` 和用户态的同样算法比对结果，`scan-test bench` 测 20 个请求的时间。结果是对的，只是慢。

## 步骤

```sh
just debug start 05-perf
just debug run 05-perf
```

1. 先量：

   ```sh
   insmod /modules/scan.ko
   scan-test verify
   scan-test bench
   ```

2. 写 `work/scripts/profile`：用带调用链的 `perf record` 记录 `scan-test bench`，打印报告。
3. 读报告，在 `work/answers.txt` 写下最热的那处在 `scan.c` 的哪个函数里。
4. 改掉它，再量、再看报告，写下第二个。
5. 改掉第二个。结果必须还是对的。

## 检查

```sh
just debug check 05-perf
```

检查脚本比对结果、运行 `profile` 看报告里有没有本驱动的函数、核对 `answers.txt`，并要求 `scan-test bench` 不超过 300 ms。原始代码大约要 2 s，只改一处也过不了。

检查脚本看不出这些：

- 你是量出来的还是读代码猜出来的。
- 快是靠什么得来的。把结果缓存起来直接返回也能通过时间要求。
- 时间阈值是按 QEMU 定的，和板上性能没有关系。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/05-perf/work/build/` 里的。板上可以用硬件事件：

```sh
perf stat -e cycles,instructions,cache-misses scan-test bench
perf record -e cycles -a -g -o /tmp/perf.data -- scan-test bench
```

对比哈希表和线性查找在缓存缺失上的差别。

## 提示

<details>
<summary>提示 1：最热的是一个不在 <code>scan.c</code> 里的函数</summary>

看它的调用链：谁调用了它？在循环的什么位置？

</details>

<details>
<summary>提示 2：改完第一处还是超时</summary>

再采一次样。占比会重新分配。

</details>

<details>
<summary>提示 3：查找怎么改快</summary>

`DEFINE_HASHTABLE()`、`hash_add()`、`hash_for_each_possible()`。

</details>

## 想一想

写进 `docs/notes/`：

1. 编译器为什么没有把循环条件里的 `strlen()` 提到循环外面？
2. 用 `-F 100` 和 `-F 10000` 各采一次。样本数、开销、结论有什么变化？
3. 同一个问题用 `function_graph`（见 [03-ftrace](../03-ftrace/README.md)）能看出来吗？两种工具各自什么时候更合适？
