# 分析记录

以下输出来自 QEMU（`mcimx6ul-evk`，`sanitize` 内核），地址和时间每次不同。

## 现象

`sessions-test once`：启动一个会话，再启动一次（按设计返回 `EBUSY`），等它到期后读取。读到的内容往往还是对的，但内核日志里随后出现：

```text
BUG: KASAN: slab-use-after-free in __mutex_lock+0x1234/0x16c8
 mutex_lock_nested from sessions_read+0xb8/0x218 [sessions]
Allocated by task 70:
  sessions_open+0x54/0x2b0 [sessions]
Freed by task 10:
  kfree+0x10c/0x64c
  process_one_work+0xb88/0x2024
...
WARNING: CPU: 0 PID: 70 at lib/refcount.c:28 sessions_release+0xfc/0x128 [sessions]
refcount_t: underflow; use-after-free.
```

在没有 KASAN 的内核上，同一个缺陷表现为之后某个无关的地方读到乱码或崩溃，每次位置不同。

## 假设与排除

| 假设 | 怎么查 | 结果 |
| --- | --- | --- |
| 到期工作和 `read` 缺锁 | 读者和工作都拿 `session->lock` | 排除：被释放的是整个对象 |
| 关闭文件后工作还在跑 | 报告发生时文件是否还开着 | 排除：出错的是还开着的文件上的 `read` |
| 引用计数在某条路径上多减了一次 | 记录每次加减和调用者 | 成立 |
| 不带第二次 `START` 时也出错 | `sessions-test cancel`，或只启动一次 | 不出错：问题在“重复启动”这条路径上 |

## 证据

KASAN 说明对象是在工作队列里被释放的，而文件还开着，所以计数到零得太早。`Freed by` 栈里看不到 `session_expire()`：它最后调用的 `kfree()` 被编译成尾调用。

临时在 `session_put()` 和 `kref_get()` 后加打印（`kref_read()` 和 `__builtin_return_address(0)`，函数标 `noinline`）：

```text
session-1: get -> 2                                        # 第一次 START
session-1: get -> 3                                        # 第二次 START
session-1: put 3 -> 2, from sessions_ioctl+0x21c/0x294     # 失败路径
session-1: put 2 -> 1, from sessions_ioctl+0x224/0x294     # 失败路径又一次
session-1: put 1 -> 0, from process_one_work+0xb88/0x2024  # 到期：文件还开着就释放了
session-1: put 0 -> 4294967295, from sessions_release      # 关闭：下溢
```

一次 `get` 对应了两次 `put`。两个返回地址在 `session_arm()` 和 `session_start()` 里（都被内联进了 `sessions_ioctl`）。

## 根因

`session_start()` 为到期工作取一个引用后调用 `session_arm()`。工作已经排队时，`session_arm()` 放掉这个引用并返回 `-EBUSY`，调用者看到错误又放了一次。之后到期工作放掉它自己的引用，计数归零，仍被打开文件使用的会话就被释放了。

## 修复

引用只由一方负责释放，并把约定写下来：`session_arm()` 成功时引用交给工作，失败时仍归调用者。删掉 `session_arm()` 里的 `session_put()`。

修复后同样的步骤，`dmesg | grep -cE "BUG:|WARNING"` 得到 `0`。

## 为什么别的工具没发现

- `refcount_t` 只在计数从零再加减时告警。多减的那一次（2 → 1）是合法的数值变化，出错的时刻没有任何提示。
- kmemleak：没有泄漏，恰恰相反。
- lockdep：锁的用法没有问题。
- 编译器和 sparse 看不出引用的所有权约定。
