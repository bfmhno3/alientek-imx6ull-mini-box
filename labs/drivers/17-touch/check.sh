#!/usr/bin/env bash
# Load the driver, put fingers on QEMU's GT911 from the monitor and pulse its
# interrupt line, GPIO1_IO09, from outside.
# shellcheck disable=SC2016 # the guest's shell expands $d
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# The node is whichever one below an I2C controller has the compatible.
node=
i2c=/soc/bus@2100000/i2c@21a4000
for name in $(fdtget -l "$dtb" "$i2c" 2>/dev/null); do
    [[ $(fdtget "$dtb" "$i2c/$name" compatible 2>/dev/null) != goodix,gt911 ]] || node=$i2c/$name
done
result=fail
[[ -n $node && $(fdtget "$dtb" "$node" reg 2>/dev/null) == 93 &&
$(fdtget "$dtb" "$i2c" status 2>/dev/null) == okay ]] && result=ok
report "$result" "lab.dts enables I2C2 and describes the GT911 at 0x5d"
# <phandle> <line> <flags>: the pin numbers and flags; the controller is checked
# by what happens when the pins move.
lines() {
    fdtget "$dtb" "$node" "$1" 2>/dev/null | awk '{ print $2, $3 }'
}
result=fail
[[ -n $node && $(lines irq-gpios) == "9 0" && $(lines reset-gpios) == "9 0" &&
$(fdtget "$dtb" "$node" interrupts 2>/dev/null) == "9 2" ]] && result=ok
report "$result" "lab.dts wires the interrupt to GPIO1_IO09 and the reset to GPIO5_IO09"

# pins_of <node>: "controller:offset of the mux register:mux mode" of every pad in
# the node's pinctrl-0 groups; a pin is six cells of fsl,pins
pins_of() {
    local group name iomuxc
    for group in $(fdtget -t x "$dtb" "$1" pinctrl-0 2>/dev/null); do
        for iomuxc in /soc/bus@2000000/pinctrl@20e0000 /soc/bus@2200000/pinctrl@2290000; do
            for name in $(fdtget -l "$dtb" $iomuxc 2>/dev/null); do
                [[ $(fdtget -t x "$dtb" "$iomuxc/$name" phandle 2>/dev/null) == "$group" ]] || continue
                fdtget -t x "$dtb" "$iomuxc/$name" fsl,pins 2>/dev/null |
                    awk -v at="${iomuxc##*@}" '{ for (i = 1; i <= NF; i += 6) print at ":" $i ":" $(i + 3) }'
            done
        done
    done | tr '\n' ' '
}
# UART5_TX_DATA and UART5_RX_DATA as I2C2
pads=" $(pins_of $i2c)"
[[ $pads == *" 20e0000:bc:2 "* && $pads == *" 20e0000:c0:2 "* ]] && result=ok || result=fail
report "$result" "I2C2 uses the two UART5 pads"
# GPIO1_IO09, and SNVS_TAMPER9 in the pin controller of the SNVS domain
pads=" $([[ -z $node ]] || pins_of "$node")"
[[ $pads == *" 20e0000:80:5 "* && $pads == *" 2290000:2c:5 "* ]] && result=ok || result=fail
report "$result" "the controller's pin groups hold the interrupt and the reset pad as GPIOs"

# touch <contacts>: "id:x:y[,id:x:y...]", or "" for no finger, then one interrupt
touch() {
    monitor "qom-set -j /machine/peripheral/touch touch \"$1\""
    pin 1 9 0
    pin 1 9 1
}

start_reader() {
    # shellcheck disable=SC2016 # the guest's shell expands these
    sh_cmd 'kill %1 2>/dev/null; wait; rm -f /events; touch-events 600 >/events 2>&1 &
        n=0; while [ $n -lt 50 ] && ! grep -qE "ready|no input" /events; do n=$((n+1)); sleep 0.1; done' 20 >/dev/null
    seen=0
}

