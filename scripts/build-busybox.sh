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
if [ ! -f "$TARBALL" ]; then
  echo "[busybox] downloading busybox-$BBVER..."
  ok=0
  for url in \
    "https://mirrors.edge.kernel.org/busybox.net/busybox-$BBVER.tar.bz2" \
    "https://busybox.net/downloads/busybox-$BBVER.tar.bz2"; do
    if curl -fL --connect-timeout 15 --max-time 240 --retry 2 --retry-delay 2 -o "$TARBALL" "$url"; then ok=1; break; fi
    rm -f "$TARBALL"
  done
  [ "$ok" = "1" ] || { echo "[busybox] download failed"; exit 1; }
fi
BDIR="$WORK/busybox-$BBVER"
if [ ! -d "$BDIR" ]; then
  tar -C "$WORK" -xf "$TARBALL"
fi
cd "$BDIR"
make defconfig >/dev/null
sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/' .config
grep -q '^CONFIG_STATIC=y' .config || echo 'CONFIG_STATIC=y' >> .config
# newer kernel headers dropped CBQ constants; disable the tc applet
sed -i 's/^CONFIG_TC=y/# CONFIG_TC is not set/' .config
make oldconfig </dev/null >/dev/null 2>&1 || true
make -j"$(nproc)" >/dev/null
cp -f busybox "$OUT/busybox"
ls -la "$OUT/busybox"
echo "[busybox] done: $OUT/busybox"
