# 分析记录

以下输出来自 QEMU（`mcimx6ul-evk`，`trace` 内核），数值每次不同。

## 现象

单个进程怎么转账总额都对；几个进程同时转账，总额慢慢变化。内核没有任何告警。

```text
# bank-test balances
1000 1000 1000 1000 total 4000
# i=0; while [ $i -lt 100 ]; do bank-test transfer 0 1 1; i=$((i+1)); done >/dev/null; bank-test balances
900 1100 1000 1000 total 4000
# bank-test run; bank-test balances
fail: the total went from 4000 to 1765
pass: no balance is below zero
287 873 228 377 total 1765
```

## 假设与排除

| 假设 | 怎么查 | 结果 |
| --- | --- | --- |
| 金额计算本身有错（溢出、方向） | 单进程大量转账 | 排除：总额不变 |
| 某处访问余额没加锁 | 读代码：每次读写都在锁内 | 排除 |
| 两把锁的顺序不一致 | 读代码：总是按编号顺序 | 排除，而且那会表现为卡住 |
| `BANK_BALANCES` 读到的不是同一时刻 | 停止转账后再读，仍然不对 | 排除：账本身错了 |
| 读出和写回之间别的进程改过余额 | 记录每次读到和写回的值 | 成立 |

## 证据

临时在读出余额和写回之后各加一行 `pr_info()`（进程号、账户、值），跑 `bank-test run`，只看账户 0：

```text
pid 76 read account 0 = 1028
pid 75 read account 0 = 1188        # 75 在 76 持有旧值时读和写
pid 75 wrote account 0 = 1142
pid 76 wrote account 0 = 1026       # 76 用自己读到的 1028 算出结果，75 的改动丢了
```

## 根因

`bank_move()` 在第一段临界区里读出两个余额，放锁去写审计记录（约 1 ms），再加锁用**之前读到的值**计算并写回。期间别的转账对同一账户的修改被覆盖。余额不会变负，因为写回的值来自通过了检查的旧值，所以只有总额能看出问题。

单个进程时没有别人在两段之间修改，永远正确。

## 修复

检查和修改放进同一段临界区（锁按账户编号顺序拿），直接对当前余额做 `-=` 和 `+=`；审计是慢操作，不需要锁，移到解锁之后。

修复后：

```text
# bank-test run; bank-test balances
pass: the total is unchanged
pass: no balance is below zero
1479 1011 829 681 total 4000
```

别的办法：整个函数持锁（包括审计）。结果也对，但所有涉及这两个账户的转账都要等慢设备。

## 为什么别的工具没发现

- lockdep：锁的顺序和上下文都没有问题。
- KCSAN（如果有）：每次访问都在锁内，没有数据竞争。问题是更高一层的：一个操作需要的原子性跨越了两个临界区。
- KASAN、kmemleak：没有非法访问和泄漏。

只有知道“总额应当不变”的检查能发现它。
