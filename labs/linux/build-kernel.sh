#!/usr/bin/env bash
# Build the kernel that the labs share: the zImage, vmlinux and the EVK device
# tree, in src/build-linux. Run it with: just linux kernel
#
# With a flavour, build a kernel of its own instead, in src/build-linux-<flavour>:
# the modules of the defconfig off and Module.symvers for building modules
# against it. `drivers` has debugging options on, for the driver labs (run: just
# drivers kernel). The debug labs use `trace`, with the tracers and kgdb, and
# `sanitize`, which adds the memory checkers to `drivers`.
set -euo pipefail

version=6.18.71

if (($# > 1)) || [[ ${1:-} != @(|drivers|trace|sanitize) ]]; then
    echo "usage: $0 [drivers|trace|sanitize]" >&2
    exit 1
fi
flavour=${1:-}

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
tree=$repo/src/linux-$version
out=$repo/src/build-linux-$version${flavour:+-$flavour}
configs=$repo/bsp/linux/configs
fragments=("$configs/kernel.config")
targets=(zImage nxp/imx/imx6ul-14x14-evk.dtb)
case $flavour in
drivers) fragments+=("$configs/drivers.config") targets+=(modules) ;;
trace) fragments+=("$configs/trace.config") targets+=(modules scripts_gdb) ;;
sanitize) fragments+=("$configs/drivers.config" "$configs/sanitize.config") targets+=(modules) ;;
esac

"$here/fetch-source.sh"
stamp=$({
    echo "$version"
    cat "${fragments[@]}" "$here/build-kernel.sh"
} | sha256sum)
ln -sfn "${out##*/}" "$repo/src/build-linux${flavour:+-$flavour}"
if [[ -f $out/arch/arm/boot/zImage && -f $out/.stamp && $(<"$out/.stamp") == "$stamp" ]]; then
    exit 0
fi
rm -f "$out/.stamp"

kmake() {
    make -C "$tree" O="$out" ARCH=arm CROSS_COMPILE=arm-none-eabi- -j"$(nproc)" "$@"
}

kmake imx_v6_v7_defconfig
# merge_config.sh leaves temporary files in the current directory.
(cd "$out" && "$tree/scripts/kconfig/merge_config.sh" -m -O "$out" "$out/.config" "${fragments[@]}")
kmake olddefconfig
if [[ -n $flavour ]]; then
    kmake mod2noconfig
    # A missing dependency makes Kconfig drop a line without a word.
    lost=0
    while IFS= read -r line; do
        if [[ $line =~ ^(CONFIG_[A-Za-z0-9_]+)= ]]; then
            grep -qxF -- "$line" "$out/.config" && continue
        elif [[ $line =~ ^#\ (CONFIG_[A-Za-z0-9_]+)\ is\ not\ set$ ]]; then
            grep -q "^${BASH_REMATCH[1]}=" "$out/.config" || continue
        else
            continue
        fi
        echo "error: ${BASH_REMATCH[1]} did not survive in $out/.config" >&2
        lost=1
    done < <(cat "${fragments[@]}")
    ((! lost)) || exit 1
fi
kmake "${targets[@]}"
echo "$stamp" >"$out/.stamp"
