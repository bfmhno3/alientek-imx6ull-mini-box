#!/usr/bin/env bash
# Boot with the root file system on an NFS server that runs next to QEMU.
set -euo pipefail

build=$1
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
# shellcheck source=labs/linux/nfs-lib.sh
source "$linux_labs/nfs-lib.sh"
args=$build/../bootargs-nfs
[[ -f $args ]] || args=$repo/bsp/linux/bootargs-nfs

nfs_pid=
trap 'stop_qemu; [[ -z $nfs_pid ]] || kill "$nfs_pid"; rm -rf "$tmp"' EXIT
start_nfs "$build/rootfs" "$tmp"
start_linux "$(nfs_bootargs "$args" "$build/rootfs") panic=-1" -nic user -nic user
shell_ready || true
sh_cmd 'cat /proc/mounts' >"$tmp/mounts"
expect "the root file system is on NFS" ' / nfs ' <"$tmp/mounts"
sh_cmd 'cat /proc/1/comm' | expect "PID 1 is init" '^init$'
for type in proc sysfs devtmpfs; do
    expect "$type is mounted" " $type " <"$tmp/mounts"
done
rm -f "$build/rootfs/root/from-the-board"
sh_cmd 'echo hello >/root/from-the-board; sync' >/dev/null
grep -qs '^hello$' "$build/rootfs/root/from-the-board" && result=ok || result=fail
report "$result" "a file written by the guest appears on the host"
# kill the console shell: init has to start another one
old=$(sh_cmd 'echo $$')
new=
if [[ $old =~ ^[0-9]+$ ]]; then
    printf 'kill -9 $$\r' >&3
    sleep 3
    # The new shell has the echo and the prompt on again.
    sh_cmd 'stty -echo; PS1=' >/dev/null
    new=$(sh_cmd 'echo $$')
fi
[[ $new =~ ^[0-9]+$ && $new != "$old" ]] && result=ok || result=fail
report "$result" "init starts a new shell when the old one dies"
stop_qemu
exit "$status"
