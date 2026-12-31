# 17-touch：I2C 触摸屏和多点触控协议

## 目标

为汇顶（Goodix）GT911 电容触摸控制器写驱动：复位它、读出分辨率，在中断里把手指的位置报告给用户程序。做完后你应该能说清：复位引脚和中断引脚怎样决定一颗芯片的 I2C 地址，多点触控协议 B 里的 slot 和 tracking id 各是什么，以及设备树怎样在不改驱动的情况下把坐标翻转过来。

- 硬件：可选。需要带 GT911 的 RGB 触摸屏。**ALIENTEK 的屏有多种触摸控制器，先看屏背面和触摸排线上芯片的丝印**；不是 GT911 就不要套用本实验的驱动和接线结论。
- 资料：内核源码 `Documentation/input/multi-touch-protocol.rst`、`Documentation/input/input-programming.rst`、`Documentation/devicetree/bindings/input/touchscreen/goodix.yaml` 和同目录的 `touchscreen.yaml`、`Documentation/i2c/writing-clients.rst`。寄存器和复位时序也可以对照 `drivers/input/touchscreen/goodix.c`，但先自己写。

## 动手前先想

1. 一颗 I2C 芯片有两个可选地址，却没有地址引脚。它还能怎样知道你要哪一个？
2. 两根手指按在屏上，抬起先按下的那根。剩下那根在控制器的缓冲区里可能换了位置。用户程序怎样知道它还是原来那根？
3. 中断线已经接到了 SoC 的一个引脚上。复位时驱动要从这个引脚**输出**电平，会和中断冲突吗？

## 背景

### 引脚

| 信号 | SoC 焊盘 | GPIO |
| --- | --- | --- |
| SCL | `UART5_TX_DATA` | （I2C2） |
| SDA | `UART5_RX_DATA` | （I2C2） |
| INT | `GPIO1_IO09` | `gpio1` 9 |
| RST | `SNVS_TAMPER9` | `gpio5` 9 |

`SNVS_TAMPER9` 属于低功耗域，它的 pinctrl 组写在 `&iomuxc_snvs` 下面。一个节点的 `pinctrl-0` 可以同时引用两个控制器的组。

### 复位和地址

GT911 在复位释放时采样 INT 引脚：低电平选地址 `0x5d`，高电平选 `0x14`。顺序和时间（主线 `goodix.c` 的取值）：

1. RST 拉低，等 20 ms（要求超过 10 ms）。
2. INT 设为输出，按想要的地址给电平，等 100 µs 以上。
3. RST 拉高，等 6–10 ms（要求超过 5 ms）。
4. INT 输出低电平 50 ms，然后改回输入。此后它是芯片的中断输出。

设备树里同一个引脚出现两次：`interrupts` 说明它是中断，`irq-gpios` 让驱动在复位时能把它当 GPIO 用。**正在用作中断**的引脚不该改成输出：复位时的电平变化会触发你的处理函数。gpiolib 只能拦下它知道的占用（`gpiod_direction_output()` 里的检查），本 SoC 的 `gpio-mxc` 不登记中断占用，不会替你拦住。所以要先复位、后申请中断。

`goodix,gt911` 是主线的 compatible，属性照它的 binding 写：两个 GPIO 都标 `GPIO_ACTIVE_HIGH`，于是驱动里 `gpiod` 的 0、1 就是引脚上的低、高。同一份设备树换成主线驱动也能用。

### 寄存器

地址是 16 位的，多字节的数值低字节在前。`regmap` 把 `reg_bits` 设成 16 就能直接用。

| 地址 | 内容 |
| --- | --- |
| `0x8047` | 配置区开头（版本号） |
| `0x8048`、`0x804A` | X、Y 方向的分辨率，各 2 字节 |
| `0x804D` | 低 2 位：中断触发方式，0 上升沿，1 下降沿，2 低电平，3 高电平 |
| `0x8140` | 产品 ID，4 字节：`"911"` 加一个 0 |
| `0x814E` | 状态：bit 7 表示数据有效，低 4 位是手指数 |
| `0x814F` 起 | 每根手指 8 字节：track id、x（2 字节）、y（2 字节）、大小（2 字节）、保留 |

读完一帧后**必须向 `0x814E` 写 0**，芯片才会放入下一帧。抬起最后一根手指时有一帧“有效、0 根手指”。

中断来的时候数据可能还没准备好（`goodix.c` 的注释说大约要 10 ms），所以状态的 bit 7 要轮询一小段时间，`read_poll_timeout()` 正合适。

### 多点触控协议 B

每个同时存在的接触点占一个 **slot**。用户程序看到的事件是“选 slot、给它的 tracking id、坐标”，没变的值不重复发送。

| 步骤 | 函数 |
| --- | --- |
| 声明坐标范围 | `input_set_abs_params()` |
| 按设备树调整 | `touchscreen_parse_properties()` |
| 建立 slot | `input_mt_init_slots(input, 5, INPUT_MT_DIRECT \| INPUT_MT_DROP_UNUSED)` |
| 由硬件 id 找 slot | `input_mt_get_slot_by_key()` |
| 每个点 | `input_mt_slot()`、`input_mt_report_slot_state()`、`touchscreen_report_pos()` |
| 一帧结束 | `input_mt_sync_frame()`，然后 `input_sync()` |

