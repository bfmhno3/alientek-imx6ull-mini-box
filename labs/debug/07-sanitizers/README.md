# 07-sanitizers：让内核自己找缺陷

## 目标

一个模块里有七个驱动常见的缺陷，打开内核的各种检查器，逐个运行、读报告、修好。做完后你应该能说清：KASAN、UBSAN、KFENCE、kmemleak、lockdep、`DEBUG_ATOMIC_SLEEP` 各看什么、代价多大、什么情况下看不见；哪类缺陷在这块 32 位 ARM 上没有工具能发现。

- 硬件：可选。
- 资料：内核源码 `Documentation/dev-tools/`（`kasan.rst`、`ubsan.rst`、`kfence.rst`、`kmemleak.rst`、`kmsan.rst`）、`Documentation/locking/lockdep-design.rst`。

## 动手前先想

1. `kmalloc(20)` 后写第 21 个字节，程序当场会出错吗？为什么？
2. 两把锁按相反顺序获取，只有两个线程恰好交错时才死锁。测试跑一千次没死锁，说明什么？
3. 内存泄漏没有任何非法访问。怎样判断一块内存“没人要了”？
4. 把内核栈或堆上没清零的数据拷给用户，什么坏处？内核看得出来吗？

## 背景

### 检查器

| 检查器 | 发现什么 | 原理 | 代价 |
| --- | --- | --- | --- |
| KASAN | 越界、释放后使用、重复释放 | 编译器给每次访存插检查，用影子内存记录每 8 字节能否访问 | 内存和速度都慢一倍以上 |
| UBSAN | 数组下标越界、移位越界等未定义行为 | 编译器插检查 | 较小 |
| KFENCE | 堆越界、释放后使用 | 每隔一段时间把一次分配放到单独的保护页上 | 极小，适合量产，靠运气 |
| kmemleak | 泄漏 | 定期扫描内存，找没有任何指针指向的对象 | 中等 |
| lockdep | 可能的死锁、锁的误用 | 记录锁类之间的顺序关系，不需要真的死锁 | 中等 |
| `DEBUG_ATOMIC_SLEEP` | 原子上下文里睡眠 | 在可能睡眠的函数里检查 | 很小 |
| KMSAN | 使用未初始化内存 | 编译器插桩 | **只支持 x86-64 和 s390** |

本实验的内核（`src/build-linux-sanitize`）打开了上表里除 KMSAN 外的全部。没有 KCSAN（32 位 ARM 不支持，见 [08-kcsan](../08-kcsan/README.md)）。KFENCE 默认关闭，用内核命令行 `kfence.sample_interval=100`（毫秒）打开。

两个会让你漏看的默认行为：

- **KASAN 只报告第一个错误。** 命令行加 `kasan_multi_shot` 才会一直报。
- **lockdep 报告一次后就关掉自己**，内核里出过一次 KASAN 报告后也会关掉。查锁的问题要在刚启动、还没有别的报告时做。

### kmemleak 的用法

```sh
echo scan >/sys/kernel/debug/kmemleak
cat /sys/kernel/debug/kmemleak
echo clear >/sys/kernel/debug/kmemleak
```

对象分配满 5 秒才会被报告；刚扫描时指针可能还残留在寄存器或栈上，扫两次更可靠。

### 本实验的对象

模块 `zoo.ko`：往 `/sys/kernel/debug/zoo/op` 写操作名就执行一个独立操作，产物在 `zoo/result`。

| 操作 | 应有的行为 | 缺陷类别 |
| --- | --- | --- |
| `heap-oob` | 复制动物名字，结果 `giraffe` | 堆越界 |
| `uaf` | 结束当天参观，结果 `visitors=42` | 释放后使用 |
| `stack-oob` | 一周饲料求和，结果 `feed=210` | 栈越界 |
| `leak` | 建 12 号围栏（只有 0-9 号）应被拒绝，结果 `refused` | 泄漏 |
| `abba` | 喂食和打扫，结果 `fed=1 cleaned=1` | 锁顺序 |
| `atomic` | 记录访客，结果 `logged a visitor` | 原子上下文睡眠 |
| `uninit` | 返回 8 字节报表 | 未初始化数据泄露给用户 |

## 步骤

```sh
just debug start 07-sanitizers
bootargs=kasan_multi_shot just debug run 07-sanitizers
```

```sh
insmod /modules/zoo.ko
echo heap-oob >/sys/kernel/debug/zoo/op
dmesg
hexdump -C /sys/kernel/debug/zoo/result
```

对每个操作：运行、读报告（哪个检查器、出错函数、分配和释放的位置），在 `work/answers.txt` 记下来，然后修 `work/driver/zoo.c`。`abba` 要单独启动一次系统来看。

## 检查

```sh
just debug check 07-sanitizers
```

检查脚本核对 `answers.txt`，在全新启动的系统上跑 `abba`，再带 `kasan_multi_shot` 跑其余操作各十次，要求结果正确、日志里没有任何报告、kmemleak 为空；最后打开 KFENCE 把 `uaf` 跑 500 次。

检查脚本看不出这些：

- 修法好不好。删掉出错的那行也能让检查器闭嘴，只要结果还对。
- 检查器本来就看不见的问题：`uninit` 只能靠读出来的字节判断。
- 这些操作之外的路径，比如分配失败时的处理。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-sanitize/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/07-sanitizers/work/build/` 里的。这个内核很大很慢，KASAN 还要占掉八分之一的地址空间，只在调试时用。

## 提示

<details>
<summary>提示 1：某个操作运行后日志什么都没有</summary>

是不是前面已经出过 KASAN 报告？看一下上面两个默认行为。泄漏要主动扫描。

</details>

<details>
<summary>提示 2：<code>uninit</code> 没有任何报告</summary>

`hexdump -C` 看返回的字节。结构体里有几个字节不属于任何成员？

</details>

<details>
<summary>提示 3：读 KASAN 报告</summary>

三段调用栈：出错访问、分配、释放。最下面的内存状态图里，每个字节代表 8 字节内存。

</details>

## 想一想

写进 `docs/notes/`：

1. 看 `dmesg` 里启动时 KASAN 的提示和 `free` 的输出。和 `trace` 内核相比少了多少可用内存？跑一遍 [05-perf](../05-perf/README.md) 的 `scan-test bench` 对比速度。
2. 用 `CONFIG_KASAN` 关掉、只开 SLUB 调试（`slub_debug`）的内核，`heap-oob` 和 `uaf` 什么时候才会被发现？
3. `copy_to_user()` 之前怎样保证结构体没有泄露？读 `Documentation/security/self-protection.rst` 里关于内存清零的部分，比较 `kzalloc()`、`init_on_alloc` 和 `-ftrivial-auto-var-init=zero`。
