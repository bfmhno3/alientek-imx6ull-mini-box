# 12-mmap-dma：mmap 与 DMA 映射

## 目标

写 `dmacopy.ko`：一个杂项设备 `/dev/dmacopy`，有源、目的两个缓冲区，用户程序用 `mmap` 直接读写它们，再用一个 `ioctl` 让 DMA 控制器把源拷到目的。做完后你应该能说清：用户空间的地址怎样指到内核的页上；CPU、缓存和 DMA 设备看到的“同一块内存”什么时候会不一样；一次 DMA 传输超时后为什么不能直接返回。

- 硬件：可选。上板不需要外接任何东西。
- 资料：`Documentation/core-api/dma-api-howto.rst`、`Documentation/driver-api/dmaengine/client.rst`、`include/linux/dmaengine.h`、`include/linux/dma-mapping.h`、`mm/memory.c` 里 `vm_map_pages()` 的注释；参考手册 SDMA 一章。

## 动手前先想

1. `read()`/`write()` 每次都要拷贝数据。`mmap` 之后用户程序读写缓冲区，还会进内核吗？
2. CPU 写了缓冲区，数据可能还停在数据缓存里。DMA 设备直接读内存，读到的是什么？反方向呢？
3. 驱动等 DMA 完成时超时了，直接释放缓冲区返回错误。如果硬件只是慢了一点，会发生什么？

## 背景

### mmap

`mmap` 调到 `file_operations.mmap`，参数是新建的 `vm_area_struct`（VMA）：用户空间的一段地址。驱动负责让它指向物理页。页数固定、一开始就都存在时，最简单的做法是在 `mmap` 里一次填好页表：

```c
return vm_map_pages(vma, pages, nr_pages);
```

`pages` 是 `struct page *` 数组。用户给的偏移（以页为单位，`vma->vm_pgoff`）是数组下标；偏移或长度超出数组时它返回 `-ENXIO`。把源的页和目的的页放进同一个数组，偏移 0 就是源，偏移 `size` 就是目的。

- 映射是对文件的引用，不是对文件描述符的：`close(fd)` 后映射仍然有效，模块也因此卸不掉（靠 `.owner`）。
- `MAP_PRIVATE` 的映射一写就复制出一个私有页，写进去的东西驱动看不到。本实验拒绝它（检查 `VM_SHARED`）。
- 页会被用户看到，分配时要清零。

缓冲区还要能做 DMA。`alloc_pages_exact()` 给出物理上连续的页，`virt_to_page()` 可以逐页取到 `struct page`。

### 两类 DMA 内存

| | 一致性映射 `dma_alloc_coherent()` | 流式映射 `dma_map_single()` |
| --- | --- | --- |
| 内存从哪来 | 由它分配 | 已经分配好的内核内存 |
| 缓存 | ARM 上默认关掉缓存 | 保持可缓存，映射和解除映射时清理/作废 |
| CPU 和设备 | 随时都能访问 | 同一时刻只归一方 |
| 适合 | 描述符环、长期共享的小结构 | 大块数据，传一次映射一次 |

本实验用流式映射：用户程序要反复读写缓冲区，关掉缓存会很慢。规则是：

- `dma_map_single(dev, ptr, len, DMA_TO_DEVICE)` 把缓存里的脏数据写回内存。之后到解除映射前，CPU 不要写它。
- `DMA_FROM_DEVICE` 保证解除映射后 CPU 读到的是设备写的内容。解除映射前 CPU 不要读它。
- 不解除映射又要让 CPU 看一眼时，用 `dma_sync_single_for_cpu()` 和 `..._for_device()`。
- 返回值要用 `dma_mapping_error()` 检查。
- `dev` 是**做传输的设备**，这里是 `chan->device->dev`：地址能不能到达、需不需要维护缓存，取决于它。

### dmaengine 客户端

DMA 控制器驱动向 dmaengine 框架登记通道；使用者不关心是哪一个控制器：

