#!/usr/bin/env bash
# =============================================================================
# Aether Linux — aarch64 (arm64) cross build
#
# Standalone, self-contained variant of scripts/build-kernel.sh +
# build-busybox.sh + build-system.sh + mkrootfs.sh + smoke-test.sh for arm64.
# Nothing here touches the x86_64 build path or scripts/mkrootfs.sh (which
# hardcodes x86_64 sysroot paths and host binaries).
#
# Usage:  scripts/build-arm64.sh [stage ...]
#   stages: deps zlib kernel busybox system packages rootfs smoke pack all
#   (default: all)
#
# Environment knobs:
#   WORK=out-of-tree work dir   OUT=artifact dir   KVER=6.6.140   BBVER=1.36.1
#   ZLIBVER=1.3.1  CROSS=aarch64-linux-gnu-  CC=${CROSS}gcc  JOBS=$(nproc)
#   FORCE=1 rebuild even if outputs exist   SMOKE_TIMEOUT=180
#   SMOKE_NIC=1 attach a virtio-net-pci NIC   SMOKE_SCREENSHOT=1 best effort
#   PREINSTALL=1 install the example .asp/.axp into the rootfs (via host aet)
#   QEMU=qemu-system-aarch64   AETHER_VERSION=2.8.0
#
# Host packages expected (see .github/workflows/arm64.yml):
#   build-essential bison flex bc libssl-dev libelf-dev libncurses-dev cpio
#   gzip xz-utils bzip2 zlib1g-dev ca-certificates curl wget
#   gcc-aarch64-linux-gnu libc6-arm64-cross libc6-dev-arm64-cross qemu-system-arm
# =============================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${WORK:-$ROOT/work/arm64}"
OUT="${OUT:-$ROOT/out/arm64}"
CROSS="${CROSS:-aarch64-linux-gnu-}"
CC="${CC:-${CROSS}gcc}"
KVER="${KVER:-6.6.140}"
BBVER="${BBVER:-1.36.1}"
ZLIBVER="${ZLIBVER:-1.3.1}"
JOBS="${JOBS:-$( (nproc 2>/dev/null || echo 2) )}"
FORCE="${FORCE:-0}"
SMOKE_TIMEOUT="${SMOKE_TIMEOUT:-180}"
SMOKE_NIC="${SMOKE_NIC:-1}"
SMOKE_SCREENSHOT="${SMOKE_SCREENSHOT:-1}"
PREINSTALL="${PREINSTALL:-1}"
QEMU="${QEMU:-qemu-system-aarch64}"
AETHER_VERSION="${AETHER_VERSION:-2.8.0}"
KFRAG="${KFRAG:-$ROOT/scripts/aether-arm64.config}"

SYSROOT="${SYSROOT:-/usr/aarch64-linux-gnu}"
ZLIB_PREFIX="$WORK/sysroot-zlib"
RFS="$WORK/rootfs"
QEMU_PID=""

log()  { printf '\033[1;36m[arm64]\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[arm64] WARN:\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31m[arm64] ERROR:\033[0m %s\n' "$*" >&2; exit 1; }
stage(){ printf '\n\033[1;35m=== %s ===\033[0m\n' "$*"; }

cleanup() {
  if [ -n "$QEMU_PID" ] && kill -0 "$QEMU_PID" 2>/dev/null; then
    kill "$QEMU_PID" 2>/dev/null || true
    wait "$QEMU_PID" 2>/dev/null || true
  fi
}
trap cleanup EXIT

# ----------------------------------------------------------------------------
# helpers
# ----------------------------------------------------------------------------
# fetch_url <dest> <url> [url...]  — download with retries and mirror fallback
fetch_url() {
  local dest="$1"; shift
  local tmp="$dest.tmp" url
  if [ -s "$dest" ]; then log "cached: $(basename "$dest")"; return 0; fi
  mkdir -p "$(dirname "$dest")"
  for url in "$@"; do
    log "downloading $url"
    rm -f "$tmp"
    if curl -fL --connect-timeout 20 --max-time 1200 --retry 3 --retry-delay 3 \
            --retry-all-errors -o "$tmp" "$url" && [ -s "$tmp" ]; then
      mv "$tmp" "$dest"
      return 0
    fi
    warn "download failed: $url"
    rm -f "$tmp"
  done
  return 1
}

# readelf for the cross target (falls back to host readelf, which still knows AArch64)
readelf_bin() {
  if command -v "${CROSS}readelf" >/dev/null 2>&1; then echo "${CROSS}readelf"
  else echo readelf; fi
}

is_aarch64() { # <file>  — ELF/archive whose machine is AArch64
  local f="$1"
  [ -f "$f" ] || return 1
  "$(readelf_bin)" -h "$f" 2>/dev/null | grep -q 'AArch64'
}

# The raw arm64 kernel Image carries a 64-byte header whose magic word at
# offset 56 is 0x644d5241 ("ARM\x64"); QEMU will not boot it without that.
is_arm64_image() { # <file>
  local f="$1"
  [ -f "$f" ] || return 1
  dd if="$f" bs=1 skip=56 count=4 status=none 2>/dev/null | grep -q 'ARMd'
}

