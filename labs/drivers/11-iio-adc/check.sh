#!/usr/bin/env bash
# Load the driver, set the voltages at the emulated ADC's inputs from QEMU's
# monitor, and read them directly and through a triggered buffer.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# ain <channel> <value>: what the converter finds at an input from now on
ain() {
    monitor "qom-set /machine/soc/adc1 ain$1 $2"
}

dev=/sys/bus/iio/devices/iio:device0
irqs="awk '/2198000.adc/ { print \"irqs=\" \$2 }' /proc/interrupts"

boot

# Trace the register writes of all devices while the module loads.
monitor 'trace-event memory_region_ops_write on'
sh_cmd 'insmod /modules/adc_mini.ko; echo insmod=$?' 30 | expect "the module loads" '^insmod=0$'
monitor 'trace-event memory_region_ops_write off'
sh_cmd 'test -e /sys/bus/platform/drivers/adc_mini/2198000.adc && echo bound' |
    expect "the driver binds ADC1" '^bound$'
sh_cmd "cat $dev/name" | expect "there is an IIO device called adc_mini" '^adc_mini$'

# GC is at 0x02198018 and its bit 7 starts the calibration; HC0 is at 0x02198000,
# and any channel but 31 starts a conversion.
result=$(sed -nE "s/^memory_region_ops_write .* addr (0x[0-9a-f]+) value (0x[0-9a-f]+) .*name 'imx6ul.adc'.*/\1 \2/p" "$tmp/log" |
    awk '$1 == "0x2198018" && int(strtonum($2) / 128) % 2 { print "ok"; exit }
         $1 == "0x2198000" && strtonum($2) % 32 != 31 { exit }')
report "${result:-fail}" "probe calibrates the converter before any conversion"
sh_cmd "$irqs" | expect "the end of the calibration comes as an interrupt" '^irqs=1$'

# Keeper (bit 12 of the pad's control register at 0x2ec) off
pad=$(unimp_writes iomuxc 0x2ec | tail -n 1)
[[ -n $pad ]] && ((! (pad & 0x1000))) && result=ok || result=fail
report "$result" "the pad of GPIO1_IO01 has its keeper off (${pad:-never written})"

for i in 0 1 2 3 4 5 6 7 8 9; do
    ain "$i" $((100 + 401 * i))
done
sh_cmd "for i in 0 1 2 3 4 5 6 7 8 9; do cat $dev/in_voltage\${i}_raw; done | tr '\n' ' '" 30 |
    expect "in_voltage0_raw to in_voltage9_raw read the inputs" \
        '^100 501 902 1303 1704 2105 2506 2907 3308 3709 $'
ain 1 4095
sh_cmd "cat $dev/in_voltage1_raw" | expect "a new voltage is seen by the next read" '^4095$'
sh_cmd "$irqs" | expect "each conversion ends in one interrupt" '^irqs=12$'
sh_cmd "cat $dev/in_voltage_scale" |
    expect "in_voltage_scale is 3300 mV / 4096" '^0\.8056640'
temp=$(sh_cmd "cat $dev/in_temp_input")
[[ $temp =~ ^[0-9]+$ ]] && ((temp >= 23000 && temp <= 27000)) && result=ok || result=fail
report "$result" "in_temp_input is about 25 degrees (${temp:-nothing})"

# With the hardware trigger selected (CFG bit 13), which nothing provides, a
# write to HC0 starts no conversion and no interrupt comes.
sh_cmd "cfg=\$(devmem 0x02198014); devmem 0x02198014 32 \$((cfg | 0x2000)); cat $dev/in_voltage1_raw; devmem 0x02198014 32 \$cfg" 30 |
    expect "a conversion that never ends times out" 'Connection timed out'
sh_cmd "cat $dev/in_voltage1_raw" | expect "conversions work again after a timeout" '^4095$'

ain 1 1234
ain 3 3210
sh_cmd 'iio-capture 1=1234 3=3210' 60 >"$tmp/capture"
expect "buffered capture of two channels has their values" \
    '^pass: 20 scans with the expected values$' <"$tmp/capture"
expect "the timestamps rise at the trigger's rate" \
    '^pass: rising timestamps' <"$tmp/capture"
expect "a direct read during capture gives EBUSY" \
    '^pass: a direct read during capture gives EBUSY$' <"$tmp/capture"
ain 2 2222
ain 9 7
sh_cmd 'iio-capture 2=2222 9=7' 60 |
    expect "a second capture takes the channels enabled then" \
        '^pass: 20 scans with the expected values$'
sh_cmd "cat $dev/in_voltage1_raw" | expect "direct reads work after the capture" '^1234$'

check_unload adc_mini
stop_boot
check_sources "$variant/driver"
exit "$status"
