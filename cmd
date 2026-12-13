sudo nmcli connection add type ethernet ifname "$IFACE" con-name eos-direct \
  ipv4.method manual ipv4.addresses "$LOCAL_IP/30" ipv4.never-default yes \
  ipv6.method disabled \
  connection.autoconnect yes connection.autoconnect-priority 100

sudo nmcli connection up id eos-direct ifname "$IFACE"