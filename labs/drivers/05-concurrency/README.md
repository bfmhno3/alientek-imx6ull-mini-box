# 05-concurrency：并发、锁与等待

## 目标

写一个“生产者和消费者”驱动：内核定时器不停地产生记录，任意多个进程同时从 `/dev/samples` 读，另一个进程同时改配置。做完后你应该能说清：哪些代码在进程上下文、哪些在软中断上下文；什么时候用互斥锁、自旋锁、原子变量、RCU；读者怎样睡下去又被叫醒；单核上为什么照样有竞争。

- 硬件：可选。
- 资料：内核源码 `Documentation/locking/locktypes.rst`、`Documentation/kernel-hacking/locking.rst`、`Documentation/RCU/whatisRCU.rst`、`include/linux/kfifo.h` 开头的注释、`include/linux/wait.h`。

## 动手前先想

1. 这块 SoC 只有一个核。两段代码不可能“同时”执行，那还需要锁吗？
2. 定时器回调正要往队列里放数据时，一个进程正好取到一半。谁能打断谁？反过来呢？
3. 读者发现队列空了，决定睡眠；睡下去之前数据到了。它会不会永远睡下去？
4. 配置里有两个数 `gain` 和 `offset`。写者改了一个、还没改另一个时，定时器来了，会算出什么？

## 背景

### 单核上的竞争

单核没有真正的并行，但执行流随时可能被换掉：

| 谁打断谁 | 原因 | 挡住它的办法 |
| --- | --- | --- |
| 定时器（软中断）打断进程 | 时钟中断返回时处理软中断 | `spin_lock_bh()` |
| 一个进程抢占另一个 | 本实验内核开了 `CONFIG_PREEMPT` | 互斥锁、自旋锁 |
| 持锁者自己睡眠，别人进来 | `copy_to_user()` 缺页 | 互斥锁 |

单核上的竞争窗口只有“恰好在这几条指令之间发生中断或抢占”，所以比多核难触发得多，一次测试跑过不代表没有。触发不了不等于不存在：错误的代码可能几天才坏一次，换到多核上马上就坏。锁检查器（lockdep）不靠运气：它记录每把锁在什么上下文里拿过，只要两条路径都走到过，就能指出矛盾。

在单核上，自旋锁并不“自旋”：它关抢占（`_bh` 版本再关软中断）。持有自旋锁时不能睡眠，所以 `copy_to_user()`、`kmalloc(GFP_KERNEL)`、`mutex_lock()` 都不能放在里面。

### 本实验的数据和保护它的东西

| 数据 | 谁访问 | 保护 |
| --- | --- | --- |
| FIFO、`seq`、`dropped` | 定时器、`read`、`open` | 自旋锁 |
| 读者共用的临时数组 `batch` | 各个 `read` | 互斥锁 |
| 打开计数和定时器启停 | `open`、`release` | 原子变量加互斥锁 |
| `config` | 定时器、sysfs 读写 | RCU，写者之间用互斥锁 |

`read` 的做法是两段式：持自旋锁把记录从 FIFO 搬到 `batch`，放开自旋锁，再 `copy_to_user()`。

RCU 适合“读得多、改得少”的数据：读者在 `rcu_read_lock()` 里用 `rcu_dereference()` 拿到指针，从不等待；写者不原地修改，而是分配一份新的，用 `rcu_replace_pointer()` 换上，旧的用 `kfree_rcu()` 等所有读者离开后释放。读者看到的要么全是旧的，要么全是新的。

### 睡眠和唤醒

`wait_event_interruptible(wq, cond)` 先把自己挂到等待队列上，再检查条件，最后才睡，所以不会漏掉唤醒。它被信号打断时返回 `-ERESTARTSYS`，你应当原样返回给上层。醒来后条件可能又不成立了（另一个读者抢先），要重新检查。

`poll` 不睡眠：它用 `poll_wait()` 登记等待队列，然后返回“现在能不能读”。

### 定时器

`timer_setup()`、`mod_timer()`、`timer_delete_sync()`。回调在软中断里运行。要再次运行就在回调里再 `mod_timer()`。内核时钟 `HZ=100`，最小间隔是一个节拍（10 ms），实际到期时间可能晚将近一个节拍：默认参数下大约每秒几百条记录。

### 要实现的行为

接口见 `samples.h`（已给好）。

