#!/usr/bin/env bash
# Boot the initramfs and look around in its shell.
set -euo pipefail

build=$1
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
initrd=$build/initramfs.cpio.gz

arm-none-eabi-readelf -l "$build/busybox" >"$tmp/headers"
grep -q INTERP "$tmp/headers" && result=fail || result=ok
report "$result" "busybox needs no dynamic loader"

start_linux 'console=ttymxc0,115200 panic=-1' -nic none
shell_ready || true
sh_cmd 'cat /proc/1/comm' | expect "PID 1 is the shell, not the script that started it" '^sh$'
sh_cmd 'mount' >"$tmp/mounts"
for type in proc sysfs devtmpfs; do
    expect "$type is mounted" " type $type " <"$tmp/mounts"
done
sh_cmd 'test -c /dev/ttymxc0 && echo yes' | expect "the serial port has a device node" '^yes$'
sh_cmd 'uname -m' | expect "the machine is armv7l" '^armv7l$'
result=fail
if [[ ! -e $tmp/no-shell ]] && kill -0 "$qemu_pid" 2>/dev/null; then
    printf 'reboot -f\r' >&3
    wait_exit 20 && result=ok
fi
report "$result" "reboot -f restarts the machine"
stop_qemu
exit "$status"
