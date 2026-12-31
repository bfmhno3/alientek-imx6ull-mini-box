#!/usr/bin/env bash
# Load the module and look at it through debugfs and dynamic debug.
# shellcheck disable=SC2016 # the guest's shell expands these
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

dir=/sys/kernel/debug/conveyor
control=/sys/kernel/debug/dynamic_debug/control
message='moved item [0-9]+ from slot [0-9]+'

# moved: the counter in the state file
moved() {
    sh_cmd "cat $dir/state" | sed -nE 's/^head=[0-9]+ tail=[0-9]+ moved=([0-9]+)$/\1/p'
}

# gain <seconds>: how far the counter gets in that time, -1 if it cannot be read
gain() {
    local first second
    first=$(moved)
    sleep "$1"
    second=$(moved)
    [[ -n $first && -n $second ]] && echo $((second - first)) || echo -1
}

# require <requirement> <arithmetic condition>
require() {
    (($2)) && result=ok || result=fail
    report "$result" "$1"
}

# debug_lines: the messages about moves within a second
debug_lines() {
    sh_cmd 'dmesg -c >/dev/null; sleep 1; dmesg'
}

boot
sh_cmd 'insmod /modules/conveyor.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd "cat $dir/state" | expect "state reads as head=, tail= and moved=" '^head=[0-9]+ tail=[0-9]+ moved=[0-9]+$'
require "moved goes up while the conveyor runs" "$(gain 1) > 0"

sh_cmd "cat $dir/period_ms" | expect "period_ms reads the module parameter" '^100$'
for value in 9 10001 -1 fast; do
    sh_cmd "echo $value >$dir/period_ms" | expect "period_ms refuses $value" 'Invalid argument'
done
for value in 10 10000; do
    sh_cmd "echo $value >$dir/period_ms; cat $dir/period_ms" | expect "period_ms takes $value" "^$value\$"
done
require "with a period of 10 s the conveyor stands almost still" "$(gain 1) >= 0 && $(gain 1) <= 1"

# The belt stands, so the two files can be compared.
sh_cmd "cat $dir/items" >"$tmp/items"
read -r head tail < <(sh_cmd "cat $dir/state" | sed -nE 's/^head=([0-9]+) tail=([0-9]+) .*/\1 \2/p') || true
items=$(grep -cE '^slot [0-9]+ item [0-9]+$' "$tmp/items" || true)
require "items lists the 12 items, one per line" "$items == 12"
first=$(sed -nE '1s/^slot ([0-9]+) .*/\1/p' "$tmp/items")
last=$(sed -nE '$s/^slot ([0-9]+) .*/\1/p' "$tmp/items")
require "items starts at head and ends before tail" \
    "${first:--1} == ${head:--2} && (${last:--3} + 1) % 16 == ${tail:--4}"

sh_cmd "echo 20 >$dir/period_ms" >/dev/null
require "a new period takes effect at once" "$(gain 1) > 10"

debug_lines >"$tmp/quiet"
! grep -qE "$message" "$tmp/quiet" && result=ok || result=fail
report "$result" "the debug message is off by default"
sh_cmd "echo 'module conveyor +pf' >$control" >/dev/null
debug_lines | expect "dynamic debug turns it on, with the function's name" "\] [a-z0-9_]+: (conveyor: )?$message"
sh_cmd "echo 'module conveyor -p' >$control" >/dev/null
debug_lines >"$tmp/quiet"
! grep -qE "$message" "$tmp/quiet" && result=ok || result=fail
report "$result" "dynamic debug turns it off again"

sh_cmd 'rmmod conveyor; [ -e /sys/kernel/debug/conveyor ] || echo gone' |
    expect "rmmod removes the directory" '^gone$'
sh_cmd 'insmod /modules/conveyor.ko dyndbg=+p' >/dev/null
debug_lines | expect "dyndbg=+p turns the message on from the load" "$message"
sh_cmd 'rmmod conveyor' >/dev/null

check_unload conveyor
stop_boot
check_sources "$variant/driver"
exit "$status"
