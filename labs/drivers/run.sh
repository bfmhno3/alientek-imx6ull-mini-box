#!/usr/bin/env bash
# Boot a driver lab in QEMU with the console on this terminal. The pipe
# <build>/qtest takes the commands of `just drivers pin`.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
lab=$here/$1 build=$here/$1/$2/build
shift 2

extra=()
[[ ! -f $lab/qemu-args ]] || read -ra extra <"$lab/qemu-args"

rm -f "$build"/qtest.{in,out}
mkfifo "$build"/qtest.{in,out}
# Held open so that the lines below wait in the pipe until QEMU reads them.
exec 4<>"$build/qtest.in"
# The inputs of the model start low, which is "pressed" for KEY0 and "touched"
# for the interrupt line of the touch controller.
for io in 18 9; do
    echo "set_irq_in /machine/soc/gpio0 unnamed-gpio-in $io 1" >&4
done

exec qemu-system-arm -M mcimx6ul-evk -m 512M -display none -serial mon:stdio \
    -kernel "$repo/src/build-linux-drivers/arch/arm/boot/zImage" \
    -dtb "$build/imx6ull-alientek-mini.dtb" -initrd "$build/initramfs.cpio.gz" \
    -append 'console=ttymxc0,115200' -nic none -accel tcg \
    -qtest "pipe:$build/qtest" -qtest-log none \
    -global driver=imx.gpio,property=has-upper-pin-irq,value=true \
    "${extra[@]}" "$@"
