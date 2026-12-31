# 16-net：网络设备驱动

## 目标

写一个网络驱动 `pairnet.ko`：两块虚拟网卡 `mini0` 和 `mini1`，像用一根网线对接，一端发出的帧从另一端收到。然后读内核的 FEC 驱动（本板以太网用的那个），在里面找到你刚写过的几样东西。做完后你应该能说清：一帧数据怎样离开协议栈、怎样进来；发送队列什么时候停、谁叫醒它；NAPI 为什么要轮询；“网线插没插”由谁告诉协议栈。

- 硬件：可选。
- 资料：内核源码 `Documentation/networking/netdevices.rst`、`Documentation/networking/napi.rst`、`Documentation/networking/driver.rst`、`Documentation/networking/statistics.rst`、`Documentation/networking/phy.rst`、`Documentation/memory-barriers.txt`（只看“SMP barrier pairing”）。

## 动手前先想

1. `ping 10.0.0.2`，而这个地址就在本机另一块网卡上。包会经过驱动吗？
2. 发得比收得快，驱动里的缓冲区满了。丢掉、让发送函数睡眠，还是别的办法？
3. 网卡每收到一帧就中断一次。流量很大时 CPU 会在做什么？
4. 接收端已经被 `ip link set down`，发送端这一刻正在往它的缓冲区里放帧。谁该等谁？

## 背景

### net_device

网络驱动没有 `/dev` 节点。它分配一个 `struct net_device`（`alloc_netdev()`，以太网用 `ether_setup` 初始化），填好 `netdev_ops`，再 `register_netdev()`。注册返回之前就可能有人打开它，所以该准备的要在注册前准备好。

| 回调 | 什么时候调用 |
| --- | --- |
| `ndo_open` / `ndo_stop` | `ip link set up` / `down`，持有 RTNL 锁 |
| `ndo_start_xmit` | 有帧要发；软中断关闭，不能睡眠 |
| `ndo_get_stats64` | 有人读统计（`ip -s link`、`/proc/net/dev`） |

帧装在 `struct sk_buff` 里。`ndo_start_xmit` 返回 `NETDEV_TX_OK` 表示这个 skb 归你了：最终要么交给别人，要么 `dev_kfree_skb_any()`。

### 环和发送队列

本实验每个方向有一个 64 项的环（`PAIRNET_RING`）：生产者是一端的 `ndo_start_xmit`，消费者是另一端的 NAPI。真实网卡的发送环是一样的结构，只是消费者是硬件。

单生产者、单消费者的环不需要锁，但需要顺序：先写槽位再移动 `head`（`smp_store_release()`），先看到 `head` 再读槽位（`smp_load_acquire()`），`tail` 反过来。

环满时调用 `netif_stop_queue()`，协议栈就不再调用发送函数，帧排在 qdisc 里；有了空位由消费者 `netif_wake_queue()`。这里有个经典的竞争：

```text
producer: ring is full
                              consumer: frees every slot, sees queue running
producer: stops the queue     consumer: goes idle
```

队列从此停着，没人叫醒它。解决办法是两边都“先改自己的状态，内存屏障，再看对方的状态”：生产者停队列后 `smp_mb()` 再检查一次环；消费者移动 `tail` 后 `smp_mb()` 再检查队列是否停了。

### NAPI

真实网卡收到帧后发中断，处理函数只做一件事：关掉中断，`napi_schedule()`。之后内核在软中断里调用你的 `poll(napi, budget)`：

- 最多处理 `budget` 帧，逐个交给 `napi_gro_receive()`；返回处理的帧数。
- 不到 `budget` 说明没活了：`napi_complete_done()`，重新开中断。
- 用满了 `budget`：直接返回，内核稍后再叫你。不能同时 complete。

本实验没有硬件中断，发送端的 `napi_schedule()` 就是“接收中断”。权重设成 16（`PAIRNET_WEIGHT`），小于环的大小，这样“用满预算”的路径能跑到。`ndo_open` 里要 `napi_enable()`，`ndo_stop` 里 `napi_disable()`。

交给协议栈之前要调用 `eth_type_trans()`：它设置 `skb->protocol` 和接收网卡。帧可能来自另一个网络命名空间，带着那边的路由缓存、连接跟踪等信息，先用 `skb_scrub_packet()` 清掉。

### 载波

`netif_carrier_on()` / `off()` 表示“链路通不通”。没有载波时协议栈不往这块网卡发。`ethtool` 的“Link detected”来自 `get_link`，通用实现是 `ethtool_op_get_link()`。

真实网卡的载波由 PHY 框架管理：MAC 驱动在打开时连接一个 PHY 设备并给它一个回调，PHY 的状态变化时框架开关载波、调用回调，驱动在回调里按协商结果配置 MAC。

### 统计

32 位 CPU 上读 64 位计数器不是一次完成的，`u64_stats_sync` 让读者发现读到一半被改了并重读。丢弃的帧可以直接用 `dev_core_stats_tx_dropped_inc()`、`dev_core_stats_rx_dropped_inc()` 计数。

### 网络命名空间

两个地址在同一个协议栈里时，Linux 走 `lo`，根本不经过驱动。把 `mini1` 移进另一个网络命名空间，它就像另一台机器：

