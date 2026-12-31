#!/usr/bin/env bash
# Post and flush on /dev/postbox, then load and unload the module.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

boot
sh_cmd 'insmod /modules/postbox.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'postbox-test post hello; sleep 1; postbox-test flush; postbox-test stats' 20 |
    expect "a message is delivered, and flushing an empty queue returns" '^posted 1 delivered 1$'
sh_cmd 'postbox-test run' 30 >"$tmp/run"
expect "50 times: post 8 messages and flush, all within 10 s" '^pass: all rounds finish within 10 s$' <"$tmp/run"
expect "when flush returns, everything posted has been delivered" '^pass: every flush finds everything delivered$' <"$tmp/run"
sh_cmd 'rmmod postbox' >/dev/null

check_unload postbox
stop_boot
check_sources "$variant/driver"
exit "$status"