# ----------------------------------------------------------------------------
# stage: deps — fail fast with an actionable message
# ----------------------------------------------------------------------------
deps_check() {
  stage "deps: checking cross toolchain and host tools"
  [ -d "$ROOT/system" ] || die "\$ROOT=$ROOT does not look like an Aether Linux checkout (missing system/). Run this script from the real repo (scripts/build-arm64.sh)."
  [ -f "$KFRAG" ] || die "kernel config fragment not found: $KFRAG"
  local missing=() t
  for t in "${CROSS}gcc" "${CROSS}ld" "${CROSS}ar" "${CROSS}ranlib" "${CROSS}objcopy" \
           make gcc cpio gzip xz tar curl sha256sum awk sed; do
    command -v "$t" >/dev/null 2>&1 || missing+=("$t")
  done
  for t in "$SYSROOT/include/stdio.h" "$SYSROOT/lib/libc.a" "$SYSROOT/lib/crt1.o"; do
    [ -e "$t" ] || missing+=("$t")
  done
  # the dynamic loader / runtime libc are needed later when assembling rootfs
  local ldso=""
  for c in "$SYSROOT/lib/ld-linux-aarch64.so.1" /lib/ld-linux-aarch64.so.1; do
    [ -e "$c" ] && { ldso="$c"; break; }
  done
  [ -n "$ldso" ] || missing+=("$SYSROOT/lib/ld-linux-aarch64.so.1")
  if [ "${#missing[@]}" -gt 0 ]; then
    {
      echo "missing build prerequisites:"
      printf '  - %s\n' "${missing[@]}"
      echo
      echo "install them with:"
      echo "  sudo apt-get update && sudo apt-get install -y --no-install-recommends \\"
      echo "    build-essential bison flex bc libssl-dev libelf-dev libncurses-dev \\"
      echo "    cpio gzip xz-utils bzip2 zlib1g-dev ca-certificates curl wget \\"
      echo "    gcc-aarch64-linux-gnu libc6-arm64-cross libc6-dev-arm64-cross qemu-system-arm"
      echo
      echo "(libc6-dev-arm64-cross is the one that provides libc.a/crt1.o/headers;"
      echo " libc6-arm64-cross alone only ships the runtime .so files.)"
    } >&2
    exit 1
  fi
  log "toolchain: $($CC --version | head -n1)"
  log "sysroot:   $SYSROOT (ld.so: $ldso)"
}

# ----------------------------------------------------------------------------
# stage: zlib — cross build libz.a + zlib.h for `aet ... -lz`
# ----------------------------------------------------------------------------
zlib_build() {
  stage "zlib $ZLIBVER (static, aarch64)"
  if [ -f "$ZLIB_PREFIX/lib/libz.a" ] && [ -f "$ZLIB_PREFIX/include/zlib.h" ] && [ "$FORCE" != 1 ]; then
    log "zlib already built ($ZLIB_PREFIX), skipping"
    return 0
  fi
  local tb="$WORK/dl/zlib-$ZLIBVER.tar.gz" zdir="$WORK/zlib-$ZLIBVER"
  fetch_url "$tb" \
    "https://github.com/madler/zlib/releases/download/v$ZLIBVER/zlib-$ZLIBVER.tar.gz" \
    "https://zlib.net/fossils/zlib-$ZLIBVER.tar.gz" \
    "https://github.com/madler/zlib/archive/refs/tags/v$ZLIBVER.tar.gz" \
    || die "could not download zlib $ZLIBVER"
  rm -rf "$zdir"
  mkdir -p "$WORK/zlib-src"; rm -rf "$WORK/zlib-src"; mkdir -p "$WORK/zlib-src"
  tar -C "$WORK/zlib-src" -xf "$tb" || die "cannot extract $tb"
  local sub; sub="$(find "$WORK/zlib-src" -maxdepth 1 -mindepth 1 -type d | head -n1)"
  [ -n "$sub" ] || die "unexpected zlib tarball layout"
  mv "$sub" "$zdir"; rm -rf "$WORK/zlib-src"
  (
    cd "$zdir"
    CC="$CC" AR="${CROSS}ar" RANLIB="${CROSS}ranlib" CFLAGS="-O2 -fPIC" \
      ./configure --static >/dev/null
    make -j"$JOBS" libz.a
  ) || die "zlib cross build failed"
  mkdir -p "$ZLIB_PREFIX/include" "$ZLIB_PREFIX/lib"
  install -m 0644 "$zdir/zlib.h" "$zdir/zconf.h" "$ZLIB_PREFIX/include/"
  install -m 0644 "$zdir/libz.a" "$ZLIB_PREFIX/lib/libz.a"
  is_aarch64 "$ZLIB_PREFIX/lib/libz.a" || die "cross zlib is not an AArch64 object: $ZLIB_PREFIX/lib/libz.a"
  log "zlib ready: $ZLIB_PREFIX/{include/zlib.h,lib/libz.a} (AArch64)"
}

# ----------------------------------------------------------------------------
# stage: kernel — Linux $KVER arm64 defconfig + fragment -> Image / Image.gz
# ----------------------------------------------------------------------------
# Required symbols in the final .config. Includes non-prompt symbols (selected
# by ARM64 or by the symbols above) so a broken merge is caught here instead of
# in QEMU.
KCONFIG_REQUIRED=(
  ARM64
  BLK_DEV_INITRD RD_GZIP DEVTMPFS DEVTMPFS_MOUNT PRINTK
  TMPFS SHMEM PROC_FS SYSFS
  UNIX98_PTYS VT VT_CONSOLE
  ARM_AMBA SERIAL_CORE SERIAL_CORE_CONSOLE SERIAL_AMBA_PL011 SERIAL_AMBA_PL011_CONSOLE
  ARM_GIC ARM_GIC_V3 ARM_ARCH_TIMER
  PCI PCI_HOST_GENERIC VIRTIO VIRTIO_MMIO VIRTIO_PCI VIRTIO_BLK VIRTIO_NET
  EXT4_FS
  DRM DRM_KMS_HELPER DRM_FBDEV_EMULATION DRM_VIRTIO_GPU
  FB FRAMEBUFFER_CONSOLE FONT_SUPPORT FONT_8x16
  INPUT_EVDEV
  NET INET UNIX PACKET NETDEVICES
  ?SOUND ?SND ?SND_PCM ?SND_SOC ?SND_SIMPLE_CARD
  ?WIRELESS ?CFG80211 ?MAC80211 ?WLAN
  BINFMT_ELF BINFMT_SCRIPT
)
# symbol -> hint, used when a symbol is missing from the final .config
kconfig_hint() {
  case "$1" in
    DRM_VIRTIO_GPU|DRM_KMS_HELPER) echo "no /dev/fb0 -> aurora-desktop exits(1), no AURORA_READY (needs DRM=y, PCI=y, VIRTIO=y)" ;;
    DRM_FBDEV_EMULATION)          echo "virtio-gpu without fbdev emulation -> no /dev/fb0" ;;
    FB|FRAMEBUFFER_CONSOLE|FONT_SUPPORT|FONT_8x16) echo "fbdev/fbcon missing -> /dev/fb0 and VT console unavailable" ;;
    SERIAL_AMBA_PL011*|SERIAL_CORE*) echo "PL011 console missing -> no serial output at all on -M virt" ;;
    ARM_AMBA)                     echo "PL011 driver depends on CONFIG_ARM_AMBA" ;;
    ARM_GIC|ARM_GIC_V3|ARM_ARCH_TIMER) echo "no interrupt controller / arch timer -> kernel hangs before any output (QEMU virt uses GICv2 by default)" ;;
    PCI_HOST_GENERIC|PCI|VIRTIO_PCI|VIRTIO*) echo "virtio-gpu-pci / virtio-net-pci / virtio-blk need PCI + VIRTIO_PCI" ;;
    BLK_DEV_INITRD|RD_GZIP)       echo "initrd (initramfs) cannot be unpacked" ;;
    DEVTMPFS*)                    echo "/dev (console, fb0, vda) will be missing at boot" ;;
    UNIX98_PTYS)                  echo "devpts unavailable (/dev/pts)" ;;
    EXT4_FS)                      echo "persistent disk mount (ext4) will fail, live mode only" ;;
    UNIX|INET|PACKET|NET|NETDEVICES) echo "AF_UNIX socket (/run/aetherd.sock, AGP) or DHCP will not work" ;;
    *) echo "kernel feature missing for arm64 QEMU boot" ;;
  esac
}

