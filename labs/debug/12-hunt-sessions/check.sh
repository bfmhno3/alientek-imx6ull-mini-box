#!/usr/bin/env bash
# Start sessions, let them expire or close them first, then load and unload.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

boot
sh_cmd 'insmod /modules/sessions.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'sessions-test cancel' 90 |
    expect "a running session can be closed" '^pass: sessions can be closed while they run$'
sh_cmd 'sessions-test run' 90 |
    expect "100 times: start, a refused second start and expiry leave the session intact" \
        '^pass: all sessions read back as they should$'
# What a session does wrong may only show when it is over.
sh_cmd 'sleep 1' >/dev/null
sh_cmd 'dmesg; echo end' 30 >"$tmp/log-run"
if grep -q '^end$' "$tmp/log-run" && ! grep -qE '\b(BUG|WARNING|Oops)\b|refcount_t' "$tmp/log-run"; then
    report ok "the kernel reports nothing while sessions come and go"
else
    report fail "the kernel reports nothing while sessions come and go"
fi
sh_cmd 'rmmod sessions' >/dev/null

check_unload sessions
stop_boot
check_sources "$variant/driver"
exit "$status"
