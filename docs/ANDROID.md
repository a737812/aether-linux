# Aether Linux for Android

Handheld companion app for **Aether Linux** (`github.com/a737812/aether-linux`): a single-activity
WebView app that speaks the same package repositories as the desktop distribution and ships the
Aurora look and feel (deep space blue `#0b1026`, panel `#0e1533`, window `#1a2348`, cyan `#7df9ff`,
blue `#5b8cff`, purple `#b66bff`, text `#e8ecff`, muted `#8b96c8`, monospace dot-matrix style).

* Package: `com.aether.linux` · app label **Aether**
* Version: `0.3.0` "Aurora" · versionCode `3`
* minSdk **21** (Android 5.0) · targetSdk **34** (Android 14)
* Pure Java, **no AndroidX, no Gradle plugin, no third-party libraries** – only `android.jar`
* UI language: English only; fonts: `ui-monospace, SFMono-Regular, Menlo, …`
* All network / file work happens in Java; the web layer is plain HTML/CSS/JS shipped in assets
  (no CDN, no ES modules, no build step for the front end).

---

## 1. Directory layout

This folder mirrors the root of the `aether-linux` repository, so it can be copied in as-is:

```
.
├── README.md                              ← this file
├── .github/
│   └── workflows/
│       └── android.yml                    ← GitHub Actions: aapt2 → javac → d8 → zipalign → apksigner
├── android/
│   └── app/
│       └── src/
│           └── main/
│               ├── AndroidManifest.xml    ← package com.aether.linux, exported launcher activity, INTERNET
│               ├── java/
│               │   └── com/aether/linux/
│               │       └── MainActivity.java   ← the only Java file (WebView + JS bridge)
│               ├── res/
│               │   ├── values/strings.xml      ← app_name = Aether
│               │   ├── values/colors.xml       ← Aurora palette
│               │   ├── values/styles.xml       ← AetherTheme (Theme.Material.NoActionBar, fullscreen)
│               │   ├── values-v27/styles.xml   ← same theme + windowLayoutInDisplayCutoutMode=shortEdges
│               │   ├── drawable/ic_launcher_background.xml  ← adaptive icon background (vector)
│               │   ├── drawable/ic_launcher_foreground.xml  ← adaptive icon foreground (A glyph + orbit)
│               │   ├── mipmap-anydpi-v26/ic_launcher.xml    ← <adaptive-icon> for API 26+
│               │   └── mipmap-anydpi/ic_launcher.xml        ← plain <vector> icon for API 21-25
│               └── assets/www/
│                   ├── index.html          ← single page shell (loads css/js below)
│                   ├── css/base.css        ← design tokens, buttons, cards, toasts, modal, splash
│                   ├── css/phone.css       ← portrait shell: status bar, launcher, nav, gestures, recents
│                   ├── css/desktop.css     ← landscape shell: desktop icons, windows, taskbar, start menu
│                   ├── css/apps.css        ← repo cards, terminal, files, settings, about, calc, notes
│                   ├── js/core.js          ← DOM helpers, store, toasts, modal, SVG icons, bridge wrapper, crypto
│                   ├── js/net.js           ← sources, offline list, index parser, install/verify engine
│                   ├── js/app-repo.js      ← Repository app (Official/Community tabs, warning, install)
│                   ├── js/app-terminal.js  ← simulated Aurora shell
│                   ├── js/app-misc.js      ← Files, Settings, About, Calculator, Notes
│                   ├── js/phone.js         ← phone shell
│                   ├── js/desktop.js       ← desktop shell
│                   └── js/main.js          ← boot, splash, mode switch, hardware back, orientation
└── checks/                                 ← optional local verification helpers (not needed for the build)
    ├── engine.test.js                      ← node VM smoke test of the repo engine (30 assertions)
    └── java_stub_check.sh                  ← type-checks MainActivity.java against Android API stubs
```

Only `android/**` and `.github/workflows/android.yml` are required by the CI workflow.

---

