# 11-hunt-postbox：找缺陷（一）

## 目标

拿到一个有缺陷的驱动，只有现象，没有提示它错在哪里。自己定位、解释、修好，并把过程写下来。这类练习考的不是某个工具，而是怎样从现象走到根因：提出假设，找能区分它们的观测，排除。

- 硬件：可选。
- 资料：前面实验用过的全部。

## 动手前先想

1. “卡住了”可以是哪些完全不同的情况？每一种在 `ps` 和 CPU 占用上是什么样子？
2. 你能在不加任何代码的情况下，看到一个进程现在停在内核的哪里吗？
3. 复现不稳定的问题，怎样让它稳定下来？

## 背景

### 驱动应有的行为

模块 `postbox.ko` 提供 `/dev/postbox`（接口见 `postbox.h`）：

- `write()` 投递一条消息（最多 64 字节）。
- 后台逐条送达，每条约 2 ms。
- `ioctl(POSTBOX_FLUSH)` 在此前投递的消息全部送达后返回。
- `ioctl(POSTBOX_STATS)` 返回已投递和已送达的数目。

`postbox-test post <文字> | flush | stats | run` 在设备上做这些操作。`run` 投递 8 条再 `flush`，重复 50 次，10 秒不完成就报失败。

### 现象

偶尔 `flush` 不返回。一旦发生，之后对这个设备的所有操作都卡住，而 CPU 是空闲的。

复现：

```sh
insmod /modules/postbox.ko
i=0; while [ $i -lt 50 ]; do echo letter >/dev/postbox; i=$((i+1)); done
postbox-test flush &
postbox-test stats &
```

### 分析记录

`work/analysis.md` 按模板写：现象、假设与排除、证据（命令和输出）、根因、修复、为什么别的工具没发现。参考答案的 `analysis.md` 是一个例子，做完再看。

## 步骤

```sh
just debug start 11-hunt-postbox
just debug run 11-hunt-postbox
```

先观察，写下假设，再读源码。需要别的内核时，例如内存和锁的检查器：

```sh
echo sanitize >labs/debug/11-hunt-postbox/work/kernel
```

## 检查

```sh
just debug check 11-hunt-postbox
```

检查脚本投递并 `flush`，要求 50 轮在 10 秒内全部返回且返回时全部送达，再做卸载、泄漏、内核日志、`checkpatch.pl` 和 sparse。

检查脚本看不出这些：

- 你的分析对不对：`analysis.md` 不检查。
- 修法在别的交错下是否还成立，比如 `flush` 的同时有人不停投递。
- 是不是把根因绕过去了，比如 `flush` 直接返回前先睡一会儿。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/11-hunt-postbox/work/build/` 里的。

## 提示

按顺序打开，一次一个。

<details>
<summary>提示 1：用哪类工具</summary>

系统并不忙。问题不是“时间花在哪”，而是“谁在睡、睡在哪”。

</details>

<details>
<summary>提示 2：看什么</summary>

`ps` 的状态列、`echo w >/proc/sysrq-trigger`、`/proc/<pid>/status`。把调用栈里的地址解析成行号。

</details>

<details>
<summary>提示 3：怎样读</summary>

列出每个睡着的任务在等什么，以及按设计应该由谁让它等到。然后看那一方在干什么。

</details>

## 想一想

写进 `docs/notes/`：

1. 不重启，卡住的进程能杀掉吗？`D` 状态和 `S` 状态对信号的反应有什么不同？
2. `/proc/sys/kernel/hung_task_timeout_secs` 是多少？把它调小再复现一次。产品里打开 `hung_task_panic` 意味着什么？
3. 你的修法在有人持续投递时，`flush` 一定能返回吗？如果接口要求“只等调用之前投递的那些”，怎样实现？
