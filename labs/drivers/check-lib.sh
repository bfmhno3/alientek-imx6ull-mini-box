# shellcheck shell=bash
# shellcheck disable=SC2154 # build is set by the script that sources this
# shellcheck disable=SC2034 # variant is read by the check scripts
# Helpers for the driver lab checks. Source this file after setting build=<build
# directory>. It builds on the Linux helpers, which give report, expect, sh_cmd,
# shell_ready, stop_qemu, $tmp and $serial. The debug labs use it too: they set
# $kernel_out to the kernel to boot, and $bootargs adds to its command line.
# shellcheck source=labs/linux/check-lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/../linux/check-lib.sh"
kernel_out=${kernel_out:-$repo/src/build-linux-drivers}
lab_dir=$(cd "$(dirname "$0")" && pwd)
# The variant that was built: work, skeleton or solution
variant=$(cd "$build/.." && pwd)
zimage=$kernel_out/arch/arm/boot/zImage
dtb=$build/imx6ull-alientek-mini.dtb
initrd=$build/initramfs.cpio.gz

# boot [QEMU arguments]...: start the lab's kernel and wait for the shell. The
# trace of GPIO writes and the accesses to unmodelled devices go to $tmp/log.
# shellcheck disable=SC2120 # most labs boot without arguments
boot() {
    local extra=()
    [[ ! -f $lab_dir/qemu-args ]] || read -ra extra <"$lab_dir/qemu-args"
    rm -f "$tmp"/qtest.{in,out} "$tmp"/mon.{in,out}
    mkfifo "$tmp"/qtest.{in,out} "$tmp"/mon.{in,out}
    exec 4<>"$tmp/qtest.in" 6<>"$tmp/mon.in"
    # Replies have to be read, or QEMU blocks once a pipe is full.
    cat <>"$tmp/qtest.out" >/dev/null 4>&- 6>&- &
    drain_pids=$!
    cat <>"$tmp/mon.out" >"$tmp/mon.log" 4>&- 6>&- &
    drain_pids+=" $!"
    start_linux "console=ttymxc0,115200${bootargs:+ $bootargs}" -accel tcg -nic none \
        -qtest "pipe:$tmp/qtest" -qtest-log none \
        -chardev "pipe,id=mon,path=$tmp/mon" -mon chardev=mon,mode=readline \
        -global driver=imx.gpio,property=has-upper-pin-irq,value=true \
        -d unimp -trace imx_gpio_write -D "$tmp/log" "${extra[@]}" "$@"
    # KEY0 and the interrupt line of the touch controller rest high.
    pin 1 18 1
    pin 1 9 1
    shell_ready || {
        report fail "the kernel boots to a shell"
        return 0
    }
    sh_cmd 'dmesg -c >/dev/null; echo clear >/sys/kernel/debug/kmemleak' 30 >/dev/null
}

stop_boot() {
    stop_qemu
    [[ -z ${drain_pids:-} ]] || {
        # shellcheck disable=SC2086 # a list of process IDs
        kill $drain_pids 2>/dev/null || true
        drain_pids=
    }
    exec 4>&- 6>&-
}
trap 'stop_boot; rm -rf "$tmp"' EXIT

# pin <GPIO bank> <io> <level>: drive an input from outside the chip
pin() {
    echo "set_irq_in /machine/soc/gpio$(($1 - 1)) unnamed-gpio-in $2 $3" >&4
    sleep 0.1
}

# monitor <command>: give QEMU's monitor a command
monitor() {
    printf '%s\n' "$1" >&6
    sleep 0.2
}

# gpio_writes <bank>: the number of writes to the data register so far
gpio_writes() {
    grep -c "gpio$(($1 - 1)):\[DR\] <- " "$tmp/log" || true
}

# gpio_levels <bank> <io> [after]: the levels written to the pin, repeats
# dropped, ignoring the first <after> writes to the data register of the bank
gpio_levels() {
    sed -nE "s/.*gpio$(($1 - 1)):\[DR\] <- (0x[0-9a-f]+).*/\1/p" "$tmp/log" |
        tail -n "+$((${3:-0} + 1))" |
        awk -v io="$2" '{ bit = int(strtonum($1) / 2 ^ io) % 2
            if (NR == 1 || bit != last) printf "%d", bit; last = bit }'
}

