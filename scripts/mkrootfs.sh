#!/usr/bin/env bash
# Assemble the Aether Linux rootfs, preinstall example packages, and pack the initramfs.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/work}"
OUT="${OUT:-$ROOT/out}"
ROOTFS="$OUT/rootfs"

echo "[rootfs] assembling in $ROOTFS"
rm -rf "$ROOTFS"
mkdir -p "$ROOTFS"
cp -a "$ROOT/rootfs/." "$ROOTFS/"
mkdir -p "$ROOTFS"/{bin,sbin,usr/bin,usr/sbin,usr/lib,usr/share,etc,var/lib/aet/files,var/cache/aet/oat,var/log,home/aether,root,tmp,run,proc,sys,dev,lib,lib64,opt,media,mnt,system,system/bin}
mkdir -p "$ROOTFS"/{lib/x86_64-linux-gnu,usr/lib/x86_64-linux-gnu,usr/share/aether/rt,usr/share/aether/common,usr/share/aether/repo,usr/share/aether/apps,usr/share/applications}
chmod 1777 "$ROOTFS/tmp"
chmod 700 "$ROOTFS/root"

# busybox + applet symlinks
if [ -d "$WORK/busybox-1.36.1" ] && [ -f "$WORK/busybox-1.36.1/Makefile" ]; then
  (cd "$WORK/busybox-1.36.1" && make CONFIG_PREFIX="$ROOTFS" install >/dev/null)
elif [ -f "$OUT/busybox" ]; then
  bash "$ROOT/scripts/install-busybox.sh" "$OUT/busybox" "$ROOTFS"
else
  echo "[rootfs] ERROR: busybox missing (neither build tree nor $OUT/busybox)"; exit 1
fi
[ -x "$ROOTFS/bin/busybox" ] || { echo "[rootfs] ERROR: busybox not installed"; exit 1; }

# first-party binaries
install -m 0755 "$OUT/bin/aetherd" "$ROOTFS/sbin/aetherd"
# System area: preinstalled system apps + core components live in /system (mounted read-only
# by aetherd). /usr/bin only holds symlinks so packages installed by aet can never modify them.
for b in aetherctl aet avm aot abcc abcasm aurora-desktop aurora-term aurora-files \
         aurora-store aurora-settings aurora-edit aurora-calc aurora-about \
         aurora-installer aurora-bl aurora-root aurora-browser aurora-audio aurora-sysinstall aurora-login aurora-logs; do
  install -m 0755 "$OUT/bin/$b" "$ROOTFS/system/bin/$b"
  ln -sf "/system/bin/$b" "$ROOTFS/usr/bin/$b"
done
# hidden system app: Package Installer + Bootloader unlock app
cat > "$ROOTFS/usr/share/applications/aurora-installer.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Package Installer
Comment=Install .axp / .asp packages (hidden system app, opened via "Open with")
Exec=/usr/bin/aurora-installer
NoDisplay=true
Categories=System;
EOF
cat > "$ROOTFS/usr/share/applications/aurora-bl.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Bootloader
Comment=Bootloader lock status and official unlock (keeps data)
Exec=/usr/bin/aurora-bl
Categories=System;
EOF
cat > "$ROOTFS/usr/share/applications/aurora-root.desktop" <<'DEOF'
[Desktop Entry]
Type=Application
Name=Root Manager
Comment=Grant root per app, manage modules, soft reboot / reboot / power off
Exec=/usr/bin/aurora-root
Categories=System;
DEOF
cat > "$ROOTFS/usr/share/applications/aurora-browser.desktop" <<'DEOF'
[Desktop Entry]
Type=Application
Name=Aether Browser
Comment=Self-developed browser for Aurora Desktop
Exec=/usr/bin/aurora-browser
Categories=Network;
DEOF
cat > "$ROOTFS/usr/share/applications/aurora-sysinstall.desktop" <<'DEOF'
[Desktop Entry]
Type=Application
Name=System Installer
Comment=Install Aether Linux to a disk (ext4 + copy rootfs + bootloader)
Exec=/usr/bin/aurora-sysinstall
Categories=System;
DEOF
# installer backend script
mkdir -p "$ROOTFS/usr/share/aether"
install -m 0755 "$ROOT/scripts/aether-sysinstall.sh" "$ROOTFS/usr/share/aether/sysinstall.sh"
cat > "$ROOTFS/usr/share/applications/aurora-logs.desktop" <<'DEOF'
[Desktop Entry]
Type=Application
Name=Logs
Comment=System log viewer (/var/log)
Exec=/usr/bin/aurora-logs
Categories=System;
DEOF
mkdir -p "$ROOTFS/etc/aether"
cat > "$ROOTFS/etc/aether/users.conf" <<'DEOF'
# Aether Linux users: name:uid:fullname
aether:2000:Aether
hacker:2001:Hacker
guest:2002:Guest
DEOF
# (repo.key / legacy HMAC signing was removed in 2.6.1 — repositories are RSA-signed only)
echo "Aether Linux 2.8.0" > "$ROOTFS/system/VERSION"
( cd "$ROOTFS/system/bin" && sha256sum * > "$ROOTFS/system/manifest.sha256" )
ln -sf /sbin/aetherd "$ROOTFS/sbin/init"

