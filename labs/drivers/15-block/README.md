# 15-block：块设备

## 目标

写 `ramblk.ko`：一块用内存做的磁盘 `/dev/ramblk0`，第一次写到某处时才分配那里的页。它能 `mke2fs`、挂载、丢弃（discard）。做完后你应该能说清：文件系统的一次写怎样变成驱动收到的 `request`；`queue_rq` 里什么能做、什么不能做；为什么磁盘驱动里分配内存要用 `GFP_NOIO`。

- 硬件：可选。上板不需要外接任何东西。
- 资料：`Documentation/block/blk-mq.rst`、`Documentation/core-api/xarray.rst`、`Documentation/core-api/gfp_mask-from-fs-io.rst`、`include/linux/blk-mq.h` 里 `struct blk_mq_ops` 的注释、`include/linux/blkdev.h` 里的 `struct queue_limits`。

## 动手前先想

1. 字符设备的 `read()` 直接调到你的函数。`cat /mnt/file` 也会直接调到磁盘驱动吗？中间有哪些东西？
2. 一块 16 MiB 的内存盘，一上来就把 16 MiB 分配好和用到时再分配，各有什么代价？没写过的地方应该读出什么？
3. 内存紧张时，内核会把脏页写回磁盘来腾地方。如果磁盘驱动在处理写请求时又去分配内存，会发生什么？

## 背景

### 从文件到请求

```text
read()/write() → 文件系统 → 页缓存 → bio → 块层（合并、调度）→ request → 你的 queue_rq
```

- **bio** 描述一段连续的磁盘扇区和一组内存段。**request** 是一个或几个相邻的 bio，是驱动处理的单位。
- 扇区号（`blk_rq_pos()`）永远以 512 字节（`SECTOR_SIZE`）为单位，和设备的逻辑块大小无关。
- 带 `O_DIRECT` 打开时跳过页缓存，每次访问原样到达驱动。测试程序靠它。
- `rq_for_each_segment()` 逐段给出 `struct bio_vec`（页、页内偏移、长度）。一段不会跨内存页，但**可能跨磁盘上的页**：扇区 3 开始的 4096 字节就占了你的两个页。

### blk-mq

驱动先描述硬件队列，再创建磁盘：

| 步骤 | 函数 |
| --- | --- |
| 队列个数、深度、回调、标志 | `blk_mq_alloc_tag_set()` |
| 磁盘和它的请求队列，带上限制 | `blk_mq_alloc_disk(set, &lim, queuedata)` |
| 名字、操作表、容量（以扇区计） | `set_capacity()` 等 |
| 让它出现 | `device_add_disk()` |

`device_add_disk()` 返回之前就可能有 I/O 进来（内核要读分区表），所以它必须放在最后。卸载时反过来：`del_gendisk()`、`put_disk()`、`blk_mq_free_tag_set()`，之后才能释放数据。

`queue_rq` 收到请求后调 `blk_mq_start_request()`，做完调 `blk_mq_end_request(rq, status)`。传输的成败通过后者报告；`queue_rq` 的返回值说的是驱动有没有接下这个请求。

默认 `queue_rq` **不能睡眠**。你的驱动要分配页、拿互斥锁，所以要在 `tag_set.flags` 里设 `BLK_MQ_F_BLOCKING`。

### 页和 xarray

`struct xarray` 是按整数下标存指针的稀疏数组。下标用“磁盘偏移 / `PAGE_SIZE`”，没写过的地方 `xa_load()` 返回 `NULL`。用到的接口：`xa_load()`、`xa_store()`（可能分配内存，返回值用 `xa_is_err()` 检查）、`xa_erase()`、`xa_for_each_range()`、`xa_destroy()`。`xa_destroy()` 只释放 xarray 自己，不释放里面指向的页。

分配页用 `alloc_page(GFP_NOIO | __GFP_ZERO | __GFP_HIGHMEM)`。高端内存的页没有固定的内核地址，用 `memcpy_page()`、`memzero_page()`，它们替你做临时映射。

请求可以并发地到来。读正在拷贝一个页时，另一个请求丢弃并释放了它，就是释放后使用。本实验用一把互斥锁保护页和计数。

### queue_limits 和 discard

驱动在 `struct queue_limits` 里声明自己能接受什么，块层据此切分和拒绝请求：

| 字段 | 含义 |
| --- | --- |
| `logical_block_size` | 可寻址的最小单位；访问的位置和长度都是它的整数倍 |
| `physical_block_size` | 对性能最合适的单位，`mke2fs`、分区工具会参考 |
| `max_hw_discard_sectors` | 一次丢弃最多多少扇区；0 表示不支持 |
| `discard_granularity` | 丢弃按多大单位回收 |

`discard` 告诉设备“这段数据不要了”（文件系统删文件、`blkdiscard`、SSD 的 TRIM）。请求类型是 `REQ_OP_DISCARD`，没有数据段，只有起始扇区和 `blk_rq_bytes()`。`discard_granularity` 只是建议，范围不一定对齐到页。

### 要实现的行为