- 杂项设备 `/dev/samples`（`misc_register()`）。
- 有人打开设备时定时器运行，最后一个关闭后停止。第一个打开者看不到上次剩下的记录。
- 模块参数 `period_ms`（默认 10）：每隔这么久产生 `SAMPLES_BURST` 条记录，`seq` 递增，`value = seq * gain + offset`。
- FIFO 容量 `SAMPLES_FIFO`（256）。放不下的记录丢弃，计入 `dropped`。
- `read` 只返回整条记录；缓冲区装不下一条时返回 `-EINVAL`。没有数据时阻塞；`O_NONBLOCK` 返回 `-EAGAIN`；能被信号打断。
- 支持 `poll`。
- sysfs 属性在 `/sys/class/misc/samples/`：`config`（读写，`"gain offset"` 两个无符号数，初值 `1 0`，格式不对返回 `-EINVAL`）、`dropped`（只读）。

## 步骤

```sh
just drivers start 05-concurrency
```

补全 `work/driver/samples.c`。建议顺序：定时器和阻塞读；打开计数；非阻塞和 `poll`；`config` 和 RCU。每做完一步运行试一试：

```sh
just drivers run 05-concurrency
```

```sh
insmod /modules/samples.ko
dd if=/dev/samples bs=16 count=4 | hexdump -C
cat /sys/class/misc/samples/dropped
echo 3 5 >/sys/class/misc/samples/config
samples-test stress            # programs/samples-test.c
rmmod samples
insmod /modules/samples.ko period_ms=2000
samples-test slow
dmesg                          # anything from lockdep?
```

## 检查

```sh
just drivers check 05-concurrency
```

检查脚本用 `period_ms=2000` 测超时、唤醒、`EAGAIN`、信号和“重新打开后看不到旧记录”，再用默认参数让四个读者和一个改配置的写者并发运行 2 秒，检查序号不丢不重、`gain` 和 `offset` 总是配套、溢出计数准确。最后要求锁检查和其他调试选项没有任何抱怨。

检查脚本看不出这些：

- 竞争是否真的不存在。单核、2 秒、几百次换配置，撞进窗口的机会很小：原地逐个改 `gain`、`offset` 的错误实现多半也能通过。要靠审查代码。
- 漏掉的锁。lockdep 只能发现拿过的锁之间的矛盾，发现不了根本没拿锁。
- 你是否按要求用了 RCU、自旋锁还是别的办法。
- `open` 和最后一次 `close` 交错时定时器被误停：窗口太窄，测不出。
- 多核行为。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/05-concurrency/work/build/` 里的。然后：

```sh
insmod /modules/samples.ko
samples-test stress
rmmod samples
insmod /modules/samples.ko period_ms=2000
samples-test slow
```

## 提示

<details>
<summary>提示 1：lockdep 报 inconsistent lock state</summary>

同一把自旋锁，定时器里拿过，进程里又用 `spin_lock()` 拿。进程持锁时定时器打进来，回调会永远等下去。进程上下文要用哪个版本？

</details>

<details>
<summary>提示 2：sleeping function called from invalid context</summary>

持自旋锁（或在 `rcu_read_lock()` 里、定时器里）时调用了可能睡眠的函数。报告里的调用栈指出是哪一个。

</details>

<details>
<summary>提示 3：关掉设备后又打开，偶尔再也没有数据</summary>

计数减到零和删除定时器之间，另一个进程打开了设备。看看 `atomic_dec_and_mutex_lock()`。

</details>

<details>
<summary>提示 4：读者醒来读到 0 字节</summary>

`read` 返回 0 表示文件结束。被唤醒后发现队列又空了，应当继续等，而不是返回。

</details>

## 想一想

写进 `docs/notes/`：

1. 把进程上下文的 `spin_lock_bh()` 换成 `spin_lock()`，运行 `samples-test stress` 后看 `dmesg`。lockdep 的报告里，两条调用路径分别是哪两条？程序卡死了吗？
2. 只有一个生产者和一个消费者时，`kfifo` 不需要锁（见 `kfifo.h` 的注释）。本实验里消费者已经被互斥锁串行化了，自旋锁还在保护什么？去掉它需要改哪些地方？
3. 读 `drivers/iio/buffer/kfifo_buf.c`。`iio_read_kfifo()` 只拿一把互斥锁就调用 `kfifo_to_user()`，为什么可以？它和你的两段式读法相比少了哪次拷贝？缓冲区大小变化时它怎么处理，你的驱动如果要支持需要注意什么？
