#!/usr/bin/env bash
# Boot the ISO in QEMU, wait for Aurora Desktop (AURORA_READY on serial),
# grab a screenshot from the QEMU monitor and verify it is non-blank.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/out}"
ISO="${1:-$OUT/aether-linux-0.1.0-x86_64.iso}"
LOG="$OUT/serial.log"
SHOTDIR="$OUT/screens"
mkdir -p "$SHOTDIR"
rm -f "$LOG" "$OUT/mon.sock" "$SHOTDIR/desktop.ppm" "$SHOTDIR/desktop.png"

qemu-system-x86_64 -m 512 -smp 2 -cdrom "$ISO" -display none -vga std \
  -serial "file:$LOG" -monitor "unix:$OUT/mon.sock,server,nowait" \
  -no-reboot -net none >/dev/null 2>&1 &
QPID=$!

ok=0
for i in $(seq 1 120); do
  if [ -f "$LOG" ] && grep -q "AURORA_READY" "$LOG"; then ok=1; break; fi
  if ! kill -0 "$QPID" 2>/dev/null; then break; fi
  sleep 1
done

if [ "$ok" -ne 1 ]; then
  echo "SMOKE TEST FAILED: AURORA_READY not seen on serial console within 120s"
  echo "---- serial.log (tail) ----"
  tail -n 60 "$LOG" 2>/dev/null || true
  kill "$QPID" 2>/dev/null || true
  exit 1
fi
echo "[smoke] AURORA_READY seen after ${i}s"
grep -E "aetherd:|aurora-desktop:|AURORA_READY" "$LOG" || true

sleep 3
python3 - "$OUT/mon.sock" "$SHOTDIR/desktop.ppm" <<'PY'
import socket, sys, time
mon, shot = sys.argv[1], sys.argv[2]
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.settimeout(5)
s.connect(mon)
time.sleep(0.5)
try: s.recv(65536)
except Exception: pass
s.sendall(b'screendump ' + shot.encode() + b'\n')
time.sleep(1.0)
try: print(s.recv(65536).decode(errors='replace').strip())
except Exception: pass
s.close()
PY

sleep 1
if [ ! -s "$SHOTDIR/desktop.ppm" ]; then
  echo "SMOKE TEST FAILED: screenshot not captured"; kill "$QPID" 2>/dev/null || true; exit 1
fi
python3 "$ROOT/scripts/ppm2png.py" "$SHOTDIR/desktop.ppm" "$SHOTDIR/desktop.png"

# verify screenshot is not blank (count distinct colors via python)
python3 - "$SHOTDIR/desktop.ppm" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
# P6\nW H\n255\n
parts = data.split(b'\n', 3)
pix = parts[3]
colors = set()
for i in range(0, min(len(pix), 400000) - 3, 3 * 97):
    colors.add(pix[i:i+3])
print("distinct sampled colors:", len(colors))
if len(colors) < 8:
    print("SMOKE TEST FAILED: screenshot looks blank")
    sys.exit(1)
PY

kill "$QPID" 2>/dev/null || true
wait "$QPID" 2>/dev/null || true
echo "SMOKE TEST PASSED: Aurora Desktop booted in QEMU and rendered a non-blank screenshot"
