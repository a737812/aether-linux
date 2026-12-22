#!/usr/bin/env bash
# Boot the ISO in QEMU with a virtio disk + user-mode NIC:
#  pass 1: fresh persistent storage created, DHCP configured, /system read-only, Aurora Desktop screenshot
#  pass 2: same disk rebooted -> persistent storage reused ("existing")
#  pass 3: phone mode (aether.mobile=1) -> status bar + navigation bar, screenshot
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/out}"
ISO="${1:-$OUT/aether-linux-2.8.0-x86_64.iso}"
SHOTDIR="$OUT/screens"
mkdir -p "$SHOTDIR"
LOG1="$OUT/serial.log"
LOG2="$OUT/serial-boot2.log"
LOG3="$OUT/serial-phone.log"
DISK="$OUT/testdisk.img"
rm -f "$DISK" "$SHOTDIR/desktop.ppm" "$SHOTDIR/mobile.ppm"
dd if=/dev/zero of="$DISK" bs=1M count=64 status=none

boot_guest() { # $1=serial log ; starts qemu in background, sets QPID
  rm -f "$1" "$OUT/mon.sock"
  qemu-system-x86_64 -m 512 -smp 2 -cdrom "$ISO" -display none -vga std \
    -drive file="$DISK",format=raw,if=virtio \
    -netdev user,id=n0 -device virtio-net-pci,netdev=n0 \
    -serial "file:$1" -monitor "unix:$OUT/mon.sock,server,nowait" \
    -no-reboot >/dev/null 2>&1 &
  QPID=$!
}
wait_ready() { # $1=serial log
  for i in $(seq 1 120); do
    if [ -f "$1" ] && grep -q "AURORA_READY" "$1"; then echo "[smoke] AURORA_READY after ${i}s"; return 0; fi
    if ! kill -0 "$QPID" 2>/dev/null; then break; fi
    sleep 1
  done
  echo "SMOKE TEST FAILED: AURORA_READY not seen in $1"
  tail -n 60 "$1" 2>/dev/null || true
  grep -E "avc: *denied" "$1" 2>/dev/null | head -n 15 || true
  kill "$QPID" 2>/dev/null || true
  exit 1
}
screendump() { # $1=monitor sock  $2=ppm out
  python3 - "$1" "$2" <<'PY'
import socket, sys, time
mon, shot = sys.argv[1], sys.argv[2]
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.settimeout(5); s.connect(mon); time.sleep(0.5)
try: s.recv(65536)
except Exception: pass
s.sendall(b'screendump ' + shot.encode() + b'\n')
time.sleep(1.0)
try: print(s.recv(65536).decode(errors='replace').strip())
except Exception: pass
s.close()
PY
}
check_shot() { # $1=ppm  $2=png
  [ -s "$1" ] || { echo "SMOKE TEST FAILED: screenshot $1 not captured"; kill "$QPID" 2>/dev/null || true; exit 1; }
  python3 "$ROOT/scripts/ppm2png.py" "$1" "$2"
  python3 - "$1" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
parts = data.split(b'\n', 3)
pix = parts[3]
colors = set()
for i in range(0, min(len(pix), 400000) - 3, 3 * 97):
    colors.add(pix[i:i+3])
print("distinct sampled colors:", len(colors))
if len(colors) < 8:
    print("SMOKE TEST FAILED: screenshot looks blank"); sys.exit(1)
PY
}

echo "=== pass 1: fresh boot (format disk, DHCP, /system read-only, screenshot) ==="
boot_guest "$LOG1"
wait_ready "$LOG1"
sleep 8
grep -E "aetherd:|aurora-desktop:|AURORA_READY|net:" "$LOG1" || true

# --- assertions pass 1 ---
grep -q "persistent storage on /dev/vda mounted at /data (fresh)" "$LOG1" || {
  echo "SMOKE TEST FAILED: fresh persistent storage not mounted"; exit 1; }
grep -qE "net: .*ip=10\.0\.2\.15" "$LOG1" || {
  echo "SMOKE TEST FAILED: DHCP network configuration not seen on serial"; tail -n 30 "$LOG1"; exit 1; }
