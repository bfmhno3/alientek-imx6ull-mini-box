# 13-rs485：serdev 与 Modbus RTU

## 目标

给一台接在 RS485 总线上的 Modbus RTU 温度计写驱动 `modbus_temp.ko`：它是挂在 `UART3` 下面的 serdev 设备，温度通过 hwmon 的 `temp1_input` 读出。做完后你应该能说清：serdev 和 `/dev/ttymxc2` 是什么关系，字节流里怎样认出一帧，丢包、坏包和对方报错各该怎么处理，RS485 的收发方向由谁控制。

- 硬件：可选。上板需要一个 USB-RS485 适配器，温度计由电脑上的脚本扮演。
- 资料：*MODBUS Application Protocol Specification* 和 *MODBUS over Serial Line*（modbus.org）、`include/linux/serdev.h`、`Documentation/driver-api/serial/serial-rs485.rst`、`Documentation/hwmon/hwmon-kernel-api.rst`。

## 动手前先想

1. 串口只给你一个字节流。一条 7 字节的应答，驱动一次能收到几个字节？
2. 发出请求后什么也没收到。可能的原因有哪些？驱动应该等多久，之后做什么？
3. RS485 是半双工：同一对线既发又收。发完最后一个字节后，收发器晚了几毫秒才切回接收，会发生什么？

## 背景

### serdev

通常串口是一个字符设备，协议由用户程序处理。serdev 让内核驱动直接占有一个串口：在设备树里给串口节点加一个子节点，串口核心就不再为它创建 `/dev/ttymxc*`，而是创建一个 serdev 设备，按 `compatible` 匹配驱动。蓝牙、GNSS 模块的驱动就是这样接上去的。

```
modbus_temp  ──  serdev core  ──  serdev-ttyport  ──  tty_port  ──  imx.c (UART3)
```

驱动要用到的函数：

| 函数 | 做什么 |
| --- | --- |
| `serdev_device_set_client_ops()` | 登记回调，**必须在打开之前** |
| `devm_serdev_device_open()` | 打开串口，卸载时自动关闭 |
| `serdev_device_set_baudrate()`、`_set_parity()`、`_set_flow_control()` | 线路参数 |
| `serdev_device_write()` | 发送，阻塞到全部交给串口；要求 `write_wakeup` 回调 |

接收是回调 `receive_buf(serdev, buf, count)`：串口收到多少就给你多少，一帧可能分几次到，前面也可能混着噪声。返回值是“我吃掉了几个字节”。它在工作队列里运行，和发请求的进程并发。

### Modbus RTU

主机发请求，指定地址的从机应答。本实验只用功能码 3（读保持寄存器）。

| 帧 | 字节 |
| --- | --- |
| 请求（8） | 地址、`03`、起始寄存器（2）、寄存器个数（2）、CRC（2） |
| 应答（7） | 地址、`03`、数据字节数 `02`、数据（2）、CRC（2） |
| 异常应答（5） | 地址、`83`、异常码、CRC（2） |

多字节字段是大端，**唯独 CRC 是低字节在前**。CRC 是多项式 `0x8005` 按位反转、初值 `0xffff` 的 CRC-16，内核的 `crc16(0xffff, buf, len)`（`<linux/crc16.h>`）算的就是它。

寄存器 0 是温度，单位 0.1 °C，16 位补码。hwmon 要毫摄氏度。

RTU 的帧没有起始标志，规范用线路上至少 3.5 个字符时间的空闲来分帧。`receive_buf` 看不到字节之间的间隔（中间隔着 UART 的 FIFO 和工作队列），所以驱动只能看内容：地址对不对、功能码是不是认识的、长度够没够、CRC 对不对。

### 一次读

发请求，用 completion 等应答，超时 200 ms。两次读不能同时在线路上。

| 情况 | 处理 | 返回 |
| --- | --- | --- |
| 正常应答 | | 温度 |
| 超时 | 重试一次 | `-ETIMEDOUT` |
| CRC 错 | 重试一次 | `-EBADMSG` |
| 异常应答 | 不重试 | `-EIO` |

### RS485 的方向

SP3485 一类收发器有一个方向脚：发送时拉高，发完拉低。常见接法是用 UART 的 RTS 控制它，由串口驱动代劳：`imx.c` 里的 `imx_uart_rs485_config()`，以及 `imx_uart_start_tx()`、`imx_uart_stop_tx()` 里对 `port->rs485.flags` 的判断。配置有两条路：

- 设备树：串口节点上写 `uart-has-rtscts` 或 `rts-gpios`，加 `linux,rs485-enabled-at-boot-time`，需要时再加 `rs485-rts-delay`、`rs485-rts-active-low`。serdev 设备只能走这条路。
- 用户空间：对 `/dev/ttymxc*` 用 `TIOCSRS485` ioctl，传一个 `struct serial_rs485`。串口节点没有 `uart-has-rtscts` 或 `rts-gpios` 时，`imx.c` 不声明支持，ioctl 返回 `-ENOTTY`。

**这块底板用不着这些**：SP3485 外面的电路自动切换方向（见[底板原理图摘要](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)的“CAN 与 RS485”），设备树里不配 RTS。`UART3` 的 CTS/RTS 两个 pad 在这块板上给了 CAN。

## 步骤

```sh
just drivers start 13-rs485
```

1. 写 `work/dts/lab.dts`：打开 `uart3`，配好 `UART3_TX_DATA`、`UART3_RX_DATA` 两个引脚，加上温度计子节点。删掉 `dmas`/`dma-names` 的部分已经给好（QEMU 的 SDMA 不工作）。
2. 补全 `work/driver/modbus_temp.c`。
3. 运行。`UART3` 是 QEMU 的第三个串口，把它接到一个 unix socket 上：

   ```sh
   just drivers run 13-rs485 work -serial null -serial unix:/tmp/rs485.sock,server=on,wait=off
   ```

