#!/usr/bin/env bash
# Check the boot image header, then watch the GPIO registers in QEMU.
set -euo pipefail

build=$1
log=$(mktemp)
trap 'rm -f "$log"' EXIT
status=0

report() {
    if [[ $1 == ok ]]; then
        echo "ok:   $2"
    else
        echo "FAIL: $2"
        status=1
    fi
}

# IVT word 0 is the header tag, word 1 the entry point and word 3 the DCD.
read -r tag entry _ dcd < <(od -A n -t x4 -N 16 "$build/led.imx")
[[ $tag == 402000d1 ]] && result=ok || result=fail
report "$result" "image starts with an IVT"
[[ $entry == 00908000 ]] && result=ok || result=fail
report "$result" "entry point is 0x00908000"
[[ $dcd == 00000000 ]] && result=ok || result=fail
report "$result" "image has no DCD"

timeout 3 qemu-system-arm -M mcimx6ul-evk -display none -serial none -monitor none \
    -kernel "$build/led.elf" -d unimp -trace 'imx_gpio_write' -D "$log" || [[ $? == 124 ]]

mux=fail
output=fail
toggles=0
last=-1
while read -r line; do
    if [[ $line =~ iomuxc:.*write.*offset\ 0x068,\ value\ 0x[0-9a-f]*5\) ]]; then
        mux=ok
    elif [[ $line =~ gpio0:\[GDIR\]\ \<-\ (0x[0-9a-f]+) ]]; then
        ((BASH_REMATCH[1] >> 3 & 1)) && output=ok
    elif [[ $line =~ gpio0:\[DR\]\ \<-\ (0x[0-9a-f]+) ]]; then
        level=$((BASH_REMATCH[1] >> 3 & 1))
        if [[ $output == ok && $level != "$last" ]]; then
            toggles=$((toggles + 1))
        fi
        last=$level
    fi
done < <(head -n 10000 "$log")

report "$mux" "GPIO1_IO03 pad is muxed to GPIO (ALT5)"
report "$output" "GPIO1_IO03 is an output"
((toggles >= 4)) && result=ok || result=fail
report "$result" "LED level toggles ($toggles changes seen)"
exit "$status"
