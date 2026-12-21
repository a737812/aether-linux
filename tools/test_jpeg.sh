#!/usr/bin/env bash
# tools/test_jpeg.sh — regression test for the baseline JPEG decoder that lives
# in system/aurora/aurora-jpeg.h (reached through system/aurora/aurora-img.h).
#
#   1. decodes the three committed samples (dims + known statistics, and a
#      pixel-exact MAE comparison against Pillow when Pillow is available)
#   2. with Pillow: encodes 64x48 4:4:4 / 4:2:2 / 4:2:0 images, decodes them and
#      compares every channel against Pillow's own decoder (MAE <= 25)
#   3. decodes a hand-built multi-scan (one scan per component) baseline JPEG
#      with DRI restart markers  (pure python3, no Pillow needed)
#   4. truncated / garbage / progressive / CMYK input must be rejected, never
#      crash (also re-run under AddressSanitizer when the sanitizer is present)
#   5. random byte mutations must not crash or hang
#
# Final line on success: "JPEG: OK"
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
TESTS="$ROOT/tools/tests"
CC=${CC:-gcc}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

fail() { echo "  FAIL: $*"; echo "JPEG: FAIL"; exit 1; }
ok()   { echo "  ok: $*"; }

HAVE_PY=0
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sys' >/dev/null 2>&1; then HAVE_PY=1; fi
HAVE_PIL=0
if [ "$HAVE_PY" = 1 ] && python3 -c 'import PIL' >/dev/null 2>&1; then HAVE_PIL=1; fi

echo "== building jpeg_test (-Wall -Wextra -std=c99)"
$CC -O2 -std=c99 -Wall -Wextra -o "$TMP/jpeg_test" "$TESTS/jpeg_test.c" \
    || fail "gcc failed"
ok "compiled"
echo "   Pillow: $([ "$HAVE_PIL" = 1 ] && echo yes || echo 'no (skipping PIL comparisons)')"

# ---------------------------------------------------------------- helpers ----
# mae <jpg> <raw.rgb> <max_mae> -> prints "MAE r g b overall", fails above max
mae_check() {
    local jpg="$1" raw="$2" lim="$3" res
    res=$(python3 - "$jpg" "$raw" "$lim" <<'PY'
import sys
from PIL import Image
jpg, raw, lim = sys.argv[1], sys.argv[2], float(sys.argv[3])
im = Image.open(jpg).convert("RGB")
ref = im.tobytes()
got = open(raw, "rb").read()
if len(ref) != len(got):
    print("LEN mismatch %d vs %d" % (len(ref), len(got)))
    sys.exit(1)
n = len(ref) // 3
per = []
for c in range(3):
    s = sum(abs(ref[i] - got[i]) for i in range(c, len(ref), 3))
    per.append(s / float(n))
overall = sum(per) / 3.0
print("MAE %.3f %.3f %.3f overall %.3f" % (per[0], per[1], per[2], overall))
if max(per) > lim:
    sys.exit(1)
PY
) || { echo "     $res"; return 1; }
echo "     $res"
return 0
}

