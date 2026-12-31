# 03-ftrace：tracepoint 和 ftrace

## 目标

给一个模块加跟踪点，然后只用 tracefs 回答四个问题：一次处理走了哪些函数、哪类任务最慢、谁提交了某类任务、哪里关中断最久。做完后你应该能说清：tracepoint 和 `printk` 的区别；`function_graph`、事件触发器、`hist` 和延迟跟踪器各回答什么问题；不启用时它们花多少代价。

- 硬件：可选。
- 资料：内核源码 `Documentation/trace/ftrace.rst`、`Documentation/trace/events.rst`、`Documentation/trace/tracepoints.rst`、`Documentation/trace/histogram.rst`、`samples/trace_events/`。

## 动手前先想

1. 一个每秒触发十万次的路径，用 `printk` 观察会发生什么？
2. “平均耗时 50 µs”能掩盖什么？想看到什么样的数据？
3. 系统偶尔有几毫秒不响应中断。靠在代码里加打印能找到吗？
4. 跟踪点编译进内核但没人用时，代价是多少？

## 背景

### tracefs

ftrace 的控制接口是一组文件，挂在 `/sys/kernel/tracing`：

```sh
mount -t tracefs none /sys/kernel/tracing
```

| 文件 | 作用 |
| --- | --- |
| `current_tracer` | 当前跟踪器，`nop` 表示没有 |
| `available_tracers` | 内核编进了哪些 |
| `trace` / `trace_pipe` | 读缓冲区；`trace_pipe` 读走即删、阻塞等待 |
| `set_graph_function`、`set_ftrace_filter` | 只跟踪这些函数 |
| `events/<系统>/<事件>/enable`、`filter`、`trigger`、`format` | 事件 |
| `options/` | 跟踪器的开关 |
| `synthetic_events` | 定义自己拼出来的事件 |

### tracepoint

`TRACE_EVENT()` 在头文件里描述一个事件：参数、记录里存什么、怎么打印。代码里调用 `trace_<名字>()`。没启用时它是一条打过补丁的跳转，几乎没有代价；启用后记录以二进制写进每个 CPU 的环形缓冲区，读的时候才格式化，所以比 `printk` 轻得多。perf、eBPF 用的是同一批跟踪点。

模块里定义跟踪点需要三处配合：头文件（见 `samples/trace_events/trace-events-sample.h`）、某一个 `.c` 里 `#define CREATE_TRACE_POINTS` 后再包含它、`Makefile` 里让 `<trace/define_trace.h>` 能找到这个头文件（本实验已给好）。

### 几种工具

| 问题 | 工具 |
| --- | --- |
| 这个函数调了谁，各花多久 | `function_graph` 加 `set_graph_function` |
| 两个事件之间隔多久，按某个字段汇总 | 事件触发器 `hist`，配合合成事件 |
| 某个条件出现时是从哪里调来的 | `stacktrace` 触发器加过滤条件 |
| 最长的关中断、关抢占、唤醒延迟 | `irqsoff`、`preemptoff`、`wakeup` 跟踪器 |

`hist` 的思路：第一个事件按键（这里是任务号）存下时间戳；第二个事件按同一个键取出来算差值，并用 `onmatch().trace()` 发出合成事件；合成事件上再挂一个按长度分组的 `hist`。见 `histogram.rst` 里 “Inter-event hist triggers”。

延迟跟踪器只保留见过的最长一次（`tracing_max_latency`）。它默认同时记录区间内的每个函数调用，这本身会拖慢被测的代码，`options/function-trace` 可以关掉。

### 要实现的行为

模块 `jobs.ko`：往 `/sys/kernel/debug/jobs/submit` 写一个数，就排进这么多个长度不同的任务，工作队列依次处理，全部完成后 `write` 返回。`jobs/stats` 按长度给出任务数、平均和最大耗时。处理逻辑已经给好，你要做两件事。

加三个跟踪点（系统名 `jobs`）：

