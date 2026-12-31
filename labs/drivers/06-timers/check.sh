#!/usr/bin/env bash
# Measure the software PWM by the writes to GPIO1's data register.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

dev=/sys/devices/platform/mini-breathe

# Direction and level of GPIO1_IO03: "pin=10" is an output that is low, which
# lights the LED, "pin=11" one that is high.
led_pin() {
    # shellcheck disable=SC2016 # the guest's shell expands it
    sh_cmd 'echo pin=$((($(devmem 0x0209c004) >> 3) & 1))$((($(devmem 0x0209c000) >> 3) & 1))'
}

# low_share <after>: the percentage of the time that GPIO1_IO03 was low, from the
# time stamps of the writes to GPIO1's data register after the first <after>
low_share() {
    sed -n '/gpio0:\[DR\] <- /p' "$tmp/log" | tail -n "+$(($1 + 1))" |
        sed -nE 's/^[^ ]*T([0-9]+):([0-9]+):([0-9.]+)Z .* <- (0x[0-9a-f]+).*/\1 \2 \3 \4/p' |
        awk '{ now = $1 * 3600 + $2 * 60 + $3
               if (NR > 1) { d = now - t; if (d < 0) d += 86400
                             total += d; if (low) sum += d }
               t = now; low = int(strtonum($4) / 8) % 2 == 0 }
             END { if (total > 0) printf "%d\n", 100 * sum / total + 0.5 }'
}

# duty_check <duty>: the LED is lit, and the pin low, for that share of the time
duty_check() {
    local writes share result=fail
    sh_cmd "echo $1 >$dev/duty; sleep 0.1" >/dev/null
    writes=$(gpio_writes 1)
    sh_cmd 'sleep 3' 30 >/dev/null
    share=$(low_share "$writes")
    [[ -n $share ]] && ((share >= $1 - 15 && share <= $1 + 15)) && result=ok
    report "$result" "duty $1: the pin is low $1 % of the time (measured: ${share:-nothing})"
}

