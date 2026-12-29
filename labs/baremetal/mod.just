set shell := ["bash", "-euo", "pipefail", "-c"]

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

# Remove a lab's build output
clean lab variant="work":
    make -C {{ quote(lab / variant) }} clean
