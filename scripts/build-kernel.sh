#!/usr/bin/env bash
# Build the Linux kernel (bzImage) with the Aether config fragment.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/work}"
OUT="${OUT:-$ROOT/out}"
KVER="${KVER:-6.6.140}"
mkdir -p "$WORK/dl" "$OUT"

if [ -f "$OUT/vmlinuz" ] && [ "${FORCE:-0}" != "1" ]; then
  echo "[kernel] $OUT/vmlinuz already built, skipping (FORCE=1 to rebuild)"
  exit 0
fi
KDIR="$WORK/linux-$KVER"
if [ -f "$KDIR/arch/x86/boot/bzImage" ] && [ "${FORCE:-0}" != "1" ]; then
  echo "[kernel] reusing cached build tree $KDIR"
  cp -f "$KDIR/arch/x86/boot/bzImage" "$OUT/vmlinuz"
  ls -la "$OUT/vmlinuz"
  exit 0
fi

TARBALL="$WORK/dl/linux-$KVER.tar.xz"
if [ ! -f "$TARBALL" ]; then
  echo "[kernel] downloading linux-$KVER..."
  curl -fL --connect-timeout 15 --max-time 600 --retry 3 --retry-delay 2 -o "$TARBALL" \
    "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-$KVER.tar.xz"
fi
if [ ! -d "$KDIR" ]; then
  echo "[kernel] extracting..."
  tar -C "$WORK" -xf "$TARBALL"
fi
cd "$KDIR"
make defconfig >/dev/null
./scripts/kconfig/merge_config.sh -m .config "$ROOT/scripts/aether.config" >/dev/null
make olddefconfig >/dev/null
make -j"$(nproc)" bzImage
cp -f arch/x86/boot/bzImage "$OUT/vmlinuz"
ls -la "$OUT/vmlinuz"
echo "[kernel] done: $OUT/vmlinuz"
