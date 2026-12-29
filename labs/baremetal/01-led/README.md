# 01-led：点亮第一盏灯

## 目标

写一个不依赖任何固件和库的程序，让底板上的红色 LED 闪烁。做完后你应该能说清：上电之后，CPU 为什么会执行到你写的第一条指令。

- 硬件：开发板、两根 USB Type-C 线。没有板子也能完成 QEMU 部分。
- 资料：参考手册（IMX6ULLRM）的 System Boot、CCM、IOMUXC、GPIO 四章，以及[底板总结](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)。

## 动手前先想

1. LED 是低电平点亮。如果先把引脚设成输出、再写电平，会看到什么？
2. C 函数调用需要栈。`main` 之前谁来设置 `sp`？
3. DDR 此时还没初始化，程序能放在哪里？

## 背景

### 从上电到你的代码

```text
上电 -> Boot ROM -> 读拨码 -> 从 SD/eMMC/USB 取镜像 -> 解析 IVT -> 跳到 entry
```

Boot ROM 固化在芯片里。它在镜像开头找一个叫 IVT 的表，里面写着入口地址和镜像该放到哪里。`mkimage` 会根据 `imximage.cfg` 生成这个表，得到 `.imx` 文件。

### 为什么用片内 RAM

芯片自带 128 KB 片内 RAM（OCRAM），上电就能用。Boot ROM 自己占用头尾两段，启动时只有中间这块是空的：

```text
0x00907000 +----------------------+
           | IVT 等头部，4 KB     |
0x00908000 +----------------------+ <- _start
           | 代码、数据、.bss     |
           | ...                  |
           | 栈，向下增长         |
0x00918000 +----------------------+ <- __stack_top
```

用 DDR 需要先配置内存控制器，那是 `05-ddr` 的内容。

### 点灯需要动哪些寄存器

一个引脚要工作，得过三关：

1. **时钟**：CCM 里 GPIO1 的时钟门控要打开。
2. **引脚**：IOMUXC 把 `GPIO1_IO03` 这个 pad 复用成 GPIO 功能，并设置驱动能力等电气属性。
3. **GPIO**：方向寄存器设成输出，数据寄存器写电平。

以后写设备树时会再见到它们：`clocks`、`pinctrl-0` 和 `gpios` 属性描述的就是这三件事。

## 步骤

```sh
just baremetal start 01-led
```

然后在 `labs/baremetal/01-led/work/` 里：

1. 读 `led.ld`，对照上面的内存图，找出 `_start` 为什么一定在最前面。
2. 在 `start.S` 里设置栈指针，并把 `.bss` 清零。
3. 在参考手册里查出五个寄存器的地址：GPIO1 的时钟门控、pad 的复用寄存器、pad 的属性寄存器、GPIO1 的数据寄存器和方向寄存器。在 `main.c` 里定义它们。
4. 补全 `main.c` 里其余的 `TODO(lab)`。
5. 读 `build/led.dis`，确认编译器生成的代码和你想的一样。

## 检查

```sh
just baremetal check 01-led
```

全部是 `ok:` 就通过。QEMU 被 `timeout` 结束时会打印一行 `terminating on signal 15`，这是正常的。

检查脚本看不出三件事，要靠你自己确认：

- `.bss` 是否真的清零：QEMU 的内存一开始就是 0，而且这个程序没有用到 `.bss`。
- 时钟门控是否打开：QEMU 不模拟时钟门控。
- pad 属性是否合适：QEMU 只记录写入，不模拟电气特性。

想看参考答案的结果：`just baremetal check 01-led solution`。

## 上板

这一步只把程序放进内存，不改动板上的存储，断电就恢复原样。

1. 断电，把拨码开关拨到 USB 下载：`0 1 0 0 0 0 0 0`（D1 到 D8，1 表示 ON）。
2. 一根线接 `USB_TTL`，负责供电；另一根接 `USB_OTG`，负责下载。
3. 打开电源，运行 `uuu -lsusb`，应该看到 `MX6ULL`。
4. 下载并运行：

   ```sh
   just board usb-boot labs/baremetal/01-led/work/build/led.imx
   ```

如果 `uuu` 报权限错误，说明缺 udev 规则。NixOS 上在系统配置里加入：

```nix
services.udev.packages = [ pkgs.uuu ];
```

也可以从 microSD 卡启动。这会覆盖卡上的数据：

```sh
just board sd-write labs/baremetal/01-led/work/build/led.imx /dev/sdX
```

拨码改成 `1 0 0 0 0 0 1 0` 再上电。

如果 LED 看起来常亮但偏暗，是闪得太快，把 `delay` 的参数调大。

### 选做：JTAG

断开 `USB_OTG`，接上调试器，运行 `just board jtag <接口名>`，再用 `arm-none-eabi-gdb work/build/led.elf` 连接 `localhost:3333`。执行 `load`，在 `main` 设断点，单步执行，观察每次写寄存器之后 LED 的变化。

## 提示

<details>
<summary>提示 1：寄存器在手册哪里</summary>

- 时钟门控：CCM 章的 `CCM_CCGR1`，找 gpio1 对应的 CG 位段。每个门控占 2 位，`0b11` 表示一直打开。
- 引脚：IOMUXC 章，搜索 `SW_MUX_CTL_PAD_GPIO1_IO03` 和 `SW_PAD_CTL_PAD_GPIO1_IO03`。
- GPIO：GPIO 章的 `GPIOx_DR` 和 `GPIOx_GDIR`，基地址在 Memory Maps 章。

</details>

<details>
<summary>提示 2：检查说没有复用成 GPIO</summary>

复用寄存器的低 4 位选择功能。查表看 GPIO 是 ALT 几，不是 0。

</details>

<details>
<summary>提示 3：引脚都配置对了，但电平只变了一次</summary>

第一次进 `delay` 时出错了。它的计数变量放在栈上，`sp` 没设好就会访问不存在的内存，触发异常后不再返回。先看 `build/led.dis`，确认 `_start` 在 `0x00908000`，再检查 `sp`。

真板子上可能看不到这个错误：Boot ROM 用过的 `sp` 还留在寄存器里，碰巧能用。能跑不等于正确。

</details>

<details>
<summary>提示 4：清零 .bss 的循环怎么写</summary>

用两个寄存器装起止地址，每次写 4 字节 0 并前进，直到两者相等。先比较再写，这样 `.bss` 为空时也正确。

</details>

## 想一想

写进 `docs/notes/`：

1. 把 `volatile` 去掉会怎样？改一份试试，对比反汇编。
2. `led.imx` 的前 16 字节分别是什么？用 `od -A x -t x4 -N 64` 看，并和参考手册的 IVT 格式对照。
3. SD 卡启动时镜像写在 1 KiB 处，为什么不能从 0 开始？
4. 内核里 `drivers/gpio/gpio-mxc.c` 操作的是同样的寄存器。它在哪里打开时钟，又在哪里配置引脚？
