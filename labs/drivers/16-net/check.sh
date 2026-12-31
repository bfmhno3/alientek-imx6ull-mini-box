#!/usr/bin/env bash
# Load the module, send between mini0 and mini1, with mini1 in a network
# namespace of its own, and compare answers.txt with the kernel's source.
# shellcheck disable=SC2016 # the guest's shell expands $i, $ns and the like
set -euo pipefail

build=$1
# shellcheck source=labs/drivers/check-lib.sh
source "$(dirname "$0")/../check-lib.sh"

# The right answers come from the source, so that they are its answers.
net=$repo/src/linux-6.18.71/drivers/net
fec=$net/ethernet/freescale/fec_main.c

# answer <key> <requirement> <right answer>: compare with answers.txt
answer() {
    local got result=fail
    got=$(sed -nE "s/^$1:[[:space:]]*//p" "$variant/answers.txt" | sed -E 's/(\(\))?[[:space:]]*$//')
    [[ -n $3 && $got == "$3" ]] && result=ok
    report "$result" "$2"
}

answer transmit "answers.txt names the FEC's transmit function" \
    "$(sed -nE 's/.*\.ndo_start_xmit[[:space:]]*=[[:space:]]*([a-z0-9_]+),.*/\1/p' "$fec")"
answer poll "answers.txt names the FEC's NAPI poll function" \
    "$(sed -nE 's/.*netif_napi_add\(.*, ([a-z0-9_]+)\);.*/\1/p' "$fec")"
answer link_callback "answers.txt names the FEC's link callback" \
    "$(sed -nE '/of_phy_connect\(/{n;s/.*&([a-z0-9_]+),.*/\1/p}' "$fec")"
answer phy_attach "answers.txt names the function that attaches the device tree's PHY" \
    "$(sed -nE 's/.*= ([a-z0-9_]+)\(ndev, fep->phy_node,.*/\1/p' "$fec")"
