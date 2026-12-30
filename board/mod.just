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

# Serve a root file system over NFS until Ctrl-C; open TCP port 2049 in the firewall first
[no-cd]
nfs directory:
    exports=$(mktemp); trap 'rm -f "$exports"' EXIT; \
    printf '"%s" 10.0.0.0/8(rw,insecure,no_root_squash) 172.16.0.0/12(rw,insecure,no_root_squash) 192.168.0.0/16(rw,insecure,no_root_squash)\n' \
        "$(realpath {{ quote(directory) }})" >"$exports"; \
    nix develop {{ quote(justfile_directory() + "#kernel") }} -c unfsd -d -t -p -s -n 2049 -m 2049 -e "$exports"

# Start OpenOCD for the i.MX6ULL; probe is an OpenOCD interface name
jtag probe="jlink":
    openocd -f {{ quote("interface/" + probe + ".cfg") }} -c 'transport select jtag' -f target/imx6ul.cfg
