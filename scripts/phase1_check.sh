#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

if (( $# < 1 || $# > 2 )); then
    printf 'Usage: bash phase1_check.sh {host|client} [ethernet_interface]\n' >&2
    exit 2
fi

role=$1
interface=${2:-eth0}
case "$role" in
    host)
        local_ip=192.168.77.2
        peer_ip=192.168.77.1
        ;;
    client)
        local_ip=192.168.77.1
        peer_ip=192.168.77.2
        ;;
    *)
        printf 'Expected role host or client, got %s\n' "$role" >&2
        exit 2
        ;;
esac

fail() {
    printf 'PHASE1_LINK=FAIL role=%s interface=%s reason=%s\n' "$role" "$interface" "$1" >&2
    exit 1
}

if ! command -v ip >/dev/null || ! command -v ping >/dev/null; then
    fail 'Install iproute2 and iputils-ping.'
fi

printf 'role=%s hostname=%s boot_id=%s\n' "$role" "$(hostname)" \
    "$(< /proc/sys/kernel/random/boot_id)"
printf 'interface=%s local_ipv4=%s/30 peer_ipv4=%s\n' "$interface" "$local_ip" "$peer_ip"

link=$(ip -o link show dev "$interface") || fail 'Interface lookup failed.'
printf 'link=%s\n' "$link"
flags=${link#*<}
flags=${flags%%>*}
if [[ ,$flags, != *,LOWER_UP,* ]]; then
    fail 'No Ethernet carrier. Check both boards and the cable.'
fi
if [[ -d /sys/class/net/$interface/wireless || -e /sys/class/net/$interface/phy80211 ]]; then
    fail 'Select the Ethernet interface.'
fi

addresses=$(ip -o -4 address show dev "$interface") || fail 'IPv4 address lookup failed.'
printf 'addresses=%s\n' "$addresses"
if ! awk -v cidr="$local_ip/30" '$4 == cidr { found = 1 } END { exit !found }' <<< "$addresses"; then
    fail "Expected $local_ip/30 on this interface."
fi

route=$(ip -4 route get "$peer_ip" from "$local_ip") || fail 'Peer route lookup failed.'
printf 'peer_route=%s\n' "$route"
read -r route_line <<< "$route"
if [[ " $route_line " != *" dev $interface "* || " $route_line " == *" via "* ]]; then
    fail 'The peer route must use the Ethernet interface directly.'
fi

default_route=$(ip -4 route show default dev "$interface") || fail 'Default route lookup failed.'
if [[ -n "$default_route" ]]; then
    printf 'ethernet_default_route=%s\n' "$default_route"
    fail 'The direct interface has a default IPv4 route.'
fi

if ! ping -n -I "$local_ip" -c 4 -w 6 "$peer_ip"; then
    fail 'Expected four ping replies from the peer.'
fi

printf 'PHASE1_LINK=PASS role=%s\n' "$role"
