#!/usr/bin/env bash
# Boot through SPL and read back what it wrote to the DDR controller.
set -euo pipefail

build=$1
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

read -r _ _ _ dcd _ < <(od -A n -t x4 -w32 -N 32 "$build/u-boot.imx")
[[ $dcd == 00000000 ]] && result=ok || result=fail
report "$result" "the image has no DCD"

"$here/make-card.sh" "$tmp/card" "$build/u-boot.imx"
start_qemu "$tmp/card" -nic none
prompt || true
expect "SPL runs from on-chip RAM" '^U-Boot SPL 2026\.10' <"$serial"
expect "SPL loads U-Boot from the card" '^U-Boot 2026\.10' <"$serial"
expect "U-Boot finds 512 MiB" '^DRAM: +512 MiB' <"$serial"

# field <address> <shift> <width>
field() {
    local value
    value=$(reg "$1")
    echo $(((16#${value:-0} >> $2) & ((1 << $3) - 1)))
}
if (($(prompts) > 0)); then
    mdctl=021b0000 mdcfg0=021b000c mdcfg1=021b0010
    (($(field $mdctl 31 1) == 1 && $(field $mdctl 24 3) == 4 && $(field $mdctl 20 3) == 1 && \
    $(field $mdctl 16 2) == 0)) && result=ok || result=fail
    report "$result" "MDCTL: CS0, 15 row and 10 column bits, 16-bit bus"
    (($(field 021b0040 0 7) == 0x4F)) && result=ok || result=fail
    report "$result" "MDASP: CS0 ends at 0x9FFFFFFF"
    (($(field $mdcfg0 24 8) >= 103 && $(field $mdcfg1 29 3) >= 5 && $(field $mdcfg1 26 3) >= 5 && \
    $(field $mdcfg1 21 5) >= 19 && $(field $mdcfg1 16 5) >= 13)) && result=ok || result=fail
    report "$result" "MDCFG0, MDCFG1: tRFC, tRCD, tRP, tRC and tRAS are long enough"
    ((16#$(reg 021b083c) != 0 && 16#$(reg 021b0848) != 0 && 16#$(reg 021b0850) != 0)) &&
        result=ok || result=fail
    report "$result" "the calibration values are set"
else
    report fail "the DDR controller can be read back"
fi
stop_qemu
exit "$status"
