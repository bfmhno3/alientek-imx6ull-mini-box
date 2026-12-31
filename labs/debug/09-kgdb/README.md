# 09-kgdb：通过串口调试运行中的内核

## 目标

让内核停下来，用 GDB 经串口连上去：看当前是谁、加载模块符号、在模块函数上下断点、读写变量、再放它继续跑。做完后你应该能说清：kgdb 和 JTAG 调试的区别；停住内核意味着什么；模块的符号为什么要单独加载。

- 硬件：可选。
- 资料：内核源码 `Documentation/process/debugging/kgdb.rst`、`Documentation/process/debugging/gdb-kernel-debugging.rst`、`Documentation/admin-guide/sysrq.rst`、`scripts/gdb/`。

## 动手前先想

1. 板子只有一个串口。控制台和调试器怎样共用它？
2. 内核停在断点上时，定时器、中断、看门狗怎么办？
3. GDB 读了 `vmlinux` 的符号。模块的函数它认识吗？缺什么信息？
4. 断点是怎样实现的？内核代码段不是只读的吗？

## 背景

### kgdb

kgdb 是内核里的 GDB 桩。`kgdboc=ttymxc0,115200`（“kgdb over console”）让它用控制台的串口。进入调试器有三种方式：内核出错、执行到编译进去的断点、或者

```sh
echo g >/proc/sysrq-trigger
```

停住后整个系统都停了：没有调度、没有中断处理。停住前后内核不打任何提示，串口上只剩 GDB 协议。

连接：

```text
(gdb) target remote /dev/ttyUSB0        # 真板：先退出 tio，set serial baud 115200
(gdb) target remote /tmp/kgdb.sock      # QEMU
```

kgdb 把每个任务呈现为一个 GDB 线程，`info threads` 里能看到任务名，停住时选中的就是当前任务。

### 模块符号

模块加载到哪里在运行时才知道。`scripts/gdb` 提供的 `lx-symbols <目录>` 读内核的模块链表，再对目录里匹配的 `.ko` 执行 `add-symbol-file`。其他 `lx-` 命令：`lx-dmesg`、`lx-ps`、`lx-lsmod`（`apropos lx` 列出全部）。它们是 Python 脚本，所以要用带 Python 的 `gdb`（`nix develop .#kernel` 里的），`arm-none-eabi-gdb` 不行。`vmlinux` 旁边的 `vmlinux-gdb.py` 需要用 `add-auto-load-safe-path` 允许自动加载。

### 单步的限制

32 位 ARM 的 kgdb 不支持硬件单步，GDB 靠在下一条指令插软件断点来模拟。能用但慢，遇到异常返回之类的指令会出问题。尽量用断点和 `continue`，用完即删的断点用 `tbreak`。

### 本实验的对象

`support/plant.c`（给定）：内核线程每 200 ms 调一次 `plant_step()`，目标值不对所以永远到不了终点。`scripts/scene`（给定）用作 `rdinit=/bin/scene`：加载模块后执行 `echo g`，让内核停在调试器里。

### 要做的事

写 `work/kgdb.gdb`。它在 GDB 连上之后执行，工作目录是变体的 `build/`（里面的 `support/` 有带调试信息的 `plant.ko`）。依次：

1. 打印 `kgdb: stopped comm=<当前任务名>`；
2. 加载模块符号，让内核跑到下一次 `plant_step()`，打印 `kgdb: step secret=<值> target=<值>`（十进制）；
3. 把 `target` 改成 `secret`，`detach`，让内核继续。内核应打印 `plant: target reached`。

## 步骤

```sh
just debug start 09-kgdb
```

手工走一遍。终端 1 启动 QEMU，控制台接到一个套接字上，本终端只显示输出：

```sh
bootargs='kgdboc=ttymxc0,115200 rdinit=/bin/scene plant_seed=7' \
  console_socket=/tmp/kgdb.sock just debug run 09-kgdb
```

看到 `attach GDB` 后，在终端 2：

```sh
repo=$(git rev-parse --show-toplevel)
cd labs/debug/09-kgdb/work/build
nix develop "$repo#kernel" -c gdb -iex "add-auto-load-safe-path $repo/src/build-linux-trace" \
  -ex 'target remote /tmp/kgdb.sock' "$repo/src/build-linux-trace/vmlinux"
```

用完在终端 1 按 Ctrl-C 结束 QEMU。

## 检查

```sh
just debug check 09-kgdb
```

检查脚本用随机的 `plant_seed` 启动，运行你的 `kgdb.gdb`，核对两行输出和随后的内核日志。

检查脚本看不出这些：

- 值是从内核里读出来的还是按源码算出来的。
- 除了 `plant_state.target` 你还改了什么。
- 真串口上的问题：波特率、终端程序占着串口。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/09-kgdb/work/build/` 里的，`bootargs` 加 `kgdboc=ttymxc0,115200 rdinit=/bin/scene plant_seed=7`。看到 `attach GDB` 后**退出 `tio`**（控制台和 kgdb 共用一个口，不能同时开），再让 GDB 连 `/dev/ttyUSB0`：

```text
(gdb) set serial baud 115200
(gdb) target remote /dev/ttyUSB0
```

## 提示

<details>
<summary>提示 1：<code>lx-symbols</code> 找不到命令</summary>

启动日志里应有自动加载脚本被拒绝的提示。`add-auto-load-safe-path` 要在读 `vmlinux` 之前给（`-iex`）。

</details>

<details>
<summary>提示 2：<code>plant_step</code> 没有定义</summary>

先 `lx-symbols support`。如果它失败，可以手工来：沿 `modules` 链表找到模块的 `.text` 地址，再 `add-symbol-file support/plant.ko <地址>`。

</details>

<details>
<summary>提示 3：<code>detach</code> 之后内核又停住了</summary>

还有断点留在内核里。`info breakpoints`。

</details>

## 想一想

写进 `docs/notes/`：

1. 打开 `set debug remote 1`，下一个断点。GDB 发了哪些包？内核里的代码被改成了什么（`x/i plant_step`）？
2. 读 `arch/arm/kernel/kgdb.c`。它认识哪几个命令？为什么没有单步？
3. 产品内核带着 kgdb 出厂有什么风险？
