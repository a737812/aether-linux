#!/bin/bash
# Security regression tests for v2.6.1 (audit fixes S1-S6, H1-H4, M8).
# Static assertions on the hardened sources + behavioural test of aet's
# RSA package-signature enforcement.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
fail=0
chk_has() { # file pattern description
    if grep -qE "$2" "$ROOT/$1"; then echo "  ok: $3"; else echo "FAIL: $3 (missing '$2' in $1)"; fail=1; fi
}
chk_not() {
    # ignore comment-only lines (// ..., /* ... */, * ...) so explanatory notes do not trip the check
    if grep -nE "$2" "$ROOT/$1" | grep -vE '^[0-9]+: *([*/]|//)' | grep -q .; then
        echo "FAIL: $3 (found '$2' in $1)"; grep -nE "$2" "$ROOT/$1" | grep -vE '^[0-9]+: *([*/]|//)' | head -3; fail=1
    else echo "  ok: $3"; fi
}

echo "== S1: aetherd control socket auth + device perms =="
chk_has system/init/aetherd.c 'SO_PEERCRED' "socket peers checked via SO_PEERCRED"
# v2.8.0: the socket is 0666 local IPC (a logged-in desktop user could not connect
# to the old 0600 root-only socket) and every command is authenticated with
# SO_PEERCRED: only root or the active login session uid may administer.
chk_has system/init/aetherd.c 'chmod\(AETHERD_SOCK, 0666\)' "aetherd.sock local IPC mode 0666"
chk_has system/init/aetherd.c 'active_login_uid\(\)' "admin requires root or the active login session uid"
chk_not system/init/aetherd.c 'chmod\("/run", 0777\)' "/run is not 0777"
chk_not system/init/aetherd.c 'chmod\("/dev/(fb0|dri/card0|console|tty0|tty1)", 0666\)' "no 0666 display/tty devices"
chk_not system/init/aetherd.c 'chmod\(p, 0666\)' "no 0666 input devices"
chk_has system/init/aetherd.c 'peer_can_admin\(puid\)' "privileged commands gated by peer_can_admin"
chk_not system/init/aetherd.c 'uid >= 2000 && uid < 10000\); }' "2000-9999 are no longer blanket-trusted"
chk_has system/aurora/aurora-login.c 'chown\(devs\[di\], uid, uid\)' "login hands devices to the logged-in user"

echo "== S2: browser fetch without shell / without TLS downgrade =="
chk_not system/aurora/aurora-browser.c 'system\(' "browser has no system()"
chk_not system/aurora/aurora-browser.c '"-k"|--no-check-certificate' "browser never disables certificate checks"
chk_has system/aurora/aurora-browser.c 'execvp\(' "browser uses execvp with argv"

echo "== S3: exec_cmd native disabled =="
chk_not system/runtime/aetrt.c 'system\(cmd\)' "NAT_EXEC_CMD no longer calls system()"
chk_has system/runtime/aetrt.c 'exec_cmd native is disabled' "NAT_EXEC_CMD disabled message"

echo "== S4/H4: aet RSA-only signatures + A/B validation =="
chk_not system/aet/aet.c 'hmac_sha256_hex|repo\.key' "legacy HMAC path removed"
chk_has system/aet/aet.c 'rsa_verify_file_sha256' "RSA-2048 verification helper"
chk_has system/aet/aet.c 'SIGNATURE %s for %s' "aet refuses unsigned/invalid packages"
chk_has system/aet/aet.c 'tar_entries_safe' "A/B tar path traversal check"
chk_not system/aet/aet.c 'system\(' "aet has no system() shell calls"
chk_not system/aet/aet.c 'aet-hook-%d' "hook no longer uses predictable /tmp path"
chk_has system/aet/aet.c 'hook-XXXXXX' "hook uses mkstemp"
chk_has system/aet/aet.c 'pkgfp_set' "package fingerprint recorded on install"
chk_has system/aurora/aurora-desktop.c 'perm-set %s %s 1' "perm_grant goes through aetherd"
chk_has system/aurora/aurora-desktop.c 'aetherd_cmd' "desktop uses aetherd for privileged file ops"

echo "== S5/S6: permission fingerprint binding + invalid package id rejected =="
chk_has system/aurora/aurora-desktop.c 'pkg_fp\(' "desktop checks package fingerprint"
chk_has system/aurora/aurora-desktop.c 'havefp && stored\[0\]' "grants require matching fingerprint"
chk_not system/aurora/aurora-desktop.c 'uid = 0;[[:space:]]*$' "no silent fallback to uid 0"
chk_has system/aurora/aurora-desktop.c 'invalid package id' "invalid package id refused"
chk_has system/aet/aet.c 'db_line_remove' "remove purges uids/permissions/pkgfp"
chk_has system/aet/aet.c 'home/aether/\.apps/%s' "remove purges per-app private data"

