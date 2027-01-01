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
mkdir -p "$out/src"

# A script of the build asks for /bin/bash, which NixOS does not have: build from
# a tree of symbolic links in which that one is a patched copy.
cp -rs "$tree/." "$out/src"
script=tools/perf/check-headers.sh
cp --remove-destination "$tree/$script" "$out/src/$script"
sed -i '1s|^#!/bin/bash$|#!/usr/bin/env bash|' "$out/src/$script"

# Fortify breaks static linking. The shell's CC and LD are the host's, and they
# would win over CROSS_COMPILE. The Java agent (NO_JVMTI) is built whenever the
# host has a JDK, and cannot be linked statically.
NIX_HARDENING_ENABLE='' make -C "$out/src/tools/perf" -j"$(nproc)" O="$out" ARCH=arm \
    CROSS_COMPILE="$USER_CROSS_COMPILE" CC="${USER_CROSS_COMPILE}gcc" \
    LD="${USER_CROSS_COMPILE}ld" AR="${USER_CROSS_COMPILE}ar" \
    EXTRA_CFLAGS="$USER_LIBELF_CFLAGS" \
    LDFLAGS="-static -L$USER_STATIC_LIBC $USER_LIBELF_LDFLAGS" \
    NO_LIBDW=1 NO_LIBTRACEEVENT=1 NO_LIBPYTHON=1 NO_LIBPERL=1 NO_LIBBPF=1 \
    NO_SLANG=1 NO_LIBUNWIND=1 NO_JEVENTS=1 NO_JVMTI=1 BUILD_BPF_SKEL=0 WERROR=0 \
    >"$out/build.log" 2>&1 || {
    grep -iE 'error|\*\*\*' "$out/build.log" >&2 || tail -n 40 "$out/build.log" >&2
    echo "error: see $out/build.log" >&2
    exit 1
}
"${USER_CROSS_COMPILE}strip" "$out/perf"
echo "$hash" >"$out/.stamp"
echo "$out"
