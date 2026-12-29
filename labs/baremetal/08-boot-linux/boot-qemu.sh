#!/usr/bin/env bash
# Boot the real kernel through the loader in QEMU. QEMU emulates an i.MX6UL, so
# this uses the EVK's device tree, not the one for the board.
set -euo pipefail

build=$1
kernel=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lab=$(dirname "$0")
# shellcheck source=labs/baremetal/check-lib.sh
source "$lab/../check-lib.sh"

"$lab/make-image.sh" "$build/boot.imx" \
    "$kernel/arch/arm/boot/dts/nxp/imx/imx6ul-14x14-evk.dtb" \
    "$kernel/arch/arm/boot/zImage" "$tmp/boot.img"
dd if="$tmp/boot.img" of="$tmp/card" bs=1024 seek=1 status=none
truncate -s 64M "$tmp/card"

: >"$tmp/serial"
run_qemu 180 -serial "file:$tmp/serial" -monitor none -kernel "$build/boot.elf" \
    -drive "file=$tmp/card,if=sd,format=raw" &
wait_for 'Unable to mount root fs|^(sd: error|no dtb|no zImage)' "$tmp/serial" 180 || true
# Let the rest of the panic message arrive.
sleep 1
kill "$!" 2>/dev/null || true
wait || true

cat "$tmp/serial"
grep -aq 'Unable to mount root fs' "$tmp/serial" && result=ok || result=fail
report "$result" "the kernel boots as far as mounting the root file system"
exit "$status"
