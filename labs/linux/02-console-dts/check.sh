#!/usr/bin/env bash
# Boot the shared kernel with this device tree and no console= argument.
set -euo pipefail

build=$1
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
dtb=$build/imx6ull-alientek-mini.dtb

# Without console=, only stdout-path says where the console is.
start_linux 'panic=-1' -nic none
wait_exit 30 || true
stop_qemu
expect "the console comes from stdout-path and shows the model" \
    'Machine model: ALIENTEK i\.MX6ULL Mini' <"$serial"
first=$(fdtget "$dtb" / compatible 2>/dev/null | cut -d ' ' -f 1 || true)
[[ $first == alientek,imx6ull-mini ]] && result=ok || result=fail
report "$result" "the first compatible string names this board"
expect "the kernel finds 512 MiB" 'Memory: [0-9]+K/524288K' <"$serial"
expect "it boots as far as mounting a root file system" 'Unable to mount root fs' <"$serial"
[[ ! -s $build/dtc.log ]] && result=ok || result=fail
report "$result" "dtc prints no warning"
exit "$status"
