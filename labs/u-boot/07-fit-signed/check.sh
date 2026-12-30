#!/usr/bin/env bash
# Boot the signed image, then images that U-Boot must refuse.
set -euo pipefail

build=$1
# shellcheck source=labs/u-boot/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"
PATH=$(realpath "$build/out/tools"):$(realpath "$build/out/scripts/dtc"):$PATH
fit=$build/fit

# boot <image.fit>: start it from a card and wait for the outcome
boot() {
    mkdir -p "$tmp/files"
    cp "$1" "$tmp/files/image.fit"
    "$here/make-card.sh" "$tmp/card" "$build/u-boot.imx" "$tmp/files/image.fit"
    start_qemu "$tmp/card" -nic none
    wait_for '^payload: done|^=> ' "$serial" 30 || true
    stop_qemu
    tr -d '\r' <"$serial" >"$tmp/out"
}
# refused <requirement> <reason>: not started, and for the right reason
refused() {
    if grep -qaE -- "$2" "$tmp/out" && ! grep -qa '^payload:' "$tmp/out"; then
        report ok "$1"
    else
        report fail "$1"
    fi
}

boot "$fit/image.fit"
expect "the signature is checked against the key in U-Boot" 'sha256,rsa2048:dev\+ OK' <"$tmp/out"
expect "the signed kernel starts" '^payload: done' <"$tmp/out"
expect "the kernel gets the signed device tree" '^payload: model=ALIENTEK i.MX6ULL Mini$' <"$tmp/out"

cp "$fit/image.fit" "$tmp/bad.fit"
at=$(grep -abo -m 1 'payload: ' "$tmp/bad.fit" | head -n 1 | cut -d : -f 1)
printf X | dd of="$tmp/bad.fit" bs=1 seek="$at" conv=notrunc status=none
boot "$tmp/bad.fit"
refused "a modified kernel is refused" 'Bad hash value'

mkdir "$tmp/other"
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out "$tmp/other/dev.key" 2>/dev/null
openssl req -batch -new -x509 -key "$tmp/other/dev.key" -out "$tmp/other/dev.crt" -subj /CN=dev
cp "$fit/image.fit" "$tmp/other.fit"
mkimage -F -k "$tmp/other" "$tmp/other.fit" >/dev/null 2>&1 || true
boot "$tmp/other.fit"
refused "an image signed with another key is refused" "Failed to verify required signature 'key-dev'"

cp "$fit/image.fit" "$tmp/unsigned.fit"
fdtput -r "$tmp/unsigned.fit" /configurations/conf-1/signature 2>/dev/null || true
boot "$tmp/unsigned.fit"
refused "an unsigned image is refused" "Failed to verify required signature 'key-dev'"

grep -qE '^CONFIG_(CMD_BOOTZ|BOOTSTD|LEGACY_IMAGE_FORMAT|ENV_IS_IN_MMC)=y' "$build/out/.config" &&
    result=fail || result=ok
report "$result" "no bootz, bootflow, legacy image or stored environment gets around the check"
exit "$status"
