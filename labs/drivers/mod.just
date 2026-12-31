set shell := ["bash", "-euo", "pipefail", "-c"]

# Everything runs in the shell with the kernel's build tools and the patched QEMU
in_shell := "nix develop ../..#kernel -c"
kernel_out := justfile_directory() / "src/build-linux-drivers"

# Copy a lab's skeleton to its work directory
start lab:
    test ! -e {{ quote(lab / "work") }} || { echo "error: {{ lab }}/work already exists" >&2; exit 1; }
    cp -r {{ quote(lab / "skeleton") }} {{ quote(lab / "work") }}

# Build the kernel of the driver labs, in src/build-linux-drivers
kernel:
    {{ in_shell }} ../linux/build-kernel.sh drivers

# Build a lab; variant is work, skeleton or solution
build lab variant="work": kernel
    {{ in_shell }} env KERNEL_OUT={{ quote(kernel_out) }} ../linux/build.sh {{ quote("../drivers" / lab) }} {{ quote(variant) }}

# Build a lab and test it in QEMU
check lab variant="work": (build lab variant)
    {{ in_shell }} {{ quote(lab / "check.sh") }} {{ quote(lab / variant / "build") }}

# Test every reference solution
check-all:
    for script in [0-9]*/check.sh; do [[ ! -f $script ]] || just drivers check "${script%/check.sh}" solution; done

# Run a lab in QEMU with its console here; Ctrl-a c is the monitor, Ctrl-a x quits
run lab variant="work" *args: (build lab variant)
    {{ in_shell }} ./run.sh {{ quote(lab) }} {{ quote(variant) }} {{ args }}

# Drive an input of the QEMU that `run` started: pin 01-x 1 18 0 pulls GPIO1_IO18 low
pin lab bank io level variant="work":
    timeout 1 bash -c 'test -p "$1" && echo "set_irq_in /machine/soc/gpio$(({{ bank }} - 1)) unnamed-gpio-in {{ io }} {{ level }}" >"$1"' _ {{ quote(lab / variant / "build/qtest.in") }} \
        || { echo "error: is QEMU running? just drivers run {{ lab }} {{ variant }}" >&2; exit 1; }

# Debug what `run <lab> <variant> -S -s` started in another terminal
gdb lab variant="work":
    cd {{ quote(lab / variant / "build") }} && arm-none-eabi-gdb -ex 'target remote :1234' {{ quote(kernel_out / "vmlinux") }}

# Write compile_commands.json for clangd from what has been built
ide:
    ./compile-commands.py

# Remove a lab's build output
clean lab variant="work":
    rm -rf {{ quote(lab / variant / "build") }}
