#!/usr/bin/env bash
# Compare the two timers with each other and with the host clock.
set -euo pipefail

build=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# shellcheck source=labs/baremetal/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

: >"$tmp/serial"
run_qemu 7 -serial "file:$tmp/serial" -monitor none -kernel "$build/timer.elf" &
elapsed=0
if wait_for '^uptime 1' "$tmp/serial" 4; then
    first=$(date +%s%3N)
    if wait_for '^uptime 4' "$tmp/serial" 5; then
        elapsed=$(($(date +%s%3N) - first))
    fi
fi
wait
out=$(tr -d '\r' <"$tmp/serial")

us=$(sed -nE 's/^100 ticks = ([0-9]+) us$/\1/p' <<<"$out")
((${us:-0} >= 990000 && ${us:-0} <= 1010000)) && result=ok || result=fail
report "$result" "100 ticks last 1 s by the GPT (got ${us:-nothing} us)"

count=$(sed -nE 's/^delay 500000 = ([0-9]+) ticks$/\1/p' <<<"$out")
((${count:-0} >= 49 && ${count:-0} <= 51)) && result=ok || result=fail
report "$result" "delay_us(500000) lasts 50 ticks (got ${count:-nothing})"

((elapsed >= 2500 && elapsed <= 3500)) && result=ok || result=fail
report "$result" "three seconds of uptime take three host seconds (got $elapsed ms)"
exit "$status"
