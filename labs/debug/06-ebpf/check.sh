#!/usr/bin/env bash
# Run readlat while two programs read /dev/slowdev0 and 1, and compare what it
# prints with what the driver counted.
# shellcheck disable=SC2016 # the guest's shell expands $n and $tracer
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# result <requirement> <command>...: ok if the command succeeds
result() {
    local what=$1
    shift
    if "$@"; then
        report ok "$what"
    else
        report fail "$what"
    fi
}

# total <minor>: the reads that the histograms of this minor count
total() {
    sed -nE "s/^hist minor=$1 low_us=[0-9]+ count=([0-9]+)\$/\1/p" "$tmp/out" |
        awk '{ sum += $1 } END { print sum + 0 }'
}

# slow_slots <minor>: the reads of this minor in the slots from 65 ms up
slow_slots() {
    sed -nE "s/^hist minor=$1 low_us=([0-9]+) count=([0-9]+)\$/\1 \2/p" "$tmp/out" |
        awk '$1 >= 65536 { sum += $2 } END { print sum + 0 }'
}

boot
sh_cmd 'insmod /modules/slowdev.ko; echo insmod=$?' | expect "slowdev.ko loads" '^insmod=0$'
sh_cmd 'test -s /sys/kernel/btf/vmlinux && echo yes' | expect "the kernel has its BTF" '^yes$'

sh_cmd 'mkdir -p /tmp; readlat -t 60000 -d 12 >/tmp/readlat.out 2>/tmp/readlat.err & tracer=$!
    n=0; while ! grep -q ready /tmp/readlat.out 2>/dev/null && kill -0 $tracer 2>/dev/null && [ $n -lt 300 ]; do sleep 0.2; n=$((n+1)); done
    cat /tmp/readlat.err' 90 >"$tmp/err"
sh_cmd 'slow-reader 0 100 reader0; slow-reader 1 80 reader1' 30 >"$tmp/readers"
sh_cmd 'wait $tracer; echo status=$?' 60 | expect "readlat loads, attaches and ends after the time given" '^status=0$' ||
    true
sh_cmd 'cat /tmp/readlat.out' 30 >"$tmp/out"
((status == 0)) || head -n 20 "$tmp/err" >&2

pid=$(sed -nE 's/^reader1 pid=([0-9]+) .*/\1/p' "$tmp/readers")
slow=$(sh_cmd 'cat /sys/kernel/debug/slowdev/stats' | sed -nE 's/^minor=1 reads=[0-9]+ slow=([0-9]+)$/\1/p')
result "the histograms of minor 0 count its 100 reads" test "$(total 0)" == 100
result "the histograms of minor 1 count its 80 reads" test "$(total 1)" == 80
result "the slow peak is all from minor 1" \
    test "$(slow_slots 0)" == 0 -a "$(slow_slots 1)" == "${slow:-none}"
events=$(grep -cE '^slow ' "$tmp/out" || true)
ours=$(grep -cE "^slow comm=reader1 pid=$pid minor=1 us=[0-9]+\$" "$tmp/out" || true)
result "there is an event for each slow read" test "$events" == "${slow:-none}"
result "the events name the process that was slow" test "${slow:-0}" -gt 0 -a "$ours" == "${slow:-none}"
sh_cmd 'cat /sys/kernel/debug/kprobes/list; echo end' | expect "no probe is left when readlat has ended" '^end$'
sh_cmd 'rmmod slowdev' >/dev/null

check_unload slowdev
stop_boot
exit "$status"
