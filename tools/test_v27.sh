#!/usr/bin/env bash
# v2.7.0 "Orion" behaviour tests: shared accounts (prefix + signing key), UID pool
# (10000..59999, smallest-free allocation, exhaustion refusal, recycle) and the new
# aetherd privileged commands (static checks).
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/aether-v27-$$"
rm -rf "$OUT"; mkdir -p "$OUT/root/etc/aether"
fail=0
ok(){ echo "  ok: $1"; }
bad(){ echo "FAIL: $1"; fail=1; }
chk_has(){ if grep -Eq -- "$2" "$ROOT/$1"; then ok "$3"; else bad "$3 (missing in $1)"; fi; }

echo "== static: aetherd privileged commands =="
chk_has system/init/aetherd.c 'uninstall <pkg>' "aetherd uninstall command"
chk_has system/init/aetherd.c 'install <absolute path>' "aetherd install command"
chk_has system/init/aetherd.c 'clear-data ' "aetherd clear-data command"
chk_has system/init/aetherd.c 'perms-reset' "aetherd perms-reset command"
chk_has system/init/aetherd.c 'clear-cache' "aetherd clear-cache command"
chk_has system/init/aetherd.c 'pkgkey_ok' "aetherd accepts shared: keys"
chk_has system/init/aetherd.c 'run_aet_capture' "aetherd runs aet as root and captures output"
chk_has system/aurora/aurora-desktop.c 'uninstall ' "desktop uninstall goes through aetherd"
chk_has system/aurora/aurora-desktop.c 'clear-data ' "desktop clear-data goes through aetherd"
chk_has system/aurora/aurora-settings.c 'PAGE_DEV' "settings developer options page"
chk_has system/aurora/aurora-installer.c 'aetherd.sock' "installer uses aetherd socket"
chk_has system/aet/aet.c 'AET_UID_MAX 59999' "UID pool extended to 59999"
chk_has system/aet/aet.c 'shared_check' "shared account validation"
chk_has system/aet/aet.c 'sigfp.db' "signing-key fingerprint db"

echo "== behaviour: aet shared accounts + UID pool =="
gcc -O2 -w -o "$OUT/aet" "$ROOT/system/aet/aet.c" "$ROOT/system/aet/sha256.c" \
    "$ROOT/system/aet/rsa.c" "$ROOT/system/aet/zip.c" -lz || { echo "FAIL: aet build"; exit 1; }
openssl genrsa -out "$OUT/test.pem" 2048 2>/dev/null || { echo "FAIL: openssl genrsa"; exit 1; }
MOD="$(openssl rsa -in "$OUT/test.pem" -modulus -noout 2>/dev/null | cut -d= -f2)"
printf '%s\n' "$MOD" > "$OUT/root/etc/aether/repo.pub"
mkdir -p "$OUT/root/home/aether" "$OUT/root/var/lib/aet"

mkapp(){ # mkapp <id> <shared_user> <outfile>
  local id="$1" sh="$2" out="$3" d="$OUT/pk-$1-${2:-none}"
  rm -rf "$d"; mkdir -p "$d"
  { echo "type=application"; echo "id=$id"; echo "name=$id"; echo "version=1.0.0";
    echo "mode=native"; echo "entry=run"; echo "category=Utility";
    echo "description=test"; echo "permissions=gui network";
    [ -n "$sh" ] && echo "shared_user=$sh"; } > "$d/aether.appinfo"
  printf '#!/bin/sh\necho hi\n' > "$d/run"
  "$OUT/aet" build "$d" -o "$out" >/dev/null || return 1
  python3 "$ROOT/tools/sign_repo.py" "$out" "$OUT/test.pem" >/dev/null || return 1
}
inst(){ AET_ROOT="$OUT/root" "$OUT/aet" install "$1" >/dev/null 2>&1; }
uidof(){ awk -F'|' -v k="$1" '$1==k{print $2}' "$OUT/root/var/lib/aet/uids.db" 2>/dev/null; }

