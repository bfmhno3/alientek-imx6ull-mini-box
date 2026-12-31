#!/usr/bin/env bash
# Load the RAM disk, check reads, writes and discards from a program, put a file
# system on it, and do both again with blocks of 4096 bytes.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

boot

disk=/sys/block/ramblk0

# expect_tests <what>...: the lines of the last ramblk-test
expect_tests() {
    local what
    for what; do
        expect "$what$suffix" "^pass: $what\$" <"$tmp/test"
    done
}

# check_filesystem <mke2fs options>: a file survives a remount
check_filesystem() {
    sh_cmd "[ -b /dev/ramblk0 ] && mke2fs $1 /dev/ramblk0 >/dev/null 2>&1 && mount -t ext2 /dev/ramblk0 /mnt && echo mounted" 30 |
        expect "mke2fs and mount work$suffix" '^mounted$'
    sh_cmd "grep -q '^/dev/ramblk0 /mnt ' /proc/mounts && dd if=/dev/urandom of=/data bs=1k count=3000 2>/dev/null && cp /data /mnt/data && umount /mnt && echo 3 >/proc/sys/vm/drop_caches && mount -t ext2 /dev/ramblk0 /mnt && cmp /data /mnt/data && echo same" 60 |
        expect "a file is the same after a remount$suffix" '^same$'
}

suffix=
sh_cmd 'mkdir -p /mnt; insmod /modules/ramblk.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'test -b /dev/ramblk0 && echo yes' | expect "/dev/ramblk0 is a block device" '^yes$'
sh_cmd "cat $disk/size $disk/queue/logical_block_size" | tr '\n' ' ' |
    expect "the disk has 16 MiB in blocks of 512 bytes" '^32768 512 $'
sh_cmd "cat $disk/pages" | expect "a new disk has no page" '^0$'

sh_cmd 'ramblk-test' 120 >"$tmp/test"
expect_tests \
    "what was never written reads as zeros" \
    "reading allocates no page" \
    "a write of one block allocates one page" \
    "the last block of the disk can be written and read" \
    "a random pattern at odd block offsets reads back" \
    "discard frees the pages of the range" \
    "a discarded range reads as zeros and its neighbours are kept" \
    "discarding part of a page zeroes it and keeps the page" \
    "an unaligned discard frees only the pages it covers"

sh_cmd "[ \$(cat $disk/pages) -gt 0 ] && blkdiscard /dev/ramblk0 && cat $disk/pages" 30 |
    expect "blkdiscard of the whole disk frees every page" '^0$'

check_filesystem ''
sh_cmd 'grep -q "^/dev/ramblk0 /mnt " /proc/mounts && { rmmod ramblk; grep -q "^ramblk " /proc/modules && echo refused; }' |
    expect "the module cannot be removed while the disk is mounted" '^refused$'
sh_cmd 'umount /mnt' >/dev/null

# kmemleak does not track whole pages: fill the disk and unload, four times, and
# see that 64 MiB have not gone missing.
# shellcheck disable=SC2016 # the guest's shell expands this
sh_cmd 'a=$(awk "/^MemFree/ {print \$2}" /proc/meminfo); n=0; while [ $n -lt 4 ] && { grep -q "^ramblk " /proc/modules || insmod /modules/ramblk.ko; [ -b /dev/ramblk0 ]; } && dd if=/dev/zero of=/dev/ramblk0 bs=1M count=16 oflag=direct 2>/dev/null && [ $(cat /sys/block/ramblk0/pages) = 4096 ] && rmmod ramblk; do n=$((n+1)); done; b=$(awk "/^MemFree/ {print \$2}" /proc/meminfo); [ $n = 4 ] && [ $((a - b)) -lt 24000 ] && echo freed' 60 |
    expect "rmmod gives the memory of the disk back" '^freed$'

suffix=' (4096-byte blocks)'
sh_cmd 'rmmod ramblk 2>/dev/null; insmod /modules/ramblk.ko size_mb=8 logical_block_size=4096; echo insmod=$?' |
    expect "the module loads$suffix" '^insmod=0$'
sh_cmd "cat $disk/size $disk/queue/logical_block_size" | tr '\n' ' ' |
    expect "size_mb=8 and logical_block_size=4096 take effect" '^16384 4096 $'
sh_cmd 'ramblk-test' 120 >"$tmp/test"
expect_tests \
    "what was never written reads as zeros" \
    "a write of one block allocates one page" \
    "a random pattern at odd block offsets reads back" \
    "discard frees the pages of the range" \
    "a discarded range reads as zeros and its neighbours are kept"
check_filesystem '-b 4096'
sh_cmd 'umount /mnt; rmmod ramblk' >/dev/null

sh_cmd 'insmod /modules/ramblk.ko size_mb=0; rmmod ramblk 2>/dev/null' |
    expect "size_mb=0 is refused" 'invalid parameter'
sh_cmd 'insmod /modules/ramblk.ko size_mb=1025; rmmod ramblk 2>/dev/null' |
    expect "size_mb=1025 is refused" 'invalid parameter'
sh_cmd 'insmod /modules/ramblk.ko logical_block_size=1000; rmmod ramblk 2>/dev/null' |
    expect "logical_block_size=1000 is refused" 'invalid parameter'

check_unload ramblk
stop_boot
check_sources "$variant/driver"
exit "$status"
