#!/usr/bin/env bash
# Write an .imx image at the 1 KiB offset where the i.MX6ULL boot ROM looks.
# Usage: sd-write.sh <image> <device> [KiB]; 0 writes a whole-disk image.
set -euo pipefail

image=$1
device=$2
seek=${3:-1}

die() {
    echo "error: $*" >&2
    exit 1
}

[[ -f $image ]] || die "no such image: $image"
[[ -b $device ]] || die "not a block device: $device"
[[ $(lsblk -dno TYPE "$device") == disk ]] || die "give the whole disk, not a partition: $device"
[[ $(lsblk -dno TRAN "$device") == usb || $device == /dev/mmcblk* ]] ||
    die "not a USB or SD/MMC disk: $device"
[[ -z $(lsblk -no MOUNTPOINTS "$device" | tr -d '[:space:]') ]] || die "$device is mounted"

lsblk -o NAME,SIZE,MODEL,TRAN,LABEL "$device"
read -rp "Type $device to overwrite it: " answer
[[ $answer == "$device" ]] || die "aborted"

sudo dd if="$image" of="$device" bs=1k seek="$seek" conv=fsync status=progress
