import os
os.chdir('/sandbox/workspace/aether')
files = ['.github/workflows/android.yml','.github/workflows/arm64.yml','.github/workflows/build.yml',
 'android/app/src/main/AndroidManifest.xml','android/app/src/main/assets/www/js/app-misc.js',
 'android/app/src/main/assets/www/js/app-terminal.js','android/app/src/main/assets/www/js/core.js',
 'rootfs/etc/os-release','rootfs/etc/aether/version','rootfs/etc/motd','scripts/mkiso.sh','scripts/mkrootfs.sh',
 'scripts/build-arm64.sh','scripts/smoke-test.sh','system/aet/aet.c','system/aurora/aurora-settings.c']
for f in files:
    s=open(f).read(); o=s
    s=s.replace('0.9.0','1.0.0').replace('Gale','Horizon').replace('gale','horizon')
    if 'AndroidManifest' in f:
        s=s.replace('android:versionCode="9"','android:versionCode="10"')
    if 'android.yml' in f:
        s=s.replace("VERSION_CODE: '9'","VERSION_CODE: '10'")
    if s!=o:
        open(f,'w').write(s); print('updated',f)

p='.github/workflows/build.yml'; s=open(p).read()
i=s.index('--notes "Aether Linux 1.0.0'); j=s.index('\n',i)
notes = ('--notes "Aether Linux 1.0.0 \\"Horizon\\" — 1.0 milestone release. New: '
 '(1) Launcher folders: drag an app tile onto another app (or an existing folder) to group them, folder tile shows 2x2 mini icons, '
 'tap/long-press opens the folder view, tap an app inside to launch, Ungroup dissolves it, layout persisted in /var/lib/aet/folders.db. '
 '(2) Aether Browser start page + bookmarks: press b to bookmark the current page (/var/lib/aet/browser_bookmarks.db, up to 24), '
 'h returns home, bookmarks listed as clickable links. '
 'Also in 1.0: Root Manager (per-app root grant/revoke, module manager, soft reboot / reboot / power off), module system /data/aether_modules, '
 'Aether Browser (self-developed text/structural HTML engine: address bar + search, back/forward/reload, wget/curl fetch with CA fallback, '
 'headings/paragraphs/lists/links/img alt/entities, skips script/style, scrolling). '
 'Carried over: per-app sandbox UIDs, permission dialogs, hidden Package Installer + Open with, Bootloader lock, GUI toolkit, '
 'Control Center, Settings, Store, Phone edition, /system read-only, aarch64 + Android builds."')
s = s[:i] + notes + s[j:]
open(p,'w').write(s)

p='README.md'; s=open(p).read()
s=s.replace('aether-linux-0.9.0-x86_64.iso','aether-linux-1.0.0-x86_64.iso')
s=s.replace('版本：**0.9.0 "Gale"**','版本：**1.0.0 "Horizon"**')
anchor='| 应用商店 | Store 识别 `org.aether.*` 安装名'
row = ('| 桌面文件夹 | 启动器里拖动一个应用磁贴到另一个应用上（或已有文件夹上）→ 合并为文件夹；文件夹磁贴显示 2×2 迷你图标，点击/长按打开文件夹面板（点应用直接启动，**Ungroup** 解散），布局存 `/var/lib/aet/folders.db`，最多 8 个文件夹 | 1.0.0 |\n'
       '| 浏览器书签 | Aether Browser 起始页：`b` 收藏当前页（`/var/lib/aet/browser_bookmarks.db`，最多 24 条）、`h` 回起始页，书签以可点击链接列出 | 1.0.0 |\n')
assert anchor in s
s=s.replace(anchor,row+anchor,1)
open(p,'w').write(s)

p='docs/ROADMAP.md'; s=open(p).read()
s=s.replace('## 0.10 规划（未完成，按优先级）','## 1.x 规划（未完成，按优先级）')
sec = '''## 1.0.0 "Horizon"（当前）— 正式版

- [x] 桌面文件夹：启动器内拖动应用磁贴合并 / 拖入已有文件夹，文件夹磁贴 2×2 迷你图标，点击或长按打开文件夹面板，面板内点应用启动、Ungroup 解散，持久化 `/var/lib/aet/folders.db`（最多 8 个）
- [x] 浏览器起始页与书签：`b` 收藏当前页（`/var/lib/aet/browser_bookmarks.db`，最多 24 条），`h` 回起始页，书签可点击
- [x] 版本号进入 1.0 系列（0.9 → 1.0）
- [ ] 应用文件夹：自定义文件夹名、文件夹内长按移除单个应用（当前只能整体 Ungroup）

'''
anchor='## 1.x 规划（未完成，按优先级）'
assert anchor in s
s=s.replace(anchor, sec+anchor,1)
s=s.replace('## 0.9.0 "Gale"（当前）— Root 与浏览器','## 0.9.0 "Gale" — Root 与浏览器')
open(p,'w').write(s)

p='scripts/ui-test.sh'; s=open(p).read()
old='mkdir -p "$OUT/screens"\ncp "$T/shots/phone-store.png" "$OUT/screens/store-phone.png" 2>/dev/null || true'
new='''echo "[ui-test] desktop 1024x768 launcher with a folder tile"
printf 'f 0 Work\\nm 0 Terminal\\nm 0 Calculator\\n' > "$T/folders.db"
run_desktop desktop-folders AURORA_W=1024 AURORA_H=768 AURORA_DEMO_LAUNCHER=1 AURORA_DEMO_APP=/nonexistent AETHER_FOLDERS="$T/folders.db"

''' + old
assert old in s
s=s.replace(old,new,1)
open(p,'w').write(s)
print('done')
