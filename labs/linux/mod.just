set shell := ["bash", "-euo", "pipefail", "-c"]

# Everything runs in the shell with the kernel's build tools and the patched QEMU
in_shell := "nix develop ../..#kernel -c"

# Copy a lab's skeleton to its work directory
start lab:
    test ! -e {{ quote(lab / "work") }} || { echo "error: {{ lab }}/work already exists" >&2; exit 1; }
    cp -r {{ quote(lab / "skeleton") }} {{ quote(lab / "work") }}

# Build the kernel that the labs share, in src/build-linux
kernel:
    {{ in_shell }} ./build-kernel.sh

# Build a lab; variant is work, skeleton or solution
build lab variant="work": kernel
    ! grep -qsw card {{ quote(lab / "parts") }} || just linux _firmware
    {{ in_shell }} ./build.sh {{ quote(lab) }} {{ quote(variant) }}

# The U-Boot that boots card images in QEMU
_firmware:
    just u-boot source
    nix develop ../..#u-boot -c ../u-boot/build.sh ../linux/firmware solution

# Build a lab and test it in QEMU
check lab variant="work": (build lab variant)
    {{ in_shell }} {{ quote(lab / "check.sh") }} {{ quote(lab / variant / "build") }}

# Test every reference solution
check-all:
    for script in [0-9]*/check.sh; do [[ ! -f $script ]] || just linux check "${script%/check.sh}" solution; done

# Make a card image for the board with your U-Boot of 06-boot-methods: build/card.img
card lab variant="work" uboot="work": (build lab variant)
    {{ in_shell }} ./card.sh {{ quote(lab) }} {{ quote(variant) }} {{ quote(uboot) }}

# Run a lab in QEMU with its console here; quit with Ctrl-a x
run lab variant="work" *args: (build lab variant)
    {{ in_shell }} ./run.sh {{ quote(lab) }} {{ quote(variant) }} {{ args }}

# Debug what `run <lab> <variant> -S -s` started in another terminal
gdb lab variant="work":
    test -f {{ quote(lab / variant / "build/out/vmlinux") }} && vmlinux=out/vmlinux || vmlinux={{ quote(justfile_directory() / "src/build-linux/vmlinux") }}; \
    cd {{ quote(lab / variant / "build") }} && arm-none-eabi-gdb -ex 'target remote :1234' "$vmlinux"

# Change the kernel configuration of a lab and save it as a defconfig
menuconfig lab variant="work": (build lab variant)
    {{ in_shell }} ./menuconfig.sh {{ quote(lab) }} {{ quote(variant) }}

# Remove a lab's build output
clean lab variant="work":
    rm -rf {{ quote(lab / variant / "build") }}
