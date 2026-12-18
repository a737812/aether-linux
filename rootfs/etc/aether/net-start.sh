#!/bin/sh
# Aether Linux network bootstrap: bring up the first non-loopback interface and run DHCP.
LOG=/dev/console
IFACE=""
i=0
while [ $i -lt 12 ]; do
  for n in /sys/class/net/*; do
    b=${n##*/}
    [ "$b" = "lo" ] && continue
    IFACE=$b
    break
  done
  [ -n "$IFACE" ] && break
  sleep 1
  i=$((i + 1))
done
if [ -z "$IFACE" ]; then
  echo "net: no network interface found" > $LOG
  exit 0
fi
ip link set dev "$IFACE" up 2>/dev/null || ifconfig "$IFACE" up 2>/dev/null
echo "net: interface $IFACE up, requesting DHCP..." > $LOG
if udhcpc -i "$IFACE" -s /etc/aether/udhcpc.script -q -n -t 6 -T 2 >>/var/log/net.log 2>&1; then
  echo "net: DHCP configured on $IFACE" > $LOG
else
  echo "net: DHCP failed on $IFACE (link is up only)" > $LOG
fi
