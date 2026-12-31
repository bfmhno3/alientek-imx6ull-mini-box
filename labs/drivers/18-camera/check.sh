#!/usr/bin/env bash
# Capture from the test camera, and read back how lab.dts describes the real one.
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# The description of the real camera, from the built device tree
csi=/soc/bus@2100000/csi@21c4000
i2c=/soc/bus@2100000/i2c@21a4000
sensor=$i2c/camera@3c
gpio1=/soc/bus@2000000/gpio@209c000

# prop <node> <property> [fdtget type]
prop() {
    fdtget -t "${3:-s}" "$dtb" "$1" "$2" 2>/dev/null || true
}

# holds <what> <actual> <expected>
holds() {
    local result=fail
    [[ -n $3 && $2 == "$3" ]] && result=ok
    report "$result" "$1"
    [[ $result == ok ]] || echo "  got '$2', expected '$3'" >&2
}

holds "lab.dts enables the CSI" "$(prop $csi status)" okay
holds "lab.dts enables I2C2" "$(prop $i2c status)" okay
holds "lab.dts has an OV5640 at address 0x3c on I2C2" \
    "$(prop $sensor compatible) $(prop $sensor reg x)" "ovti,ov5640 3c"
to_csi=$(prop $sensor/port/endpoint remote-endpoint x)
to_sensor=$(prop $csi/port/endpoint remote-endpoint x)
holds "the sensor's endpoint points at the CSI's" \
    "$to_csi" "$(prop $csi/port/endpoint phandle x)"
holds "the CSI's endpoint points at the sensor's" \
    "$to_sensor" "$(prop $sensor/port/endpoint phandle x)"
holds "the bus is 8 bits wide, sensor lines 9:2" \
    "$(prop $sensor/port/endpoint bus-width u) $(prop $sensor/port/endpoint data-shift u)" "8 2"
holds "the CSI's endpoint is a parallel bus" "$(prop $csi/port/endpoint bus-type u)" 5
bank=$(prop $gpio1 phandle u)
holds "the sensor's reset is GPIO1_IO02, active low" \
    "$(prop $sensor reset-gpios u)" "${bank:+$bank 2 1}"
holds "the sensor's powerdown is GPIO1_IO04, active high" \
    "$(prop $sensor powerdown-gpios u)" "${bank:+$bank 4 0}"

# The mux register offsets of the pads in the CSI's pinctrl group: the first of
# every six cells of fsl,pins
pads=
group=$(prop $csi pinctrl-0 x)
for name in $(fdtget -l "$dtb" /soc/bus@2000000/pinctrl@20e0000 2>/dev/null); do
    node=/soc/bus@2000000/pinctrl@20e0000/$name
    [[ -n $group && $(prop "$node" phandle x) == "$group" ]] || continue
    pads=$(prop "$node" fsl,pins x | awk '{ for (i = 1; i <= NF; i += 6) print $i }' |
        sort | tr '\n' ' ')
done
holds "the CSI's pins are PIXCLK, VSYNC, HSYNC and DATA00-07" \
    "$pads" "1d8 1dc 1e0 1e4 1e8 1ec 1f0 1f4 1f8 1fc 200 "

boot

# passes <output of capture> <what>...: one line for each thing it has to pass
passes() {
    local out=$1 what result
    shift
    for what in "$@"; do
        result=fail
        ! grep -qxF "pass: $what" <<<"$out" || result=ok
        report "$result" "$what"
        [[ $result == ok ]] || grep -E '^(fail|spacing)' <<<"$out" >&2 || true
    done
}

# Real hardware is not there, so the sensor does not answer; the CSI driver still
# binds to its node.
sh_cmd 'test -e /sys/bus/platform/drivers/imx7-csi/21c4000.csi && echo bound' |
    expect "the mainline CSI driver binds to the described node" '^bound$'

sh_cmd 'insmod /modules/testcam.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd 'grep -lx testcam /sys/class/video4linux/video*/name | wc -l' |
    expect "a video device called testcam appears" '^ *1$'

passes "$(sh_cmd 'capture formats' 30)" \
    "RGB565 is the only pixel format" \
    "the sizes are 320x240 and 640x480, at 30 frames per second" \
    "S_FMT sets both sizes" \
    "S_FMT turns what it cannot do into the nearest it can" \
    "TRY_FMT changes nothing" \
    "S_PARM answers with 30 frames per second" \
    "S_FMT with buffers allocated gives EBUSY"

for size in 320x240 640x480; do
    passes "$(sh_cmd "capture stream $size" 60)" \
        "$size: 30 frames with sequence numbers 0 to 29" \
        "$size: timestamps of the monotonic clock, rising" \
        "$size: frames are 33 ms apart" \
        "$size: every frame has the bars at the right place"
done

passes "$(sh_cmd 'capture cycles' 60)" "three stream cycles, each from sequence 0"
passes "$(sh_cmd 'capture buffers' 60)" \
    "STREAMOFF with queued buffers gives them all back" \
    "a buffer can be queued again after STREAMOFF" \
    "frames without a buffer leave a gap in the sequence numbers"
passes "$(sh_cmd 'capture stream 320x240' 60)" \
    "320x240: 30 frames with sequence numbers 0 to 29"

# shellcheck disable=SC2016 # the guest's shell expands these
sh_cmd 'capture gone >/gone 2>&1 & n=0; while [ $n -lt 50 ] && ! [ -s /gone ]; do n=$((n+1)); sleep 0.1; done
    cd /sys/bus/platform/drivers/testcam && echo testcam >unbind; wait; cd /; cat /gone' 30 >"$tmp/gone"
passes "$(<"$tmp/gone")" "after unbind an open file gets ENODEV"
sh_cmd 'echo testcam >/sys/bus/platform/drivers/testcam/bind; echo bind=$?' |
    expect "the device binds again" '^bind=0$'
passes "$(sh_cmd 'capture stream 320x240' 60)" \
    "320x240: every frame has the bars at the right place"

check_unload testcam
stop_boot
check_sources "$variant/driver"
exit "$status"
