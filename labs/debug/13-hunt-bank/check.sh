#!/usr/bin/env bash
# Move money through /dev/bank, alone and from four processes at once.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

boot
sh_cmd 'insmod /modules/bank.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'bank-test one' 30 >"$tmp/one"
expect "a transfer moves the amount from one account to the other" '^pass: a transfer moves the amount$' <"$tmp/one"
expect "a transfer of more than the balance gives ENOSPC" '^pass: more than the balance is refused$' <"$tmp/one"
sh_cmd 'bank-test run' 90 >"$tmp/run"
expect "4 processes with 300 transfers each: the total stays the same" '^pass: the total is unchanged$' <"$tmp/run"
expect "4 processes with 300 transfers each: no balance goes below zero" '^pass: no balance is below zero$' <"$tmp/run"
grep '^fail' "$tmp/run" >&2 || true
sh_cmd 'rmmod bank' >/dev/null

check_unload bank
stop_boot
check_sources "$variant/driver"
exit "$status"