- 参数 `size_mb`：磁盘大小，默认 16，只接受 1 到 1024，否则加载失败并返回 `-EINVAL`。
- 参数 `logical_block_size`：默认 512。块层自己会拒绝它处理不了的值（本内核上是小于 512、大于页大小、不是 2 的幂；0 表示默认值），驱动不用重复检查。
- 设备名 `ramblk0`。没写过的地方读出零，读不分配页。
- 写到哪里才分配哪里的页。
- 丢弃：完全覆盖的页释放掉，两头不满一页的部分清零。丢弃过的范围读出零。
- sysfs `/sys/block/ramblk0/pages`：当前分配了多少页。
- 有人开着设备（包括挂载着）时不能卸载模块；卸载时归还全部内存。

## 步骤

```sh
just drivers start 15-block
```

1. 补全 `work/driver/ramblk.c`。建议顺序：先让磁盘出现（`ls /sys/block`），再做读写，然后 `pages`，最后 discard。
2. 运行并试一试：

   ```sh
   just drivers run 15-block
   ```

   ```sh
   insmod /modules/ramblk.ko
   ls -l /dev/ramblk0
   cat /sys/block/ramblk0/size /sys/block/ramblk0/pages
   ramblk-test                                 # programs/ramblk-test.c
   mke2fs /dev/ramblk0
   mkdir /mnt; mount -t ext2 /dev/ramblk0 /mnt
   echo hello >/mnt/hello; sync; cat /sys/block/ramblk0/pages
   rmmod ramblk                                # 应该被拒绝
   umount /mnt
   blkdiscard /dev/ramblk0; cat /sys/block/ramblk0/pages
   rmmod ramblk
   insmod /modules/ramblk.ko logical_block_size=4096
   mke2fs -b 4096 /dev/ramblk0                 # ext2 的块不能小于设备的逻辑块
   ```

`ramblk-test` 假定没写过的区域是空的，要在刚加载的模块上跑。

## 检查

```sh
just drivers check 15-block
```

检查脚本用测试程序在奇数块偏移上随机读写并比对，确认没写过的地方读出零且读不分配页，写一块只分配一页，对齐和不对齐的丢弃释放了正确数量的页、只清掉了该清的范围，在上面建 ext2 并在重新挂载后比对文件，挂载时 `rmmod` 被拒绝，反复灌满再卸载后内存没有变少，`logical_block_size=4096` 时再走一遍，错误参数被拒绝。此外是所有驱动实验共有的 `checkpatch.pl`、sparse、反复加载卸载、kmemleak 和内核日志检查。

检查脚本看不出这些：

- **并发**。QEMU 里只有一个核，测试一次只发一个请求。不加锁、或者读和丢弃之间有释放后使用，检查照样通过。
- 是否用了 `GFP_NOIO`：内存从来没有紧张到要回收。
- 分配页失败、`xa_store()` 失败、初始化中途失败时的撤销路径。
- 性能。
- kmemleak 不跟踪 `alloc_page()` 的页。泄漏只靠前面“内存有没有还回来”那一项发现，它只能发现大量的泄漏，漏掉几页看不出来。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/15-block/work/build/` 里的。然后：

```sh
insmod /modules/ramblk.ko
ramblk-test
```

这块盘只在内存里，断电就没了，不会碰 SD 卡和 eMMC。格式化前看清设备名是 `/dev/ramblk0`。

## 提示

<details>
<summary>提示 1：insmod 卡住，或者一访问就报 “sleeping function called from invalid context”</summary>

`queue_rq` 里睡眠了，而 tag set 没有 `BLK_MQ_F_BLOCKING`。如果是 `insmod` 卡住：有个请求没有被 `blk_mq_end_request()`，读分区表在一直等它。

</details>

<details>
<summary>提示 2：奇数偏移读回来的数据不对</summary>

一段 `bio_vec` 跨过了磁盘上的页边界。每次拷贝的长度是“这段剩下的”和“这个磁盘页剩下的”里较小的那个。

</details>

<details>
<summary>提示 3：不对齐的丢弃把旁边的数据也清了，或者内核报错</summary>

把范围分成三段：开头不满一页的、中间的整页、末尾不满一页的。整个范围落在一页内部时，三段怎么算？在纸上画一下。

</details>

## 想一想

写进 `docs/notes/`：

1. 去掉 `BLK_MQ_F_BLOCKING`，写一个新位置时内核日志说什么？不睡眠的话，`queue_rq` 可以怎样处理分配失败（看 `BLK_STS_RESOURCE`）？
2. `mke2fs` 默认用 1024 字节的块。`logical_block_size=4096` 时不加 `-b 4096` 挂载，失败在哪一步？
3. 本驱动不支持 `REQ_OP_WRITE_ZEROES`。对 `/dev/ramblk0` 调 `ioctl(BLKZEROOUT)`（BusyBox 的 `blkdiscard` 没有这个功能，在 `ramblk-test.c` 的副本里加几行）之后 `pages` 是多少？要让清零也不占内存，需要设哪个限制、加哪几行？
4. 对照 `drivers/block/brd.c`：它实现的是 `submit_bio` 而不是 `queue_rq`，省掉了哪一层？它不用锁，读和丢弃并发时靠什么保证页不被提前释放（`brd_lookup_page()`）？它的 discard 对不满一页的部分怎么办？
5. 对照 `drivers/block/null_blk/`：它用来测什么？它的 `queue_mode`、`irqmode`、`submit_queues` 参数分别改变了请求路径上的哪一段？
