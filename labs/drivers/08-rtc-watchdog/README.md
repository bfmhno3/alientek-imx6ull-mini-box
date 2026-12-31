# 08-rtc-watchdog：实时时钟与看门狗

## 目标

写两个驱动：`rtc_mini.ko` 把 SNVS 里的实时计数器交给 RTC 子系统（`hwclock`、闹钟），`wdt_mini.ko` 把 WDOG1 交给看门狗子系统。做完后你应该能说清：syscon 为什么存在、怎样读一个正在走的多字寄存器、子系统框架怎样把 `/dev/rtc0` 和 `/dev/watchdog0` 变成几个回调、一个“关不掉”的硬件怎样向框架交代。

- 硬件：可选。掉电走时需要底板上的纽扣电池，先对照原理图确认它接在 SNVS 电源上。
- 资料：i.MX6ULL 参考手册的 SNVS 和 WDOG 章节；内核源码里的 `Documentation/driver-api/rtc.rst`、`Documentation/watchdog/watchdog-api.rst`、`Documentation/watchdog/watchdog-kernel-api.rst`、`drivers/mfd/syscon.c`；`arch/arm/boot/dts/nxp/imx/imx6ul.dtsi` 里的 `snvs` 和 `wdog1` 节点。

## 动手前先想

1. 计数器有 47 位，寄存器只有 32 位宽。读高半部分和低半部分之间它进位了，会读出什么？
2. SNVS 里除了时钟，还有关机控制和电源键。三个驱动各自 `ioremap` 同一段寄存器会有什么问题？
3. 看门狗一旦打开就关不掉。那么用户进程关闭 `/dev/watchdog0` 之后，系统应该复位还是继续运行？
4. 一个卡死的系统怎样执行 `reboot`？为什么重启功能常常放在看门狗驱动里？

## 背景

### SNVS 实时计数器

SNVS 分高功耗（HP）和低功耗（LP）两个域，LP 域在主电源断开后仍可由电池供电。本实验只用 LP 域。设备树节点 `snvs-rtc-lp` 是 `snvs` 的子节点，它没有自己的 `reg`：`regmap = <&snvs>` 指向整个 SNVS 的寄存器（syscon），`offset = <0x34>` 说 LP 寄存器从哪里开始。用 `syscon_regmap_lookup_by_phandle()` 取得 regmap。

下表的偏移相对于 `offset`：

| 寄存器 | 偏移 | 内容 |
| --- | --- | --- |
| LPCR | 0x04 | bit 0 `SRTC_ENV` 计数器走；bit 1 `LPTA_EN` 闹钟比较；bit 3 `LPWUI_EN` 闹钟可唤醒 |
| LPSR | 0x18 | bit 0 `LPTA` 闹钟到了，写 1 清除 |
| LPSRTCMR / LPSRTCLR | 0x1c / 0x20 | 47 位计数器的高 15 位和低 32 位 |
| LPTAR | 0x24 | 闹钟时间，单位是秒 |
| LPPGDR | 0x30 | 电源毛刺检测器，初始化时写 `0x41736166`，再清一次 LPSR |

计数器按 32.768 kHz 递增，所以 `秒 = 计数值 >> 15`。要点：

- **读**：计数器在走，连续读两次，两次一致才可信。
- **写**：先清 `SRTC_ENV` 并等它读回 0，写两个计数寄存器，再置位。
- **跨时钟域**：改闹钟使能之后，要等几个 32 kHz 周期才生效。可以等计数器前进 3。
- **中断**：闹钟是一次性的。在硬中断里关掉使能、清状态，然后 `rtc_update_irq()`。

### RTC 子系统

`devm_rtc_allocate_device()` 得到 `struct rtc_device`，填 `ops` 和 `range_max`，再 `devm_rtc_register_device()`。回调之间由框架加锁。时间在 `struct rtc_time` 和秒数之间用 `rtc_time64_to_tm()`、`rtc_tm_to_time64()` 转换。

sysfs 里的 `wakealarm` 只在设备“能唤醒系统”时出现。能（`device_set_wakeup_capable()`）和已启用（`power/wakeup` 里写着 `enabled`）是两回事：`device_init_wakeup()` 两样一起做，而内核的 alarmtimer 会占住第一个已启用唤醒的 RTC 并持有它的模块引用，之后 `rmmod` 就失败。本实验只声明“能”，需要唤醒时由用户 `echo enabled >power/wakeup`；卸载时记得撤销。用 `devm_pm_set_wake_irq()` 说明哪个中断负责唤醒。

