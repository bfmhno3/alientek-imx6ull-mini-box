#!/usr/bin/env bash
# Load each driver in turn, and watch GPIO1_IO03 and its pad.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# The pad control register of GPIO1_IO03, as an offset into the IOMUXC
pad=0x2f4

# Direction and level of GPIO1_IO03: "pin=10" is an output that is low, which
# lights the LED, "pin=11" one that is high.
led_pin() {
    # shellcheck disable=SC2016 # the guest's shell expands it
    sh_cmd 'echo pin=$((($(devmem 0x0209c004) >> 3) & 1))$((($(devmem 0x0209c000) >> 3) & 1))'
}

# suspend: suspend the devices and resume. "devices" stops after the drivers'
# suspend callbacks and waits 5 s.
suspend() {
    sh_cmd 'echo devices >/sys/power/pm_test && echo mem >/sys/power/state; echo none >/sys/power/pm_test' 60 >/dev/null
}

# suspend_check <driver>: suspend while the LED is on. The trace shows what the
# pin and the pad saw meanwhile.
suspend_check() {
    local writes pads levels values=() off=fail sleep=fail
    writes=$(gpio_writes 1)
    pads=$(unimp_writes iomuxc "$pad" | wc -l)
    suspend
    levels=$(gpio_levels 1 3 "$writes")
    [[ $levels != 10 ]] || off=ok
    report "$off" "$1: suspend switches the LED off and resume switches it on"
    mapfile -t values < <(unimp_writes iomuxc "$pad" | tail -n "+$((pads + 1))")
    # Bits 5:3 are the drive strength, 0 turns the output driver off. Bits 12
    # and 13 enable a pull, and bits 15:14 are not 0 for a pull-up.
    ((${#values[@]} >= 2 && (values[0] & 0x38) == 0 && (values[0] & 0x3000) == 0x3000 && (\
    values[0] & 0xc000) != 0 && values[-1] == 0x10b0)) && sleep=ok
    report "$sleep" "$1: the pad sleeps pulled up with its output driver off and wakes up again"
}

result=ok
! fdtget -p "$dtb" /leds >/dev/null 2>&1 || result=fail
report "$result" "lab.dts deletes the board's leds node"

boot

# The attribute of our own
sh_cmd 'insmod /modules/led_sysfs.ko; echo insmod=$?' | expect "led_sysfs loads" '^insmod=0$'
led=/sys/devices/platform/mini-led
sh_cmd "test -e /sys/bus/platform/drivers/led_sysfs/mini-led && echo bound" |
    expect "led_sysfs binds the LED node" '^bound$'
led_pin | expect "led_sysfs: the LED is off after probe" '^pin=11$'
sh_cmd 'cat /sys/kernel/debug/pinctrl/20e0000.pinctrl/pinmux-pins' |
    expect "the pad GPIO1_IO03 belongs to the LED node" 'GPIO1_IO03\): .*mini-led.*group ledsgrp'
sh_cmd "echo 1 >$led/on; cat $led/on" | expect "\"on\" reads back 1" '^1$'
led_pin | expect "writing 1 drives GPIO1_IO03 low" '^pin=10$'
sh_cmd "echo 0 >$led/on; cat $led/on" | expect "\"on\" reads back 0" '^0$'
led_pin | expect "writing 0 drives it high" '^pin=11$'
sh_cmd "echo y >$led/on" >/dev/null
led_pin | expect "\"y\" switches on" '^pin=10$'
sh_cmd "echo off >$led/on" >/dev/null
led_pin | expect "\"off\" switches off" '^pin=11$'
sh_cmd "echo maybe >$led/on" | expect "other words give EINVAL" 'Invalid argument'
sh_cmd "echo 1 >$led/on" >/dev/null
suspend_check led_sysfs
sh_cmd "echo 0 >$led/on" >/dev/null
suspend
led_pin | expect "led_sysfs: an LED that was off is still off after resume" '^pin=11$'
sh_cmd "echo 1 >$led/on" >/dev/null
sh_cmd 'rmmod led_sysfs' >/dev/null
led_pin | expect "led_sysfs: the LED is off after unload" '^pin=11$'

# The LED class
sh_cmd 'insmod /modules/led_class.ko; echo insmod=$?' | expect "led_class loads" '^insmod=0$'
led=/sys/class/leds/red:indicator
sh_cmd "cat $led/max_brightness" | expect "there is an LED named red:indicator" '^1$'
led_pin | expect "led_class: the LED is off after probe" '^pin=11$'
sh_cmd "echo 1 >$led/brightness" >/dev/null
led_pin | expect "brightness 1 drives GPIO1_IO03 low" '^pin=10$'
sh_cmd "echo 0 >$led/brightness" >/dev/null
led_pin | expect "brightness 0 drives it high" '^pin=11$'
writes=$(gpio_writes 1)
sh_cmd "echo timer >$led/trigger && echo 100 >$led/delay_on && echo 100 >$led/delay_off; sleep 2" >/dev/null
levels=$(gpio_levels 1 3 "$writes")
((${#levels} >= 6)) && result=ok || result=fail
report "$result" "the timer trigger toggles the pin"
sh_cmd "echo none >$led/trigger; echo 1 >$led/brightness" >/dev/null
suspend_check led_class
sh_cmd 'rmmod led_class' >/dev/null
led_pin | expect "led_class: the LED is off after unload" '^pin=11$'

# One at a time: both drivers want the same node.
check_unload led_sysfs
check_unload led_class
stop_boot
check_sources "$variant/driver"
exit "$status"
