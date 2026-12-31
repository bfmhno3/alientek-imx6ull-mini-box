#!/usr/bin/env bash
# Print the kernel that a variant of a debug lab runs on: the word in the
# variant's file `kernel`, or else in the lab's.
set -euo pipefail

if (($# != 2)); then
    echo "usage: $0 <lab> <variant>" >&2
    exit 1
fi
here=$(cd "$(dirname "$0")" && pwd)
file=$here/$1/kernel
[[ ! -f $here/$1/$2/kernel ]] || file=$here/$1/$2/kernel
flavour=$(<"$file")
case $flavour in
trace | sanitize | kcsan) echo "$flavour" ;;
*)
    echo "error: unknown kernel '$flavour' in $file" >&2
    exit 1
    ;;
esac
