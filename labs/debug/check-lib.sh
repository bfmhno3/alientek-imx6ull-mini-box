# shellcheck shell=bash
# shellcheck disable=SC2154 # build is set by the script that sources this
# Helpers for the debug lab checks. Source this file after setting build=<build
# directory>. It builds on the driver helpers, which give boot, check_unload and
# check_sources, and picks the kernel of the variant. Labs on the x86 kernel boot
# with boot_x86.
debug_labs=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
flavour=$("$debug_labs/flavour.sh" "$(basename "$(cd "$(dirname "$0")" && pwd)")" \
    "$(basename "$(cd "$build/.." && pwd)")")
# shellcheck disable=SC2034 # read by the driver helpers
kernel_out=$(cd "$debug_labs/../.." && pwd)/src/build-linux-$flavour
# shellcheck source=labs/drivers/check-lib.sh
source "$debug_labs/../drivers/check-lib.sh"

# script_check <script> <requirement> <regex>: run /bin/<script> in the guest and
# check what it prints
script_check() {
    sh_cmd "/bin/$1" 60 | expect "$2" "$3"
}

# answer <key> <right answer>: compare with the line "<key>: <answer>" in the
# variant's answers.txt
answer() {
    local given result=fail
    given=$(sed -nE "s/^$1:[[:space:]]*//p" "$variant/answers.txt" | sed -E 's/(\(\))?[[:space:]]*$//')
    [[ -n $2 && $given == "$2" ]] && result=ok
    report "$result" "answers.txt: $1"
}

# boot_x86: start the x86 kernel of the kcsan labs on four processors and wait
# for the shell. $bootargs adds to its command line.
boot_x86() {
    rm -f "$tmp/in"
    mkfifo "$tmp/in"
    : >"$serial"
    "${QEMU_X86:?run this in: nix develop .#kernel}" -accel kvm -accel tcg -smp 4 -m 1G \
        -display none -monitor none -nic none -no-reboot \
        -kernel "$kernel_out/arch/x86/boot/bzImage" -initrd "$initrd" \
        -append "console=ttyS0${bootargs:+ $bootargs}" \
        -serial stdio <"$tmp/in" >"$serial" 2>"$tmp/qemu.err" &
    qemu_pid=$!
    exec 3>"$tmp/in"
    shell_ready || report fail "the kernel boots to a shell"
}
