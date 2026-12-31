# 14-hunt-lookup：找缺陷（四）

## 目标

拿到一个有缺陷的驱动，只有现象。定位、解释、修好，写下过程。要求和 [11-hunt-postbox](../11-hunt-postbox/README.md) 一样。

- 硬件：可选。
- 资料：前面实验用过的全部，以及 `Documentation/RCU/whatisRCU.rst`。

## 动手前先想

1. “慢”有两种：CPU 忙不过来，和 CPU 在等。怎样一眼分开？
2. `perf` 按什么抽样？它能看见睡眠吗？
3. 读多写少的数据，设计上希望读者付出什么代价？

## 背景

### 驱动应有的行为

模块 `lookup.ko` 提供 `/dev/lookup`（接口见 `lookup.h`）：64 个键各对应一个值，读者用 RCU。

- `ioctl(LOOKUP_GET)` 查一个值。查询应当很快，不因为有人在更新而变慢。
- `ioctl(LOOKUP_UPDATE)` 换一个值；返回后查询必须得到新值。
- `ioctl(LOOKUP_STATS)` 返回查询和更新的次数。

`lookup-test get <键> | update <键> <值> | stats | run` 在设备上做这些操作。`run` 让一个进程做 300 次更新，同时另一个进程做 500 次查询，报告各用了多久。

### 现象

更新几百项要几秒，同时进行的查询也变慢，而 CPU 几乎空闲，`perf` 看不出热点。

复现：

```sh
insmod /modules/lookup.ko
head -n 1 /proc/stat; lookup-test run; head -n 1 /proc/stat
```

### 分析记录

`work/analysis.md` 按模板写：现象、假设与排除、证据（命令和输出）、根因、修复、为什么别的工具没发现。参考答案的做完再看。

## 步骤

```sh
just debug start 14-hunt-lookup
just debug run 14-hunt-lookup
```

## 检查

```sh
just debug check 14-hunt-lookup
```

检查脚本验证查询结果、更新后立即可见、统计次数，并要求 300 次更新和同时进行的 500 次查询各在 1000 ms 内，最后是卸载、泄漏、内核日志、`checkpatch.pl` 和 sparse。

检查脚本看不出这些：

- 你的分析对不对。
- RCU 的用法是否正确：单核上读者几乎不会正好撞上释放。提早释放旧条目的实现多半能通过。
- 时间阈值按 QEMU 定。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/14-hunt-lookup/work/build/` 里的。

## 提示

按顺序打开，一次一个。

<details>
<summary>提示 1：用哪类工具</summary>

CPU 空闲说明时间花在睡眠上。用能看到睡眠的工具：阻塞任务的栈、跟踪器的函数耗时、调度事件。

</details>

<details>
<summary>提示 2：看什么</summary>

慢的时候，每个进程睡在哪里？等的东西要多久才会来？

</details>

<details>
<summary>提示 3：怎样读</summary>

把一次慢操作的耗时乘以次数，和测到的总时间对一对。然后问：这段等待期间，谁还被一起拖住了，为什么？

</details>

## 想一想

写进 `docs/notes/`：

1. 本内核的 `HZ` 是多少？宽限期的长短和它有什么关系？`rcupdate.rcu_expedited=1` 改变什么？代价是什么？
2. 更新非常频繁时，你的修法里还没回收的旧对象会怎样？读 `Documentation/RCU/checklist.rst` 里关于更新速率的部分。
3. 哪些场合写者必须等宽限期结束？
