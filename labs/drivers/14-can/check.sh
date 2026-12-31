#!/usr/bin/env bash
# Two instances of the driver on QEMU's CAN bus: the board's FlexCAN1, and
# FlexCAN2 enabled in a copy of the device tree.
# shellcheck disable=SC2016 # the guest's shell expands these
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

can1=/soc/bus@2000000/can@2090000
can2=/soc/bus@2000000/can@2094000

# Is FlexCAN1 enabled with the two pads of the transceiver in FlexCAN mode?
# A pin is six cells: mux, pad and input register, mux mode, input value, config.
pins_ok() {
    local phandle node found=""
    [[ $(fdtget "$dtb" "$can1" status 2>/dev/null) == okay ]] || return 1
    for phandle in $(fdtget -t u "$dtb" "$can1" pinctrl-0 2>/dev/null); do
        node=$(fdt_node "$phandle") || return 1
        found+=$(fdtget -t u "$dtb" "$node" fsl,pins 2>/dev/null |
            awk '{ for (i = 1; i < NF; i += 6) printf " %d:%d ", $i, $(i + 3) }')
    done
    # 0xac is UART3_CTS_B, 0xb0 is UART3_RTS_B; mode 2 is FLEXCAN1.
    [[ $found == *" 172:2 "* && $found == *" 176:2 "* ]]
}

