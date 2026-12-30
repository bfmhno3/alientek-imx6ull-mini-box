#!/usr/bin/env bash
# Use the network and a USB stick in QEMU, whose PHY is also at address 1 of
# ENET2, and watch what the kernel does to the PHY's reset pin.
set -euo pipefail

build=$1
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
dtb=$build/imx6ull-alientek-mini.dtb
initrd=$build/initramfs.cpio.gz

head -c 3000000 /dev/urandom >"$tmp/hello.bin"
sum=$(md5sum <"$tmp/hello.bin")
truncate -s 64M "$tmp/usb"
MTOOLS_SKIP_CHECK=1 mformat -i "$tmp/usb" ::
MTOOLS_SKIP_CHECK=1 mcopy -i "$tmp/usb" "$tmp/hello.bin" ::

# The second network card is the one on ENET2.
start_linux 'console=ttymxc0,115200 ip=:::::eth0:dhcp' -nic user -nic user \
    -drive "file=$tmp/usb,if=none,id=stick,format=raw" \
    -device usb-storage,bus=usb-bus.1,drive=stick \
    -D "$tmp/log" -trace imx_gpio_write
shell_ready || true
sh_cmd 'ip addr show eth0' | expect "the kernel gets an address by DHCP" 'inet 10\.0\.2\.15/'
sh_cmd 'ping -c 1 -W 5 10.0.2.2' 20 | expect "the host answers a ping" ' 1 packets received'
sh_cmd 'echo /sys/bus/mdio_bus/devices/*' | expect "the PHY has address 1" 'ethernet-[0-9]+:01( |$)'
# The disk shows up a while after the device.
sh_cmd 'for i in 1 2 3 4 5 6 7 8 9 10; do test -b /dev/sda && break; sleep 1; done' 20 >/dev/null
sh_cmd 'mkdir /mnt; mount -o ro /dev/sda /mnt; md5sum </mnt/hello.bin' 30 |
    expect "a file on a USB stick is read intact" "^$sum"
sh_cmd 'grep GPIO1_IO00 /sys/kernel/debug/pinctrl/20e0000.pinctrl/pinmux-pins' |
    expect "the OTG controller has its ID pin" '2184000\.usb'
stop_qemu

role=$(fdtget "$dtb" /soc/bus@2100000/usb@2184000 dr_mode 2>/dev/null || true)
[[ $role == otg ]] && result=ok || result=fail
report "$result" "device tree: the OTG socket can be host or device"
# GPIO5_DR, bit 8: low, then high
sed -nE 's/.*gpio4:\[DR\] <- (0x[0-9a-f]+).*/\1/p' "$tmp/log" |
    awk '{ bit = int(strtonum($1) / 256) % 2; if (!bit) low = 1; else if (low) done = 1 } END { exit !done }' &&
    result=ok || result=fail
report "$result" "GPIO5_IO08 resets the PHY"
exit "$status"
