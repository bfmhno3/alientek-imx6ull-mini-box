# 09-i2c-regmap：I2C 温度传感器与 regmap

## 目标

给一颗 I2C 温度传感器 TMP105 写驱动 `tmp105_mini.ko`，通过 hwmon 把温度和两个门限交给用户空间，寄存器访问走 regmap。做完后你应该能说清：I2C 设备是怎样被“发现”的，regmap 的缓存什么时候帮忙、什么时候害人，为什么温度换算值得单独测试。

- 硬件：可选。上板需要一个 LM75 或 TMP105 模块，MINI 底板上没有这类芯片。
- 资料：TMP105 数据手册（寄存器表和温度格式）、`Documentation/i2c/writing-clients.rst`、`Documentation/hwmon/hwmon-kernel-api.rst`、`include/linux/regmap.h`、`Documentation/dev-tools/kunit/usage.rst`。

## 动手前先想

1. I2C 总线上的芯片不会自己报到。内核凭什么知道 `0x48` 处有一颗 TMP105？如果那里其实什么都没有呢？
2. 温度寄存器读到 `0xF5C0`，是多少度？直接当无符号数算会得到什么？
3. 哪些寄存器读一次就可以记住，哪些每次都得问芯片？记错了会有什么现象？

## 背景

### 设备从哪里来

I2C 没有枚举机制。设备树里控制器节点下面的子节点（`reg` 是 7 位地址）在控制器注册时变成 `i2c_client`，再按 `compatible` 匹配驱动。也可以手工创建：

```sh
echo tmp105 0x49 >/sys/bus/i2c/devices/i2c-0/new_device
```

这种设备没有设备树节点，靠 `i2c_device_id` 表按名字匹配，所以骨架里两张表都有。

匹配上只说明“有人声称这里有这颗芯片”。`probe` 里第一次传输失败时，要返回错误，不能留下一个永远读不出数的 hwmon 设备。`dev_err_probe()` 可以一行写完报错和返回。

### 寄存器

| 地址 | 名称 | 宽度 | 内容 |
| --- | --- | --- | --- |
| 0 | 温度 | 16 位 | 只读 |
| 1 | 配置 | 8 位 | bit 0 关断，bit 6:5 分辨率（`11` 为 12 位） |
| 2 | T_LOW | 16 位 | 告警下限 |
| 3 | T_HIGH | 16 位 | 告警上限 |

16 位寄存器先传高字节。温度是补码，12 位结果放在 bit 15:4，每一步 1/16 °C。上电时分辨率是 9 位，要自己改成 12 位。

### regmap

`devm_regmap_init_i2c()` 按 `regmap_config` 里的位宽替你组织传输。一个 regmap 只有一种值宽度，而这颗芯片有两种：可以在同一个 `i2c_client` 上建两个 regmap，各管各的寄存器（用 `.name` 区分它们在 debugfs 里的名字）。也可以自己提供 `reg_read`/`reg_write`，主线 `lm75.c` 就是这么做的。

打开 `cache_type` 后，非易失寄存器只在第一次读写时上总线。芯片自己会改的寄存器必须用 `volatile_reg` 标出来，否则读到的永远是第一次的值。

### hwmon

注册时给出通道描述和 `read`/`write`/`is_visible`，核心负责生成 sysfs 文件。单位是固定的：温度用毫摄氏度。

| 文件 | 寄存器 |
| --- | --- |
| `temp1_input` | 温度 |
| `temp1_max` | T_HIGH |
| `temp1_max_hyst` | T_LOW（温度降到它以下时告警解除） |

写门限时，超出寄存器范围（-128 到 127.9375 °C）的值取边界，其余取最近的一步。

### KUnit

换算是纯函数，边界和符号最容易错，又不需要硬件。把它们放在 `tmp105_conv.h` 里，驱动和 `tmp105_kunit.ko` 都包含它。测试模块加载时运行，结果在内核日志里。测试文件已经给好，读一读它。

## 步骤

```sh
just drivers start 09-i2c-regmap
```

