#!/usr/bin/env bash
# Download the documents listed in references.tsv and verify their checksums.
set -euo pipefail

cd "$(dirname "$0")"
dest=vendor/downloads
mkdir -p "$dest"
status=0

while read -r name sha url; do
    [[ -z $name || $name == \#* ]] && continue
    file=$dest/$name
    if [[ -f $file ]] && sha256sum --check --status <<<"$sha  $file"; then
        echo "ok:   $name"
        continue
    fi
    # nxp.com answers 404 unless the request looks like a browser and allows compression.
    if curl --fail --silent --show-error --location --compressed --retry 2 \
        --user-agent 'Mozilla/5.0 (X11; Linux x86_64; rv:140.0) Gecko/20100101 Firefox/140.0' \
        --header 'Accept: text/html,application/pdf,*/*' \
        --header 'Accept-Language: en-US,en;q=0.5' \
        --output "$file.part" "$url" </dev/null &&
        sha256sum --check --status <<<"$sha  $file.part"; then
        mv "$file.part" "$file"
        echo "ok:   $name"
    else
        rm -f "$file.part"
        echo "FAIL: $name ($url)"
        status=1
    fi
done <references.tsv

exit "$status"
