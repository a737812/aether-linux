#!/usr/bin/env bash
# Build BusyBox (static) for the Aether base userland.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/work}"
OUT="${OUT:-$ROOT/out}"
BBVER="${BBVER:-1.36.1}"
mkdir -p "$WORK/dl" "$OUT"

if [ -f "$OUT/busybox" ] && [ "${FORCE:-0}" != "1" ]; then
  echo "[busybox] $OUT/busybox already built, skipping"
  exit 0
fi

TARBALL="$WORK/dl/busybox-$BBVER.tar.bz2"
BDIR="$WORK/busybox-$BBVER"
ALT="$WORK/busybox-alt"
if [ ! -d "$BDIR" ] && [ ! -d "$ALT" ]; then
  echo "[busybox] downloading busybox-$BBVER..."
  ok=0
  for url in \
    "https://github.com/mirror/busybox/archive/refs/tags/1_36_1.tar.gz" \
    "https://busybox.net/downloads/busybox-$BBVER.tar.bz2"; do
    if curl -fL --connect-timeout 15 --max-time 180 --retry 1 --retry-delay 2 -o "$TARBALL.tmp" "$url"; then
      rm -rf "$ALT"; mkdir -p "$ALT"
      if tar -C "$ALT" -xf "$TARBALL.tmp" 2>/dev/null; then mv "$TARBALL.tmp" "$TARBALL"; ok=1; break; fi
    fi
    rm -f "$TARBALL.tmp"
  done
  if [ "$ok" != "1" ]; then
    if [ -x /bin/busybox ]; then
      echo "[busybox] download failed; falling back to system busybox-static"
      cp -f /bin/busybox "$OUT/busybox"; chmod 0755 "$OUT/busybox"; ls -la "$OUT/busybox"; exit 0
    fi
    echo "[busybox] download failed and no system busybox-static available"; exit 1
  fi
fi
if [ -d "$ALT" ]; then
  SUB="$(ls -d "$ALT"/*/ | head -n1)"
  mv "$SUB" "$BDIR"; rm -rf "$ALT"
fi
cd "$BDIR"
make defconfig >/dev/null
sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/' .config
grep -q '^CONFIG_STATIC=y' .config || echo 'CONFIG_STATIC=y' >> .config
# newer kernel headers dropped CBQ constants; disable the tc applet
sed -i 's/^CONFIG_TC=y/# CONFIG_TC is not set/' .config
enable_cfg() {
  if grep -q "^# CONFIG_$1 is not set" .config; then sed -i "s/^# CONFIG_$1 is not set/CONFIG_$1=y/" .config
  elif grep -q "^CONFIG_$1=" .config; then sed -i "s/^CONFIG_$1=.*/CONFIG_$1=y/" .config
  else echo "CONFIG_$1=y" >> .config; fi
}
for sym in UDHCPC IP IFCONFIG ROUTE MKFS_EXT2 PING NSLOOKUP; do
  enable_cfg "$sym"
done
make oldconfig </dev/null >/dev/null 2>&1 || true
make -j"$(nproc)" >/dev/null || { echo "[busybox] build failed; falling back to system busybox-static"; if [ -x /bin/busybox ]; then cp -f /bin/busybox "$OUT/busybox"; chmod 0755 "$OUT/busybox"; exit 0; fi; exit 1; }
cp -f busybox "$OUT/busybox"
ls -la "$OUT/busybox"
echo "[busybox] done: $OUT/busybox"
