#!/usr/bin/env bash
# Boot the small kernel, and look at how the new file got into it.
set -euo pipefail

# make -C needs an absolute O=
build=$(realpath "$1")
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
src=$build/src out=$build/out
zimage=$out/arch/arm/boot/zImage
driver=$src/drivers/misc/alientek

start_linux 'panic=-1' -nic none
wait_exit 30 || true
stop_qemu
expect "the kernel names the board at boot" 'hello: running on ALIENTEK i\.MX6ULL Mini' <"$serial"

# address <symbol>: from System.map, 0 if it is not there
address() {
    local hex
    hex=$(sed -nE "s/^([0-9a-f]+) . $1\$/\1/p" "$out/System.map")
    echo $((16#${hex:-0}))
}
hello=$(address hello_init)
((hello >= $(address __init_begin) && hello < $(address __init_end))) &&
    result=ok || result=fail
report "$result" "hello_init lies in the memory that is freed after boot"
grep -qsE '^obj-\$\(CONFIG_ALIENTEK_HELLO\)[[:space:]]*\+=[[:space:]]*hello\.o' "$driver/Makefile" &&
    result=ok || result=fail
report "$result" "the Makefile builds hello.o only if the option says so"

result=fail
if grep -q '^CONFIG_ALIENTEK_HELLO=y' "$out/.config"; then
    sed 's/^CONFIG_SOC_IMX6UL=y/# CONFIG_SOC_IMX6UL is not set/' "$out/.config" >"$tmp/config"
    make -C "$src" O="$out" ARCH=arm CROSS_COMPILE=arm-none-eabi- KCONFIG_CONFIG="$tmp/config" \
        olddefconfig >/dev/null
    grep -q 'CONFIG_ALIENTEK_HELLO' "$tmp/config" || result=ok
fi
report "$result" "the option exists only with support for the i.MX6UL"

"$repo/src/linux-6.18.71/scripts/checkpatch.pl" --no-tree --terse -f "$driver/hello.c" \
    >"$tmp/checkpatch" 2>&1 && result=ok || result=fail
report "$result" "checkpatch.pl has nothing to say about hello.c"
[[ $result == ok ]] || cat "$tmp/checkpatch"

# answer <name> <regex of the right value>
answer() {
    grep -qisE "^$1=($2)\$" "$build/../answers.txt" && result=ok || result=fail
    report "$result" "answers.txt: $1"
}
answer serial_driver_symbol CONFIG_SERIAL_IMX
stext=$(address stext)
answer stext "(0x)?0*$(printf '%x' "$stext")"
answer compression "$(sed -nE 's/^CONFIG_KERNEL_(GZIP|LZO|LZMA|XZ|LZ4)=y/\1/p' "$out/.config")"
exit "$status"
