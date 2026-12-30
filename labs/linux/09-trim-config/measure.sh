#!/usr/bin/env bash
# Print one row for your table: the size of zImage, the memory that vmlinux takes
# and when the kernel starts /sbin/init in QEMU.
set -euo pipefail

if (($# != 1)); then
    echo "usage: $0 <build directory>" >&2
    exit 1
fi
build=$1
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
zimage=$build/out/arch/arm/boot/zImage

cp --sparse=always "$build/qemu-card.img" "$tmp/card"
start_linux 'console=ttymxc0,115200 root=/dev/mmcblk0p2 rootwait rw panic=-1' \
    -nic none -drive "file=$tmp/card,if=sd,format=raw"
wait_for 'Run /sbin/init' "$serial" 30
init=$(sed -nE 's/^\[ *([0-9.]+)\] Run \/sbin\/init.*/\1/p' "$serial")
stop_qemu

echo "| zImage (bytes) | vmlinux text+data+bss (bytes) | /sbin/init at (s) |"
echo "| --- | --- | --- |"
echo "| $(stat -c %s "$zimage") | $(arm-none-eabi-size "$build/out/vmlinux" | awk 'NR == 2 { print $4 }') | $init |"
