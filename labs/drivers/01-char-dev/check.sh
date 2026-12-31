#!/usr/bin/env bash
# Load the module and use /dev/memo from the shell and from a program.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

boot
sh_cmd 'insmod /modules/memo.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'test -c /dev/memo && echo yes' | expect "/dev/memo is a character device" '^yes$'
# Without the driver, the redirection would make an ordinary file.
sh_cmd '[ -c /dev/memo ] && echo hello >/dev/memo && cat /dev/memo' | expect "echo and cat work" '^hello$'
sh_cmd 'memo-test' 30 >"$tmp/test"
while read -r what; do
    expect "$what" "^pass: $what\$" <"$tmp/test"
done <<'END'
what is written is read back
the end of the file is what was written
a seek and a write overwrite in place
O_TRUNC empties the buffer
what a seek skipped reads as zeros
a write that does not fit is short
a write at the end of the buffer gives ENOSPC
a seek past the buffer gives EINVAL
a write from a bad address gives EFAULT
a read to a bad address gives EFAULT
MEMO_IOC_GET_INFO reports size and use
an ioctl with a bad address gives EFAULT
MEMO_IOC_CLEAR empties the buffer
an unknown ioctl gives ENOTTY
END

# The module is asked to go while descriptor 4 has the device open.
sh_cmd '[ -c /dev/memo ] && exec 4</dev/memo && { rmmod memo; grep -q "^memo " /proc/modules && echo held; exec 4<&-; }' |
    expect "the module cannot be removed while the device is open" '^held$'
sh_cmd 'rmmod memo; insmod /modules/memo.ko size=0' |
    expect "size=0 is refused" 'invalid parameter'
sh_cmd 'insmod /modules/memo.ko size=65537' |
    expect "size=65537 is refused" 'invalid parameter'
sh_cmd 'insmod /modules/memo.ko size=16; [ -c /dev/memo ] && echo 0123456789abcdefXYZ >/dev/memo; cat /dev/memo; echo; rmmod memo' |
    expect "size=16 keeps sixteen bytes" '^0123456789abcdef$'

check_unload memo
stop_boot
check_sources "$variant/driver"
exit "$status"