## 2. How the network layer works (important design decision)

A page loaded from `file:///android_asset/www/index.html` has an **opaque origin**. In a WebView that
means:

* `fetch('https://…')` → blocked by CORS (no `Access-Control-Allow-Origin` for `null`).
* even if a fetch succeeded, a WebView cannot write a blob / ArrayBuffer into the app's private
  `files/` directory without a Java round-trip.

So **all network and file IO is done in Java** and exposed through `addJavascriptInterface(...)` as
`window.Aether`:

| JS side (`AT.bridge.*`)                       | Java method (`@JavascriptInterface`)                                                | Notes |
|-----------------------------------------------|------------------------------------------------------------------------------------|-------|
| `AT.bridge.info()`                            | `String deviceInfo()`                                                              | sync; model, Android release, SDK int, app version, screen px/dp, density, `filesPath`, `pkgsPath` |
| `AT.bridge.listPackages()`                    | `String listPackages()`                                                            | sync; JSON array of `{name,size,mtime,path}` from `files/pkgs` |
| `AT.bridge.deletePackage(name)`               | `String deletePackage(name)`                                                       | sync; whitelisted file names only |
| `AT.bridge.savePackage(name, base64)`         | `String savePackage(name, base64)`                                                 | sync; writes `files/pkgs/<name>` atomically, returns sha256 (used by the browser fallback path) |
| `AT.bridge.setOrientation(mode)`              | `void setOrientation(mode)`                                                        | sync; `phone`→`SCREEN_ORIENTATION_PORTRAIT`, `desktop`→`SCREEN_ORIENTATION_SENSOR_LANDSCAPE`, anything else → `UNSPECIFIED` |
| `AT.bridge.fetchText(url, sec)` *(async)*     | `void fetchText(url, timeoutSec, callbackId)`                                      | runs on a 3-thread pool, answers via `window.__aetherNativeCb(id, json)` |
| `AT.bridge.downloadToFile(url, name, sec)` *(async)* | `void downloadToFile(url, name, timeoutSec, callbackId)`                     | streams to `files/pkgs/<name>.part`, computes SHA-256 while streaming, renames on success (max 64 MB) |
| `AT.bridge.readBase64(name)` *(async)*        | `void readBase64(name, callbackId)`                                                | used to re-hash the stored file with WebCrypto |
| —                                             | `String httpFetchText(url, timeoutSec)`                                            | blocking fallback (kept for completeness, **not** used by the UI because it freezes the JS thread) |

**Async vs. sync.** `fetchText`, `downloadToFile` and `readBase64` are asynchronous: the Java method
returns immediately, the work happens on `ExecutorService`, and the result is pushed back with
`webView.evaluateJavascript("window.__aetherNativeCb('cbN', '…json…')")` on the UI thread. `core.js`
keeps a promise map keyed by callback id (`AT.bridge.*`), with its own JS-side timeout guard. The
small metadata calls (`deviceInfo`, `listPackages`, `deletePackage`, `setOrientation`) stay
synchronous because they return in microseconds.

**Why not fetch() in the page?** GitHub raw does send `Access-Control-Allow-Origin: *`, but the
Android WebView blocks the cross-origin request from a `file://` page and Gitee raw does not send CORS
headers at all, so the page would only ever see network errors. `AT.net.fetchText` still keeps a
`fetch()` implementation as a **browser-only fallback** (useful when opening `index.html` on a
desktop browser during development, where `window.Aether` does not exist).

**Orientation.** `AT.bridge.setOrientation(...)` is called on boot, on every mode switch (splash,
settings, status-bar button, taskbar button, terminal `mode` command) and on `visibilitychange`.
`MainActivity` also stores the last mode in `SharedPreferences("aether")` so a cold start already
requests the right orientation.

---

## 3. Package repository (the main feature)

### Sources

