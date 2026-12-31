# 10-spi：SPI EEPROM 与 nvmem

## 目标

给一颗 16 KiB 的 SPI EEPROM（AT25128 一类）写驱动 `eeprom_mini.ko`，通过 nvmem 框架把它交给用户空间。做完后你应该能说清：SPI 的一次“事务”由什么界定，EEPROM 写入前后为什么要做那么多事，哪些缓冲区可以交给 SPI 核心。

- 硬件：可选。上板需要一块 AT25128 模块，MINI 底板上没有 SPI EEPROM。
- 资料：AT25128 数据手册（指令、状态寄存器、页写时序）、`Documentation/spi/spi-summary.rst`、`include/linux/spi/spi.h`、`include/linux/nvmem-provider.h`、参考手册 ECSPI 一章。

## 动手前先想

1. SPI 总线没有地址，也没有应答。内核怎么知道某个片选上接着什么？什么都没接时读出来的是什么？
2. 从偏移 50 开始写 100 字节，而芯片一页 64 字节。一条写指令发完会发生什么？
3. 写指令发完后，数据已经存好了吗？这时马上读会怎样？

## 背景

### SPI 事务

主机拉低片选，时钟每走一拍，MOSI 和 MISO 各移一位；片选拉高，这次事务结束。对 EEPROM 来说，片选的边界就是指令的边界：**页写周期在片选拉高时才开始**。

内核里一个 `spi_message` 由若干 `spi_transfer` 组成，整个 message 期间片选保持有效。常用的几个函数：

| 函数 | 做什么 | 缓冲区要求 |
| --- | --- | --- |
| `spi_write()` | 一次只写 | 可以 DMA（`kmalloc` 得到的，不能是栈） |
| `spi_sync_transfer()` | 自己组织多段 | 同上 |
| `spi_write_then_read()` | 先写后读，内部拷贝 | 任意，栈上也行 |
| `spi_w8r8()` | 写一字节读一字节，返回值或负错误码 | 不用提供 |

### 指令

地址 16 位，高字节在前。

| 指令 | 值 | 后面跟着 |
| --- | --- | --- |
| WREN | `0x06` | 无。置位写使能锁存 |
| RDSR | `0x05` | 读出状态寄存器；bit 0 为 1 表示正在写 |
| READ | `0x03` | 地址，然后读数据，地址自动递增 |
| WRITE | `0x02` | 地址，然后数据 |

写一页的顺序是：单独发一次 WREN（自己的片选周期），发 WRITE、地址和数据，然后反复读状态直到不忙。芯片在每次写周期结束后清掉写使能，所以**每一页都要重新 WREN**。页内地址只在页内回绕：超出页尾的字节会盖掉本页开头，因此跨页的写必须由驱动拆开。

轮询要有超时。`include/linux/iopoll.h` 的 `read_poll_timeout()` 可以用任意函数做“读”的那一步。

### 片选用 GPIO

ECSPI 有自己的片选引脚，但本实验按板上的常见做法用 `GPIO1_IO20`：控制器节点里写 `cs-gpios`，SPI 核心在每个 message 前后翻转它。设备节点的 `reg` 是片选序号。

本实验的 `lab.dts` 还删掉了控制器的 `dmas`/`dma-names`：QEMU 的 SDMA 不工作，这些短传输用 PIO 就够了。这部分骨架里已经给好。

### nvmem

nvmem 框架给“能按字节读写的非易失存储”一个统一接口：你提供 `reg_read`、`reg_write` 和大小，核心在 `/sys/bus/nvmem/devices/<名字>/nvmem` 生成文件，并处理越过末尾的访问；内核里的其他驱动也能按设备树里描述的位置从中取值（MAC 地址、校准数据）。

`nvmem_config.id` 默认为 0，核心会在名字后面补一个数字；本实验要求名字就是 `mini-eeprom`。

### 要实现的行为

- 匹配 `compatible = "atmel,at25"`，读 `size`、`pagesize`、`address-width`；只支持 16 位地址，不支持的配置让 `probe` 失败。
- `probe` 时读状态寄存器，超时仍不就绪就失败。
- 读任意范围；写按页拆分，每页 WREN、WRITE、轮询。
- 写周期内芯片不理会读指令，读和写要互斥。

## 步骤

```sh
just drivers start 10-spi
```