# constant_check <duty> <pin>: no edges at all
constant_check() {
    local writes levels state result=fail
    sh_cmd "echo $1 >$dev/duty; sleep 0.3" >/dev/null
    writes=$(gpio_writes 1)
    sh_cmd 'sleep 1' >/dev/null
    levels=$(gpio_levels 1 3 "$writes")
    state=$(led_pin)
    ((${#levels} <= 1)) && [[ $state == "pin=$2" ]] && result=ok
    report "$result" "duty $1: the pin stays ${2:1}"
}

# Guest commands: the periods that pass in <seconds>, and the number of threads
# called "breathe"
grown() {
    sh_cmd "a=\$(cat $dev/cycles); sleep $1; b=\$(cat $dev/cycles); echo grown=\$((b - a)) from=\$a" 30
}
threads() {
    sh_cmd "echo threads=\$(cat /proc/[0-9]*/comm 2>/dev/null | grep -cx breathe)"
}

result=ok
! fdtget -p "$dtb" /leds >/dev/null 2>&1 || result=fail
report "$result" "lab.dts deletes the board's leds node"

boot -msg timestamp=on

sh_cmd 'insmod /modules/breathe.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'test -e /sys/bus/platform/drivers/breathe/mini-breathe && echo bound' |
    expect "it binds the LED node" '^bound$'
sh_cmd "cat $dev/period_us $dev/duty $dev/breathe $dev/timeout_ms | tr '\n' ' '" |
    expect "period_us, duty, breathe and timeout_ms start as 1000 50 0 0" '^1000 50 0 0 $'

# per2s: the periods begun in 2 s, about two seconds timed by the guest's own
# clock so that the load of the host and the time to start the commands do not
# matter
per2s() {
    sh_cmd "read t0 x </proc/uptime; a=\$(cat $dev/cycles 2>/dev/null); sleep 2; b=\$(cat $dev/cycles 2>/dev/null); read t1 x </proc/uptime; t0=\${t0%.*}\${t0#*.}; t1=\${t1%.*}\${t1#*.}; echo per2s=\$(((b - a) * 200 / (t1 - t0)))" 30
}
count=$(per2s)
[[ $count =~ ^per2s=([0-9]+)$ ]] && ((BASH_REMATCH[1] >= 1600 && BASH_REMATCH[1] <= 2400)) &&
    result=ok || result=fail
report "$result" "cycles grows by about 2000 in 2 s (${count:-no cycles})"

sh_cmd "echo 101 >$dev/duty" | expect "duty 101 gives EINVAL" 'Invalid argument'
sh_cmd "echo 99 >$dev/period_us" | expect "period_us 99 gives EINVAL" 'Invalid argument'
sh_cmd "echo 100001 >$dev/period_us" | expect "period_us 100001 gives EINVAL" 'Invalid argument'

# A long period, so that the latency of the emulated timer matters little
sh_cmd "echo 10000 >$dev/period_us; cat $dev/period_us" | expect "period_us can be changed" '^10000$'
count=$(per2s)
[[ $count =~ ^per2s=([0-9]+)$ ]] && ((BASH_REMATCH[1] >= 160 && BASH_REMATCH[1] <= 240)) &&
    result=ok || result=fail
report "$result" "the PWM then has that period: about 200 cycles in 2 s (${count:-no cycles})"
duty_check 25
duty_check 75
constant_check 0 11
constant_check 100 10

sh_cmd "echo 1000 >$dev/period_us; echo 1 >$dev/breathe; echo 1 >$dev/breathe; cat $dev/breathe" |
    expect "breathe reads back 1" '^1$'
before=$(threads)
[[ $before == threads=1 ]] && result=ok || result=fail
report "$result" "one thread called breathe does the breathing"
sh_cmd "for i in 1 2 3 4 5 6; do cat $dev/duty; sleep 0.3; done | sort -u | wc -l" 30 |
    expect "breathing changes the duty cycle" '^ *[3-6]$'
sh_cmd "echo 0 >$dev/breathe; cat $dev/breathe" | expect "breathe reads back 0" '^0$'
[[ $before == threads=1 && $(threads) == threads=0 ]] && result=ok || result=fail
report "$result" "the thread is gone after writing 0"
sh_cmd "a=\$(cat $dev/duty); sleep 0.5; [ \"\$a\" = \"\$(cat $dev/duty)\" ] && echo same=\$a" |
    expect "the duty cycle then stays as it is" '^same=[0-9]+$'

sh_cmd "echo 30 >$dev/duty; echo 1 >$dev/breathe; echo 2000 >$dev/timeout_ms; cat $dev/timeout_ms" |
    expect "timeout_ms reads back" '^2000$'
grown 0.5 | expect "the PWM runs until the timeout" '^grown=[1-9]'
before=$(threads)
sh_cmd 'sleep 2.5' 30 >/dev/null
grown 1 | expect "after the timeout cycles stands still" '^grown=0 from=[1-9]'
[[ $before == threads=1 && $(threads) == threads=0 ]] && result=ok || result=fail
report "$result" "after the timeout the thread is gone"
sh_cmd "cat $dev/breathe" | expect "after the timeout breathe reads 0" '^0$'
led_pin | expect "after the timeout the LED is off" '^pin=11$'
sh_cmd "echo 0 >$dev/timeout_ms" >/dev/null
grown 0.5 | expect "writing timeout_ms starts the PWM again" '^grown=[1-9]'
sh_cmd "echo 1000 >$dev/timeout_ms; echo 0 >$dev/timeout_ms; sleep 2" 30 >/dev/null
grown 0.5 | expect "timeout_ms 0 cancels a timeout that is under way" '^grown=[1-9]'
# The second write must replace the deadline of the first.
sh_cmd "echo 1500 >$dev/timeout_ms; echo 8000 >$dev/timeout_ms; sleep 2.5" 30 >/dev/null
grown 0.5 | expect "writing timeout_ms again starts the countdown anew" '^grown=[1-9]'
sh_cmd "echo 0 >$dev/timeout_ms" >/dev/null

# Unload with everything going on; what is left behind would run after it.
sh_cmd "echo 100 >$dev/duty; echo 1000 >$dev/timeout_ms; echo 1 >$dev/breathe" >/dev/null
before=$(threads)
sh_cmd 'rmmod breathe' >/dev/null
[[ $before == threads=1 && $(threads) == threads=0 ]] && ! loaded breathe &&
    result=ok || result=fail
report "$result" "unloading while breathing removes the thread"
writes=$(gpio_writes 1)
sh_cmd 'sleep 1.5' 30 >/dev/null
led_pin | expect "the LED is off after unload" '^pin=11$'
(($(gpio_writes 1) == writes && writes > 0)) && result=ok || result=fail
report "$result" "nothing writes to the pin after unload"

check_unload breathe
stop_boot
check_sources "$variant/driver"
exit "$status"
