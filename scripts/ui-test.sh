#!/usr/bin/env bash
# Host-side (no QEMU) UI layout check for Aurora Desktop + Aether Store.
# Renders a 480x854 phone frame and a 1024x768 desktop frame from the real binaries
# in AURORA_FAKE mode and asserts that the screenshots are non-blank.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/out}"
BIN="$OUT/bin"
T="$OUT/uitest"
rm -rf "$T"; mkdir -p "$T/state/remote" "$T/shots" "$OUT/screens"

python3 - "$ROOT" "$OUT" "$T" <<'PY'
import os, sys
root, out, t = sys.argv[1], sys.argv[2], sys.argv[3]
def uh(s):
    h = 5381
    for c in s: h = (h * 33 + ord(c)) & 0xffffffff
    return h
for url, tag in [('https://example.invalid/official', 'official'),
                 ('https://example.invalid/community', 'community')]:
    d = os.path.join(t, 'state', 'remote', 'r%08x' % uh(url))
    os.makedirs(d, exist_ok=True)
    if tag == 'official':
        lines = ['hello|asp|1.0.0|Hello world bytecode demo|hello.asp|00',
                 'native-hello|axp|1.0.0|Native hello demo|native-hello.axp|00']
    else:
        lines = ['geek-paint|axp|1.0.0|Paint tool by the community|geek-paint.axp|00',
                 'geek-clock|axp|1.0.0|Clock widget by the community|geek-clock.axp|00']
    open(os.path.join(d, 'index.txt'), 'w').write('\n'.join(lines) + '\n')
open(os.path.join(t, 'repo.conf'), 'w').write(
    'official https://example.invalid/official\ncommunity https://example.invalid/community\n')
open(os.path.join(t, 'installed.db'), 'w').write('org.aether.hello|1.0.0\n')
PY

run_desktop() { # $1=name  [env assignments...]
  local name="$1"; shift
  local sock="$T/$name.sock" shot="$T/shots/$name.ppm" log="$T/shots/$name.log"
  rm -f "$sock" "$shot"
  env AURORA_FAKE=1 AURORA_SOCK="$sock" AURORA_DEMO=1 AURORA_SHOT="$shot" \
      AETHER_REPO_CONF="$T/repo.conf" AETHER_LOCAL_REPO="$T/official-index.txt" \
      AET_STATE_DIR="$T/state" AET_INSTALLED_DB="$T/installed.db" \
      "$@" "$BIN/aurora-desktop" > "$log" 2>&1 || true
  if [ ! -s "$shot" ]; then echo "UI TEST FAILED: no screenshot for $name"; cat "$log"; exit 1; fi
  python3 "$ROOT/scripts/ppm2png.py" "$shot" "$T/shots/$name.png" >/dev/null
  python3 - "$shot" "$name" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
pix = data.split(b'\n', 3)[3]
colors = set()
for i in range(0, min(len(pix), 800000) - 3, 3 * 101):
    colors.add(pix[i:i+3])
print("[ui-test] %s: %d distinct colors" % (sys.argv[2], len(colors)))
if len(colors) < 8:
    print("UI TEST FAILED: %s screenshot looks blank" % sys.argv[2]); sys.exit(1)
PY
}

cat > "$T/official-index.txt" <<'EOF'
hello|asp|1.0.0|Hello world bytecode demo|hello.asp|00
native-hello|axp|1.0.0|Native hello demo|native-hello.axp|00
EOF

echo "[ui-test] phone 480x854 + Aether Store"
run_desktop phone-store AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 \
  AURORA_DEMO_APP="$BIN/aurora-store"
grep -q "mode=phone" "$T/shots/phone-store.log" || { echo "UI TEST FAILED: phone mode not reported"; cat "$T/shots/phone-store.log"; exit 1; }

echo "[ui-test] phone 480x854 launcher"
run_desktop phone-launcher AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 \
  AURORA_DEMO_APP=/nonexistent AURORA_DEMO_LAUNCHER=1

echo "[ui-test] phone 480x854 settings (display / appearance / update)"
printf 'brightness=75\nwallpaper=sunset\naccent=0x5ee39a\nnav=gesture\n' > "$T/desktop.conf"
run_desktop phone-settings AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 \
  AETHER_DESKTOP_CONF="$T/desktop.conf" \
  AURORA_DEMO_APP="$BIN/aurora-settings"
grep -q "mode=phone" "$T/shots/phone-settings.log" || { echo "UI TEST FAILED: phone settings not rendered"; cat "$T/shots/phone-settings.log"; exit 1; }
cp "$T/shots/phone-settings.png" "$OUT/screens/settings-phone.png" 2>/dev/null || true

echo "[ui-test] phone 480x854 quick settings sheet"
run_desktop phone-qs AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 AURORA_QS=1 \
  AURORA_DEMO_APP=/nonexistent
cp "$T/shots/phone-qs.png" "$OUT/screens/quick-phone.png" 2>/dev/null || true

echo "[ui-test] desktop 1024x768 Counter (GUI toolkit bytecode app via avm)"
"$BIN/abcc" "$ROOT/packages/counter/app.a" -o "$T/counter.abc" >/dev/null
run_desktop desktop-counter AURORA_W=1024 AURORA_H=768 AURORA_DEMO_APP="$BIN/avm run $T/counter.abc"

echo "[ui-test] desktop 1024x768 + Aether Store"
run_desktop desktop-store AURORA_W=1024 AURORA_H=768 \
  AURORA_DEMO_APP="$BIN/aurora-store"

echo "[ui-test] phone 480x854 Root Manager"
run_desktop phone-root AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 AURORA_DEMO_APP="$BIN/aurora-root"

echo "[ui-test] desktop 1024x768 Aether Browser (file:// page)"
printf '<html><head><title>Test Page</title><script>var x=1;</script></head><body><h1>Hello</h1><p>Text <a href="/a.html">link</a></p></body></html>' > "$T/test.html"
run_desktop desktop-browser AURORA_W=1024 AURORA_H=768 AURORA_DEMO_APP="$BIN/aurora-browser file://$T/test.html"

echo "[ui-test] phone 480x854 lock screen + on-screen keyboard"
run_desktop phone-lock AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 AURORA_DEMO_LOCK=1 AURORA_DEMO_APP=/nonexistent
run_desktop phone-osk AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 AURORA_DEMO_OSK=1 AURORA_DEMO_APP=/nonexistent

echo "[ui-test] desktop 1024x768 launcher with a folder tile"
printf 'f 0 Work\nm 0 Terminal\nm 0 Calculator\n' > "$T/folders.db"
run_desktop desktop-folders AURORA_W=1024 AURORA_H=768 AURORA_DEMO_LAUNCHER=1 AURORA_DEMO_APP=/nonexistent AETHER_FOLDERS="$T/folders.db"

mkdir -p "$OUT/screens"
cp "$T/shots/phone-store.png" "$OUT/screens/store-phone.png" 2>/dev/null || true
echo "UI TEST PASSED: phone + desktop layouts rendered"
