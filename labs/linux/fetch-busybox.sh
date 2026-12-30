#!/usr/bin/env bash
# Download BusyBox into src/. build-busybox.sh calls it.
set -euo pipefail

version=1.37.0
sha256=3311dff32e746499f4df0d5df04d7eb396382d7e108bb9250e7b519b837043a4

src=$(cd "$(dirname "$0")/../.." && pwd)/src
tree=$src/busybox-$version
tarball=$src/busybox-$version.tar.bz2

[[ ! -d $tree ]] || exit 0
mkdir -p "$src"
if ! sha256sum --status --check <<<"$sha256  $tarball" 2>/dev/null; then
    curl -fL -o "$tarball" "https://busybox.net/downloads/busybox-$version.tar.bz2"
    sha256sum --check <<<"$sha256  $tarball"
fi
# Extract aside, so that an interrupted run is not taken for a full tree.
rm -rf "$src/extract-busybox"
mkdir "$src/extract-busybox"
tar -xf "$tarball" -C "$src/extract-busybox"
# Out-of-tree builds call /bin/pwd, which not every distribution has.
sed -i 's,/bin/pwd,pwd,g' "$src/extract-busybox/busybox-$version/Makefile"
mv "$src/extract-busybox/busybox-$version" "$tree"
rmdir "$src/extract-busybox"
