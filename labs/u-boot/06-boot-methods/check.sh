#!/usr/bin/env bash
# Boot a stand-in kernel from the card, then over TFTP with a saved setting.
set -euo pipefail

build=$1
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

card_files=$build/../card
[[ -d $card_files ]] || card_files=$here/../../bsp/u-boot/card
mkdir "$tmp/files" "$tmp/tftp"
cp -r "$card_files/." "$tmp/files/"
cp "$build/qemu/zImage" "$tmp/files/"
cp "$build/out/dts/dt.dtb" "$tmp/files/imx6ull-alientek-mini.dtb"
cp "$tmp/files/zImage" "$tmp/files/imx6ull-alientek-mini.dtb" "$tmp/tftp/"
net=(-nic user -nic "user,tftp=$tmp/tftp")

# outcome: wait for the kernel or the command line, put the console into $tmp/out
outcome() {
    wait_for '^payload: done|^=> ' "$serial" 60 || true
    tr -d '\r' <"$serial" >"$tmp/out"
}

"$here/make-card.sh" "$tmp/card" "$build/u-boot.imx" "$tmp"/files/*
start_qemu "$tmp/card" -nic none
outcome
stop_qemu
expect "extlinux.conf on the card is found" "^\*\* Booting bootflow 'mmc.*extlinux" <"$tmp/out"
expect "the kernel starts with its device tree" '^payload: model=ALIENTEK i.MX6ULL Mini$' <"$tmp/out"
expect "the kernel command line comes from extlinux.conf" \
    '^payload: bootargs=.*console=ttymxc0,115200.*root=/dev/mmcblk0p2' <"$tmp/out"

# A card without a kernel: save the server address, then power on again.
"$here/make-card.sh" "$tmp/card" "$build/u-boot.imx"
start_qemu "$tmp/card" "${net[@]}"
prompt || true
cmd 'setenv tftp_server 10.0.2.2' >/dev/null
cmd 'saveenv' | expect "saveenv writes to the microSD card" '^Saving Environment to MMC.*MMC\(0\).*OK'
stop_qemu
cmp -s -i 1024:0 -n "$(stat -L -c %s "$build/u-boot.imx")" "$tmp/card" "$build/u-boot.imx" &&
    sfdisk --verify "$tmp/card" >/dev/null 2>&1 && result=ok || result=fail
report "$result" "the environment overwrites neither U-Boot nor the partition table"

start_qemu "$tmp/card" "${net[@]}"
outcome
stop_qemu
grep -qa 'bad CRC' "$tmp/out" && result=fail || result=ok
report "$result" "the saved environment is loaded after a restart"
expect "without a kernel on the card, U-Boot gets it over TFTP" "^Filename 'zImage'" <"$tmp/out"
expect "the kernel from the network starts" '^payload: done' <"$tmp/out"
exit "$status"
