# 18-camera：V4L2 采集设备和摄像头链路

## 目标

写 `testcam.ko`：一个没有传感器的摄像头。它是标准的 V4L2 采集设备，以 30 帧每秒送出移动的彩条。另外在设备树里描述真正的摄像头链路（CSI 控制器和 OV5640 传感器），留给主线驱动。做完后你应该能说清：一个缓冲区在用户程序、videobuf2 和驱动之间怎样轮转；停止采集时驱动欠着什么；摄像头链路为什么要在设备树里用 endpoint 互相指向。

- 硬件：可选。实验本身什么都不用接；真实链路要一个 OV5640 模块。
- 资料：内核源码 `Documentation/driver-api/media/v4l2-dev.rst`、`Documentation/driver-api/media/v4l2-videobuf2.rst`、`include/media/videobuf2-core.h` 里 `struct vb2_ops` 的注释、`Documentation/userspace-api/media/v4l/`（`capture.c.rst`、`mmap.rst`、`buffer.rst`）、`Documentation/devicetree/bindings/media/i2c/ovti,ov5640.yaml`、`nxp,imx7-csi.yaml` 和 `video-interfaces.yaml`；参考手册 CSI 一章。

## 动手前先想

1. 640x480 的 RGB565 一帧多少字节？30 帧每秒是多少数据？用 `read()` 拷贝和用 `mmap` 有什么差别？
2. 用户程序还没归还缓冲区，下一帧就到了。驱动该等，还是丢掉这一帧？用户程序怎样知道丢过帧？
3. 传感器的控制走哪条线，图像数据走哪条线？一个驱动能同时管两头吗？

## 背景

### 缓冲区的轮转

```text
REQBUFS → 缓冲区归用户程序
QBUF    → 交给 vb2；开始采集后 vb2 调 buf_queue，归驱动
驱动填好 → vb2_buffer_done()，归 vb2
DQBUF   → 回到用户程序（mmap 过，不拷贝）
```

videobuf2（vb2）负责分配、mmap、阻塞和 `poll`、各种错误的顺序。驱动只实现 `struct vb2_ops`：

| 回调 | 做什么 |
| --- | --- |
| `queue_setup` | 回答缓冲区几个平面、多大 |
| `buf_prepare` | 检查大小，设 payload |
| `buf_queue` | 把缓冲区挂到自己的链表上 |
| `start_streaming` | 启动硬件 |
| `stop_streaming` | 停下硬件，**交还手里所有缓冲区** |

`vb2_buffer_done()` 可以在中断里调用。停止时还没填的缓冲区用 `VB2_BUF_STATE_ERROR` 交还。少还一个，内核会打印 `WARNING: ... stop_streaming operation is leaving buffer ... in active state`。

内存类型用 `vb2_dma_contig_memops`：物理连续的 DMA 内存（这里来自 CMA），和 i.MX 的 CSI 要的一样。`q->dev` 指出替谁分配。CPU 用 `vb2_plane_vaddr()` 写它。这种内存在 ARM 上默认不经缓存，逐像素读写很慢：先在普通内存里拼好一行，再整行 `memcpy()`。

### 帧源

真实硬件里每帧结束产生一个中断。这里用 `hrtimer` 代替：每 1/30 秒记下帧号和时间（`ktime_get_ns()`）。定时器回调在硬中断里，写 600 KiB 太久，所以只 `queue_work()`，由工作项画图。

- `sequence` 数的是**帧**，不是缓冲区：没有缓冲区的那一帧丢掉，序号照样加一。用户程序看到跳号就知道丢帧了。
- 时间戳记帧到达的时刻，不是画完的时刻。时钟是单调时钟，要在 `q->timestamp_flags` 里说明。
- 工作项可能在“还没取帧号”时又被排了一次队，别把同一帧送两次。
- 停止时的顺序：先停定时器（它会排工作项），再 `cancel_work_sync()`，最后清链表。`stop_streaming` 被调用时持有 `q->lock`，所以工作项不能去拿这把锁。

### V4L2 设备

`v4l2_device_register()` → `vb2_queue_init()` → `video_register_device()`。最后一步返回时设备节点就能打开了，所以它放最后。

ioctl 在 `struct v4l2_ioctl_ops` 里实现，缓冲区相关的都有现成的 `vb2_ioctl_*`。`S_FMT` 的规矩是：做不到的要求**改成**能做的，而不是报错；缓冲区还分配着时返回 `-EBUSY`。

