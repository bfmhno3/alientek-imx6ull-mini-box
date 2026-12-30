#!/usr/bin/env bash
# Boot a lab in QEMU with the console on this terminal. A lab with its own run.sh
# boots in another way; otherwise QEMU loads what the lab built.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
lab=$here/$1 build=$here/$1/$2/build
shift 2
if [[ -x $lab/run.sh ]]; then
    exec "$lab/run.sh" "$build" "$@"
fi

zimage=$build/out/arch/arm/boot/zImage
[[ -f $zimage ]] || zimage=$repo/src/build-linux/arch/arm/boot/zImage
initrd=$build/initramfs.cpio.gz
[[ -f $initrd ]] || initrd=
exec qemu-system-arm -M mcimx6ul-evk -m 512M -display none -serial mon:stdio \
    -kernel "$zimage" -dtb "$build/imx6ull-alientek-mini.dtb" \
    ${initrd:+-initrd "$initrd"} -nic user -nic user "$@"
