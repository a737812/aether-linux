#!/usr/bin/env bash
# v2.8.0 "Vega" tests:
#  - aetherd hardening: session-scoped admin (login uid file), world-connectable
#    SO_PEERCRED socket, seccomp-BPF denylist (+ capability bounding set drop),
#    recursive SELinux file_contexts labelling with enforcing default,
#    SHA-256 bootloader state verification
#  - browser: JS classes/arrow/functions values/for-of/switch/do-while/try/JSON/
#    template literals, dynamic DOM + addEventListener + click dispatch + timers
#  - images: GIF (LZW, interlace, transparency) decoding
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/aether-v28-$$"
rm -rf "$OUT"; mkdir -p "$OUT"
fail=0
ok(){ echo "  ok: $1"; }
bad(){ echo "FAIL: $1"; fail=1; }
chk_has(){ if grep -Eq -- "$2" "$ROOT/$1"; then ok "$3"; else bad "$3 (missing in $1)"; fi; }

echo "== static: aetherd hardening =="
chk_has system/init/aetherd.c 'AETHER_LOGIN_UID_FILE "/run/aether-login.uid"' "login session uid file"
chk_has system/init/aetherd.c 'active_login_uid\(\)' "peer_can_admin uses active login session"
chk_has system/init/aetherd.c 'chmod\(AETHERD_SOCK, 0666\)' "control socket connectable by session user"
chk_has system/init/aetherd.c 'harden_seccomp\(\)' "seccomp-BPF hardening"
chk_has system/init/aetherd.c 'PR_CAPBSET_DROP' "capability bounding set drop"
chk_has system/init/aetherd.c 'selinux=permissive.*\? 0 : 1' "SELinux enforcing by default"
chk_has system/init/aetherd.c 'selinux_label_tree\("/system"\)' "recursive SELinux labelling"
chk_has system/init/aetherd.c 'sha256_hex' "bootloader SHA-256 state check"
chk_has system/init/aetherd.c 'selinux_setexeccon\("app_t"\)' "sandbox apps enter app_t"
chk_has system/aurora/aurora-login.c 'SESSION_UID_FILE "/run/aether-login.uid"' "aurora-login records session uid"
chk_has scripts/aether.config '^CONFIG_SECCOMP=y' "x86 kernel CONFIG_SECCOMP"
chk_has scripts/aether.config '^CONFIG_SECCOMP_FILTER=y' "x86 kernel CONFIG_SECCOMP_FILTER"
chk_has scripts/aether-arm64.config '^CONFIG_SECCOMP=y' "arm64 kernel CONFIG_SECCOMP"
chk_has rootfs/etc/selinux/policy.conf 'sys_admin' "init_t policy has CAP_SYS_ADMIN"
chk_has rootfs/etc/selinux/policy.conf 'allow desktop_t init_t:unix_stream_socket' "desktop_t -> init_t socket IPC allowed"
chk_has scripts/smoke-test.sh 'mode=enforcing' "smoke test asserts enforcing"
chk_has scripts/smoke-test.sh 'avc: \*denied' "smoke test fails on AVC denials"

echo "== static: browser JS/DOM/GIF =="
chk_has system/aurora/aurora-js.h 'js_parse_class' "JS class parser"
chk_has system/aurora/aurora-js.h 'js_parse_arrow' "JS arrow functions"
chk_has system/aurora/aurora-js.h 'js_ctx_run' "persistent JS context"
chk_has system/aurora/aurora-browser.c 'addEventListener' "DOM addEventListener"
chk_has system/aurora/aurora-browser.c 'pump_js_timers' "timer pump"
chk_has system/aurora/aurora-browser.c 'css_media_matches' "@media queries"
chk_has system/aurora/aurora-img.h 'decode_gif' "GIF decoder"

