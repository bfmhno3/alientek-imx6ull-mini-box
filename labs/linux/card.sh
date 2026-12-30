#!/usr/bin/env bash
# Make a card image for the board from a built lab and your own U-Boot:
# <variant>/build/card.img. Run it with: just linux card <lab>
set -euo pipefail

if (($# != 3)); then
    echo "usage: $0 <lab> <variant> <u-boot variant>" >&2
    exit 1
fi
here=$(cd "$(dirname "$0")" && pwd)
build=$here/$1/$2/build
uboot=$here/../u-boot/06-boot-methods/$3/build/u-boot.imx

if [[ ! -f $uboot ]]; then
    echo "error: no U-Boot yet, run: just u-boot build 06-boot-methods $3" >&2
    exit 1
fi
if [[ ! -d $build/files ]]; then
    echo "error: $1 does not boot from a card" >&2
    exit 1
fi
"$here/write-card.sh" "$1" "$2" "$build/card.img" "$uboot"
echo "$build/card.img"
