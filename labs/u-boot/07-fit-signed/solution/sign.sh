#!/usr/bin/env bash
# Usage: sign.sh key <keys> <in.dtb> <out.dtb>   add the public key for U-Boot
#        sign.sh fit <keys> <image.its> <out.fit> pack and sign kernel and dtb
set -euo pipefail

case $1 in
key)
    cp "$3" "$4"
    # Without "-r conf" U-Boot would accept unsigned configurations too.
    fdt_add_pubkey -a sha256,rsa2048 -k "$2" -n dev -r conf "$4"
    ;;
fit)
    mkimage -f "$3" -k "$2" -r "$4"
    ;;
esac
