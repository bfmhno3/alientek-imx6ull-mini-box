#!/usr/bin/env bash
# Break the variant's device tree the way the skeleton is broken and try the
# command line and early.gdb on it; then boot the tree as the variant has it.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

gpt1=/soc/bus@2000000/timer@2098000
uart1=/soc/bus@2000000/spba-bus@2000000/serial@2020000
uart2=/soc/bus@2100000/serial@21e8000

broken=$tmp/broken.dtb
cp "$dtb" "$broken"
fdtput -t s "$broken" "$gpt1" status disabled
fdtput -t s "$broken" /aliases serial0 "$uart2"
fdtput -t s "$broken" /aliases serial1 "$uart1"
fdtput -d "$broken" /chosen stdout-path 2>/dev/null || true

# wait_log <regex>: up to 30 s for it in the console's output
wait_log() {
    wait_for "$1" "$serial" 30
}

# The command line, on the broken board
dtb=$broken start_linux "$(head -n 1 "$variant/bootargs")" -accel tcg -nic none
if wait_log 'timer_probe: no matching timers found'; then
    report ok "with bootargs the broken board shows its log"
else
    report fail "with bootargs the broken board shows its log"
fi
stop_qemu

# early.gdb, on the broken board with the usual command line. QEMU's user network
# keeps its main loop awake; without it, GDB often never gets an answer.
dtb=$broken start_linux 'console=ttymxc0,115200' -accel tcg -nic user -nic user \
    -gdb "unix:$tmp/gdb,server=on,wait=off"
until [[ -S $tmp/gdb ]]; do sleep 0.05; done
sleep 8
(cd "$build" && timeout 60 gdb -nx -batch -iex "add-auto-load-safe-path $kernel_out" \
    -ex 'set confirm off' -ex "target remote $tmp/gdb" -x "$variant/early.gdb" \
    "$kernel_out/vmlinux" </dev/null) >"$tmp/gdb.log" 2>&1 || true
stop_qemu
expect "early.gdb names the function that the kernel is stuck in" \
    '^early: stuck in calibrate_delay(_converge)?$' <"$tmp/gdb.log"
expect "early.gdb prints the kernel's log" 'timer_probe: no matching timers found' <"$tmp/gdb.log"

# property <node> <property> [type]
property() {
    fdtget -t "${3:-s}" "$dtb" "$1" "$2" 2>/dev/null || true
}
[[ $(property "$gpt1" status) != disabled ]] && result=ok || result=fail
report "$result" "the timer is enabled again"
[[ $(property /aliases serial0) == "$uart1" && $(property /aliases serial1) == "$uart2" ]] &&
    result=ok || result=fail
report "$result" "the serial ports have their usual numbers again"
[[ $(property /chosen stdout-path) == @(serial0|"$uart1")?(:*) ]] && result=ok || result=fail
report "$result" "the device tree says where the console is again"

# hang_function: GDB may name the inlined function inside calibrate_delay
given=$(sed -nE 's/^hang_function:[[:space:]]*//p' "$variant/answers.txt" | sed -E 's/(\(\))?[[:space:]]*$//')
function=calibrate_delay
[[ $given != calibrate_delay_converge ]] || function=$given
answer hang_function "$function"
answer missing_device gpt1
answer console_name ttymxc1

start_linux 'console=ttymxc0,115200' -accel tcg -nic none
if shell_ready; then
    report ok "the repaired board boots to a shell with the usual command line"
else
    report fail "the repaired board boots to a shell with the usual command line"
fi
stop_qemu
exit "$status"
