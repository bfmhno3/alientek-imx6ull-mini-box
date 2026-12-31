#!/usr/bin/env bash
# Build a static libbpf for the board from the kernel tree, with its headers and
# the kernel's headers for userspace, and print the output directory.
# labs/linux/build.sh calls it for the part `bpf`.
set -euo pipefail

: "${USER_CROSS_COMPILE:?run this in: nix develop .#kernel}" "${USER_LIBELF_CFLAGS:?}"
version=6.18.71
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../.." && pwd)/src
tree=$src/linux-$version
out=$src/build-libbpf-$version

"$here/../linux/fetch-source.sh" >&2
hash=$({
    cat "$here/build-libbpf.sh"
    echo "$version $USER_CROSS_COMPILE $USER_LIBELF_CFLAGS"
} | sha256sum)
if [[ -f $out/.stamp && $(<"$out/.stamp") == "$hash" ]]; then
    echo "$out"
    exit 0
fi
rm -rf "$out"
mkdir -p "$out/obj"

# The shell's CC and LD are the host's, and they would win over CROSS_COMPILE.
bmake() {
    NIX_HARDENING_ENABLE='' make -C "$tree/tools/lib/bpf" -j"$(nproc)" ARCH=arm \
        CROSS_COMPILE="$USER_CROSS_COMPILE" CC="${USER_CROSS_COMPILE}gcc" \
        LD="${USER_CROSS_COMPILE}ld" AR="${USER_CROSS_COMPILE}ar" \
        EXTRA_CFLAGS="$USER_LIBELF_CFLAGS" \
        OUTPUT="$out/obj/" DESTDIR="$out" prefix= "$@"
}
{
    bmake "$out/obj/libbpf.a" && bmake install_headers &&
        install -D -m 644 "$out/obj/libbpf.a" "$out/lib/libbpf.a" &&
        make -C "$tree" O="$out/kbuild" ARCH=arm INSTALL_HDR_PATH="$out" headers_install
} >"$out/build.log" 2>&1 || {
    grep -iE 'error|\*\*\*' "$out/build.log" >&2 || tail -n 40 "$out/build.log" >&2
    echo "error: see $out/build.log" >&2
    exit 1
}
echo "$hash" >"$out/.stamp"
echo "$out"