| 事件 | 字段 | 位置 |
| --- | --- | --- |
| `job_queue` | `id`、`len` | 提交者把任务交给工作队列时 |
| `job_start` | `id`、`len` | 工作线程开始处理时 |
| `job_done` | `id`、`len`、`ret` | 处理完时 |

写四个在板子上运行的脚本（`work/scripts/`），每个自己提交任务、打印结果，结束时把 tracefs 恢复原状（跟踪器回到 `nop`，过滤器、触发器、合成事件清掉）：

| 脚本 | 打印什么 |
| --- | --- |
| `t-graph` | 只有 `jobs_process()` 及其子函数的调用图 |
| `t-hist` | 按 `len` 分组的 start→done 延迟（`hist` 输出里同时有次数和总延迟） |
| `t-stack` | 最大 `len` 的任务被提交时的调用栈 |
| `t-irqsoff` | 处理任务期间最长的关中断区间 |

## 步骤

```sh
just debug start 03-ftrace
```

先做跟踪点，再在终端里手工试通每组命令，最后抄进脚本。

```sh
just debug run 03-ftrace
```

```sh
mount -t tracefs none /sys/kernel/tracing
cd /sys/kernel/tracing
insmod /modules/jobs.ko
ls events/jobs
echo 1 >events/jobs/enable
echo 20 >/sys/kernel/debug/jobs/submit
cat trace
cat /sys/kernel/debug/jobs/stats
t-graph                          # your scripts are in /bin
```

## 检查

```sh
just debug check 03-ftrace
```

检查脚本核对事件的字段和触发次数，运行四个脚本，看调用图里是否只有 `jobs_process` 的子树、`hist` 里最慢的长度是否和 `stats` 一致、栈里有没有提交路径、`irqsoff` 是否抓到了关中断区，最后确认 tracefs 已恢复，再做卸载、泄漏和代码检查。

检查脚本看不出这些：

- 脚本用的是不是题目指定的机制。比如从 `stats` 抄一份直方图的样子也能通过。
- 跟踪点放的位置是否合适（字段和次数对了就通过）。
- 时间数值。QEMU 的耗时和真机完全不同，只有相对大小有意义。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/03-ftrace/work/build/` 里的。脚本在板上的 `/bin/` 里。对比板上和 QEMU 的 `t-irqsoff` 结果，看看除了 `jobs_commit` 还有什么关中断很久。

## 提示

<details>
<summary>提示 1：编译时找不到跟踪头文件，或 <code>trace_job_start</code> 未定义</summary>

`CREATE_TRACE_POINTS` 只能在一个 `.c` 里定义，且在包含头文件之前。头文件末尾的 `TRACE_INCLUDE_PATH`、`TRACE_INCLUDE_FILE` 和 include guard 之外的那行 `#include <trace/define_trace.h>` 缺一不可。

</details>

<details>
<summary>提示 2：往 <code>trigger</code> 写东西报 <code>Invalid argument</code></summary>

`cat error_log`（在 `/sys/kernel/tracing` 下）会指出错在哪个字符。合成事件要先定义，引用它的触发器才能写进去。

</details>

<details>
<summary>提示 3：删合成事件时 <code>Device or resource busy</code></summary>

还有触发器引用着它。按建立的相反顺序删；删触发器是在同样的内容前加 `!`。

</details>

<details>
<summary>提示 4：<code>irqsoff</code> 的报告巨长，延迟比预想的大很多</summary>

区间里的每个函数调用都被记录了。看 `options/function-trace`。

</details>

## 想一想

写进 `docs/notes/`：

1. 看 `events/jobs/job_done/format`。记录在环形缓冲区里占多少字节？换成 `trace_printk()` 会多付出什么？
2. `t-graph` 里能看到中断处理函数插在中间吗？`options/funcgraph-irqs` 是做什么的？测出的函数耗时包含这些中断吗？
3. 把 `irqsoff` 换成 `preemptirqsoff` 再跑一次，结果有什么不同？对实时性要求高的产品，哪个数更重要？
