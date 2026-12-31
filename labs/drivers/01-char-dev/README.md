# 01-char-dev：字符设备

## 目标

写第一个内核模块：一个字符设备 `/dev/memo`，写进去什么就能读出什么。做完后你应该能说清：`open`、`read` 这些系统调用怎样走到你的函数里，内核为什么不能直接解引用用户指针，模块卸载时什么东西必须先消失。

- 硬件：可选。
- 资料：内核源码 `include/linux/fs.h` 里的 `struct file_operations`、`fs/char_dev.c`、`Documentation/userspace-api/ioctl/ioctl-number.rst`、`Documentation/core-api/unaligned-memory-access.rst`（可后读）。

## 动手前先想

1. 用户程序对 `/dev/memo` 调 `read()`。内核凭什么知道该调你的哪个函数？设备节点里记录了什么？
2. 用户传进来的缓冲区指针可能是任意值。直接 `memcpy` 会怎样？
3. 两个进程同时写这个设备，什么东西会被弄坏？

## 背景

### 从节点到函数

`/dev/memo` 只是一个带“主次设备号”的节点。打开它时，内核用设备号找到你用 `cdev_add()` 登记的 `struct cdev`，把它的 `file_operations` 装进这次打开的 `struct file`。

| 步骤 | 函数 |
| --- | --- |
| 申请设备号 | `alloc_chrdev_region()` |
| 把设备号和操作表关联起来 | `cdev_init()`、`cdev_add()` |
| 在 sysfs 里出现，devtmpfs 据此建节点 | `class_create()`、`device_create()` |

每一步都可能失败；失败时按相反顺序撤销已经做完的。内核里常用 `goto` 做这件事。

### 用户指针

`copy_to_user()`、`copy_from_user()` 返回**没有拷贝成功的字节数**，不是错误码。它们可能睡眠（缺页），所以不能在持有自旋锁时调用。本实验用互斥锁。

`simple_read_from_buffer()` 已经把“从内核缓冲区按 `*ppos` 读”的边界处理写好了，可以直接用。写没有这么现成的合适函数：本实验要求缓冲区满时返回 `-ENOSPC`。

### 模块引用计数

打开字符设备时，内核会给 `cdev.owner` 和 `file_operations.owner` 指向的模块加引用，`rmmod` 因此被拒绝。两处都应当设成 `THIS_MODULE`；两处都漏了，卸载后还开着的文件会跳进已经释放的代码。

### 要实现的行为

- 参数 `size`：缓冲区大小，默认 4096，只接受 1 到 65536，否则加载失败并返回 `-EINVAL`。
- 读到已写内容的末尾为止。写到 `size` 处返回 `-ENOSPC`，放不下时只写一部分。
- 用 `O_TRUNC` 打开时清空（shell 的 `>` 就是这样）。
- `lseek()` 可以定位到 `size` 以内的任何位置；跳过的部分读出来是零。
- `memo.h` 里的两个 `ioctl`；其他命令返回 `-ENOTTY`。

## 步骤

```sh
just drivers start 01-char-dev
```

第一次构建会编译驱动实验专用的内核（`src/build-linux-drivers`），需要十分钟左右。它打开了锁检查、kmemleak 等调试选项。

1. 补全 `work/driver/memo.c`。`memo.h` 和 `Makefile` 已经给好。
2. 运行并试一试：

   ```sh
   just drivers run 01-char-dev
   ```

   ```sh
   insmod /modules/memo.ko
   cat /proc/devices | grep memo
   ls -l /dev/memo
   echo hello >/dev/memo; cat /dev/memo
   memo-test                      # programs/memo-test.c
   rmmod memo
   ```

## 检查

```sh
just drivers check 01-char-dev
```

除了功能，每个驱动实验的检查都要求：`checkpatch.pl` 和 sparse 没有意见；反复加载卸载 20 次后 kmemleak 没有发现泄漏；内核日志里没有警告。

检查脚本看不出这些：

- 加锁是否正确。锁检查只能发现它跑到过的路径上的问题，并发读写没有专门压测（见 `05-concurrency`）。
- 初始化失败时的撤销路径：脚本没法让 `cdev_add()` 失败。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/01-char-dev/work/build/` 里的。然后：

```sh
insmod /modules/memo.ko
memo-test
```

模块只能装进和它一起编译的内核。

## 提示

<details>
<summary>提示 1：insmod 成功但没有 /dev/memo</summary>

`ls /sys/class/memo/`。如果里面有设备但没有节点，检查 devtmpfs 是否挂载；如果里面是空的，`device_create()` 没有成功。

</details>

<details>
<summary>提示 2：cat 停不下来</summary>

`read` 返回 0 才表示文件结束。你推进 `*ppos` 了吗？

</details>

<details>
<summary>提示 3：rmmod 之后再 insmod 失败</summary>

`__exit` 里少撤销了一样东西。`dmesg` 会说是哪个名字已经存在。

</details>

## 想一想

写进 `docs/notes/`：

1. 把 `copy_from_user` 换成 `memcpy`，用 `memo-test` 的坏指针测试试一次。看到的 Oops 里有什么？
2. `misc_register()` 能把本实验的初始化代码缩短成多少？它替你做了哪几步？
3. 读 `drivers/char/mem.c`：`/dev/zero`、`/dev/null` 怎样区分彼此？它们为什么不需要锁，而你需要？
