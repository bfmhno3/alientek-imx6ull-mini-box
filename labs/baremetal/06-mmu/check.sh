#!/usr/bin/env bash
# Ask QEMU how addresses translate, then read the page table it walks.
set -euo pipefail

build=$1
tmp=$(mktemp -d)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$tmp"' EXIT
# shellcheck source=labs/baremetal/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

table=$(arm-none-eabi-nm "$build/mmu.elf" | awk '$3 == "mmu_table" { print $1 }')

# The entries to look at, as megabyte numbers, and what each must hold
entries=(0x009 0x800 0x9ff 0x00a 0x020 0x022 0x000 0x008 0x00b 0x01f 0x023 0x7ff 0xa00 0xfff)

mkfifo "$tmp/uart.in" "$tmp/uart.out" "$tmp/monitor"
: >"$tmp/serial"
cat "$tmp/uart.out" >"$tmp/serial" &
run_qemu 8 -serial "pipe:$tmp/uart" -monitor stdio -kernel "$build/mmu.elf" \
    <"$tmp/monitor" >"$tmp/answers" &
qemu=$!
exec 3>"$tmp/monitor" 4>"$tmp/uart.in"
if wait_for '^ready' "$tmp/serial" 6; then
    {
        echo 'gva2gpa 0x0'
        echo 'gva2gpa 0x80000000'
        for mb in "${entries[@]}"; do
            printf 'xp /1wx 0x%x\n' $((16#$table + mb * 4))
        done
        echo 'echo_done'
    } >&3
    wait_for 'unknown command.*echo_done' "$tmp/answers" 2 || true
    printf n >&4
    wait_for 'data abort|from address 0' "$tmp/serial" 1 || true
    echo quit >&3
fi
wait "$qemu"
exec 3>&- 4>&-
out=$(tr -d '\r' <"$tmp/serial")
answers=$(tr -d '\r' <"$tmp/answers")

sctlr=$(sed -nE 's/^sctlr (0x[0-9a-f]+)$/\1/p' <<<"$out")
(((${sctlr:-0} & 0x1005) == 0x1005)) && result=ok || result=fail
report "$result" "MMU, D-cache and I-cache are enabled"

grep -qx 'Unmapped' <<<"$answers" && result=ok || result=fail
report "$result" "address 0 is not mapped"
grep -qx 'gpa: 0x80000000' <<<"$answers" && result=ok || result=fail
report "$result" "DDR is mapped at its physical address"

mapfile -t values < <(sed -nE 's/^[0-9a-f]+: (0x[0-9a-f]{8})$/\1/p' <<<"$answers")
# entry <index in entries> <expected value>
entry() {
    ((${#values[@]} == ${#entries[@]} && values[$1] == $2))
}
entry 0 0x00901c0e && result=ok || result=fail
report "$result" "OCRAM is normal write-back memory"
entry 1 0x80001c0e && entry 2 0x9ff01c0e && result=ok || result=fail
report "$result" "all 512 MiB of DDR are normal write-back memory"
entry 3 0x00a00c16 && entry 4 0x02000c16 && entry 5 0x02200c16 && result=ok || result=fail
report "$result" "GIC and peripherals are device memory, never executed"
result=ok
for i in 6 7 8 9 10 11 12 13; do
    entry "$i" 0 || result=fail
done
report "$result" "every other megabyte faults"

grep -qE '^data abort at 0x[0-9a-f]+ dfsr 0x[0-9a-f]*5 dfar 0x00000000$' <<<"$out" && result=ok || result=fail
report "$result" "reading address 0 raises a translation fault"
grep -qx 'data after mmu_disable ok' <<<"$out" && result=ok || result=fail
report "$result" "data survives turning the MMU off"
exit "$status"
