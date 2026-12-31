#!/usr/bin/env bash
# Load the modules, change the temperature of QEMU's TMP105 from the monitor, and
# read and write the sensor through hwmon.
# shellcheck disable=SC2016 # the guest's shell expands $h
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# temperature <millidegrees>: what the emulated chip measures from now on
temperature() {
    monitor "qom-set /machine/peripheral/tmp temperature $1"
}

boot

sh_cmd 'insmod /modules/tmp105_kunit.ko; dmesg | grep tmp105_' 30 |
    expect "the conversions pass their KUnit suite" '\] ok [0-9]+ tmp105_conv'
sh_cmd 'rmmod tmp105_kunit' >/dev/null

sh_cmd 'insmod /modules/tmp105_mini.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
dev=/sys/bus/i2c/devices/0-0048
sh_cmd "test -e /sys/bus/i2c/drivers/tmp105_mini/0-0048 && echo bound" |
    expect "the driver binds the sensor at 0x48 on I2C1" '^bound$'
# BusyBox does not expand patterns in redirections: put the whole path into h.
sh_cmd "h=\$(echo $dev/hwmon/hwmon*)" >/dev/null
sh_cmd 'cat $h/name' | expect "there is a hwmon device named tmp105" '^tmp105$'
sh_cmd 'i2cget -f -y 0 0x48 0x01' | expect "the chip is set to 12-bit conversions" '^0x60$'

# One read right after each change: an answer from a cache would be stale.
temperature 25500
sh_cmd 'cat $h/temp1_input' | expect "temp1_input reads 25.5 degrees" '^25500$'
temperature -10250
sh_cmd 'cat $h/temp1_input' | expect "temp1_input reads -10.25 degrees" '^-10250$'
# QEMU takes whole millidegrees and rounds down, hence 127938 for 127937.5.
temperature 127938
sh_cmd 'cat $h/temp1_input' | expect "temp1_input reads 127.9375 degrees" '^127937$'

sh_cmd 'echo 60500 >$h/temp1_max; cat $h/temp1_max' |
    expect "temp1_max is written and read back" '^60500$'
sh_cmd 'echo 55000 >$h/temp1_max_hyst; cat $h/temp1_max_hyst' |
    expect "temp1_max_hyst is written and read back" '^55000$'
# i2cget prints the first byte on the wire as the low one.
sh_cmd 'i2cget -f -y 0 0x48 0x03 w' | expect "temp1_max is the chip's T_HIGH" '^0x803c$'
sh_cmd 'i2cget -f -y 0 0x48 0x02 w' | expect "temp1_max_hyst is the chip's T_LOW" '^0x0037$'
# Write T_HIGH behind the driver's back: its answer must not change.
sh_cmd 'i2cset -f -y 0 0x48 0x03 0x0050 w && cat $h/temp1_max' |
    expect "the limits are answered from the cache" '^60500$'
sh_cmd 'echo -20040 >$h/temp1_max; cat $h/temp1_max' |
    expect "a limit is rounded to the nearest step" '^-20062$'
sh_cmd 'echo 200000 >$h/temp1_max; cat $h/temp1_max' |
    expect "a limit above the range is clamped" '^127937$'
sh_cmd 'echo -200000 >$h/temp1_max_hyst; cat $h/temp1_max_hyst' |
    expect "a limit below the range is clamped" '^-128000$'

# Nothing answers at 0x49. Create a device there by hand.
absent=/sys/bus/i2c/devices/0-0049
sh_cmd 'echo tmp105 0x49 >/sys/bus/i2c/devices/i2c-0/new_device; dmesg | grep 0-0049' |
    expect "without a chip probe fails with an error" '0-0049: .*error -(E[A-Z]+|[0-9]+)'
sh_cmd "[ -d $absent ] && [ ! -e $absent/driver ] && [ ! -e $absent/hwmon ] && echo none" |
    expect "without a chip there is no hwmon node" '^none$'
sh_cmd 'echo 0x49 >/sys/bus/i2c/devices/i2c-0/delete_device' >/dev/null

check_unload tmp105_mini tmp105_kunit
stop_boot
check_sources "$variant/driver"
exit "$status"
