# 08-kcsan：数据竞争和内存顺序

## 目标

用 KCSAN 找出一个模块里的数据竞争，并为每一处选对写法。做完后你应该能说清：什么是数据竞争；`READ_ONCE()`/`WRITE_ONCE()`、原子操作、acquire/release、锁和 `data_race()` 各解决什么问题；为什么单核板子上的驱动也需要它们。

- 硬件：不需要。本实验在 x86-64 的 QEMU 上做，需要 x86-64 的开发机。
- 资料：内核源码 `Documentation/dev-tools/kcsan.rst`、`tools/memory-model/Documentation/`（`access-marking.txt`、`explanation.txt`）、`Documentation/memory-barriers.txt`。

## 动手前先想

1. 两个线程各做一百万次 `count++`，结果一定是两百万吗？单核、可抢占的内核上呢？
2. `while (!stop) ;`，另一个线程写 `stop = true`。编译器可以把它编译成什么？
3. 写者先写数据再置标志位。读者看到标志位之后，一定能看到数据吗？
4. 所有的竞争都是缺陷吗？

## 背景

### 为什么换平台

KCSAN 要求架构支持，32 位 ARM 没有（`arch/arm/Kconfig` 里没有 `HAVE_ARCH_KCSAN`）。数据竞争是 C 语言和内核内存模型层面的问题，在 x86 上找到的缺陷放到 ARM 上一样是缺陷，而且 ARM 的内存顺序比 x86 更弱。

单核也不免疫：抢占和中断能在 `count++` 的读和写之间插进来；编译器可以缓存、合并、拆分普通的读写，和有几个核无关。

### KCSAN 怎样工作

编译器给每次访存插桩。运行时每隔几百次访问挑一个地址设“观察点”，让当前线程停几十微秒；期间别的 CPU 访问了同一地址（至少一方是写、且没有标记），或者值变了，就报告。它是抽样的：没报告不代表没有竞争。

报告里有两个访问各自的调用栈、大小和类型。`racy [racy]` 里的偏移用 `faddr2line` 解析成行号（见 [02-oops](../02-oops/README.md)）。

```text
BUG: KCSAN: data-race in racy_consumer [racy] / racy_producer [racy]

write to 0xffffffffc03f520c of 1 bytes by task 239 on cpu 3:
 racy_producer+0x9e/0x130 [racy]
 ...
read to 0xffffffffc03f520c of 1 bytes by task 240 on cpu 0:
 racy_consumer+0x78/0x190 [racy]
```

本实验的内核把 KCSAN 调得很敏感（见 `kcsan.config`）。内核自己的代码也会报，只看涉及 `racy_` 函数的。

### 写法

| 场景 | 写法 |
| --- | --- |
| 多方修改同一个数 | `atomic_t`、`atomic_inc()` |
| 一方写、另一方轮询一个标志，没有随附数据 | `WRITE_ONCE()` / `READ_ONCE()` |
| 先备好数据，再用标志宣布 | `smp_store_release()` / `smp_load_acquire()` |
| 一组字段要一起保持一致 | 锁。注意**位域**和相邻字段可能共享同一个机器字 |
| 读到旧值也无所谓的统计 | `data_race()`，并写注释说明理由 |

`data_race()` 不修复任何东西，只是声明“我知道，且可以接受”。

### 本实验的对象

模块 `racy.ko`：往 `/sys/kernel/debug/racy/run` 写轮数，生产者线程和消费者线程逐轮交接一条消息，第三个线程不停“打点”直到被通知结束；`racy/stats` 给出结果。里面有五处数据竞争。

## 步骤

```sh
just debug start 08-kcsan
just debug run 08-kcsan
```

```sh
insmod /modules/racy.ko
echo 10000 >/sys/kernel/debug/racy/run
cat /sys/kernel/debug/racy/stats
dmesg | grep -A20 'KCSAN: data-race in racy' | less
```

最热的那处竞争会淹没其他的：修一处，重新构建，再跑，直到没有报告。

## 检查

```sh
just debug check 08-kcsan
```

检查脚本要求计数精确、消息无错，连续运行 10 秒没有关于本模块的 KCSAN 报告，反复加载卸载 20 次，并过 `checkpatch.pl`。

检查脚本看不出这些：

- 修法是否合适。到处加 `data_race()` 能让 KCSAN 闭嘴，只有计数检查能抓住一部分。
- 全部换成一把大锁也能通过。
- 在 x86 上内存顺序的错误不会表现出来：`READ_ONCE()` 代替 acquire/release 能消掉报告，在 ARM 上仍然是错的。
- KCSAN 是抽样的，10 秒没报告不是证明。

## 上板

本实验不上板。想一想哪些结论适用于板子上的单核 Cortex-A7。

## 提示

<details>
<summary>提示 1：报告里两边是同一对函数，分不清是哪个变量</summary>

看访问的地址和大小，再用 `faddr2line` 把两个偏移解析成行号。

</details>

<details>
<summary>提示 2：两边各自都在锁里，还是报了</summary>

是同一把锁吗？两个位域在内存里是什么关系？

</details>

<details>
<summary>提示 3：<code>race at unknown origin</code></summary>

KCSAN 只看到值变了，没抓到写的那一方。找这个变量所有的写者。

</details>

## 想一想

写进 `docs/notes/`：

1. 把消费者的 `smp_load_acquire()` 换成 `READ_ONCE()`，KCSAN 还报吗？在 ARM 上可能出什么错？读 `tools/memory-model/Documentation/recipes.txt` 里的 message passing。
2. `count++` 在本板的 ARM 指令集下是几条指令？`atomic_inc()` 呢？（`arm-none-eabi-objdump` 看 [05-concurrency](../../drivers/05-concurrency/README.md) 编出来的模块。）
3. `volatile` 和 `READ_ONCE()` 有什么关系？为什么内核文档说不要用 `volatile` 修饰变量？
