#!/usr/bin/env bash
# Download mainline U-Boot into src/. Run it with: just u-boot source
set -euo pipefail

version=2026.10
sha256=3f856da3cbbc93af51ff95fde18588a348b4a26723b01d9841e999d988481015

src=$(cd "$(dirname "$0")/../.." && pwd)/src
tree=$src/u-boot-$version
tarball=$src/u-boot-$version.tar.bz2

[[ ! -d $tree ]] || exit 0
mkdir -p "$src"
if ! sha256sum --status --check <<<"$sha256  $tarball" 2>/dev/null; then
    curl -fL -o "$tarball" \
        "https://git.u-boot-project.org/u-boot/u-boot/-/releases/v$version/downloads/u-boot-$version.tar.bz2"
    sha256sum --check <<<"$sha256  $tarball"
fi
# Extract aside, so that an interrupted run is not taken for a full tree.
rm -rf "$src/extract-u-boot"
mkdir "$src/extract-u-boot"
tar -xf "$tarball" -C "$src/extract-u-boot"
# The top directory in the archive has a "v" that the file name lacks.
mv "$src/extract-u-boot/u-boot-v$version" "$tree"
rmdir "$src/extract-u-boot"
