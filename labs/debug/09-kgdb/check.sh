#!/usr/bin/env bash
# Boot into the scene, which stops in kgdb, and let kgdb.gdb work on it over the
# console's line.
set -euo pipefail

build=$1
# shellcheck source=labs/debug/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

seed=$((RANDOM + 1))
secret=$((((seed * 2654435761) % 4294967296) >> 16))

# The console on a socket, for GDB, with everything written to $serial too
: >"$serial"
qemu-system-arm -M mcimx6ul-evk -m 512M -display none -monitor none -no-reboot \
    -accel tcg -nic none -kernel "$zimage" -dtb "$dtb" -initrd "$initrd" \
    -append "console=ttymxc0,115200 kgdboc=ttymxc0,115200 rdinit=/bin/scene plant_seed=$seed" \
    -chardev "socket,id=con,path=$tmp/con,server=on,wait=off,logfile=$serial" \
    -serial chardev:con 2>"$tmp/qemu.err" &
qemu_pid=$!

if wait_for 'attach GDB' "$serial" 60; then
    report ok "the scene stops the kernel in kgdb"
else
    report fail "the scene stops the kernel in kgdb"
    exit "$status"
fi
sleep 3

(cd "$build" && timeout 60 gdb -nx -batch -iex "add-auto-load-safe-path $kernel_out" \
    -ex 'set confirm off' -ex "target remote $tmp/con" -x "$variant/kgdb.gdb" \
    "$kernel_out/vmlinux" </dev/null) >"$tmp/gdb.log" 2>&1 || true

expect "kgdb.gdb names the process that stopped" '^kgdb: stopped comm=scene ?$' <"$tmp/gdb.log"
expect "kgdb.gdb stops in plant_step and reads the two values" \
    "^kgdb: step secret=$secret target=$((secret + 1))\$" <"$tmp/gdb.log"
if wait_for 'plant: target reached' "$serial" 10; then
    report ok "with the right target the plant gets there"
else
    report fail "with the right target the plant gets there"
    grep -vE '^(GNU|Copyright|License|This|There|Type|For|Find)' "$tmp/gdb.log" | tail -n 15 >&2 || true
fi
stop_qemu
exit "$status"
