#!/usr/bin/env bash
# Boot without the SDMA, load the given software DMA engine and the driver, and
# copy between the mapped buffers from a program.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# QEMU's SDMA registers channels but never completes a transfer, and the driver
# would get one of those. Take it out of a copy of the device tree.
cp "$dtb" "$tmp/no-sdma.dtb"
fdtput -t s "$tmp/no-sdma.dtb" /soc/bus@2000000/dma-controller@20ec000 status disabled
dtb=$tmp/no-sdma.dtb

boot

engine=/sys/module/memcpy_engine/parameters
debug=/sys/kernel/debug/dma-api

sh_cmd 'insmod /modules/memcpy_engine.ko && insmod /modules/dmacopy.ko; echo insmod=$?' |
    expect "the engine and the driver load" '^insmod=0$'
sh_cmd 'test -c /dev/dmacopy && echo yes' | expect "/dev/dmacopy is a character device" '^yes$'
sh_cmd 'test -c /dev/dmacopy && cat /sys/module/dmacopy/parameters/size' | expect "the buffers default to 64 KiB" '^65536$'

sh_cmd 'dmacopy-test' 30 >"$tmp/test"
while read -r what; do
    expect "$what" "^pass: $what\$" <"$tmp/test"
done <<'END'
the source and destination buffers can be mapped
the buffers start out zeroed
a copy of 1 byte is right
a copy of 4096 bytes is right
a copy of the whole buffer is right
a copy of 0 bytes gives EINVAL
a copy longer than the buffer gives EINVAL
an ioctl with a bad address gives EFAULT
an unknown ioctl gives ENOTTY
a mapping past the end fails
a private mapping is refused
the mappings survive close
END
sh_cmd "cat $engine/copies" | expect "the four copies were made by the DMA channel" '^4$'

# Mappings left behind, seen while the module is still loaded.
sh_cmd "[ \$(cat $engine/copies) -gt 0 ] && cat $debug/disabled && grep -c memcpy_engine $debug/dump" |
    tr '\n' ' ' | expect "no DMA mapping is left after the copies" '^N 0 $'

sh_cmd "echo 1 >$engine/stall; dmacopy-test stall; echo 0 >$engine/stall" 30 |
    expect "a copy that never completes gives ETIMEDOUT" '^pass: a copy that never completes gives ETIMEDOUT$'
sh_cmd "cat $engine/aborted" | expect "the transfer that timed out was terminated" '^1$'

sh_cmd 'dmacopy-test hold >/held & sleep 1; rmmod dmacopy; grep -q mapped /held && grep -c "^dmacopy " /proc/modules; wait' 30 |
    expect "the module cannot be removed while a mapping exists" '^1$'

# shellcheck disable=SC2016 # $s is for the guest's shell
sh_cmd 'rmmod dmacopy; for s in 0 6000 8388608; do insmod /modules/dmacopy.ko size=$s; rmmod dmacopy 2>/dev/null; done' 30 >"$tmp/sizes"
[[ $(grep -ci 'invalid parameter' "$tmp/sizes") == 3 ]] && result=ok || result=fail
report "$result" "sizes of 0, of a partial page and of 8 MiB are refused"
sh_cmd 'insmod /modules/dmacopy.ko size=8192 && dmacopy-test; rmmod dmacopy' 30 |
    expect "size=8192 works" '^pass: a copy of the whole buffer is right$'

# Without a provider of DMA_MEMCPY channels
sh_cmd 'rmmod memcpy_engine; insmod /modules/dmacopy.ko' 30 |
    expect "without a DMA channel the module does not load" 'No such device'
sh_cmd '[ ! -e /dev/dmacopy ] && ! grep -q "^dmacopy " /proc/modules && echo clean' |
    expect "and leaves nothing behind" '^clean$'

# DMA_API_DEBUG counts every misuse it has seen since boot.
sh_cmd "[ -s /held ] && cat $debug/disabled $debug/error_count" | tr '\n' ' ' |
    expect "DMA_API_DEBUG has seen no error" '^N 0 $'

check_unload memcpy_engine dmacopy
stop_boot
check_sources "$variant/driver"
exit "$status"
