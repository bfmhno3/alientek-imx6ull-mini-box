#!/usr/bin/env bash
# Check the DDR settings in the boot image, the calibration sequence and the
# memory tests.
set -euo pipefail

build=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# shellcheck source=labs/baremetal/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# Collect the final value the DCD writes to each register. IVT word 3 is the
# address of the DCD and word 5 the address of the IVT itself.
read -r _ _ _ dcd _ self < <(od -A n -t x4 -w24 -N 24 "$build/ddr.imx")
declare -A reg=()
if ((16#$dcd != 0)); then
    offset=$((16#$dcd - 16#$self))
    read -r _ high low < <(od -A n -t x1 -j "$offset" -N 3 "$build/ddr.imx")
    mapfile -t byte < <(od -A n -v -t x1 -w1 -j "$offset" -N $((16#$high$low)) "$build/ddr.imx" | tr -d ' ')
    at=4
    while ((at < ${#byte[@]})); do
        end=$((at + 16#${byte[at + 1]}${byte[at + 2]}))
        for ((i = at + 4; i < end; i += 8)); do
            address=${byte[i]}${byte[i + 1]}${byte[i + 2]}${byte[i + 3]}
            reg[$address]=$((16#${byte[i + 4]}${byte[i + 5]}${byte[i + 6]}${byte[i + 7]}))
        done
        at=$end
    done
fi

# field <address> <shift> <width>
field() {
    echo $(((${reg[$1]:-0} >> $2) & ((1 << $3) - 1)))
}

mdctl=021b0000
(($(field $mdctl 31 1) == 1 && $(field $mdctl 24 3) == 4 && $(field $mdctl 20 3) == 1 && \
$(field $mdctl 19 1) == 1 && $(field $mdctl 16 2) == 0)) && result=ok || result=fail
report "$result" "MDCTL: CS0, 15 row and 10 column bits, burst of 8, 16-bit bus"

(($(field 021b0040 0 7) == 0x4F)) && result=ok || result=fail
report "$result" "MDASP: CS0 ends at 0x9FFFFFFF"

# The fields hold clock cycles minus one; longer is safe, shorter is not.
mdcfg0=021b000c
(($(field $mdcfg0 24 8) >= 103 && $(field $mdcfg0 16 8) >= 107)) && result=ok || result=fail
report "$result" "MDCFG0: tRFC and tXS are long enough"

mdcfg1=021b0010
(($(field $mdcfg1 29 3) >= 5 && $(field $mdcfg1 26 3) >= 5 && $(field $mdcfg1 21 5) >= 19 && \
$(field $mdcfg1 16 5) >= 13 && $(field $mdcfg1 9 3) >= 5)) && result=ok || result=fail
report "$result" "MDCFG1: tRCD, tRP, tRC, tRAS and tWR are long enough"

# QEMU has no DDR controller: the calibration times out, and only the order of
# its writes can be seen.
: >"$tmp/serial"
run_qemu 8 -serial "file:$tmp/serial" -monitor none -kernel "$build/ddr.elf" \
    -d unimp -D "$tmp/log" &
wait_for '^last 16 MiB ' "$tmp/serial" 7 || true
kill "$!" 2>/dev/null || true
wait || true

# The writes to the MMDC as "offset value" pairs, in decimal
mapfile -t writes < <(sed -nE 's/.*mmdc.*write.*offset (0x[0-9a-f]+), value (0x[0-9a-f]+).*/\1 \2/p' "$tmp/log")
at=0
# seek <offset> <mask> <value>: advance past the next matching write
seek() {
    local offset value
    while ((at < ${#writes[@]})); do
        read -r offset value <<<"${writes[at]}"
        at=$((at + 1))
        ((offset == $1 && (value & $2) == $3)) && return 0
    done
    return 1
}
result=fail
seek 0x020 0xC000 0xC000 && seek 0x83c $((1 << 28)) $((1 << 28)) &&
    seek 0x860 0x10 0x10 && seek 0x864 0x10 0x10 &&
    seek 0x020 0xC000 0 && seek 0x01c 0xffffffff 0 && result=ok
report "$result" "calibration: refresh off, gating, read, write, refresh on"

run_qemu 3 -serial "file:$tmp/faults" -monitor none -kernel "$build/faults.elf" &
wait_for '^aliased range: ' "$tmp/faults" 2 || true
wait

# has_line <line> <file>
has_line() {
    tr -d '\r' <"$2" | grep -qxF -- "$1" && echo ok || echo fail
}
report "$(has_line 'healthy: ok' "$tmp/faults")" "memory tests pass good memory"
report "$(has_line 'stuck data: ok' "$tmp/faults")" "data bus test finds dead data lines"
report "$(has_line 'aliased address: ok' "$tmp/faults")" "address bus test finds aliasing"
report "$(has_line 'aliased range: ok' "$tmp/faults")" "range test finds aliasing"

for name in 'data bus' 'address bus' 'first 16 MiB' 'last 16 MiB'; do
    report "$(has_line "$name ok" "$tmp/serial")" "program tests DDR: $name"
done
exit "$status"
