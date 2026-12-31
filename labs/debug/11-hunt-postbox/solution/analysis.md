# 分析记录

以下输出来自 QEMU（`mcimx6ul-evk`，`trace` 内核），地址和时间每次不同。

## 现象

队列里还有消息时调用 `flush`，它不返回；之后的 `stats` 和往设备写数据也都卡住。系统没死，shell 照常响应其他命令。

```sh
i=0; while [ $i -lt 50 ]; do echo letter >/dev/postbox; i=$((i+1)); done
postbox-test flush &
postbox-test stats &
echo more >/dev/postbox &
```

队列空着的时候 `flush` 立刻返回，所以只是“偶尔”：取决于调用时送达做完没有。

## 假设与排除

| 假设 | 怎么查 | 结果 |
| --- | --- | --- |
| 送达很慢，只是还没做完 | 等待后看 CPU 和进程 | 排除：CPU 空闲，永远不结束 |
| 忙等或死循环 | `/proc/stat` | 排除：2 秒里只有空闲计数在涨 |
| 唤醒丢了 | 被卡的任务睡在哪里 | 排除：送达工作自己也卡着，根本走不到唤醒 |
| 几个任务在互相等 | `sysrq-w` | 成立 |

## 证据

```text
# cat /proc/loadavg; head -n 1 /proc/stat; sleep 2; head -n 1 /proc/stat
0.71 0.15 0.05 2/59 146
cpu  35 0 457 561 0 0 0 0 0 0
cpu  35 0 460 759 0 0 0 0 0 0
```

`echo w >/proc/sysrq-trigger` 列出处于 D 状态的任务（节选）：

```text
task:kworker/0:2     state:D  Workqueue: events postbox_deliver [postbox]
  __mutex_lock.constprop.0 from postbox_deliver+0x74/0xf4 [postbox]
task:postbox-test    state:D  pid:72   (flush)
  schedule from postbox_ioctl+0x12c/0x18c [postbox]
task:postbox-test    state:D  pid:74   (stats)
  __mutex_lock.constprop.0 from postbox_ioctl+0x78/0x18c [postbox]
task:sh              state:D  pid:76   (echo)
  __mutex_lock.constprop.0 from postbox_write+0xd4/0x158 [postbox]
```

三个在等同一把锁，只有 `flush` 不是在等锁，而是在 `schedule()` 里睡着。解析地址：

```text
$ CROSS_COMPILE=arm-none-eabi- bash scripts/faddr2line postbox.ko postbox_deliver+0x74/0xf4 postbox_ioctl+0x12c/0x18c
postbox_deliver+0x74/0xf4:
postbox_deliver at postbox.c:55          # mutex_lock(&box.lock) 之后
postbox_ioctl+0x12c/0x18c:
postbox_flush_queue at postbox.c:91      # wait_event(box.idle, ...)
```

`postbox.c:90-91`：拿着 `box.lock` 执行 `wait_event()`。

## 根因

`POSTBOX_FLUSH` 持有 `box.lock` 等待队列变空。让队列变空的送达工作要先拿 `box.lock` 才能摘下消息。两者互相等待；其他要这把锁的调用者排在后面。队列已经空时条件立刻成立，不睡眠，所以平时看不出来。

## 修复

在锁外等待，拿到锁后复查，仍不空就放锁重来。复查是因为等待结束到拿到锁之间可能又有人投递。

```c
for (;;) {
	wait_event(box.idle, list_empty(&box.queue));
	mutex_lock(&box.lock);
	if (list_empty(&box.queue))
		break;
	mutex_unlock(&box.lock);
}
mutex_unlock(&box.lock);
```

修复后：

```text
# time postbox-test flush; postbox-test stats
real    0m 0.17s
posted 50 delivered 50
# postbox-test run
pass: every flush finds everything delivered
pass: all rounds finish within 10 s
```

别的办法：`flush_work(&box.delivery)`。它也必须在锁外调用。

## 为什么别的工具没发现

- lockdep 记录的是锁之间的顺序。这里只有一把锁，另一条依赖是“等待队列要靠某个工作来唤醒”，`wait_event()` 不向 lockdep 登记依赖。换成 `completion` 或 `flush_work()` 时，lockdep 才有机会看到其中一部分。
- KASAN、kmemleak：没有非法访问，也没有泄漏。
- hung task 检测器会在 D 状态超过 120 秒后报告被卡住的任务，只说明谁卡着，不说明为什么。
