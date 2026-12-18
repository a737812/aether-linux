#!/usr/bin/env bash
# Build all first-party Aether components (init, aet, AetherRT, Aurora Desktop, apps).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/out}"
mkdir -p "$OUT/bin"
make -C "$ROOT/system" BUILD="$OUT/bin" clean >/dev/null
make -C "$ROOT/system" BUILD="$OUT/bin" -j"$(nproc)"
ls -la "$OUT/bin"
echo "[system] built: $(ls "$OUT/bin" | wc -l) binaries in $OUT/bin"
