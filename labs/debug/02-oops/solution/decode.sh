#!/usr/bin/env bash
# Turn the addresses of an oops into lines of the source:
#   decode.sh <vmlinux> <directory with the unstripped modules> <oops.log
set -euo pipefail

tree=$(cd "$(dirname "$0")/../../../.." && pwd)/src/linux-6.18.71

# "auto" takes the source tree's path off the names of the files. The third
# argument is where the script looks for the modules that the oops names.
CROSS_COMPILE=arm-none-eabi- "$tree/scripts/decode_stacktrace.sh" "$1" auto "$2"
