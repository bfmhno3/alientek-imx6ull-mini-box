#!/usr/bin/env bash
# Run racy.ko on the x86 kernel with KCSAN and expect correct results and no
# report about the module.
# shellcheck disable=SC2016 # the guest's shell expands $i and $end
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

racy=/sys/kernel/debug/racy
# The first line of a report, with a function of the module in it
report_line='KCSAN: (data-race|assert).* racy_'

bootargs=log_buf_len=4M
boot_x86
sh_cmd 'insmod /modules/racy.ko; echo insmod=$?' 30 | expect "the module loads" '^insmod=0$'

sh_cmd "echo 10000 >$racy/run; cat $racy/stats" 120 |
    expect "10000 rounds give exact counts and no wrong message" \
        '^rounds=10000 hits=20000 errors=0 sent=10000 received=10000$'

# Ten seconds of runs, then look at what KCSAN had to say about the module.
sh_cmd "dmesg -c >/dev/null; end=\$((\$(date +%s) + 10)); n=0
    while [ \$(date +%s) -lt \$end ] && echo 2000 >$racy/run; do n=\$((n+1)); done
    echo runs=\$n; dmesg | sed 's/^\[[ 0-9.]*\] *//' | grep -E '$report_line' | sort | uniq -c; echo end" 180 >"$tmp/kcsan"
if grep -qE '^runs=[1-9]' "$tmp/kcsan" && grep -q '^end$' "$tmp/kcsan" && ! grep -qE "$report_line" "$tmp/kcsan"; then
    report ok "KCSAN reports nothing about the module in 10 s of runs"
else
    report fail "KCSAN reports nothing about the module in 10 s of runs"
    grep -E "$report_line" "$tmp/kcsan" | head -n 8 >&2 || true
fi

sh_cmd "rmmod racy; n=0; while [ \$n -lt 20 ] && insmod /modules/racy.ko && echo 100 >$racy/run && rmmod racy; do n=\$((n+1)); done; echo rounds=\$n" 120 |
    expect "loads and unloads 20 times" '^rounds=20$'
stop_boot
check_style "$variant/driver"
exit "$status"
