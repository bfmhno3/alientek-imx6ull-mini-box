#!/usr/bin/env bash
# Fail if a line of the fragments is not in the configuration: a missing
# dependency makes Kconfig drop a line without a word.
set -euo pipefail

if (($# < 2)); then
    echo "usage: $0 <.config> <fragment>..." >&2
    exit 1
fi
config=$1
shift

lost=0
while IFS= read -r line; do
    if [[ $line =~ ^(CONFIG_[A-Za-z0-9_]+)= ]]; then
        grep -qxF -- "$line" "$config" && continue
    elif [[ $line =~ ^#\ (CONFIG_[A-Za-z0-9_]+)\ is\ not\ set$ ]]; then
        grep -q "^${BASH_REMATCH[1]}=" "$config" || continue
    else
        continue
    fi
    echo "error: ${BASH_REMATCH[1]} did not survive in $config" >&2
    lost=1
done < <(cat "$@")
((! lost))
