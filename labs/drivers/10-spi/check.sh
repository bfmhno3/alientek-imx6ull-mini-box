#!/usr/bin/env bash
# Load the driver, write and read the EEPROM through nvmem, and look at the chip
# from the host: its contents are a file, and QEMU traces what it was told.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# The contents of the emulated chip. The model is larger than the 16 KiB that
# the device tree describes. It starts out erased, with a note near the middle.
image=$tmp/eeprom.img
head -c 131072 /dev/zero | tr '\0' '\377' >"$image"
printf 'put here by the host' | dd of="$image" bs=1 seek=8000 conv=notrunc status=none

# 1000 bytes that do not repeat every 64
seq 1000 >"$tmp/seq"
head -c 1000 "$tmp/seq" >"$tmp/pattern"
sum=$(md5sum <"$tmp/pattern")

boot -drive "if=mtd,format=raw,file=$image" \
    -trace m25p80_command_decoded -trace m25p80_page_program -trace m25p80_select

nvmem=/sys/bus/nvmem/devices/mini-eeprom/nvmem

sh_cmd 'insmod /modules/eeprom_mini.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'test -e /sys/bus/spi/drivers/eeprom_mini/spi2.0 && echo bound' |
    expect "the driver binds the EEPROM on ECSPI3" '^bound$'
sh_cmd 'grep -c " 2010000.spi " /sys/kernel/debug/pinctrl/20e0000.pinctrl/pinmux-pins' |
    expect "the controller's pinctrl group holds four pads" '^4$'
sh_cmd "stat -c %s $nvmem" | expect "there is an nvmem device mini-eeprom of 16384 bytes" '^16384$'
sh_cmd "dd if=$nvmem bs=20 count=1 skip=8000 iflag=skip_bytes 2>/dev/null; echo" |
    expect "a read returns what is in the chip" '^put here by the host$'

sh_cmd 'seq 1000 | head -c 1000 >/pattern' >/dev/null
# One write call of 1000 bytes: the driver has to split it.
sh_cmd "dd if=/pattern of=$nvmem bs=1000 count=1 seek=50 oflag=seek_bytes 2>/dev/null; echo write=\$?" 30 |
    expect "1000 bytes are written at offset 50" '^write=0$'
sh_cmd "dd if=$nvmem bs=1000 count=1 skip=50 iflag=skip_bytes 2>/dev/null | md5sum" 30 |
    expect "they read back" "^$sum\$"

# What the chip was told, one summary for the whole write:
# page programs, bytes, programs without WREN, programs across a page boundary,
# programs not followed by a status read
read -r programs bytes unlatched crossed unpolled <<<"$(awk '
    /^m25p80_command_decoded / {
        split($NF, field, ":")
        command = field[2]
        if (last == "0x2" && command != "0x5")
            unpolled++
        last = command
        if (command == "0x6") {
            latched = 1
            released = 0
        }
        if (command == "0x2") {
            programs++
            # WREN takes effect when the chip is deselected.
            if (!latched || !released)
                unlatched++
            latched = 0
            page = -1
        }
    }
    /^m25p80_select .* deselect$/ {
        released = 1
    }
    /^m25p80_page_program / {
        split($(NF - 1), field, "=")
        here = int(strtonum(field[2]) / 64)
        if (page >= 0 && here != page && !counted[programs]++)
            crossed++
        page = here
        bytes++
    }
    END {
        if (last == "0x2")
            unpolled++
        print programs + 0, bytes + 0, unlatched + 0, crossed + 0, unpolled + 0
    }' "$tmp/log")"

# 14 bytes up to the first boundary, 15 whole pages, 26 bytes
((programs == 17 && bytes == 1000)) && result=ok || result=fail
report "$result" "the write takes 17 page programs (got $programs with $bytes bytes)"
((programs > 0 && unlatched == 0)) && result=ok || result=fail
report "$result" "every page program follows a WREN that had its own chip select cycle"
((programs > 0 && crossed == 0)) && result=ok || result=fail
report "$result" "every page program stays within one 64-byte page"
((programs > 0 && unpolled == 0)) && result=ok || result=fail
report "$result" "the status register is read after every page program"

# The host's view: erased, the pattern at 50, erased again
{
    head -c 50 /dev/zero | tr '\0' '\377'
    cat "$tmp/pattern"
    head -c 50 /dev/zero | tr '\0' '\377'
} >"$tmp/expected"
cmp -s -n 1100 "$tmp/expected" "$image" && result=ok || result=fail
report "$result" "the backing file has the bytes at offset 50 and nothing around them"

sh_cmd "dd if=$nvmem bs=100 count=1 skip=16380 iflag=skip_bytes 2>/dev/null | wc -c" |
    expect "a read across the end returns 4 bytes" '^4$'
sh_cmd "[ -e $nvmem ] && dd if=$nvmem bs=100 count=1 skip=16384 iflag=skip_bytes 2>/dev/null | wc -c" |
    expect "a read at the end returns nothing" '^0$'

check_unload eeprom_mini
stop_boot
check_sources "$variant/driver"
exit "$status"
