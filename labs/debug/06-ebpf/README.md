# 06-ebpf：用 eBPF 写自己的观测程序

## 目标

用 C 写一个 eBPF 程序和它的加载器（libbpf，CO-RE），回答现成工具答不了的问题：`read` 的延迟分布是什么样、慢的那一批来自哪个设备和进程。做完后你应该能说清：eBPF 程序在哪里运行、凭什么不会弄坏内核；map 和 ring buffer 怎样把数据带回用户态；CO-RE 解决什么问题；32 位内核上的特殊之处。

- 硬件：可选。
- 资料：内核源码 `Documentation/bpf/`（`libbpf/`、`map_hash.rst`、`ringbuf.rst`、`verifier.rst`、`btf.rst`）、`tools/lib/bpf/bpf_helpers.h`、`tools/lib/bpf/bpf_core_read.h`。

## 动手前先想

1. 要统计一百万次 `read` 的延迟分布。把每次的耗时都传到用户态再统计，和在内核里直接累加直方图，差多少？
2. 让用户加载的代码在内核里运行，内核必须保证什么？
3. 程序在电脑上编译，内核在板子上。结构体成员的偏移对不上怎么办？
4. 内核是 32 位的。eBPF 的寄存器是 64 位的。读一个内核指针时会发生什么？

## 背景

### 结构

```text
readlat.bpf.c  --clang-->  readlat.bpf.o  --bpftool gen skeleton-->  readlat.skel.h
readlat.c      --gcc + libbpf-->  readlat（在板子上运行，内嵌上面的目标文件）
```

加载时 libbpf 读内核的 BTF（`/sys/kernel/btf/vmlinux`），按实际偏移改写指令（CO-RE），再交给内核。校验器逐条走一遍程序：每个内存访问都要可证明在界内，循环要能证明会结束。通过后由 JIT 编译成机器码；JIT 不支持的指令由解释器执行。

| 东西 | 用途 |
| --- | --- |
| `SEC("kprobe/函数")`、`SEC("kretprobe/函数")` | 挂在哪里 |
| `BPF_MAP_TYPE_HASH` | 按线程号存开始时间 |
| `BPF_MAP_TYPE_ARRAY` | 直方图 |
| `BPF_MAP_TYPE_RINGBUF` | 一条条的事件 |
| `const volatile` 全局变量 | 加载前由用户态设置的常量 |
| `bpf_ktime_get_ns()`、`bpf_get_current_pid_tgid()`、`bpf_get_current_comm()` | 常用助手函数 |

### 32 位内核上的坑

这是本实验的重点。BPF 是 64 位机器：`long` 和指针在 BPF 程序里是 8 字节，在本内核里是 4 字节。

- **寄存器**。`ctx` 指向内核的 `struct pt_regs`，是 18 个 32 位数。`bpf_tracing.h` 里的 `BPF_KPROBE`、`PT_REGS_PARM1` 按 BPF 自己的类型宽度理解结构体，读出来会带上相邻寄存器。自己声明 `struct arm_regs { __u32 r[18]; }`。
- **指针成员**。`BPF_CORE_READ(file, f_inode)` 会读 8 字节。要先读 4 字节到一个 `__u32`，再转成指针：

  ```c
  __u32 pointer = 0;

  bpf_core_read(&pointer, sizeof(pointer), &file->f_inode);
  ```

内核结构只需声明用到的成员，加 `__attribute__((preserve_access_index))`，偏移由 CO-RE 填。指针成员声明成 `void *` 即可。

另外，32 位 ARM 的 JIT 不支持 64 位除法等一些指令。时间差先转成 `__u32` 再除，能放下 4 秒以内的值。

### 本实验的对象

`support/slowdev.c`（给定）：`/dev/slowdev0`、`/dev/slowdev1` 的 `read` 通常很快，其中一个偶尔慢得多。驱动函数是 `slowdev_read(struct file *, char __user *, size_t, loff_t *)`。`/sys/kernel/debug/slowdev/stats` 是它自己的计数。`slow-reader <次设备号> <次数> <进程名>` 产生负载。

### 要实现的行为

`bpf/readlat.bpf.c` 和 `bpf/readlat.c`，程序名 `readlat`：

- `readlat [-t 阈值微秒] [-d 秒]`。
- 挂好探针后打印一行 `ready`。
- 超过阈值的每次读打印 `slow comm=%s pid=%u minor=%u us=%u`（经 ring buffer）。
- 结束时打印两个次设备号各自的 log2 直方图，每个非空的格子一行：`hist minor=%u low_us=%u count=%llu`。`low_us` 是格子下界：0、2、4、8……

## 步骤

```sh
just debug start 06-ebpf
just debug run 06-ebpf
```

```sh
insmod /modules/slowdev.ko
readlat -t 60000 -d 20 &
slow-reader 0 100 reader0
slow-reader 1 80 reader1
cat /sys/kernel/debug/slowdev/stats
```

构建出错时看 `work/build/build.log`。校验器拒绝时，libbpf 会打印它走到哪条指令、寄存器里是什么。

## 检查

```sh
just debug check 06-ebpf
```

检查脚本确认内核有 BTF，在 `readlat` 运行时读两个设备，要求直方图总数等于读的次数、慢峰只来自一个设备、事件数和驱动自己数的一致且指向正确的进程，结束后没有残留探针。

检查脚本看不出这些：

- 输出是否真来自 eBPF（而不是比如读了驱动的 `stats`）。
- 有没有按 32 位的宽度读内核数据：读错了可能碰巧也对。
- 多核下 map 更新的并发。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/06-ebpf/work/build/` 里的。在开发机上编好的 `readlat` 不用改就能在板上运行，这就是 CO-RE。

## 提示

<details>
<summary>提示 1：加载时报 <code>invalid bpf_context access</code></summary>

`ctx` 只能按对齐的宽度访问，且不能超出 72 字节。检查你声明的寄存器结构。

</details>

<details>
<summary>提示 2：读出的次设备号是随机数</summary>

`pointer` 读了几个字节？它的高 32 位是什么？

</details>

<details>
<summary>提示 3：<code>infinite loop detected</code> 或 <code>back-edge</code></summary>

循环次数要在编译期有上界。

</details>

## 想一想

写进 `docs/notes/`：

1. 用 `bpftool` 的做法对照：在电脑上 `bpftool btf dump file src/build-linux-trace/vmlinux format c` 能得到什么？`vmlinux.h` 的做法和本实验手写结构体各有什么利弊？
2. `__sync_fetch_and_add()` 在本内核上是 JIT 编译的还是解释执行的？看 `arch/arm/net/bpf_jit_32.c`。改用 per-CPU 数组要改哪些地方？
3. 同样的问题用 [03-ftrace](../03-ftrace/README.md) 的 `hist` 触发器能做到哪一步？做不到的是什么？
