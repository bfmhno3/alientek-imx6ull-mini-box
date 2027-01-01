# AGENTS.md

## Project overview

A guided course in embedded Linux on the ALIENTEK i.MX6ULL Mini V2.2 board: bare metal, U-Boot, the Linux kernel, drivers, Buildroot, Yocto and Nix. The SoC is a single Cortex-A7 (ARMv7-A, 32-bit). The core board is expected to carry 512 MB DDR3L and 8 GB eMMC.

The owner is here to learn. The goal is their understanding, not the fastest route to working code.

- `docs/roadmap.md`: stages, order, version baselines and exit criteria. Read it before planning work.
- `docs/imx6ull-mini-v2.2-baseboard-schematic.md`: baseboard summary (Chinese) and the source of truth for pins, boot switches and connectors. Check it against the schematic in `docs/vendor/` when in doubt.
- `docs/references.md`: index of manuals and data sheets. `just refs` downloads them into `docs/vendor/downloads/`, which git ignores; do not commit them. Add new ones to `docs/references.tsv`.
- `docs/imx6ull-core-v2.0-schematic.md`: core board summary (Chinese): SoC part, DDR3L, eMMC, power, reset and boot straps.
- `docs/imx6ull-alpha-v2.4-baseboard-schematic.md`: a different board, kept for comparison only. Never take pins from it.
- `labs/<stage>/<nn>-<name>/`: one lab each.
- `bsp/`: board support that accumulates across labs, such as device trees, defconfigs and patches. It appears in stage 2.
- `board/`: recipes that touch the real board.
- `src/`: upstream source trees. Git ignores it. Keep our changes as patches in `bsp/`, not as edits there.

Create a directory when it gets its first real file, not before.

## Setup

- Every tool comes from `flake.nix`. Run `direnv allow` once, or prefix commands with `nix develop -c`.
- Do not install tools globally. Add them to the dev shell.
- Nix ignores untracked files: `git add` new files that the flake reads.
- Run `just setup` once per clone to install the git hooks.

## Commands

Recipes live in `just` modules. A stage gets its own `labs/<stage>/mod.just`, registered with `mod` in the root `justfile`.

- `just`: list every recipe.
- `just check`: all checks that need no board. Run it before finishing any change.
- CI (`.github/workflows/ci.yml`) runs the parts of `just check` as separate jobs on every push to `main` and on pull requests. A new stage in `check` needs a matrix entry there, and `trees` if its kernel build trees should be cached. The git hooks run only `fmt-check`, `typos` and `lint`.
- `just fmt`, `just lint`, `just typos`: individual steps.
- `just refs`: download the reference documents.
- `just vscode [profile]`: install the recommended VS Code extensions.
- `just baremetal start <lab>`: copy the skeleton to `work/`.
- `just baremetal check <lab> [work|skeleton|solution]`: build and test one variant in QEMU.
- `just baremetal kernel`: download and build the mainline kernel for `08-boot-linux` into `src/`; takes several minutes.
- `just u-boot check <lab> [work|skeleton|solution]`: build and test one U-Boot lab variant in QEMU.
- `just u-boot card <lab> [variant]`: make `build/card.img` for the board. `run` boots a lab in QEMU, `gdb` attaches to it.
- `just linux check <lab> [work|skeleton|solution]`: build and test one kernel lab variant in QEMU. The first run builds the shared kernel.
- `just linux card <lab> [variant] [u-boot variant]`: make `build/card.img` for the board, with the U-Boot built in `06-boot-methods`. `run` boots a lab in QEMU, `gdb` attaches to it, `menuconfig` edits the configuration of `09-trim-config`.
- `just drivers check <lab> [work|skeleton|solution]`: build and test one driver lab variant in QEMU. The first run builds the driver kernel. `run` boots a lab, `pin` sets an input pin of the running guest, `gdb` attaches, `ide` writes `compile_commands.json`.
- `just debug check <lab> [work|skeleton|solution]`: build and test one debug lab variant in QEMU. The first run builds the kernel the lab names. `kernel` builds only that, `run` boots a lab, `gdb` attaches to it, `ide` writes `compile_commands.json`.
- `just board console`, `usb-boot`, `sd-write`, `sd-write-disk`, `tftp`, `jtag`: these need the board. Run them only when the user asks.

## Labs

Each lab directory contains:

- `README.md`: the guide, in Chinese. Sections, in order: 目标, 动手前先想, 背景, 步骤, 检查, 上板, 提示, 想一想.
- `skeleton/`: code that builds but fails the check. Mark each gap with `TODO(lab)`.
- `solution/`: the reference answer.
- `work/`: the owner's own attempt, created by `start`. Git ignores it.
- `check.sh`: takes a build directory and prints one `ok:` or `FAIL:` line per requirement.

`labs/baremetal/lib/` holds the reference code that later labs share. A lab's build takes a file from the lab directory first and from `lib/` otherwise. When a lab introduces a module, its reference answer lives in `lib/` and is not repeated in `solution/`. Treat `lib/` like `solution/`: show it only when the owner asks for the answer.

In `labs/u-boot/`:

- `<lab>/configs` lists the defconfig and configuration fragments on one line.
- Only the `u-boot/` directory of a variant is laid over the U-Boot source, with the same paths. A file there wins over the one in `bsp/u-boot/files/`.
- `bsp/u-boot/` plays the role of `lib/`: it holds the reference answers, which are not repeated in `solution/`, and is shown only when the owner asks for the answer. A lab without `solution/` has its whole answer there.

In `labs/linux/`:

