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
TDIR="$WORK/tcc-$TCCVER"
if [ ! -d "$TDIR" ]; then
  if [ ! -f "$TARBALL" ]; then
    echo "[tcc] downloading tcc-$TCCVER..."
    ok=0
    for url in \
      "https://github.com/TinyCC/tinycc/archive/refs/tags/mob-$TCCVER.tar.gz" \
      "https://download.savannah.gnu.org/releases/tinycc/tcc-$TCCVER.tar.bz2"; do
      if curl -fL --connect-timeout 15 --max-time 240 --retry 2 --retry-delay 2 -o "$TARBALL.tmp" "$url"; then
        mv "$TARBALL.tmp" "$TARBALL"; ok=1; break
      fi
      rm -f "$TARBALL.tmp"
    done
    [ "$ok" = "1" ] || { echo "[tcc] download failed"; exit 1; }
  fi
  tar -C "$WORK" -xf "$TARBALL"
  if [ ! -d "$TDIR" ] && [ -d "$WORK/tinycc-mob-$TCCVER" ]; then
    mv "$WORK/tinycc-mob-$TCCVER" "$TDIR"
  fi
fi
cd "$TDIR"
rm -rf "$WORK/tcc-root"
built=0
if ./configure --prefix=/usr >/dev/null && make -j"$(nproc)" >/dev/null && make install DESTDIR="$WORK/tcc-root" >/dev/null; then
  built=1
fi
if [ "$built" != "1" ] && [ -x /usr/bin/tcc ]; then
  echo "[tcc] source build failed; falling back to system tcc package files"
  rm -rf "$WORK/tcc-root"; mkdir -p "$WORK/tcc-root/usr/bin" "$WORK/tcc-root/usr/lib/x86_64-linux-gnu"
  cp /usr/bin/tcc "$WORK/tcc-root/usr/bin/tcc"
  cp -a /usr/lib/x86_64-linux-gnu/tcc "$WORK/tcc-root/usr/lib/x86_64-linux-gnu/" 2>/dev/null || true
fi
[ -x "$WORK/tcc-root/usr/bin/tcc" ] || { echo "[tcc] failed"; exit 1; }
ls -la "$WORK/tcc-root/usr/bin/tcc"
find "$WORK/tcc-root/usr/lib" -maxdepth 3 | head -20
echo "[tcc] done: $WORK/tcc-root"
