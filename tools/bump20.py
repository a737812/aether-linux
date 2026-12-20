import os
os.chdir('/sandbox/workspace/aether')
files = ['.github/workflows/android.yml','.github/workflows/arm64.yml','.github/workflows/build.yml',
 'android/app/src/main/AndroidManifest.xml','android/app/src/main/assets/www/js/app-misc.js',
 'android/app/src/main/assets/www/js/app-terminal.js','android/app/src/main/assets/www/js/core.js',
 'rootfs/etc/os-release','rootfs/etc/aether/version','rootfs/etc/motd','scripts/mkiso.sh','scripts/mkrootfs.sh',
 'scripts/build-arm64.sh','scripts/smoke-test.sh','system/aet/aet.c','system/aurora/aurora-settings.c',
 'system/init/aetherd.c','system/aurora/aurora-login.c']
for f in files:
    s=open(f).read(); o=s
    s=s.replace('1.1.0','2.0.0').replace('Ion','Zenith')
    if f.endswith('.c') or f.endswith('.sh'):
        s=s.replace('1.1.0','2.0.0').replace('Ion','Zenith')
    if 'AndroidManifest' in f:
        s=s.replace('android:versionCode="11"','android:versionCode="12"')
    if 'android.yml' in f:
        s=s.replace("VERSION_CODE: '11'","VERSION_CODE: '12'")
    if s!=o:
        open(f,'w').write(s); print('updated',f)

p='.github/workflows/build.yml'; s=open(p).read()
i=s.index('--notes "Aether Linux 2.0.0'); j=s.index('\n',i)
notes = ('--notes "Aether Linux 2.0.0 \\"Zenith\\" — the big parity release (everything left on the 1.x roadmap). '
 'New in 2.0: '
 '(1) DRM/KMS display backend: aurora-desktop modesets /dev/dri/card0 directly via dumb buffers (GETRESOURCES/GETCONNECTOR/CREATE_DUMB/ADDFB/SETCRTC/DIRTYFB, no libdrm); fbdev stays as fallback (AURORA_FBDEV=1 forces it). '
 '(2) Whole-root overlay persistence: aetherd mounts overlayfs over /etc /usr /opt /root /home /var with lower=/data/ovl/lower, upper=/data/ovl/upper (all changes persist, /system stays read-only); automatic rollback to directory binds if overlayfs is unavailable. '
 '(3) Multi-user login: preinstalled aurora-login (users.conf name:uid:fullname, aether/hacker/guest), per-user HOME + setuid, auto sign-in countdown (aether.login=0 disables). '
 '(4) Repository signatures: aet sign <file> (HMAC-SHA256 with /etc/aether/repo.key) and aet update verifies index.sig, refusing mismatched indexes (per-package sha256 still enforced). '
 '(5) Recording: F11 toggles screen recording to ~/Videos/aether-rec-<ts>/ (PPM frames, 4 fps). '
 '(6) Settings: Volume control (0-15, stored in desktop.conf) and a new Network page (interface, link state, default gateway, Renew DHCP). '
 '(7) Launcher folders: Rename with the on-screen/hardware keyboard, long-press an app inside a folder to remove it. '
 '(8) Aether Browser: body CSS background colour, <form>/<input> fields (click a field to edit, Enter submits GET), submit buttons, curl cookie-jar path when curl is present. '
 '(9) Logs app (aurora-logs): browse /var/log and read tails of aether.log / modules.log / aurora-desktop.log. '
 'Carried over: phone OSK + lock screen, folders, bookmarks, Root Manager, module system, Aether Browser, sandbox UIDs, permissions, '
 'Package Installer, Bootloader lock, Control Center, Store, Phone edition, /system read-only, aarch64 + Android builds. '
 'Not claimed: JS engine, real CJK glyphs, asymmetric ed25519 (HMAC-SHA256 used instead), hardware audio output, running real .axp inside the Android app, JIT/Java/WASM, SELinux."')
s = s[:i] + notes + s[j:]
open(p,'w').write(s)
print('notes ok')
