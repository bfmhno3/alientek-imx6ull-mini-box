#!/usr/bin/env bash
# Use the network in QEMU, whose PHY is also at address 1 of ENET2, and watch
# what U-Boot does to the PHY, its reset pin and the reference clock.
set -euo pipefail

build=$1
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
dtb=$build/out/dts/dt.dtb

mkdir "$tmp/tftp"
head -c 100000 /dev/urandom >"$tmp/tftp/hello.bin"
crc=$(gzip -c "$tmp/tftp/hello.bin" | tail -c 8 | od -A n -t x4 -N 4 | tr -d ' ')
"$here/make-card.sh" "$tmp/card" "$build/u-boot.imx"
start_qemu "$tmp/card" -nic user -nic "user,tftp=$tmp/tftp" -d unimp -D "$tmp/log" \
    -trace lan9118_phy_write -trace imx_gpio_write
prompt || true
cmd 'setenv autoload no; dhcp' 20 | expect "DHCP gets an address" 'client bound to address'
cmd 'ping 10.0.2.2' 20 | expect "the host answers a ping" 'is alive'
cmd 'tftpboot 82000000 hello.bin' 20 >/dev/null
cmd 'crc32 82000000 186a0' | expect "TFTP transfers a file intact" "==> $crc"
mux=$(reg 02290028)
stop_qemu

# property <node> <name>
property() {
    fdtget "$dtb" "$1" "$2" 2>/dev/null || true
}
mac=$(property /aliases ethernet1)
phy=$mac/mdio/$(fdtget -l "$dtb" "$mac/mdio" 2>/dev/null | head -n 1 || true)
[[ $(property "$phy" reg) == 1 ]] && result=ok || result=fail
report "$result" "device tree: the PHY has address 1"
# Datasheet: at least 10 ms low, then 150 ms before the first access
low=$(property "$phy" reset-assert-us) high=$(property "$phy" reset-deassert-us)
((${low:-0} >= 10000 && ${high:-0} >= 150000)) && result=ok || result=fail
report "$result" "device tree: the PHY is reset for 10 ms and gets 150 ms to start"
[[ $mux == 00000005 ]] && result=ok || result=fail
report "$result" "the reset pad SNVS_TAMPER8 is a GPIO"
# GPIO5_DR, bit 8: low, then high
sed -nE 's/.*gpio4:\[DR\] <- (0x[0-9a-f]+).*/\1/p' "$tmp/log" |
    awk '{ bit = int(strtonum($1) / 256) % 2; if (!bit) low = 1; else if (low) done = 1 } END { exit !done }' &&
    result=ok || result=fail
report "$result" "GPIO5_IO08 resets the PHY"
# GPR1: bit 18 sends the 50 MHz clock out, bit 14 clear selects the internal one
value=$(sed -nE 's/^iomuxc_gpr: .*write.*offset 0x04, value (0x[0-9a-f]+)\).*/\1/p' "$tmp/log" | tail -n 1)
(((${value:-0} & 0x44000) == 0x40000)) && result=ok || result=fail
report "$result" "the SoC drives the 50 MHz reference clock"
# Register 31 selects the page on this PHY. QEMU prints value and register swapped.
grep -qE 'lan9118_phy_write.*<- 0x001f' "$tmp/log" && result=fail || result=ok
report "$result" "nothing writes the EVK's setting to PHY register 31"
grep -q '^CONFIG_PHY_REALTEK=y' "$build/out/.config" && result=ok || result=fail
report "$result" "the driver for PHY ID 0x001cc816 is built in"
exit "$status"
