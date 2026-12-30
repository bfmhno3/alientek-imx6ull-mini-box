# shellcheck shell=bash
# shellcheck disable=SC2154 # build is set by the script that sources this
# Helpers for the U-Boot lab checks: boot a card image in QEMU and talk to the
# console. Source this file after setting build=<build directory>.
here=$(dirname "${BASH_SOURCE[0]}")
# shellcheck source=labs/baremetal/check-lib.sh
source "$here/../baremetal/check-lib.sh"

tmp=$(mktemp -d)
serial=$tmp/serial
trap 'stop_qemu; rm -rf "$tmp"' EXIT
qemu_pid=

# start_qemu <card> [QEMU arguments]...: boot; the console goes to $serial
start_qemu() {
    local card=$1
    shift
    rm -f "$tmp/in"
    mkfifo "$tmp/in"
    : >"$serial"
    qemu-system-arm -M mcimx6ul-evk -m 512M -display none -monitor none \
        -kernel "$build/qemu/bootrom.elf" -drive "file=$card,if=sd,format=raw" \
        -serial stdio "$@" <"$tmp/in" >"$serial" 2>"$tmp/qemu.err" &
    qemu_pid=$!
    exec 3>"$tmp/in"
}

stop_qemu() {
    [[ -n $qemu_pid ]] || return 0
    exec 3>&-
    kill "$qemu_pid" 2>/dev/null || true
    wait "$qemu_pid" 2>/dev/null || true
    qemu_pid=
}

prompts() {
    grep -ao '=> ' "$serial" | wc -l
}

# wait_prompts <count> <seconds>
wait_prompts() {
    local tries=$(($2 * 20))
    until (($(prompts) >= $1)); do
        ((tries-- > 0)) || return 1
        sleep 0.05
    done
    # U-Boot drops input that arrives before it reads the next line.
    sleep 0.1
}

# prompt: stop the countdown, if there is one, and wait for the command line
prompt() {
    wait_for 'Hit any key|^=> ' "$serial" 20 || return 1
    printf ' ' >&3
    wait_prompts 1 10 || return 1
    # Ctrl-C discards the space in case nothing was counting down.
    printf '\003' >&3
    wait_prompts 2 5
}

# cmd <command> [seconds]: run it and print its output
cmd() {
    local before size
    before=$(prompts)
    size=$(stat -c %s "$serial")
    printf '%s\r' "$1" >&3
    wait_prompts $((before + 1)) "${2:-10}" || true
    tail -c +$((size + 1)) "$serial" | tr -d '\r'
}

# expect <requirement> <regex>: check standard input
expect() {
    if grep -qaE -- "$2"; then
        report ok "$1"
    else
        report fail "$1"
    fi
}

# reg <address>: a 32-bit register as U-Boot sees it, in hex without 0x
reg() {
    cmd "md.l $1 1" | sed -nE 's/^[0-9a-f]{8}: ([0-9a-f]{8}).*/\1/p'
}
