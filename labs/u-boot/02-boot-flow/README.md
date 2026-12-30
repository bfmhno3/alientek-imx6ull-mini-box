# 02-boot-flow：跟踪 U-Boot 的启动

## 目标

用 GDB 从 U-Boot 的第一条指令跟到命令行，看到它把自己搬到内存顶端。做完后你应该能说清：`board_init_f`、重定位、`board_init_r` 各自为什么存在。

- 硬件：不需要。JTAG 调试器可选。
- 资料：U-Boot 的 [`doc/README.arm-relocation`](https://source.denx.de/u-boot/u-boot/-/blob/master/doc/README.arm-relocation)、源码本身。

## 动手前先想

1. Boot ROM 跳过来时 DDR 已经可用。为什么还要先跑一段 `board_init_f`，再把自己搬走？
2. 程序搬到别的地址后，代码里的绝对地址怎么办？

## 背景

| 阶段 | 位置 | 做什么 |
| --- | --- | --- |
| `_start` | `arch/arm/lib/vectors.S` | 异常向量表，跳到 `reset` |
| `reset` | `arch/arm/cpu/armv7/start.S` | SVC 模式、屏蔽中断、CP15 |
| `_main` | `arch/arm/lib/crt0.S` | 建立 C 环境：栈和 `gd` |
| `board_init_f` | `common/board_f.c` | 串口、DRAM 大小、规划内存顶端的布局 |
| `relocate_code` | `arch/arm/lib/relocate.S` | 拷贝自己，按重定位表修正地址 |
| `board_init_r` | `common/board_r.c` | 其余初始化 |
| `main_loop` | `common/main.c` | 倒数、命令行 |

`gd`（`struct global_data`）是搬家前唯一能写的全局数据，ARM 上它的地址固定放在 `r9`。

和裸机的 `start.S` 对照：你做过的设栈、清 `.bss`、设向量表，这里分别在哪一步？

## 步骤

```sh
just u-boot start 02-boot-flow
```

1. 在 `work/trace.gdb` 里补上第 2 到第 5 步。每一步停下后按注释里的格式打印一行，格式是 `flow: <名字> <键>=0x...`，检查脚本靠它读结果。
2. 手工调试比反复跑检查快。终端一：

   ```sh
   just u-boot run 02-boot-flow work -S -s     # 停在第一条指令
   ```

   终端二：

   ```sh
   just u-boot gdb 02-boot-flow
   ```

3. 注意搬家之后：符号表还是链接时的地址，要自己加上偏移。

## 检查

```sh
just u-boot check 02-boot-flow
```

检查只核对你打印的地址和栈指针，看不出你是否理解每个 initcall 做了什么。

## 上板

可选。参考答案只在 QEMU 里验证过。

- 有 JTAG：`just board jtag`，然后在 `work/build/out/` 里 `arm-none-eabi-gdb -ex 'target remote :3333' u-boot`。
- 没有 JTAG：在命令行执行 `bdinfo`，找 `relocaddr`、`reloc off`、`sp start`，和你在 QEMU 里看到的对照。

## 提示

<details>
<summary>提示 1：Ctrl-C 停下后 GDB 显示的函数名是错的</summary>

PC 在搬家后的副本里，而符号还指向原来的位置。需要用带偏移的 `add-symbol-file` 再加载一次。

</details>

<details>
<summary>提示 2：为什么用 `hbreak`</summary>

软断点要改写内存里的指令。搬家时改写过的指令会被一起拷走，或者你写进目标地址的断点被拷贝覆盖。硬件断点只比较地址。

</details>

<details>
<summary>提示 3：偏移从哪读</summary>

`struct global_data` 里的 `reloc_off`，在 `relocate_code` 处已经算好了。

</details>

## 想一想

写进 `docs/notes/`：

1. `board_init_f` 的 initcall 列表里，哪几项决定了 `relocaddr`？
2. Linux 的解压器也会搬移自己。两者的原因和做法有什么不同？
