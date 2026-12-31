# 16-hunt-request：找缺陷（六）

## 目标

拿到一个有缺陷的驱动，只有现象。定位、解释、修好，写下过程。要求和 [11-hunt-postbox](../11-hunt-postbox/README.md) 一样。

- 硬件：可选。
- 资料：前面实验用过的全部，以及 `Documentation/core-api/timekeeping.rst`。

## 动手前先想

1. 周期性出现的故障，周期本身能告诉你什么？
2. “在我的电脑上是好的”，电脑和板子在哪些方面不同？
3. 超时返回得比超时时间还快，可能是什么问题？

## 背景

### 驱动应有的行为

模块 `request.ko` 提供 `/dev/request`（接口见 `request.h`）。`ioctl(REQ_SUBMIT, {work_us, timeout_ms})` 把一件要做 `work_us` 微秒的工作交给（模拟的）设备并等它完成：

- 在 `timeout_ms` 内完成返回 0；
- 否则在时限到达时返回 `-ETIMEDOUT`。

`request-test submit <微秒> <毫秒> | steady <秒> | late` 在设备上做这些操作。

### 现象

每 4 秒多有一小段时间，几乎所有请求立刻超时。同一份代码在 PC 上从不出错。

复现：

```sh
insmod /modules/request.ko
request-test steady 10
```

### 分析记录

`work/analysis.md` 按模板写：现象、假设与排除、证据（命令和输出）、根因、修复、为什么别的工具没发现。参考答案的做完再看。

## 步骤

```sh
just debug start 16-hunt-request
just debug run 16-hunt-request
```

## 检查

```sh
just debug check 16-hunt-request
```

检查脚本连续 10 秒提交很快能完成的请求，要求没有一个失败；再在 5 秒内提交 20 个来不及完成的请求，要求每个都在 100 到 300 ms 之间超时；最后是卸载、泄漏、内核日志、`checkpatch.pl` 和 sparse。

检查脚本看不出这些：

- 你的分析对不对。
- 修法是否覆盖了所有类似的地方。
- 很长的超时和信号打断。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/16-hunt-request/work/build/` 里的。

## 提示

按顺序打开，一次一个。

<details>
<summary>提示 1：用哪类工具</summary>

需要看见驱动做决定时手里的数：动态打印、kprobe 或 kretprobe。

</details>

<details>
<summary>提示 2：看什么</summary>

先记录每次失败发生在开机后多久、提交后多久。两个数里哪个有规律？规律的数值是多少？

</details>

<details>
<summary>提示 3：怎样读</summary>

在决定超时的那一刻，把参与判断的每个值打印出来，和它们“应该是多少”逐个对比。

</details>

## 想一想

先完成分析，再回答。写进 `docs/notes/`：

1. 怎样写一个测试，让这个缺陷在开机后几秒内必然出现，而不靠碰运气？
2. `jiffies`、`ktime_get()`、`ktime_get_boottime()`、`ktime_get_real()` 各在什么时候用？系统时间被改动时哪些会跳？
3. 同一份代码要在 32 位和 64 位机器上运行时，代码审查应该留意什么？
