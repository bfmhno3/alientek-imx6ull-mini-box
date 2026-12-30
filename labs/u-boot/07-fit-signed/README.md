# 07-fit-signed：签名校验

## 目标

把内核和设备树打成一个签名过的 FIT 镜像，U-Boot 只启动签名正确的。做完后你应该能说清：这条信任链从哪里开始，到哪里为止。

- 硬件：开发板、microSD 卡。没有板子也能完成 QEMU 部分。
- 资料：U-Boot 的 [`doc/usage/fit`](https://docs.u-boot.org/en/v2026.10/usage/fit/index.html)，重点是 `signature.rst` 和 `verified-boot.rst`。

**不要烧任何熔丝。本实验不写 eMMC。**

## 动手前先想

1. 公钥放在哪里才可信？
2. 只给内核签名够不够？

## 背景

FIT 是用设备树格式写的容器。对**配置**签名，会覆盖它引用的 `kernel` 和 `fdt` 的哈希，攻击者就不能把旧内核和新设备树拼在一起。

公钥由 `fdt_add_pubkey` 放进 U-Boot 自己的设备树；`-r conf` 让它成为 `required = "conf"`，即“配置必须通过这个公钥的验证”。没有这一项，未签名的镜像照样能启动。

信任链到 U-Boot 为止：没有熔丝里的 HAB 公钥哈希，能换 SD 卡的人就能换掉 U-Boot。**本课程不烧熔丝**，它不可逆。

## 步骤

```sh
just u-boot start 07-fit-signed
```

1. `image.its`：给每个镜像加哈希，给配置加签名。
2. `sign.sh`：把公钥放进 U-Boot 设备树，用私钥签名。
3. 配置片段：开启签名校验，并关掉绕过它的路：`bootz`、标准启动 `BOOTSTD`、旧镜像格式、卡上的环境变量。注意 `BOOTSTD` 会把 `CMD_BOOTZ` 选回来。

密钥在第一次构建时生成到 `work/build/keys/`，不入库；`just u-boot clean` 会删掉它。签名后 `post-build.sh` 用带公钥的设备树重新链接 U-Boot。

## 检查

```sh
just u-boot check 07-fit-signed
```

检查脚本看不出这些：

- 私钥保管得好不好。
- 命令行本身就是旁路（`go`、`mw`），所以量产要连命令行一起锁住。

## 上板

参考答案只在 QEMU 里验证过。**写卡会清空整张卡。**

1. ```sh
   just u-boot card 07-fit-signed       # 用真内核重新签名
   just board sd-write-disk labs/u-boot/07-fit-signed/work/build/card.img /dev/sdX
   ```

2. 启动一次，看到内核打印。
3. 把卡插回电脑，挂载 FAT 分区，改掉 `image.fit` 里的一个字节：

   ```sh
   printf X | dd of=<挂载点>/image.fit bs=1 seek=100000 conv=notrunc
   ```

   卸载后再启动，应该被拒绝。

## 提示

<details>
<summary>提示 1：`sha256,rsa2048:dev` 后面的 `+` 和 `-`</summary>

`+` 表示这项验证通过，`-` 表示失败或找不到公钥。

</details>

<details>
<summary>提示 2：签名了，U-Boot 却不验</summary>

U-Boot 设备树里没有 `/signature` 节点。用 `fdtdump work/build/fit/u-boot.dtb` 看一眼。

</details>

## 想一想

写进 `docs/notes/`：

1. 哈希和签名各防什么？
2. 一个签名正确但有漏洞的旧内核能启动。怎么防这种降级攻击？
3. 阶段 8 的 RAUC 签名升级和这里是什么关系？