4. 在主机的另一个终端里启动从机 [`modbus-slave.py`](modbus-slave.py)（给定的，值得读一读）：

   ```sh
   echo 23.5 >/tmp/control
   nix develop .#kernel -c python3 labs/drivers/13-rs485/modbus-slave.py /tmp/rs485.sock --control /tmp/control
   ```

5. 回到 QEMU：

   ```sh
   insmod /modules/modbus_temp.ko
   h=$(dirname $(grep -lx modbus_temp /sys/class/hwmon/hwmon*/name))
   cat $h/temp1_input
   ```

   在主机上改控制文件来换温度、制造故障，每行一种写法：

   ```sh
   echo "-10.5 split" >/tmp/control      # 分片到达
   echo "25 garbage" >/tmp/control       # 前面混着噪声
   echo "25 silent" >/tmp/control        # 不应答
   echo "25 crc 1" >/tmp/control         # 只坏第一次
   echo "25 exception" >/tmp/control     # 异常应答
   ```

   从机会打印收到的每个请求。出错时用 `cat` 读，会看到两倍于预期的请求：BusyBox 的 `cat` 在读失败后会换一种方式再读一次。`dd if=$h/temp1_input bs=32 count=1` 只读一次。

## 检查

```sh
just drivers check 13-rs485
```

检查脚本自己启动从机，核对请求帧、正负温度、分片和噪声、三种故障的错误码与请求次数、超时时长、故障后的恢复和四个并发读者；从 QEMU 的跟踪里算出波特率；再用改过地址和波特率的设备树启动一次，确认驱动读了这两个属性。此外是所有驱动实验共有的 `checkpatch.pl`、sparse、反复加载卸载、kmemleak 和内核日志检查。

检查脚本看不出这些：

- **方向切换和线路时序**。socket 是全双工的，字节瞬间到达：没有 RS485 的电气行为、回显、帧间隔，200 ms 超时在真实的 9600 波特下是否够用也只能靠计算。
- 波特率、校验位、流控设置在线上的实际效果。脚本只看分频寄存器；校验位设错在 QEMU 里照样通。
- 引脚复用和 pad 配置。QEMU 不模拟 IOMUXC。
- `receive_buf` 和读进程之间的锁。四个并发读者能抓住“整个事务没有互斥”，抓不住小的竞争窗口。
- 上一次请求的应答迟到，被当成这一次的。

## 上板

参考答案只在 QEMU 里验证过。

接线（断电操作）：

- `JP3` 短接 1-3 和 2-4，把 `UART3` 接到 SP3485。
- ATK 模块座和 RS485 共用 `UART3` 的收发线，上面不能插东西。
- 底板 RS485 端子的 `A`、`B`（板上丝印）接适配器的 A、B；不通时检查是否接反。端子上没有地线，两边的地用排针 P4 的 47 脚连起来。

电脑上运行从机，适配器一般是 `/dev/ttyUSB*`，你的用户需要有访问权限：

```sh
echo 23.5 >/tmp/control
nix develop .#kernel -c python3 labs/drivers/13-rs485/modbus-slave.py /dev/ttyUSB0 --control /tmp/control
```

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/13-rs485/work/build/` 里的。然后：

```sh
insmod /modules/modbus_temp.ko
cat $(dirname $(grep -lx modbus_temp /sys/class/hwmon/hwmon*/name))/temp1_input
```

需要在板上确认的：自动方向电路在 9600 波特下是否工作正常，发送时接收端有没有回显（本实验的解析会丢掉自己请求的回显）。用逻辑分析仪看 A/B 或 `UART3_RXD` 最直接。

接真实的 Modbus 温度计时，地址、波特率、校验位、寄存器号和单位都以它的手册为准。Modbus 串行规范的默认是偶校验，很多廉价模块用无校验，本实验按 8N1。

## 提示

<details>
<summary>提示 1：insmod 成功但没有 hwmon 设备</summary>

`ls /sys/bus/serial/devices/`。里面没有 `serial0-0`，是设备树的问题：子节点要写在 `&uart3` 里，`status` 要是 `okay`。有设备没绑定就看 `dmesg`。注意 `serial` 总线指的就是 serdev。

</details>

<details>
<summary>提示 2：总是超时</summary>

从机打印请求了吗？没有打印：请求没发出去，或者 CRC 不对（会打印 `ignored`）。打印了还超时：`receive_buf` 被调用了吗？回调是在打开串口之前设置的吗？

</details>

<details>
<summary>提示 3：正常能读，分片或噪声时失败</summary>

不要假设一次回调就是一帧。把字节攒起来；开头不可能是应答时只丢一个字节，再看剩下的。噪声里可能也有从机地址。

</details>

<details>
<summary>提示 4：偶尔超时，应答明明来了</summary>

`reinit_completion()` 和清空接收缓冲区在发送之前还是之后做的？

</details>

## 想一想

写进 `docs/notes/`：

1. 从机处理得慢，应答在超时之后、重试请求发出之后才到。驱动会怎样？读两个不同的寄存器时会出什么错？Modbus RTU 的帧里有没有能区分的东西？
2. 解析时发现 CRC 错，立刻放弃和丢一个字节继续找，各有什么代价？
3. 总线上有两台从机，serdev 的一个串口只能挂一个子设备。驱动和设备树要怎样改？
4. 对照 `drivers/tty/serial/imx.c` 的 RS485 部分：它怎样知道最后一个停止位已经离开移位寄存器（`UCR4_TCEN`）？`rs485-rts-delay` 用什么实现？用软件切方向和本板的自动电路相比，各在什么情况下会丢字节？DMA 打开时又有什么不同？
