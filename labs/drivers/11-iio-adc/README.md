# 11-iio-adc：ADC 与 IIO 子系统

## 目标

给 i.MX6ULL 的 ADC1 写驱动 `adc_mini.ko`，通过 IIO 把 10 路电压（和一路“温度”，见背景里的警告）交给用户空间：单次读取走 sysfs，连续采样走触发缓冲区。做完后你应该能说清：IIO 的通道描述生成了哪些文件，中断加 `completion` 怎样把异步硬件变成一次阻塞读，触发器、缓冲区、直接读取三者之间是什么关系。

- 硬件：只用开发板。要测真实电压时再接一根线到 P4 第 7 脚。
- 资料：参考手册第 13 章 ADC、`Documentation/driver-api/iio/core.rst`、`Documentation/driver-api/iio/buffers.rst`、`Documentation/driver-api/iio/triggered-buffers.rst`、`Documentation/iio/iio_configfs.rst`。

## 动手前先想

1. 写一个寄存器启动转换，结果要过一会儿才有。读 `in_voltage1_raw` 的进程这段时间在做什么？中断要是永远不来呢？
2. 12 位、参考电压 3.3 V 时，读数 2048 是多少伏？换算应该放在驱动里还是用户空间？
3. 缓冲采样正在进行时，另一个进程读 `in_voltage1_raw`，硬件上会发生什么？

## 背景

### 引脚和供电

ADC1 通道 N 固定接在 pad `GPIO1_IO0N` 上，模拟通路不经过复用器。但 pad 复位后带 keeper，它会驱动引脚、让读数跳变。参考手册在 ADC 的 External Signals 一节要求转换前关掉它：pinctrl 里给一个 PKE（bit 12）为 0 的配置值。

参考电压 `ADC_VREFH` 在核心板上接 3.3 V。驱动不要写死这个数，从设备树的 `vref-supply` 读：`devm_regulator_get_enable_read_voltage()` 使能稳压器并返回微伏数。

### 寄存器

| 偏移 | 名称 | 用到的位 |
| --- | --- | --- |
| 0x00 | HC0 | bit 7 AIEN（完成中断），bit 4:0 通道号，`0x1f` 表示不转换 |
| 0x08 | HS | bit 0 COCO0（转换完成） |
| 0x0c | R0 | 结果；读它会清 COCO0 |
| 0x14 | CFG | 分辨率、时钟分频、采样时间、触发方式、覆盖使能 |
| 0x18 | GC | bit 7 CAL（开始校准） |
| 0x1c | GS | bit 1 CALF（校准失败），写 1 清除 |

软件触发（CFG 的 ADTRG=0）时，**写 HC0 就开始一次转换**。

复位后应当先校准一次：配好 CFG，在 HC0 里开中断，置 GC 的 CAL，等完成中断，再看 CALF。校准期间不能写任何寄存器。

ADCK 有频率上限（设备树的 `fsl,adck-max-frequency`），IPG 时钟 66 MHz，需要分频。参考答案用 8 分频和最长的几档采样时间之一。

### 温度通道：不要当真

> **i.MX6ULL 参考手册把通道号 26（`ADCH = 11010`）标为 Reserved。** 本实验的 `in_temp_input` 以及换算用的 699 mV、1.84 mV/°C，只是从主线 `vf610_adc.c` 照搬的（那是 Vybrid 芯片的参数，主线驱动在 i.MX6UL 上同样暴露这个通道）。QEMU 里读到约 25 °C，是模拟模型特意照着这套参数返回的。**在真实板子上，这个通道的读数没有任何意义，除非你自己查证过。** i.MX6ULL 手册里记载的芯片温度传感器是另一个模块 TEMPMON。

保留这个通道是为了练习 `IIO_CHAN_INFO_PROCESSED`：温度直接以毫摄氏度给出，不提供 raw 和 scale。

### IIO 通道

驱动给出一个 `iio_chan_spec` 数组，核心据此生成文件：

| 字段 | 文件 |
| --- | --- |
| `info_mask_separate = BIT(IIO_CHAN_INFO_RAW)` | 每通道一个 `in_voltageN_raw` |
| `info_mask_shared_by_type = BIT(IIO_CHAN_INFO_SCALE)` | 共用的 `in_voltage_scale`（毫伏每级） |
| `BIT(IIO_CHAN_INFO_PROCESSED)` | `in_temp_input` |

`scale` 用 `IIO_VAL_FRACTIONAL_LOG2` 返回，值为 `val / 2^val2`，不需要自己做除法。

### 触发缓冲区

`devm_iio_triggered_buffer_setup()` 接两个函数：上半部通常是 `iio_pollfunc_store_time`，只记时间；线程部分按 `active_scan_mask` 依次转换，把数据**紧挨着**放进一个结构，用 `iio_push_to_buffers_with_ts()` 推入，最后 `iio_trigger_notify_done()`。时间戳通道用 `IIO_CHAN_SOFT_TIMESTAMP()`，它的 `scan_index` 要排在数据通道之后；不进缓冲区的通道 `scan_index` 设为 -1。

触发器和设备是分开的。这里用软件触发器 `iio-trig-hrtimer`：在 configfs 里建目录就得到一个。缓冲区开着时，直接读取必须拒绝：`iio_device_claim_direct()` 返回 `false` 时给 `-EBUSY`。

> Linux 6.18.71 里**删除** hrtimer 触发器目录（`rmdir`）会写已释放的内存：`trigger_drop_group()` 先销毁触发器，再对它内部的 `config_item` 做 `config_item_put()`。开了 SLUB 调试的实验内核会报 `Object corrupt`。建了就留着，不要删。

