#!/usr/bin/env bash
# Boot a debug lab in QEMU with the console on this terminal. $bootargs is added
# to the kernel command line, the arguments after the variant go to QEMU.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
lab=$here/$1 build=$here/$1/$2/build
flavour=$("$here/flavour.sh" "$1" "$2")
shift 2

if [[ $flavour == kcsan ]]; then
    exec "${QEMU_X86:?}" -accel kvm -accel tcg -smp 4 -m 1G -display none -nic none \
        -serial mon:stdio -kernel "$repo/src/build-linux-kcsan/arch/x86/boot/bzImage" \
        -initrd "$build/initramfs.cpio.gz" \
        -append "console=ttyS0${bootargs:+ $bootargs}" "$@"
fi

extra=()
[[ ! -f $lab/qemu-args ]] || read -ra extra <"$lab/qemu-args"

exec qemu-system-arm -M mcimx6ul-evk -m 512M -display none -serial mon:stdio \
    -kernel "$repo/src/build-linux-$flavour/arch/arm/boot/zImage" \
    -dtb "$build/imx6ull-alientek-mini.dtb" -initrd "$build/initramfs.cpio.gz" \
    -append "console=ttymxc0,115200${bootargs:+ $bootargs}" -nic none -accel tcg \
    "${extra[@]}" "$@"