生命周期：设备解绑（`remove`）时可能还有程序开着 `/dev/video0`。所以状态结构不能用 `devm_kzalloc()`：在 `v4l2_dev.release` 里释放，`remove` 里用 `vb2_video_unregister_device()` 和 `v4l2_device_disconnect()`、`v4l2_device_put()`。

### 要实现的行为

- 匹配 `compatible = "alientek,test-camera"`，card 名 `testcam`。
- 只有 RGB565，320x240 和 640x480（默认后者），固定 30 帧每秒。
- 第 `n` 帧（从 0 数）第 `x` 列的颜色是 `testcam.h` 里的 `testcam_pixel(x, width, n)`：8 条彩条，每帧左移 4 个像素。`sequence` 就是 `n`，每次开始采集从 0 起。
- 实现的 ioctl：`QUERYCAP`、输入（只有一个）、格式、帧大小和帧间隔、`G_PARM`/`S_PARM`、缓冲区和开停采集。

### 真实链路

```text
OV5640 ──8 位并行数据、PIXCLK、HSYNC、VSYNC──> CSI ──DMA──> 内存
   ▲
   └── I2C2（寄存器配置）、XCLK、复位、掉电
```

两个驱动各管一头：`ov5640` 是 I2C 设备上的 V4L2 子设备，`imx7-media-csi` 管 CSI。谁接着谁写在设备树的 graph 绑定里：两边各有一个 `port/endpoint`，`remote-endpoint` 互相指向；总线宽度、极性写在 endpoint 上。

节点要这样描述：

- `&csi`：`status = "okay"`，引脚照抄 `imx6ul-14x14-evk.dtsi` 的 `csi1grp`，endpoint 的 `bus-type` 是并行总线（`dt-bindings/media/video-interfaces.h`）。
- `&i2c2`（`UART5_TX_DATA`/`UART5_RX_DATA`）下的 `camera@3c`：`compatible = "ovti,ov5640"`，8 位总线，`data-shift = <2>`，其余 endpoint 属性参考 evk。时钟 `xclk` 取 `IMX6UL_CLK_CSI`，经 `CSI_MCLK` 引脚输出（和 evk 一样，这个焊盘写在传感器节点的引脚组里）。
- 复位接 `GPIO1_IO02`（低有效），掉电接 `GPIO1_IO04`（高有效）。evk 用的是扩展芯片上的 GPIO，这两项不能照抄。
- 三路供电 `AVDD`/`DVDD`/`DOVDD` 是 binding 要求的。参考答案用固定稳压器节点代表，这是**假设**，见“上板”。

QEMU 里没有这颗传感器：启动日志里会有 OV5640 读芯片 ID 失败的错误，这是预期的。CSI 驱动能绑定，但没有传感器就不会出现它的采集节点。

## 步骤

```sh
just drivers start 18-camera
```

1. 补全 `work/dts/lab.dts`：`testcam` 节点和真实链路。
2. 补全 `work/driver/testcam.c`。建议顺序：注册设备和格式 ioctl → 缓冲区回调 → 帧源。
3. 运行并试一试：

   ```sh
   just drivers run 18-camera
   ```

   ```sh
   insmod /modules/testcam.ko
   cat /sys/class/video4linux/video*/name
   capture formats                # programs/capture.c
   capture stream 640x480
   capture cycles
   capture buffers
   dmesg | grep -i ov5640         # 预期有错误
   ```

## 检查

```sh
just drivers check 18-camera
```

脚本先用 `fdtget` 检查设备树里的真实链路（节点、endpoint、复位和掉电 GPIO、CSI / I2C2 / `CSI_MCLK` 焊盘、时钟和三路供电），再在虚拟机里检查：格式 ioctl 和 `S_FMT` 的调整；两种大小各 30 帧，序号连续、间隔 33 ms（±20 %，取中位数和平均值）、每帧图像逐像素正确；连续三轮开停；带着排队的缓冲区停止和关闭；缓冲区不够时序号跳变；打开着设备解绑再绑定。

检查脚本看不出这些：