# ---------------------------------------------------------------- 1 ----
echo "== 1. committed samples"
check_sample() {  # file w h meanR meanG meanB min_channel_span
    local f="$TESTS/$1" out dim mean span
    [ -f "$f" ] || fail "missing sample $1"
    out=$("$TMP/jpeg_test" "$f" --raw "$TMP/s.rgb") || fail "$1: decode failed"
    dim=$(printf '%s\n' "$out" | head -1)
    [ "$dim" = "$2 $3" ] || fail "$1: size '$dim', expected '$2 $3'"
    mean=$(printf '%s\n' "$out" | awk '$1=="mean"{print $2, $3, $4}')
    awk -v got="$mean" -v e="$4 $5 $6" 'BEGIN{
        split(got,g," "); split(e,x," ");
        for (i=1;i<=3;i++) { d=g[i]-x[i]; if (d<0) d=-d; if (d>8) exit 1 }
    }' || fail "$1: mean RGB '$mean' differs from expected '$4 $5 $6' by more than 8"
    # every channel must span a wide range -> image is not monochrome / empty
    span=$(printf '%s\n' "$out" | awk '$1=="range"{print $2,$3,$4,$5,$6,$7}')
    awk -v s="$span" -v lim="$7" 'BEGIN{
        split(s,v," ");
        for (i=1;i<=6;i+=2) if (v[i+1]-v[i] < lim) exit 1
    }' || fail "$1: channel range too flat ($span)"
    if [ "$HAVE_PIL" = 1 ]; then
        mae_check "$f" "$TMP/s.rgb" 30 || fail "$1: MAE against Pillow above 30"
    fi
    ok "$1 $dim mean=[$mean] range=[$span]"
}
check_sample jpeg_rgb420.jpg 32 24 143 118 135 16
check_sample jpeg_gray.jpg   24 16 144 144 144 16
check_sample jpeg_rgb444.jpg 16 16 145 117 136 16

# ---------------------------------------------------------------- 2 ----
if [ "$HAVE_PIL" = 1 ]; then
    echo "== 2. PIL generated images: 64x48 4:4:4/4:2:2/4:2:0 (q80) + odd sizes"
    python3 - "$TMP" <<'PY'
import sys
from PIL import Image, ImageDraw
out = sys.argv[1]