grep -q "/system is read-only" "$LOG1" || {
  echo "SMOKE TEST FAILED: /system was not remounted read-only"; tail -n 30 "$LOG1"; exit 1; }
grep -q "service syslog started" "$LOG1" || {
  echo "SMOKE TEST FAILED: syslog service was not started"; tail -n 30 "$LOG1"; exit 1; }
# 2.8.0: SELinux is enforcing by default and aetherd inherits a seccomp-BPF filter
grep -q "selinux: policy loaded .*mode=enforcing" "$LOG1" || {
  echo "SMOKE TEST FAILED: SELinux not enforcing on default boot"; grep -E "selinux:" "$LOG1" | tail -n 10; exit 1; }
grep -q "selinux: labelled" "$LOG1" || {
  echo "SMOKE TEST FAILED: SELinux file labelling did not run"; exit 1; }
grep -q "harden: seccomp-BPF active" "$LOG1" || {
  echo "SMOKE TEST FAILED: aetherd seccomp filter not active"; tail -n 30 "$LOG1"; exit 1; }
grep -qE "audit.*avc: *denied|avc: denied" "$LOG1" && {
  echo "SMOKE TEST FAILED: SELinux denials in enforcing mode"; grep -E "avc: *denied" "$LOG1" | head -n 15; exit 1; }
echo "[smoke] pass 1: SELinux enforcing + seccomp-BPF active, no AVC denials"
echo "[smoke] pass 1: persistent storage formatted + DHCP configured + /system ro + syslog running"

# --- screenshot ---
screendump "$OUT/mon.sock" "$SHOTDIR/desktop.ppm"
sleep 1
check_shot "$SHOTDIR/desktop.ppm" "$SHOTDIR/desktop.png"
kill "$QPID" 2>/dev/null || true
wait "$QPID" 2>/dev/null || true
sleep 1

echo "=== pass 2: reboot with the same disk (persistence) ==="
boot_guest "$LOG2"
wait_ready "$LOG2"
sleep 3
grep -E "persistent storage|AURORA_READY" "$LOG2" || true
grep -q "persistent storage on /dev/vda mounted at /data (existing)" "$LOG2" || {
  echo "SMOKE TEST FAILED: persistent storage not reused on second boot"; tail -n 30 "$LOG2"; kill "$QPID" 2>/dev/null || true; exit 1; }
kill "$QPID" 2>/dev/null || true
wait "$QPID" 2>/dev/null || true

echo "=== pass 3: phone mode (aether.mobile=1, live boot from kernel + initrd) ==="
rm -f "$LOG3" "$OUT/mon3.sock"
qemu-system-x86_64 -m 512 -smp 1 -kernel "$OUT/vmlinuz" -initrd "$OUT/initrd.cpio.gz" \
  -append "rdinit=/sbin/aetherd aether.runlevel=desktop aether.mobile=1 aether.nologin=1 console=tty0 console=ttyS0,115200 loglevel=7" \
  -display none -vga std -net none \
  -serial "file:$LOG3" -monitor "unix:$OUT/mon3.sock,server,nowait" \
  -no-reboot >/dev/null 2>&1 &
QPID=$!
wait_ready "$LOG3"
sleep 4
grep -E "aetherd:.*(phone mode|/system)|AURORA_READY" "$LOG3" || true
grep -q "phone mode" "$LOG3" || {
  echo "SMOKE TEST FAILED: desktop did not start in phone mode"; tail -n 30 "$LOG3"; kill "$QPID" 2>/dev/null || true; exit 1; }
screendump "$OUT/mon3.sock" "$SHOTDIR/mobile.ppm"
sleep 1
check_shot "$SHOTDIR/mobile.ppm" "$SHOTDIR/mobile.png"
kill "$QPID" 2>/dev/null || true
wait "$QPID" 2>/dev/null || true

echo "SMOKE TEST PASSED: desktop + phone mode boot, disk persistence across reboot, DHCP network, /system read-only"
