#!/usr/bin/env bash
# Build BusyBox with defconfig plus the given fragment and print the output
# directory. Each fragment gets its own directory, so switching is cheap.
set -euo pipefail

if (($# != 1)); then
    echo "usage: $0 <config fragment>" >&2
    exit 1
fi
: "${USER_CROSS_COMPILE:?run this in: nix develop .#kernel}" "${USER_STATIC_LIBC:?}"
fragment=$1
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../.." && pwd)/src
tree=$src/busybox-1.37.0

"$here/fetch-busybox.sh" >&2
hash=$(cat "$fragment" "$here/build-busybox.sh" | sha256sum)
out=$src/build-busybox-1.37.0/${hash%% *}
if [[ -f $out/.stamp ]]; then
    echo "$out"
    exit 0
fi
rm -rf "$out"
mkdir -p "$out"

bmake() {
    # Fortify breaks static linking, and the host tools of 1.37 overflow a buffer.
    NIX_HARDENING_ENABLE='' make -C "$tree" O="$out" CROSS_COMPILE="$USER_CROSS_COMPILE" "$@"
}
configure() {
    local line symbol
    bmake defconfig
    while IFS= read -r line; do
        [[ $line =~ ^(#\ )?(CONFIG_[A-Za-z0-9_]+)(=| is not set$) ]] || continue
        symbol=${BASH_REMATCH[2]}
        sed -i -e "/^$symbol=/d" -e "/^# $symbol is not set\$/d" "$out/.config"
        echo "$line" >>"$out/.config"
    done <"$fragment"
    bmake oldconfig < <(yes '')
}
compile() {
    local ldflags=
    if grep -q '^CONFIG_STATIC=y' "$out/.config"; then
        ldflags="-L$USER_STATIC_LIBC"
    fi
    bmake -j"$(nproc)" CONFIG_EXTRA_LDFLAGS="$ldflags"
    bmake CONFIG_EXTRA_LDFLAGS="$ldflags" CONFIG_PREFIX="$out/_install" install
}
{ configure && compile; } >"$out/build.log" 2>&1 || {
    grep -iE 'error|\*\*\*' "$out/build.log" >&2 || tail -n 40 "$out/build.log" >&2
    echo "error: see $out/build.log" >&2
    exit 1
}
touch "$out/.stamp"
echo "$out"
