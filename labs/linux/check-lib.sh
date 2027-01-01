# shellcheck shell=bash
# shellcheck disable=SC2154 # build is set by the script that sources this
# Helpers for the Linux lab checks: boot the kernel in QEMU and talk to the shell.
# Source this file after setting build=<build directory>. It builds on the U-Boot
# helpers, which give report, expect, wait_for, stop_qemu, $tmp and $serial.
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/../u-boot/check-lib.sh"
linux_labs=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd "$linux_labs/../.." && pwd)

# start_linux <kernel command line> [QEMU arguments]...: load the kernel the way
# QEMU does. $zimage and $dtb override the files, $initrd adds an initramfs.
start_linux() {
    local append=$1
    shift
    rm -f "$tmp/in"
    mkfifo "$tmp/in"
    : >"$serial"
    qemu-system-arm -M mcimx6ul-evk -m 512M -display none -monitor none -no-reboot \
        -kernel "${zimage:-$repo/src/build-linux/arch/arm/boot/zImage}" \
        -dtb "${dtb:-$build/imx6ull-alientek-mini.dtb}" \
        ${initrd:+-initrd "$initrd"} -append "$append" \
        -serial stdio "$@" <"$tmp/in" >"$serial" 2>"$tmp/qemu.err" &
    qemu_pid=$!
    exec 3>"$tmp/in"
}

# wait_exit <seconds>: wait for QEMU to stop by itself
wait_exit() {
    local tries=$(($1 * 10))
    while kill -0 "$qemu_pid" 2>/dev/null; do
        ((tries-- > 0)) || return 1
        sleep 0.1
    done
}

# sh_cmd <command> [seconds]: run it in the guest's shell and print its output.
# A numbered marker after it says that it is done; nothing is printed otherwise.
sh_cmd() {
    local n size
    [[ ! -e $tmp/no-shell ]] && kill -0 "$qemu_pid" 2>/dev/null || return 0
    n=$(($(cat "$tmp/marker" 2>/dev/null || echo 0) + 1))
    echo "$n" >"$tmp/marker"
    size=$(stat -c %s "$serial")
    printf '%s; echo "<<"%s":$?>>"\r' "$1" "$n" >&3
    wait_for "<<$n:[0-9]+>>" "$serial" "${2:-10}" || return 0
    tail -c +$((size + 1)) "$serial" | tr -d '\r' |
        awk -v marker="<<$n:" '{ i = index($0, marker)
            if (i) { if (i > 1) print substr($0, 1, i - 1); exit } print }'
}

# shell_ready: wait for the prompt, then turn off the echo, the prompt and the
# kernel messages so that sh_cmd sees only what its command prints. A kernel with
# KASAN needs more than 30 s to boot in QEMU on a slow CI runner.
shell_ready() {
    wait_for '[~/] # ' "$serial" 120 || {
        touch "$tmp/no-shell"
        return 1
    }
    rm -f "$tmp/no-shell"
    # Without echo, BusyBox reads plain lines and does not redraw them.
    sh_cmd 'stty -echo; PS1=' >/dev/null
    sh_cmd 'dmesg -n 1' >/dev/null
}