# unimp_writes <device> <offset>: the values written to a register that QEMU does
# not model, oldest first
unimp_writes() {
    local offset
    offset=$(printf '%x' "$2")
    sed -nE "s/^$1: unimplemented device write .*offset 0x0*$offset, value (0x[0-9a-f]+)\)$/\1/p" "$tmp/log"
}

# check_style <driver directory>: kernel coding style
check_style() {
    local dir=$1 result=ok
    local files=()
    mapfile -t files < <(find "$dir" -maxdepth 1 -name '*.[ch]' ! -name '*.mod.c' | sort)
    "$repo/src/linux-6.18.71/scripts/checkpatch.pl" --no-tree --terse -f "${files[@]}" \
        >"$tmp/checkpatch" || true
    if grep -E ': (ERROR|WARNING|CHECK):' "$tmp/checkpatch" >&2; then
        result=fail
    fi
    report "$result" "checkpatch.pl has nothing to say"
}

# check_sources <driver directory>: kernel coding style and sparse
check_sources() {
    local dir=$1 result

    check_style "$dir"

    rm -rf "$tmp/sparse"
    mkdir "$tmp/sparse"
    result=ok
    make -C "$kernel_out" ARCH=arm CROSS_COMPILE=arm-none-eabi- -j"$(nproc)" \
        C=2 M="$dir" MO="$tmp/sparse" modules >"$tmp/sparse.log" 2>&1 || result=fail
    # Only what is about the driver's own files; the kernel's headers are not ours.
    if grep -E "^($dir/)?[A-Za-z0-9_-]+\.[ch]:[0-9]+:[0-9]+: (warning|error):" "$tmp/sparse.log" >&2; then
        result=fail
    fi
    report "$result" "sparse has nothing to say"
}

# loaded <module>: is it in the kernel? BusyBox's rmmod exits with 0 even when it
# fails, so ask this instead.
loaded() {
    [[ $(sh_cmd "grep -q '^$1 ' /proc/modules && echo yes") == yes ]]
}

# check_unload <module>...: modules in load order. Load and unload them over and
# over, then look for leaks and for complaints of the kernel's debug options.
check_unload() {
    local load='true' unload='true' unload_one='' names='' module
    for module in "$@"; do
        load+=" && insmod /modules/$module.ko"
        unload="rmmod $module && $unload"
        unload_one="rmmod $module 2>/dev/null; $unload_one"
        names+="${names:+|}$module"
    done
    sh_cmd "${unload_one}true" 30 >/dev/null
    sh_cmd "n=0; while [ \$n -lt 20 ] && $load && $unload; do n=\$((n+1)); done; echo rounds=\$n left=\$(grep -cE '^($names) ' /proc/modules)" 120 |
        expect "loads and unloads 20 times" '^rounds=20 left=0$'
    # kmemleak reports only objects that are at least five seconds old.
    sh_cmd 'sleep 6; echo scan >/sys/kernel/debug/kmemleak; echo scan >/sys/kernel/debug/kmemleak' 120 >/dev/null
    sh_cmd 'cat /sys/kernel/debug/kmemleak; echo end' 30 >"$tmp/kmemleak"
    if [[ $(<"$tmp/kmemleak") == end ]]; then
        report ok "kmemleak finds nothing"
    else
        report fail "kmemleak finds nothing"
        head -n 40 "$tmp/kmemleak" >&2
    fi
    sh_cmd 'dmesg; echo end' 30 >"$tmp/dmesg"
    if grep -q '^end$' "$tmp/dmesg" &&
        ! grep -E '\b(BUG|WARNING|Oops)\b|INFO: |sleeping function|refcount_t|[Uu]nbalanced|DMA-API|circular locking' "$tmp/dmesg" >&2; then
        report ok "the kernel has no complaints"
    else
        report fail "the kernel has no complaints"
    fi
}