# TinyCC (runtime AOT compiler)
cp -a "$WORK/tcc-root/usr/." "$ROOTFS/usr/"
chmod 0755 "$ROOTFS/usr/bin/tcc"

# AetherRT sources needed by aot at install time
cp "$ROOT/system/runtime/aetrt.c" "$ROOT/system/runtime/aetrt.h" \
   "$ROOT/system/runtime/aetrt_libc.h" "$ROOT/system/runtime/agp_rt.c" \
   "$ROOTFS/usr/share/aether/rt/"
cp "$ROOT/system/common/agp.h" "$ROOTFS/usr/share/aether/common/agp.h"

# offline repository
cp "$OUT"/repo/*.asp "$OUT"/repo/*.axp "$OUT/repo/index.txt" "$ROOTFS/usr/share/aether/repo/"
for f in "$OUT"/repo/*.sig; do [ -f "$f" ] && cp "$f" "$ROOTFS/usr/share/aether/repo/"; done
[ -f "$OUT/repo/index.sig" ] && cp "$OUT/repo/index.sig" "$ROOTFS/usr/share/aether/repo/" || true

# glibc runtime + link-time files (host and ISO use the same glibc)
for d in "$ROOTFS/lib/x86_64-linux-gnu" "$ROOTFS/usr/lib/x86_64-linux-gnu"; do
  for l in libc.so.6 libm.so.6 libpthread.so.0 libdl.so.2 librt.so.1 libz.so.1 libgcc_s.so.1 \
           crt1.o crti.o crtn.o libc_nonshared.a libc.so libm.so; do
    for src in "/lib/x86_64-linux-gnu/$l" "/usr/lib/x86_64-linux-gnu/$l" "/lib64/$l"; do
      if [ -e "$src" ]; then cp -L "$src" "$d/$l" 2>/dev/null || true; break; fi
    done
  done
done
for src in /lib64/ld-linux-x86-64.so.2 /lib/x86_64-linux-gnu/ld-linux-x86-64.so.2 /usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2; do
  if [ -e "$src" ]; then
    cp -L "$src" "$ROOTFS/lib64/ld-linux-x86-64.so.2"
    cp -L "$src" "$ROOTFS/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2"
    cp -L "$src" "$ROOTFS/usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2"
    break
  fi
done

# HTTPS downloader for remote repositories (wget + its shared library deps)
if [ -x /usr/bin/wget ]; then
  install -m 0755 /usr/bin/wget "$ROOTFS/usr/bin/wget"
  ldd /usr/bin/wget 2>/dev/null | awk '/=> \//{print $3} /^\t\//{print $1}' | while read -r lib; do
    [ -e "$lib" ] || continue
    dest="$ROOTFS$lib"
    if [ ! -e "$dest" ]; then
      mkdir -p "$(dirname "$dest")"
      cp -L "$lib" "$dest"
    fi
  done
  echo "[rootfs] wget installed with $(ldd /usr/bin/wget 2>/dev/null | wc -l) lib deps"
fi
# CA certificates: HTTPS remote repositories (wget/curl) verify TLS against this bundle.
mkdir -p "$ROOTFS/etc/ssl/certs"
for ca in /etc/ssl/certs/ca-certificates.crt /etc/ssl/cert.pem /etc/pki/tls/certs/ca-bundle.crt; do
  if [ -s "$ca" ]; then
    cp -L "$ca" "$ROOTFS/etc/ssl/certs/ca-certificates.crt"
    cp -L "$ca" "$ROOTFS/etc/ssl/cert.pem"
    echo "[rootfs] CA bundle installed from $ca ($(stat -c%s "$ca") bytes)"
    break
  fi
done
[ -s "$ROOTFS/etc/ssl/certs/ca-certificates.crt" ] || echo "[rootfs] WARNING: no CA bundle found on host"
chmod 0755 "$ROOTFS/etc/aether/net-start.sh" "$ROOTFS/etc/aether/udhcpc.script" 2>/dev/null || true

# preinstall example packages (triggers install-time AOT for bytecode apps)
export AET_ROOT="$ROOTFS" AET_REPO="$ROOTFS/usr/share/aether/repo"
# aet enforces RSA package signatures; example packages are unsigned unless the
# CI signing step (AETHER_REPO_PRIVATE_PEM secret) signed out/repo -> dev switch here only
if ! ls "$ROOTFS"/usr/share/aether/repo/*.sig >/dev/null 2>&1; then export AETHER_ALLOW_UNSIGNED=1; fi
# /usr/bin/* are symlinks into /system/bin; the host cannot follow those absolute links,
# so point the install-time AOT step at the host-built aot binary explicitly.
export AET_AOT="$OUT/bin/aot"
"$OUT/bin/aet" install hello
"$OUT/bin/aet" install fib
"$OUT/bin/aet" install counter
"$OUT/bin/aet" install native-hello
"$OUT/bin/aet" install aether-welcome
echo "[rootfs] installed.db:"; cat "$ROOTFS/var/lib/aet/installed.db"

# Proot / Tiny Container rootfs for x86_64 (parity with the arm64 proot package):
# /usr/bin/aether-proot + .tiny.yaml + aether-proot-x86_64.tar.{xz,zst}
mkdir -p "$ROOTFS/usr/bin"
cat > "$ROOTFS/usr/bin/aether-proot" <<'PEOF'
#!/bin/sh
# aether-proot — Aurora Desktop inside a proot container (no kernel, no fb0/DRM).
# Serves the desktop over VNC/RFB on 127.0.0.1:${AURORA_VNC_PORT:-5900}.
export PATH=/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin
export HOME="${HOME:-/home/aether}"
export USER="${USER:-aether}"
export AURORA_VNC=1
export AURORA_VNC_PORT="${AURORA_VNC_PORT:-5900}"
if [ -n "${TINY_VNC_SOCK:-}" ]; then export AURORA_VNC_SOCK="$TINY_VNC_SOCK"; fi
export AURORA_W="${AURORA_W:-800}"
export AURORA_H="${AURORA_H:-600}"
mkdir -p /run /tmp /var/log /var/lib/aet 2>/dev/null || true
chmod 1777 /tmp 2>/dev/null || true
echo "Aether Linux (proot) — Aurora Desktop VNC on 127.0.0.1:${AURORA_VNC_PORT}"
exec /usr/bin/aurora-desktop
PEOF
chmod 0755 "$ROOTFS/usr/bin/aether-proot"
cat > "$ROOTFS/.tiny.yaml" <<'TEOF'
name: Aether Linux
boot_command: /usr/bin/aether-proot
TEOF
ln -sf /usr/bin/aether-proot "$ROOTFS/usr/bin/aether-start"
rm -f "$OUT/aether-proot-x86_64.tar.xz" "$OUT/aether-proot-x86_64.tar.zst"
tar -C "$ROOTFS" --exclude=./proc --exclude=./sys --exclude=./dev -cf - . | xz -T0 -6 > "$OUT/aether-proot-x86_64.tar.xz"
if command -v zstd >/dev/null 2>&1; then
  tar -C "$ROOTFS" --exclude=./proc --exclude=./sys --exclude=./dev -cf - . | zstd -T0 -3 -q -o "$OUT/aether-proot-x86_64.tar.zst"
fi
# clean package manager temp files (but keep .tiny.yaml / aether-proot created above)
rm -rf "$ROOTFS/tmp/"*

# pack initramfs (newc + gzip)
echo "[rootfs] packing initrd..."
(cd "$ROOTFS" && find . -print0 | LC_ALL=C sort -z | cpio --null -o -H newc 2>/dev/null | gzip -9) > "$OUT/initrd.cpio.gz"
ls -la "$OUT/initrd.cpio.gz"
echo "[rootfs] done"
