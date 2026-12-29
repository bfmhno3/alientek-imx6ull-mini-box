#!/usr/bin/env bash
# Put the loader, a device tree and a zImage into one file that is written to a
# card at offset 1 KiB, as `just board sd-write` does. The offsets match
# BOOT_DTB_SECTOR and BOOT_ZIMAGE_SECTOR in lib/boot.h.
set -euo pipefail

if (($# != 4)); then
    echo "usage: $0 <loader.imx> <dtb> <zImage> <output>" >&2
    exit 1
fi
loader=$1 dtb=$2 zimage=$3 image=$4

# Positions in the file: card offsets minus 1 KiB
dtb_at=$((1024 * 1024 - 1024))
zimage_at=$((2 * 1024 * 1024 - 1024))

# fits <file> <bytes>
fits() {
    local size
    size=$(stat -c %s "$1")
    if ((size > $2)); then
        echo "error: $1 is $size bytes, only $2 fit" >&2
        exit 1
    fi
}
fits "$loader" "$dtb_at"
fits "$dtb" $((zimage_at - dtb_at))

cp "$loader" "$image"
truncate -s "$dtb_at" "$image"
cat "$dtb" >>"$image"
truncate -s "$zimage_at" "$image"
cat "$zimage" >>"$image"
