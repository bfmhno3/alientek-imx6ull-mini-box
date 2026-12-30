#!/usr/bin/env bash
# The trimmed kernel has to be small and still do what the earlier labs did.
set -euo pipefail

# make -C needs an absolute O=
build=$(realpath "$1")
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
zimage=$build/out/arch/arm/boot/zImage
limit=$(<"$(dirname "$0")/limit")

size=$(stat -c %s "$zimage")
((size <= limit)) && result=ok || result=fail
report "$result" "zImage is at most $limit bytes (it has $size)"

config=$build/../configs/imx6ull_alientek_mini_defconfig
[[ -f $config ]] || config=$repo/bsp/linux/configs/imx6ull_alientek_mini_defconfig
make -C "$repo/src/linux-6.18.71" O="$build/out" ARCH=arm CROSS_COMPILE=arm-none-eabi- \
    savedefconfig >/dev/null
cmp -s "$config" "$build/out/defconfig" && result=ok || result=fail
report "$result" "the defconfig is minimal: savedefconfig reproduces it"

cp --sparse=always "$build/qemu-card.img" "$tmp/card"
head -c 3000000 /dev/urandom >"$tmp/hello.bin"
sum=$(md5sum <"$tmp/hello.bin")
truncate -s 64M "$tmp/usb"
MTOOLS_SKIP_CHECK=1 mformat -i "$tmp/usb" ::
MTOOLS_SKIP_CHECK=1 mcopy -i "$tmp/usb" "$tmp/hello.bin" ::

start_linux 'console=ttymxc0,115200 root=/dev/mmcblk0p2 rootwait rw panic=-1' \
    -nic user -nic user -drive "file=$tmp/card,if=sd,format=raw" \
    -drive "file=$tmp/usb,if=none,id=stick,format=raw" \
    -device usb-storage,bus=usb-bus.1,drive=stick
shell_ready || true
sh_cmd 'cat /proc/mounts' | expect "it boots with the ext4 root on the card" ' / ext4 rw'
# rcS asks for an address in the background.
sh_cmd 'for i in 1 2 3 4 5 6 7 8 9 10; do ip addr show eth0 | grep -q "inet " && break; sleep 1; done' 20 >/dev/null
sh_cmd 'ip addr show eth0' | expect "the network gets an address" 'inet 10\.0\.2\.15/'
sh_cmd 'for i in 1 2 3 4 5 6 7 8 9 10; do test -b /dev/sda && break; sleep 1; done' 20 >/dev/null
sh_cmd 'mount -o ro /dev/sda /mnt; md5sum </mnt/hello.bin' 30 |
    expect "a file on a USB stick is read intact" "^$sum"
led=/sys/class/leds/red:heartbeat
sh_cmd "cat $led/trigger" | expect "the red LED beats" '\[heartbeat\]'
sh_cmd 'cat /sys/kernel/debug/gpio' | expect "KEY0 is there" 'gpio-18 .*\|KEY0 '
sh_cmd 'cat /proc/filesystems' | expect "it can still mount NFS" "nodev[[:space:]]+nfs\$"
stop_qemu
exit "$status"
