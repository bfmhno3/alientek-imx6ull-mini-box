# shellcheck shell=bash
# shellcheck disable=SC2034 # status is read by the script that sources this
# Helpers shared by the lab check scripts. Source this file, call report for each
# requirement and finish with: exit "$status"
status=0
# Without this, the last command of a pipeline runs in a subshell, and a
# `... | expect` that fails would not reach $status.
shopt -s lastpipe

# report ok|fail <requirement>
report() {
    if [[ $1 == ok ]]; then
        echo "ok:   $2"
    else
        echo "FAIL: $2"
        status=1
    fi
}

# run_qemu <seconds> <QEMU arguments>...
# Lab programs never exit, so running until the time limit is normal.
run_qemu() {
    local limit=$1
    shift
    timeout "$limit" qemu-system-arm -M mcimx6ul-evk -m 512M -display none "$@" ||
        [[ $? == 124 ]]
}

# wait_for <regex> <file> <seconds>
wait_for() {
    local tries=$(($3 * 10))
    until grep -qaE -- "$1" "$2" 2>/dev/null; do
        ((tries-- > 0)) || return 1
        sleep 0.1
    done
}
