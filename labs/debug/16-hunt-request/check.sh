#!/usr/bin/env bash
# Submit requests to /dev/request, in time and too slow.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

boot
sh_cmd 'insmod /modules/request.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'request-test submit 2000 400' 30 | expect "a short request is done" '^done after [0-9]+ ms$'
sh_cmd 'request-test steady 10' 90 >"$tmp/steady"
expect "for 10 s, no request of 2 ms with a limit of 400 ms fails" '^pass: none of the requests failed$' <"$tmp/steady"
grep '^fail' "$tmp/steady" >&2 || true
sh_cmd 'request-test late' 90 >"$tmp/late"
expect "a request of 1 s with a limit of 100 ms gives ETIMEDOUT after 100 to 300 ms, 20 times over 5 s" \
    '^pass: each times out after 100 to 300 ms$' <"$tmp/late"
grep '^fail' "$tmp/late" >&2 || true
sh_cmd 'rmmod request' >/dev/null

check_unload request
stop_boot
check_sources "$variant/driver"
exit "$status"
