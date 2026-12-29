#!/usr/bin/env bash
# Read card images of both addressing modes and compare with the host.
set -euo pipefail

build=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# shellcheck source=labs/baremetal/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# run <serial log> <extra QEMU arguments>...
run() {
    local serial=$1
    shift
    : >"$serial"
    run_qemu 10 -serial "file:$serial" -monitor none -kernel "$build/sd.elf" "$@" &
    wait_for '^(done|no card|sd: error)' "$serial" 9 || true
    kill "$!" 2>/dev/null || true
    wait || true
}

# crc <image> <first block> <count>: CRC32 as gzip computes it
crc() {
    dd if="$1" bs=512 skip="$2" count="$3" status=none | gzip -c | tail -c 8 |
        od -A n -t x4 -N 4 | tr -d ' '
}

# has_line <line> <file>
has_line() {
    tr -d '\r' <"$2" | grep -qxF -- "$1" && echo ok || echo fail
}

head -c 2M /dev/urandom >"$tmp/data"
# QEMU emulates cards up to 2 GiB as SDSC, larger ones as SDHC. The image size
# must be a power of 2; the files are sparse.
for spec in sdsc:64M sdhc:4G; do
    type=${spec%:*}
    cp "$tmp/data" "$tmp/$type.img"
    truncate -s "${spec#*:}" "$tmp/$type.img"
    run "$tmp/$type.log" -drive "file=$tmp/$type.img,if=sd,format=raw"

    report "$(has_line "card: $type" "$tmp/$type.log")" "$type: card is recognised"
    for range in 0:1 2048:128 2049:300; do
        lba=${range%:*}
        count=${range#*:}
        line="lba $lba count $count crc32 $(crc "$tmp/$type.img" "$lba" "$count")"
        report "$(has_line "$line" "$tmp/$type.log")" "$type: $count blocks from block $lba are correct"
    done
done

run "$tmp/none.log"
report "$(has_line 'no card' "$tmp/none.log")" "an empty slot is reported instead of hanging"
exit "$status"
