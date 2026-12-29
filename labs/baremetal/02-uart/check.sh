#!/usr/bin/env bash
# Run the program in QEMU, watch the registers it writes and talk to it.
set -euo pipefail

build=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# shellcheck source=labs/baremetal/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

mkfifo "$tmp/in"
run_qemu 3 -serial stdio -monitor none -kernel "$build/uart.elf" \
    -d unimp -trace imx_serial_write -trace ccm_write_reg -D "$tmp/log" \
    <"$tmp/in" >"$tmp/serial" &
exec 3>"$tmp/in"
if wait_for '> ' "$tmp/serial" 2; then
    printf 'abc\r' >&3
    wait_for 'you typed: ' "$tmp/serial" 1 || true
fi
wait
exec 3>&-
out=$(tr -d '\r' <"$tmp/serial")

# pad_write <offset> <value>: was this written to the IOMUXC?
pad_write() {
    grep -qE "iomuxc: .*write.*offset $1, value $2\)" "$tmp/log" && echo ok || echo fail
}
report "$(pad_write 0x084 '0x0+')" "UART1_TX_DATA pad is muxed to UART1 (ALT0)"
report "$(pad_write 0x088 '0x0+')" "UART1_RX_DATA pad is muxed to UART1 (ALT0)"
report "$(pad_write 0x624 '0x0*3')" "UART1 receiver is fed from the RX_DATA pad"

# The trace prints register offsets in decimal after "0x".
# last_write <offset>: value of the last write to that UART1 register
last_write() {
    sed -nE "s/.*imx_serial_write .*0x$1[^0-9a-f].*(0x[0-9a-f]+).*/\1/p" "$tmp/log" | tail -n 1
}
ufcr=$(last_write 144)
ubir=$(last_write 164)
ubmr=$(last_write 168)
baud=0
if [[ -n $ufcr && -n $ubir && -n $ubmr ]]; then
    # RFDIV (UFCR bits 9:7) 0..5 divides by 6..1, 6 divides by 7.
    rfdiv=$((ufcr >> 7 & 7))
    ((rfdiv == 6)) && div=7 || div=$((6 - rfdiv))
    ((div > 0)) && baud=$((80000000 * (ubir + 1) / div / (16 * (ubmr + 1))))
fi
((baud >= 114048 && baud <= 116352)) && result=ok || result=fail
report "$result" "baud rate is 115200 +-1 % from an 80 MHz root (got $baud)"

# has_line <line>: did the program print exactly this line?
has_line() {
    grep -qxF -- "$1" <<<"$out" && echo ok || echo fail
}
report "$(has_line 'arm 396000000')" "ARM clock is 396 MHz"
report "$(has_line 'perclk 24000000')" "PERCLK is 24 MHz"
report "$(has_line 'uart 80000000')" "UART root clock is 80 MHz"
expected='printf: [A] [hello] [-42] [-2147483648] [4294967295] [beef] [0000002a] [   -7] [0x00908000] [%]'
report "$(has_line "$expected")" "printf formats every conversion correctly"
grep -qF 'you typed: abc' <<<"$out" && result=ok || result=fail
report "$result" "a line typed on the console is echoed back"
exit "$status"
