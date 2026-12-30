#!/usr/bin/env bash
# Boot the lab's root file system over NFS in QEMU, with the console here.
set -euo pipefail

build=$1
shift
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
# shellcheck source=labs/linux/nfs-lib.sh
source "$here/../nfs-lib.sh"
args=$build/../bootargs-nfs
[[ -f $args ]] || args=$repo/bsp/linux/bootargs-nfs

tmp=$(mktemp -d)
nfs_pid=
trap '[[ -z $nfs_pid ]] || kill "$nfs_pid"; rm -rf "$tmp"' EXIT
start_nfs "$build/rootfs" "$tmp"
qemu-system-arm -M mcimx6ul-evk -m 512M -display none -serial mon:stdio \
    -kernel "$repo/src/build-linux/arch/arm/boot/zImage" \
    -dtb "$build/imx6ull-alientek-mini.dtb" \
    -append "$(nfs_bootargs "$args" "$build/rootfs")" -nic user -nic user "$@"
