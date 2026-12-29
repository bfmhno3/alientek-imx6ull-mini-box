set shell := ["bash", "-euo", "pipefail", "-c"]

# Where `kernel` puts its output
kernel_out := "../../src/build-linux"

# Copy a lab's skeleton to its work directory
start lab:
    test ! -e {{ quote(lab / "work") }} || { echo "error: {{ lab }}/work already exists" >&2; exit 1; }
    cp -r {{ quote(lab / "skeleton") }} {{ quote(lab / "work") }}

# Build a lab; variant is work, skeleton or solution
build lab variant="work":
    make -C {{ quote(lab / variant) }}

# Build a lab and test it in QEMU
check lab variant="work": (build lab variant)
    {{ quote(lab / "check.sh") }} {{ quote(lab / variant / "build") }}

# Test every reference solution
check-all:
    for script in [0-9]*/check.sh; do just baremetal check "${script%/check.sh}" solution; done

# Download and build the mainline kernel that 08-boot-linux boots
kernel:
    nix develop ../..#kernel -c 08-boot-linux/build-kernel.sh

# Fail with a hint if `kernel` has not been run
_need-kernel:
    @test -f {{ kernel_out }}/arch/arm/boot/zImage || { echo "error: no kernel yet, run: just baremetal kernel" >&2; exit 1; }

# Build an SD card image with the loader, the kernel and this board's device tree
image variant="work": _need-kernel (build "08-boot-linux" variant)
    08-boot-linux/make-image.sh {{ quote("08-boot-linux" / variant / "build/boot.imx") }} \
        {{ kernel_out }}/imx6ull-mini-min.dtb {{ kernel_out }}/arch/arm/boot/zImage \
        {{ quote("08-boot-linux" / variant / "build/boot.img") }}

# Boot the real kernel through the loader in QEMU
boot-linux variant="work": _need-kernel (build "08-boot-linux" variant)
    08-boot-linux/boot-qemu.sh {{ quote("08-boot-linux" / variant / "build") }} {{ kernel_out }}

# Remove a lab's build output
clean lab variant="work":
    make -C {{ quote(lab / variant) }} clean