### WDOG1

寄存器都是 **16 位**，用 `readw()`、`writew()`。

| 寄存器 | 偏移 | 内容 |
| --- | --- | --- |
| WCR | 0x00 | bit 15:8 `WT` 超时，单位 0.5 s，0 表示 0.5 s；bit 5 `WDA`、bit 4 `SRS` 写 0 分别触发 WDOG_B 和软件复位；bit 3 `WDT` 超时拉 WDOG_B；bit 2 `WDE` 使能；bit 0 `WDZST` 低功耗时暂停 |
| WSR | 0x02 | 喂狗：依次写 `0x5555`、`0xaaaa` |
| WRSR | 0x04 | bit 1：上次复位是超时引起的 |
| WICR | 0x06 | bit 15 `WIE` 预超时中断使能；bit 14 `WTIS` 状态，写 1 清除；bit 7:0 提前量，单位 0.5 s |
| WMCR | 0x08 | 写 0 关掉上电后的掉电计数器，否则约 16 秒后 WDOG_B 被拉低 |

`WDE`、`WDT` 置上后清不掉（`WDT` 要到掉电复位才清零），`WDZST` 第一次写 `WCR` 时就锁定，`WICR` 的使能和提前量也只能写一次。参考手册还列出了哪些位是这样，写驱动前读一遍。

板级设备树给 `wdog1` 加了 `fsl,ext-reset-output`：复位信号经 WDOG_B 引脚让核心板电源重新启动。驱动有这个属性时用 `WDT`/`WDA`，没有时用片内复位。i.MX6 的勘误 ERR004346 要求触发软件复位的写操作重复几次。

### 看门狗子系统

填一个 `struct watchdog_device`：`info`、`ops`、`timeout`、`min_timeout`、`max_hw_heartbeat_ms`。硬件最多 128 秒；填了 `max_hw_heartbeat_ms`，用户要求更长时由内核在中间代为喂狗。

硬件停不下来，所以不提供 `.stop`，并在启动后置 `WDOG_HW_RUNNING`：框架由此知道，即使没有人打开设备也要有人喂。预超时中断里调用 `watchdog_notify_pretimeout()`，由 governor 决定做什么（本内核默认只打印一行）。提供 `.restart`，框架会把它登记成重启处理函数。

内核重启时按优先级从高到低调用这些处理函数，先让系统复位的那个说了算。固件提供 PSCI 时（设备树里有 `/psci` 节点；QEMU 会自己加上一个），PSCI 的处理函数优先级是 129。这块板的 WDOG_B 能让电源重新上电，比固件做得彻底，所以要用 `watchdog_set_restart_priority()` 给自己一个更高的值。

### 要实现的行为

设备树不用改：两个节点在 SoC 和板级设备树里已经启用。

- `rtc_mini.ko`：出现 `/dev/rtc0`；`hwclock` 能读写时间，卸载再加载后时间还在；`wakealarm` 能设置和取消闹钟。
- `wdt_mini.ko`：超时 1 到 128 秒由硬件完成，默认 60 秒；支持预超时；打开过之后不能卸载；用 `V` 关闭后内核继续喂狗，不带 `V` 关闭或进程不再喂狗则复位；`reboot` 经由它复位（即使系统里还有 PSCI）。

## 步骤

```sh
just drivers start 08-rtc-watchdog
```

1. 补全 `work/driver/rtc_mini.c`，运行并试一试：

   ```sh
   just drivers run 08-rtc-watchdog
   ```

   ```sh
   insmod /modules/rtc_mini.ko
   date -u -s '2030-05-06 07:08:09'; hwclock -w -u
   cat /sys/class/rtc/rtc0/since_epoch; hwclock -r -u
   echo +30 >/sys/class/rtc/rtc0/wakealarm
   cat /proc/driver/rtc /proc/interrupts
   ```

   QEMU 里计数器的初值不是当前时间（模型把秒数当作计数周期数用了），先设置时间再看。QEMU 的闹钟永远不会响。

2. 补全 `work/driver/wdt_mini.c`：

   ```sh
   insmod /modules/wdt_mini.ko
   ls /sys/class/watchdog/watchdog0
   dmesg -n 8
   wdt-test          # programs/wdt-test.c，约半分钟，最后系统复位
   ```

   `run` 启动的 QEMU 在复位后会重新启动内核。手动试的时候可以用 `devmem 0x020bc000 16` 读 WCR。

