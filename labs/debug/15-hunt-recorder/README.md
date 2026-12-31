# 15-hunt-recorder：找缺陷（五）

## 目标

拿到一个有缺陷的驱动，只有现象。定位、解释、修好，写下过程。要求和 [11-hunt-postbox](../11-hunt-postbox/README.md) 一样。

- 硬件：可选。
- 资料：前面实验用过的全部，以及 `Documentation/core-api/memory-allocation.rst`。

## 动手前先想

1. 内核里分配内存有几套接口？它们各自的使用情况在哪里能看到？
2. `free` 显示的可用内存变少，有哪些可能的原因？
3. 一个检查器说“没有问题”，说明了什么？

## 背景

### 驱动应有的行为

模块 `recorder.ko` 提供 `/dev/recorder`：保存最近一次写入的内容。

- 最多保存 32 KiB（`RECORDER_MAX`），`write` 返回实际保存的长度。
- `read` 返回保存的内容。
- 占用的内存只和当前保存的内容有关，不随写入次数增长。

`recorder-test check | fill <次数>`：前者写读核对，后者写 64 KiB 若干次。

### 现象

长时间运行后可用内存持续减少，kmemleak 和 slab 统计都正常。

复现：

```sh
insmod /modules/recorder.ko
grep MemFree /proc/meminfo
recorder-test fill 2000
grep MemFree /proc/meminfo
```

### 怎样量可用内存

`MemFree` 不包括每个 CPU 自己缓存的空闲页（`/proc/zoneinfo` 里 `pagesets` 的 `count`，单位是页）。一阵密集分配之后这部分可能有几十 MB，单看 `MemFree` 会把它当成少掉的。把它加回去，或者重复多轮看是否还在降。

### 分析记录

`work/analysis.md` 按模板写：现象、假设与排除、证据（命令和输出）、根因、修复、为什么别的工具没发现。参考答案的做完再看。

## 步骤

```sh
just debug start 15-hunt-recorder
just debug run 15-hunt-recorder
```

有些观测手段要在启动时打开：

```sh
bootargs='...' just debug run 15-hunt-recorder
```

## 检查

```sh
just debug check 15-hunt-recorder
```

检查脚本写读核对（短写、恰好 32 KiB、64 KiB），写 2000 次后要求可用内存（含每 CPU 页缓存）减少不超过 8 MiB，最后是卸载、泄漏、内核日志、`checkpatch.pl` 和 sparse。

检查脚本看不出这些：

- 你的分析对不对。
- 很小的泄漏：低于 8 MiB 的不会被发现。
- 出错路径上的泄漏，比如 `copy_from_user()` 失败时。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/15-hunt-recorder/work/build/` 里的。

## 提示

按顺序打开，一次一个。

<details>
<summary>提示 1：用哪类工具</summary>

先弄清少掉的内存属于哪一层分配器。`/proc/meminfo` 的各行能排除一部分。

</details>

<details>
<summary>提示 2：看什么</summary>

内核可以记下每一页是谁分配的。看 `Documentation/mm/page_owner.rst`。

</details>

<details>
<summary>提示 3：怎样读</summary>

按分配栈汇总页数，写若干次后和“应当占用的页数”比。然后回到那次分配和它对应的释放。

</details>

## 想一想

先完成分析，再回答。写进 `docs/notes/`：

1. 你的修法还有哪些路径需要核对？怎样让测试走到它们？
2. 为什么之前试过的检查器各自看不见它？分别读一下它们的原理。
3. 在产品上怎样尽早发现这类问题？（`/proc/meminfo`、`/proc/buddyinfo`、长时间压力测试。）
