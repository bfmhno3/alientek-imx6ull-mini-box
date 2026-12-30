#!/usr/bin/env bash
# Run by build.sh: make a key pair once, put the public key into U-Boot's device
# tree and sign a FIT image. KERNEL and DTB replace the stand-in kernel.
set -euo pipefail

variant=$1 build=$(cd "$2" && pwd)
PATH=$build/out/tools:$build/out/scripts/dtc:$PATH
fit=$build/fit
keys=$build/keys
quiet() {
    "$@" >"$build/post-build.log" 2>&1 || {
        cat "$build/post-build.log" >&2
        exit 1
    }
}

mkdir -p "$fit" "$keys"
if [[ ! -f $keys/dev.crt ]]; then
    quiet openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out "$keys/dev.key"
    quiet openssl req -batch -new -x509 -key "$keys/dev.key" -out "$keys/dev.crt" -days 3650 -subj /CN=dev
fi
cp "${KERNEL:-$build/qemu/zImage}" "$fit/zImage"
cp "${DTB:-$build/out/dts/dt.dtb}" "$fit/board.dtb"
cp "$variant/image.its" "$fit/image.its"

quiet "$variant/sign.sh" key "$keys" "$build/out/dts/dt.dtb" "$fit/u-boot.dtb"
quiet "$variant/sign.sh" fit "$keys" "$fit/image.its" "$fit/image.fit"
quiet make -C "$build/src" O="$build/out" CROSS_COMPILE=arm-none-eabi- \
    EXT_DTB="$fit/u-boot.dtb" u-boot-with-spl.imx
