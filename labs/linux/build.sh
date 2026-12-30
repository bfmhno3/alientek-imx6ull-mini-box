#!/usr/bin/env bash
# Build one variant of a lab. The file `parts` of the lab names what to build, in
# order. A file of the variant wins over the one at the same path in bsp/linux,
# and a missing solution/ means that bsp/linux holds the whole answer.
# Everything goes into <variant>/build.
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
kernel=$repo/src/build-linux
dtb_name=imx6ull-alientek-mini.dtb

if [[ ! -d $variant && $2 != solution ]]; then
    echo "error: no $1/$2, run: just linux start $1" >&2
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
    local stage=$build/dts file
    # One directory with all sources, so that quoted includes obey the same rule.
    rm -rf "$stage"
    mkdir "$stage"
    for file in "$bsp"/dts/* "$variant"/dts/*; do
        [[ ! -f $file ]] || cp "$file" "$stage/"
    done
    arm-none-eabi-gcc -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
        -I "$stage" -I "$pristine/scripts/dtc/include-prefixes" \
        -I "$pristine/arch/arm/boot/dts/nxp/imx" \
        -o "$stage/board.pre" "$stage/${dtb_name%.dtb}.dts"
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
    (cd "$stage" && "$kernel/usr/gen_init_cpio" "$file") >"$build/initramfs.cpio"
    gzip -9 -n -f "$build/initramfs.cpio"
    mkimage -A arm -O linux -T ramdisk -C gzip -d "$build/initramfs.cpio.gz" \
        "$build/uInitrd" >/dev/null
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
