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

# Write a whole-disk image, such as build/card.img; this destroys data on the card
[no-cd]
sd-write-disk image device:
    {{ quote(source_directory() / "sd-write.sh") }} {{ quote(image) }} {{ quote(device) }} 0

# Serve a directory over TFTP until Ctrl-C; open UDP port 69 in the firewall first
[no-cd]
tftp directory:
    sudo "$(command -v dnsmasq)" --no-daemon --conf-file=/dev/null --pid-file= --port=0 --user="$USER" \
        --enable-tftp --tftp-root="$(realpath {{ quote(directory) }})"

# Start OpenOCD for the i.MX6ULL; probe is an OpenOCD interface name
jtag probe="jlink":
    openocd -f {{ quote("interface/" + probe + ".cfg") }} -c 'transport select jtag' -f target/imx6ul.cfg
