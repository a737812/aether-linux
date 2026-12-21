#!/bin/sh
# Aether Linux network bootstrap.
# Reads /etc/aether/net.conf (written by Settings -> Network):
#   mode=dhcp|static  ip= netmask= gateway= dns= wifi_ssid= wifi_psk=
# Brings up the matching interface and configures Wi-Fi (iw / wpa_supplicant),
# static IPv4 or DHCP (udhcpc).
LOG=/dev/console
CONF=/etc/aether/net.conf
MODE=dhcp; IP=""; MASK="255.255.255.0"; GW=""; DNS=""; SSID=""; PSK=""
if [ -f "$CONF" ]; then
  while IFS='=' read -r k v; do
    case "$k" in
      mode) MODE="$v" ;;
      ip) IP="$v" ;;
      netmask) MASK="$v" ;;
      gateway) GW="$v" ;;
      dns) DNS="$v" ;;
      wifi_ssid) SSID="$v" ;;
      wifi_psk) PSK="$v" ;;
    esac
  done < "$CONF"
fi

IFACE=""
i=0
while [ $i -lt 12 ]; do
  # Wi-Fi: prefer a wireless interface if SSID configured
  if [ -n "$SSID" ]; then
    for n in /sys/class/net/*; do
      b=${n##*/}
      [ "$b" = "lo" ] && continue
      if [ -d "/sys/class/net/$b/wireless" ] || [ -d "/sys/class/net/$b/phy80211" ]; then IFACE=$b; break; fi
    done
  fi
  [ -n "$IFACE" ] && break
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

# ---- Wi-Fi association ----
if [ -n "$SSID" ]; then
  echo "net: joining Wi-Fi '$SSID' on $IFACE ..." >>/var/log/net.log 2>&1
  if command -v wpa_supplicant >/dev/null 2>&1 && [ -n "$PSK" ]; then
    WCONF=/tmp/wpa_$IFACE.conf
    printf 'network={\n  ssid="%s"\n  psk="%s"\n  key_mgmt=WPA-PSK\n}\n' "$SSID" "$PSK" > "$WCONF"
    chmod 600 "$WCONF"
    wpa_supplicant -B -i "$IFACE" -c "$WCONF" >>/var/log/net.log 2>&1
  elif command -v iw >/dev/null 2>&1; then
    if [ -n "$PSK" ]; then iw dev "$IFACE" connect "$SSID" key "0:$PSK" >>/var/log/net.log 2>&1
    else iw dev "$IFACE" connect "$SSID" >>/var/log/net.log 2>&1; fi
  else
    echo "net: no iw/wpa_supplicant available for Wi-Fi" >>/var/log/net.log 2>&1
  fi
  # wait briefly for association
  j=0
  while [ $j -lt 8 ]; do
    grep -q "SSID: $SSID" /proc/net/wireless 2>/dev/null && break
    sleep 1
    j=$((j + 1))
  done
fi

# ---- IPv4 configuration ----
if [ "$MODE" = "static" ] && [ -n "$IP" ]; then
  echo "net: static $IP/$MASK via $GW on $IFACE" > $LOG
  ifconfig "$IFACE" "$IP" netmask "$MASK" 2>/dev/null || ip addr add "$IP/$MASK" dev "$IFACE" 2>/dev/null
  if [ -n "$GW" ]; then
    ip route replace default via "$GW" dev "$IFACE" 2>/dev/null || route add default gw "$GW" 2>/dev/null
  fi
  if [ -n "$DNS" ]; then
    : > /etc/resolv.conf
    for s in $(echo "$DNS" | tr ',' ' '); do echo "nameserver $s" >> /etc/resolv.conf; done
  fi
else
  echo "net: interface $IFACE up, requesting DHCP..." > $LOG
  if udhcpc -i "$IFACE" -s /etc/aether/udhcpc.script -q -n -t 6 -T 2 >>/var/log/net.log 2>&1; then
    echo "net: DHCP configured on $IFACE" > $LOG
  else
    echo "net: DHCP failed on $IFACE (link is up only)" > $LOG
  fi
fi