mkapp com.acme.one acme "$OUT/a1.asp" && inst "$OUT/a1.asp" || bad "install com.acme.one"
[ "$(uidof com.acme.one)" = "10000" ] && ok "first app gets UID 10000" || bad "com.acme.one uid=$(uidof com.acme.one)"
[ "$(uidof shared:acme)" = "10000" ] && ok "shared group shares UID 10000" || bad "shared:acme uid=$(uidof shared:acme)"
mkapp com.acme.two acme "$OUT/a2.asp" && inst "$OUT/a2.asp" || bad "install com.acme.two (same prefix, same key)"
[ "$(uidof com.acme.two)" = "10000" ] && ok "second shared app reuses the group UID" || bad "com.acme.two uid=$(uidof com.acme.two)"
[ "$(grep -c '^shared|acme|' "$OUT/root/var/lib/aet/shared.db")" = "2" ] && ok "shared.db records both members" || bad "shared.db rows wrong"
[ -s "$OUT/root/var/lib/aet/sigfp.db" ] && ok "sigfp.db written" || bad "sigfp.db missing"

# same shared account, different package prefix -> rejected
mkapp com.other.three acme "$OUT/a3.asp" && { if inst "$OUT/a3.asp"; then bad "different prefix joined shared account"; else ok "different prefix rejected"; fi; }

# different signing key -> rejected (simulate by tampering the recorded fingerprint)
cp "$OUT/root/var/lib/aet/shared.db" "$OUT/shared.bak"
sed -i 's/^shared|acme|/shared|acme|/' "$OUT/root/var/lib/aet/shared.db"
awk -F'|' 'BEGIN{OFS="|"} $1=="shared"{$4="deadbeef00000000deadbeef00000000"} {print}' "$OUT/shared.bak" > "$OUT/root/var/lib/aet/shared.db"
mkapp com.acme.four acme "$OUT/a4.asp" && { if inst "$OUT/a4.asp"; then bad "different signing key joined shared account"; else ok "different signing key rejected"; fi; }
cp "$OUT/shared.bak" "$OUT/root/var/lib/aet/shared.db"

# non-shared app gets the next free UID
mkapp com.acme.solo "" "$OUT/a5.asp" && inst "$OUT/a5.asp" || bad "install com.acme.solo"
[ "$(uidof com.acme.solo)" = "10001" ] && ok "non-shared app gets next free UID 10001" || bad "com.acme.solo uid=$(uidof com.acme.solo)"

# smallest-free allocation: free 10000 (remove com.acme.one), next app should reuse 10000
AET_ROOT="$OUT/root" "$OUT/aet" remove com.acme.one >/dev/null 2>&1
[ "$(uidof shared:acme)" = "10000" ] && ok "group UID kept while another member remains" || bad "shared:acme row dropped too early"
mkapp com.zeta.five "" "$OUT/a6.asp" && inst "$OUT/a6.asp" || bad "install com.zeta.five"
[ "$(uidof com.zeta.five)" = "10002" ] && ok "freed uid of removed app was recycled" || bad "com.zeta.five uid=$(uidof com.zeta.five)"
AET_ROOT="$OUT/root" "$OUT/aet" remove com.acme.two >/dev/null 2>&1
[ -z "$(uidof shared:acme)" ] && ok "last member removal recycles group UID" || bad "shared:acme row left behind"
mkapp com.acme.six "" "$OUT/a7.asp" && inst "$OUT/a7.asp" || bad "install com.acme.six"
[ "$(uidof com.acme.six)" = "10000" ] && ok "smallest free UID reused after group GC" || bad "com.acme.six uid=$(uidof com.acme.six)"

# UID pool exhaustion: fill every uid 10000..59999
for i in $(seq 10000 59999); do echo "filler.$i|$i"; done > "$OUT/root/var/lib/aet/uids.db"
mkapp com.acme.full "" "$OUT/a8.asp" && { if inst "$OUT/a8.asp"; then bad "install succeeded with exhausted UID pool"; else ok "UID pool exhaustion refused"; fi; }
if grep -q '^com.acme.full|' "$OUT/root/var/lib/aet/installed.db" 2>/dev/null; then bad "exhausted install left installed.db row"; else ok "no partial install on exhaustion"; fi
# huge uids.db must survive a remove (streaming rewrite, no 16KB truncation)
printf 'keepme|9999\n' >> "$OUT/root/var/lib/aet/uids.db"
AET_ROOT="$OUT/root" "$OUT/aet" remove com.acme.six >/dev/null 2>&1
[ "$(wc -l < "$OUT/root/var/lib/aet/uids.db")" -gt 49999 ] && ok "db_line_remove does not truncate large uids.db" || bad "uids.db truncated on remove"

if [ "$fail" = 0 ]; then echo "V27: OK"; else echo "V27: FAILED"; exit 1; fi
