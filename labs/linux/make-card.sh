#!/usr/bin/env bash
# Make a 256 MiB card image: the partitions of the given sfdisk script, U-Boot at
# 1 KiB, a FAT file system with the given files in the first partition and, if
# there is a second one, an ext4 file system with the root directory in it.
set -euo pipefail

if (($# != 6)); then
    echo "usage: $0 <output> <u-boot.imx> <partitions.sfdisk> <make-ext4.sh> <boot dir> <root dir>" >&2
    exit 1
fi
card=$1 uboot=$2 table=$3 make_ext4=$4 boot=$5 root=$6

size=$(stat -L -c %s "$uboot")
if ((size > 3 * 1024 * 1024 - 1024)); then
    echo "error: $uboot reaches the environment at 3 MiB" >&2
    exit 1
fi
rm -f "$card"
truncate -s 256M "$card"
sfdisk --quiet "$card" <"$table"

# The start and size of each partition, in sectors
starts=() sizes=()
while read -r start sectors; do
    starts+=("$start")
    sizes+=("$sectors")
done < <(sfdisk -d "$card" | sed -nE 's/.*start= *([0-9]+), size= *([0-9]+).*/\1 \2/p')
for start in "${starts[@]}"; do
    if ((start < 8192)); then
        echo "error: a partition starts below 4 MiB, where U-Boot and its environment are" >&2
        exit 1
    fi
done

export MTOOLS_SKIP_CHECK=1
fat=$card@@$((starts[0] * 512))
mformat -i "$fat" -F -v BOOT -T "${sizes[0]}" ::
mcopy -s -i "$fat" "$boot"/* ::
if ((${#starts[@]} > 1)); then
    ext4=$card.ext4
    rm -f "$ext4"
    "$make_ext4" "$root" "$ext4" $((sizes[1] / 2))
    dd if="$ext4" of="$card" bs=1M seek=$((starts[1] * 512)) oflag=seek_bytes \
        conv=notrunc,sparse status=none
    rm "$ext4"
fi
dd if="$uboot" of="$card" bs=1k seek=1 conv=notrunc status=none
