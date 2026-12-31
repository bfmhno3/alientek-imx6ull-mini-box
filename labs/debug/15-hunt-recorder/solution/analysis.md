# 分析记录

以下输出来自 QEMU（`mcimx6ul-evk`，`trace` 内核），数值每次不同。

## 现象

反复往 `/dev/recorder` 写，可用内存持续减少，且不回来。读回的内容正确，内核没有告警。

```text
# grep -E "MemFree|^Slab" /proc/meminfo
MemFree:          449272 kB
Slab:              15624 kB
# recorder-test fill 500; grep ...
MemFree:          421240 kB
Slab:              15652 kB
# recorder-test fill 500; grep ...
MemFree:          405980 kB
Slab:              15652 kB
```

注意 `MemFree` 不含每 CPU 页缓存，一次突发分配后它本来就会少几十 MB。要看的是重复多轮后是否还在降，或者把 `/proc/zoneinfo` 里各 `count:` 加回去。加回去之后，2000 次写少了约 64 MB，正好每次 32 KiB。

## 假设与排除

| 假设 | 怎么查 | 结果 |
| --- | --- | --- |
| 只是缓存，不是泄漏 | 加上每 CPU 页缓存、`drop_caches` | 排除：仍然少了 |
| `kmalloc` 出来的对象没释放 | `Slab` 一行、`/proc/slabinfo` | 排除：Slab 不变 |
| kmemleak 能看到 | 扫描两次 | 什么也没有 |
| 是整页分配器的页 | `page_owner` | 成立 |

## 证据

用 `page_owner=on` 启动（`bootargs=page_owner=on just debug run 15-hunt-recorder`），按分配栈汇总：

```text
# recorder-test fill 1000
# awk -v RS= "/recorder_write/" /sys/kernel/debug/page_owner_stacks/show_stacks
 ...
 alloc_pages_exact_noprof+0x4c/0xbc
 recorder_write+0x24/0x100 [recorder]
 ...
nr_base_pages: 8008
```

设备里只应当留着最后一次的 32 KiB，即 8 页；实际有 8008 页记在 `recorder_write()` 名下：每次写漏 8 页。

## 根因

`recorder_write()` 用截断**前**的 `count` 调用 `alloc_pages_exact()`，之后用截断**后**的 `record.length` 记录大小并释放。写 64 KiB 时分配 16 页，只释放前 8 页。`free_pages_exact()` 不记得当初分配了多大，完全按传入的大小释放。

写 32 KiB 以内时两个长度相同，所以普通使用不出问题。

## 修复

先截断，再用同一个长度分配、记录和释放。

修复后同样的步骤：

```text
nr_base_pages: 8
```

## 为什么别的工具没发现

- kmemleak 跟踪 slab、`vmalloc` 和少数显式登记的分配；这些页的首地址在释放时已经注销，尾部的页从来没有单独登记过。
- KASAN、SLUB 调试：没有越界，也不是 slab 对象。
- 页分配器本身不知道哪一页“该被释放”。只有记录每页是谁分配的 `page_owner` 能指出来。
