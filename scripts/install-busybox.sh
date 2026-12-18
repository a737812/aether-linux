#!/usr/bin/env bash
# Install a busybox binary + applet symlinks into a rootfs (fallback path).
set -euo pipefail
BB="$1"
R="$2"
mkdir -p "$R/bin" "$R/sbin" "$R/usr/bin" "$R/usr/sbin"
install -m 0755 "$BB" "$R/bin/busybox"
for a in $("$BB" --list); do
  case "$a" in
    init|reboot|poweroff|halt|mdev) d=sbin ;;
    *) d=bin ;;
  esac
  [ -e "$R/$d/$a" ] || ln -sf /bin/busybox "$R/$d/$a"
done
[ -e "$R/bin/sh" ] || ln -sf /bin/busybox "$R/bin/sh"
echo "[busybox] installed applet links into $R"
