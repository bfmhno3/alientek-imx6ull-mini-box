#!/usr/bin/env bash
# Verify the results of /dev/scan, run the profile script, compare answers.txt
# and time scan-test bench.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# Original: about 20 times this. With only one of the two hot spots fixed: more
# than twice this. Fixed: a fifth of it or less.
limit_ms=300

boot
sh_cmd 'insmod /modules/scan.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
script_check 'scan-test verify' "the results are the same as the reference's" '^pass: the results are right$'
sh_cmd '/bin/profile' 180 >"$tmp/profile"
if grep -qE '(^|[^a-z_])scan_[a-z]+' "$tmp/profile" && grep -q 'Samples:' "$tmp/profile"; then
    report ok "profile prints a report with the driver's functions"
else
    report fail "profile prints a report with the driver's functions"
fi
answer first_hot scan_fold
answer second_hot scan_lookup

ms=$(sh_cmd 'scan-test bench' 120 | sed -nE 's/^bench: ([0-9]+) ms$/\1/p')
if [[ -n $ms ]] && ((ms <= limit_ms)); then
    report ok "scan-test bench takes $limit_ms ms or less"
else
    report fail "scan-test bench takes $limit_ms ms or less (it took ${ms:-?} ms)"
fi
sh_cmd 'rmmod scan' >/dev/null

check_unload scan
stop_boot
check_sources "$variant/driver"
exit "$status"