echo "== behaviour: aetherd --harden-test (seccomp) =="
gcc -O2 -w -o "$OUT/aetherd" "$ROOT/system/init/aetherd.c" "$ROOT/system/aet/sha256.c" || bad "aetherd build"
if "$OUT/aetherd" --harden-test > "$OUT/harden.txt" 2>&1; then
  ok "seccomp filter denies ptrace ($(cat "$OUT/harden.txt" | tr -d '\n'))"
else
  # no seccomp in this sandbox kernel: report clearly
  if grep -q "seccomp unavailable" "$OUT/harden.txt"; then echo "  skip: seccomp unavailable in this build environment"; else bad "harden-test: $(cat "$OUT/harden.txt")"; fi
fi
"$OUT/aetherd" --version | grep -q "2.8.0" && ok "aetherd version 2.8.0" || bad "aetherd version string"

echo "== behaviour: JS classes / DOM / events / timers =="
gcc -O2 -w -o "$OUT/b28" "$ROOT/tools/tests/browser_v28_test.c" "$ROOT/system/common/ui.c" \
    "$ROOT/system/common/agp_client.c" -lm -I"$ROOT/system" -I"$ROOT/system/aurora" || bad "browser_v28_test build"
if "$OUT/b28" > "$OUT/b28.txt" 2>&1; then ok "browser v2.8 JS/DOM/events/timers"; else cat "$OUT/b28.txt"; bad "browser_v28_test"; fi
gcc -O2 -w -o "$OUT/b26" "$ROOT/tools/tests/browser_v26_test.c" "$ROOT/system/common/ui.c" \
    "$ROOT/system/common/agp_client.c" -lm -I"$ROOT/system" || bad "browser_v26_test build"
if (cd "$ROOT" && "$OUT/b26" tools/tests/jpeg_rgb420.jpg) > "$OUT/b26.txt" 2>&1; then ok "browser v2.6 regression"; else cat "$OUT/b26.txt"; bad "browser_v26_test"; fi

echo "== behaviour: GIF decoding (LZW / interlace / transparency) =="
cat > "$OUT/giftest.c" <<'CEOF'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aurora-img.h"
int main(int argc, char **argv) {
    AImg im; memset(&im, 0, sizeof(im));
    if (!aimg_load_file(argv[1], &im)) return 1;
    FILE *f = fopen(argv[2], "wb");
    if (!f) return 1;
    fwrite(im.rgb, 1, (size_t)im.w * im.h * 3, f);
    fclose(f);
    aimg_free(&im);
    return 0;
}
CEOF
gcc -O2 -w -I"$ROOT/system/aurora" -o "$OUT/giftest" "$OUT/giftest.c" || bad "giftest build"
gif_chk(){ # gif expected_sha256
  local g="$ROOT/tools/tests/$1.gif"
  if "$OUT/giftest" "$g" "$OUT/$1.rgb"; then
    local got; got="$(sha256sum "$OUT/$1.rgb" | cut -d' ' -f1)"
    if [ "$got" = "$2" ]; then ok "$1 GIF"; else bad "$1 GIF pixels ($got != $2)"; fi
  else bad "$1 GIF decode"; fi
}
gif_chk gif_static 88338c599fcb6884ff10d46eab5aebf4fe1df5e988c32c5071f45341b9d4e912
gif_chk gif_interlace 88338c599fcb6884ff10d46eab5aebf4fe1df5e988c32c5071f45341b9d4e912
gif_chk gif_trans fefd5386e8f28206843c30c52c8157b5c38287d2afc369b178e030c3d6e3175c

echo "== policy compile (if checkpolicy is available) =="
if command -v checkpolicy >/dev/null 2>&1; then
  if checkpolicy -c 31 -o "$OUT/policy" "$ROOT/rootfs/etc/selinux/policy.conf" >/dev/null 2>&1; then
    ok "SELinux policy.conf compiles"
  else bad "SELinux policy.conf does not compile"; fi
else
  echo "  skip: checkpolicy not installed"
fi

if [ "$fail" = 0 ]; then echo "TEST_V28 PASSED"; else echo "TEST_V28 FAILED"; exit 1; fi
