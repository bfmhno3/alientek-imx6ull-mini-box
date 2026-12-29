#!/usr/bin/env bash
# Download mainline Linux into src/ and build the zImage and device trees that
# 08-boot-linux uses. Run it with: just baremetal kernel
set -euo pipefail

version=6.18.71
sha256=d11c81147c62c5e79497a5b21c53e157cc76ffca768b677f52d8433664896536

lab=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$lab/../../.." && pwd)/src
tree=$src/linux-$version
out=$src/build-linux-$version
tarball=$src/linux-$version.tar.xz

mkdir -p "$src"
if [[ ! -d $tree ]]; then
    if ! sha256sum --status --check <<<"$sha256  $tarball" 2>/dev/null; then
        curl -fL -o "$tarball" \
            "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-$version.tar.xz"
        sha256sum --check <<<"$sha256  $tarball"
    fi
    # Extract aside, so that an interrupted run is not taken for a full tree.
    rm -rf "$src/extract"
    mkdir "$src/extract"
    tar -xf "$tarball" -C "$src/extract"
    mv "$src/extract/linux-$version" "$tree"
    rmdir "$src/extract"
fi

kmake() {
    make -C "$tree" O="$out" ARCH=arm CROSS_COMPILE=arm-none-eabi- -j"$(nproc)" "$@"
}

if [[ ! -f $out/.config ]]; then
    kmake imx_v6_v7_defconfig
    # A bare-metal compiler has no plugin headers.
    "$tree/scripts/config" --file "$out/.config" --disable GCC_PLUGINS
    kmake olddefconfig
fi
kmake zImage nxp/imx/imx6ul-14x14-evk.dtb
ln -sfn "${out##*/}" "$src/build-linux"

# Our own device tree, preprocessed the way the kernel does it.
arm-none-eabi-gcc -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
    -I "$tree/scripts/dtc/include-prefixes" -I "$tree/arch/arm/boot/dts/nxp/imx" \
    -o "$out/imx6ull-mini-min.dts.pre" "$lab/imx6ull-mini-min.dts"
"$out/scripts/dtc/dtc" -I dts -O dtb -o "$out/imx6ull-mini-min.dtb" \
    "$out/imx6ull-mini-min.dts.pre"