## 检查

```sh
just drivers check 08-rtc-watchdog
```

脚本启动三次 QEMU：第一次测时钟和闹钟寄存器、反复加载卸载两个模块（看门狗此时没有启动过）；第二次跑 `wdt-test`，确认它最后复位了系统；第三次执行 `reboot -f`。和其他驱动实验一样，还要求 `checkpatch.pl` 和 sparse 没有意见、kmemleak 没有发现泄漏、内核日志里没有警告。

检查脚本看不出这些：

- **闹钟中断**。QEMU 的 SNVS 只模拟了计数器和 LPCR，闹钟永远不响，中断处理函数从来没有执行过。脚本只看 LPTAR 和使能位写进去了没有。
- 读计数器是否真的处理了读到一半进位的情况，写之前是否真的关了计数器，以及跨时钟域的等待：QEMU 里这些都不需要。
- 掉电走时、电池供电、毛刺检测器。
- WDOG_B 这根线的实际效果。QEMU 不区分软件复位和外部复位，脚本只看写进 WCR 的值。
- `WMCR` 是否清掉了掉电计数器，`WDZST` 是否在低功耗时暂停：QEMU 不模拟。

## 上板

参考答案只在 QEMU 里验证过。看门狗会真的复位开发板，上板前先把文件系统上没保存的东西存好。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/08-rtc-watchdog/work/build/` 里的。然后：

```sh
insmod /modules/rtc_mini.ko
hwclock -r -u
echo +10 >/sys/class/rtc/rtc0/wakealarm; sleep 12; grep rtc-lp /proc/interrupts
insmod /modules/wdt_mini.ko
dmesg -n 8
wdt-test
```

按核心板原理图，WDOG_B 让整板 3V3 掉电再上电，所以 U-Boot 打印的复位原因很可能是上电复位（POR）而不是看门狗，`WRSR` 的超时位（`bootstatus`）大概也一起丢了；这一点要在板上确认。闹钟中断只有在板上才能验证：`/proc/interrupts` 里的计数应该加一。模块只能装进和它一起编译的内核。

## 提示

<details>
<summary>提示 1：hwclock 读出的年份是 1970</summary>

QEMU 里设置时间之前就是这样。设置之后还是这样：检查两个计数寄存器是不是都写了，移位对不对。

</details>

<details>
<summary>提示 2：没有 wakealarm 文件</summary>

设备没有声明自己能唤醒系统。这件事要在注册 RTC 之前做。反过来，如果 `rmmod rtc_mini` 报 `Resource temporarily unavailable`，多半是你把唤醒也启用了。

</details>

<details>
<summary>提示 3：注册看门狗返回 -EINVAL</summary>

没有 `.stop` 的设备必须给出 `max_hw_heartbeat_ms`。

</details>

<details>
<summary>提示 4：系统过早复位，或者一直不复位</summary>

`devmem 0x020bc000 16` 读 WCR：`WT` 的单位是半秒，还要减 1；`WDA`、`SRS` 必须保持 1。不复位则看 `WDE` 是否置上，以及是不是内核在替你喂狗。

</details>

<details>
<summary>提示 5：reboot 能复位，检查却说没经过看门狗</summary>

别的重启处理函数先动手了。看优先级。

</details>

## 想一想

写进 `docs/notes/`：

1. 驱动把预超时改成另一个值，硬件会照做吗？`/sys/class/watchdog/watchdog0/pretimeout` 会显示什么？
2. 喂狗的进程和它要监护的程序应该是什么关系？只用一个独立的 `while` 循环喂狗能发现什么故障，发现不了什么？
3. 读 `kernel/time/alarmtimer.c` 的 `alarmtimer_rtc_add_device()`：它按什么条件挑 RTC？主线 `rtc-snvs` 为什么不在乎自己卸不掉？
4. 读 `drivers/rtc/rtc-snvs.c`：它读计数器时为什么允许两次读数相差几百，而不是要求相等？它的 `snvs_rtc_set_time()` 有什么错误路径问题？
5. 读 `drivers/watchdog/imx2_wdt.c`：它的重启优先级是多少？在 QEMU 里换上它，`reboot` 会经由谁？它的 `.shutdown` 和挂起回调在做什么？你的驱动缺了它们，会在什么情况下出事？
