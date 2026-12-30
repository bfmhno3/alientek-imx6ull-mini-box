#!/usr/bin/env bash
# Run trace.gdb against the kernel in QEMU and compare what it found with
# System.map.
set -euo pipefail

build=$1
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
script=$(realpath "$build/../trace.gdb")
kernel=$repo/src/build-linux
entry=$(arm-none-eabi-readelf -h "$build/busybox" | sed -nE 's/.*Entry point address: +//p')
initrd=$build/initramfs.cpio.gz

# QEMU's user network keeps its main loop awake. Without it, GDB often never hears
# that a breakpoint was hit.
start_linux 'console=ttymxc0,115200' -nic user -nic user -S \
    -gdb "unix:$tmp/gdb,server=on,wait=off"
until [[ -S $tmp/gdb ]]; do sleep 0.05; done
(cd "$kernel" && timeout 120 arm-none-eabi-gdb -nx -batch -ex 'set confirm off' \
    -ex "target remote $tmp/gdb" -ex "set \$user_entry = $entry" -x "$script" vmlinux \
    </dev/null) >"$tmp/trace" 2>&1 || true
stop_qemu

# value <step> <name>: a number that the trace printed, 0 if it did not
value() {
    local hex
    hex=$(sed -nE "s/^flow: $1 .*\b$2=0x([0-9a-f]+).*/\1/p" "$tmp/trace" | head -n 1)
    echo $((16#${hex:-0}))
}
# symbol <name>: its address in System.map
symbol() {
    echo $((16#$(sed -nE "s/^([0-9a-f]+) . $1\$/\1/p" "$kernel/System.map")))
}
# check <requirement> <arithmetic condition>
check() {
    (($2)) && result=ok || result=fail
    report "$result" "$1"
}
check "zImage starts where QEMU puts it, with the device tree in r2" \
    "$(value zImage pc) == 0x80010000 && $(value zImage r2) >= 0x80000000"
check "stext runs at its physical address, before the MMU is on" \
    "$(value stext pc) == $(symbol stext) - 0x40000000"
check "start_kernel runs at its virtual address, on a virtual stack" \
    "$(value start_kernel pc) == $(symbol start_kernel) && $(value start_kernel sp) >= 0xc0000000"
# The function that follows do_one_initcall in the image
after=$(sed -n '/ do_one_initcall$/{n;s/ .*//p;}' "$kernel/System.map")
caller=$(value imx_uart_init caller)
check "the serial driver's initcall comes from do_one_initcall" \
    "$(value imx_uart_init pc) == $(symbol imx_uart_init) && $caller > $(symbol do_one_initcall) && $caller < 16#$after"
check "the kernel gets ready to run /init" \
    "$(value run_init_process pc) == $(symbol run_init_process) && $(value run_init_process path) >= 0xc0000000"
check "the first instruction of /init runs in user mode" \
    "$(value user pc) == ($entry & ~1) && ($(value user cpsr) & 0x1f) == 0x10"
exit "$status"
