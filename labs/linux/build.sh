#!/usr/bin/env bash
# Build one variant of a lab. The file `parts` of the lab names what to build, in
# order. A file of the variant wins over the one at the same path in bsp/linux,
# and a missing solution/ means that bsp/linux holds the whole answer.
# KERNEL_OUT overrides the kernel build tree. Everything goes into
# <variant>/build.
set -euo pipefail

if (($# != 2)); then
    echo "usage: $0 <lab> <variant>" >&2
    exit 1
fi
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
lab_name=$1 variant_name=$2
lab=$here/$lab_name
variant=$lab/$variant_name
build=$variant/build
bsp=$repo/bsp/linux
pristine=$repo/src/linux-6.18.71
kernel=${KERNEL_OUT:-$repo/src/build-linux}
dtb_name=imx6ull-alientek-mini.dtb

if [[ ! -d $variant && $2 != solution ]]; then
    stage=$(cd "$lab/.." && pwd)
    echo "error: no ${lab##*/}/$2, run: just ${stage##*/} start ${lab##*/}" >&2
    exit 1
fi
mkdir -p "$build"
[[ -f $lab/parts ]] || exit 0

# lookup <path>: the variant's file, or else the one in bsp/linux
lookup() {
    local file
    for file in "$variant/$1" "$bsp/$1"; do
        if [[ -f $file ]]; then
            echo "$file"
            return
        fi
    done
    echo "error: $1 is neither in $variant nor in $bsp" >&2
    return 1
}

# files <directory>: the files below it, relative to it
files() {
    [[ ! -d $1 ]] || (cd "$1" && find . -type f -printf '%P\n' | sort)
}

# quiet <command>...: show the log only if the command fails
quiet() {
    "$@" >"$build/build.log" 2>&1 || {
        grep -iE 'error|\*\*\*' "$build/build.log" >&2 || tail -n 40 "$build/build.log" >&2
        echo "error: see $build/build.log" >&2
        exit 1
    }
}

kmake() {
    make ARCH=arm CROSS_COMPILE=arm-none-eabi- -j"$(nproc)" "$@"
}

build_dtb() {
    local stage=$build/dts file top=${dtb_name%.dtb}.dts
    # A lab that changes the board has a lab.dts, which includes the board's file.
    [[ ! -f $variant/dts/lab.dts ]] || top=lab.dts
    # One directory with all sources, so that quoted includes obey the same rule.
    rm -rf "$stage"
    mkdir "$stage"
    for file in "$bsp"/dts/* "$variant"/dts/*; do
        [[ ! -f $file ]] || cp "$file" "$stage/"
    done
    arm-none-eabi-gcc -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
        -I "$stage" -I "$pristine/scripts/dtc/include-prefixes" \
        -I "$pristine/arch/arm/boot/dts/nxp/imx" \
        -o "$stage/board.pre" "$stage/$top"
    # The warnings that the kernel turns off, see scripts/Makefile.dtbs.
    "$kernel/scripts/dtc/dtc" -I dts -O dtb -o "$build/$dtb_name" \
        -Wno-unique_unit_address -Wno-unit_address_vs_reg \
        -Wno-avoid_unnecessary_addr_size -Wno-alias_paths -Wno-graph_child_address \
        -Wno-interrupt_map -Wno-simple_bus_reg \
        "$stage/board.pre" 2>"$build/dtc.log" || {
        cat "$build/dtc.log" >&2
        exit 1
    }
    cat "$build/dtc.log" >&2
}

busybox_out=
build_busybox() {
    local config
    config=$(lookup configs/busybox.config)
    busybox_out=$("$here/build-busybox.sh" "$config")
    cp "$busybox_out/busybox" "$build/busybox"
}

build_initramfs() {
    local stage=$build/initramfs file
    rm -rf "$stage"
    mkdir "$stage"
    # The list names these files relative to the directory it is read in.
    file=$(lookup initramfs/init)
    cp "$file" "$stage/init"
    cp "$build/busybox" "$stage/busybox"
    file=$(lookup initramfs/list)
    cp "$file" "$stage/list"
    if [[ -d $build/modules ]]; then
        echo "dir /modules 755 0 0"
        for file in "$build"/modules/*.ko; do
            echo "file /modules/${file##*/} $file 644 0 0"
        done
    fi >>"$stage/list"
    for file in "$build"/programs/*; do
        [[ ! -f $file ]] || echo "file /bin/${file##*/} $file 755 0 0" >>"$stage/list"
    done
    # The scripts that a lab gives or asks for; the variant's win over the lab's.
    for file in "$lab"/scripts/* "$variant"/scripts/*; do
        [[ -f $file ]] || continue
        [[ $file == "$variant"/* || ! -f $variant/scripts/${file##*/} ]] || continue
        echo "file /bin/${file##*/} $file 755 0 0" >>"$stage/list"
    done
    (cd "$stage" && "$kernel/usr/gen_init_cpio" list) >"$build/initramfs.cpio"
    gzip -9 -n -f "$build/initramfs.cpio"
    mkimage -A arm -O linux -T ramdisk -C gzip -d "$build/initramfs.cpio.gz" \
        "$build/uInitrd" >/dev/null
}

