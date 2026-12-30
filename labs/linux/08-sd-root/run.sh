#!/usr/bin/env bash
# Power on QEMU with the lab's card. What the guest writes stays in the image
# until the next build.
set -euo pipefail

build=$1
shift
here=$(cd "$(dirname "$0")" && pwd)
exec qemu-system-arm -M mcimx6ul-evk -m 512M -display none -serial mon:stdio \
    -kernel "$here/../firmware/solution/build/qemu/bootrom.elf" \
    -drive "file=$build/qemu-card.img,if=sd,format=raw" -nic user -nic user "$@"
