# 05-ddr：让 DDR 工作

## 目标

按颗粒手册算出内存控制器（MMDC）的关键参数，写进 DCD；做一次时序校准；写内存测试证明 512 MB 可用。做完后你应该能说清：为什么上电后 DDR 不能直接用，是谁在什么时候把它配好的。

- 硬件：开发板、USB Type-C 线。没有板子也能完成 QEMU 部分，但 DDR 参数只有真板能验证。
- 资料：参考手册第 35 章（MMDC）和 8.7.2 节（DCD），`just refs` 下载的 `nt5cc256m16ep-datasheet.pdf`，[核心板总结](../../../docs/imx6ull-core-v2.0-schematic.md)。

## 动手前先想

1. SRAM 上电就能读写，DRAM 为什么要初始化，还要不停刷新？
2. 配置 DDR 的代码能放在 DDR 里运行吗？校准呢？
3. 只写一个数再读回来，能发现哪些故障，发现不了哪些？

## 背景

### 谁配置 DDR

`.imx` 镜像里可以带一张 DCD（Device Configuration Data）表：一串“地址、值”。Boot ROM 在加载程序之前照着写寄存器。`mkimage` 从 `ddr.cfg` 生成它。

颗粒是 NT5CC256M16EP：256M × 16，15 位行地址、10 位列地址、8 个 bank，一共 512 MB。DDR 起始地址是 `0x80000000`。

### 从纳秒到寄存器值

MMDC 时钟约 400 MHz（实际 396 MHz），按 2.5 ns 一拍算偏保守。时序寄存器里填的是**拍数减 1**，拍数是“要求的时间 ÷ 2.5 ns”向上取整。

例如 tRFC 要求 260 ns：260 ÷ 2.5 = 104 拍，寄存器填 103。

本颗粒（DDR3L-1600 档）用得到的参数：

| 参数 | 含义 | 要求 |
| --- | --- | --- |
| tRFC | 刷新一次要多久 | 260 ns |
| tXS | 退出自刷新后多久能发命令 | tRFC + 10 ns |
| tRCD | 打开一行到读写列 | 13.75 ns |
| tRP | 关闭一行 | 13.75 ns |
| tRC | 同一 bank 两次打开行的间隔 | 48.75 ns |
| tRAS | 行至少打开多久 | 35 ns |
| tWR | 写完到关闭行 | 15 ns |

自己到颗粒手册里找到这张表，核对一遍。

### 校准

时钟和数据线在板上有长短差异。MMDC 有可调延迟线，硬件能自动扫描出数据窗口并取中点：读 DQS 门控、读延时、写延时三步。`ddr.cfg` 里现有的校准值是在 NXP 的 EVK 板上测的，本板应该用自己测的值。

### 内存测试

| 测试 | 找什么 | 访问量 |
| --- | --- | --- |
| 数据线 | 某根数据线固定或短接 | 一个字 |
| 地址线 | 某根地址线固定或短接 | 每根线一个字 |
| 区间 | 坏单元 | 每个字 |

## 步骤

```sh
just baremetal start 05-ddr
```

本实验新增 `ddr.cfg`、`memtest.c`、`mmdc.c`。`main.c` 和 `faults.c` 已经写好。串口、定时器等默认用 `lib/`；想用自己前面的代码，复制到 `work/`。

1. `ddr.cfg`：补上值为 0 的四行。`MDCFG0`、`MDCFG1` 按上表计算（字段布局见手册 35.12.4、35.12.5 节）；`MDCTL`、`MDASP` 由颗粒的几何参数决定（35.12.1、35.12.15 节）。同一个寄存器里的其他字段，参照 DDR3 的 400 MHz 配置填，并在提示 2 里对照。
2. `memtest.c`：三个测试函数。`faults.c` 用 MMU 伪造坏内存来检验它们。
3. `mmdc.c`：补上三段校准（手册 35.11.3 到 35.11.5 节）。保存和恢复的框架已经给出。

注意 `ddr.cfg` 开头把所有时钟门控都打开了：在这个实验里，漏开某个外设时钟不会被发现。

## 检查

```sh
just baremetal check 05-ddr
```

QEMU 没有 MMDC：内存本来就能用，校准一定超时失败（`calibration failed`）并保留原值。脚本只能看 DCD 里的数值和校准写寄存器的顺序。

检查脚本看不出这些：

- DDR 参数在真板上能否工作。
- 校准结果对不对，时序余量多大。
- 信号完整性、温度变化下是否稳定。

## 上板

**先让检查通过再上板**：DCD 里的值错了，Boot ROM 可能直接卡住。断电即可恢复，不会损坏板子。参考答案只在 QEMU 里验证过，DDR 部分需要你在板上确认。

1. 拨码拨到 USB 下载，一个终端运行 `just board console`。
2. 另一个终端运行：

   ```sh
   just board usb-boot labs/baremetal/05-ddr/work/build/ddr.imx
   ```

3. 记下打印的 `sctlr`、`mdctl`、`mdasp`。
4. 记下 `calibration after` 的三行，和 `calibration before`（即 DCD 里的值）对比。多次上电看它们波动多大。
5. 测试通过后输入 `f` 做全量测试。
6. 把校准值填回 `ddr.cfg`，重新编译下载，再测一遍。

## 提示

<details>
<summary>提示 1：MDCTL 的字段</summary>

`SDE_0`（位 31）启用 CS0；`ROW`（26:24）编码 15 位行地址时是 4，不是 15；`COL`（22:20）编码 10 位列地址时是 1；`BL`（位 19）置 1 表示突发长度 8；`DSIZ`（17:16）为 0 表示 16 位总线。

</details>

<details>
<summary>提示 2：参考值</summary>

`MDCFG0 = 0x676B52F3`，`MDCFG1 = 0xB66D0B63`，`MDCTL = 0x84180000`，`MDASP = 0x4F`。先自己算，再来对照；逐字段解释你和它的差别。

</details>

<details>
<summary>提示 3：MDASP 为什么是 0x4F</summary>

`CS0_END` 以 32 MB 为单位，填“结束地址 ÷ 32 MB − 1”。DDR 从 `0x80000000` 开始，长 512 MB。

</details>

<details>
<summary>提示 4：地址线测试怎么做</summary>

只访问“偏移为 2 的幂”的地址，每个写不同的值。全部写完再读：如果两个地址其实是同一个单元，先写的值会被后写的盖掉。想一想偏移 0 应该最先写还是最后写。

</details>

## 想一想

写进 `docs/notes/`：

1. 打印出的 `sctlr` 说明 Boot ROM 把 CPU 留在什么状态？`lib/start.S` 清掉的位为什么看不到了？
2. DCD 有大小限制吗？Boot ROM 不支持 DCD 的启动方式下，DDR 该由谁配置？看 U-Boot 的 SPL。
3. 内存测试开着 D-cache 跑会有什么问题？
4. 内核自带 `memtest=` 启动参数，看 `mm/memtest.c`，它用什么图案？