1. 写 `work/dts/lab.dts`：打开 `ecspi3`，配好片选和四个引脚，描述 EEPROM。引脚的复用宏在 `arch/arm/boot/dts/nxp/imx/imx6ul-pinfunc.h`，主线里用同一组引脚的板子可以搜 `ECSPI3_SCLK`。
2. 补全 `work/driver/eeprom_mini.c`。
3. 运行并试一试：

   ```sh
   just drivers run 10-spi
   ```

   ```sh
   insmod /modules/eeprom_mini.ko
   n=/sys/bus/nvmem/devices/mini-eeprom/nvmem
   ls -l $n
   echo hello | dd of=$n bs=1 seek=100
   hexdump -C $n | head
   ```

   不带 `-drive` 时，模拟芯片的内容在内存里，退出 QEMU 就没了。想保留内容、在主机上查看，可以给它一个 131072 字节的文件（QEMU 的模型比 16 KiB 大）：

   ```sh
   img=$PWD/labs/drivers/10-spi/work/eeprom.img
   head -c 131072 /dev/zero | tr '\0' '\377' >$img
   just drivers run 10-spi work -drive if=mtd,format=raw,file=$img
   ```

   加上 `-trace 'm25p80_*'` 能看到芯片收到的每条指令。

## 检查

```sh
just drivers check 10-spi
```

检查脚本从偏移 50 写 1000 字节再读回，在主机上查看后备文件里的内容和它两侧，从 QEMU 的跟踪里确认 17 次页编程、每次之前有单独一个片选周期的 WREN、不跨 64 字节页、之后读了状态，并检查末尾的短读。此外是所有驱动实验共有的 `checkpatch.pl`、sparse、反复加载卸载、kmemleak 和内核日志检查。

检查脚本看不出这些：

- **忙等待和超时**。模拟芯片从不报忙，脚本只能看到你读过状态寄存器，看不出你有没有判断 bit 0、超时是否正确。
- **写使能和页回绕**。模型写完一页后不清写使能，也不在页尾回绕，所以漏掉 WREN 或不拆页的驱动在 QEMU 里读回来仍然是对的；脚本靠跟踪里的指令顺序判断。真实芯片上会丢数据。
- 读写之间的互斥。
- SPI 模式、时钟频率、引脚配置和片选极性是否适合真实芯片：QEMU 不模拟引脚复用和时序。
- 缓冲区能否用于 DMA：这里用 PIO。
- `probe` 在芯片缺失时的行为，以及不支持的设备树配置是否被拒绝。

## 上板

参考答案只在 QEMU 里验证过。

接线（断电操作），模块引脚名按 AT25128 数据手册：

| P4 | 信号 | 模块 |
| --- | --- | --- |
| 17 | `UART2_TXD`（用作 GPIO1_IO20） | CS |
| 18 | `UART2_RXD`（SCLK） | SCK |
| 19 | `UART2_RTS`（MISO） | SO |
| 20 | `UART2_CTS`（MOSI） | SI |
| 47 | GND | GND |
| 48 | 3V3 | VCC |

`WP` 和 `HOLD` 要接到 3V3（有些模块已经接好）。不要接 46 脚的 5V。先确认模块芯片的容量、页大小和在 3.3 V 下允许的最高时钟，和设备树对照；页大小写大了会丢数据。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/10-spi/work/build/` 里的。然后：

```sh
insmod /modules/eeprom_mini.ko
n=/sys/bus/nvmem/devices/mini-eeprom/nvmem
echo hello | dd of=$n bs=1 seek=100
hexdump -C $n | head      # 断电再上电后应该还在
```

什么都没接时，MISO 悬空，读到的值不确定：`probe` 可能超时失败，也可能“成功”而读出全 0。以写入后断电再读为准。

## 提示

<details>
<summary>提示 1：insmod 成功但没有 nvmem 设备</summary>

`ls /sys/bus/spi/devices/` 里有没有 `spi2.0`（`ecspi3` 是第三个控制器）。有设备没绑定就看 `dmesg`；`cat /sys/kernel/debug/devices_deferred` 能看出 `probe` 是否在等别的东西。

</details>

<details>
<summary>提示 2：读出来全是 0xff</summary>

芯片没被选中，或者指令、地址没发对。用 `-trace 'm25p80_*'` 看它收到了什么。

</details>

<details>
<summary>提示 3：页编程次数不对</summary>

第一段能写几个字节？只取决于起始偏移在页内的位置：`off & (page_size - 1)`。

</details>

## 想一想

写进 `docs/notes/`：

1. 如果锁只罩住 `spi_write()`，不罩住轮询，并发的读会看到什么？
2. 轮询时睡眠还是忙等？一次写周期约 5 ms，写满 16 KiB 要多久，瓶颈在总线还是在芯片？
3. 把 `tx` 换成栈上数组，在 QEMU 里能工作吗？在用 DMA 的板子上呢？`spi_write_then_read()` 为什么没有这个限制？
4. 对照 `drivers/misc/eeprom/at25.c`：它为什么用 `spi-mem` 接口和 `spi_mem_adjust_op_size()`？`io_limit` 限制了什么？它怎样处理 9 位地址的小芯片，怎样支持铁电存储器（`cypress,fm25`）？它用 `dev_name()` 做 nvmem 名字，和你的固定名字相比，接两颗芯片时会怎样？
