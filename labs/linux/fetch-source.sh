#!/usr/bin/env bash
# Download mainline Linux into src/. build-kernel.sh and the labs call it.
set -euo pipefail

version=6.18.71
sha256=d11c81147c62c5e79497a5b21c53e157cc76ffca768b677f52d8433664896536

src=$(cd "$(dirname "$0")/../.." && pwd)/src
tree=$src/linux-$version
tarball=$src/linux-$version.tar.xz

[[ ! -d $tree ]] || exit 0
mkdir -p "$src"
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
