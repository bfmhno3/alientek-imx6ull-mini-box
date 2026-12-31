#!/usr/bin/env bash
# Load the module and look at its tracepoints and at what the four scripts print.
# shellcheck disable=SC2016 # the guest's shell expands $T
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

T=/sys/kernel/tracing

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

# run <script>: run it in the guest and keep what it prints
run() {
    sh_cmd "/bin/$1" 120 >"$tmp/$1"
}

boot
sh_cmd "mount -t tracefs none $T; insmod /modules/jobs.ko; echo insmod=\$?" | expect "the module loads" '^insmod=0$'

# fields <event>: the event's own fields
fields() {
    sh_cmd "cat $T/events/jobs/$1/format" |
        sed -nE '/common_/d; s/^\tfield:[^;]* ([a-z_]+);.*/\1/p' | tr '\n' ' '
}
for event in job_queue job_start; do
    fields "$event" | expect "the event jobs:$event has the fields id and len" '^id len $'
done
fields job_done | expect "the event jobs:job_done has the fields id, len and ret" '^id len ret $'

sh_cmd "echo >$T/trace; echo 1 >$T/events/jobs/enable; echo 100 >/sys/kernel/debug/jobs/submit; echo 0 >$T/events/jobs/enable" 30 >/dev/null
for event in job_queue job_start job_done; do
    sh_cmd "grep -c ': $event:' $T/trace" | expect "$event fires once for each of 100 jobs" '^100$'
done
sh_cmd "echo >$T/trace" >/dev/null

run t-graph
# The functions at the outermost level of the graph: two spaces after the bar
outer=$(sed -nE 's/^ *[0-9]+\).*\|  ([A-Za-z_][A-Za-z0-9_.]*).*/\1/p' "$tmp/t-graph" | sort -u | tr '\n' ' ')
result "t-graph shows calls of jobs_process" grep -q 'jobs_checksum' "$tmp/t-graph"
result "t-graph shows nothing outside of jobs_process" test "$outer" == "jobs_process "

run t-hist
# The length with the largest average in the histogram, and in the module's stats
slowest_hist=$(sed -nE 's/^\{ len: +([0-9]+) \} hitcount: +([0-9]+) +lat: +([0-9]+).*/\1 \2 \3/p' "$tmp/t-hist" |
    awk '$3 / $2 > max { max = $3 / $2; len = $1 } END { print len }')
slowest_stats=$(sh_cmd 'cat /sys/kernel/debug/jobs/stats' |
    sed -nE 's/^len=([0-9]+) jobs=[0-9]+ avg_us=([0-9]+).*/\1 \2/p' |
    sort -k 2 -n | tail -n 1 | cut -d ' ' -f 1)
rows=$(grep -cE '^\{ len: ' "$tmp/t-hist" || true)
result "t-hist prints a histogram with a line for each len" test "$rows" == 5
result "the slowest len of t-hist is the slowest one in stats" \
    test -n "$slowest_hist" -a "$slowest_hist" == "$slowest_stats"

run t-stack
result "t-stack prints a stack trace" grep -q 'stack trace' "$tmp/t-stack"
result "the stack of t-stack goes through the submit path" grep -qE '=> (jobs_queue|jobs_submit|submit_write)' "$tmp/t-stack"

run t-irqsoff
latency=$(sed -nE 's/^# latency: ([0-9]+) us.*/\1/p' "$tmp/t-irqsoff" | head -n 1)
result "t-irqsoff finds a section of at least 4 ms" test "${latency:-0}" -ge 4000
result "t-irqsoff blames jobs_commit" grep -q 'jobs_commit' "$tmp/t-irqsoff"

# What the scripts must have put back
sh_cmd "cat $T/current_tracer" | expect "the current tracer is nop again" '^nop$'
sh_cmd "cat $T/set_graph_function" | expect "set_graph_function is empty again" 'all functions enabled'
left=$(sh_cmd "cat $T/events/jobs/*/trigger $T/synthetic_events 2>/dev/null | grep -vc '^#'")
result "no triggers and no synthetic events are left" test "$left" == 0

check_unload jobs
stop_boot
check_sources "$variant/driver"
exit "$status"