def make(w, h):
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            r = int(30 + 200 * x / (w - 1))
            g = int(20 + 210 * y / (h - 1))
            b = int(150 + 90 * ((x + y) % 23) / 22.0)
            px[x, y] = (min(255, r), min(255, g), min(255, b))
    d = ImageDraw.Draw(im)
    d.ellipse([w // 8, h // 8, w // 2, h // 2], fill=(250, 240, 30))
    if w >= 12 and h >= 12:
        d.rectangle([w // 2 + 2, h // 2 + 2, w - 4, h - 4], fill=(20, 60, 200))
    d.line([0, h - 1, w - 1, 0], fill=(255, 255, 255))
    return im

big = make(64, 48)
for name, ss in (("t444", 0), ("t422", 1), ("t420", 2)):
    big.save("%s/%s.jpg" % (out, name), "JPEG", quality=80, subsampling=ss)
# odd sizes exercise the padded MCU / edge block handling
make(33, 17).save("%s/o420.jpg" % out, "JPEG", quality=80, subsampling=2)
make(65, 47).save("%s/o422.jpg" % out, "JPEG", quality=80, subsampling=1)
make(17, 9).save("%s/o444.jpg" % out, "JPEG", quality=80, subsampling=0)
make(64, 48).convert("L").save("%s/ogray.jpg" % out, "JPEG", quality=70)
PY
    for spec in t444:64x48 t422:64x48 t420:64x48 o420:33x17 o422:65x47 o444:17x9 ogray:64x48; do
        name=${spec%%:*}; want=${spec##*:}; want="${want/x/ }"
        "$TMP/jpeg_test" "$TMP/$name.jpg" --raw "$TMP/$name.rgb" >"$TMP/$name.txt" \
            || fail "$name: decode failed"
        dim=$(head -1 "$TMP/$name.txt")
        [ "$dim" = "$want" ] || fail "$name: size '$dim', expected '$want'"
        echo "   $name: $dim"
        mae_check "$TMP/$name.jpg" "$TMP/$name.rgb" 25 || fail "$name: MAE above 25"
        ok "$name matches Pillow"
    done
else
    echo "== 2. skipped (Pillow not available)"
fi

# ---------------------------------------------------------------- 3 ----
if [ "$HAVE_PY" = 1 ]; then
echo "== 3. hand-built JPEGs: multi-scan + DRI restarts, 16-bit DQT tables"
python3 - "$TMP/multiscan.jpg" "$TMP/dqt16.jpg" <<'PY'
# (a) 16x16 4:2:0 baseline JPEG, three non-interleaved scans (Y, Cb, Cr),
# a DRI restart interval of 2 blocks in the luma scan, DC-only blocks,
# quantisation table of all ones -> Y|Cb|Cr = 128|133|128 -> RGB(128,126,137).
# (b) 8x8 4:4:4 baseline JPEG with 16-bit quantisation tables (Pq = 1) and a
# single interleaved scan -> flat RGB(128,128,128).
import sys
out, out2 = sys.argv[1], sys.argv[2]

def seg(marker, payload):
    return bytes([0xFF, marker]) + (len(payload) + 2).to_bytes(2, "big") + payload

def byte_bits(bits):
    """pack a bit string, pad the last byte with 1-bits"""
    bits += "1" * ((8 - len(bits) % 8) % 8)
    return bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))

data = b"\xFF\xD8"

# DQT table 0: 64 entries of 1 (baseline, 8 bit)
data += seg(0xDB, bytes([0x00]) + bytes([1] * 64))

# DHT DC table 0: symbols {0: "0", 6: "10"}
data += seg(0xC4, bytes([0x00]) + bytes([1, 1] + [0] * 14) + bytes([0, 6]))
# DHT AC table 0: symbol 0x00 (EOB) -> "0"
data += seg(0xC4, bytes([0x10]) + bytes([1] + [0] * 15) + bytes([0x00]))

# SOF0: 8 bit, 16x16, 3 components, Y 2x2, Cb 1x1, Cr 1x1, all quant table 0
data += seg(0xC0, bytes([8]) + (16).to_bytes(2, "big") + (16).to_bytes(2, "big") + bytes([
    3, 1, 0x22, 0, 2, 0x11, 0, 3, 0x11, 0]))

# DRI: restart interval of 2 blocks
data += seg(0xDD, bytes([0x00, 0x02]))

def sos(cs, tdta, bits, restart=False):
    hdr = seg(0xDA, bytes([1, cs, tdta, 0, 63, 0]))
    body = b""
    if restart:
        half = len(bits) // 2
        body += byte_bits(bits[:half]) + b"\xFF\xD0" + byte_bits(bits[half:])
    else:
        body += byte_bits(bits)
    return hdr + body

# Y scan: 4 blocks (2x2), DC diff 0 then EOB each -> "00" per block, RST0 after 2
data += sos(1, 0x00, "00" * 4, restart=True)
# Cb scan: 1 block, DC = +40 (category 6, extra bits 101000), EOB
data += sos(2, 0x00, "10" + "101000" + "0")
# Cr scan: 1 block, DC diff 0, EOB
data += sos(3, 0x00, "00")
data += b"\xFF\xD9"

open(out, "wb").write(data)

# ---- (b) 16-bit DQT variant -------------------------------------------------
d2 = b"\xFF\xD8"
d2 += seg(0xDB, bytes([0x10]) + b"".join((1).to_bytes(2, "big") for _ in range(64)))
d2 += seg(0xC4, bytes([0x00]) + bytes([1] + [0] * 15) + bytes([0]))       # DC tab0
d2 += seg(0xC4, bytes([0x10]) + bytes([1] + [0] * 15) + bytes([0x00]))    # AC tab0
d2 += seg(0xC0, bytes([8]) + (8).to_bytes(2, "big") + (8).to_bytes(2, "big") + bytes([
    3, 1, 0x11, 0, 2, 0x11, 0, 3, 0x11, 0]))
d2 += seg(0xDA, bytes([3, 1, 0x00, 2, 0x00, 3, 0x00, 0, 63, 0])) + byte_bits("00" * 3)
d2 += b"\xFF\xD9"
open(out2, "wb").write(d2)
PY
    "$TMP/jpeg_test" "$TMP/multiscan.jpg" --raw "$TMP/ms.rgb" >"$TMP/ms.txt" \
        || fail "multiscan: decode failed"
    dim=$(head -1 "$TMP/ms.txt")
    [ "$dim" = "16 16" ] || fail "multiscan: size '$dim', expected '16 16'"
    # every pixel must be the decoded flat colour (128,126,137) +/- 2
    python3 - "$TMP/ms.rgb" <<'PY' || fail "multiscan: wrong pixels"
import sys
buf = open(sys.argv[1], "rb").read()
assert len(buf) == 16 * 16 * 3, len(buf)
exp = (128, 126, 137)
for i in range(0, len(buf), 3):
    for c in range(3):
        if abs(buf[i + c] - exp[c]) > 2:
            print("pixel %d: %s != %s" % (i // 3, tuple(buf[i:i+3]), exp))
            sys.exit(1)
print("     flat colour %s as expected" % (tuple(buf[0:3]),))
PY
    if [ "$HAVE_PIL" = 1 ]; then
        mae_check "$TMP/multiscan.jpg" "$TMP/ms.rgb" 5 || fail "multiscan: MAE vs Pillow above 5"
    fi
    ok "multi-scan + restart markers"

    "$TMP/jpeg_test" "$TMP/dqt16.jpg" --raw "$TMP/dq.rgb" >"$TMP/dq.txt" \
        || fail "dqt16: decode failed"
    dim=$(head -1 "$TMP/dq.txt")
    [ "$dim" = "8 8" ] || fail "dqt16: size '$dim', expected '8 8'"
    python3 - "$TMP/dq.rgb" <<'PY' || fail "dqt16: wrong pixels"
import sys
buf = open(sys.argv[1], "rb").read()
assert len(buf) == 8 * 8 * 3, len(buf)
for i in range(0, len(buf), 3):
    if list(buf[i:i+3]) != [128, 128, 128]:
        print("pixel %d: %s != [128, 128, 128]" % (i // 3, list(buf[i:i+3])))
        sys.exit(1)
PY
    ok "16-bit quantisation tables"
else
    echo "== 3. skipped (python3 not available)"
fi

# ---------------------------------------------------------------- 4 ----
echo "== 4. malformed input must be rejected (no crash, no hang)"
mkdir -p "$TMP/bad"
SRC="$TESTS/jpeg_rgb420.jpg"
SIZE=$(wc -c < "$SRC" | tr -d ' ')
for pct in 20 40 60 80 90; do
    head -c $(( SIZE * pct / 100 )) "$SRC" > "$TMP/bad/trunc$pct.jpg"
done
printf '\377\330\377' > "$TMP/bad/soi_only.jpg"
printf '\377\330\377\331' > "$TMP/bad/soi_eoi.jpg"
: > "$TMP/bad/empty.jpg"
if [ "$HAVE_PY" = 1 ]; then
python3 - "$SRC" "$TMP/bad" <<'PY'
import os, sys
src = open(sys.argv[1], "rb").read()
d = sys.argv[2]
# 0xFF 0xD8 followed by pseudo random junk (deterministic LCG)
s = 12345
junk = bytearray(b"\xFF\xD8")
for _ in range(2000):
    s = (s * 1103515245 + 12345) & 0x7FFFFFFF
    junk.append((s >> 16) & 0xFF)
open(os.path.join(d, "junk.jpg"), "wb").write(bytes(junk))
# valid header, entropy data replaced by fill bytes
bad = bytearray(src)
for i in range(len(bad) // 2, len(bad)):
    bad[i] = 0xFF
open(os.path.join(d, "ff_entropy.jpg"), "wb").write(bytes(bad))
# SOF segment length patched to 0xFFFF (out of range)
bad = bytearray(src)
i = bad.find(b"\xFF\xC0")
if i > 0:
    bad[i + 2] = 0xFF
    bad[i + 3] = 0xFF
open(os.path.join(d, "badlen.jpg"), "wb").write(bytes(bad))
# DQT length of 0
bad = bytearray(src)
i = bad.find(b"\xFF\xDB")
if i > 0:
    bad[i + 2] = 0x00
    bad[i + 3] = 0x01
open(os.path.join(d, "zero_len.jpg"), "wb").write(bytes(bad))
PY
fi
nbad=0
for f in "$TMP"/bad/*.jpg; do
    timeout 20 "$TMP/jpeg_test" "$f" >/dev/null 2>&1
    rc=$?
    [ "$rc" = 1 ] || fail "$(basename "$f"): expected rejection (rc=1), got rc=$rc"
    nbad=$((nbad + 1))
done
ok "$nbad malformed files rejected cleanly"

# progressive / CMYK images are not supported and must be refused
if [ "$HAVE_PIL" = 1 ]; then
    python3 - "$TMP/bad" <<'PY'
import sys
from PIL import Image
d = sys.argv[1]
im = Image.new("RGB", (24, 16), (200, 60, 30))
im.save("%s/prog.jpg" % d, "JPEG", quality=80, progressive=True)
im.convert("CMYK").save("%s/cmyk.jpg" % d, "JPEG", quality=80)
PY
    for f in prog cmyk; do
        timeout 20 "$TMP/jpeg_test" "$TMP/bad/$f.jpg" >/dev/null 2>&1
        [ "$?" = 1 ] || fail "$f.jpg: expected rejection"
    done
    ok "progressive + CMYK rejected"
else
    echo "   (progressive/CMYK check skipped, needs Pillow)"
fi

# ---------------------------------------------------------------- 5 ----
if [ "$HAVE_PY" = 1 ]; then
echo "== 5. random byte mutations must not crash or hang"
ASAN=""
if $CC -fsanitize=address -o "$TMP/jpeg_test_asan" "$TESTS/jpeg_test.c" >/dev/null 2>&1 \
   && "$TMP/jpeg_test_asan" "$TESTS/jpeg_gray.jpg" >/dev/null 2>&1; then
    ASAN="$TMP/jpeg_test_asan"
    ok "AddressSanitizer build available"
else
    echo "   (AddressSanitizer not available, using the plain build)"
fi
python3 - "$TESTS/jpeg_rgb420.jpg" "$TMP/mut" <<'PY'
import os, sys
src = open(sys.argv[1], "rb").read()
d = sys.argv[2]
os.makedirs(d, exist_ok=True)
s = 987654321
def rnd(n):
    global s
    s = (s * 1103515245 + 12345) & 0x7FFFFFFF
    return (s >> 8) % n
for k in range(120):
    b = bytearray(src)
    for _ in range(1 + rnd(6)):
        b[rnd(len(b))] = rnd(256)
    open(os.path.join(d, "m%03d.jpg" % k), "wb").write(bytes(b))
PY
nm=0
for f in "$TMP"/mut/*.jpg; do
    for bin in "$TMP/jpeg_test" $ASAN; do
        timeout 20 "$bin" "$f" >/dev/null 2>"$TMP/err.txt"
        rc=$?
        [ "$rc" = 0 ] || [ "$rc" = 1 ] || fail "mutation $(basename "$f") crashed/hung (rc=$rc)"
        grep -qi "AddressSanitizer\|LeakSanitizer\|runtime error" "$TMP/err.txt" \
            && fail "mutation $(basename "$f"): sanitizer report"
    done
    nm=$((nm + 1))
done
ok "$nm mutated files survived"
if [ -n "$ASAN" ]; then
    for f in "$TMP"/bad/*.jpg; do
        timeout 20 "$ASAN" "$f" >/dev/null 2>"$TMP/err.txt"
        rc=$?
        [ "$rc" = 0 ] || [ "$rc" = 1 ] || fail "$(basename "$f") crashed under ASan (rc=$rc)"
        grep -qi "AddressSanitizer\|LeakSanitizer\|runtime error" "$TMP/err.txt" \
            && fail "$(basename "$f"): sanitizer report"
    done
    timeout 20 "$ASAN" "$TESTS/jpeg_rgb420.jpg" --raw "$TMP/asan.rgb" >/dev/null 2>&1 \
        || fail "ASan build failed on a valid sample"
    ok "sanitizer clean on malformed + valid input"
fi
else
    echo "== 5. skipped (python3 not available)"
fi

echo "JPEG: OK"
