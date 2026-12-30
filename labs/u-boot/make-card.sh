#!/usr/bin/env bash
# Make a 64 MiB microSD card image: an MBR, U-Boot at 1 KiB and a FAT partition
# at 4 MiB with the given files. The space from 3 MiB is for the environment.
set -euo pipefail

if (($# < 2)); then
    echo "usage: $0 <output> <u-boot.imx> [file or directory]..." >&2
    exit 1
fi
card=$1 uboot=$2
shift 2

size=$(stat -L -c %s "$uboot")
if ((size > 3 * 1024 * 1024 - 1024)); then
    echo "error: $uboot reaches the environment at 3 MiB" >&2
    exit 1
fi
rm -f "$card"
truncate -s 64M "$card"
echo 'start=4MiB, type=c, bootable' | sfdisk --quiet "$card"
export MTOOLS_SKIP_CHECK=1
mformat -i "$card@@4M" -F -v BOOT -T $((60 * 2048)) ::
if (($# > 0)); then
    mcopy -s -i "$card@@4M" "$@" ::
fi
dd if="$uboot" of="$card" bs=1k seek=1 conv=notrunc status=none