| Tab        | index.txt (GitHub raw first)                                                      | Gitee mirror                                                        | download base |
|------------|-----------------------------------------------------------------------------------|---------------------------------------------------------------------|---------------|
| Official   | `https://raw.githubusercontent.com/a737812/aether-linux-repo/main/index.txt`       | `https://gitee.com/geeksy/aether-linux-repo/raw/master/index.txt`   | `…/aether-linux-repo/main` (or `/raw/master`) |
| Community  | `https://raw.githubusercontent.com/a737812/aether-linux-community/dist/index.txt`  | `https://gitee.com/geeksy/aether-linux-community/raw/master/index.txt` | `…/aether-linux-community/dist` (or `/raw/master`) |

Resolution order per source: GitHub raw (6 s timeout) → Gitee mirror (6 s timeout) → **embedded
offline list** (the real current index content is bundled in `js/net.js`). When the offline list is
used the UI shows an amber `Offline list` chip next to the tab; package downloads then still try the
GitHub base URL, so an install offline fails with a readable error instead of silently doing nothing.

The package URL is always `base + '/' + filename` (column 5 of the index).

### index.txt format

```
name|kind|version|description|filename|sha256
```

Blank lines, `#` comments and stray markdown fences are ignored; rows with fewer than 5 columns are
skipped; the last column is optional (install then reports *checksum skipped*). `kind` is kept
verbatim, so both the brief's `asp`/`axp` values and the values currently published
(`application`, `software`) render correctly. Current real content:

```
hello|application|1.0.0|Hello from Aether bytecode (bytecode app)|hello.axp|089ab69b…
fib|application|1.0.0|Fibonacci numbers via AetherRT bytecode|fib.axp|71cf62f1…
native-hello|application|1.0.0|Native ELF application with AGP window|native-hello.axp|d03f6c9a…
aether-welcome|software|1.0.0|Aether Linux welcome command-line tool|aether-welcome.asp|4a5dec06…
geek-clock|application|1.0.0|Seconds-since-open ticker (community bytecode app)|geek-clock.axp|610a8610…   (community)
geek-paint|application|1.0.0|Draw on an Aurora window with the mouse (community bytecode app)|geek-paint.axp|20c9eae7…   (community)
```

### One-tap install

`Install` → `AT.repo.install(sourceId, pkg, onProgress)`:

1. **download** — `downloadToFile(url, filename)` → Java streams into `files/pkgs/<file>.part`, hashes
   while streaming, renames to `files/pkgs/<file>`, returns `{size, sha256}`. Progress bar: 10 %.
2. **verify** — preferred path is **WebCrypto**: `readBase64(filename)` → `atob` → `Uint8Array` →
   `crypto.subtle.digest('SHA-256')` → compare with the index checksum (62 %). If `crypto.subtle` is
   unavailable or the file is larger than 16 MB, the SHA-256 computed by Java is compared instead and
   the row says `sha256 verified (native)`. With no checksum in the index the row says
   `checksum skipped`.
3. **save / mark Installed** — a record `{name, filename, version, kind, source, sha256, size, url,
   verified, verifiedBy, installedAt}` is written to `localStorage` (`aether.installed`), 88 % → 100 %.
4. on **mismatch** the file is deleted from app storage and the row shows `SHA-256 mismatch
   (expected 089ab69b…, got …)`; nothing is recorded as installed.
5. `Uninstall` → `deletePackage(filename)` + registry update. The row flips back to `Install`.

`AT.repo.reconcile()` runs on boot and drops registry entries whose file no longer exists in
`files/pkgs`, so `localStorage` and the real disk contents cannot drift apart.

### Community warning

* Switching to the **Community** tab shows a permanent orange/red banner:
  **“Community packages may contain malware. Please review carefully before installing.”**
* The first time (until acknowledged) a modal asks for confirmation with a *Don't show this again*
  checkbox stored in `localStorage` (`aether.community.ack`). Cancel keeps you on the Official tab;
  Settings → *Community warning* can re-enable the modal.

---

## 4. UI

### Launch screen (first start, or Settings → Launch screen)

