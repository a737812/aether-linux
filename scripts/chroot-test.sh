#!/usr/bin/env bash
# Self-test inside the assembled rootfs (chroot): abcc -> avm -> aot (tcc) -> aet install (AOT).
set -euo pipefail
ROOTFS="${1:?usage: chroot-test.sh <rootfs>}"
cp -L /etc/resolv.conf "$ROOTFS/etc/resolv.conf" 2>/dev/null || true
# local HTTP server on the host serving out/repo for the remote-repository test
REPO_DIR="${2:-$(cd "$(dirname "$0")/.." && pwd)/out/repo}"
( cd "$REPO_DIR" && python3 -m http.server 18099 >/dev/null 2>&1 ) &
HTTP_PID=$!
trap 'kill $HTTP_PID 2>/dev/null || true' EXIT
sleep 1
chroot "$ROOTFS" /bin/sh -c '
set -e
export PATH=/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin
# aet enforces RSA package signatures; if this repo snapshot is unsigned (local run
# without the signing key) enable the explicit developer switch for the self-test only
if ls /usr/share/aether/repo/*.sig >/dev/null 2>&1; then :; else export AETHER_ALLOW_UNSIGNED=1; fi
echo "== chroot-test: $(cat /etc/aether/version)"
abcc --help >/dev/null
cat > /tmp/t.a <<EOF
int main() { int s = 0; for (int i = 1; i <= 10; i = i + 1) { s = s + i; } print(s); return 0; }
EOF
abcc /tmp/t.a -o /tmp/t.abc
v=$(avm run /tmp/t.abc)
echo "avm result: $v"; [ "$v" = "55" ]
aot /tmp/t.abc -o /tmp/t.oat
o=$(/tmp/t.oat)
echo "oat result: $o"; [ "$o" = "55" ]
echo "== chroot-test: aet install bytecode app (triggers AOT via tcc)"
aet remove hello >/dev/null 2>&1 || true
aet install hello
ls -la /var/cache/aet/oat/org.aether.hello/app.oat
test -s /etc/ssl/certs/ca-certificates.crt || { echo "chroot-test: CA bundle missing"; exit 1; }
echo "== chroot-test: remote repository (aet update / search / install over HTTP)"
export AET_REMOTE=http://127.0.0.1:18099
aet update
aet search ""
# hide the local repo so the install must download from the remote HTTP source
mv /usr/share/aether/repo /usr/share/aether/repo.off 2>/dev/null || true
aet remove org.aether.fib >/dev/null 2>&1 || true
rm -rf /var/lib/aet/downloads /var/cache/aet/oat/org.aether.fib
aet install fib
ls -la /var/lib/aet/downloads/fib.axp
aet list | grep fib
mv /usr/share/aether/repo.off /usr/share/aether/repo 2>/dev/null || true
aet remote
echo "CHROOT_TEST_OK"
'