```sh
unshare -n sleep 100000 &
ip link set mini1 netns $!
nsenter -t $! -n ip addr add 10.0.0.2/24 dev mini1
nsenter -t $! -n ip link set mini1 up
```

### 要实现的行为

- 模块创建 `mini0` 和 `mini1`，MAC 地址随机。
- 发送：对端没打开时丢弃并计入 `tx_dropped`；否则放进对端的环并调度对端的 NAPI；环满则停自己的队列。帧放进环就计入发送统计。
- 接收：NAPI 每次最多交付 `budget` 帧，腾出空位后叫醒对端的队列。
- 两端都打开时两端有载波，任何一端关闭时两端都没有。
- `ndo_stop`：还在自己环里的帧释放掉，计入 `rx_dropped`。
- `ndo_get_stats64`、ethtool 的 `get_link`。

## 步骤

```sh
just drivers start 16-net
```

1. 补全 `work/driver/pairnet.c`。建议顺序：发送和 `poll`；载波；统计；停队列和唤醒；关闭时的清理。
2. 运行并试一试：

   ```sh
   just drivers run 16-net
   ```

   ```sh
   insmod /modules/pairnet.ko
   ip link set mini0 up; ip link set mini1 up
   cat /sys/class/net/mini0/carrier
   # then move mini1 to a namespace as above, give mini0 10.0.0.1/24
   ping -c 3 10.0.0.2
   cat /proc/net/dev
   dmesg
   ```

3. 读源码，填 `work/answers.txt`。五个问题都能在 `src/linux-6.18.71/drivers/net/` 下找到答案：`ethernet/freescale/fec_main.c` 和 `phy/`。别只搜名字：顺着读一遍发送、中断到轮询、链路变化这三条路径。

## 检查

```sh
just drivers check 16-net
```

检查脚本比对 `answers.txt`（正确答案在运行时从内核源码里提取），检查载波和 `get_link`，用 `programs/pairnet-test.c` 灌满环、在环满时关闭接收端，然后把 `mini1` 放进命名空间，`ping`、用 `nc` 传 5 MB、核对统计，在持续发包时反复关开两端。最后是每个驱动实验都有的：卸载、泄漏、内核日志、`checkpatch.pl`、sparse。

灌满环的测试依赖一个技巧：`mini1` 的 NAPI 放到内核线程里（`/sys/class/net/mini1/threaded`），测试程序用实时优先级运行，它不睡眠时 NAPI 线程就没机会运行。

检查脚本看不出这些：

- 内存屏障和停队列的竞争。QEMU 里只有一个核，删掉屏障照样全部通过。要靠审查代码。
- `ndo_stop` 里有没有等正在进行的发送结束（`synchronize_net()`）：窗口太窄。
- 统计有没有用 `u64_stats_sync`。
- 多核、多队列、性能。
- `answers.txt` 只比对名字，看不出你有没有读懂调用路径。

## 上板

参考答案只在 QEMU 里验证过。

按 [03-initramfs](../../linux/03-initramfs/README.md) 的方法经 TFTP 启动，`zImage` 换成 `src/build-linux-drivers/arch/arm/boot/zImage`，设备树和 `uInitrd` 用 `labs/drivers/16-net/work/build/` 里的。然后：

```sh
insmod /modules/pairnet.ko
ip link set mini0 up; ip link set mini1 up
pairnet-test link mini0
```

再按“网络命名空间”一节的命令 `ping`。`mini0`、`mini1` 不碰任何硬件。顺便在板上对照 FEC：`ls -l /sys/class/net/eth0/phydev/driver`，拔插网线看 `dmesg`（接口名以 `ip link` 为准）。

## 提示

<details>
<summary>提示 1：ping 不通，计数器里发送在涨、对端接收不涨</summary>

`napi_schedule()` 的是谁的 NAPI？对端 `napi_enable()` 过吗？

</details>

<details>
<summary>提示 2：传大文件中途卡住</summary>

看 `ip -s link`。队列停了之后谁叫醒它？`poll` 用满预算返回时有没有错误地调用了 `napi_complete_done()`，或者没用满时忘了调用？

</details>

<details>
<summary>提示 3：rmmod 时 Oops，或 unregister 一直等待</summary>

两个设备互相引用。先释放一个，另一个的 `ndo_stop` 还在访问它。看看模板里 `pairnet_exit()` 为什么一次注销两个。

</details>

## 想一想

写进 `docs/notes/`：

1. 删掉停队列后的那次重新检查，什么样的执行顺序会让队列永远停着？单核上可能发生吗（提示：`CONFIG_PREEMPT`，以及发送函数和 `poll` 各在什么上下文运行）？
2. 读 `drivers/net/veth.c`：它没有自己的环时，帧怎样到达对端？对端指针为什么用 RCU，而本实验可以用普通指针？开启 NAPI 后它怎样停和叫醒队列？
3. 读 `fec_main.c` 的发送和轮询路径：它的环里放的是什么，谁是消费者？发送完成的 skb 在哪里释放？环快满时停队列的阈值为什么不是“完全满”？和你的 `pairnet` 逐项对照。
