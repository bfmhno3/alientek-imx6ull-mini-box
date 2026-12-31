# 分析记录

以下输出来自 QEMU（`mcimx6ul-evk`，`trace` 内核），数值每次不同。

## 现象

300 次更新要几秒，同时进行的查询也一样慢。CPU 几乎空闲。

```text
# head -n 1 /proc/stat; lookup-test run; head -n 1 /proc/stat
cpu  9 0 360 40 0 0 0 0 0 0
updates: 4380 ms
pass: every update is seen right after it
lookups: 4561 ms
pass: the statistics count every call
cpu  14 0 371 438 0 0 0 0 0 0
```

约 450 个节拍里有 400 个是空闲。

## 假设与排除

| 假设 | 怎么查 | 结果 |
| --- | --- | --- |
| 某段代码太慢 | `/proc/stat`、`perf` | 排除：CPU 空闲，采样里只有空闲循环 |
| 内存分配慢 | `function_graph` | 排除：时间不在 `kmalloc` |
| 任务在等什么 | 慢的时候看睡眠任务的栈 | 成立 |

`perf` 只回答“CPU 在忙什么”，这里的时间花在睡眠上。

## 证据

运行中执行 `echo w >/proc/sysrq-trigger`，两个 `lookup-test` 都是 D 状态（节选）：

```text
task:lookup-test  pid:84
  wait_for_completion from synchronize_rcu_normal+0xbc/0x224
  synchronize_rcu_normal from lookup_ioctl+0x1d0/0x2a8 [lookup]      # 更新者
task:lookup-test  pid:85
  __mutex_lock.constprop.0 from lookup_ioctl+0xf4/0x2a8 [lookup]     # 查询者
```

更新者在等宽限期，查询者在等互斥锁。用 `function_graph` 看一个宽限期多长：

```text
# echo synchronize_rcu >set_graph_function; echo 1 >max_graph_depth; ...
 0) * 13364.58 us |  synchronize_rcu();
 0) * 18680.00 us |  synchronize_rcu();
 0) * 14479.33 us |  synchronize_rcu();
```

300 × 约 15 ms ≈ 4.5 s，和测得的一致。单核上也一样要等：宽限期靠节拍和内核线程推进。

## 根因

`lookup_update()` 持 `lock` 调用 `synchronize_rcu()`，每次更新都占锁约 15 ms。`lookup_get()` 为了给统计加一也要拿同一把锁，于是读者被写者的宽限期拖住，RCU 读侧不等待的好处完全没了。

## 修复

- 旧条目用 `kfree_rcu()` 释放，写者不等宽限期。
- 统计改用 `atomic_t`，读者不再拿锁。

修复后 300 次更新约 40 ms，500 次查询约 250 ms（主要是测试程序自己的 `usleep`）。

只做第一条：更新快了，读者仍会和写者争锁。只做第二条：查询快了，更新仍然慢。

## 为什么别的工具没发现

- 代码是正确的：没有竞争、泄漏或死锁，KASAN、lockdep 都没有可报的。
- `perf` 按 CPU 时间采样，睡眠不计。要用跟踪睡眠和唤醒的手段（`sched` 事件、阻塞任务的栈、`function_graph` 的耗时）。
- hung task 检测器要 120 秒才报，每次只睡十几毫秒。
