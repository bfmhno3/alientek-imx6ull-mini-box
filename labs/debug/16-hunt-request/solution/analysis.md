# 分析记录

以下输出来自 QEMU（`mcimx6ul-evk`，`trace` 内核），数值每次不同。

## 现象

大部分请求正常，每隔 4 秒多有约 0.4 秒，几乎所有请求立刻返回 `ETIMEDOUT`。

```text
# request-test steady 10
at 4203 ms: Connection timed out after 0 ms
at 4218 ms: Connection timed out after 0 ms
at 4230 ms: Connection timed out after 1 ms
fail: 78 of 760 requests failed
```

## 假设与排除

| 假设 | 怎么查 | 结果 |
| --- | --- | --- |
| 设备偶尔很慢 | 超时发生在提交后多久 | 排除：0 ms 就超时，根本没等 |
| 睡眠函数睡过头 | 同上 | 排除 |
| 某个周期性任务干扰 | 出错的周期和谁对得上 | 周期约 4.29 s，不像任何任务的周期，像 $2^{32}$ ns |
| 时间计算本身错了 | 打印判断超时时的两个值 | 成立 |

## 证据

在判断超时的地方临时加一行 `pr_info_ratelimited()`，打印 `now`、`deadline` 和 `ktime_get_ns()`：

```text
now 4202711166 deadline 307729495, uptime 4202814958 ns
now 4217889125 deadline 322920787, uptime 4217910708 ns
...
now 4286958541 deadline 391988370, uptime 4286985291 ns
now 3902698746 deadline 7728617,   uptime 8197692000 ns
```

出错时 `deadline` 是一个很小的数。第一行：4.2027 s 加 0.4 s 应是 4.6027 s，即 4602711166 ns，减去 $2^{32} = 4294967296$ 得 307743870，和打印的 `deadline` 吻合。最后一行 `now` 也小于真正的开机时间，差正好是 $2^{32}$。

## 根因

`request_wait()` 用 `unsigned long` 保存纳秒时间。32 位 ARM 上它只有 32 位，`ktime_get_ns()` 每约 4.29 s 回绕一次。当“现在 + 超时”跨过回绕点时，`deadline` 变得很小，`now > deadline` 立刻成立。窗口长度等于超时时间，所以 400 ms 超时时约 9% 的请求受影响。在 64 位 PC 上 `unsigned long` 有 64 位，同一份代码永远不出错。

反过来，如果回绕发生在等待途中，`now` 变小而 `deadline` 还很大，超时会迟迟不生效。

## 修复

时间用 64 位保存和比较：`ktime_t deadline = ktime_add_ms(ktime_get(), timeout_ms)`，`ktime_after(ktime_get(), deadline)`。也可以用 `u64`，或让设备用中断完成、用 `wait_for_completion_timeout()` 等待，由内核处理时间。

修复后：

```text
# request-test steady 10; request-test late
pass: none of the requests failed
pass: each times out after 100 to 300 ms
```

## 为什么别的工具没发现

- 编译器允许把 64 位赋给 32 位；默认的警告级别不报。`-Wconversion` 能指出，但内核不开。
- sparse、checkpatch 不检查取值范围。
- KASAN、lockdep、KCSAN 与此无关。
- 只在开机超过 4 秒后、按固定周期出现；短时间的功能测试很容易碰不上。内核对 `jiffies` 有 `time_after()` 和开机 5 分钟后回绕的 `INITIAL_JIFFIES`，对自己存的纳秒数没有类似的保护。
