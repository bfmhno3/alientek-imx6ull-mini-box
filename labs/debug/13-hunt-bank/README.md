# 13-hunt-bank：找缺陷（三）

## 目标

拿到一个有缺陷的驱动，只有现象。定位、解释、修好，写下过程。要求和 [11-hunt-postbox](../11-hunt-postbox/README.md) 一样。

- 硬件：可选。
- 资料：前面实验用过的全部。

## 动手前先想

1. “单独跑总是对的”能排除哪些原因，不能排除哪些？
2. 没有崩溃、没有告警，只是数不对。内核自带的检查器能帮上什么？
3. 要证明一个不变量被破坏了，你需要记录什么？

## 背景

### 驱动应有的行为

模块 `bank.ko` 提供 `/dev/bank`（接口见 `bank.h`）：4 个账户，开始时各 1000。

- `ioctl(BANK_TRANSFER)` 从一个账户转一笔钱到另一个；余额不足返回 `-ENOSPC`。
- 每笔转账写一条审计记录，审计设备很慢（约 1 ms）。
- `ioctl(BANK_BALANCES)` 返回同一时刻的全部余额。
- 任何时候总额不变，余额不为负。

`bank-test balances | transfer <从> <到> <金额> | one | run` 在设备上做这些操作。`run` 是 4 个进程各做 300 次随机转账。

### 现象

单进程永远正确；几个进程同时转账，总额慢慢变化。

复现：

```sh
insmod /modules/bank.ko
bank-test balances
bank-test run
bank-test balances
```

### 分析记录

`work/analysis.md` 按模板写：现象、假设与排除、证据（命令和输出）、根因、修复、为什么别的工具没发现。参考答案的做完再看。

## 步骤

```sh
just debug start 13-hunt-bank
just debug run 13-hunt-bank
```

需要别的内核时，例如内存和锁的检查器：

```sh
echo sanitize >labs/debug/13-hunt-bank/work/kernel
```

## 检查

```sh
just debug check 13-hunt-bank
```

检查脚本做单笔转账（含余额不足），再让 4 个进程并发转账，要求总额不变、余额不为负，最后是卸载、泄漏、内核日志、`checkpatch.pl` 和 sparse。

检查脚本看不出这些：

- 你的分析对不对。
- 修法的代价。把整个转账用一把全局锁串起来也能通过。
- 审计记录是否还和实际转账一一对应、顺序是否一致。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/13-hunt-bank/work/build/` 里的。

## 提示

按顺序打开，一次一个。

<details>
<summary>提示 1：用哪类工具</summary>

没有现成的检查器认识你的不变量。需要让驱动自己说话：动态打印、跟踪点或 kprobe。

</details>

<details>
<summary>提示 2：看什么</summary>

同一个账户，按时间顺序排出每次读到的值和写回的值。哪一步之后总额对不上？

</details>

<details>
<summary>提示 3：怎样缩小范围</summary>

从出错的那一步往回看：写回的那个数是什么时候算出来的？算出来和写进去之间发生了什么？

</details>

## 想一想

先完成分析，再回答。写进 `docs/notes/`：

1. 只用两个进程、尽量少的转账次数，能稳定复现吗？什么决定了复现的概率？
2. 除了总额，还有哪些不变量值得在测试里检查？怎样让这个缺陷在一次测试里就暴露出来？
3. 读多写少时，把账户锁换成读写锁或 `seqlock`，`BANK_BALANCES` 可以怎样写？
