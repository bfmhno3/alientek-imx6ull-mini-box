# shellcheck shell=bash
# shellcheck disable=SC2034 # nfs_pid and nfs_port are read by the sourcing script
# Serve a directory over NFS as the current user, to QEMU only.

# start_nfs <directory> <scratch directory>: sets nfs_port and nfs_pid. The guest
# sees the host as 10.0.2.2, and its connections arrive from 127.0.0.1.
start_nfs() {
    local try
    printf '"%s" 127.0.0.1(rw,insecure,no_root_squash)\n' "$(realpath "$1")" >"$2/exports"
    for try in 1 2 3 4 5; do
        nfs_port=$((20000 + RANDOM % 20000))
        unfsd -d -t -p -s -n "$nfs_port" -m "$nfs_port" -e "$2/exports" >"$2/unfsd.log" 2>&1 &
        nfs_pid=$!
        sleep 0.5
        kill -0 "$nfs_pid" 2>/dev/null && return
    done
    cat "$2/unfsd.log" >&2
    echo "error: unfsd did not start in $try attempts" >&2
    return 1
}

# nfs_bootargs <file> <directory>: the command line in the file, filled in
nfs_bootargs() {
    sed -e '/^#/d' -e "s|@SERVER@|10.0.2.2|g" -e "s|@ROOT@|$(realpath "$2")|g" \
        -e "s|@PORT@|$nfs_port|g" "$1" | tr '\n' ' '
}
