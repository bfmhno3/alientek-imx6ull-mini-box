#!/usr/bin/env bash
# Load the driver and press KEY0 (GPIO1_IO18, low when pressed) from outside.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# 256 is BTN_0.
code=256

# The node is whichever one has the compatible; its name is free.
node=
for name in $(fdtget -l "$dtb" /); do
    [[ $(fdtget "$dtb" "/$name" compatible 2>/dev/null) != alientek,mini-key ]] || node=/$name
done
result=fail
[[ -n $node && $(fdtget "$dtb" "$node" debounce-interval 2>/dev/null) == 30 &&
$(fdtget "$dtb" "$node" linux,code 2>/dev/null) == "$code" ]] && result=ok
report "$result" "lab.dts describes the key with BTN_0 and 30 ms of debounce"
result=ok
! fdtget -p "$dtb" /gpio-keys >/dev/null 2>&1 || result=fail
report "$result" "lab.dts deletes the board's gpio-keys node"

# Boot with a much longer debounce time, so that the edges below are well within
# it however busy this machine is, and with another key code, BTN_1. This also
# shows whether the properties are read.
if [[ -n $node ]]; then
    cp "$dtb" "$tmp/slow.dtb"
    fdtput -t u "$tmp/slow.dtb" "$node" debounce-interval 500
    code=257
    fdtput -t u "$tmp/slow.dtb" "$node" linux,code "$code"
    dtb=$tmp/slow.dtb
fi

boot

# edges <level>...: change the pin a few milliseconds apart
edges() {
    local level
    for level in "$@"; do
        echo "set_irq_in /machine/soc/gpio0 unnamed-gpio-in 18 $level" >&4
        sleep 0.01
    done
}

press() {
    pin 1 18 0
}

release() {
    pin 1 18 1
}

# interrupts: how often the interrupt ran; nothing if it was never requested
interrupts() {
    sh_cmd "awk '/ mini-key\$/ { print \$2 }' /proc/interrupts"
}

start_reader() {
    # shellcheck disable=SC2016 # the guest's shell expands these
    sh_cmd 'rm -f /events; key-events 600 >/events 2>&1 &
        n=0; while [ $n -lt 50 ] && ! [ -s /events ]; do n=$((n+1)); sleep 0.1; done' 20 >/dev/null
    seen=0
}

# new_events <number>: wait for that many events, then a while longer for any
# that should not be there, and set $got to what has arrived since the last call
new_events() {
    local all=() tries=20
    while :; do
        mapfile -t all < <(sh_cmd 'cat /events' | sed -nE 's/^code ([0-9]+) value ([0-9]+)$/\1:\2/p')
        ((${#all[@]} - seen < $1 && tries-- > 0)) || break
        sleep 0.5
    done
    sleep 1.5
    mapfile -t all < <(sh_cmd 'cat /events' | sed -nE 's/^code ([0-9]+) value ([0-9]+)$/\1:\2/p')
    got=${all[*]:seen}
    seen=${#all[@]}
}

# cycle: press and release, each time waiting for the event; $got has both
cycle() {
    local pressed
    press
    new_events 1
    pressed=$got
    release
    new_events 1
    got="$pressed $got"
}

# gave <events> <what>: compare $got
gave() {
    local result=fail
    [[ $got != "$1" ]] || result=ok
    report "$result" "$2"
    [[ $result == ok ]] || echo "  events: '$got', expected: '$1'" >&2
}

sh_cmd 'insmod /modules/key_input.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'grep -A6 "Name=\"mini-key\"" /proc/bus/input/devices | grep Handlers' |
    expect "the input device mini-key appears, and only evdev takes it" 'Handlers=event[0-9]+ *$'

press
release
press
release
sleep 1
closed_before=$(interrupts)

start_reader
cycle
gave "$code:1 $code:0" "a press gives one event and a release gives one"

edges 0 1 0 1 0 1 0 1 0 1 0
new_events 1
gave "$code:1" "a press that bounces through ten more edges gives one press"
edges 1 0 1 0 1 0 1 0 1 0 1
new_events 1
gave "$code:0" "a release that bounces gives one release"

# A pulse shorter than the debounce time, then a real press: only the latter may
# show up.
press
release
sleep 1.5
cycle
gave "$code:1 $code:0" "a glitch gives no event"

open_count=$(interrupts)
sh_cmd 'kill %1; wait' 20 >/dev/null
closed_count=$(interrupts)
press
release
press
release
sleep 1
[[ $closed_before == 0 && $open_count -gt 0 && $(interrupts) == "$closed_count" ]] && result=ok || result=fail
report "$result" "no interrupts are counted while nobody has the device open"
[[ $result == ok ]] ||
    echo "  counts: before open '$closed_before', open '$open_count', closed '$closed_count' then '$(interrupts)'" >&2

start_reader
cycle
gave "$code:1 $code:0" "the key works again when the device is opened again"

# The reader stays: the first unload below is with the device open.
check_unload key_input
stop_boot
check_sources "$variant/driver"
exit "$status"
