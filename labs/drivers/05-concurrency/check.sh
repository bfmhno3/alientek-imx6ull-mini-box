#!/usr/bin/env bash
# Load the module and read /dev/samples from several threads and with signals.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# program_results <output of samples-test>: one result for each line on stdin
program_results() {
    local what
    while read -r what; do
        expect "$what" "^pass: $what\$" <"$1"
    done
}

boot
sh_cmd 'insmod /modules/samples.ko period_ms=2000; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'test -c /dev/samples && echo yes' | expect "/dev/samples is a character device" '^yes$'
sh_cmd 'samples-test slow' 60 >"$tmp/slow"
program_results "$tmp/slow" <<'END'
a read of less than one record gives EINVAL
poll times out while there is no data
poll wakes up when data arrives
O_NONBLOCK gives EAGAIN once the records are used up
a blocked read is woken by new records
a signal interrupts a blocked read
a new first open sees no records from before
END

sh_cmd 'rmmod samples; insmod /modules/samples.ko' >/dev/null
sh_cmd 'cat /sys/class/misc/samples/config' | expect "config starts as gain 1, offset 0" '^1 0$'
sh_cmd 'echo 3 5 >/sys/class/misc/samples/config; cat /sys/class/misc/samples/config' |
    expect "config takes a gain and an offset" '^3 5$'
sh_cmd 'echo 3 >/sys/class/misc/samples/config' | expect "config with one number is refused" 'Invalid argument'
sh_cmd 'echo 3 5 7 >/sys/class/misc/samples/config' | expect "config with three numbers is refused" 'Invalid argument'
sh_cmd 'echo 1 0 >/sys/class/misc/samples/config' >/dev/null
sh_cmd 'samples-test stress' 90 >"$tmp/stress"
program_results "$tmp/stress" <<'END'
four readers keep up: nothing is dropped
no sequence number is lost or duplicated
gain and offset always come from the same config
a new config takes effect while the readers read
a reader that sleeps finds the FIFO full and in order
dropped counts the records that did not fit
nothing is produced while nobody has the device open
closing one of two files leaves the timer running
END

check_unload samples
stop_boot
check_sources "$variant/driver"
exit "$status"
