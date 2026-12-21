#!/data/data/com.termux/files/usr/bin/sh
# Aether Linux one-click proot installer for Termux.
# Usage: curl -fsSL https://github.com/a737812/aether-linux/raw/main/scripts/termux/install-aether.sh | sh
# Installs the arm64 proot rootfs under $PREFIX/opt/aether-proot and creates the `aether` command.
set -eu
PREFIX="${PREFIX:-/data/data/com.termux/files/usr}"
VER="${AETHER_VERSION:-2.3.0}"
REL="https://github.com/a737812/aether-linux/releases/download/v${VER}"
DIR="$PREFIX/opt/aether-proot"
BIN="$PREFIX/bin/aether"

echo "[aether] installing prerequisites (proot, tar, xz-utils)..."
pkg install -y proot tar xz-utils >/dev/null 2>&1 || true

mkdir -p "$DIR"
if [ ! -x "$DIR/rootfs/usr/bin/aether-proot" ]; then
  echo "[aether] downloading rootfs aether-proot-arm64.tar.xz (v$VER)..."
  if command -v curl >/dev/null 2>&1; then
    curl -fL --retry 3 -o "$DIR/rootfs.tar.xz" "$REL/aether-proot-arm64.tar.xz"
  else
    wget -O "$DIR/rootfs.tar.xz" "$REL/aether-proot-arm64.tar.xz"
  fi
  echo "[aether] extracting..."
  rm -rf "$DIR/rootfs"; mkdir -p "$DIR/rootfs"
  tar -xJf "$DIR/rootfs.tar.xz" -C "$DIR/rootfs"
  rm -f "$DIR/rootfs.tar.xz"
fi

cat > "$BIN" <<EOF
#!/data/data/com.termux/files/usr/bin/sh
# Aether Linux (proot) launcher — starts Aurora Desktop on VNC 127.0.0.1:5900
DIR="$DIR/rootfs"
export AURORA_VNC_PORT="\${AURORA_VNC_PORT:-5900}"
exec proot --link2symlink -0 -r "\$DIR" \\
  -b /dev -b /proc -b /sys -b "\$HOME" -b /sdcard -b /storage \\
  -w /home/aether \\
  /usr/bin/env -i HOME=/home/aether USER=aether PATH=/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin \\
    AURORA_VNC=1 AURORA_VNC_PORT="\$AURORA_VNC_PORT" AURORA_W="\${AURORA_W:-800}" AURORA_H="\${AURORA_H:-600}" \\
  /usr/bin/aether-proot "\$@"
EOF
chmod +x "$BIN"

echo
echo "[aether] installed. Run:  aether"
echo "[aether] Then connect a VNC viewer (AVNC / RealVNC / noVNC) to 127.0.0.1:5900"
echo "[aether] CLI tools inside: aether-proot-shell ->  aether sh -c 'aet list; avm run ...'"