# The modules in the variant's driver/ and, given by the lab, in support/.
build_modules() {
    local dir out module
    rm -rf "$build/modules"
    mkdir "$build/modules"
    for dir in "$lab/support" "$variant/driver"; do
        [[ -f $dir/Makefile ]] || continue
        out=$build/$(basename "$dir")
        rm -rf "$out"
        mkdir "$out"
        quiet kmake -C "$kernel" M="$dir" MO="$out" W=1 modules
        grep 'warning:' "$build/build.log" >&2 || true
        for module in "$out"/*.ko; do
            arm-none-eabi-strip -g -o "$build/modules/${module##*/}" "$module"
        done
    done
}

# The lab's test programs, statically linked. They may include headers of the
# driver they test. With a file `export-symbols` in the lab, each program comes
# with <name>.sym: nm's list, after a line "# bias 0x..." that says by how much
# the addresses of the code differ from its offsets in the file.
build_programs() {
    local source name
    rm -rf "$build/programs"
    mkdir "$build/programs"
    for source in "$lab"/programs/*.c; do
        [[ -f $source ]] || continue
        name=$(basename "$source" .c)
        "${USER_CROSS_COMPILE:?}gcc" -static -O2 -Wall -pthread -I"$variant/driver" \
            -L"${USER_STATIC_LIBC:?}" -o "$build/programs/$name" "$source"
        [[ ! -f $lab/export-symbols ]] || export_symbols "$build/programs/$name"
    done
}

# export_symbols <program>: write <program>.sym
export_symbols() {
    local address offset
    read -r address offset < <("${USER_CROSS_COMPILE}readelf" -SW "$1" |
        sed -nE 's/.*\] \.text +PROGBITS +([0-9a-f]+) ([0-9a-f]+) .*/\1 \2/p')
    {
        printf '# bias 0x%x\n' $((16#$address - 16#$offset))
        "${USER_CROSS_COMPILE}nm" "$1"
    } >"$1.sym"
}

# A static perf, installed as a program.
build_perf() {
    local out
    out=$("$here/../debug/build-perf.sh")
    mkdir -p "$build/programs"
    cp "$out/perf" "$build/programs/perf"
}

# The eBPF programs of the variant: bpf/<name>.bpf.c runs in the kernel, and
# bpf/<name>.c loads it and is installed as a program.
build_bpf() {
    local source name libbpf out=$build/bpf
    libbpf=$("$here/../debug/build-libbpf.sh")
    rm -rf "$out"
    mkdir -p "$out" "$build/programs"
    for source in "$variant"/bpf/*.bpf.c; do
        name=$(basename "$source" .bpf.c)
        quiet "${BPF_CLANG:?}" -target bpf -D__TARGET_ARCH_arm -O2 -g -Wall \
            -I"$libbpf/include" -c -o "$out/$name.bpf.o" "$source"
        grep 'warning:' "$build/build.log" >&2 || true
        bpftool gen skeleton "$out/$name.bpf.o" >"$out/$name.skel.h"
        # shellcheck disable=SC2086 # several -L options
        quiet env NIX_HARDENING_ENABLE= "${USER_CROSS_COMPILE:?}gcc" -static -O2 -Wall \
            -I"$libbpf/include" -I"$out" -L"${USER_STATIC_LIBC:?}" ${USER_LIBELF_LDFLAGS:?} \
            -o "$build/programs/$name" "$variant/bpf/$name.c" "$libbpf/lib/libbpf.a" -lelf -lz
        grep 'warning:' "$build/build.log" >&2 || true
    done
}

build_rootfs() {
    local root=$build/rootfs tree
    rm -rf "$root"
    cp -a "$busybox_out/_install/." "$root"
    mkdir -p "$root"/{dev,etc,proc,sys,tmp,run,root,mnt}
    for tree in "$bsp/rootfs" "$variant/rootfs"; do
        [[ ! -d $tree ]] || cp -r "$tree/." "$root/"
    done
}

# The files of the FAT partition and, for QEMU, a whole card image. Its U-Boot is
# one that QEMU can run; `card` builds the image for the board with yours.
build_card() {
    local files=$build/files zimage=$build/out/arch/arm/boot/zImage
    [[ -f $zimage ]] || zimage=$kernel/arch/arm/boot/zImage
    rm -rf "$files"
    mkdir -p "$files/extlinux"
    cp "$zimage" "$build/$dtb_name" "$files/"
    cp "$(lookup card/extlinux/extlinux.conf)" "$files/extlinux/"
    "$here/write-card.sh" "$lab_name" "$variant_name" "$build/qemu-card.img" \
        "$here/firmware/solution/build/u-boot.imx"
}

# A kernel of the lab's own: the pristine tree, the lab's hook.patch and the
# variant's linux/ directory on top, configured from allnoconfig.
build_kernel_tree() {
    local src=$build/src out=$build/out file
    # Removing a file must take it out of the tree: start over when the set of
    # files or the patch changes. Changed contents are handled by the copies.
    {
        files "$variant/linux"
        sha256sum "$lab/hook.patch"
    } >"$build/inputs.new"
    if ! cmp -s "$build/inputs.new" "$build/inputs"; then
        rm -rf "$src" "$out" "$build/inputs"
        # Symbolic links to the pristine tree; patched files become real copies.
        mkdir "$src"
        cp -rs "$pristine/." "$src"
        sed -n 's|^+++ b/||p' "$lab/hook.patch" | while read -r file; do
            cp --remove-destination "$pristine/$file" "$src/$file"
        done
        patch -s -d "$src" -p1 <"$lab/hook.patch"
    fi
    files "$variant/linux" | while read -r file; do
        cmp -s "$variant/linux/$file" "$src/$file" ||
            install -D -m 644 "$variant/linux/$file" "$src/$file"
    done
    mv "$build/inputs.new" "$build/inputs"

    mkdir -p "$out"
    cat "$lab/mini.config" "$(lookup kernel.config)" >"$build/allno.config"
    quiet kmake -C "$src" O="$out" KCONFIG_ALLCONFIG="$build/allno.config" allnoconfig
    quiet kmake -C "$src" O="$out" zImage
}

# The shared kernel's version with a configuration of the lab's own.
build_kernel_config() {
    local out=$build/out config
    config=$(lookup configs/imx6ull_alientek_mini_defconfig)
    mkdir -p "$out"
    cp "$config" "$out/.config"
    quiet kmake -C "$pristine" O="$out" olddefconfig
    quiet kmake -C "$pristine" O="$out" zImage
}

read -ra parts <"$lab/parts"
for part in "${parts[@]}"; do
    case $part in
    dtb) build_dtb ;;
    busybox) build_busybox ;;
    modules) build_modules ;;
    programs) build_programs ;;
    perf) build_perf ;;
    bpf) build_bpf ;;
    initramfs) build_initramfs ;;
    rootfs) build_rootfs ;;
    kernel-tree) build_kernel_tree ;;
    kernel-config) build_kernel_config ;;
    card) build_card ;;
    *)
        echo "error: unknown part '$part' in $lab/parts" >&2
        exit 1
        ;;
    esac
done

if [[ -x $lab/post-build.sh ]]; then
    "$lab/post-build.sh" "$variant" "$build"
fi