| 步骤 | 函数 |
| --- | --- |
| 要一个会拷贝内存的通道 | `dma_cap_set(DMA_MEMCPY, mask)`、`dma_request_chan_by_mask()` |
| 准备描述符 | `dmaengine_prep_dma_memcpy()` |
| 挂回调、提交 | `tx->callback`、`dmaengine_submit()`、`dma_submit_error()` |
| 让硬件开始 | `dma_async_issue_pending()` |
| 等 | `wait_for_completion_timeout()` |
| 放弃 | `dmaengine_terminate_sync()` |

`submit` 只是排队，漏掉 `issue_pending` 传输永远不开始。超时后要先 `terminate_sync`：它返回时，硬件和回调都不再碰你的缓冲区，这之后才能解除映射。

不同控制器对长度和地址的对齐要求不同（`dma_device.copy_align`，用 `is_dma_copy_aligned()` 判断）。i.MX 的 SDMA 要求 4 字节对齐。

没有任何控制器时，`dma_request_chan_by_mask()` 返回 `-EPROBE_DEFER`。这对在 `probe` 里调用的驱动有意义，对 `module_init` 没有，应该换成 `-ENODEV`。

### 给定的软件 DMA 引擎

QEMU 不模拟 SDMA 的传输，所以 `support/memcpy_engine.c` 提供了一个“DMA 控制器”：一个 `DMA_MEMCPY` 通道，在工作队列里用 CPU 按 DMA 地址拷贝。对客户端来说它和硬件没有区别：异步完成、回调、可终止。不用改它，但值得读一遍，尤其是 `terminate_all` 和 `synchronize` 的分工。它的参数 `stall` 让传输永远不完成，`copies`、`aborted` 记录做了多少、丢弃了多少。

### 要实现的行为

- 参数 `size`：每个缓冲区的大小，默认 64 KiB，必须是页的整数倍且不超过 4 MiB，否则加载失败并返回 `-EINVAL`。
- 没有能拷贝内存的通道时加载失败，返回 `-ENODEV`。
- `mmap` 偏移 0 是源，偏移 `size` 是目的；超出两者、或私有映射要失败。
- `DMACOPY_IOC_COPY`（`dmacopy.h`）把源的前 `len` 字节拷到目的。`len` 为 0、超过 `size` 或不满足通道的对齐要求时返回 `-EINVAL`；其他命令返回 `-ENOTTY`。
- 一秒内没完成就终止传输，返回 `-ETIMEDOUT`。
- 同时只做一次拷贝。

## 步骤

```sh
just drivers start 12-mmap-dma
```

1. 补全 `work/driver/dmacopy.c`。`dmacopy.h`、`Makefile` 和 `support/` 已经给好。
2. QEMU 里的 SDMA 会登记通道、但从不完成传输，而你的驱动很可能拿到它的通道。运行时用一份禁用了 SDMA 的设备树：

   ```sh
   just drivers build 12-mmap-dma work
   b=$PWD/labs/drivers/12-mmap-dma/work/build
   cp $b/imx6ull-alientek-mini.dtb $b/no-sdma.dtb
   nix develop .#kernel -c fdtput -t s $b/no-sdma.dtb \
       /soc/bus@2000000/dma-controller@20ec000 status disabled
   just drivers run 12-mmap-dma work -dtb $b/no-sdma.dtb
   ```

   ```sh
   ls /sys/class/dma                      # 现在是空的
   insmod /modules/memcpy_engine.ko
   insmod /modules/dmacopy.ko
   ls /sys/class/dma                      # dma0chan0
   dmacopy-test                           # programs/dmacopy-test.c
   echo 1 >/sys/module/memcpy_engine/parameters/stall
   dmacopy-test stall
   echo 0 >/sys/module/memcpy_engine/parameters/stall
   cat /sys/kernel/debug/dma-api/error_count
   rmmod dmacopy; rmmod memcpy_engine
   ```

   不加 `-dtb` 启动一次，再跑 `dmacopy-test stall`，就能看到真实控制器不响应时你的超时路径。

## 检查

```sh
just drivers check 12-mmap-dma
```

检查脚本用禁用了 SDMA 的设备树启动，拷贝 1、4096 和 65536 字节并确认多余部分没被改动，检查各种错误返回和映射规则，确认拷贝确实经过 DMA 通道、超时的传输被终止、没有遗留的 DMA 映射、`DMA_API_DEBUG` 没有报错，以及没有通道时干净地加载失败。此外是所有驱动实验共有的 `checkpatch.pl`、sparse、反复加载卸载、kmemleak 和内核日志检查。

