#!/usr/bin/env bash
# Turn the addresses of an oops into lines of the source:
#   decode.sh <vmlinux> <directory with the unstripped modules> <oops.log
set -euo pipefail

tree=$(cd "$(dirname "$0")/../../../.." && pwd)/src/linux-6.18.71

# TODO(lab): run standard input through the kernel's script for this, with the
# cross toolchain arm-none-eabi-.
echo "error: not written yet, see $tree/scripts/decode_stacktrace.sh" >&2
exit 1