1. 先写 `work/driver/tmp105_conv.h` 的两个函数，加载 `tmp105_kunit.ko` 直到全部通过。
2. 写 `work/dts/lab.dts`：打开 `i2c1`，配好两个引脚，描述传感器。pad 配置需要什么特殊位，看参考手册里 I2C 对 SION 和开漏的要求。
3. 补全 `work/driver/tmp105_mini.c`。
4. 运行并试一试：

   ```sh
   just drivers run 09-i2c-regmap
   ```

   ```sh
   insmod /modules/tmp105_kunit.ko; dmesg | grep tmp105_
   insmod /modules/tmp105_mini.ko
   h=$(echo /sys/bus/i2c/devices/0-0048/hwmon/hwmon*)
   cat $h/name $h/temp1_input
   echo 60000 >$h/temp1_max
   i2cget -f -y 0 0x48 0x03 w      # 绕过驱动看芯片里的值
   cat /sys/kernel/debug/regmap/0-0048-*/registers
   ```

   QEMU 里的传感器温度可以从监视器改：按 `Ctrl-a c`，输入

   ```
   qom-set /machine/peripheral/tmp temperature -10250
   ```

   再按 `Ctrl-a c` 回到控制台。

## 检查

```sh
just drivers check 09-i2c-regmap
```

检查脚本改变模拟芯片的温度后立刻读 `temp1_input`，用 `i2cget` 核对门限确实进了芯片，用 `i2cset` 在驱动背后改寄存器确认门限来自缓存，并在空地址 `0x49` 上确认 `probe` 失败。此外是所有驱动实验共有的 `checkpatch.pl`、sparse、反复加载卸载、kmemleak 和内核日志检查。

没有芯片应答时，QEMU 里看到的是 `-ETIMEDOUT`：它的 I2C 模型在无应答时不产生中断。真实硬件上 `i2c-imx` 预期返回 `-ENXIO`，需要在板上确认。脚本两个都接受。

检查脚本看不出这些：

- 总线时序、上拉、引脚配置是否正确：QEMU 不模拟引脚复用，pad 值写错照样通过。
- 转换时间。模拟芯片的温度立即生效，真实芯片 12 位转换要几百毫秒。
- 温度寄存器之外的告警引脚行为。
- 初始化中途失败的撤销路径（除了“芯片不在”这一条）。

## 上板

参考答案只在 QEMU 里验证过。

接线（断电操作）：模块的 SCL 接 P4 的 43 脚（`UART4_TXD`），SDA 接 42 脚（`UART4_RXD`），GND 接 47 脚，VCC 接 48 脚（3V3）。不要接 46 脚的 5V。底板上 I2C1 已有 4.7 kΩ 上拉。模块的地址由它的地址引脚决定，上电后用 `i2cdetect -y 0` 确认；不是 `0x48` 就改设备树。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/09-i2c-regmap/work/build/` 里的。然后：

```sh
insmod /modules/tmp105_mini.ko
h=$(echo /sys/bus/i2c/devices/0-0048/hwmon/hwmon*)
cat $h/temp1_input                 # 用手捂住芯片，数值应该上升
```

如果用的是 LM75：它没有分辨率位，温度和门限的有效位数更少，低位的读数要对照模块上芯片的数据手册判断。主线 `lm75.c` 对 `lm75` 不写配置寄存器的 bit 6:5，本实验的驱动照样把它们置 1；这两位在你那颗芯片上是不是保留位、能不能写，先查它的数据手册。两种芯片都没有 ID 寄存器，驱动无法核实型号。

## 提示

<details>
<summary>提示 1：没有 /sys/bus/i2c/devices/0-0048</summary>

看 `/proc/device-tree` 里节点在不在，`i2c1` 的 `status` 是不是 `okay`，`ls /sys/bus/i2c/devices/` 有没有 `i2c-0`。

</details>

<details>
<summary>提示 2：温度不变</summary>

哪个寄存器被缓存了？

</details>

<details>
<summary>提示 3：负温度读成两百多度</summary>

`regmap_read()` 给出的是 `unsigned int`。在什么地方把它变回有符号数？右移和除法对负数的处理一样吗？

</details>

## 想一想

写进 `docs/notes/`：

1. 把温度寄存器从 `volatile_reg` 里去掉，现象是什么？`/sys/kernel/debug/regmap/` 里能看出来吗？
2. 系统挂起时芯片掉电，缓存和芯片不一致了。`regcache_cache_only()`、`regcache_mark_dirty()`、`regcache_sync()` 各做什么？
3. `temp1_input` 每读一次就是一次总线传输。一秒读一万次合适吗？驱动可以怎样限制？
4. 对照 `drivers/hwmon/lm75.c`：它怎样用一个 regmap 处理两种宽度？它怎样支持二十多种芯片？卸载时为什么要恢复原来的配置寄存器？它的 `update_interval` 是做什么的？
