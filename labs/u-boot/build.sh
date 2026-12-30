#!/usr/bin/env bash
# Build U-Boot for one variant of a lab: the pristine source, the patches and
# files of bsp/u-boot, then the lab's own u-boot/ directory on top. A missing
# solution/ means that bsp/u-boot holds the whole answer.
set -euo pipefail

if (($# != 2)); then
    echo "usage: $0 <lab> <variant>" >&2
    exit 1
fi
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
lab=$here/$1
own=$lab/$2/u-boot
build=$lab/$2/build
bsp=$repo/bsp/u-boot
pristine=$repo/src/u-boot-2026.10

if [[ ! -d $lab/$2 && $2 != solution ]]; then
    echo "error: no $1/$2, run: just u-boot start $1" >&2
    exit 1
fi
read -ra configs <"$lab/configs"
mkdir -p "$build"

# files <directory>: the files below it, relative to it
files() {
    [[ ! -d $1 ]] || (cd "$1" && find . -type f -printf '%P\n' | sort)
}

# Removing a file must bring the one below it back: start over when the set of
# files or a patch changes. Changed contents are handled by the copies below.
{
    files "$bsp/files"
    echo "-- $2"
    files "$own"
    sha256sum "$bsp"/patches/*.patch
} >"$build/inputs.new"
if ! cmp -s "$build/inputs.new" "$build/inputs"; then
    rm -rf "$build/src" "$build/out" "$build/inputs"
    # Symbolic links to the pristine tree; patched files become real copies.
    mkdir "$build/src"
    cp -rs "$pristine/." "$build/src"
    for patch in "$bsp"/patches/*.patch; do
        sed -n 's|^+++ b/||p' "$patch" | while read -r file; do
            [[ ! -L $build/src/$file ]] ||
                cp --remove-destination "$pristine/$file" "$build/src/$file"
        done
        patch -s -d "$build/src" -p1 <"$patch"
    done
fi

# overlay <directory> <directory that wins over it>
overlay() {
    files "$1" | while read -r file; do
        [[ ! -f $2/$file ]] || continue
        cmp -s "$1/$file" "$build/src/$file" ||
            install -D -m 644 "$1/$file" "$build/src/$file"
    done
}
overlay "$bsp/files" "$own"
overlay "$own" /nonexistent
mv "$build/inputs.new" "$build/inputs"

umake() {
    make -C "$build/src" O="$build/out" CROSS_COMPILE=arm-none-eabi- -j"$(nproc)" "$@"
}
# quiet <command>...: show the log only if the command fails
quiet() {
    "$@" >"$build/build.log" 2>&1 || {
        grep -iE 'error|\*\*\*' "$build/build.log" >&2 || tail -n 40 "$build/build.log" >&2
        echo "error: see $build/build.log" >&2
        exit 1
    }
}
quiet umake "${configs[@]}"
quiet umake
image=u-boot-dtb.imx
if grep -q '^CONFIG_SPL=y' "$build/out/.config"; then
    image=u-boot-with-spl.imx
fi
quiet umake "$image"
ln -sfn "out/$image" "$build/u-boot.imx"
quiet make -C "$here/qemu" OUT="$build/qemu"

if [[ -x $lab/post-build.sh ]]; then
    "$lab/post-build.sh" "$lab/$2" "$build"
fi
