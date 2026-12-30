#!/usr/bin/env bash
# Power on with a card: U-Boot has to find Linux, and Linux its root file system.
set -euo pipefail

build=$1
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
firmware=$linux_labs/firmware/solution/build

cp --sparse=always "$build/qemu-card.img" "$tmp/card"

# power_on: nothing is typed until the shell is there
power_on() {
    build=$firmware start_qemu "$tmp/card" -nic user -nic user -no-reboot
    wait_for '[~/] # |Kernel panic' "$serial" 90 || true
    if grep -qa 'Kernel panic' "$serial" || ! shell_ready; then
        touch "$tmp/no-shell"
    fi
}
# restart_guest: reboot and wait for QEMU to stop
restart_guest() {
    [[ ! -e $tmp/no-shell ]] && kill -0 "$qemu_pid" 2>/dev/null || return 1
    printf 'reboot\r' >&3
    wait_exit 30
}

power_on
expect "U-Boot boots by itself what extlinux.conf says" "Booting bootflow '.*' with extlinux" <"$serial"
sh_cmd 'cat /proc/mounts' | expect "the root file system is ext4 and writable" ' / ext4 rw'
# 179:2 is mmcblk0p2
sh_cmd 'mountpoint -d /' | expect "it is the second partition of the card" '^179:2$'
sh_cmd 'stat -c %u:%g /bin/busybox' | expect "the files belong to root" '^0:0$'
sh_cmd 'echo persisted >/root/marker' >/dev/null
restart_guest && result=ok || result=fail
stop_qemu
power_on
[[ $result == ok && $(sh_cmd 'cat /root/marker') == persisted ]] && result=ok || result=fail
report "$result" "a file is still there after a reboot"
restart_guest && result=ok || result=fail
stop_qemu

read -r start sectors < <(sfdisk -d "$tmp/card" |
    sed -nE 's/.*start= *([0-9]+), size= *([0-9]+).*/\1 \2/p' | sed -n 2p) || true
if [[ $result == ok && -n ${sectors:-} ]]; then
    dd if="$tmp/card" of="$tmp/root.ext4" bs=512 skip="$start" count="$sectors" \
        conv=sparse status=none
    e2fsck -fn "$tmp/root.ext4" >"$tmp/fsck" 2>&1 && result=ok || result=fail
else
    result=fail
fi
report "$result" "the file system is clean after shutting down"
[[ $result == ok || ! -f $tmp/fsck ]] || cat "$tmp/fsck"
cmp -s -n "$(stat -L -c %s "$firmware/u-boot.imx")" "$firmware/u-boot.imx" "$tmp/card" 0 1024 &&
    result=ok || result=fail
report "$result" "U-Boot at 1 KiB is untouched"
exit "$status"
