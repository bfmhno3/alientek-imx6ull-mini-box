#!/usr/bin/env bash
# Check that this U-Boot leaves the storage alone, and the answers about its image.
set -euo pipefail

build=$1
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

"$here/make-card.sh" "$tmp/card" "$build/u-boot.imx"
start_qemu "$tmp/card" -nic none
wait_for '^=> ' "$serial" 20 || true
expect "U-Boot 2026.10 runs" '^U-Boot 2026\.10' <"$serial"
expect "the environment is not read from a card" '^Loading Environment from nowhere' <"$serial"
grep -qaE 'Hit any key|Booting|Bad device' "$serial" || ! grep -qa '^=> ' "$serial" &&
    result=fail || result=ok
report "$result" "it stops at the command line and boots nothing by itself"
printf '\003' >&3
wait_prompts 2 5 || true
cmd 'saveenv' | expect "saveenv does not exist" "^Unknown command 'saveenv'"
stop_qemu

# word <index>: a 32-bit word of the image
word() {
    od -A n -t u4 -j $(($1 * 4)) -N 4 "$build/u-boot.imx" | tr -d ' '
}
# byte pairs are big-endian in the DCD
dcd_length=$(od -A n -t u1 -j $(($(word 3) - $(word 5) + 1)) -N 2 "$build/u-boot.imx" |
    awk '{ print $1 * 256 + $2 }')
# answer <name> <value>
answer() {
    local given
    given=$(sed -nE "s/^$1=([0-9a-fA-Fx]+)\$/\1/p" "$build/../answers.txt")
    [[ -n $given ]] && ((given == $2)) && result=ok || result=fail
    report "$result" "answers.txt: $1"
}
answer ivt_offset 1024
answer load_address "$(word 8)"
answer entry "$(word 1)"
# One header for the table, one for the only write command, 8 bytes per write
answer dcd_writes "$(((dcd_length - 8) / 8))"
answer emmc_device 1
exit "$status"
