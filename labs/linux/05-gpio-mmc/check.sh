#!/usr/bin/env bash
# Try the LED, the button and the card in QEMU, and look at what the kernel does
# to the pads. QEMU cannot put an eMMC on USDHC2: a second boot with a changed
# device tree shows that the controller works.
set -euo pipefail

build=$1
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
dtb=$build/imx6ull-alientek-mini.dtb
initrd=$build/initramfs.cpio.gz
emmc=/soc/bus@2100000/mmc@2194000

# A card with one FAT file system and a file that takes many blocks
head -c 5000000 /dev/urandom >"$tmp/hello.bin"
sum=$(md5sum <"$tmp/hello.bin")
truncate -s 64M "$tmp/card" "$tmp/card2"
MTOOLS_SKIP_CHECK=1 mformat -i "$tmp/card" ::
MTOOLS_SKIP_CHECK=1 mcopy -i "$tmp/card" "$tmp/hello.bin" ::

start_linux 'console=ttymxc0,115200' -nic none -drive "file=$tmp/card,if=sd,format=raw" \
    -d unimp -D "$tmp/log"
shell_ready || true
led=/sys/class/leds/red:heartbeat
sh_cmd "cat $led/trigger" | expect "the red LED beats by default" '\[heartbeat\]'
# GPIO1_DR, bit 3: 0 lights the LED
sh_cmd "echo none >$led/trigger; echo 1 >$led/brightness" >/dev/null
on=$(sh_cmd 'devmem 0x0209c000' | grep -oE '0x[0-9A-F]+' || true)
sh_cmd "echo 0 >$led/brightness" >/dev/null
off=$(sh_cmd 'devmem 0x0209c000' | grep -oE '0x[0-9A-F]+' || true)
[[ -n $on && -n $off ]] && ((! (on & 8) && (off & 8))) && result=ok || result=fail
report "$result" "the LED is on when GPIO1_IO03 is low"
sh_cmd 'cat /proc/bus/input/devices' | expect "there is an input device for the button" 'Name="gpio-keys"'
sh_cmd 'cat /sys/kernel/debug/gpio' | expect "KEY0 is GPIO1_IO18" 'gpio-18 .*\|KEY0 '
sh_cmd 'mkdir /mnt; mount -o ro /dev/mmcblk0 /mnt; md5sum </mnt/hello.bin' 30 |
    expect "a file on the card is read intact" "^$sum"
stop_qemu

# The pad of GPIO1_IO19: PKE, PUE and any PUS value but "pull down"
pad=$(sed -nE 's/^iomuxc: .*write.*offset 0x31c, value (0x[0-9a-f]+)\).*/\1/p' "$tmp/log" | tail -n 1)
(((${pad:-0} & 0x3000) == 0x3000 && (${pad:-0} & 0xc000) != 0)) && result=ok || result=fail
report "$result" "card detect has its pull-up on: the board has none"

# property <name> <value>: of the eMMC node; an empty property reads as ""
property() {
    local value
    value=$(fdtget "$dtb" "$emmc" "$1" 2>/dev/null) && [[ $value == "$2" ]]
}
property status okay && property bus-width 8 && property non-removable "" &&
    property no-1-8-v "" && property no-sd "" && property no-sdio "" &&
    result=ok || result=fail
report "$result" "device tree: the eMMC has 8 lines and is nothing but an eMMC"

# Without no-sd, the controller accepts the only kind of card QEMU can offer.
cp "$dtb" "$tmp/sd.dtb"
fdtput -d "$tmp/sd.dtb" "$emmc" no-sd 2>/dev/null || true
dtb=$tmp/sd.dtb
start_linux 'console=ttymxc0,115200' -nic none -drive "file=$tmp/card,if=sd,format=raw" \
    -drive "file=$tmp/card2,if=sd,format=raw"
shell_ready || true
sh_cmd 'sleep 2; test -b /dev/mmcblk1 && echo yes' | expect "USDHC2 is mmcblk1 and finds a card" '^yes$'
stop_qemu
exit "$status"
