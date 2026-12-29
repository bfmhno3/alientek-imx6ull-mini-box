#!/usr/bin/env bash
# Boot a stand-in kernel that reports how it was entered, then try broken cards.
set -euo pipefail

build=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lab=$(dirname "$0")
# shellcheck source=labs/baremetal/check-lib.sh
source "$lab/../check-lib.sh"

# card <image> <dtb> <zImage>
card() {
    "$lab/make-image.sh" "$build/boot.imx" "$2" "$3" "$tmp/boot.img"
    dd if="$tmp/boot.img" of="$1" bs=1024 seek=1 status=none
    truncate -s 64M "$1"
}

# run <serial log> <regex that ends the run> <extra QEMU arguments>...
run() {
    local serial=$1 last=$2
    shift 2
    : >"$serial"
    run_qemu 8 -serial "file:$serial" -monitor none -kernel "$build/boot.elf" "$@" &
    wait_for "$last" "$serial" 7 || true
    kill "$!" 2>/dev/null || true
    wait || true
}

# has_line <line> <file>
has_line() {
    tr -d '\r' <"$2" | grep -qxF -- "$1" && echo ok || echo fail
}

: >"$tmp/empty"
card "$tmp/good.card" "$build/payload.dtb" "$build/payload.zimage"
card "$tmp/blank.card" "$tmp/empty" "$tmp/empty"
card "$tmp/dtb-only.card" "$build/payload.dtb" "$tmp/empty"
end='^(sd: error|no dtb|no zImage)'

run "$tmp/good" "^payload: image |$end" -drive "file=$tmp/good.card,if=sd,format=raw"
report "$(has_line 'payload: r0 ok' "$tmp/good")" "r0 is 0"
report "$(has_line 'payload: r2 ok' "$tmp/good")" "r2 points to the device tree"
report "$(has_line 'payload: dtb ok' "$tmp/good")" "the whole device tree was loaded"
report "$(has_line 'payload: mode ok' "$tmp/good")" "the CPU is in SVC mode"
report "$(has_line 'payload: irq ok' "$tmp/good")" "IRQ and FIQ are masked"
report "$(has_line 'payload: mmu ok' "$tmp/good")" "the MMU is off"
report "$(has_line 'payload: dcache ok' "$tmp/good")" "the D-cache is off"
report "$(has_line 'payload: image ok' "$tmp/good")" "the whole zImage was loaded"

run "$tmp/blank" "$end" -drive "file=$tmp/blank.card,if=sd,format=raw"
report "$(has_line 'no dtb' "$tmp/blank")" "a blank card is reported, not booted"
run "$tmp/dtb-only" "$end" -drive "file=$tmp/dtb-only.card,if=sd,format=raw"
report "$(has_line 'no zImage' "$tmp/dtb-only")" "a missing zImage is reported, not booted"
run "$tmp/none" "$end"
grep -qa '^sd: error' "$tmp/none" && result=ok || result=fail
report "$result" "an empty slot is reported, not booted"
exit "$status"
