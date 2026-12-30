#!/usr/bin/env bash
# make-ext4.sh <directory> <image> <size in KiB>: an ext4 file system with the
# contents of the directory, all owned by root, without being root.
set -euo pipefail

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp -a "$1" "$tmp/root"
# Inside fakeroot, chown only records the owner, and mke2fs sees the record.
# shellcheck disable=SC2016 # the inner shell expands these
fakeroot sh -c 'chown -R 0:0 "$1" && mke2fs -q -t ext4 -d "$1" "$2" "$3"' \
    sh "$tmp/root" "$2" "$3k"