CSS-drawn Aether mark (two counter-rotating orbit rings + the A glyph), wordmark, and two large
buttons **Phone** / **Desktop**. The choice is stored in `localStorage` (`aether.mode`) and applied
through `setRequestedOrientation`. It can be changed at any time from Settings, the phone status-bar
button, the desktop taskbar button, or the terminal command `mode desktop|phone`.

### Phone shell (portrait)

* Top status bar: `AETHER / AURORA` wordmark, live clock, **Desktop** switch button.
* Launcher: hero block, big clock + date, live chips (Official `n` · github/gitee/offline list,
  Community `n` · origin, Installed `n`), app grid (`auto-fill minmax(90px,1fr)`; responsive from
  ~320 px up, no horizontal scrolling).
* App screens: shared app bar with back button + title, scrollable body.
* Bottom navigation, default **Both**:
  * 3-button bar — ◁ Back / ○ Home / □ Recents (each ≥ 44 px, 46–60 px tall).
  * Full-screen gestures — swipe in from the left/right edge (22 px strip) = Back; swipe up from the
    bottom strip = Home; swipe up and **pause**, swipe up **faster/longer**, or start in the **middle**
    40 % of the bottom edge = Recents. A pill indicator and a `◁ Back` / `○ Home` / `□ Recents` hint
    give live feedback; edge flash bars show the back gesture.
  * Settings → Navigation switches between `Gestures`, `3-Button`, `Both`.
* Recents: overlay with cards per recent app, close buttons and *Clear all*.
* Hardware back key: `window.aetherBack()` pops the web screen stack / closes recents / closes the start
  menu; when the stack is empty Java calls `finish()` as usual.

### Desktop shell (landscape)

* Aurora dot-grid desktop with icons on the left, watermark bottom-right.
* Taskbar: `Aether` start button, one task item per window (click = focus / minimize toggle), clock +
  date, and a phone-switch button.
* Start menu: app grid, version footer, dismiss on outside tap / `Esc`.
* Windows: drag by the title bar (mouse **and** touch), minimize (animates to the taskbar, task item
  stays), maximize/restore, close; focus raises z-order and highlights the border and task item.
  Window content is the same `render(host, ctx)` used by the phone shell.

### Built-in apps

| App | What it does |
|-----|--------------|
| **Repository** | Official / Community tabs, source chips, refresh (force reload), install / uninstall with staged progress and checksum result |
| **Terminal** | Simulated Aurora shell: `help`, `aether`, `neofetch`, `ls`, `pwd`, `cat <file>`, `echo`, `date`, `whoami`, `uname`, `pkgs`, `install <name>` (drives the real repo engine), `open <app>`, `mode [phone|desktop]`, `clear`, `history`; up/down history, ANSI-free coloured lines |
| **Files** | `files/pkgs` contents via the bridge (size, version, kind, source, verification) with details modal, delete, plus the virtual `/home/aether` files (`welcome.txt`, `aether-release`, `notes.txt`) |
| **Settings** | Shell mode cards, navigation style, both repository URLs + status + reload, community-warning reset, About entry, "show launch screen", reset app data (deletes packages + `localStorage`) |
| **About** | Version 0.3.0 "Aurora", build 3, package, shell mode, bridge/WebCrypto status, device model, Android release + API, screen size, density, storage path, repository URLs, palette credits |
| **Calculator** | Four-function calculator with keyboard layout (no `eval`) |
| **Notes** | Local notes (create / edit / autosave / delete), also exposed as `/home/aether/notes.txt` in Files & Terminal |

All UI text is English, all icons are inline SVG (no icon fonts, no network).

---

## 5. Building

### CI (automatic)

`.github/workflows/android.yml`

* Runs on `ubuntu-latest`; triggers on push to `main` touching `android/**` or the workflow file,
  on `v*` tag pushes, and manually (`workflow_dispatch`).
