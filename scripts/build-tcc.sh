#!/usr/bin/env bash
# Build TinyCC (used by aot for install-time AOT translation inside Aether Linux).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/work}"
OUT="${OUT:-$ROOT/out}"
TCCVER="${TCCVER:-0.9.27}"
mkdir -p "$WORK/dl" "$OUT"

if [ -f "$WORK/tcc-root/usr/bin/tcc" ] && [ "${FORCE:-0}" != "1" ]; then
  echo "[tcc] already built in $WORK/tcc-root, skipping"
  exit 0
fi

TARBALL="$WORK/dl/tcc-$TCCVER.tar.bz2"
if [ ! -f "$TARBALL" ]; then
  echo "[tcc] downloading tcc-$TCCVER..."
  curl -fL --retry 3 --retry-delay 2 -o "$TARBALL" \
    "https://download.savannah.gnu.org/releases/tinycc/tcc-$TCCVER.tar.bz2" || \
  curl -fL --retry 3 --retry-delay 2 -o "$TARBALL" \
    "https://mirror.ibcp.fr/pub/tinycc/tcc-$TCCVER.tar.bz2"
fi
TDIR="$WORK/tcc-$TCCVER"
if [ ! -d "$TDIR" ]; then
  tar -C "$WORK" -xf "$TARBALL"
fi
cd "$TDIR"
./configure --prefix=/usr >/dev/null
make -j"$(nproc)" >/dev/null
rm -rf "$WORK/tcc-root"
make install DESTDIR="$WORK/tcc-root" >/dev/null
ls -la "$WORK/tcc-root/usr/bin/tcc"
find "$WORK/tcc-root/usr/lib" -maxdepth 3 | head -20
echo "[tcc] done: $WORK/tcc-root"
