# alientek-imx6ull-mini-box

在正点原子 i.MX6ULL Mini V2.2 开发板上，从裸机一路学到 Nix：裸机 → U-Boot → Linux 内核 → 驱动 → Buildroot → Yocto → Liminix。

U-Boot 和内核都用上游主线，不用 NXP 的旧 vendor 树。每个实验都有导读、骨架代码、自动检查和参考答案，多数实验没有板子也能先在 QEMU 里验证。

- 学什么、按什么顺序学：[`docs/roadmap.md`](docs/roadmap.md)
- 板子的引脚、启动拨码和外设：[`docs/imx6ull-mini-v2.2-baseboard-schematic.md`](docs/imx6ull-mini-v2.2-baseboard-schematic.md)
- 芯片手册等参考资料：[`docs/references.md`](docs/references.md)
- AI 助手和贡献者的约定：[`AGENTS.md`](AGENTS.md)

## 开始

需要启用了 flakes 的 Nix，其余工具都由 `flake.nix` 提供。

```sh
direnv allow                    # 或者 nix develop
just setup                      # 安装 git hooks，每次克隆后做一次
just                            # 列出所有命令
just check                      # 跑一遍不需要板子的检查
just refs                       # 下载芯片手册等参考资料（约 60 MB）
just vscode                     # 给 VS Code 装扩展
```

本地的 git 钩子只做格式、拼写和 lint 检查。完整的 `just check` 由 GitHub Actions 在每次 push 到 `main` 和 PR 时按阶段并行运行。

`just vscode` 把 `.vscode/extensions.json` 里的扩展装进和仓库目录同名的 profile。profile 需要先存在，用 `code --profile alientek-imx6ull-mini-box .` 打开一次即可创建；装到别的 profile 用 `just vscode <名字>`。

C 代码的补全和诊断由 clangd 提供。裸机实验用 `compile_flags.txt`，开箱即用；U-Boot 的 `.c` 文件要知道它们怎么编译。构建过任意 U-Boot 实验后运行一次 `just u-boot ide`（新增了 `.c` 文件或清掉了构建目录后重跑），它在仓库根目录生成 `compile_commands.json`。驱动代码同理：构建过驱动实验后运行 `just drivers ide`，两者写进同一个文件，互不覆盖。

做第一个实验：

```sh
just baremetal start 01-led     # 把骨架复制到 01-led/work
just baremetal check 01-led     # 编译并在 QEMU 里检查你的实现
```

导读在 [`labs/baremetal/01-led/README.md`](labs/baremetal/01-led/README.md)。裸机阶段做完后，U-Boot 阶段从 [`labs/u-boot/01-run-evk/README.md`](labs/u-boot/01-run-evk/README.md) 开始。内核阶段从 [`labs/linux/01-kbuild/README.md`](labs/linux/01-kbuild/README.md) 开始。驱动阶段从 [`labs/drivers/01-char-dev/README.md`](labs/drivers/01-char-dev/README.md) 开始。调试与追踪阶段的实验在 `labs/debug/`，用 `just debug <命令>`。

## 目录

| 目录 | 内容 |
| --- | --- |
| `labs/<阶段>/<编号>-<名字>/` | 实验：`README.md` 导读、`skeleton/` 骨架、`solution/` 参考答案、`work/` 你自己的实现（不提交）、`check.sh` 检查；`labs/baremetal/lib/` 放后续裸机实验共用的参考实现 |
| `bsp/` | 跨实验积累的板级成果：设备树、defconfig、补丁、根文件系统文件、Buildroot 外部树、Yocto layer（阶段 2 起出现）。`bsp/u-boot/` 和 `bsp/linux/` 也是对应实验的参考答案 |
| `board/` | 和真板子打交道：串口、USB 下载、写卡、JTAG |
| `docs/` | 路线图、硬件资料、学习笔记 |
| `src/` | 下载的上游源码和内核、BusyBox 的构建目录，不进 git |

## 许可

默认 MIT。源自 Linux 或 U-Boot 的文件用文件头 SPDX 标注的 GPL-2.0 许可。`docs/vendor/` 里的资料归原厂所有。
