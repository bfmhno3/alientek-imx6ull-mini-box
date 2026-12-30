#!/usr/bin/env bash
# make-ext4.sh <directory> <image> <size in KiB>: an ext4 file system with the
# contents of the directory, all owned by root, without being root.
set -euo pipefail

# TODO(lab): this keeps your own user as the owner of every file.
mke2fs -q -t ext4 -d "$1" "$2" "$3k"
