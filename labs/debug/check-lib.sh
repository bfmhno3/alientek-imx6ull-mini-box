# shellcheck shell=bash
# shellcheck disable=SC2154 # build is set by the script that sources this
# Helpers for the debug lab checks. Source this file after setting build=<build
# directory>. It builds on the driver helpers, which give boot, check_unload and
# check_sources, and picks the kernel of the variant.
debug_labs=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
flavour=$("$debug_labs/flavour.sh" "$(basename "$(cd "$(dirname "$0")" && pwd)")" \
    "$(basename "$(cd "$build/.." && pwd)")")
# shellcheck disable=SC2034 # read by the driver helpers
kernel_out=$(cd "$debug_labs/../.." && pwd)/src/build-linux-$flavour
# shellcheck source=labs/drivers/check-lib.sh
source "$debug_labs/../drivers/check-lib.sh"

# script_check <script> <requirement> <regex>: run /bin/<script> in the guest and
# check what it prints
script_check() {
    sh_cmd "/bin/$1" 60 | expect "$2" "$3"
}

# answer <key> <right answer>: compare with the line "<key>: <answer>" in the
# variant's answers.txt
answer() {
    local given result=fail
    given=$(sed -nE "s/^$1:[[:space:]]*//p" "$variant/answers.txt" | sed -E 's/(\(\))?[[:space:]]*$//')
    [[ -n $2 && $given == "$2" ]] && result=ok
    report "$result" "answers.txt: $1"
}
