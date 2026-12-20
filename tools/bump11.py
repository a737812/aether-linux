import os
os.chdir('/sandbox/workspace/aether')
files = ['.github/workflows/android.yml','.github/workflows/arm64.yml','.github/workflows/build.yml',
 'android/app/src/main/AndroidManifest.xml','android/app/src/main/assets/www/js/app-misc.js',
 'android/app/src/main/assets/www/js/app-terminal.js','android/app/src/main/assets/www/js/core.js',
 'rootfs/etc/os-release','rootfs/etc/aether/version','rootfs/etc/motd','scripts/mkiso.sh','scripts/mkrootfs.sh',
 'scripts/build-arm64.sh','scripts/smoke-test.sh','system/aet/aet.c','system/aurora/aurora-settings.c','system/init/aetherd.c']
for f in files:
    s=open(f).read(); o=s
    s=s.replace('1.0.0','1.1.0').replace('Horizon','Ion').replace('horizon','ion')
    if 'AndroidManifest' in f:
        s=s.replace('android:versionCode="10"','android:versionCode="11"')
    if 'android.yml' in f:
        s=s.replace("VERSION_CODE: '10'","VERSION_CODE: '11'")
    if s!=o:
        open(f,'w').write(s); print('updated',f)

p='.github/workflows/build.yml'; s=open(p).read()
i=s.index('--notes "Aether Linux 1.1.0'); j=s.index('\n',i)
notes = ('--notes "Aether Linux 1.1.0 \\"Ion\\" — phone input & lock screen release. '
 'New: (1) On-screen keyboard (soft keyboard) for Phone edition: tap the keyboard icon in the status bar to open a QWERTY / symbol keyboard '
 '(Shift, Delete, ?123/ABC, Space, Enter, Hide) that types directly into the focused app (browser address bar, terminal, settings, ...). '
 '(2) Lock screen: big clock, date, padlock and Tap-to-unlock; enable in Settings > Navigation > Lock screen on boot '
 '(stored as lock=1 in /etc/aether/desktop.conf). '
 'Also in 1.1: 1.0 launcher folders + browser bookmarks, Root Manager, module system, Aether Browser, per-app sandbox UIDs, permission dialogs, '
 'Package Installer, Bootloader lock, GUI toolkit, Control Center, Settings, Store, Phone edition, /system read-only, aarch64 + Android builds."')
s = s[:i] + notes + s[j:]
open(p,'w').write(s)

p='README.md'; s=open(p).read()
s=s.replace('aether-linux-1.0.0-x86_64.iso','aether-linux-1.1.0-x86_64.iso')
s=s.replace('版本：**1.0.0 "Horizon"**','版本：**1.1.0 "Ion"**')
anchor='| 应用商店 | Store 识别 `org.aether.*` 安装名'
row = ('| 屏幕键盘（手机版） | 状态栏键盘图标开关屏幕键盘：QWERTY / `?123` 符号层、Shift、Delete、Space、Enter、Hide，按键直接发送给当前前台应用（浏览器地址栏、终端、设置等） | 1.1.0 |\n'
       '| 锁屏 | 大时钟 + 日期 + 锁图标，点一下或按 Enter 解锁；设置 → Navigation → **Lock screen on boot** 开关（`lock=1` 写入 `desktop.conf`） | 1.1.0 |\n')
assert anchor in s
s=s.replace(anchor,row+anchor,1)
open(p,'w').write(s)

p='docs/ROADMAP.md'; s=open(p).read()
sec = '''## 1.1.0 "Ion"（当前）— 手机输入与锁屏

- [x] 手机版屏幕键盘（OSK）：状态栏键盘按钮开关，QWERTY / 符号两层，Shift / Delete / Space / Enter / Hide，键入发送到前台窗口；返回键先收键盘
- [x] 锁屏：大时钟 + 日期 + 锁图标 + 点击/Enter 解锁；设置 → Navigation → Lock screen on boot（`desktop.conf` 的 `lock=1`）
- [x] 对照 Android / 主流发行版盘点缺口并补上输入与锁屏两项（见 `docs/GAPS.md`）

'''
anchor='## 1.x 规划（未完成，按优先级）'
assert anchor in s
s=s.replace(anchor, sec+anchor,1)
s=s.replace('## 1.0.0 "Horizon"（当前）— 正式版','## 1.0.0 "Horizon" — 正式版')
open(p,'w').write(s)

p='scripts/ui-test.sh'; s=open(p).read()
old='echo "[ui-test] desktop 1024x768 launcher with a folder tile"'
new='''echo "[ui-test] phone 480x854 lock screen + on-screen keyboard"
run_desktop phone-lock AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 AURORA_DEMO_LOCK=1 AURORA_DEMO_APP=/nonexistent
run_desktop phone-osk AURORA_W=480 AURORA_H=854 AURORA_MOBILE=1 AURORA_DEMO_OSK=1 AURORA_DEMO_APP=/nonexistent

''' + old
assert old in s
s=s.replace(old,new,1)
open(p,'w').write(s)
print('done')
