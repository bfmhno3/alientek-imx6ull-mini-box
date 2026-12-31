#!/usr/bin/env bash
# Build a static perf for the board from the kernel tree and print the output
# directory. labs/linux/build.sh calls it for the part `perf`.
set -euo pipefail

: "${USER_CROSS_COMPILE:?run this in: nix develop .#kernel}" "${USER_STATIC_LIBC:?}"
: "${USER_LIBELF_CFLAGS:?}" "${USER_LIBELF_LDFLAGS:?}"
version=6.18.71
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../.." && pwd)/src
tree=$src/linux-$version
out=$src/build-perf-$version

"$here/../linux/fetch-source.sh" >&2
hash=$({
    cat "$here/build-perf.sh"
    echo "$version $USER_CROSS_COMPILE $USER_STATIC_LIBC $USER_LIBELF_LDFLAGS"
} | sha256sum)
if [[ -f $out/.stamp && $(<"$out/.stamp") == "$hash" ]]; then
    echo "$out"
    exit 0
fi
rm -rf "$out"
mkdir -p "$out"

# Fortify breaks static linking.
NIX_HARDENING_ENABLE='' make -C "$tree/tools/perf" -j"$(nproc)" O="$out" ARCH=arm \
    CROSS_COMPILE="$USER_CROSS_COMPILE" \
    EXTRA_CFLAGS="$USER_LIBELF_CFLAGS" \
    LDFLAGS="-static -L$USER_STATIC_LIBC $USER_LIBELF_LDFLAGS" \
    NO_LIBDW=1 NO_LIBTRACEEVENT=1 NO_LIBPYTHON=1 NO_LIBPERL=1 NO_LIBBPF=1 \
    NO_SLANG=1 NO_LIBUNWIND=1 NO_JEVENTS=1 BUILD_BPF_SKEL=0 \
    >"$out/build.log" 2>&1 || {
    grep -iE 'error|\*\*\*' "$out/build.log" >&2 || tail -n 40 "$out/build.log" >&2
    echo "error: see $out/build.log" >&2
    exit 1
}
"${USER_CROSS_COMPILE}strip" "$out/perf"
echo "$hash" >"$out/.stamp"
echo "$out"
