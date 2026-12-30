#!/usr/bin/env bash
# Build a lab and make a card image for the board, with the real kernel if the
# lab boots one. The files also land in build/files, for the TFTP server.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
lab=$here/$1 build=$here/$1/$2/build
linux=$here/../../src/build-linux
zimage=$linux/arch/arm/boot/zImage
dtb=$linux/imx6ull-mini-min.dtb

files=()
if grep -q '_boot\.config' "$lab/configs"; then
    if [[ ! -f $zimage || ! -f $dtb ]]; then
        echo "error: no kernel yet, run: just baremetal kernel" >&2
        exit 1
    fi
    export KERNEL=$zimage DTB=$dtb
fi
"$here/build.sh" "$1" "$2"

rm -rf "$build/files"
mkdir "$build/files"
if [[ -x $lab/post-build.sh ]]; then
    cp "$build/fit/image.fit" "$build/files/"
elif [[ -n ${KERNEL:-} ]]; then
    card=$lab/$2/card
    [[ -d $card ]] || card=$here/../../bsp/u-boot/card
    cp -r "$card/." "$build/files/"
    cp "$zimage" "$build/files/zImage"
    cp "$dtb" "$build/files/imx6ull-alientek-mini.dtb"
fi
shopt -s nullglob
files=("$build/files"/*)
"$here/make-card.sh" "$build/card.img" "$build/u-boot.imx" "${files[@]}"
echo "$build/card.img"
