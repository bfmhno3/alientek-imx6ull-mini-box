#!/usr/bin/env bash
# Build the kernel of a debug lab and then one variant of the lab. With `kernel`,
# stop after the kernel.
set -euo pipefail

if (($# < 2 || $# > 3)) || [[ ${3:-} != @(|kernel) ]]; then
    echo "usage: $0 <lab> <variant> [kernel]" >&2
    exit 1
fi
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
lab=$1 variant=$2
flavour=$("$here/flavour.sh" "$lab" "$variant")

# KCSAN does not exist on ARM: that kernel and its root file system are for x86.
[[ $flavour != kcsan ]] || exec "$here/build-x86.sh" "$@"

"$here/../linux/build-kernel.sh" "$flavour"
[[ ${3:-} != kernel ]] || exit 0
KERNEL_OUT=$repo/src/build-linux-$flavour exec "$here/../linux/build.sh" "../debug/$lab" "$variant"
