#!/usr/bin/env bash
# Compare answers.txt, then run the operations of the fixed driver and expect no
# complaint from any checker.
# shellcheck disable=SC2016 # the guest's shell expands $i
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

zoo=/sys/kernel/debug/zoo
complaint='\b(BUG|WARNING|UBSAN)\b|INFO: '

# either <key> <right answer>...: any of the answers is right
either() {
    local key=$1 given right
    shift
    given=$(sed -nE "s/^$key:[[:space:]]*//p" "$variant/answers.txt" | sed -E 's/(\(\))?[[:space:]]*$//')
    for right in "$@"; do
        [[ $given != "$right" ]] || break
    done
    answer "$key" "$right"
}

answer heap-oob_tool KASAN
answer heap-oob_function zoo_heap_oob
answer uaf_tool KASAN
answer uaf_function zoo_uaf
# Both see an index past a local array; UBSAN gets there first.
either stack-oob_tool KASAN UBSAN
answer stack-oob_function zoo_stack_oob
answer leak_tool kmemleak
either leak_function zoo_build_enclosure zoo_leak
answer abba_tool lockdep
# The report names both orders.
either abba_function zoo_feed zoo_clean zoo_abba
answer atomic_tool DEBUG_ATOMIC_SLEEP
answer atomic_function zoo_atomic
answer uninit_tool none
answer uninit_function zoo_uninit

# operation <name> <requirement> <expected result>: run it ten times; the result
# must be right and the kernel must stay quiet
operation() {
    sh_cmd "dmesg -c >/dev/null; i=0; while [ \$i -lt 10 ] && echo $1 >$zoo/op; do i=\$((i+1)); done; echo rounds=\$i; $4; echo; dmesg; echo end" 60 >"$tmp/$1"
    if grep -q '^rounds=10$' "$tmp/$1" && grep -qxF -- "$3" "$tmp/$1" &&
        grep -q '^end$' "$tmp/$1" && ! grep -qE "$complaint" "$tmp/$1"; then
        report ok "$2"
    else
        report fail "$2"
        grep -E "$complaint" "$tmp/$1" | head -n 5 >&2 || true
    fi
}

text="cat $zoo/result"
# lockdep gives up after the first report, its own or one of KASAN: abba gets a
# system of its own.
boot
sh_cmd 'insmod /modules/zoo.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
operation abba "abba feeds and cleans and lockdep is content" 'fed=1 cleaned=1' "$text"
stop_boot

# KASAN reports only the first bug unless told otherwise.
bootargs=kasan_multi_shot
boot
sh_cmd 'insmod /modules/zoo.ko' >/dev/null
operation heap-oob "heap-oob copies the name and no checker complains" giraffe "$text"
operation uaf "uaf counts the visitors and no checker complains" visitors=42 "$text"
operation stack-oob "stack-oob sums the food and no checker complains" feed=210 "$text"
operation leak "leak refuses an eleventh enclosure and no checker complains" refused "$text"
operation atomic "atomic writes the log and no checker complains" 'logged a visitor' "$text"
# The species in the first byte, the number of animals in the last four, and
# nothing left of what was in the memory before.
operation uninit "uninit hands out the report with its padding cleared" 010000000c000000 \
    "hexdump -v -e '8/1 \"%02x\"' $zoo/result"
# kmemleak reports only objects that are at least five seconds old.
sh_cmd 'sleep 6; echo scan >/sys/kernel/debug/kmemleak; echo scan >/sys/kernel/debug/kmemleak' 120 >/dev/null
sh_cmd 'cat /sys/kernel/debug/kmemleak; echo end' 30 >"$tmp/leaks"
if [[ $(<"$tmp/leaks") == end ]]; then
    report ok "kmemleak finds nothing after the operations"
else
    report fail "kmemleak finds nothing after the operations"
    head -n 8 "$tmp/leaks" >&2
fi
sh_cmd 'rmmod zoo' >/dev/null
check_unload zoo
stop_boot

# Another boot with KFENCE, which watches a sample of the allocations.
bootargs='kasan_multi_shot kfence.sample_interval=10'
boot
sh_cmd 'cat /sys/kernel/debug/kfence/stats' | expect "KFENCE is on in the second boot" '^enabled: 1$'
sh_cmd "insmod /modules/zoo.ko; dmesg -c >/dev/null; i=0; while [ \$i -lt 500 ] && echo uaf >$zoo/op; do i=\$((i+1)); done; echo rounds=\$i; dmesg; echo end" 120 >"$tmp/kfence"
if grep -q '^rounds=500$' "$tmp/kfence" && ! grep -qE "KFENCE|$complaint" "$tmp/kfence"; then
    report ok "500 runs of uaf with KFENCE bring no report"
else
    report fail "500 runs of uaf with KFENCE bring no report"
fi
stop_boot
check_sources "$variant/driver"
exit "$status"