answer phy_driver "answers.txt names the PHY driver of the RTL8201F" \
    "$(sed -nE 's/.*\.name[[:space:]]*=[[:space:]]*"(RTL8201F[^"]*)".*/\1/p' "$net/phy/realtek/realtek_main.c")"

boot

# program_results <output of pairnet-test>: one result for each line on stdin
program_results() {
    local what
    while read -r what; do
        expect "$what" "^pass: $what\$" <"$1"
    done
}

# carrier: of mini0, and what get_link says about it
carrier() {
    sh_cmd 'echo carrier $(cat /sys/class/net/mini0/carrier); pairnet-test link mini0' | tr '\n' ' '
}

# statistic <interface> <name> [command prefix]
statistic() {
    sh_cmd "${3:-} cat /proc/net/dev" |
        awk -v dev="$1:" -v name="$2" '$1 == dev {
            split("rx_bytes rx_packets rx_errs rx_drop - - - - tx_bytes tx_packets tx_errs tx_drop", f)
            for (i in f) if (f[i] == name) print $(i + 1) }'
}

sh_cmd 'insmod /modules/pairnet.ko; echo insmod=$?' | expect "the module loads" '^insmod=0$'
sh_cmd '[ -e /sys/class/net/mini0 ] && [ -e /sys/class/net/mini1 ] && echo both' |
    expect "the interfaces mini0 and mini1 appear" '^both$'
# IPv6 would send frames of its own as soon as a link comes up.
sh_cmd 'for i in mini0 mini1; do echo 1 >/proc/sys/net/ipv6/conf/$i/disable_ipv6; done' >/dev/null

sh_cmd 'ip link set mini0 up; sleep 1' >/dev/null
carrier | expect "mini0 has no carrier while mini1 is down" '^carrier 0 link 0 $'
sh_cmd 'ip link set mini1 up; sleep 2' >/dev/null
carrier | expect "both ends up: there is a carrier and get_link says so" '^carrier 1 link 1 $'
sh_cmd 'cat /sys/class/net/mini1/carrier' | expect "mini1 has a carrier too" '^1$'

# Both ends in one namespace, NAPI of mini1 in a thread: see pairnet-test.c.
sh_cmd 'echo 1 >/sys/class/net/mini1/threaded' >/dev/null
sh_cmd 'pairnet-test burst mini0 mini1' 30 >"$tmp/burst"
program_results "$tmp/burst" <<'END'
the queue stops when the ring is full
every frame arrives once the queue is woken
a full ring drops nothing
END
sh_cmd 'pairnet-test down mini0 mini1' 30 >"$tmp/down"
program_results "$tmp/down" <<'END'
frames left in the ring are dropped and counted at down
the ring works again after down and up
END
# The numbers behind a failure
! grep -q "^fail" "$tmp/burst" "$tmp/down" || grep -hv "^pass: " "$tmp/burst" "$tmp/down" >&2
sh_cmd '[ -e /sys/class/net/mini1/threaded ] && echo 0 >/sys/class/net/mini1/threaded' >/dev/null

# From here on mini1 is in a namespace of its own, so that packets between the
# two addresses have to cross the driver.
sh_cmd 'ip link set mini0 down; ip link set mini1 down' >/dev/null
sh_cmd 'unshare -n sleep 100000 </dev/null >/dev/null 2>&1 & ns=$!; sleep 1; ip link set mini1 netns $ns; echo moved=$?' 20 |
    expect "mini1 moves to another network namespace" '^moved=0$'
sh_cmd 'in_ns() { nsenter -t $ns -n "$@"; }
    ip addr add 10.0.0.1/24 dev mini0 && ip link set mini0 up &&
    in_ns ip addr add 10.0.0.2/24 dev mini1 && in_ns ip link set mini1 up; sleep 2' 20 >/dev/null
sh_cmd 'ping -c 3 -W 2 10.0.0.2' 20 | expect "ping crosses from mini0 to mini1" ' 3 packets received'

drops() {
    echo "$(statistic mini0 tx_drop) $(statistic mini0 rx_drop) $(statistic mini1 tx_drop 'in_ns') $(statistic mini1 rx_drop 'in_ns')"
}
drops_before=$(drops)
tx_before=$(statistic mini0 tx_bytes)
rx_before=$(statistic mini1 rx_bytes in_ns)
sh_cmd 'mkdir -p /tmp; dd if=/dev/urandom of=/tmp/sent bs=1M count=5 2>/dev/null
    in_ns timeout 60 nc -l -p 5000 </dev/null >/tmp/received & server=$!
    sleep 1; timeout 60 nc 10.0.0.2 5000 </tmp/sent >/dev/null; wait $server
    echo $(md5sum </tmp/sent) $(md5sum </tmp/received) $(wc -c </tmp/received)' 90 >"$tmp/nc"
# The shell may report the server's end first: take the line with the sums.
read -r sum_sent _ sum_received _ size < <(grep -E '^[0-9a-f]{32} ' "$tmp/nc") || true
[[ ${size:-0} == 5242880 && $sum_sent == "$sum_received" ]] && result=ok || result=fail
report "$result" "5 MB sent with nc arrive unchanged"
[[ $result == ok && $(drops) == "$drops_before" ]] && result=ok || result=fail
report "$result" "nothing was dropped on the way"
tx=$(($(statistic mini0 tx_bytes) - tx_before))
rx=$(($(statistic mini1 rx_bytes in_ns) - rx_before))
# The data plus the headers, and no more than a tenth for those.
((tx > 5242880 && tx < 5800000)) && result=ok || result=fail
report "$result" "the statistics of mini0 count the bytes sent"
((rx > 5242880 && rx < 5800000)) && result=ok || result=fail
report "$result" "the statistics of mini1 count the bytes received"

sh_cmd 'in_ns ip link set mini1 down; sleep 1' >/dev/null
carrier | expect "the carrier of mini0 drops when the peer goes down" '^carrier 0 link 0 $'
sh_cmd 'in_ns ip link set mini1 up; sleep 2' >/dev/null
carrier | expect "the carrier returns with the peer" '^carrier 1 link 1 $'

rx_before=$(statistic mini1 rx_packets in_ns)
sh_cmd 'pairnet-test flood 10.0.0.2 15 </dev/null >/dev/null 2>&1 & flood=$!
    n=0; while [ $n -lt 10 ]; do
        in_ns ip link set mini1 down; in_ns ip link set mini1 up; sleep 0.3
        ip link set mini0 down; ip link set mini0 up; sleep 0.3
        n=$((n+1))
    done; wait $flood; sleep 2' 60 >/dev/null
flooded=$(($(statistic mini1 rx_packets in_ns) - rx_before))
((flooded > 1000)) && result=ok || result=fail
report "$result" "traffic flows while the interfaces go down and up"
sh_cmd 'ping -c 3 -W 2 10.0.0.2' 20 | expect "ping works after going down and up under traffic" ' 3 packets received'
sh_cmd 'dmesg | grep -c "exceeding its budget"' | expect "the poll function keeps within its budget" '^0$'

# The first unload is with both interfaces up and mini1 in the namespace.
check_unload pairnet
stop_boot
check_sources "$variant/driver"
exit "$status"
