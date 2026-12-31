#!/usr/bin/env bash
# Build the x86-64 kernel with KCSAN, in src/build-linux-kcsan, and then the
# modules and the initramfs of one variant of a lab. With `kernel`, stop after
# the kernel.
set -euo pipefail

version=6.18.71

if (($# < 2 || $# > 3)) || [[ ${3:-} != @(|kernel) ]]; then
    echo "usage: $0 <lab> <variant> [kernel]" >&2
    exit 1
fi
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
variant=$here/$1/$2
build=$variant/build
tree=$repo/src/linux-$version
out=$repo/src/build-linux-$version-kcsan
fragment=$here/08-kcsan/kcsan.config

if [[ $(uname -m) != x86_64 ]]; then
    echo "error: 08-kcsan needs an x86-64 host" >&2
    exit 1
fi

# The host's compiler builds this kernel; Nix's hardening flags must stay out.
kmake() {
    NIX_HARDENING_ENABLE='' make -C "$tree" O="$out" -j"$(nproc)" "$@"
}

"$here/../linux/fetch-source.sh"
stamp=$({
    echo "$version"
    cat "$fragment" "$here/build-x86.sh" "$here/../linux/check-config.sh"
    gcc --version
} | sha256sum)
ln -sfn "${out##*/}" "$repo/src/build-linux-kcsan"
if [[ ! -f $out/arch/x86/boot/bzImage || ! -f $out/.stamp || $(<"$out/.stamp") != "$stamp" ]]; then
    rm -f "$out/.stamp"
    kmake x86_64_defconfig
    # merge_config.sh leaves temporary files in the current directory.
    (cd "$out" && "$tree/scripts/kconfig/merge_config.sh" -m -O "$out" "$out/.config" "$fragment")
    kmake olddefconfig
    "$here/../linux/check-config.sh" "$out/.config" "$fragment"
    kmake bzImage modules
    echo "$stamp" >"$out/.stamp"
fi
[[ ${3:-} != kernel ]] || exit 0

if [[ ! -d $variant && $2 != solution ]]; then
    echo "error: no $1/$2, run: just debug start $1" >&2
    exit 1
fi
rm -rf "$build"
mkdir -p "$build/driver" "$build/modules" "$build/initramfs"
kmake M="$variant/driver" MO="$build/driver" W=1 modules >"$build/build.log" 2>&1 || {
    cat "$build/build.log" >&2
    exit 1
}
grep 'warning:' "$build/build.log" >&2 || true
for module in "$build"/driver/*.ko; do
    strip -g -o "$build/modules/${module##*/}" "$module"
done

# The same initramfs as the ARM labs, with a BusyBox for x86.
stage=$build/initramfs
cp "$repo/bsp/linux/initramfs/init" "$repo/bsp/linux/initramfs/list" "$stage/"
cp "${X86_BUSYBOX:?run this in: nix develop .#kernel}" "$stage/busybox"
{
    echo "dir /modules 755 0 0"
    for module in "$build"/modules/*.ko; do
        echo "file /modules/${module##*/} $module 644 0 0"
    done
} >>"$stage/list"
(cd "$stage" && "$out/usr/gen_init_cpio" list) | gzip -9 -n >"$build/initramfs.cpio.gz"