# fdt_node <phandle>: the path of a pin group under the pin controller
fdt_node() {
    local iomuxc group node
    iomuxc=$(fdtget "$dtb" /aliases gpio0 2>/dev/null) || return 1
    iomuxc=${iomuxc%/*}/pinctrl@20e0000
    for group in $(fdtget -l "$dtb" "$iomuxc"); do
        node=$iomuxc/$group
        [[ $(fdtget -t u "$dtb" "$node" phandle 2>/dev/null) != "$1" ]] || {
            echo "$node"
            return 0
        }
    done
    return 1
}

pins_ok && result=ok || result=fail
report "$result" "lab.dts enables FlexCAN1 on the pads of the transceiver"

# The second controller has no transceiver on the board, so it is only enabled
# here. FlexCAN1 stays as lab.dts has it.
cp "$dtb" "$tmp/can2.dtb"
fdtput -t s "$tmp/can2.dtb" "$can2" status okay
dtb=$tmp/can2.dtb

boot

# run <command> [seconds]: a command in the guest; its failures show in its output
run() {
    sh_cmd "$1 2>&1" "${2:-10}"
}

# passes <file> <requirement>...: the lines of can-test
passes() {
    local file=$1 what
    shift
    for what in "$@"; do
        expect "$what" "^pass: $what\$" <"$file"
    done
}

# config <interface> <option>...: down, configure, up
config() {
    local ifc=$1
    shift
    run "ip link set $ifc down; ip link set $ifc type can $*; ip link set $ifc up" >"$tmp/config"
    [[ ! -s $tmp/config ]] || cat "$tmp/config" >&2
}

# reg <physical address>: a register of the controller, read by QEMU's monitor.
# MCR.SUPV keeps user space, and so devmem, away from the registers.
reg() {
    local value
    monitor "xp /1wx $1"
    value=$(grep -oE "$(printf '%08x' "$1"): 0x[0-9a-f]+" "$tmp/mon.log" | tail -n 1)
    [[ -z $value ]] || echo $((${value##* }))
}

# stat <interface> <counter>
stat_of() {
    sh_cmd "cat /sys/class/net/$1/statistics/$2 2>/dev/null || echo 0"
}

normal="loopback off listen-only off"
frames=(
    "standard identifiers arrive unchanged"
    "extended identifiers arrive unchanged"
    "data lengths 0 to 8 arrive unchanged"
    "nothing else is received"
    "another socket on the sender sees each frame once"
)

run 'insmod /modules/flexcan_mini.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
run 'readlink -f /sys/class/net/can0/device; readlink -f /sys/class/net/can1/device' |
    tr '\n' ' ' | expect "can0 is FlexCAN1 and can1 is FlexCAN2" '2090000\.can .*2094000\.can'

config can0 "bitrate 500000 $normal"
config can1 "bitrate 500000 $normal"
run 'can-test info can0' >"$tmp/info"
expect "the bit rate of can0 is set to 500000" '^bitrate 500000 ' <"$tmp/info"
expect "an interface that is up is error-active" '^state error-active$' <"$tmp/info"

# The bit rate that the registers give, from the rate of the CAN clock
rate=$(sh_cmd 'cat /sys/kernel/debug/clk/can1_serial/clk_rate')
bitrate_of() {
    local ctrl quanta
    ctrl=$(reg 0x02090004)
    [[ $ctrl =~ ^[0-9]+$ && $rate =~ ^[0-9]+$ ]] || return 0
    # One quantum of synchronisation, then PROPSEG, PSEG1 and PSEG2
    quanta=$((1 + (ctrl & 7) + 1 + ((ctrl >> 19) & 7) + 1 + ((ctrl >> 16) & 7) + 1))
    echo $((rate / ((ctrl >> 24) + 1) / quanta))
}
got=$(bitrate_of)
[[ $got == 500000 ]] && result=ok || result=fail
report "$result" "CTRL holds a bit timing of 500000 bit/s"
[[ $result == ok ]] || echo "  from CTRL: '$got' bit/s" >&2
config can0 "bitrate 125000"
got=$(bitrate_of)
[[ $got == 125000 ]] && result=ok || result=fail
report "$result" "CTRL follows a change of the bit rate to 125000 bit/s"
[[ $result == ok ]] || echo "  from CTRL: '$got' bit/s" >&2
config can0 "bitrate 500000"

# Bit 13 is CLK_SRC: the driver computes the timing from the "per" clock.
ctrl=$(reg 0x02090004)
[[ $ctrl =~ ^[0-9]+$ ]] && ((ctrl & 0x2000)) && result=ok || result=fail
report "$result" "CTRL selects the peripheral clock"

run 'can-test frames can0 can1' 30 >"$tmp/test"
passes "$tmp/test" "${frames[@]}"
run 'can-test frames can1 can0' 30 >"$tmp/test"
for what in "${frames[@]}"; do
    expect "$what, the other way" "^pass: $what\$" <"$tmp/test"
done

tx=$(stat_of can0 tx_packets)
rx=$(stat_of can1 rx_packets)
run 'can-test burst can0 can1 2000' 120 >"$tmp/test"
passes "$tmp/test" "no frame is lost" "the frames arrive in order"
tx=$(($(stat_of can0 tx_packets) - tx))
rx=$(($(stat_of can1 rx_packets) - rx))
[[ $tx == 2000 && $rx == 2000 ]] && result=ok || result=fail
report "$result" "the statistics count 2000 frames sent and received"
[[ $result == ok ]] || echo "  tx_packets +$tx, rx_packets +$rx" >&2

config can0 "bitrate 500000 loopback on"
run 'can-test loopback can0 can1' 30 >"$tmp/test"
passes "$tmp/test" "in loopback mode a frame comes back to its sender" "it comes back once" \
    "in loopback mode nothing goes out on the bus"
# Alone: the other controller is off the bus.
run 'ip link set can1 down' >/dev/null
run 'can-test loopback can0 can1' 30 >"$tmp/test"
expect "loopback works with no other node" \
    '^pass: in loopback mode a frame comes back to its sender$' <"$tmp/test"

config can0 "bitrate 500000 $normal"
config can1 "bitrate 500000 listen-only on"
dropped=$(stat_of can1 tx_dropped)
run 'can-test listen can1 can0' 30 >"$tmp/test"
passes "$tmp/test" "a listen-only controller receives" "a listen-only controller sends nothing"
ctrl=$(reg 0x02094004)
[[ $ctrl =~ ^[0-9]+$ ]] && ((ctrl & 8)) && result=ok || result=fail
report "$result" "listen-only mode is set in CTRL"
[[ $(stat_of can1 tx_dropped) -gt $dropped ]] && result=ok || result=fail
report "$result" "a frame sent in listen-only mode is counted as dropped"
config can1 "bitrate 500000 $normal"

# QEMU has no bus errors. In freeze mode the counters can be written: 2 for
# transmit, 3 for receive.
mcr=$(reg 0x02090000)
if [[ -n $mcr ]]; then
    printf 'writel 0x2090000 0x%x\nwritel 0x209001c 0x302\nwritel 0x2090000 0x%x\n' \
        $((mcr | 0x50000000)) "$mcr" >&4
    sleep 0.2
fi
run 'can-test info can0' |
    expect "the error counters of the controller are reported" '^berr-counter tx 2 rx 3$'

round='ip link set can0 down && ip link set can1 down && ip link set can0 up && ip link set can1 up'
run "n=0; while [ \$n -lt 10 ] && $round; do n=\$((n+1)); done; echo rounds=\$n" 60 |
    expect "both interfaces go down and up 10 times" '^rounds=10$'
run 'can-test frames can0 can1' 30 >"$tmp/test"
expect "frames still pass after that" '^pass: data lengths 0 to 8 arrive unchanged$' <"$tmp/test"

# The interfaces are up: the first unload below has to close them.
check_unload flexcan_mini
stop_boot
check_sources "$variant/driver"
exit "$status"
