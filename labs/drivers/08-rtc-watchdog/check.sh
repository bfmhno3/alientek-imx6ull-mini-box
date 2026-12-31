#!/usr/bin/env bash
# Set the clock and an alarm, then let the watchdog reset the board, once by
# starving it and once through `reboot`. A reset ends QEMU, so this boots thrice.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

rtc=/sys/class/rtc/rtc0
dog=/sys/class/watchdog/watchdog0
# 2030-03-17, far enough from 1970 to need both halves of the counter
epoch=1900000000

# number <command>: what it prints if that is a number, or else 0
number() {
    local value
    value=$(sh_cmd "$1")
    [[ $value =~ ^[0-9]+$ ]] || value=0
    echo "$value"
}

# between <description> <value> <lowest> <highest>
between() {
    if (($2 >= $3 && $2 <= $4)); then
        report ok "$1"
    else
        echo "    got $2, expected $3 to $4" >&2
        report fail "$1"
    fi
}

# snvs_writes <offset>: the values written to a register of the SNVS
snvs_writes() {
    local offset
    offset=$(printf '%08x' "$1")
    sed -nE "s/.*SNVS write: offset 0x$offset value (0x[0-9a-f]+) .*/\1/p" "$tmp/log"
}

# wcr_writes: the values written to the watchdog's control register
wcr_writes() {
    sed -nE 's/.*imx2_wdt_write \[0x0\] <- (0x[0-9a-f]+).*/\1/p' "$tmp/log"
}

# The real-time clock
boot -trace imx7_snvs_write
sh_cmd 'insmod /modules/rtc_mini.ko; echo insmod=$?' |
    expect "rtc_mini loads" '^insmod=0$'
sh_cmd "cat $rtc/name" | expect "there is an rtc0 of rtc_mini" '^rtc-mini '
sh_cmd "date -u -s @$epoch >/dev/null; hwclock -w -u; echo set=\$?" |
    expect "hwclock sets the clock" '^set=0$'
between "the clock keeps the time that was set" \
    "$(number "cat $rtc/since_epoch")" "$epoch" "$((epoch + 10))"
# Bits 46:32 of the counter: the seconds shifted left by 15, then right by 32
msb=$(snvs_writes 0x50 | tail -n 1)
between "the seconds went into both counter registers" \
    "$((${msb:-0}))" "$((epoch >> 17))" "$((epoch >> 17))"
sh_cmd "date -u -s @1000000000 >/dev/null; hwclock -s -u" >/dev/null
between "hwclock reads it back" \
    "$(number 'date -u +%s')" "$epoch" "$((epoch + 20))"
before=$(number "cat $rtc/since_epoch")
sh_cmd 'sleep 3' >/dev/null
after=$(number "cat $rtc/since_epoch")
between "the time advances" "$((after - before))" 2 8
sh_cmd 'rmmod rtc_mini; insmod /modules/rtc_mini.ko && echo reloaded' |
    expect "rtc_mini can be reloaded" '^reloaded$'
between "the time survives reloading the module" \
    "$(number "cat $rtc/since_epoch")" "$((after > epoch ? after : epoch))" "$((after + 20))"

now=$(number "cat $rtc/since_epoch")
sh_cmd "[ -e $rtc/wakealarm ] && echo +100 >$rtc/wakealarm; echo alarm=\$?" |
    expect "an alarm can be set" '^alarm=0$'
alarm=$(snvs_writes 0x58 | tail -n 1)
between "the alarm time is written to LPTAR" \
    "$((${alarm:-0}))" "$((now + 100))" "$((now + 105))"
lpcr=$(snvs_writes 0x38 | tail -n 1)
between "LPCR enables the alarm and leaves the counter running" \
    "$((${lpcr:-0} & 3))" 3 3
writes=$(snvs_writes 0x38 | wc -l)
sh_cmd "[ -e $rtc/wakealarm ] && echo 0 >$rtc/wakealarm" >/dev/null
lpcr=$(snvs_writes 0x38 | tail -n 1)
if (($(snvs_writes 0x38 | wc -l) > writes && (${lpcr:-0} & 3) == 1)); then
    report ok "cancelling it disables the alarm"
else
    report fail "cancelling it disables the alarm"
fi

# The watchdog is loaded and unloaded here but never started.
check_unload rtc_mini wdt_mini
stop_boot

# The watchdog, fed and then starved
boot -trace imx2_wdt_write
sh_cmd 'insmod /modules/wdt_mini.ko; echo insmod=$?' |
    expect "wdt_mini loads" '^insmod=0$'
sh_cmd "cat $dog/identity" | expect "there is a watchdog0 of wdt_mini" '^wdt-mini$'
sh_cmd "cat $dog/timeout" | expect "the time-out is 60 s by default" '^60$'
# Kernel messages go to the console again: the pretimeout one arrives shortly
# before the reset.
sh_cmd 'dmesg -n 8; wdt-test & :' >/dev/null
wait_for 'the pretimeout can be set|fail: ' "$serial" 20 || true
sh_cmd "echo \$(cat $dog/timeout $dog/pretimeout)" |
    expect "sysfs shows a time-out of 8 s and a pretimeout of 2 s" '^8 2$'
wait_for 'fed for longer than the time-out|fail: open' "$serial" 30 || true
sh_cmd 'rmmod wdt_mini' >/dev/null
loaded wdt_mini && result=ok || result=fail
report "$result" "a started watchdog keeps its module loaded"
wait_for 'starving: |fail: ' "$serial" 30 || true
ended=fail
if grep -q 'starving: ' "$serial" && wait_exit 30; then
    ended=ok
fi
tr -d '\r' <"$serial" >"$tmp/test"
while read -r what; do
    expect "$what" "pass: $what\$" <"$tmp/test"
done <<'END'
a time-out longer than the hardware's is accepted
the time-out can be set
the pretimeout can be set
fed for longer than the time-out
alive after a magic close
the watchdog can be opened again
END
report "$ended" "closed without \"V\" and no longer fed, the watchdog resets the board"
expect "the pretimeout interrupt is reported first" \
    'watchdog0: pretimeout event' <"$tmp/test"
wcr_writes >"$tmp/wcr"
# WT, bits 15:8, counts half seconds from 0: 128 s is 0xff, 8 s is 0x0f.
if grep -q '^0xff[0-9a-f][0-9a-f]$' "$tmp/wcr" && grep -q '^0xf[0-9a-f][0-9a-f]$' "$tmp/wcr"; then
    report ok "WCR holds 128 s for a longer time-out and then 8 s"
else
    report fail "WCR holds 128 s for a longer time-out and then 8 s"
fi
# WIE and 2 s in half seconds
expect "WICR enables the interrupt 2 s early" 'imx2_wdt_write \[0x6\] <- 0x8004$' <"$tmp/log"
if [[ $ended == ok ]] && ! grep -E '\b(BUG|Oops)\b|WARNING: |circular locking' "$tmp/test" >&2; then
    report ok "no complaints while the watchdog ran"
else
    report fail "no complaints while the watchdog ran"
fi
stop_boot

# reboot, which needs a restart handler: the watchdog is the only one there is
boot -trace imx2_wdt_write
sh_cmd 'insmod /modules/wdt_mini.ko' >/dev/null
printf 'reboot -f\r' >&3
rebooted=fail
if wait_exit 20 && [[ $(wcr_writes | tail -n 1) == 0x14 ]]; then
    rebooted=ok
fi
report "$rebooted" "reboot resets the board through WDOG_B"
stop_boot

check_sources "$variant/driver"
exit "$status"
