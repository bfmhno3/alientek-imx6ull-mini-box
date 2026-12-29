#!/usr/bin/env bash
# Press KEY0 through the QEMU test interface and provoke two exceptions.
set -euo pipefail

build=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# shellcheck source=labs/baremetal/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# key <level>: drive GPIO1_IO18. The pin starts at 0 and KEY0 is active low.
key() {
    echo "set_irq_in /machine/soc/gpio0 unnamed-gpio-in 18 $1" >&3
}

# has-upper-pin-irq makes QEMU route pins 16-31 to their own interrupt, as the
# chip does.
mkfifo "$tmp/qtest"
: >"$tmp/serial"
run_qemu 4 -qtest stdio -qtest-log none -accel tcg -monitor none \
    -serial "file:$tmp/serial" \
    -global driver=imx.gpio,property=has-upper-pin-irq,value=true \
    -kernel "$build/irq.elf" -d unimp -trace imx_gpio_write -D "$tmp/log" \
    <"$tmp/qtest" >/dev/null &
exec 3>"$tmp/qtest"
if wait_for '^ready' "$tmp/serial" 2; then
    key 1
    for n in 1 2 3; do
        sleep 0.1
        key 0
        wait_for "^key: $n" "$tmp/serial" 1 || break
        key 1
    done
fi
sleep 0.2
wait
exec 3>&-

# send <character> <serial log>: run the program and type one character
send() {
    mkfifo "$tmp/in-$1"
    run_qemu 2 -serial stdio -monitor none -kernel "$build/irq.elf" \
        <"$tmp/in-$1" >"$2" &
    exec 4>"$tmp/in-$1"
    if wait_for '^ready' "$2" 1; then
        printf '%s' "$1" >&4
        wait_for ' at 0x' "$2" 1 || true
    fi
    wait
    exec 4>&-
}
send u "$tmp/undefined"
send a "$tmp/abort"

# symbol <name>: its address as eight hex digits
symbol() {
    arm-none-eabi-nm "$build/irq.elf" | awk -v name="$1" '$3 == name { print $1 }'
}

mux=fail
grep -qE 'iomuxc: .*write.*offset 0x08c, value 0x[0-9a-f]*5\)' "$tmp/log" && mux=ok
report "$mux" "KEY0 pad is muxed to GPIO (ALT5)"

count=$(grep -ac '^key: ' "$tmp/serial" || true)
last=$(tr -d '\r' <"$tmp/serial" | grep -a '^key: ' | tail -n 1 || true)
[[ $count == 3 && $last == 'key: 3' ]] && result=ok || result=fail
report "$result" "three presses are reported as three interrupts"

# Count the LED level changes made after GPIO1_IO03 became an output.
output=0
toggles=0
level=-1
while read -r line; do
    if [[ $line =~ gpio0:\[GDIR\]\ \<-\ (0x[0-9a-f]+) ]]; then
        ((BASH_REMATCH[1] >> 3 & 1)) && output=1
    elif [[ $line =~ gpio0:\[DR\]\ \<-\ (0x[0-9a-f]+) ]]; then
        new=$((BASH_REMATCH[1] >> 3 & 1))
        if ((output && new != level)); then
            toggles=$((toggles + 1))
        fi
        level=$new
    fi
done < <(head -n 10000 "$tmp/log")
((toggles == 3)) && result=ok || result=fail
report "$result" "each press toggles the LED once ($toggles changes seen)"

# No key was pressed in the two other runs.
if grep -aq '^ready' "$tmp/undefined" && ! grep -aq '^key: ' "$tmp/undefined" "$tmp/abort"; then
    result=ok
else
    result=fail
fi
report "$result" "no interrupt is reported without a press"

line="undefined instruction at 0x$(symbol test_udf)"
tr -d '\r' <"$tmp/undefined" | grep -qxF -- "$line" && result=ok || result=fail
report "$result" "undefined instruction is reported at the udf"

line="data abort at 0x$(symbol test_abort) dfsr 0x([0-9a-f]*)1 dfar 0x00908001"
tr -d '\r' <"$tmp/abort" | grep -qxE -- "$line" && result=ok || result=fail
report "$result" "data abort is reported with address and alignment status"
exit "$status"
