#!/usr/bin/env bash
# Trigger the five oopses, decode them with decode.sh and compare answers.txt
# with what the debugging information of crash.ko says.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

module=$build/support/crash.ko

# symbolize <symbol+offset/size>: the innermost function and line, as
# "<function> <line>"
symbolize() {
    CROSS_COMPILE=arm-none-eabi- bash "$repo/src/linux-6.18.71/scripts/faddr2line" "$module" "$1" |
        sed -nE 's|^([A-Za-z0-9_]+) at .*crash\.c:([0-9]+).*|\1 \2|p' | head -n 1
}

# member <structure> <offset>: the name of the member at this offset
member() {
    gdb -nx -batch -ex "ptype /o struct $1" "$module" |
        sed -nE "s#^/\* +$2 +\| +[0-9]+ \*/ +.*[ *]([a-z_]+)(\[[0-9]+\])?;\$#\1#p" | head -n 1
}

boot
sh_cmd 'insmod /modules/crash.ko; echo 0 >/proc/sys/kernel/panic_on_oops; echo insmod=$?' |
    expect "crash.ko loads" '^insmod=0$'

functions=() lines=() addresses=()
for n in 1 2 3 4 5; do
    # A shell of its own: the oops kills the process that writes.
    sh_cmd "dmesg -c >/dev/null; sh -c 'echo $n >/sys/kernel/debug/crash/trigger'" 30 >/dev/null
    sh_cmd 'dmesg -c; echo end' 30 >"$tmp/oops$n"
    # PC 0 is a call through a null pointer: LR says who made it.
    where=$(sed -nE 's/.*PC is at ([a-z0-9_.]+\+0x[0-9a-f]+\/0x[0-9a-f]+) \[crash\].*/\1/p' "$tmp/oops$n" | head -n 1)
    printed=$where
    if [[ -z $where ]]; then
        printed=$(sed -nE 's/.*LR is at ([a-z0-9_.]+\+0x[0-9a-f]+\/0x[0-9a-f]+) \[crash\].*/\1/p' "$tmp/oops$n" | head -n 1)
        # LR points behind the call, which is one instruction of 4 bytes.
        offset=${printed#*+}
        [[ -z $printed ]] || where=${printed%+*}+$(printf '0x%x' $((${offset%/*} - 4)))/${printed#*/}
    fi
    if [[ -z $where ]]; then
        report fail "oops $n happens"
        continue
    fi
    report ok "oops $n happens"
    read -r 'functions[n]' 'lines[n]' < <(symbolize "$where")
    # "at virtual address ffffffed", or "at 0x0000001c" for a user address
    addresses[n]=$(sed -nE 's/.* at (virtual address |0x)([0-9a-f]{8})( .*)?$/\2/p' "$tmp/oops$n" | head -n 1)

    read -r _ line < <(symbolize "$printed")
    "$variant/decode.sh" "$kernel_out/vmlinux" "$build/support" <"$tmp/oops$n" >"$tmp/decoded$n" 2>"$tmp/decode.err" || true
    if grep -qE "crash\.c:$line([^0-9]|\$)" "$tmp/decoded$n"; then
        report ok "decode.sh finds the line of oops $n"
    else
        report fail "decode.sh finds the line of oops $n"
        head -n 5 "$tmp/decode.err" >&2
    fi
done

sh_cmd 'echo alive' | expect "the system still has a shell after five oopses" '^alive$'

for n in 1 2 3 4 5; do
    answer "oops${n}_function" "${functions[n]:-}"
    answer "oops${n}_line" "${lines[n]:-}"
done
offset=$((16#${addresses[1]:-0}))
answer oops1_member "$(member sensor "$offset")"
address=$((16#${addresses[2]:-0}))
poison=
((address < 0x100 || address >= 0x200)) || poison=LIST_POISON1
answer oops2_poison "$poison"
# The address is the error, as a negative number, plus the offset of the member.
address=$((16#${addresses[4]:-0}))
errno=
((address - 0x100000000 - 4 != -19)) || errno=ENODEV
answer oops4_errno "$errno"

stop_boot
exit "$status"
