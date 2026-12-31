#!/usr/bin/env bash
# Load the two modules in both orders and watch the driver core tie them together.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

counter=/sys/bus/platform/devices/20d0000.epit
meter=/sys/bus/platform/devices/rate-meter
clk_count=/sys/kernel/debug/clk/epit1/clk_enable_count

boot
sh_cmd 'insmod /modules/epit_rate.ko; echo insmod=$?' |
    expect "the rate meter's module loads first" '^insmod=0$'
sh_cmd "cat /sys/kernel/debug/devices_deferred" |
    expect "without the counter the rate meter is deferred" '^rate-meter[[:space:]]'
sh_cmd 'insmod /modules/epit_counter.ko; echo insmod=$?' |
    expect "the counter's module loads" '^insmod=0$'
# The deferred probe runs from a work item.
sh_cmd "n=0; while [ ! -e $meter/ticks_per_ms ] && [ \$n -lt 10 ]; do n=\$((n+1)); sleep 1; done; [ -e $counter/count ] && [ -e $meter/ticks_per_ms ] && echo both" 30 |
    expect "both devices are bound" '^both$'
sh_cmd "[ -e '/sys/class/devlink/platform:20d0000.epit--platform:rate-meter' ] && echo linked" |
    expect "a device link ties the rate meter to the counter" '^linked$'

read -r first last <<<"$(sh_cmd "echo \$(cat $counter/count) \$(cat $counter/count)")" || true
result=fail
# Down, allowing for a wrap from 0 to 0xffffffff
if [[ $first =~ ^[0-9]+$ && $last =~ ^[0-9]+$ ]]; then
    passed=$(((first - last) & 0xffffffff))
    ((passed == 0 || passed >= 0x80000000)) || result=ok
fi
report "$result" "the counter counts down"

# CR: enabled (bit 0), no compare interrupt (bit 2), free-running (bit 3), and
# the clock source in bits 25:24 is 2, the high frequency reference.
cr=$(sh_cmd 'devmem 0x020d0000 32')
running=fail
[[ $cr == 0x* ]] && (((cr & 0x0300000d) == 0x02000001)) && running=ok
report "$running" "EPIT1 runs free from the high frequency clock, without interrupt (CR=$cr)"

rate=$(sh_cmd "cat $counter/rate_hz")
ticks=$(sh_cmd "cat $meter/ticks_per_ms")
result=fail
if [[ $rate =~ ^[0-9]+$ && $ticks =~ ^[0-9]+$ ]] && ((rate >= 1000)); then
    expected=$((rate / 1000))
    ((ticks * 5 < expected * 4 || ticks * 5 > expected * 6)) || result=ok
fi
report "$result" "ticks_per_ms agrees with rate_hz (rate_hz=$rate ticks_per_ms=$ticks)"

enabled=$(sh_cmd "cat $clk_count")
[[ $enabled == 1 ]] && result=ok || result=fail
report "$result" "the counter's clock is enabled while it is bound"

unbind="[ -e $meter/ticks_per_ms ] && rmmod epit_counter"
unbind+=" && [ ! -e $meter/driver ] && [ ! -e $meter/ticks_per_ms ]"
unbind+=" && grep -q '^epit_rate ' /proc/modules && echo unbound"
sh_cmd "$unbind" |
    expect "removing the counter's module unbinds the rate meter" '^unbound$'
[[ $enabled == 1 && $(sh_cmd "cat $clk_count") == 0 ]] && result=ok || result=fail
report "$result" "the clock is off again afterwards"
cr=$(sh_cmd 'devmem 0x020d0000 32')
result=fail
[[ $running == ok && $cr == 0x* ]] && ((! (cr & 1))) && result=ok
report "$result" "the counter is stopped once its driver is gone"

sh_cmd "rmmod epit_rate; insmod /modules/epit_counter.ko; insmod /modules/epit_rate.ko; [ -e $meter/ticks_per_ms ] && echo bound" |
    expect "loading the counter first works too" '^bound$'

check_unload epit_counter epit_rate
stop_boot
check_sources "$variant/driver"
exit "$status"