- 真实链路能不能出图：QEMU 没有传感器，CSI 只是一块假寄存器。脚本只核对节点写得对不对。
- 引脚的电气配置值、endpoint 的极性属性、实际时钟频率、供电是否正确：QEMU 不模拟 IOMUXC 和这些电源。
- 单帧的抖动：虚拟机里的定时本来就不准。
- 画面撕裂之类肉眼才看得出的问题；也没有跑 `v4l2-compliance`。
- 解绑时还有缓冲区被 `mmap` 着的情况。

## 上板

参考答案只在 QEMU 里验证过。

先做和摄像头无关的部分。按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/18-camera/work/build/` 里的。然后：

```sh
insmod /modules/testcam.ko
capture formats
capture stream 640x480
```

**电平**：SoC 的 `CSI_*` 引脚（数据、`HSYNC`、`VSYNC`、`PIXCLK`、`MCLK`）属于 `NVCC_CSI` 电源域，核心板把它接在 **2.8 V**（见[核心板总结](../../../docs/imx6ull-core-v2.0-schematic.md)）。数据手册的绝对最大值是电源域电压加 0.32 V，所以输出 3.3 V 信号的模块会超出引脚耐压，接之前用资料或示波器确认。另一边，I2C2 的上拉、底板上 `CSI_RESET` 和 `CSI_PWDN` 的 10K 上拉都接 3.3 V，`P1` 的 1 脚给模块的也是 3.3 V：确认模块受得了。

接摄像头之前还要**对照原理图和模块资料确认**，本实验没有核实过：

- 模块排针是否和底板的 `P1` 一一对应（`P1` 的信号见[底板原理图摘要](../../../docs/imx6ull-mini-v2.2-baseboard-schematic.md)），它的 D0–D7 是否就是传感器的 D2–D9（`data-shift = <2>` 假定如此）。
- 模块的供电：它要什么电压、自己有没有稳压器。设备树里的 1.5 V / 1.8 V / 2.8 V 节点只是占位，不会控制任何硬件。
- 模块的时钟：有些 OV5640 模块自带晶振，那样 `xclk` 应该是一个 `fixed-clock` 节点，`CSI_MCLK` 也不一定接到模块。

确认后，`dmesg | grep -i -e ov5640 -e csi` 里传感器应该不再报错。要真正采图还需要用 `media-ctl` 配置媒体链路（`Documentation/admin-guide/media/imx7.rst`），本实验的 initramfs 里没有这个工具。

## 提示

<details>
<summary>提示 1：open 或第一个 ioctl 就 Oops</summary>

`video_set_drvdata()` 要在 `video_register_device()` 之前。`vdev->release` 不能为空；结构嵌在你自己的状态里时用 `video_device_release_empty`。

</details>

<details>
<summary>提示 2：video_register_device 返回 -EINVAL，或 REQBUFS 失败</summary>

`device_caps`、`v4l2_dev`、`fops`、`ioctl_ops`、`release` 都要填。队列要有 `lock`、`ops`、`mem_ops`、`io_modes`、`type`、`dev` 和 `timestamp_flags`。

</details>

<details>
<summary>提示 3：STREAMON 之后 DQBUF 一直超时</summary>

看定时器有没有重新装上（`hrtimer_forward_now()` 加 `HRTIMER_RESTART`），`buf_queue` 有没有把缓冲区挂上链表。`vb2_ioctl_*` 还要求 `vdev->queue` 指向队列。

</details>

<details>
<summary>提示 4：序号偶尔重复或跳号</summary>

帧号和时间在锁里一起读写。想想工作项正在运行时定时器又排了它一次。

</details>

## 想一想

写进 `docs/notes/`：

1. 如果改成 `vb2_vmalloc_memops`，哪些地方不用变？真实的 CSI 为什么不能用它？
2. `start_streaming` 返回错误时，已经 `buf_queue` 过的缓冲区该怎么办？`min_queued_buffers` 解决什么问题？
3. 驱动里哪些数据由 `cam->lock` 保护，哪些由 `cam->slock` 保护？能只用一把锁吗？
4. 对照两个主线驱动。`drivers/media/platform/nxp/imx7-media-csi.c`：它怎样等到传感器驱动出现（async notifier）？缓冲区地址怎样交给硬件，没有缓冲区时 DMA 写到哪里？为什么它用两个缓冲区寄存器？`drivers/media/test-drivers/vivid/`：它同样是假摄像头，用内核线程而不是 hrtimer，多做了哪些你的驱动没有的东西？
