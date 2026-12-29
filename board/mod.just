set shell := ["bash", "-euo", "pipefail", "-c"]

# Open the serial console; quit with Ctrl-t q
console device="/dev/ttyUSB0":
    tio --baudrate 115200 {{ quote(device) }}

# Run an .imx image from RAM over USB OTG; set the boot switches to USB first
[no-cd]
usb-boot image:
    uuu SDP: boot -f {{ quote(image) }}

# Write an .imx image to a microSD card; this destroys data on the card
[no-cd]
sd-write image device:
    {{ quote(source_directory() / "sd-write.sh") }} {{ quote(image) }} {{ quote(device) }}

# Start OpenOCD for the i.MX6ULL; probe is an OpenOCD interface name
jtag probe="jlink":
    openocd -f {{ quote("interface/" + probe + ".cfg") }} -c 'transport select jtag' -f target/imx6ul.cfg