# next_frame: set $got to the frames that have arrived since the last call,
# joined with ";"
next_frame() {
    local all=() tries=10
    while :; do
        mapfile -t all < <(sh_cmd 'cat /events' | grep '^frame ' || true)
        ((${#all[@]} <= seen && tries-- > 0)) || break
        sleep 0.3
    done
    got=$(IFS=';' && echo "${all[*]:seen}")
    seen=${#all[@]}
}

# gave <regex> <what>: compare $got
gave() {
    local result=fail
    [[ ! $got =~ ^$1$ ]] || result=ok
    report "$result" "$2"
    [[ $result == ok ]] || echo "  frames: '$got', expected: '$1'" >&2
}

# The status register, read by hand: set the pointer, then read a byte.
status() {
    sh_cmd 'i2cset -f -y 1 0x5d 0x81 0x4e && i2cget -f -y 1 0x5d'
}

# First boot: the device tree asks for a mirrored X axis.
if [[ -n $node ]]; then
    cp "$dtb" "$tmp/inverted.dtb"
    fdtput "$tmp/inverted.dtb" "$node" touchscreen-inverted-x
fi
board_dtb=$dtb
[[ -z $node ]] || dtb=$tmp/inverted.dtb
boot
sh_cmd 'insmod /modules/gt911_mini.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
start_reader
touch 0:100:200
next_frame
gave 'frame touch=1 [0-9]+:699,200' "with touchscreen-inverted-x, x=100 is reported as 699"
stop_boot

# Second boot: the board as it is. Time stamps in the trace time the reset.
dtb=$board_dtb
boot -msg timestamp=on

before=$(wc -l <"$tmp/log")
sh_cmd 'insmod /modules/gt911_mini.ko; echo insmod=$?' 30 >"$tmp/insmod"
# GPIO5_IO09 is bit 9 of gpio4 in the trace, GPIO1_IO09 bit 9 of gpio0.
read -r pulse int_low < <(tail -n "+$((before + 1))" "$tmp/log" | awk '
    function bit9() { return int(strtonum($NF) / 512) % 2 }
    /gpio0:\[DR\] <- /   { int_level = bit9() }
    /gpio0:\[GDIR\] <- / { int_out = bit9() }
    /gpio4:\[DR\] <- / {
        split($1, part, /[T:Z]/); t = part[2] * 3600 + part[3] * 60 + part[4]
        if (!bit9() && !low) { low = 1; start = t }
        if (bit9() && low == 1) { low = 2; ms = (t - start) * 1000; held = int_out && !int_level }
    }
    END { print (low == 2 && ms >= 10 ? "ok" : "fail"), (held ? "ok" : "fail") }') || true
report "${pulse:-fail}" "probe holds the reset line GPIO5_IO09 low for at least 10 ms, then releases it"
report "${int_low:-fail}" "GPIO1_IO09 is driven low when the reset is released: address 0x5d"
# GPIO1_GDIR
gdir=$(sh_cmd 'devmem 0x0209c004')
[[ $(<"$tmp/insmod") == *insmod=0* && ${int_low:-fail} == ok && $gdir =~ ^0x[0-9A-F]+$ ]] &&
    ((! (gdir & 512))) && result=ok || result=fail
report "$result" "afterwards GPIO1_IO09 is an input again"
sh_cmd 'grep -c gt911-mini /proc/interrupts' | expect "the driver requests the interrupt" '^1$'

start_reader
sh_cmd 'cat /events' | expect "x runs from 0 to 799" '^axis x 0 799$'
sh_cmd 'cat /events' | expect "y runs from 0 to 479" '^axis y 0 479$'
sh_cmd 'cat /events' | expect "there are 5 multitouch slots" '^slots 5$'

# One finger
touch 0:100:200
next_frame
gave 'frame touch=1 [0-9]+:100,200' "a finger goes down"
first=$(sed -nE 's/.* ([0-9]+):.*/\1/p' <<<"$got")
status | expect "the driver hands the buffer back by writing 0 to 0x814E" '^0x00$'
touch 0:150:250
next_frame
gave "frame touch=1 ${first:-none}:150,250" "it moves and keeps its tracking id"
touch ''
next_frame
gave 'frame touch=0' "it is lifted"
status | expect "the status is cleared after a frame without contacts too" '^0x00$'

# Two fingers. The controller's ids tell them apart, not their order.
touch 0:100:100,1:700:400
next_frame
gave 'frame touch=1 [0-9]+:100,100 [0-9]+:700,400' "two fingers go down"
a=$(sed -nE 's/.* ([0-9]+):100,100.*/\1/p' <<<"$got")
b=$(sed -nE 's/.* ([0-9]+):700,400.*/\1/p' <<<"$got")
[[ -n $a && -n $b && $a != "$b" ]] && result=ok || result=fail
report "$result" "they have different tracking ids"
touch 1:690:390,0:110:110
next_frame
gave "frame touch=1 ${a:-none}:110,110 ${b:-none}:690,390" \
    "both keep their ids when the buffer lists them the other way round"
touch 1:680:380
next_frame
gave "frame touch=1 ${b:-none}:680,380" "the first is lifted, the second keeps its id"
touch ''
next_frame
gave 'frame touch=0' "the second is lifted"

# A chip that reports another ID, then one configured differently. The model lets
# every register be written.
sh_cmd 'kill %1; wait; rmmod gt911_mini; i2cset -y 1 0x5d 0x81 0x40 0x39 0x32 0x37 i && insmod /modules/gt911_mini.ko; dmesg | grep 1-005d' 30 |
    expect "a chip with another ID is refused with an error" 'error -(ENODEV|19)'
sh_cmd 'd=/sys/bus/i2c/devices/1-005d; [ -d $d ] && [ ! -e $d/driver ] && echo unbound; rmmod gt911_mini' |
    expect "the driver does not stay bound to it" '^unbound'
# ID "911" again; 1024x600, 5 contacts, interrupt on the rising edge
sh_cmd 'i2cset -y 1 0x5d 0x81 0x40 0x39 0x31 0x31 i && i2cset -y 1 0x5d 0x80 0x48 0x00 0x04 0x58 0x02 0x05 0x00 i && insmod /modules/gt911_mini.ko; echo insmod=$?' 30 |
    expect "the module loads again" '^insmod=0$'
start_reader
sh_cmd 'cat /events' | expect "the x range comes from the configuration" '^axis x 0 1023$'
sh_cmd 'cat /events' | expect "the y range comes from the configuration" '^axis y 0 599$'
monitor 'qom-set -j /machine/peripheral/touch touch "0:1000:590"'
pin 1 9 0
sleep 1
next_frame
low=$got
pin 1 9 1
next_frame
[[ -z $low && $got =~ ^frame\ touch=1\ [0-9]+:1000,590$ ]] && result=ok || result=fail
report "$result" "the trigger type comes from the configuration: rising edge"
[[ $result == ok ]] || echo "  frames: falling edge '$low', rising edge '$got'" >&2
sh_cmd 'kill %1; wait' 20 >/dev/null

check_unload gt911_mini
stop_boot
check_sources "$variant/driver"
exit "$status"
