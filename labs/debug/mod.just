set shell := ["bash", "-euo", "pipefail", "-c"]

# Everything runs in the shell with the kernel's build tools and the patched QEMU
in_shell := "nix develop ../..#kernel -c"

# Copy a lab's skeleton to its work directory
start lab:
    test ! -e {{ quote(lab / "work") }} || { echo "error: {{ lab }}/work already exists" >&2; exit 1; }
    cp -r {{ quote(lab / "skeleton") }} {{ quote(lab / "work") }}

# Build the kernel that a lab's variant runs on, see its file `kernel`
kernel lab variant="work":
    {{ in_shell }} ./build.sh {{ quote(lab) }} {{ quote(variant) }} kernel

# Build a lab; variant is work, skeleton or solution
build lab variant="work":
    {{ in_shell }} ./build.sh {{ quote(lab) }} {{ quote(variant) }}

# Build a lab and test it in QEMU
check lab variant="work": (build lab variant)
    {{ in_shell }} {{ quote(lab / "check.sh") }} {{ quote(lab / variant / "build") }}

# Test every reference solution. The lab on the x86 kernel needs an x86-64 host.
check-all:
    for script in [0-9]*/check.sh; do \
        lab=${script%/check.sh}; \
        [[ -f $script ]] || continue; \
        if [[ $(uname -m) != x86_64 ]] && grep -qx kcsan "$lab/kernel"; then \
            echo "skip: $lab needs an x86-64 host"; continue; \
        fi; \
        just debug check "$lab" solution; \
    done

# Run a lab in QEMU with its console here; Ctrl-a c is the monitor, Ctrl-a x quits
run lab variant="work" *args: (build lab variant)
    {{ in_shell }} ./run.sh {{ quote(lab) }} {{ quote(variant) }} {{ args }}

# Debug what `run <lab> <variant> -S -s` started in another terminal
gdb lab variant="work":
    out={{ quote(justfile_directory() / "src/build-linux-") }}$(./flavour.sh {{ quote(lab) }} {{ quote(variant) }}); \
    {{ in_shell }} env -C {{ quote(lab / variant / "build") }} \
        gdb -iex "add-auto-load-safe-path $out" -ex 'target remote :1234' "$out/vmlinux"

# Write compile_commands.json for clangd from what has been built
ide:
    ../drivers/compile-commands.py .

# Remove a lab's build output
clean lab variant="work":
    rm -rf {{ quote(lab / variant / "build") }}
