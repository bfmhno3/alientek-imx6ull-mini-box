#!/usr/bin/env bash
# Open menuconfig on the configuration of a built lab, then write the minimal
# defconfig back to the variant's configs/.
set -euo pipefail

if (($# != 2)); then
    echo "usage: $0 <lab> <variant>" >&2
    exit 1
fi
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
out=$here/$1/$2/build/out
config=$here/$1/$2/configs/imx6ull_alientek_mini_defconfig

if [[ ! -f $config ]]; then
    echo "error: no $1/$2/configs, run: just linux start $1" >&2
    exit 1
fi
kmake() {
    make -C "$repo/src/linux-6.18.71" O="$out" ARCH=arm CROSS_COMPILE=arm-none-eabi- "$@"
}
kmake menuconfig
kmake savedefconfig
cp "$out/defconfig" "$config"