## 步骤

```sh
just drivers start 11-iio-adc
```

1. `work/dts/lab.dts`：打开 `adc1`，给 `vref-supply`，配 pad。
2. `work/driver/adc_mini.c`：先做时钟、参考电压、中断和校准，再做 `read_raw`，最后做触发缓冲区。`request_irq` 的名字用 `dev_name(dev)`，检查脚本按它在 `/proc/interrupts` 里找。
3. 运行并试一试：

   ```sh
   just drivers run 11-iio-adc
   ```

   ```sh
   insmod /modules/adc_mini.ko
   cd /sys/bus/iio/devices/iio:device0
   cat in_voltage1_raw in_voltage_scale
   grep 2198000 /proc/interrupts
   ```

   模拟芯片的输入电压（以 12 位读数表示）从监视器改：按 `Ctrl-a c`，输入

   ```
   qom-set /machine/soc/adc1 ain1 1234
   ```

   再按 `Ctrl-a c` 回到控制台。缓冲采样用给好的程序 `programs/iio-capture.c`，读一读它，里面就是手工操作的全过程：

   ```sh
   iio-capture 1=1234 3=0
   ```

## 检查

```sh
just drivers check 11-iio-adc
```

检查脚本从监视器设定各路输入，核对 10 个 `raw` 和 `scale`；用寄存器写跟踪确认 `probe` 在任何转换之前做了校准；数中断次数；用 `devmem` 把 ADC 切到硬件触发（没有人会触发）来制造超时；用 `iio-capture` 做两次双通道缓冲采样，核对数值、时间戳间隔和缓冲期间的 `-EBUSY`。此外是所有驱动实验共有的 `checkpatch.pl`、sparse、反复加载卸载、kmemleak 和内核日志检查。

检查脚本看不出这些：

- 一切模拟特性：精度、噪声、采样时间是否够长、源阻抗的影响。模拟模型直接把设定值当结果。
- 时钟分频是否超出 ADCK 上限，CFG 里除分辨率以外的设置。
- pad 配置只核对了 keeper 位写进了寄存器，QEMU 不模拟引脚的电气行为。
- 校准是否真的改善了精度、`CALF` 是否处理（模型的校准总是成功）。
- 温度通道：模型返回的是按主线公式编出来的常数（见背景）。
- 在转换过程中改写 CFG/GC 会中止转换，模型没有实现。
- 采样缓冲区开着时卸载模块。
- 参考电压是不是真的从 `vref-supply` 读来的：这块板上它就是 3.3 V，写死 3300 也能通过。

## 上板

参考答案只在 QEMU 里验证过。

接线（断电操作）：被测电压接 P4 第 7 脚（`GPIO_1`，即 `GPIO1_IO01`），地接 P4 第 47 脚。**电压必须在 0 到 3.3 V 之间**，不要接第 46 脚的 5V。最简单的信号源是一个电位器：两端接 48 脚（3V3）和 47 脚，中间抽头接 7 脚；或者直接用杜邦线把 7 脚接到 GND 或 3V3。`GPIO_1` 同时接到 ATK 模块座 U9 的 KEY 脚，座上不要插模块。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/11-iio-adc/work/build/` 里的。然后：

```sh
insmod /modules/adc_mini.ko
cd /sys/bus/iio/devices/iio:device0
cat in_voltage1_raw        # 接 GND 应接近 0，接 3V3 应接近 4095
```

引脚悬空时读数不定是正常的。不要相信 `in_temp_input`。

## 提示

<details>
<summary>提示 1：加载后没有 iio:device0</summary>

`probe` 跑了吗？看 `dmesg`，再看 `/proc/device-tree` 里 ADC 节点的 `status` 和 `vref-supply`。

</details>

<details>
<summary>提示 2：第二次读超时，或读到上一次的值</summary>

`completion` 记着已经完成过几次。在启动转换**之前**要做什么？中断处理函数里什么动作让中断线放下？

</details>

<details>
<summary>提示 3：缓冲区里两个通道的值不对位</summary>

`scan` 里的数据按启用顺序紧排，不是按通道号放到固定位置。`active_scan_mask` 里的位号是 `scan_index`。

</details>

<details>
<summary>提示 4：enable 时报 Invalid argument</summary>

`trigger/current_trigger` 设了吗？`dmesg` 怎么说？

</details>

## 想一想

写进 `docs/notes/`：

1. 中断处理函数里 `complete()` 之前为什么要先读 R0？超时返回前为什么要停掉转换并 `synchronize_irq()`？
2. 为什么触发缓冲区的上半部记时间戳、线程里做转换，而不是反过来？采样率提高到多少时这种“每个样本一次中断”的做法会撑不住？下一步是什么（硬件平均、DMA、硬件触发）？
3. `lock` 保护什么？只靠 `iio_device_claim_direct()` 能不能代替它？
4. 对照 `drivers/iio/adc/vf610_adc.c`：
   - 它的缓冲模式不由线程逐个转换，而是打开连续转换（`ADCON`），在中断里直接推数据，并用 `iio_validate_scan_mask_onehot` 限定只能开一个通道。两种做法各有什么得失？
   - 它用 `of` 里的 `fsl,adck-max-frequency` 和 `min-sample-time` 计算分频和采样时间，还提供 `sampling_frequency` 和 `conversion_mode`。你的驱动写死了什么？
   - 它的温度公式是 `25000 - (raw - 867) * 1000000 / 1840`：`raw - 867` 是读数级数，1840 是微伏每度，两者单位一致吗？和本实验的换算差多少？
