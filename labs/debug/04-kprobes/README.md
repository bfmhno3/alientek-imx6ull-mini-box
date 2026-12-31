# 04-kprobes：在没有跟踪点的地方下探针

## 目标

面对一个不许修改、也没有任何跟踪点的模块，查出是谁在用错误的参数调用它、各返回了什么、某个函数花多长时间。做完后你应该能说清：kprobe、kretprobe、uprobe 分别挂在哪里；不重新编译怎样取到函数参数；探针的开销和限制。

- 硬件：可选。
- 资料：内核源码 `Documentation/trace/kprobes.rst`、`Documentation/trace/kprobetrace.rst`、`Documentation/trace/uprobetracer.rst`、`samples/kprobes/`。

## 动手前先想

1. 内核已经编译好了。怎样让它在执行某条指令时先去做点别的事？
2. 函数的第一个参数在哪里？字符串参数呢？
3. 函数有多个返回点。怎样在“返回时”插一脚？
4. 同一个函数正被几个线程同时执行。入口记下的时间怎样和对应的返回配上？

## 背景

### kprobe

kprobe 把目标地址的指令换成一条陷阱指令，处理完回调再单步（在 ARM 上是模拟）原指令。几乎任何内核函数都能挂，例外是探针机制自身和标了 `NOKPROBE_SYMBOL` 的函数。内联掉的函数没有符号，挂不上。

kretprobe 在入口处把返回地址换成跳板，函数返回时经过跳板执行回调。进行中的每次调用占一个实例（`maxactive`），实例里可以带私有数据（`data_size`、`ri->data`）。实例不够时漏掉的次数记在 `nmissed`。

uprobe 对用户程序做同样的事，位置用“文件路径 + 文件内偏移”指定，对所有运行这个文件的进程生效。32 位 ARM 的 uprobe 只支持 ARM 指令，不支持 Thumb。

### 不写代码：kprobe_events

tracefs 里写一行就能建一个事件：

```text
p:名字 模块:函数 变量=取值:类型 ...        # 入口
r:名字 模块:函数 变量=$retval:类型         # 返回
p:名字 /path/to/program:偏移 ...           # uprobe_events
```

删除是 `-:名字`。建好的事件在 `events/kprobes/` 或 `events/uprobes/` 下，和普通 tracepoint 一样能开关、过滤、挂 `hist`。

取值语法：`%r0` 寄存器，`+8(%r0)` 解引用，`+0(%r2):string` 读字符串。32 位 ARM 的调用约定是前四个参数在 `r0`-`r3`。**本内核的 ARM 没有 `$arg1` 这种写法**（缺 `HAVE_FUNCTION_ARG_ACCESS_API`），要自己写寄存器。

用户程序的偏移：`nm` 给出的是虚拟地址，要减去代码段的虚拟地址和它在文件中偏移之差。本实验构建时生成了 `/bin/vault-user.sym`：第一行 `# bias 0x...` 就是这个差值，后面是 `nm` 的输出。

### 写模块

```c
static struct kretprobe probe = {
	.kp.symbol_name = "函数名",
	.entry_handler = on_entry,
	.handler = on_return,
	.data_size = sizeof(自己的数据),
};
register_kretprobe(&probe);
```

回调在异常上下文里，不能睡眠。

### 本实验的对象

`support/vault.c`（给定，不许改）：四个内核线程往保险库存东西，`vault_store(struct vault *v, u32 key, const char *name)` 密钥不对就返回 `-EACCES`。正确密钥是源码里的 `VAULT_KEY`。其中一个线程有时拿错密钥；是哪个线程在加载时随机决定。往 `/sys/kernel/debug/vault/run` 写一个数，它们就尝试这么多次，全部完成后返回；`vault/stats` 是模块自己的计数。成功存入后调用耗时随机的 `vault_seal()`。

`programs/vault-user.c`：一个用户程序，`vault-user 20` 对 20 个抽屉调用 `pick_key()`。

### 要做的事

| 产物 | 做什么 |
| --- | --- |
| `scripts/k-args` | 用 kprobe 事件记录**密钥错误**的 `vault_store` 调用，打印 `trace`，每行带 `key=` 和 `name=` |
| `scripts/k-ret` | 用 kretprobe 事件统计返回值，每种打印一行 `<返回值> <次数>` |
| `scripts/k-user` | 在 `vault-user` 的 `pick_key` 上挂 uprobe，运行 `vault-user 20`，打印 `trace`，参数字段叫 `drawer` |
| `driver/seal_time.c` | 用 `register_kretprobe()` 测 `vault_seal()`，`/sys/kernel/debug/seal_time/stats` 输出 `count=%llu min_ns=%llu max_ns=%llu total_ns=%llu` |

`k-args`、`k-ret` 自己执行 `echo 200 >/sys/kernel/debug/vault/run`，结束时删掉自己建的事件。

## 步骤

```sh
just debug start 04-kprobes
just debug run 04-kprobes
```

```sh
mount -t tracefs none /sys/kernel/tracing
insmod /modules/vault.ko
cat /sys/kernel/debug/vault/stats
grep vault_ /proc/kallsyms
cat /bin/vault-user.sym | grep -E 'bias|pick_key'
```

先手工试通每条命令再写进脚本。

## 检查

```sh
just debug check 04-kprobes
```

检查脚本指定哪个线程拿错密钥（模块参数 `bad`），运行三个脚本，把结果和模块自己的计数逐一对账，再核对 `seal_time` 的次数和最大值，并确认卸载后没有残留的探针。

检查脚本看不出这些：

- 脚本是否真的用了探针：知道模块参数 `bad` 就能伪造输出。
- `seal_time` 里并发访问统计量有没有加保护：单核上撞上的机会很小。
- 卸载顺序：先删 debugfs 还是先注销探针，测不出区别。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-trace/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/debug/04-kprobes/work/build/` 里的。

## 提示

<details>
<summary>提示 1：写 <code>kprobe_events</code> 报错</summary>

`cat /sys/kernel/tracing/error_log` 指出出错位置。函数名写成 `vault:vault_store`，模块要先加载。

</details>

<details>
<summary>提示 2：过滤之后一行都没有</summary>

过滤写在事件目录的 `filter` 文件里，字段名是你起的那个。取值类型写 `:x32`，不写默认按 `unsigned long`。

</details>

<details>
<summary>提示 3：uprobe 写入成功但从不触发</summary>

偏移错了。`nm` 的地址要减去 `bias`。

</details>

## 想一想

写进 `docs/notes/`：

1. `cat /sys/kernel/debug/kprobes/list` 里 `[OPTIMIZED]`、`[FTRACE]` 是什么意思？本内核上你的探针是哪种？
2. 把 `seal_time` 的 `maxactive` 设为 1 会漏掉多少次？为什么单核上也会漏？
3. 读 `arch/arm/probes/kprobes/core.c` 里处理未定义指令的部分。原来那条指令是怎样“执行”的？哪些指令不能挂探针？
