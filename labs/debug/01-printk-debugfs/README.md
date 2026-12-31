# 01-printk-debugfs：动态打印和 debugfs

## 目标

给一个能跑但“看不见”的模块装上观测手段：debugfs 里的状态文件和可调参数，以及平时关着、需要时打开的调试打印。做完后你应该能说清：`printk` 的级别和控制台级别是什么关系；`pr_debug()` 不开的时候代价是什么；怎样只打开一个模块、一个文件或一行的打印；debugfs 和 sysfs 各放什么。

- 硬件：可选。
- 资料：内核源码 `Documentation/admin-guide/dynamic-debug-howto.rst`、`Documentation/core-api/printk-basics.rst`、`Documentation/filesystems/debugfs.rst`、`Documentation/filesystems/seq_file.rst`。

## 动手前先想

1. 一个每 10 ms 执行一次的函数里放 `pr_info()`，115200 波特的串口跟得上吗？一行 60 个字符要发多久？
2. 现场的设备出了问题，内核是发布版本。你想看某个驱动里的调试信息，又不想重新编译，需要内核事先做了什么？
3. `cat` 一个文件时，内容是什么时候生成的？分两次 `read` 读完，两次之间数据变了会怎样？
4. 模块正在卸载，这时有人还开着它的 debugfs 文件。谁应该先消失？

## 背景

### printk 的级别

`pr_err()`、`pr_warn()`、`pr_info()`、`pr_debug()` 都进内核的环形缓冲区，`dmesg` 读它。级别数字小于控制台级别（`/proc/sys/kernel/printk` 的第一个数）的消息还会立刻打到控制台，这一步是同步往串口写，很慢。

`pr_debug()` 有三种下场：

| 内核配置和编译选项 | 结果 |
| --- | --- |
| 有 `CONFIG_DYNAMIC_DEBUG` | 编译进去，默认关闭，运行时按需打开；关闭时只是一条被打过补丁的跳转 |
| 没有，但编译时定义了 `DEBUG` | 当作 `printk(KERN_DEBUG ...)` |
| 都没有 | 什么代码都不生成 |

本实验内核开了 `CONFIG_DYNAMIC_DEBUG`。控制文件是 `/sys/kernel/debug/dynamic_debug/control`，每行一个调用点，写入“匹配条件 + 标志”来开关：

```sh
grep conveyor /sys/kernel/debug/dynamic_debug/control
echo 'module conveyor +p' >/sys/kernel/debug/dynamic_debug/control
echo 'func conveyor_move +pfmlt' >/sys/kernel/debug/dynamic_debug/control
echo 'file conveyor.c line 40-60 -p' >/sys/kernel/debug/dynamic_debug/control
```

`p` 打印，`f`、`m`、`l`、`t` 分别在前面加函数名、模块名、行号、线程号。模块还没加载时可以用参数 `dyndbg=+p`，内置代码用内核命令行 `dyndbg="file foo.c +p"`。

频繁触发的路径用 `pr_debug_ratelimited()` 或干脆用跟踪点（见 [03-ftrace](../03-ftrace/README.md)）。

### debugfs

sysfs 是稳定的用户接口，一个文件一个值；debugfs 是给开发者的，格式随意，发布时可以整个关掉。所以内核代码不应检查 `debugfs_create_*()` 的返回值来决定功能能否工作：返回的错误指针直接传给后续调用就行。

| 需求 | 用法 |
| --- | --- |
| 只读的几行文本 | `DEFINE_SHOW_ATTRIBUTE(name)`，实现 `name_show(struct seq_file *, void *)` |
| 读写一个整数，写入时要检查 | `DEFINE_DEBUGFS_ATTRIBUTE(fops, get, set, fmt)` 配 `debugfs_create_file_unsafe()` |
| 读写一个整数，不用检查 | `debugfs_create_u32()` 一类 |
| 删除 | `debugfs_remove()`，连子目录一起删，并等正在执行的读写返回 |

### 要实现的行为

模块 `conveyor.ko` 模拟一条传送带：16 个槽的环上放着 12 件货物，延迟工作每 `period_ms`（模块参数，默认 100，范围 10-10000）把队头的一件搬走，在队尾补一件新的。搬运逻辑已经给好，你要加：

- `/sys/kernel/debug/conveyor/state`：一行 `head=%u tail=%u moved=%llu`。
- `/sys/kernel/debug/conveyor/items`：从队头到队尾每件一行 `slot %u item %u`。
- `/sys/kernel/debug/conveyor/period_ms`：读写；越界返回 `-EINVAL`；改完立刻按新周期走。
- 每次搬运一条 `pr_debug()`：`moved item %u from slot %u`。
- 卸载时删掉整个目录。

## 步骤

```sh
just debug start 01-printk-debugfs
```

补全 `work/driver/conveyor.c`，然后：

```sh
just debug run 01-printk-debugfs
```

```sh
insmod /modules/conveyor.ko
cd /sys/kernel/debug/conveyor
cat state items period_ms
echo 'module conveyor +pf' >/sys/kernel/debug/dynamic_debug/control
dmesg | tail
echo 'module conveyor -p' >/sys/kernel/debug/dynamic_debug/control
echo 1000 >period_ms
rmmod conveyor
insmod /modules/conveyor.ko dyndbg=+p
cat /proc/sys/kernel/printk
dmesg -n 8                     # now every message reaches the console too
```

## 检查

```sh
just debug check 01-printk-debugfs
```

检查脚本读三个文件并核对彼此一致，试合法和非法的周期，验证调试打印默认关闭、能用动态打印开关、能用 `dyndbg=+p` 从加载起打开，最后是卸载、泄漏、内核日志、`checkpatch.pl` 和 sparse。

检查脚本看不出这些：

- 你用的是 `pr_debug()` 还是别的可动态开关的接口（`dev_dbg()` 也行）。
- `show` 函数里有没有加锁：读到一半数据变化的窗口很小。
- `debugfs_remove()` 和 `cancel_delayed_work_sync()` 的先后顺序对不对。顺序反了，只有在卸载的瞬间有人写 `period_ms` 时才出事。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/01-printk-debugfs/work/build/` 里的。在真串口上试试 `dmesg -n 8` 后把周期设成 10，感受一下控制台打印对系统的影响。

## 提示

<details>
<summary>提示 1：<code>echo</code> 一个越界的值没有报错</summary>

`set` 回调的返回值就是 `write` 的结果。检查了范围但返回 0，写的人什么都不知道。

</details>

<details>
<summary>提示 2：改了周期，要等很久才生效</summary>

已经排队的延迟工作不会自己改时间。看看 `mod_delayed_work()`。

</details>

<details>
<summary>提示 3：<code>rmmod</code> 时 Oops</summary>

取消工作之后，还有谁能重新安排它？

</details>

## 想一想

写进 `docs/notes/`：

1. `grep conveyor /sys/kernel/debug/dynamic_debug/control` 的每一列是什么？打开打印前后哪里变了？
2. 把 `pr_debug` 换成 `pr_info`，周期设 10 ms，`dmesg -n 8`。串口控制台上敲命令有什么感觉？缓冲区多久被刷掉一轮（看 `CONFIG_LOG_BUF_SHIFT`）？
3. 读 `include/linux/debugfs.h` 里 `DEFINE_DEBUGFS_ATTRIBUTE` 和 `fs/debugfs/file.c` 里的 `debugfs_file_get()`。文件被删除时，正在进行的 `read` 会怎样？之后的 `read` 呢？
