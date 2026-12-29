# 04-timer：定时器

## 目标

用 GPT1 做一个自由运行的微秒计数器和精确延时，用 EPIT1 产生周期中断。做完后你应该能说清：内核里的 `clocksource` 和 `clockevent` 为什么是两样东西。

- 硬件：开发板、USB Type-C 线。没有板子也能完成 QEMU 部分。
- 资料：参考手册第 30 章（GPT）和第 24 章（EPIT）。

## 动手前先想

1. 01-led 的 `delay` 循环延时多久？换一个优化级别或 CPU 频率会怎样？
2. 32 位微秒计数器多久绕回一次？`if (now > start + us)` 在绕回时会出什么错？
3. 要“现在是什么时刻”和“10 ms 后叫我”，分别需要定时器的什么能力？

## 背景

两种定时器用法：

| 用法 | 外设 | 做法 |
| --- | --- | --- |
| 读时间 | GPT1 | 一直向上数，从不停，需要时读 `CNT` |
| 定时通知 | EPIT1 | 从 `LR` 向下数到比较值，产生中断，自动重装 |

两者都用 PERCLK 作时钟源，`clock_init()` 已经把它设成 24 MHz。GPT 经 24 分频得到 1 MHz，`CNT` 的单位就是微秒。EPIT1 的中断号是 SPI 56，即 GIC ID 88。

GPT 还有一个 “24 MHz 晶振直连” 的时钟源（`CLKSRC=5`），本实验不用：QEMU 不支持它。

`delay_us` 要写成：

```c
while (time_us() - start < us)
```

无符号减法按 2³² 取模，即使 `CNT` 在中途绕回，差值仍然正确。

## 步骤

```sh
just baremetal start 04-timer
```

本实验新增 `timer.c`（接口在 `lib/timer.h`），`main.c` 已经写好。其余模块默认用 `lib/`；想接着用自己前面的代码，复制到 `work/`。

1. `timer_init`：打开 GPT1 时钟，按手册 30.5.1 节的顺序配置。
2. `time_us`、`delay_us`。
3. `tick_init`、`ticks`：配置 EPIT1，用 `gic_enable` 注册处理函数。处理函数里要做什么？

## 检查

```sh
just baremetal check 04-timer
```

脚本让两个定时器互相对表，再用电脑的时钟独立核对一次（两个定时器错成同一个倍数时，互相对表发现不了）。

检查脚本看不出这些：

- 计数器绕回（约 71 分钟一次）。
- 晶振精度。
- `WFI` 期间定时器是否继续走：QEMU 里一直走，芯片上取决于 `WAITEN`。
- 时钟门控。

## 上板

这一步只把程序放进内存。参考答案只在 QEMU 里验证过。

1. 拨码拨到 USB 下载，一个终端运行 `just board console`。
2. 另一个终端运行：

   ```sh
   just board usb-boot labs/baremetal/04-timer/work/build/timer.imx
   ```

3. 用手机秒表核对 `uptime`，看 60 秒误差多少。LED 应每 0.5 秒翻转一次。

## 提示

<details>
<summary>提示 1：程序停在第一次测量上</summary>

节拍没来。查三处：`irq_enable()` 之前 GIC 是否放行了 ID 88；`EPIT1_CR` 的 `OCIEN` 和 `EN`；`ticks()` 返回的变量是否是 `volatile`。

</details>

<details>
<summary>提示 2：中断只来一次，或者多得停不下来</summary>

`EPIT1_SR` 是写 1 清零的。不清的话中断线一直有效。

</details>

<details>
<summary>提示 3：时间正好差 24 倍或 2 倍</summary>

核对 `PR`（分频系数是 `PR+1`）、`LR`（周期是 `LR+1` 个时钟）和时钟源选择。

</details>

## 想一想

写进 `docs/notes/`：

1. 选做：用节拍给 03-irq 的按键去抖。去抖应该放在中断处理函数里还是外面？
2. `wait_tick` 里“判断节拍、然后 `wfi`”之间恰好来了中断会怎样？为什么这个程序仍然能工作？换成只来一次的事件呢？
3. Linux 在这颗芯片上用哪个定时器？看启动日志和设备树里的 `gpt1`、`arm,armv7-timer`。
