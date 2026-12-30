set shell := ["bash", "-euo", "pipefail", "-c"]

# Everything runs in the shell with U-Boot's build tools and the patched QEMU
in_shell := "nix develop ../..#u-boot -c"

# Copy a lab's skeleton to its work directory
start lab:
    test ! -e {{ quote(lab / "work") }} || { echo "error: {{ lab }}/work already exists" >&2; exit 1; }
    cp -r {{ quote(lab / "skeleton") }} {{ quote(lab / "work") }}

# Download mainline U-Boot into src/
source:
    ./fetch-source.sh

# Build a lab; variant is work, skeleton or solution
build lab variant="work": source
    {{ in_shell }} ./build.sh {{ quote(lab) }} {{ quote(variant) }}

# Build a lab and test it in QEMU
check lab variant="work": (build lab variant)
    {{ in_shell }} {{ quote(lab / "check.sh") }} {{ quote(lab / variant / "build") }}

# Let clangd resolve the headers of the U-Boot sources; needs a built lab
ide:
    {{ in_shell }} ./compile-commands.py

# Test every reference solution
check-all:
    for script in [0-9]*/check.sh; do just u-boot check "${script%/check.sh}" solution; done

# Make a microSD card image for the board: build/card.img
card lab variant="work": source
    {{ in_shell }} ./card.sh {{ quote(lab) }} {{ quote(variant) }}

# Run a lab in QEMU with its console here; quit with Ctrl-a x
run lab variant="work" *args: (build lab variant)
    {{ in_shell }} ./run.sh {{ quote(lab / variant / "build") }} {{ args }}

# Debug what `run <lab> <variant> -S -s` started in another terminal
gdb lab variant="work":
    cd {{ quote(lab / variant / "build/out") }} && arm-none-eabi-gdb -ex 'target remote :1234' u-boot

# Remove a lab's build output
clean lab variant="work":
    rm -rf {{ quote(lab / variant / "build") }}
