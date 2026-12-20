import os
os.chdir('/sandbox/workspace/aether')
files = ['.github/workflows/android.yml','.github/workflows/arm64.yml','.github/workflows/build.yml',
 'android/app/src/main/AndroidManifest.xml','android/app/src/main/assets/www/js/app-misc.js',
 'android/app/src/main/assets/www/js/app-terminal.js','android/app/src/main/assets/www/js/core.js',
 'rootfs/etc/os-release','rootfs/etc/aether/version','rootfs/etc/motd','scripts/mkiso.sh','scripts/mkrootfs.sh',
 'scripts/build-arm64.sh','scripts/smoke-test.sh','system/aet/aet.c','system/aurora/aurora-settings.c']
for f in files:
    s=open(f).read(); o=s
    s=s.replace('0.8.0','0.9.0').replace('Forge','Gale').replace('forge','gale').replace('Boreal','Gale')
    if 'AndroidManifest' in f:
        s=s.replace('android:versionCode="3"','android:versionCode="9"')
    if 'android.yml' in f:
        s=s.replace("VERSION_CODE: '8'","VERSION_CODE: '9'")
    if s!=o:
        open(f,'w').write(s); print('updated',f)

p='.github/workflows/build.yml'; s=open(p).read()
i=s.index('--notes "Aether Linux 0.9.0'); j=s.index('\n',i)
notes = ('--notes "Aether Linux 0.9.0 \\"Gale\\" — root & browser release. New: Root Manager app '
 '(preinstalled): per-app root grant/revoke (/var/lib/aet/permissions.db, granted apps keep root UID with AETHER_ROOTED=1), '
 'module manager (/data/aether_modules/<id>/: module.prop, post-fs-data.sh, service.sh, disabled flag, one-click Install sample module), '
 'and power actions Soft reboot / Reboot / Power off (aetherd soft-reboot reloads desktop + shell runlevel without reboot). '
 'Aether Browser: self-developed browser for Aurora Desktop (address bar with URL / search, back / forward / reload, '
 'wget/curl fetch with CA fallback, built-in HTML parser: headings, paragraphs, lists, links clickable, img alt, entities; '
 'skips script/style; scroll with keys or scrollbar; no CSS layout or JS — v1 engine). '
 'Carried over: per-app sandbox UIDs, permission system, Package Installer, Bootloader lock, GUI toolkit, Control Center, '
 'Settings, Store, Phone edition, /system read-only, aarch64 + Android builds."')
s = s[:i] + notes + s[j:]
open(p,'w').write(s)

p='scripts/mkrootfs.sh'; s=open(p).read()
s=s.replace("         aurora-installer aurora-bl; do","         aurora-installer aurora-bl aurora-root aurora-browser; do")
anchor='echo "Aether Linux 0.9.0" > "$ROOTFS/system/VERSION"'
add='''cat > "$ROOTFS/usr/share/applications/aurora-root.desktop" <<'DEOF'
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
''' + anchor
assert anchor in s and 'aurora-root.desktop' not in s
s=s.replace(anchor, add)
open(p,'w').write(s)
print('done')