* Uses the preinstalled Android SDK (`$ANDROID_HOME`, usually `/usr/local/lib/android/sdk`); if
  `platforms;android-34`, `build-tools;34.0.0` or the tools are missing it runs
  `yes | sdkmanager --licenses` and installs them, then falls back to the newest installed
  build-tools if 34.0.0 still is unavailable.
* JDK 17 via `actions/setup-java@v4`.
* Build steps (no Gradle at all):
  1. `aapt2 compile --dir …/res -o build/res.zip` (skipped automatically when `res/` does not exist)
  2. `aapt2 link -o build/app-unsigned.apk -I $ANDROID_JAR --manifest … -A …/assets --java build/gen --min-sdk-version 21 --target-sdk-version 34 --version-code 3 --version-name 0.3.0 --auto-add-overlay build/res.zip`
  3. `javac -encoding UTF-8 -source 8 -target 8 -bootclasspath $ANDROID_JAR -d build/classes @build/sources.txt`
  4. `d8 --lib $ANDROID_JAR --min-api 21 --output build/dex <classes>`
  5. `python3` + `zipfile` adds `classes.dex` to the APK
  6. `zipalign -f 4`
  7. `keytool` generates a throwaway keystore + `apksigner sign` (v1+v2), `apksigner verify`
* Artifact: `out/aether-android-0.3.0.apk` uploaded with `actions/upload-artifact@v4`
  (name `aether-android-0.3.0`, 30 days).
* On `v*` tag pushes the APK is attached to the GitHub Release with `gh release upload … --clobber`
  (or `gh release create` when the release does not exist yet), using `permissions: contents: write`
  and `secrets.GITHUB_TOKEN`.

### Local build (same steps, no Gradle)

```bash
export ANDROID_HOME=/path/to/android-sdk           # needs platforms;android-34 + build-tools;34.0.0
BT=$ANDROID_HOME/build-tools/34.0.0
JAR=$ANDROID_HOME/platforms/android-34/android.jar
SRC=android/app/src/main

mkdir -p build/gen build/classes build/dex out
$BT/aapt2 compile --dir $SRC/res -o build/res.zip
$BT/aapt2 link -o build/app-unsigned.apk -I $JAR --manifest $SRC/AndroidManifest.xml \
  -A $SRC/assets --java build/gen --min-sdk-version 21 --target-sdk-version 34 \
  --version-code 3 --version-name 0.3.0 --auto-add-overlay build/res.zip
find build/gen $SRC/java -name '*.java' > build/sources.txt
javac -encoding UTF-8 -source 8 -target 8 -nowarn -bootclasspath $JAR -d build/classes @build/sources.txt
find build/classes -name '*.class' > build/classes.txt
$BT/d8 --lib $JAR --min-api 21 --output build/dex $(cat build/classes.txt)
python3 -c "import zipfile;z=zipfile.ZipFile('build/app-unsigned.apk','a',zipfile.ZIP_DEFLATED);z.write('build/dex/classes.dex','classes.dex');z.close()"
$BT/zipalign -f 4 build/app-unsigned.apk build/app-aligned.apk
keytool -genkeypair -keystore build/ci.keystore -storepass android -keypass android -alias aether-ci \
  -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Aether CI,OU=CI,O=Aether Linux,L=CI,ST=CI,C=US"
$BT/apksigner sign --ks build/ci.keystore --ks-key-alias aether-ci --ks-pass pass:android \
  --key-pass pass:android --out out/aether-android-0.3.0.apk build/app-aligned.apk
$BT/apksigner verify --verbose out/aether-android-0.3.0.apk
```

Or simply build in CI and download the artifact.

---

## 6. Local verification (what was run, what you can re-run)

