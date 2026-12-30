#!/usr/bin/env bash
# Compare the answers with what NXP's device tree and the mainline one say.
set -euo pipefail

build=$1
here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=labs/baremetal/check-lib.sh
source "$here/../../baremetal/check-lib.sh"
"$here/fetch-vendor.sh" >/dev/null
src=$here/../../../src
vendor=$src/linux-imx-4.1.15/imx6ull-14x14-evk.dts
mainline=$src/linux-6.18.71/arch/arm/boot/dts/nxp/imx
board=$mainline/imx6ul-14x14-evk.dtsi

# answer <name> <value from a tree>
answer() {
    local given
    given=$(sed -nE "s/^$1=[[:space:]]*([^[:space:]]+)[[:space:]]*\$/\1/p" "$build/../answers.txt")
    [[ -n $2 && $given == "$2" ]] && result=ok || result=fail
    report "$result" "answers.txt: $1"
}
# first <extended regex> <file>: what its first group matches first
first() {
    sed -nE "s/.*$1.*/\1/p" "$2" | head -n 1
}
cma=$(sed -n '/linux,cma {/,/};/p' "$vendor" | sed -nE 's/.*size = <(0x[0-9a-fA-F]+)>.*/\1/p')
answer cma_bytes "$cma"
answer wdog_reset_property "$(first '(fsl,ext-reset-output)' "$board")"
answer rtscts_property "$(first '[[:space:]]((fsl,)?uart-has-rtscts)' "$board")"
answer spi_sck_property "$(first '[[:space:]](sck-gpios|gpio-sck) =' "$board")"
answer tx_d_cal "$(first 'fsl,tx-d-cal = <([0-9]+)>' "$board")"
answer usdhc2_node "$(first 'usdhc2: (mmc@[0-9a-f]+)' "$mainline/imx6ul.dtsi")"
exit "$status"
