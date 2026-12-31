#!/usr/bin/env bash
# Run the three scripts against vault.ko and compare what they found with the
# module's own counters, then check seal_time.ko.
# shellcheck disable=SC2016 # the guest's shell expands $T
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

T=/sys/kernel/tracing
names=(clerk porter courier auditor)

# result <requirement> <command>...: ok if the command succeeds
result() {
    local what=$1
    shift
    if "$@"; then
        report ok "$what"
    else
        report fail "$what"
    fi
}

# vault_stat <name>: a number from the module's stats
vault_stat() {
    sh_cmd 'cat /sys/kernel/debug/vault/stats' | sed -nE "s/(^|.* )$1=([0-9]+).*/\2/p"
}

# seal_stat <name>
seal_stat() {
    sh_cmd 'cat /sys/kernel/debug/seal_time/stats' | sed -nE "s/(^|.* )$1=([0-9]+).*/\2/p"
}

bad=$((RANDOM % 4))
boot
sh_cmd "mount -t tracefs none $T; insmod /modules/vault.ko bad=$bad; echo insmod=\$?" |
    expect "vault.ko loads" '^insmod=0$'
sh_cmd 'insmod /modules/seal_time.ko; echo insmod=$?' | expect "seal_time.ko loads" '^insmod=0$'

rejected=$(vault_stat rejected)
sh_cmd '/bin/k-args' 120 >"$tmp/k-args"
wrong=$(($(vault_stat rejected) - ${rejected:-0}))
# "  porter-83  [000] .....  1.234: vault_bad: (vault_store+0x0/0x60 [vault]) key=0x... name="coin-3""
grep -E '\(vault_store\+' "$tmp/k-args" >"$tmp/calls" || true
lines=$(wc -l <"$tmp/calls")
callers=$(sed -nE 's/^ *(.+)-[0-9]+ +\[[0-9]+\].*/\1/p' "$tmp/calls" | sort -u | tr '\n' ' ')
result "k-args prints one line for each call with a wrong key" test "$wrong" -gt 0 -a "$lines" == "$wrong"
result "all those calls come from one thread, the right one" test "$callers" == "${names[bad]} "
strings=$(grep -cE 'key=0x[0-9a-f]+ name="[a-z]+-[0-9]+"' "$tmp/calls" || true)
result "k-args shows the key and the name of each call" test "$wrong" -gt 0 -a "$strings" == "$wrong"

stored=$(vault_stat stored) rejected=$(vault_stat rejected)
sh_cmd '/bin/k-ret' 120 >"$tmp/k-ret"
stored=$(($(vault_stat stored) - ${stored:-0}))
rejected=$(($(vault_stat rejected) - ${rejected:-0}))
result "k-ret counts the successful calls" grep -qE "^0 $stored\$" "$tmp/k-ret"
result "k-ret counts the refused calls" grep -qE "^-13 $rejected\$" "$tmp/k-ret"

sh_cmd '/bin/k-user' 120 >"$tmp/k-user"
# The drawers that the program printed, and those that the probe saw
printed=$(sed -nE 's/^drawer ([0-9]+) key .*/\1/p' "$tmp/k-user" | tr '\n' ' ')
probed=$(sed -nE 's/.* drawer=([0-9]+)$/\1/p' "$tmp/k-user" | tr '\n' ' ')
result "k-user sees every call of pick_key with its argument" \
    test "$(wc -w <<<"$printed")" == 20 -a "$probed" == "$printed"

sh_cmd "cat $T/kprobe_events $T/uprobe_events; echo end" | expect "the scripts remove their events" '^end$'

# A run of its own for seal_time, which has seen all the calls before it too
sh_cmd 'echo 200 >/sys/kernel/debug/vault/run' 120 >/dev/null
seals=$(vault_stat seals) count=$(seal_stat count)
result "seal_time counts every call of vault_seal" test -n "$count" -a "$count" == "$seals"
ours=$(seal_stat max_ns) theirs=$(vault_stat seal_max_ns)
result "the longest call is within 20% of what the vault measured" \
    test $((${ours:-0} * 5)) -ge $((${theirs:-0} * 4)) -a $((${ours:-0} * 5)) -le $((${theirs:-0} * 6))
low=$(seal_stat min_ns) total=$(seal_stat total_ns)
result "min_ns, max_ns and total_ns fit together" \
    test "${low:-0}" -gt 0 -a $((${low:-0} * ${count:-0})) -le "${total:-0}" \
    -a "${total:-0}" -le $((${ours:-0} * ${count:-0}))

sh_cmd 'rmmod seal_time; cat /sys/kernel/debug/kprobes/list; echo end' |
    expect "no probe is left after rmmod" '^end$'
sh_cmd 'rmmod vault' >/dev/null

check_unload vault seal_time
stop_boot
check_sources "$variant/driver"
exit "$status"
