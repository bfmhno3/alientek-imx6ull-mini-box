#!/usr/bin/env bash
# Watch the beeper driver being bound, probed and used.
set -euo pipefail

build=$1
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

"$here/make-card.sh" "$tmp/card" "$build/u-boot.imx"
start_qemu "$tmp/card" -nic none -trace imx_gpio_write -D "$tmp/log"
prompt || true
# levels: the values of GPIO5_IO01 that were written so far, repeats dropped
levels() {
    sed -nE 's/.*gpio4:\[DR\] <- (0x[0-9a-f]+).*/\1/p' "$tmp/log" | tail -n "+$((${1:-0} + 1))" |
        awk '{ bit = int(strtonum($1) / 2) % 2; if (bit != last) printf "%d", bit; last = bit } BEGIN { last = -1 }'
}
cmd 'dm tree' | expect "the driver is bound to the node, but not probed" ' sound .*\[   \]   gpio_beeper +.*beeper'
cmd 'sound init' >/dev/null
[[ $(levels) == 1 || $(levels) == 01 && $(cmd 'gpio status gpio5_1') == *'output: 1'* ]] && result=ok || result=fail
report "$result" "probing leaves the beeper silent"
cmd 'dm tree' | expect "using the device probes it" ' sound .*\[ \+ \]   gpio_beeper +.*beeper'
before=$(grep -c 'gpio4:\[DR\]' "$tmp/log" || true)
cmd 'sound play 200' >"$tmp/play"
grep -q 'failed' "$tmp/play" && result=fail || result=ok
[[ $(levels "$before") == 01 ]] || result=fail
report "$result" "a beep pulls GPIO5_IO01 low, then releases it"
[[ $(reg 0229000c) == 00000005 ]] && result=ok || result=fail
report "$result" "the pad SNVS_TAMPER1 is a GPIO"
stop_qemu
exit "$status"
