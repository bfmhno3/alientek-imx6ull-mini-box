# 04-boot-trace：从 zImage 到第一条用户态指令

## 目标

用 GDB 跟踪内核启动的全程：解压器、`head.S`、`start_kernel`、一个 initcall、第一个用户程序。做完后你应该能说清：MMU 是在哪打开的，内核什么时候第一次离开特权模式。

- 硬件：不需要。JTAG 调试器可选。
- 资料：`Documentation/arch/arm/booting.rst`、`arch/arm/boot/compressed/head.S`、`arch/arm/kernel/head.S`、`init/main.c`。

## 动手前先想

1. `zImage` 里压缩的内核要解压到哪里？解压器自己占着那块内存怎么办？
2. `vmlinux` 的符号都在 `0xc0000000` 以上，内核刚开始运行时内存却在 `0x80000000`。那时的符号怎么用？

## 背景

| 阶段 | 位置 | 状态 |
| --- | --- | --- |
| zImage 入口 | `arch/arm/boot/compressed/head.S` | MMU 关，`r2` 是设备树地址 |
| `stext` | `arch/arm/kernel/head.S` | MMU 关，代码按虚拟地址链接，却在物理地址运行 |
| `__mmap_switched` | `arch/arm/kernel/head-common.S` | MMU 开，清 `.bss`，设栈 |
| `start_kernel` | `init/main.c` | 第一个 C 函数 |
| `do_initcalls` | `init/main.c` | 驱动在这里初始化 |
| `run_init_process` | `init/main.c` | 变成 PID 1 要运行的程序 |

本板内存从物理地址 `0x80000000` 开始，内核的线性映射从虚拟地址 `0xc0000000` 开始，所以两者相差 `0x40000000`。QEMU 直接加载时把 `zImage` 放在 `0x80010000`；经 U-Boot 启动时地址由 `bootz` 决定。

### 不用 GDB 也能看

加内核参数 `initcall_debug`（配合 `ignore_loglevel`），每个 initcall 打印进出和耗时。启动日志里 `Run /init as init process` 就是 `run_init_process` 之前的那一行。真板上没有调试器时，这是主要手段。

## 步骤

```sh
just linux start 04-boot-trace
```

1. 补全 `work/trace.gdb` 的第 2 到第 6 步，按注释里的格式打印，检查脚本靠它读结果。
2. 手工调试比反复跑检查快。终端一：

   ```sh
   just linux run 04-boot-trace work -S -s     # 停在第一条指令
   ```

   终端二：

   ```sh
   just linux gdb 04-boot-trace
   ```

   `$user_entry` 要自己设，值是 `arm-none-eabi-readelf -h work/build/busybox` 里的入口地址。之后可以 `source ../trace.gdb`。
3. 每到一站看一看：`x/8i $pc`、`bt`、`info registers cpsr`。

## 检查

```sh
just linux check 04-boot-trace
```

检查只核对你打印的地址和寄存器，看不出你是否理解两站之间发生了什么。

## 上板

可选。参考答案只在 QEMU 里验证过。

- 有 JTAG：`just board jtag`，然后 `arm-none-eabi-gdb -ex 'target remote :3333' src/build-linux/vmlinux`。`zImage` 的地址换成你 `bootz` 用的那个，解压目标仍是 `0x80008000`。
- 没有 JTAG：在 `bootargs` 里加 `initcall_debug ignore_loglevel`，启动后 `dmesg | grep initcall`，找出最慢的几个。

## 提示

<details>
<summary>提示 1：断点设了却停不下来</summary>

两个常见原因。软断点（`break`）要改写内存，解压器随后把内核写到那里，断点被覆盖，用 `hbreak`/`thbreak`。MMU 打开之前按虚拟地址设的断点永远不会命中。

</details>

<details>
<summary>提示 2：`hbreak` 报不能插入</summary>

Cortex-A7 只有 6 个硬件断点。用 `thbreak`（命中一次即删除）。

</details>

<details>
<summary>提示 3：停在函数名上但 `$lr` 不对</summary>

`thbreak name` 停在函数的序言之后，那时 `lr` 可能已经被改过。`thbreak *name` 停在第一条指令。

</details>

## 想一想

写进 `docs/notes/`：

1. 打开 MMU 的那一刻，PC 还是物理地址。内核怎样保证下一条指令还能取到？
2. 从 `run_init_process` 到用户态第一条指令之间，内核没有“跳转”到用户程序。它是怎么过去的？
