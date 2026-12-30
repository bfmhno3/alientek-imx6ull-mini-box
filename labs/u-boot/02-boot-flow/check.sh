#!/usr/bin/env bash
# Run trace.gdb against U-Boot in QEMU and compare what it found with the ELF.
set -euo pipefail

build=$1
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
script=$(realpath "$build/../trace.gdb")

"$here/make-card.sh" "$tmp/card" "$build/u-boot.imx"
# QEMU's user network keeps its main loop awake. Without it, GDB often never hears
# that a breakpoint was hit.
start_qemu "$tmp/card" -nic user -nic user -S -gdb "unix:$tmp/gdb,server=on,wait=off"
until [[ -S $tmp/gdb ]]; do sleep 0.05; done
(cd "$build/out" && timeout 60 arm-none-eabi-gdb -nx -batch -ex 'set confirm off' \
    -ex "target remote $tmp/gdb" -x "$script" u-boot </dev/null) >"$tmp/trace" 2>&1 || true
stop_qemu

# value <step> <name>: a number that the trace printed, 0 if it did not
value() {
    local hex
    hex=$(sed -nE "s/^flow: $1 .*\b$2=0x([0-9a-f]+).*/\1/p" "$tmp/trace" | head -n 1)
    echo $((16#${hex:-0}))
}
# symbol <name>: its address in the ELF, before relocation
symbol() {
    echo $((16#$(arm-none-eabi-nm "$build/out/u-boot" | sed -nE "s/^([0-9a-f]+) . $1\$/\1/p")))
}
# check <requirement> <arithmetic condition>
check() {
    (($2)) && result=ok || result=fail
    report "$result" "$1"
}
off=$(value relocate_code off)
check "_start runs at the link address" "$(value _start pc) == $(symbol _start)"
sp=$(value board_init_f sp)
check "board_init_f has its stack in on-chip RAM" "$sp > 0x900000 && $sp <= 0x920000"
check "the new address is the link address plus the offset" \
    "$off != 0 && $(value relocate_code to) == $(symbol _start) + $off"
check "board_init_r runs in the copy" \
    "$off != 0 && $(value board_init_r pc) == $(symbol board_init_r) + $off"
sp=$(value board_init_r sp)
check "board_init_r has its stack in DDR, below the copy" \
    "$sp > 0x80000000 && $sp < $(value relocate_code to)"
check "main_loop runs in the copy" \
    "$off != 0 && $(value main_loop pc) == $(symbol main_loop) + $off"
exit "$status"