检查脚本看不出这些：

- **缓存同步**。QEMU 不模拟缓存，给定的引擎又声明自己是缓存一致的，所以映射方向写反、解除映射前就读目的缓冲区、漏掉 `dma_sync_*`，拷贝结果都照样正确。能发现问题的只有 `DMA_API_DEBUG`（而且只能发现接口用错，例如没检查 `dma_mapping_error()`、解除映射的长度或方向和映射时不一致）和真实的板子。
- 传给 `dma_map_single()` 的设备对不对。
- 通道的对齐要求有没有判断：给定的引擎没有任何要求。
- 缓冲区是否物理连续：引擎逐页拷贝，但只从起始地址往后数，用 `vmalloc` 通常会拷错，不保证每次都错。
- 超时后是否在解除映射**之前**终止传输。
- 多个进程同时 `ioctl` 时的互斥。
- 分配失败时的撤销路径。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/12-mmap-dma/work/build/` 里的（原样的 `imx6ull-alientek-mini.dtb`，SDMA 保持启用）。**不要加载 `memcpy_engine.ko`**，让驱动拿到 SDMA 的通道：

```sh
insmod /modules/dmacopy.ko
ls /sys/class/dma/*/device/driver -d
dmacopy-test
```

这条路径完全没有测试过。已知的几点：

- 内核配置里没有外部 SDMA 固件时，`imx-sdma` 使用芯片 ROM 里的脚本；内存到内存拷贝走的就是它。启动日志会提示 `using ROM firmware`。
- SDMA 要求 4 字节对齐，参考答案对 1 字节的拷贝返回 `-EINVAL`，`dmacopy-test` 的那一项会是 `FAIL`。
- SDMA 驱动把超过 65535 字节的拷贝拆成多个缓冲描述符，64 KiB 会拆成两段，第二段起始地址不对齐。结果是否正确要在板上确认。
- 缓存问题只有这里能暴露：多拷几次，每次换内容。

## 提示

<details>
<summary>提示 1：ioctl 总是 ETIMEDOUT</summary>

`cat /sys/class/dma/*/device/uevent`：通道是谁的？是 `imx-sdma` 的话，用上面禁用了 SDMA 的设备树。否则检查有没有调 `dma_async_issue_pending()`。不要试图 `unbind` 掉 `imx-sdma`：这个内核版本在 QEMU 里这样做会 Oops。

</details>

<details>
<summary>提示 2：程序里 mmap 得到 ENXIO 或读到别的内容</summary>

页数组的长度是两个缓冲区的总页数吗？目的缓冲区的页从下标 `size / PAGE_SIZE` 开始。

</details>

<details>
<summary>提示 3：DMA-API 报错</summary>

`dmesg` 里的第一行说明是哪种错误，后面的调用栈指到你的函数。常见的是没有调 `dma_mapping_error()`，或解除映射时用了不同的长度、方向。

</details>

## 想一想

写进 `docs/notes/`：

1. 给定引擎的 `memcpy_terminate_all()` 为什么不能直接 `flush_work()`？如果客户端只调 `dmaengine_terminate_async()` 就解除映射，会出什么事？
2. `probe` 里把引擎的 `dma_coherent` 去掉，在 QEMU 里能看出区别吗？在板子上为什么会丢数据？想想解除 `DMA_FROM_DEVICE` 映射时对缓存做了什么。
3. 用 `dma_alloc_coherent()` 分配两个缓冲区、再用 `dma_mmap_coherent()` 映射给用户，代码会怎样变？用户程序读写它的速度呢？
4. 本实验每次 `ioctl` 都映射、解除映射。什么情况下值得改成只映射一次、每次 `dma_sync_*`？
5. 对照 `drivers/dma/dmatest.c`：它怎样发现“多拷了”或“少拷了”？为什么长度和偏移要按 `copy_align` 取整？它用 `dmaengine_get_unmap_data()` 代替手工解除映射，好处是什么？传输超时时它按什么顺序解除映射和 `terminate`，你的驱动为什么不能照做？