verify_kernel_config() { # <path to .config>
  local cfg="$1" sym missing=() bad=0
  [ -f "$cfg" ] || die "verify_kernel_config: $cfg not found"
  for sym in "${KCONFIG_REQUIRED[@]}"; do
    if [ "${sym:0:1}" = "?" ]; then
      # ?SYM: accept =y or =m (used for features whose kconfig dependencies are
      # modules in the defconfig, e.g. CFG80211/MAC80211 with RFKILL/CRYPTO=m)
      local s2="${sym#\?}"
      if ! grep -qE "^CONFIG_${s2}=[ym]\$" "$cfg"; then
        local cur2; cur2="$(grep -E "^(# )?CONFIG_${s2}[= ]" "$cfg" | head -n1 || true)"
        missing+=("${s2}${cur2:+ (now: ${cur2})}")
      fi
    elif ! grep -q "^CONFIG_${sym}=y\$" "$cfg"; then
      local cur; cur="$(grep -E "^(# )?CONFIG_${sym}[= ]" "$cfg" | head -n1 || true)"
      missing+=("${sym}${cur:+ (now: ${cur})}")
    fi
  done
  if [ "${#missing[@]}" -gt 0 ]; then
    {
      echo "kernel config check FAILED — these symbols are not =y in $cfg:"
      for sym in "${missing[@]}"; do
        printf '  - CONFIG_%s\n      hint: %s\n' "$sym" "$(kconfig_hint "${sym%% *}")"
      done
      echo
      echo "Most common causes:"
      echo "  * a dependency is unmet (e.g. DRM_VIRTIO_GPU needs DRM + PCI + VIRTIO)"
      echo "  * the symbol name changed in Linux $KVER (check drivers/*/Kconfig)"
      echo "  * the symbol was turned into a module (=m) instead of =y"
      echo "Inspect with:  grep -E 'DRM_VIRTIO|FBDEV|PL011|VIRTIO' $cfg"
    } >&2
    exit 1
  fi
  log "kernel config OK: all ${#KCONFIG_REQUIRED[@]} required symbols are =y"
}

kernel_build() {
  stage "Linux $KVER (arm64)"
  local kdir="$WORK/linux-$KVER" tb="$WORK/dl/linux-$KVER.tar.xz"
  if [ -f "$kdir/arch/arm64/boot/Image" ] && [ "$FORCE" != 1 ]; then
    log "reusing cached arm64 kernel tree: $kdir"
  else
    fetch_url "$tb" \
      "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-$KVER.tar.xz" \
      "https://mirrors.edge.kernel.org/pub/linux/kernel/v6.x/linux-$KVER.tar.xz" \
      "https://mirrors.tuna.tsinghua.edu.cn/kernel/v6.x/linux-$KVER.tar.xz" \
      "https://mirrors.ustc.edu.cn/kernel.org/linux/kernel/v6.x/linux-$KVER.tar.xz" \
      || die "could not download linux-$KVER"
    [ -d "$kdir" ] || { log "extracting linux-$KVER..."; tar -C "$WORK" -xf "$tb" || die "cannot extract $tb"; }
    local MK=(make -C "$kdir" ARCH=arm64 CROSS_COMPILE="$CROSS")
    log "make ARCH=arm64 defconfig"
    "${MK[@]}" defconfig >/dev/null
    log "merging config fragment $(basename "$KFRAG")"
    ( cd "$kdir" && ARCH=arm64 CROSS_COMPILE="$CROSS" \
        bash ./scripts/kconfig/merge_config.sh -m .config "$KFRAG" ) || die "merge_config.sh failed"
    "${MK[@]}" olddefconfig >/dev/null
    verify_kernel_config "$kdir/.config"
    log "building: make -j$JOBS ARCH=arm64 CROSS_COMPILE=$CROSS Image.gz"
    if ! "${MK[@]}" -j"$JOBS" Image.gz; then
      warn "make Image.gz failed, retrying with plain Image target"
      "${MK[@]}" -j"$JOBS" Image || die "kernel build failed"
    fi
  fi
  local img="$kdir/arch/arm64/boot/Image" imgz="$kdir/arch/arm64/boot/Image.gz"
  [ -f "$img" ] || die "kernel Image not found at $img"
  if [ ! -f "$imgz" ]; then
    warn "Image.gz missing, compressing Image manually"
    gzip -9 -c "$img" > "$imgz"
  fi
  mkdir -p "$OUT"
  cp -f "$img" "$OUT/Image"
  cp -f "$imgz" "$OUT/Image.gz"
  is_arm64_image "$OUT/Image" || die "$OUT/Image is not a valid arm64 boot Image (bad header magic)"
  ls -la "$OUT/Image" "$OUT/Image.gz"
  log "kernel done: $OUT/Image ($(( $(stat -c %s "$OUT/Image") / 1024 )) KiB)"
}

# ----------------------------------------------------------------------------
# stage: busybox — static arm64 busybox + applet symlink tree
# ----------------------------------------------------------------------------
BB_SYMS="ASH SH_IS_ASH MDEV MOUNT MKFS_EXT2 UDHCPC IP IFCONFIG ROUTE PING NSLOOKUP WGET \
TAR GZIP AWK SED CP LS CAT CHMOD CHOWN LN MKDIR RM MV SYNC SLEEP FIND GREP ECHO \
KILL DD DF FREE HEAD TAIL SORT TR WC XARGS TEST PRINTF ENV TRUE FALSE READLINK \
REALPATH STAT TOUCH UNAME WHOAMI PS TOP MODPROBE SWAPON SNTP DATE HOSTNAME UMASK"

busybox_build() {
  stage "BusyBox $BBVER (static, arm64)"
  local bdir="$WORK/busybox-$BBVER" bbstage="$WORK/busybox-install"
  if [ -f "$OUT/busybox" ] && [ -d "$bbstage/bin" ] && [ "$FORCE" != 1 ]; then
    log "busybox already built, skipping"
    return 0
  fi
  if [ ! -d "$bdir" ]; then
    local tb="$WORK/dl/busybox-$BBVER.tar.gz"
    fetch_url "$tb" \
      "https://github.com/mirror/busybox/archive/refs/tags/1_36_1.tar.gz" \
      "https://busybox.net/downloads/busybox-$BBVER.tar.bz2" \
      || die "could not download busybox $BBVER"
    rm -rf "$WORK/bb-src"; mkdir -p "$WORK/bb-src"
    tar -C "$WORK/bb-src" -xf "$tb" || die "cannot extract $tb"
    local sub; sub="$(find "$WORK/bb-src" -maxdepth 1 -mindepth 1 -type d | head -n1)"
    [ -n "$sub" ] || die "unexpected busybox tarball layout"
    mv "$sub" "$bdir"; rm -rf "$WORK/bb-src"
  fi
  (
    set -e
    cd "$bdir"
    make ARCH=arm64 CROSS_COMPILE="$CROSS" defconfig >/dev/null
    sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/' .config
    grep -q '^CONFIG_STATIC=y' .config || echo 'CONFIG_STATIC=y' >> .config
    # newer kernel headers dropped the CBQ constants that the tc applet needs
    sed -i 's/^CONFIG_TC=y/# CONFIG_TC is not set/' .config
    enable_cfg() {
      if   grep -q "^# CONFIG_$1 is not set" .config; then sed -i "s/^# CONFIG_$1 is not set/CONFIG_$1=y/" .config
      elif grep -q "^CONFIG_$1=" .config;           then sed -i "s/^CONFIG_$1=.*/CONFIG_$1=y/" .config
      else echo "CONFIG_$1=y" >> .config; fi
    }
    for sym in $BB_SYMS FEATURE_IP_ADDRESS FEATURE_IP_LINK FEATURE_IP_ROUTE; do enable_cfg "$sym"; done
    make ARCH=arm64 CROSS_COMPILE="$CROSS" oldconfig </dev/null >/dev/null 2>&1 || true
    make -j"$JOBS" ARCH=arm64 CROSS_COMPILE="$CROSS"
  ) || die "busybox build failed (check CONFIG_STATIC / libc.a availability)"
  mkdir -p "$OUT"; cp -f "$bdir/busybox" "$OUT/busybox"
  is_aarch64 "$OUT/busybox" || die "$OUT/busybox is not an AArch64 binary"
  if "$(readelf_bin)" -l "$OUT/busybox" 2>/dev/null | grep -q INTERP; then
    die "$OUT/busybox is dynamically linked (CONFIG_STATIC did not take effect)"
  fi
  # build the applet symlink tree without executing the arm64 binary
  rm -rf "$bbstage"
  ( cd "$bdir" && make ARCH=arm64 CROSS_COMPILE="$CROSS" CONFIG_PREFIX="$bbstage" install >/dev/null )
  [ -e "$bbstage/bin/sh" ] || die "busybox install tree has no /bin/sh"
  log "busybox done: $OUT/busybox (static AArch64), applet tree: $bbstage"
}

# ----------------------------------------------------------------------------
# stage: system — cross compile all first-party userland
# ----------------------------------------------------------------------------
# aot is intentionally NOT built: it would need a *target* C compiler (tcc/gcc)
# inside the image to turn .abc into .oat. aet's try_aot() returns silently when
# /usr/bin/aot is absent, so bytecode apps still run under avm (interpreted).
SYSTEM_TARGETS="aetherd aetherctl aet avm abcc abcasm aurora-desktop \
aurora-term aurora-files aurora-store aurora-settings aurora-edit aurora-calc aurora-about aurora-installer aurora-bl aurora-root aurora-browser aurora-audio aurora-sysinstall aurora-login aurora-logs"

system_build() {
  stage "Aether userland (aarch64)"
  local bindir="$OUT/bin"
  mkdir -p "$bindir"
  if [ ! -f "$ZLIB_PREFIX/lib/libz.a" ]; then
    warn "cross zlib missing, building it first"
    zlib_build
  fi
  local cflags="-O2 -Wall -Wextra -Wno-unused-parameter -fstack-protector-strong -D_FORTIFY_SOURCE=2 -Wformat=2 -I$ZLIB_PREFIX/include -L$ZLIB_PREFIX/lib"
  make -C "$ROOT/system" --no-print-directory BUILD="$bindir" clean >/dev/null 2>&1 || true
  # The Makefile's goals are $(BIN)/<name>, i.e. absolute paths here.
  local goals=() b
  for b in $SYSTEM_TARGETS; do goals+=("$bindir/$b"); done
  make -C "$ROOT/system" --no-print-directory BUILD="$bindir" -j"$JOBS" \
       CC="$CC" CFLAGS="$cflags" "${goals[@]}" \
    || die "userland build failed (see compiler output above)"
  local missing=()
  for b in $SYSTEM_TARGETS; do
    [ -x "$bindir/$b" ] || missing+=("$b")
  done
  [ "${#missing[@]}" -eq 0 ] || die "binaries not produced: ${missing[*]}"
  for b in $SYSTEM_TARGETS; do
    is_aarch64 "$bindir/$b" || die "$bindir/$b is not an AArch64 binary"
  done
  log "userland built: $(ls "$bindir" | wc -l) AArch64 binaries in $bindir"
}

# ----------------------------------------------------------------------------
# stage: packages — build .asp/.axp with *host* tools (packages are data only)
# ----------------------------------------------------------------------------
# The packages are ZIP containers: bytecode (.abc) is architecture neutral and
# the only native payload (native-hello) is cross compiled here. The arm64
# abcc/aet binaries cannot run on the x86 host, so we build a throwaway host
# copy purely as a packaging tool. Everything in this stage is best effort.
host_tools_build() {
  local h="$WORK/host/bin"
  mkdir -p "$h"
  if [ -x "$h/abcc" ] && [ -x "$h/aet" ] && [ "$FORCE" != 1 ]; then return 0; fi
  command -v gcc >/dev/null 2>&1 || { warn "host gcc missing, skipping package tools"; return 1; }
  gcc -O2 -w -o "$h/abcc" "$ROOT/system/runtime/abcc.c" "$ROOT/system/runtime/abc.c" || return 1
  gcc -O2 -w -o "$h/aet" "$ROOT/system/aet/aet.c" "$ROOT/system/aet/zip.c" \
      "$ROOT/system/aet/sha256.c" "$ROOT/system/aet/rsa.c" -lz || return 1
  return 0
}

packages_build() {
  stage "example packages (.asp / .axp, best effort)"
  local repo="$OUT/repo" tmp="$WORK/pkgtmp" h="$WORK/host/bin"
  rm -rf "$repo" "$tmp"; mkdir -p "$repo" "$tmp"
  if ! host_tools_build; then
    warn "host packaging tools unavailable — leaving an empty repository"
    printf '# aether-arm64: no packages built in this run\n' > "$repo/index.txt"
    return 0
  fi
  set +e
  mkdir -p "$tmp/hello/code"
  cp "$ROOT/packages/hello/aether.appinfo" "$tmp/hello/"
  "$h/abcc" "$ROOT/packages/hello/app.a" -o "$tmp/hello/code/app.abc" &&
  "$h/aet" build "$tmp/hello" -o "$repo/hello.axp"
  mkdir -p "$tmp/fib/code"
  cp "$ROOT/packages/fib/aether.appinfo" "$tmp/fib/"
  "$h/abcc" "$ROOT/packages/fib/app.a" -o "$tmp/fib/code/app.abc" &&
  "$h/aet" build "$tmp/fib" -o "$repo/fib.axp"
  mkdir -p "$tmp/nativehello/code"
  cp "$ROOT/packages/native-hello/aether.appinfo" "$tmp/nativehello/"
  "$CC" -O2 -Wall -o "$tmp/nativehello/code/app" \
      "$ROOT/packages/native-hello/main.c" "$ROOT/system/common/agp_client.c" &&
  "$h/aet" build "$tmp/nativehello" -o "$repo/native-hello.axp"
  "$h/aet" build "$ROOT/packages/aether-welcome" -o "$repo/aether-welcome.asp"
  local rc=$?
  set -e
  rm -rf "$tmp"
  if [ "$rc" != 0 ] || [ ! -f "$repo/hello.axp" ]; then
    warn "package build failed (rc=$rc) — continuing with an empty repository"
  fi
  # index.txt: name|kind|version|desc|file|sha256  ( '#' lines are skipped by aet )
  idx_line() {
    local sum; sum="$(sha256sum "$repo/$5" 2>/dev/null | awk '{print $1}')"
    echo "$1|$2|$3|$4|$5|$sum"
  }
  {
    [ -f "$repo/hello.axp" ]          && idx_line hello application 2.8.0 "Hello from Aether bytecode (bytecode app)" hello.axp
    [ -f "$repo/fib.axp" ]            && idx_line fib application 2.8.0 "Fibonacci numbers via AetherRT bytecode" fib.axp
    [ -f "$repo/native-hello.axp" ]   && idx_line native-hello application 2.8.0 "Native ELF application with AGP window" native-hello.axp
    [ -f "$repo/aether-welcome.asp" ] && idx_line aether-welcome software 2.8.0 "Aether Linux welcome command-line tool" aether-welcome.asp
    true
  } > "$repo/index.txt"
  log "packages: $(ls "$repo" | tr '\n' ' ')"
}

# ----------------------------------------------------------------------------
# stage: rootfs — assemble the arm64 initramfs tree + initrd.cpio.gz
# ----------------------------------------------------------------------------
GLIBC_LIBS="libc.so.6 libm.so.6 libpthread.so.0 libdl.so.2 librt.so.1 libgcc_s.so.1 libresolv.so.2 libutil.so.1"

find_first() { # <name> [dirs...] -> prints first existing path
  local name="$1"; shift
  local d
  for d in "$@"; do
    if [ -e "$d/$name" ]; then echo "$d/$name"; return 0; fi
  done
  return 1
}

libgcc_dir() {
  find /usr/lib/gcc-cross/aarch64-linux-gnu /usr/lib/gcc/aarch64-linux-gnu \
       -maxdepth 2 -name 'libgcc_s.so.1' 2>/dev/null | head -n1 || true
}

preinstall_packages() {
  local h="$WORK/host/bin" repo="$OUT/repo" p
  [ "$PREINSTALL" = 1 ] || { log "PREINSTALL=0: skipping package preinstall"; return 0; }
  [ -x "$h/aet" ] || { warn "host aet missing: skipping package preinstall"; return 0; }
  # aet enforces RSA package signatures; repo packages are unsigned unless the CI
  # signing step (AETHER_REPO_PRIVATE_PEM secret) ran -> dev switch for this stage only
  if ! ls "$repo"/*.sig >/dev/null 2>&1; then export AETHER_ALLOW_UNSIGNED=1; fi
  for p in hello.axp fib.axp native-hello.axp aether-welcome.asp; do
    [ -f "$repo/$p" ] || continue
    if AET_ROOT="$RFS" "$h/aet" install "$repo/$p"; then
      log "preinstalled $p"
    else
      warn "preinstall of $p failed (non fatal, live install in guest still works)"
    fi
  done
}

rootfs_build() {
  stage "assembling arm64 rootfs"
  [ -f "$OUT/busybox" ] || die "missing $OUT/busybox (run the busybox stage first)"
  [ -x "$OUT/bin/aetherd" ] || die "missing $OUT/bin/aetherd (run the system stage first)"
  [ -d "$WORK/busybox-install/bin" ] || die "missing busybox applet tree $WORK/busybox-install"
  [ -d "$SYSROOT/lib" ] || die "cross sysroot $SYSROOT/lib not found (apt install libc6-arm64-cross libc6-dev-arm64-cross)"
  rm -rf "$RFS"; mkdir -p "$RFS"
  cp -a "$ROOT/rootfs/." "$RFS/"
  mkdir -p "$RFS"/{bin,sbin,usr/bin,usr/sbin,usr/lib,usr/share,etc,var/lib/aet/files,\
var/cache/aet/oat,var/log,home/aether,root,tmp,run,proc,sys,dev,lib,lib64,opt,media,mnt}
  mkdir -p "$RFS"/{lib/aarch64-linux-gnu,usr/lib/aarch64-linux-gnu,usr/share/aether/rt,\
usr/share/aether/common,usr/share/aether/repo,usr/share/aether/apps,usr/share/applications}
  chmod 1777 "$RFS/tmp"; chmod 700 "$RFS/root"

  # --- busybox + applet symlinks (copied from the install tree; the arm64
  #     binary cannot be executed on the x86 host) -------------------------
  cp -a "$WORK/busybox-install/." "$RFS/"
  [ -x "$RFS/bin/busybox" ] || die "busybox not installed into rootfs"
  [ -e "$RFS/bin/sh" ] || [ -L "$RFS/bin/sh" ] || ln -sf /bin/busybox "$RFS/bin/sh"

  # --- first-party binaries ------------------------------------------------
  install -m 0755 "$OUT/bin/aetherd" "$RFS/sbin/aetherd"
  for b in aetherctl aet avm abcc abcasm aurora-desktop aurora-term aurora-files \
           aurora-store aurora-settings aurora-edit aurora-calc aurora-about \
           aurora-installer aurora-bl aurora-root aurora-browser aurora-audio aurora-sysinstall aurora-login aurora-logs; do
    [ -x "$OUT/bin/$b" ] && install -m 0755 "$OUT/bin/$b" "$RFS/usr/bin/$b"
  done
  mkdir -p "$RFS/usr/share/applications" "$RFS/usr/share/aether"
  install -m 0755 "$ROOT/scripts/aether-sysinstall.sh" "$RFS/usr/share/aether/sysinstall.sh"
  cat > "$RFS/usr/share/applications/aurora-sysinstall.desktop" <<'DEOF'
[Desktop Entry]
Type=Application
Name=System Installer
Comment=Install Aether Linux to a disk (ext4 + copy rootfs + bootloader)
Exec=/usr/bin/aurora-sysinstall
Categories=System;
DEOF
  ln -sf /sbin/aetherd "$RFS/sbin/init"          # replaces busybox init link
  # NB: -e follows the symlink, which is dangling on the host -> also accept -L
  [ -e "$RFS/sbin/init" ] || [ -L "$RFS/sbin/init" ] || die "/sbin/init missing"

  # --- AetherRT sources + agp.h (consumed by aot if a compiler is present) --
  for f in "$ROOT/system/runtime/aetrt.c" "$ROOT/system/runtime/aetrt.h" \
           "$ROOT/system/runtime/aetrt_libc.h" "$ROOT/system/runtime/agp_rt.c"; do
    [ -f "$f" ] && cp -f "$f" "$RFS/usr/share/aether/rt/"
  done
  [ -f "$ROOT/system/common/agp.h" ] && cp -f "$ROOT/system/common/agp.h" "$RFS/usr/share/aether/common/"

  # --- offline repository ---------------------------------------------------
  if [ -f "$OUT/repo/index.txt" ]; then
    cp -f "$OUT/repo/index.txt" "$RFS/usr/share/aether/repo/"
    for p in "$OUT"/repo/*.asp "$OUT"/repo/*.axp; do
      [ -e "$p" ] && cp -f "$p" "$RFS/usr/share/aether/repo/"
    done
  else
    printf '# aether-arm64: empty offline repository\n' > "$RFS/usr/share/aether/repo/index.txt"
  fi

  # --- glibc runtime (aarch64) ---------------------------------------------
  # The kernel loads the interpreter hardcoded in the ELF PT_INTERP, which for
  # aarch64 is /lib/ld-linux-aarch64.so.1 -> that exact path MUST exist.
  local extra_libgcc; extra_libgcc="$(libgcc_dir || true)"
  local dest l src
  for dest in /lib /lib/aarch64-linux-gnu /usr/lib/aarch64-linux-gnu; do
    for l in $GLIBC_LIBS; do
      src="$(find_first "$l" "$SYSROOT/lib" "/usr/lib/aarch64-linux-gnu" \
              "/usr/aarch64-linux-gnu/usr/lib" "$(dirname "${extra_libgcc:-/nonexistent/x}")" || true)"
      if [ -n "$src" ]; then cp -L "$src" "$RFS/$dest/$l"; fi
    done
    # NSS modules (glibc < 2.33 only; harmless if absent)
    for src in "$SYSROOT/lib"/libnss_*.so*; do
      [ -e "$src" ] && cp -L "$src" "$RFS/$dest/" || true
    done
  done
  local ldso; ldso="$(find_first ld-linux-aarch64.so.1 "$SYSROOT/lib" /usr/lib/aarch64-linux-gnu /lib || true)"
  [ -n "$ldso" ] || die "cannot find ld-linux-aarch64.so.1 in the cross sysroot ($SYSROOT/lib)"
  cp -L "$ldso" "$RFS/lib/ld-linux-aarch64.so.1"
  cp -L "$ldso" "$RFS/lib64/ld-linux-aarch64.so.1"
  cp -L "$ldso" "$RFS/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1"
  chmod 0755 "$RFS/lib/ld-linux-aarch64.so.1" "$RFS/lib64/ld-linux-aarch64.so.1"

  # hard gates: every dynamic binary we ship must have a resolvable interpreter
  local bin interp missing_interp=0
  for bin in "$RFS/sbin/aetherd" "$RFS"/usr/bin/aet "$RFS"/usr/bin/avm \
             "$RFS"/usr/bin/aurora-desktop "$RFS"/usr/bin/aetherctl; do
    [ -e "$bin" ] || continue
    interp="$("$(readelf_bin)" -l "$bin" 2>/dev/null | sed -n 's/.*Requesting program interpreter: \(.*\)\]/\1/p' | head -n1)"
    [ -z "$interp" ] && continue                    # static
    if [ ! -e "$RFS$interp" ]; then
      warn "PT_INTERP of $bin ($interp) is missing in the rootfs"
      missing_interp=1
    fi
  done
  [ "$missing_interp" = 0 ] || die "rootfs is missing the aarch64 dynamic loader — the kernel cannot exec /sbin/init"
  local lib
  for lib in libc.so.6 libm.so.6; do
    [ -e "$RFS/lib/$lib" ] || die "rootfs is missing /lib/$lib"
  done
  # libc.so.6 must be AArch64 (guards against a host lib leaking in)
  is_aarch64 "$RFS/lib/libc.so.6" || die "rootfs /lib/libc.so.6 is not AArch64"

  # --- package preinstall (host aet + AET_ROOT, no chroot/emulation needed) --
  preinstall_packages
  rm -rf "$RFS/tmp/"* 2>/dev/null || true
  chmod 0755 "$RFS/etc/aether/net-start.sh" "$RFS/etc/aether/udhcpc.script" 2>/dev/null || true

  # --- pack initramfs (newc + gzip, same as the x86_64 pipeline) ------------
  command -v cpio >/dev/null 2>&1 || die "cpio not installed (apt-get install -y cpio)"
  log "packing initrd..."
  if ! ( cd "$RFS" && find . -print0 | LC_ALL=C sort -z | cpio --null -o -H newc --quiet | gzip -9 ) \
        > "$OUT/initrd.cpio.gz"; then
    die "packing initrd.cpio.gz failed (cpio | gzip pipeline)"
  fi
  gzip -t "$OUT/initrd.cpio.gz" || die "initrd.cpio.gz failed gzip integrity check"
  # a silent cpio failure would otherwise produce a valid but empty archive
  if ! { gzip -dc "$OUT/initrd.cpio.gz" | cpio -it 2>/dev/null | grep -qxE '(\./)?sbin/init'; }; then
    die "initrd.cpio.gz does not contain ./sbin/init — the archive is empty or truncated"
  fi
  ls -la "$OUT/initrd.cpio.gz"
  log "rootfs done: $RFS  (packed: $OUT/initrd.cpio.gz, $(( $(stat -c %s "$OUT/initrd.cpio.gz") / 1024 )) KiB)"
}

# ----------------------------------------------------------------------------
# stage: smoke — boot Image + initrd in qemu-system-aarch64, assert AURORA_READY
# ----------------------------------------------------------------------------
smoke_test() {
  stage "QEMU smoke test (aarch64, -M virt)"
  local img="$OUT/Image" initrd="$OUT/initrd.cpio.gz" logf="$OUT/serial-aarch64.log"
  local mon="$WORK/qemu-mon.sock" shotdir="$OUT/screens"
  [ -f "$img" ] || die "missing $img"
  [ -f "$initrd" ] || die "missing $initrd"
  command -v "$QEMU" >/dev/null 2>&1 || die "$QEMU not found (apt install qemu-system-arm)"
  rm -f "$logf" "$mon"; mkdir -p "$shotdir"

  local args=(-M virt -cpu cortex-a57 -m 512 -smp 2 -display none -no-reboot
              -kernel "$img" -initrd "$initrd"
              -append "console=ttyAMA0,115200 rdinit=/sbin/init aether.runlevel=desktop loglevel=7"
              -serial "file:$logf" -monitor "unix:$mon,server,nowait"
              -device virtio-gpu-pci)
  # NOTE: aetherd only understands "aether.runlevel=" (see detect_runlevel());
  # there is no aether.net= switch, so we simply attach a NIC and let
  # /etc/aether/net-start.sh do DHCP (it degrades gracefully without one).
  if [ "$SMOKE_NIC" = 1 ]; then
    # romfile= avoids requiring ipxe efi-virtio.rom on minimal QEMU installs
    args+=(-netdev user,id=n0 -device virtio-net-pci,netdev=n0,romfile=)
  fi
  log "launching: $QEMU ${args[*]:0:8} ..."
  "$QEMU" "${args[@]}" >"$OUT/qemu-smoke.err" 2>&1 &
  QEMU_PID=$!

  local i ok=0
  for i in $(seq 1 "$SMOKE_TIMEOUT"); do
    if [ -f "$logf" ] && grep -aq 'AURORA_READY' "$logf"; then
      ok=1; log "AURORA_READY seen after ${i}s"; break
    fi
    if ! kill -0 "$QEMU_PID" 2>/dev/null; then
      warn "qemu exited before AURORA_READY (after ${i}s)"
      break
    fi
    sleep 1
  done

  if [ "$ok" != 1 ]; then
    warn "SMOKE TEST FAILED: AURORA_READY not found in $logf"
    {
      echo "----- serial log (tail) -----"
      tail -n 80 "$logf" 2>/dev/null || echo "(no serial output at all — check console=/PL011 config)"
      echo "-----------------------------"
      if [ -s "$OUT/qemu-smoke.err" ]; then echo "qemu stderr:"; cat "$OUT/qemu-smoke.err"; fi
      if [ -f "$logf" ]; then
        echo "diagnostics:"
        grep -aE "Kernel panic|Failed to execute|No such file|cannot open /dev/fb0|Unable to mount|VFS:|aetherd:|aurora-desktop:" "$logf" | tail -n 20 || true
        grep -aq "Kernel command line" "$logf" || echo "  ! kernel never parsed a command line: Image/console config broken"
        grep -aq "Run /sbin/init" "$logf" || echo "  ! kernel never tried to exec /sbin/init: initrd not unpacked (BLK_DEV_INITRD/RD_GZIP) ?"
        grep -aq "fb0" "$logf" || echo "  ! no fb0 evidence: DRM_VIRTIO_GPU/DRM_FBDEV_EMULATION missing -> aurora-desktop cannot open /dev/fb0"
      fi
    } >&2
    die "smoke test failed (log kept at $logf)"
  fi

  sleep 5
  # best-effort screenshot through the QEMU monitor (never fatal)
  if [ "$SMOKE_SCREENSHOT" = 1 ] && command -v python3 >/dev/null 2>&1 && [ -S "$mon" ]; then
    ( python3 - "$mon" "$shotdir/desktop-arm64.ppm" <<'PY' || true
import socket, sys, time
mon, shot = sys.argv[1], sys.argv[2]
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.settimeout(5)
try:
    s.connect(mon); time.sleep(0.5)
    try: s.recv(65536)
    except Exception: pass
    s.sendall(b'screendump ' + shot.encode() + b'\n')
    time.sleep(1.0)
    try: print(s.recv(65536).decode(errors='replace').strip())
    except Exception: pass
    s.close()
except Exception as e:
    print("screendump skipped:", e)
PY
    ) || true
    if [ -s "$shotdir/desktop-arm64.ppm" ] && [ -f "$ROOT/scripts/ppm2png.py" ]; then
      python3 "$ROOT/scripts/ppm2png.py" "$shotdir/desktop-arm64.ppm" \
        "$shotdir/desktop-arm64.png" >/dev/null 2>&1 || true
    fi
    [ -s "$shotdir/desktop-arm64.png" ] && log "screenshot: $shotdir/desktop-arm64.png" \
      || log "screenshot not captured (ignored; serial assertion is authoritative)"
  fi

  kill "$QEMU_PID" 2>/dev/null || true
  wait "$QEMU_PID" 2>/dev/null || true
  QEMU_PID=""

  log "serial highlights:"
  grep -aE "Linux version|Kernel command line|aetherd:|aurora-desktop:|AURORA_READY|net:" "$logf" | tail -n 30 || true
  grep -aq "aetherd: runlevel=desktop" "$logf" || warn "aetherd runlevel=desktop line not seen"
  log "SMOKE TEST PASSED: AURORA_READY on serial ($logf)"
}

# ----------------------------------------------------------------------------
# ----------------------------------------------------------------------------
# stage: proot — Termux / Tiny Container proot rootfs tarballs (+ entry script)
# ----------------------------------------------------------------------------
proot() {
  stage "packaging proot rootfs (Termux / Tiny Container)"
  [ -d "$RFS/bin" ] || die "rootfs not built yet (run the rootfs stage first)"
  mkdir -p "$RFS/usr/bin"
  cat > "$RFS/usr/bin/aether-proot" <<'PEOF'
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
  chmod 0755 "$RFS/usr/bin/aether-proot"
  cat > "$RFS/.tiny.yaml" <<'TEOF'
name: Aether Linux
boot_command: /usr/bin/aether-proot
TEOF
  ln -sf /usr/bin/aether-proot "$RFS/usr/bin/aether-start"
  rm -f "$OUT/aether-proot-arm64.tar.xz" "$OUT/aether-proot-arm64.tar.zst"
  tar -C "$RFS" --exclude=./proc --exclude=./sys --exclude=./dev -cf - . | xz -T0 -6 > "$OUT/aether-proot-arm64.tar.xz"
  if command -v zstd >/dev/null 2>&1; then
    tar -C "$RFS" --exclude=./proc --exclude=./sys --exclude=./dev -cf - . | zstd -T0 -3 -q -o "$OUT/aether-proot-arm64.tar.zst"
    cp "$OUT/aether-proot-arm64.tar.zst" "$OUT/rootfs.tar.zst"
  fi
  ls -la "$OUT/aether-proot-arm64.tar."* 2>/dev/null || true
}

# stage: pack — release tarball
# ----------------------------------------------------------------------------
pack() {
  stage "packaging artifacts"
  local tb="$OUT/aether-linux-$AETHER_VERSION-arm64.tar.gz"
  local files=()
  for f in Image Image.gz initrd.cpio.gz serial-aarch64.log; do
    [ -f "$OUT/$f" ] && files+=("$f")
  done
  [ "${#files[@]}" -gt 0 ] || die "nothing to pack in $OUT"
  rm -f "$tb"
  tar -czf "$tb" -C "$OUT" "${files[@]}"
  ls -la "$tb"
  log "artifacts in $OUT:"
  ls -la "$OUT" | sed 's/^/    /'
}

# ----------------------------------------------------------------------------
# main
# ----------------------------------------------------------------------------
run_stage() {
  case "$1" in
    deps)     deps_check ;;
    zlib)     zlib_build ;;
    kernel)   kernel_build ;;
    busybox)  busybox_build ;;
    system)   system_build ;;
    packages) packages_build ;;
    rootfs)   rootfs_build ;;
    smoke)    smoke_test ;;
    proot)    proot ;;
    pack)     pack ;;
    all)      deps_check; zlib_build; kernel_build; busybox_build; system_build
              packages_build; rootfs_build; smoke_test; proot; pack ;;
    *)        die "unknown stage '$1' (use: deps zlib kernel busybox system packages rootfs smoke pack all)" ;;
  esac
}

if [ "$#" -eq 0 ]; then set -- all; fi
mkdir -p "$WORK/dl" "$OUT"
for s in "$@"; do run_stage "$s"; done
log "done: $*"
