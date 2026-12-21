#!/bin/bash
# Tests for v2.5.0 additions: GUI input/list controls (JIT + interpreter),
# browser CSS/image/JS engines, and hardware audio output.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
fail=0
echo "== GUI controls (abcc/avm, interpreter vs JIT) =="
gcc -O2 -o "$OUT/avm" "$ROOT/system/runtime/avm.c" "$ROOT/system/runtime/abc.c" \
    "$ROOT/system/runtime/aetrt.c" "$ROOT/system/runtime/agp_rt.c" \
    "$ROOT/system/runtime/jit_x64.c" "$ROOT/system/runtime/jit_arm64.c" || fail=1
gcc -O2 -o "$OUT/abcc" "$ROOT/system/runtime/abcc.c" "$ROOT/system/runtime/abc.c" || fail=1
"$OUT/abcc" "$ROOT/tools/tests/gui_controls.a" -o "$OUT/gui.abc" || { echo "FAIL: abcc gui_controls"; fail=1; }
AETHER_JIT=0 "$OUT/avm" "$OUT/gui.abc" >/dev/null && echo "  interpreter: OK" || { echo "FAIL: gui interpreter"; fail=1; }
AETHER_JIT=1 "$OUT/avm" "$OUT/gui.abc" >/dev/null && echo "  JIT: OK" || { echo "FAIL: gui JIT"; fail=1; }

echo "== Browser CSS / inline style / image decode / JS subset =="
python3 - "$OUT/test.png" <<'PY'
import struct, zlib, sys
w, h = 3, 2
raw = b''
for y in range(h):
    raw += b'\0' + bytes([255, 0, 0, 0, 255, 0, 0, 0, 255] if y == 0 else [10, 20, 30] * 3)
def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b'')
open(sys.argv[1], 'wb').write(png)
PY
gcc -O2 -w -o "$OUT/bparse" "$ROOT/tools/tests/browser_parse_test.c" \
    "$ROOT/system/common/ui.c" "$ROOT/system/common/agp_client.c" -lm || fail=1
if "$OUT/bparse" "$OUT/test.png"; then echo "  browser parse: OK"; else echo "FAIL: browser parse"; fail=1; fi

echo "== Audio (ALSA raw ioctl) =="
gcc -O2 -w -o "$OUT/aurora-audio" "$ROOT/system/aurora/aurora-audio.c" -lm || fail=1
# Syntax check of network/installer scripts
for shf in "$ROOT/rootfs/etc/aether/net-start.sh" "$ROOT/scripts/aether-sysinstall.sh"; do
    sh -n "$shf" && echo "  sh -n $(basename "$shf"): OK" || { echo "FAIL: sh -n $shf"; fail=1; }
done
"$OUT/aurora-audio" list >/dev/null 2>&1
if [ -w /dev/snd/pcmC0D0p ] || ls /dev/snd/pcmC*D*p >/dev/null 2>&1; then
    if "$OUT/aurora-audio" beep 660 80 >/dev/null 2>&1; then echo "  ALSA beep: OK"; else echo "FAIL: ALSA beep"; fail=1; fi
else
    echo "  ALSA beep: skipped (no /dev/snd PCM device in this environment)"
fi

if [ "$fail" = 0 ]; then echo "NEW FEATURES: OK"; else echo "NEW FEATURES: FAILED"; exit 1; fi
