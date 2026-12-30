#!/usr/bin/env bash
# Boot the port and try the console, the card, the LED and the button.
set -euo pipefail

build=$1
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

head -c 20000 /dev/urandom >"$tmp/hello.bin"
crc=$(gzip -c "$tmp/hello.bin" | tail -c 8 | od -A n -t x4 -N 4 | tr -d ' ')
"$here/make-card.sh" "$tmp/card" "$build/u-boot.imx" "$tmp/hello.bin"
start_qemu "$tmp/card" -nic none -d unimp -D "$tmp/log"
prompt || true
expect "the console works and shows the model" '^Model: ALIENTEK i\.MX6ULL Mini' <"$serial"
expect "U-Boot finds 512 MiB" '^DRAM: +512 MiB' <"$serial"
if (($(prompts) == 0)); then
    report fail "there is a command line"
    exit "$status"
fi
devices=$(cmd 'mmc list' | grep -c '^FSL_SDHC' || true)
((devices == 1)) && result=ok || result=fail
report "$result" "the microSD card is the only storage device: the eMMC is out of reach"
cmd 'load mmc 0:1 82000000 hello.bin' >/dev/null
cmd 'crc32 82000000 4e20' | expect "a file on the card can be read" "==> $crc"
# GPIO1_DR, bit 3: 0 lights the LED
cmd 'led user on' >/dev/null
value=$(reg 0209c000)
[[ -n $value ]] && ((! (16#$value & 8))) && result=ok || result=fail
cmd 'led user off' >/dev/null
value=$(reg 0209c000)
[[ -n $value ]] && ((16#$value & 8)) || result=fail
report "$result" "the LED is on when GPIO1_IO03 is low"
# QEMU reads the pin as 0, which is "pressed" for an active-low key.
cmd 'button KEY0' | expect "KEY0 is pressed when its pin is low" '^on'
cmd 'gpio status -a' >"$tmp/gpio"
expect "KEY0 is GPIO1_IO18" '^GPIO1_18: input: .*key-0\.gpios' <"$tmp/gpio"
expect "card detect is GPIO1_IO19" '^GPIO1_19: input: .*cd-gpios' <"$tmp/gpio"
# The pad of GPIO1_IO19: PKE, PUE and any PUS value but "pull down"
pad=$(sed -nE 's/^iomuxc: .*write.*offset 0x31c, value (0x[0-9a-f]+)\).*/\1/p' "$tmp/log" | tail -n 1)
(((${pad:-0} & 0x3000) == 0x3000 && (${pad:-0} & 0xc000) != 0)) && result=ok || result=fail
report "$result" "card detect has its pull-up on: the board has none"
stop_qemu
exit "$status"
