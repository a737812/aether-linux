#!/usr/bin/env bash
# Self-test inside the assembled rootfs (chroot): abcc -> avm -> aot (tcc) -> aet install (AOT).
set -euo pipefail
ROOTFS="${1:?usage: chroot-test.sh <rootfs>}"
cp -L /etc/resolv.conf "$ROOTFS/etc/resolv.conf" 2>/dev/null || true
chroot "$ROOTFS" /bin/sh -c '
set -e
export PATH=/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin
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
aet list
echo "CHROOT_TEST_OK"
'
