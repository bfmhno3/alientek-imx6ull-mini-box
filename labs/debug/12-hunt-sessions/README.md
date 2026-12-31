# 12-hunt-sessions：找缺陷（二）

## 目标

拿到一个有缺陷的驱动，只有现象。定位、解释、修好，写下过程。要求和 [11-hunt-postbox](../11-hunt-postbox/README.md) 一样。

- 硬件：可选。
- 资料：前面实验用过的全部，以及 `Documentation/core-api/workqueue.rst`。

## 动手前先想

1. 打开的文件和延迟工作都要访问同一个会话。驱动怎样知道什么时候可以把它丢掉？
2. 出错的地方和种下错误的地方可能隔很远。怎样从前者找到后者？
3. 崩溃点每次都不一样，说明什么？

## 背景

### 驱动应有的行为

模块 `sessions.ko` 提供 `/dev/sessions`（接口见 `sessions.h`）。每次打开得到一个独立的会话，关闭时销毁。

- `read` 返回一行 `session-<号> <状态>`，状态是 `idle`、`running` 或 `expired`。
- `ioctl(SESS_START, &毫秒)` 启动会话，到时间后状态变为 `expired`。
- 会话正在运行时再次启动返回 `-EBUSY`，不影响原来那次。
- 随时可以关闭，运行中的也一样。

`sessions-test once | run | cancel` 在设备上做这些操作。

### 现象

用一阵后读到乱码或崩溃，崩溃点每次不同。

复现：

```sh
insmod /modules/sessions.ko
sessions-test once
sleep 1; dmesg
```

本实验默认用 `sanitize` 内核。想看看没有检查器时它表现成什么样：

```sh
echo trace >labs/debug/12-hunt-sessions/work/kernel
```

### 分析记录

`work/analysis.md` 按模板写：现象、假设与排除、证据（命令和输出）、根因、修复、为什么别的工具没发现。参考答案的做完再看。

## 步骤

```sh
just debug start 12-hunt-sessions
just debug run 12-hunt-sessions
```

## 检查

```sh
just debug check 12-hunt-sessions
```

检查脚本启动并中途关闭会话 100 次，再做 100 次“启动、重复启动、到期、读取”，要求内容正确、内核没有任何报告，最后是卸载、泄漏、`checkpatch.pl` 和 sparse。

检查脚本看不出这些：

- 你的分析对不对。
- 修法是否只是掩盖了问题。比如让对象永远不释放，只有泄漏检查能抓住一部分。
- `read`、`SESS_START`、到期三者在别的交错下的行为。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-sanitize/arch/arm/boot/zImage`（或 `trace` 的），设备树和 `uInitrd` 用 `labs/debug/12-hunt-sessions/work/build/` 里的。

## 提示

按顺序打开，一次一个。

<details>
<summary>提示 1：用哪类工具</summary>

让内核自己指出第一次错误的访问。报告里有三段调用栈，各回答一个问题。

</details>

<details>
<summary>提示 2：看什么</summary>

顺着报告看这个会话经历了什么：谁建的、谁拆的、拆的时候还有没有人要它。

</details>

<details>
<summary>提示 3：怎样缩小范围</summary>

`sessions-test` 的三个子命令走的路径不同。哪些路径出问题，哪些不出？在那条路径上记录对象生命周期的每一步。

</details>

## 想一想

写进 `docs/notes/`：

1. 你用到的那份报告里，哪一部分指向根因，哪一部分只是后果？
2. 关闭文件时为什么要用 `cancel_delayed_work_sync()` 而不是 `cancel_delayed_work()`？返回值告诉了你什么？
3. 如果内核没有任何检查器，只能读代码和加打印，你会从哪里下手？加什么打印？