- `<lab>/parts` names on one line what `build.sh` builds, in order; a lab without it has nothing to build.
- A file of a variant wins over the one at the same path in `bsp/linux/`, such as `dts/`, `configs/`, `initramfs/`, `rootfs/`, `card/` and `bootargs-nfs`. Only `01-kbuild`, `04-boot-trace` and `10-vendor-dts` keep their answers outside `bsp/`.
- `bsp/linux/` plays the role of `lib/`, like `bsp/u-boot/`.
- `firmware/` is the U-Boot that boots card images in QEMU. It is not a lab.

In `labs/drivers/`:

- `<lab>/parts` works as in `labs/linux/`; the build reuses `labs/linux/build.sh`.
- A variant holds `driver/` (external modules) and, when the board changes, `dts/lab.dts`. Reference answers are in `solution/`, not in `bsp/`. `programs/` and `support/` are given code; `qemu-args` adds QEMU devices.
- The labs use their own kernel flavour (`src/build-linux-drivers`): the shared configuration plus `bsp/linux/configs/drivers.config`, with debugging options and without the drivers the labs replace.
- `check-lib.sh` also runs `checkpatch.pl`, sparse, load and unload rounds with kmemleak, and looks for kernel complaints.

In `labs/debug/`:

- `<lab>/parts` and the variants work as in `labs/drivers/`. `scripts/` holds shell scripts that run in the guest (a variant's file wins over the lab's), `bpf/` eBPF programs with their loaders.
- `<lab>/kernel` names the kernel: `trace`, `sanitize` or `kcsan` (built from `08-kcsan/kcsan.config` by `build-x86.sh`, needs an x86-64 host). A variant's `kernel` file wins, so `echo sanitize >work/kernel` switches.
- The `*-hunt-*` labs are exercises in finding a bug: the skeleton is a whole driver with a planted bug and has no `TODO(lab)`; its `analysis.md` is for the owner to fill in. Do not name the bug, its class or the faulty line unless the owner asks for the answer, and keep it out of guides, check output, comments and commit messages.

Rules for assistants:

- Never write or edit files in `work/`, and do not run its checks as a gate for your own changes.
- When the owner is stuck, ask what they observed, then give the smallest useful hint. Show code from `solution/` only when they ask for the answer.
- When reviewing `work/`, explain the reason behind each finding and point to the manual section or kernel source.
- Prepare one lab at a time unless the owner asks for a whole stage. Do not generate later labs unasked.
- A lab is ready when the solution passes its check, the skeleton builds and fails it, and the guide says what the check cannot detect.
- Do not present guesses about hardware as fact. Cite the reference manual, the schematic or upstream source, or say that it needs checking on the board.

## Hardware facts

- UART1 is the console: 115200 8N1 on the `USB_TTL` connector.
- LED: GPIO1_IO03, active low. KEY0: GPIO1_IO18, active low. Buzzer: GPIO5_IO01, active low.
- Ethernet is an SR8201F on ENET2, PHY address 1, reset on GPIO5_IO08. The NXP EVK uses a different PHY.
- The boot ROM uses on-chip RAM below `0x00907000` and from `0x00918000` up. Only the 68 KB in between is free at boot.
- On SD and eMMC the boot image starts at offset 1 KiB.
- QEMU has no i.MX6ULL. `mcimx6ul-evk` is close enough for the CPU, UART, GPIO and timers, but it does not model the pad multiplexer, DDR setup or the boot ROM. Our patches add an ADC, the two FlexCAN controllers (without RTR frames), an SPI EEPROM on ECSPI3 and a `gt911` touch controller; PWM, SDMA and the CSI are not modelled. The `u-boot` shell has a patched QEMU that runs mainline U-Boot with this board's device tree; it hangs when U-Boot reads 1 MiB from a card at once. U-Boot reads of up to 512 KiB work, and Linux is not affected.

## Safety

- Never burn eFuses: no `fuse prog` in U-Boot and no writes to OCOTP. It is irreversible.
- Do not write to eMMC until the factory image is backed up, and never without asking first.
- Prefer booting over USB or from microSD. Both leave the factory system intact.
- `just board sd-write` destroys the target disk. Never bypass its checks or run `dd` on a disk directly.

## Code style

- `just fmt` decides formatting. C and assembly follow Linux kernel style.
- Code, comments, commits and this file are in English. Guides, notes, `README.md` and the roadmap are in Chinese.
- Use mainline Linux and U-Boot APIs only. NXP vendor code is for comparison, never a base.
- Kernel code must pass `scripts/checkpatch.pl`.
- Files derived from Linux or U-Boot carry an SPDX line with their original license.
- Assign cross-compiler prefixes with `:=` in Makefiles. With `?=`, a stale `CROSS_COMPILE` in the environment silently selects another toolchain.

## Testing

- Cover every lab with an automated check where QEMU or the host can observe the behavior.
- Say explicitly when a change was not tested on the board.

## Upstream projects

- Linux: follow `Documentation/process/coding-assistants.rst`. Never add `Signed-off-by` and never send patches; the owner does both.
- Liminix does not accept LLM-assisted work. Do not write, review or modify Liminix code or device definitions, here or upstream. The owner does that part alone.

## Commits and releases

- Make atomic commits: each commit holds exactly one logical change. Every commit must pass `just check`.
- Follow Conventional Commits: `type(scope): description`, in English, for example `feat(baremetal): add UART lab`. Use the stage or directory as the scope.
- Mark breaking changes with `!` or a `BREAKING CHANGE:` footer.
- Versions follow SemVer. `just release` runs the checks, bumps the version, writes `CHANGELOG.md`, commits and tags. Never edit `CHANGELOG.md` by hand. Release at the end of each stage; v1.0.0 is the first Buildroot image that boots.
- Do not commit, release or push unless the user asks.
