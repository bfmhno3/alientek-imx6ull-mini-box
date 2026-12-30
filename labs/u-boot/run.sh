#!/usr/bin/env bash
# Boot a lab's U-Boot in QEMU with the console on this terminal. The network is
# QEMU's own: the host is 10.0.2.2 and serves <build>/files over TFTP.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
build=$1
shift
mkdir -p "$build/files"
# QEMU hangs when U-Boot reads 1 MiB from a card at once, so the card is empty
# and a real kernel has to come over TFTP.
"$here/make-card.sh" "$build/qemu/card.img" "$build/u-boot.imx"
exec qemu-system-arm -M mcimx6ul-evk -m 512M -display none -serial mon:stdio \
    -kernel "$build/qemu/bootrom.elf" -drive "file=$build/qemu/card.img,if=sd,format=raw" \
    -nic user -nic "user,tftp=$build/files" "$@"
