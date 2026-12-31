#!/usr/bin/env bash
# Update and look up through /dev/lookup at the same time, and time both.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

limit_ms=1000

# within <requirement> <what>: the time that lookup-test run reports
within() {
    local ms
    ms=$(sed -nE "s/^$2: ([0-9]+) ms\$/\1/p" "$tmp/run")
    if [[ -n $ms ]] && ((ms <= limit_ms)); then
        report ok "$1"
    else
        report fail "$1 (${ms:-?} ms)"
    fi
}

boot
sh_cmd 'insmod /modules/lookup.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'lookup-test update 7 42; lookup-test get 7; lookup-test get 8' 30 >"$tmp/get"
[[ $(<"$tmp/get") == $'42\n0' ]] && result=ok || result=fail
report "$result" "a lookup returns what was stored"
sh_cmd 'lookup-test run' 90 >"$tmp/run"
expect "a lookup right after an update returns the new value" '^pass: every update is seen right after it$' <"$tmp/run"
expect "the statistics count every lookup and update" '^pass: the statistics count every call$' <"$tmp/run"
within "300 updates take $limit_ms ms or less" updates
within "500 lookups made meanwhile take $limit_ms ms or less" lookups
sh_cmd 'rmmod lookup' >/dev/null

check_unload lookup
stop_boot
check_sources "$variant/driver"
exit "$status"
