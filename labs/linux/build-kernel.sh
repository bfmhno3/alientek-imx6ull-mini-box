#!/usr/bin/env bash
# Build the kernel that the labs share: the zImage, vmlinux and the EVK device
# tree, in src/build-linux. Run it with: just linux kernel
set -euo pipefail

version=6.18.71

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
tree=$repo/src/linux-$version
out=$repo/src/build-linux-$version
fragment=$repo/bsp/linux/configs/kernel.config

"$here/fetch-source.sh"
stamp=$({
    echo "$version"
    cat "$fragment" "$here/build-kernel.sh"
} | sha256sum)
ln -sfn "${out##*/}" "$repo/src/build-linux"
if [[ -f $out/arch/arm/boot/zImage && -f $out/.stamp && $(<"$out/.stamp") == "$stamp" ]]; then
    exit 0
fi
rm -f "$out/.stamp"

kmake() {
    make -C "$tree" O="$out" ARCH=arm CROSS_COMPILE=arm-none-eabi- -j"$(nproc)" "$@"
}

kmake imx_v6_v7_defconfig
# merge_config.sh leaves temporary files in the current directory.
(cd "$out" && "$tree/scripts/kconfig/merge_config.sh" -m -O "$out" "$out/.config" "$fragment")
kmake olddefconfig
kmake zImage nxp/imx/imx6ul-14x14-evk.dtb
echo "$stamp" >"$out/.stamp"
