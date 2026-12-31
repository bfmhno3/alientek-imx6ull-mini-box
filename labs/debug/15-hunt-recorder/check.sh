#!/usr/bin/env bash
# Write and read /dev/recorder, then write many times and watch the memory.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# free_kb: the free memory of the guest. MemFree leaves out the pages that the
# per-CPU lists hold, and those can be many after a burst of allocations.
free_kb() {
    sh_cmd 'cat /proc/meminfo /proc/zoneinfo' |
        awk '/^MemFree:/ { free = $2 } $1 == "count:" { cached += $2 * 4 }
            END { if (free) print free + cached }'
}

boot
sh_cmd 'insmod /modules/recorder.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'recorder-test check' 60 >"$tmp/check"
expect "what was written reads back" '^pass: what was written reads back$' <"$tmp/check"
expect "of a 64 KiB write exactly the first 32 KiB are kept" '^pass: of a long write the first 32 KiB are kept$' <"$tmp/check"

before=$(free_kb)
sh_cmd 'recorder-test fill 2000' 90 | expect "2000 writes of 64 KiB succeed" '^pass: wrote 2000 times$'
after=$(free_kb)
if [[ -n $before && -n $after ]] && ((before - after <= 8192)); then
    report ok "after them, at most 8 MiB less memory is free"
else
    report fail "after them, at most 8 MiB less memory is free ($((${before:-0} - ${after:-0})) kB)"
fi
sh_cmd 'rmmod recorder' >/dev/null

check_unload recorder
stop_boot
check_sources "$variant/driver"
exit "$status"
