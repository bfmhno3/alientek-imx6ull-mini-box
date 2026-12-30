#!/usr/bin/env bash
# Build the kernel of the Linux labs and the device tree that 08-boot-linux
# boots with it. Run it with: just baremetal kernel
set -euo pipefail

lab=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$lab/../../.." && pwd)/src
tree=$src/linux-6.18.71
out=$src/build-linux

"$lab/../../linux/build-kernel.sh"

# Our own device tree, preprocessed the way the kernel does it.
arm-none-eabi-gcc -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
    -I "$tree/scripts/dtc/include-prefixes" -I "$tree/arch/arm/boot/dts/nxp/imx" \
    -o "$out/imx6ull-mini-min.dts.pre" "$lab/imx6ull-mini-min.dts"
"$out/scripts/dtc/dtc" -I dts -O dtb -o "$out/imx6ull-mini-min.dtb" \
    "$out/imx6ull-mini-min.dts.pre"
