#!/usr/bin/env bash
# write-card.sh <lab> <variant> <output> <u-boot.imx>: a card image with the
# files of a built lab, laid out as its card/ directory says.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
build=$here/$1/$2/build

# lookup <path>: the variant's file, or else the one in bsp/linux
lookup() {
    local file=$here/$1/$2/$3
    [[ -f $file ]] || file=$here/../../bsp/linux/$3
    echo "$file"
}
"$here/make-card.sh" "$3" "$4" "$(lookup "$1" "$2" card/partitions.sfdisk)" \
    "$(lookup "$1" "$2" card/make-ext4.sh)" "$build/files" "$build/rootfs"
