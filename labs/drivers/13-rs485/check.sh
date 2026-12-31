#!/usr/bin/env bash
# Load the driver and read the temperature through hwmon while modbus-slave.py
# plays the thermometer at the other end of UART3, faults included.
# shellcheck disable=SC2016 # the guest's shell expands $h
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

slave_pid=
trap 'stop_slave; stop_boot; rm -rf "$tmp"' EXIT

# start_slave <address>: answer on the socket of the running QEMU
start_slave() {
    python3 "$lab_dir/modbus-slave.py" "$tmp/rs485.sock" --address "$1" \
        --control "$tmp/control" >"$tmp/slave.log" &
    slave_pid=$!
    wait_for '^answering' "$tmp/slave.log" 10
}

stop_slave() {
    [[ -z $slave_pid ]] || kill "$slave_pid" 2>/dev/null || true
    slave_pid=
}

# slave <degrees> [fault [count]]: what the slave does from now on
slave() {
    echo "$*" >"$tmp/control"
    : >"$tmp/slave.log"
}

requests() {
    grep -c '^request ' "$tmp/slave.log" || true
}

# reads <requirement> <regex> <requests>: one read of temp1_input prints what
# matches, after that many requests on the line. dd reads once; cat would try a
# second time after an error and double the requests.
# The guest's clock around the read is left in $took, in milliseconds.
reads() {
    local output sent
    output=$(sh_cmd 'read a rest </proc/uptime; dd if=$h/temp1_input bs=32 count=1 status=none 2>&1; read b rest </proc/uptime; echo "took $a $b"')
    took=$(awk '$1 == "took" { printf "%d", ($3 - $2) * 1000 }' <<<"$output")
    output=$(sed '/^took /d' <<<"$output")
    sent=$(requests)
    if [[ $output =~ $2 ]] && ((sent == $3)); then
        report ok "$1"
    else
        report fail "$1 (got '$output' after $sent requests)"
    fi
}

# divider <offset>: what was last written to a register of UART3, the third
# serial port. QEMU's trace prints the offsets in decimal after "0x".
divider() {
    sed -nE "s/^imx_serial_write serial2:\[0x$1\] <- (0x[0-9a-f]+)$/\1/p" "$tmp/log" | tail -n 1
}

# baud: the rate that UART3 is set to, from its clock dividers. The model does
# not keep UBIR, so this reads the trace of what was written.
baud() {
    local ufcr ubir ubmr
    ufcr=$(divider 144) # UFCR, 0x90
    ubir=$(divider 164) # UBIR, 0xa4
    ubmr=$(divider 168) # UBMR, 0xa8
    [[ -n $ufcr && -n $ubir && -n $ubmr ]] || {
        echo 0
        return
    }
    # RFDIV, bits 9:7, divides the 80 MHz module clock: 0 to 5 mean 6 to 1.
    local rfdiv=$((ufcr >> 7 & 7))
    local prescaler=$((rfdiv == 6 ? 7 : 6 - rfdiv))
    echo $((80000000 * (ubir + 1) / (16 * prescaler * (ubmr + 1))))
}

# speed_is <requirement> <expected baud rate>: within 2 %
speed_is() {
    local got
    got=$(baud)
    ((got * 50 >= $2 * 49 && got * 50 <= $2 * 51)) && result=ok || result=fail
    report "$result" "$1 (got $got)"
}

slave 23.5
serial_args=(-serial null -serial "unix:$tmp/rs485.sock,server=on,wait=off")

boot "${serial_args[@]}" -trace imx_serial_write
start_slave 17 || report fail "modbus-slave.py connects to QEMU"

sh_cmd 'insmod /modules/modbus_temp.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'test -e /sys/bus/serial/drivers/modbus_temp/serial*-0 && echo bound' |
    expect "the driver binds the thermometer on the serial bus" '^bound$'
sh_cmd 'grep -c " 21ec000.serial " /sys/kernel/debug/pinctrl/20e0000.pinctrl/pinmux-pins' |
    expect "UART3's pinctrl group holds two pads" '^2$'
# BusyBox does not expand patterns in redirections: put the whole path into h.
sh_cmd 'h=$(dirname $(grep -lx modbus_temp /sys/class/hwmon/hwmon*/name))' >/dev/null
sh_cmd 'test -r $h/temp1_input && echo yes' |
    expect "there is a hwmon device modbus_temp with temp1_input" '^yes$'

slave 23.5
reads "temp1_input reads 23.5 degrees with one request" '^23500$' 1
grep -q '^request 11 03 00 00 00 01 86 9a:' "$tmp/slave.log" && result=ok || result=fail
report "$result" "the request reads holding register 0 of slave 17"
speed_is "UART3 runs at 9600 baud" 9600
slave -10.5
reads "a negative temperature reads -10.5 degrees" '^-10500$' 1
slave -0.1
reads "the value is read anew each time: -0.1 degrees" '^-100$' 1

slave 31.4 split
reads "a reply that arrives in pieces is put together" '^31400$' 1
slave 27.2 garbage
reads "noise before the reply is skipped" '^27200$' 1

slave 40.0 silent
reads "no reply gives ETIMEDOUT after one retry" 'timed out' 2
((took >= 380 && took <= 1200)) && result=ok || result=fail
report "$result" "the two attempts wait 200 ms each (the read took $took ms)"
slave 40.0 crc
reads "a bad CRC gives EBADMSG after one retry" 'Bad message' 2
slave 40.0 exception
reads "an exception reply gives EIO and is not retried" 'I/O error|Input/output error' 1
slave 18.0
reads "a good reply after the faults is read again" '^18000$' 1
slave 19.0 silent 1
reads "the retry gets the value after one lost reply" '^19000$' 2
slave 20.0 crc 1
reads "the retry gets the value after one damaged reply" '^20000$' 2

slave 21.5
sh_cmd 'for r in 1 2 3 4; do (n=0; while [ $n -lt 10 ]; do cat $h/temp1_input; n=$((n+1)); done) >/out$r 2>&1 & done; wait; cat /out? | grep -cx 21500' 30 |
    expect "four readers at once get 40 good values" '^40$'
((slave_pid && $(requests) == 40)) && result=ok || result=fail
report "$result" "they take one transaction each (got $(requests) requests)"

check_unload modbus_temp
stop_slave
stop_boot

# Again with another address and speed in the device tree
cp "$dtb" "$tmp/other.dtb"
uart=$(fdtget "$tmp/other.dtb" /aliases serial2)
node=$(fdtget -l "$tmp/other.dtb" "$uart" | head -n 1)
if [[ -n $node ]]; then
    fdtput -t u "$tmp/other.dtb" "$uart/$node" alientek,address 5
    fdtput -t u "$tmp/other.dtb" "$uart/$node" current-speed 19200
    dtb=$tmp/other.dtb
    boot "${serial_args[@]}" -trace imx_serial_write
    slave 12.3
    start_slave 5 || report fail "modbus-slave.py connects to QEMU"
    sh_cmd 'insmod /modules/modbus_temp.ko' >/dev/null
    sh_cmd 'h=$(dirname $(grep -lx modbus_temp /sys/class/hwmon/hwmon*/name))' >/dev/null
    reads "alientek,address is what the request carries" '^12300$' 1
    speed_is "current-speed sets the baud rate" 19200
    stop_slave
    stop_boot
else
    report fail "alientek,address is what the request carries"
    report fail "current-speed sets the baud rate"
fi

check_sources "$variant/driver"
exit "$status"
