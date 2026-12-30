#!/usr/bin/env bash
# Usage: sign.sh key <keys> <in.dtb> <out.dtb>   add the public key for U-Boot
#        sign.sh fit <keys> <image.its> <out.fit> pack and sign kernel and dtb
set -euo pipefail

case $1 in
key)
    cp "$3" "$4"
    # TODO(lab): put the public key of <keys> into "$4" and make it required.
    # See fdt_add_pubkey in U-Boot's doc/usage/fit.
    ;;
fit)
    # TODO(lab): sign with the keys in "$2".
    mkimage -f "$3" -r "$4"
    ;;
esac
