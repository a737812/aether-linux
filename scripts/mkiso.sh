#!/usr/bin/env bash
# Build the hybrid BIOS+UEFI bootable ISO with GRUB.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/out}"
ISODIR="$OUT/iso"
ISO="$OUT/aether-linux-2.4.0-x86_64.iso"
rm -rf "$ISODIR"; mkdir -p "$ISODIR/boot/grub"
cp "$OUT/vmlinuz" "$ISODIR/boot/vmlinuz"
cp "$OUT/initrd.cpio.gz" "$ISODIR/boot/initrd"
cat > "$ISODIR/boot/grub/grub.cfg" <<'EOF'
set timeout=3
set default=0

menuentry "Aether Linux 2.4.0 Aurora (Aurora Desktop)" {
  linux /boot/vmlinuz rdinit=/sbin/aetherd aether.runlevel=desktop console=tty0 console=ttyS0,115200 loglevel=4
  initrd /boot/initrd
}

menuentry "Aether Linux 2.4.0 Aurora (Phone mode - touch + gesture navigation)" {
  linux /boot/vmlinuz rdinit=/sbin/aetherd aether.runlevel=desktop aether.mobile=1 console=tty0 console=ttyS0,115200 loglevel=4
  initrd /boot/initrd
}

menuentry "Aether Linux 2.4.0 Aurora (shell runlevel - for hackers)" {
  linux /boot/vmlinuz rdinit=/sbin/aetherd aether.runlevel=shell console=tty0 console=ttyS0,115200 loglevel=4
  initrd /boot/initrd
}
EOF
rm -f "$ISO"
grub-mkrescue -o "$ISO" "$ISODIR" 2>&1 | tail -n 5 || { echo "[iso] grub-mkrescue failed"; exit 1; }
ls -la "$ISO"
echo "[iso] done: $ISO"
