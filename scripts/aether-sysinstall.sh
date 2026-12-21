#!/bin/sh
# Aether Linux graphical installer backend (invoked by aurora-sysinstall).
# Usage: aether-sysinstall.sh /dev/sdX   — erases the whole disk, creates an
# ext4 (or ext2 fallback) root, copies the live system onto it and tries to set
# up a bootloader (extlinux / syslinux / grub) when the tools are available.
set -e
DEV="$1"
case "$DEV" in
  /dev/sd?|/dev/vd?|/dev/nvme?n?|/dev/mmcblk?) ;;
  *) echo "sysinstall: refusing unsafe target '$DEV'"; exit 2 ;;
esac
NAME=$(basename "$DEV")
[ -d "/sys/block/$NAME" ] || { echo "sysinstall: $DEV is not a block device"; exit 2; }
echo "== Aether Linux system installer =="
echo "Target disk: $DEV ($(cat /sys/block/$NAME/size 2>/dev/null) sectors, $(cat /sys/block/$NAME/device/model 2>/dev/null || echo disk))"

# unmount anything from the target
for p in "$DEV" "$DEV"?*; do
  [ -b "$p" ] || continue
  umount "$p" 2>/dev/null || true
done

echo "[1/5] Wiping partition table signatures ..."
dd if=/dev/zero of="$DEV" bs=512 count=2048 conv=notrunc 2>/dev/null || true

echo "[2/5] Creating filesystem ..."
FS=ext4
if ! mkfs.ext4 -F -q "$DEV" 2>/dev/null; then
  FS=ext2
  mkfs.ext2 -F -q "$DEV"
fi
echo "      filesystem: $FS"

echo "[3/5] Mounting $DEV ..."
MNT=/mnt/aether-install
mkdir -p "$MNT"
mount -t "$FS" "$DEV" "$MNT" || { echo "sysinstall: mount failed"; exit 1; }
trap 'umount "$MNT" 2>/dev/null || true' EXIT

echo "[4/5] Copying Aether Linux rootfs ..."
if [ -f /aether/rootfs.tar ]; then
  tar -xf /aether/rootfs.tar -C "$MNT"
elif [ -d /run/aether/rootfs ]; then
  cp -a /run/aether/rootfs/. "$MNT"/
else
  tar -C / --exclude=./proc --exclude=./sys --exclude=./dev --exclude=./tmp \
      --exclude=./run --exclude=./mnt --exclude=./media --exclude=./var/lib/aet/ab \
      -cf - . | tar -C "$MNT" -xf -
fi
for d in proc sys dev tmp run mnt media root home; do mkdir -p "$MNT/$d"; done
chmod 1777 "$MNT/tmp"
mkdir -p "$MNT/etc/aether"
printf 'target=%s\nfilesystem=%s\ndate=%s\n' "$DEV" "$FS" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" > "$MNT/etc/aether/installed.conf"
echo "      copied $(du -sm "$MNT" 2>/dev/null | cut -f1) MB"

echo "[5/5] Installing bootloader (best effort) ..."
KERNEL=""
for k in /boot/vmlinuz /run/aether/vmlinuz /aether/vmlinuz; do
  [ -f "$k" ] && KERNEL="$k" && break
done
if [ -n "$KERNEL" ]; then
  mkdir -p "$MNT/boot"
  cp "$KERNEL" "$MNT/boot/vmlinuz"
  [ -f /boot/initrd ] && cp /boot/initrd "$MNT/boot/initrd"
  [ -f /aether/initrd ] && cp /aether/initrd "$MNT/boot/initrd"
  cat > "$MNT/boot/syslinux.cfg" <<'CFG'
DEFAULT aether
LABEL aether
  KERNEL /boot/vmlinuz
  INITRD /boot/initrd
  APPEND rdinit=/sbin/aetherd aether.runlevel=desktop console=tty0 console=ttyS0,115200
CFG
  if command -v extlinux >/dev/null 2>&1; then
    extlinux --install "$MNT/boot" 2>/dev/null && echo "      bootloader: extlinux installed" || echo "      bootloader: extlinux skipped"
    if command -v syslinux >/dev/null 2>&1 && [ -f /usr/lib/syslinux/mbr.bin ]; then
      dd if=/usr/lib/syslinux/mbr.bin of="$DEV" bs=440 count=1 conv=notrunc 2>/dev/null || true
    fi
  elif command -v grub-install >/dev/null 2>&1; then
    grub-install --boot-directory="$MNT/boot" "$DEV" 2>/dev/null && echo "      bootloader: grub installed" || echo "      bootloader: grub skipped"
  else
    echo "      bootloader: no extlinux/grub available, kernel copied to /boot only"
  fi
else
  echo "      bootloader: no kernel image found (live media only), skipped"
fi

sync
umount "$MNT" 2>/dev/null || true
trap - EXIT
echo "Aether Linux installed to $DEV ($FS). Reboot and select the disk in your firmware boot menu."