```bash
# 1) JS syntax (every file under assets/www/js)
for f in android/app/src/main/assets/www/js/*.js; do node --check "$f"; done

# 2) XML well-formedness (manifest + all resources)
python3 - <<'PY'
import glob, xml.etree.ElementTree as ET
for f in glob.glob('android/app/src/main/**/*.xml', recursive=True): ET.parse(f); print('ok', f)
PY

# 3) Workflow YAML
python3 -c "import yaml;d=yaml.safe_load(open('.github/workflows/android.yml'));print(list(d['jobs']['build']['steps'][i]['name'] for i in range(6)))"

# 4) Repo engine behaviour (parse, mirror fallback, offline fallback, install/verify/uninstall)
node checks/engine.test.js          # 30 assertions, all PASS

# 5) MainActivity.java type-check without the Android SDK (stub classes)
bash checks/java_stub_check.sh      # compiles clean, no warnings
```

Additional static checks done during development: every `href`/`src` in `index.html` resolves, every
`[data-role="…"]` selector used in JS exists in the markup, `AT.appOrder` app ids all have a renderer,
every `AT.icon('name')` exists in the icon table, and the `assets/www/js/*.js` sources are ES5-only
(`var`, no arrow functions / template literals / `const`) with `Element.closest` and
`String.padStart` polyfills for old System WebViews.

---

## 7. Known limitations and things to check before shipping

1. **Signing key** – the workflow generates a throwaway keystore with the public dummy passwords
   `android`/`android` and only signs the CI artifact. Replace it with a real keystore stored in
   repository secrets before distributing; every CI run otherwise produces a differently-signed APK
   (users cannot upgrade in place).
2. **The app does not execute packages** – installation downloads, verifies and stores `.axp`/`.asp`
   files in the app's private `files/pkgs`; there is no Aether runtime (`aether`/`aetherrt`) on
   Android, so nothing is launched from the repo. Installing is the full flow: download → sha256 →
   save → Installed.
3. **Checksum trust** – the checksum comes from the same index as the file. WebCrypto verification
   proves integrity, not authenticity. GitHub raw is preferred over Gitee for that reason; HTTPS is
   enforced (`usesCleartextTraffic="false"`, no `http://` requests are made).
4. **WebCrypto on `file://`** – `crypto.subtle` is expected to be available (file:// is a secure
   context in Chromium WebView), but if a device says otherwise the engine silently falls back to the
   SHA-256 computed by Java and labels the row `sha256 verified (native)`; with no `crypto.subtle`
   *and* no native digest the row says `checksum skipped` instead of claiming success.
5. **Gitee CORS** – Gitee raw does not send CORS headers; this only matters for the browser-preview
   fallback (`fetch`). On Android everything goes through `HttpURLConnection`, so the mirror works.
6. **State is not persisted across process death** – window layout, open apps and the current screen
   are session-only. `localStorage` keeps mode, navigation style, installed registry, notes and the
   community acknowledgement; `SharedPreferences` keeps the last orientation.
7. **Old System WebViews** – Android 5/6 devices with an outdated WebView may lack `crypto.subtle`,
   `Element.closest` (polyfilled) or pointer events (the drag code uses mouse + touch events instead
   of pointer events on purpose). `template` element usage requires Chrome 26+, fine on minSdk 21.
8. **Window resizing** – desktop windows can be dragged, minimized, maximized and closed, but not
   resized by an edge handle.
9. **Terminal** is a simulation: `install` really downloads/verifies through the repo engine, but
   `ls`/`cat`/`neofetch`/`uname` read virtual files and device info, not a Linux kernel.
10. **`index.txt` drift** – the embedded offline list is a snapshot of the real index at the time of
    writing. If upstream packages change, the offline list can be stale (installs against a stale
    checksum will fail verification, which is the intended behaviour). Update `AT.sources.*.offline`
    in `js/net.js` when the repositories change.
11. **Icon** – adaptive icon for API 26+ (`mipmap-anydpi-v26/ic_launcher.xml`) and a plain vector
    fallback for API 21-25 (`mipmap-anydpi/ic_launcher.xml`); no PNG densities, so some OEM
    launchers may upscale it slightly.
12. **Back key in desktop mode** – exits the app when the start menu is closed (nothing else is
    stack-based there); windows are not restored on next launch.
