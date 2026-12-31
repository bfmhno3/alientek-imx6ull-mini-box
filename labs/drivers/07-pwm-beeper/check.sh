#!/usr/bin/env bash
# Drive the PWM through sysfs and watch its registers, then sound the buzzer and
# watch its pin.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

chip=/sys/class/pwm/pwmchip0
pwm=$chip/pwm0

# check <description> <command>...: ok if the command succeeds
check() {
    local what=$1
    shift
    if "$@"; then
        report ok "$what"
    else
        report fail "$what"
    fi
}

# last <offset>: the value of the latest write to the PWM register, or 0
last() {
    local value
    value=$(unimp_writes pwm0 "$1" | tail -n 1)
    echo "$((value))"
}

# writes <offset>: how many writes the PWM register has had
writes() {
    unimp_writes pwm0 "$1" | wc -l
}

# period_is <ns>: PWMPR and the prescaler give this period, within 1 %
# shellcheck disable=SC2329 # called through check
period_is() {
    local cr pr actual
    cr=$(last 0x0)
    pr=$(last 0x10)
    actual=$(((pr + 2) * ((cr >> 4 & 0xfff) + 1) * 1000000000 / rate))
    (((actual - $1) * 100 <= $1 && ($1 - actual) * 100 <= $1)) || {
        echo "    period is $actual ns (PWMCR $cr, PWMPR $pr, clock $rate Hz)" >&2
        return 1
    }
}

# quarter_duty: PWMSAR is a quarter of the period, within 1 %
# shellcheck disable=SC2329 # called through check
quarter_duty() {
    local sar counts
    sar=$(last 0xc)
    counts=$(($(last 0x10) + 2))
    (((4 * sar - counts) * 100 <= counts && (counts - 4 * sar) * 100 <= counts))
}

clock_count() {
    sh_cmd 'cat /sys/kernel/debug/clk/pwm1/clk_enable_count'
}

boot
sh_cmd 'insmod /modules/pwm_mini.ko; echo insmod=$?' |
    expect "pwm_mini loads" '^insmod=0$'
sh_cmd "basename \$(readlink $chip/device/driver)" |
    expect "pwm_mini drives the PWM" '^pwm-mini$'
rate=$(sh_cmd 'cat /sys/kernel/debug/clk/pwm1/clk_rate')
[[ $rate =~ ^[1-9][0-9]*$ ]] || rate=1

sh_cmd "echo 0 >$chip/export; echo 1000000 >$pwm/period; echo 250000 >$pwm/duty_cycle; echo 1 >$pwm/enable" >/dev/null
sh_cmd "cat $pwm/enable" | expect "1 ms with 25 % duty can be enabled" '^1$'
cr=$(last 0x0)
check "PWMCR enables the output, clocked by the per clock, not inverted" \
    test "$((cr & 0x000f0001))" -eq "$((0x00020001))"
check "PWMPR and the prescaler make a period of 1 ms" period_is 1000000
check "PWMSAR is 25 % of the period" quarter_duty
count=$(clock_count)
check "the clock is on while the output is enabled" test "${count:-0}" -gt 0

sh_cmd "echo inversed >$pwm/polarity" >/dev/null
cr=$(last 0x0)
check "inversed polarity sets the inversion bits" \
    test "$((cr & 0x000c0001))" -eq "$((0x00040001))"

sh_cmd "echo normal >$pwm/polarity; echo 2000000000 >$pwm/period" >/dev/null
check "a period of 2 s uses a larger prescaler" period_is 2000000000

pr_writes=$(writes 0x10)
sh_cmd "[ \$(cat $pwm/enable) = 1 ] && ! echo 20000000000 >$pwm/period 2>/dev/null && echo refused; cat $pwm/period" \
    >"$tmp/refused"
if [[ $(<"$tmp/refused") == $'refused\n2000000000' ]] && (($(writes 0x10) == pr_writes)); then
    report ok "a period of 20 s is refused and changes nothing"
else
    report fail "a period of 20 s is refused and changes nothing"
fi

# A period of 1 us is only some two dozen counts: PWMPR off by one or two shows.
sh_cmd "echo 0 >$pwm/duty_cycle; echo 1000 >$pwm/period" >/dev/null
check "PWMPR is the number of counts minus 2" period_is 1000

pr_writes=$(writes 0x10)
sh_cmd "[ \$(cat $pwm/enable) = 1 ] && ! echo 10 >$pwm/period 2>/dev/null && echo refused; cat $pwm/period" \
    >"$tmp/refused"
if [[ $(<"$tmp/refused") == $'refused\n1000' ]] && (($(writes 0x10) == pr_writes)); then
    report ok "a period of less than 2 counts is refused and changes nothing"
else
    report fail "a period of less than 2 counts is refused and changes nothing"
fi

cr_writes=$(writes 0x0)
sh_cmd "echo 0 >$pwm/enable" >/dev/null
cr=$(last 0x0)
if (($(writes 0x0) > cr_writes && (cr & 1) == 0)); then
    report ok "disabling clears the enable bit"
else
    report fail "disabling clears the enable bit"
fi
count=$(clock_count)
if (($(writes 0x0) > cr_writes)) && [[ $count == 0 ]]; then
    report ok "disabling turns the clock off"
else
    report fail "disabling turns the clock off"
fi

# Unexporting leaves the output running; removing the driver must not.
sh_cmd "echo 1 >$pwm/enable; echo 0 >$chip/unexport" >/dev/null
cr_writes=$(writes 0x0)
sh_cmd 'rmmod pwm_mini' >/dev/null
cr=$(last 0x0)
count=$(clock_count)
if (($(writes 0x0) > cr_writes && (cr & 1) == 0)) && [[ $count == 0 ]]; then
    report ok "removing the module stops the PWM and its clock"
else
    report fail "removing the module stops the PWM and its clock"
fi

# The buzzer sounds while GPIO5_IO01 is low.
# drive <command> <levels>: what the command makes of the pin
drive() {
    local before
    before=$(gpio_writes 5)
    sh_cmd "$1; sleep 0.5" >"$tmp/drive"
    [[ $(gpio_levels 5 1 "$before") == "$2" ]]
}

check "the buzzer is silent after probe" drive 'insmod /modules/beeper.ko' 1
loaded beeper && result=ok || result=fail
report "$result" "beeper loads"
check "SND_BELL sounds it" drive 'beep on' 0
expect "the buzzer offers SND_BELL and SND_TONE" \
    '^pass: the buzzer offers SND_BELL and SND_TONE$' <"$tmp/drive"
check "and silences it" drive 'beep off' 1
check "SND_TONE sounds it for the time asked and no longer" drive 'beep -t 1000 200' 01
drive 'beep on' 0 || true
check "removing the module silences a sounding buzzer" drive 'rmmod beeper' 1

check_unload pwm_mini beeper
stop_boot
check_sources "$variant/driver"
exit "$status"