echo "== H3: repository private key not in tree =="
if [ -e "$ROOT/tools/repo_private.pem" ]; then echo "FAIL: tools/repo_private.pem still in the tree"; fail=1; else echo "  ok: no private key in the repository"; fi
chk_not tools/sign_repo.py 'os\.path\.join\(os\.path\.dirname\(__file__\), "repo_private\.pem"\)' "sign_repo.py has no in-tree default key"
chk_has tools/sign_repo.py 'AETHER_REPO_PRIVATE' "sign_repo.py takes key via argument/env"

echo "== M8: abcc no unbounded strcpy =="
chk_not system/runtime/abcc.c '\bstrcpy\(' "abcc uses bounded copies"

echo "== Behaviour: aet enforces RSA package signatures =="
gcc -O2 -w -o "$OUT/aet" "$ROOT/system/aet/aet.c" "$ROOT/system/aet/sha256.c" \
    "$ROOT/system/aet/rsa.c" "$ROOT/system/aet/zip.c" -lz || fail=1
PKG="$OUT/pkg"; mkdir -p "$PKG/files/usr/bin" "$OUT/root/etc/aether"
printf 'type=software\nname=sectest\nversion=1.0\ndescription=T\n' > "$PKG/aether.pkginfo"
echo hi > "$PKG/files/usr/bin/hello"
"$OUT/aet" build "$PKG" -o "$OUT/sectest.asp" >/dev/null || fail=1
if AET_ROOT="$OUT/root" "$OUT/aet" install "$OUT/sectest.asp" 2>"$OUT/e1"; then echo "FAIL: unsigned package was installed"; fail=1; else echo "  ok: unsigned package rejected"; fi
head -c 512 /dev/zero | tr '\0' 'a' > "$OUT/sectest.asp.sig"
if AET_ROOT="$OUT/root" "$OUT/aet" install "$OUT/sectest.asp" 2>"$OUT/e2"; then echo "FAIL: bogus signature accepted"; fail=1; else echo "  ok: bogus signature rejected"; fi
rm -f "$OUT/sectest.asp.sig"
if AETHER_ALLOW_UNSIGNED=1 AET_ROOT="$OUT/root" "$OUT/aet" install "$OUT/sectest.asp" >/dev/null 2>&1; then echo "  ok: explicit dev switch AETHER_ALLOW_UNSIGNED=1 works"; else echo "FAIL: AETHER_ALLOW_UNSIGNED=1 path broken"; fail=1; fi
if [ -s "$OUT/root/var/lib/aet/pkgfp.db" ]; then echo "  ok: package fingerprint recorded"; else echo "FAIL: no pkgfp.db written"; fail=1; fi
AET_ROOT="$OUT/root" "$OUT/aet" remove sectest >/dev/null 2>&1
if [ ! -s "$OUT/root/var/lib/aet/pkgfp.db" ]; then echo "  ok: remove purges fingerprint"; else echo "FAIL: fingerprint left after remove"; fail=1; fi

echo "== 2.8.0 audit follow-up (aetherd / aet / zip / aurora) =="
chk_has system/init/aetherd.c 'if \(n > \(int\)sizeof\(buf\) - 1\) n = \(int\)sizeof\(buf\) - 1' "logmsg clamps vsnprintf return value"
chk_has system/init/aetherd.c 'SO_RCVTIMEO' "aetherd client socket has a receive timeout"
chk_has system/init/aetherd.c 'strcmp\(pkg, "\."\) == 0' "pkgkey_ok rejects '.'"
chk_has system/init/aetherd.c 'okpfx' "install path restricted to user-writable directories"
chk_has system/init/aetherd.c 'invalid characters in network settings' "net-save rejects control/quote characters"
chk_has system/aet/aet.c 'realloc\(flist, _nc\)' "ADD_FLIST grows instead of overflowing"
chk_has system/aet/aet.c 'O_NOFOLLOW' "aet write_file refuses symlink targets"
chk_has system/aet/aet.c 'relpath_safe' "app entry path validated"
chk_has system/aet/zip.c 'truncated central directory' "zip validates central directory bounds"
chk_has system/aet/zip.c 'usize != csize' "zip stored entry validates usize == csize"
chk_has system/aurora/aurora-bl.c 'execlp\("aetherctl"' "aurora-bl no longer redirects through /tmp"
chk_has system/aurora/aurora-root.c 'execlp\("aetherctl"' "aurora-root no longer redirects through /tmp"
chk_has system/runtime/avm.c 'g_frames' "avm frames allocated on the heap"
python3 "$ROOT/tools/check_selinux_policy.py" >/dev/null || { echo "FAIL: SELinux policy least-privilege checks"; fail=1; }

if [ "$fail" = 0 ]; then echo "SECURITY: OK"; else echo "SECURITY: FAILED"; exit 1; fi
