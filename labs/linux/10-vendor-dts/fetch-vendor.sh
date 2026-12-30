#!/usr/bin/env bash
# Download the two device tree sources of NXP's 4.1.15 kernel that this lab
# reads into src/. They are for reading only and are never committed.
set -euo pipefail

commit=30278abfe0977b1d2f065271ce1ea23c0e2d1b6e
url=https://raw.githubusercontent.com/nxp-imx/linux-imx/$commit/arch/arm/boot/dts
dir=$(cd "$(dirname "$0")/../../.." && pwd)/src/linux-imx-4.1.15

mkdir -p "$dir"
# fetch <file> <sha256>
fetch() {
    sha256sum --status --check <<<"$2  $dir/$1" 2>/dev/null && return
    curl -fL -o "$dir/$1" "$url/$1"
    sha256sum --check <<<"$2  $dir/$1"
}
fetch imx6ull-14x14-evk.dts 0ecc04fee68be8600e80b735a51f4a094185856f54b38aa0848486800345f9f2
fetch imx6ull.dtsi 4bafd2e07cee47c7003acccc83d8109c51ece59649df8230f3eb56ec2b46b7b6