tracking id 由 input 核心分配，不是芯片的 track id。`INPUT_MT_DROP_UNUSED` 让 `input_mt_sync_frame()` 自动释放本帧没有提到的 slot。`INPUT_MT_DIRECT` 还让核心顺带生成 `BTN_TOUCH` 和单点的 `ABS_X`/`ABS_Y`。

`touchscreen_parse_properties()` 要在坐标范围设好**之后**、建立 slot **之前**调用。`touchscreen_report_pos()` 按它读到的属性翻转或交换坐标。

### 要实现的行为

- I2C 驱动，匹配 `compatible = "goodix,gt911"`。
- 探测时按上面的时序复位，使地址和设备树的 `reg` 一致；检查 ID，不是 `"911"` 返回 `-ENODEV`。
- 分辨率和中断触发方式从芯片配置里读，不要写死。坐标范围是 `0` 到分辨率减 1。
- 输入设备名为 `gt911-mini`（测试程序按这个名字找），5 个 slot。
- threaded IRQ。每次处理结束都向 `0x814E` 写 0。

## 步骤

```sh
just drivers start 17-touch
```

1. 补全 `work/dts/lab.dts`：打开 `&i2c2`，写 I2C 引脚、INT、RST 的 pinctrl 组和触摸控制器节点。
2. 补全 `work/driver/gt911_mini.c`。
3. 运行并试一试：

   ```sh
   just drivers run 17-touch
   ```

   ```sh
   insmod /modules/gt911_mini.ko
   cat /proc/bus/input/devices
   touch-events 600 &
   ```

   QEMU 的 GT911 没有接中断线，一次触摸分两步。先按 `Ctrl-a c` 进入 QEMU monitor，把手指放进缓冲区（`id:x:y`，多根用逗号分开，`""` 表示全部抬起）：

   ```
   qom-set -j /machine/peripheral/touch touch "0:100:200"
   ```

   再在另一个终端给中断线一个脉冲：

   ```sh
   just drivers pin 17-touch 1 9 0
   just drivers pin 17-touch 1 9 1
   ```

   缓冲区的状态没被清零时，模型会丢掉新的 `touch`。

## 检查

```sh
just drivers check 17-touch
```

脚本先在设备树里核对地址、GPIO、中断和用到的焊盘，然后启动两次。第一次给节点加上 `touchscreen-inverted-x`，看 x 是否被翻转。第二次检查复位时两根引脚的电平和复位的时长、坐标范围、单指的按下移动抬起、两指交换缓冲区顺序后 tracking id 不变、状态寄存器被清零；然后改写模拟芯片的 ID（应当拒绝）、分辨率和触发方式（应当跟着变）。

检查脚本看不出这些：

- 地址是否真的被选中：模型的地址固定是 `0x5d`，脚本只看引脚电平。
- 复位时序里除“RST 低至少 10 ms”以外的时间。
- 数据晚于中断到达的情况：模型里数据总是先准备好，轮询从来没有真正等待过。
- 引脚的电气配置（开漏、上拉）和 I2C 时钟：脚本只看设备树里选了哪些焊盘和复用功能，QEMU 不模拟 IOMUXC。
- 电平触发的两种方式。
- 坐标方向和屏幕是否一致，`ABS_MT_TOUCH_MAJOR` 的数值。
- 挂起和唤醒：本实验没有做。

## 上板

参考答案只在 QEMU 里验证过。

断电插接屏和排线。再次确认触摸芯片是 GT911，并对照你这块底板和屏的原理图确认上表的四根线。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/17-touch/work/build/` 里的。然后：

```sh
insmod /modules/gt911_mini.ko
dmesg | tail
touch-events 60
```

依次碰四个角，看坐标原点和方向。和显示方向不一致时，在节点里加 `touchscreen-inverted-x`、`touchscreen-inverted-y` 或 `touchscreen-swapped-x-y`，不要改驱动。

## 提示

<details>
<summary>提示 1：探测时读 ID 失败（-ENXIO 或 -EIO）</summary>

`ls /sys/bus/i2c/devices/` 看总线号和设备。板上还要检查：复位做了没有，复位释放时 INT 是什么电平（选到 `0x14` 上去了？），I2C 引脚配了没有。

</details>

<details>
<summary>提示 2：只有第一次触摸有反应</summary>

`0x814E` 清零了吗？出错的路径上呢？

</details>

<details>
<summary>提示 3：抬起手指后程序仍认为它按着</summary>

“有效、0 根手指”的那一帧也要走到 `input_mt_sync_frame()`。

</details>

<details>
<summary>提示 4：某些值没有出现在事件里</summary>

input 核心不重复发送没有变化的值。先读 `EVIOCGMTSLOTS`（`programs/touch-events.c` 就是这样做的）。

</details>

## 想一想

写进 `docs/notes/`：

1. 如果按缓冲区里的序号选 slot，哪些操作序列会让用户程序看到手指“跳”了一下？
2. 中断是下降沿触发的。如果处理某一帧时出错、没有写 `0x814E`，之后会怎样？换成低电平触发呢？
3. `interrupts` 里写了下降沿，驱动又按芯片配置传了触发标志。哪个生效？两者不一致说明什么？
4. 读主线驱动 `drivers/input/touchscreen/goodix.c`：它怎样决定 slot 号，和你的做法比有什么前提？没有接 INT 时它怎样工作？它为什么、什么时候向芯片写配置，还处理了哪些你没做的事（按键、手写笔、电源、休眠、个别机型的修正）？
