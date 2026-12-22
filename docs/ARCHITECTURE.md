# Aether Linux 架构设计

版本 2.8.0 "Vega"

## 1. 总览

```
┌──────────────────────────────────────────────────────────────────────┐
│  用户层   Aurora 桌面：面板 / 启动器 / 窗口管理 / 合成器              │
│           ├── aurora-term  aurora-files  aurora-store  aurora-edit   │
│           └── 已安装的 .axp 应用（原生 ELF 或 .abc 字节码→aot）     │
├──────────────────────────────────────────────────────────────────────┤
│  应用运行时   AetherRT（类 ART）                                     │
│           abcc(源码→abc) · abcasm · avm(解释器 + x86_64 机器码 JIT) · aot(abc→C→.oat)   │
│           aetrt 运行时库（字符串/数组/IO/GUI 客户端）               │
│           AGP：Aurora Graphics Protocol（/run/aurora.sock）          │
├──────────────────────────────────────────────────────────────────────┤
│  包管理   aet：.asp 软件包 / .axp 安装包 / 依赖 / 仓库 / 数据库      │
├──────────────────────────────────────────────────────────────────────┤
│  系统  aetherd(PID1) · aetherctl · busybox · /etc/aether             │
├──────────────────────────────────────────────────────────────────────┤
│  内核   Linux 6.6 LTS x86_64（fbdev / DRM bochs / evdev / virtio）   │
└──────────────────────────────────────────────────────────────────────┘
```

## 2. 启动链

1. GRUB（BIOS + UEFI 混合 ISO）加载 `vmlinuz` 与 `initrd.cpio.gz`。
2. 内核启动，`rdinit=/sbin/aetherd`（initramfs 即根文件系统）。
3. **aetherd**（PID 1）：
   - 挂载 `/proc /sys /dev(devtmpfs) /dev/pts /run(tmpfs) /tmp(tmpfs)`
   - 设置主机名 `aether`
   - 通过 `/bin/mdev -s` 生成设备节点，并启动 `mdev` 热插拔循环
   - 读取 runlevel：内核命令行 `aether.runlevel=desktop|shell|emergency`，否则 `/etc/aether/runlevel`（默认 `desktop`）
   - `desktop`：启动 `/usr/bin/aurora-desktop`；`shell`：在 `/dev/tty1` 启动 `/bin/sh -l`
   - 监管 `/etc/aether/services.conf` 中声明的后台服务（`name:command`，退出后按需重启）
   - 监听 `/run/aetherd.sock`：`status / list / start <svc> / stop <svc> / reboot / poweroff / runlevel <x>`
   - 回收所有子进程，处理 SIGTERM/SIGINT
4. **aurora-desktop** 初始化 fbdev、evdev 与 `/run/aurora.sock`，输出 `AURORA_READY` 到控制台后进入事件循环。

## 3. 自研组件职责

| 组件 | 路径 | 职责 |
|---|---|---|
| aetherd | `/sbin/aetherd` | PID1：挂载、设备、服务监管、runlevel、控制 socket |
| aetherctl | `/usr/bin/aetherctl` | 与控制 socket 通信 |
| aet | `/usr/bin/aet` | `build / install / remove / list / info / search / repo` |
| aetrt | 静态/共享编译进各程序 | `.abc` 程序的运行时库，同时是 AGP 客户端 |
| avm | `/usr/bin/avm` | `avm run app.abc [args]`：解释器 + 内置 x86_64 机器码 JIT（`system/runtime/jit_x64.c`），失败回退解释器，`AETHER_JIT=0` 关闭 |
| aot | `/usr/bin/aot` | `aot app.abc -o app.oat`：abc→C→(tcc)→原生 ELF；`--emit-c` 只出 C |
| abcc | `/usr/bin/abcc` | Aether-C 子集 → `.abc` |
| abcasm | `/usr/bin/abcasm` | `.aba` 汇编 → `.abc` |
| aurora-desktop | `/usr/bin/aurora-desktop` | 合成器 + 窗口管理 + 面板 + 启动器 + 启动应用 |
| 内置应用 | `/usr/bin/aurora-*` | 终端/文件/商店/设置/编辑器/计算器/关于 |

## 4. 文件系统布局

```
/sbin/aetherd  /bin/busybox  /bin/sh -> busybox
/usr/bin/{aet,avm,aot,abcc,abcasm,aetherctl,aurora-*,tcc}
/usr/share/aether/rt/aetrt.c,aetrt.h      # AOT 所需运行时源码
/usr/share/aether/repo/                   # 离线包仓库（*.asp *.axp index.txt）
/usr/share/aether/apps/<id>/              # .axp 安装目录 code/ res/ icon.png aether.appinfo
/usr/share/applications/<id>.desktop      # 桌面入口（aet 安装时生成）
/var/lib/aet/installed.db                 # 已安装数据库
/var/lib/aet/files/<name>.list            # 文件清单（卸载用）
/var/cache/aet/oat/<id>/app.oat           # AOT 翻译缓存
/etc/aether/{version,runlevel,services.conf,repo.conf}
/home/aether/                             # 普通用户主目录
/run/aetherd.sock  /run/aurora.sock       # 控制面 socket
```

## 5. 用户模型

- `root`（无密码，控制台自动登录，极客使用）
- `aether`（uid 1000 / 桌面会话 uid 2000，`/home/aether`）
- 应用沙箱 UID **10000..59999（50000 个）**：`aet install` 以最小空闲分配写入 `/var/lib/aet/uids.db`，`aet remove` 回收；池满拒绝安装/启动。`aether.appinfo` 的 `shared_user=<name>` 让同包名前缀 + 同签名密钥的应用共享一个 UID、`/home/aether/.apps/shared/<name>` 与整组权限（`shared.db` / `sigfp.db`）。
- 桌面会话以普通用户运行，所有特权操作（安装/卸载/启动沙箱应用/网络/A-B/系统安装/模块/权限库）都通过 `/run/aetherd.sock`（`SO_PEERCRED` 校验）交给 root 的 aetherd 执行。

## 6. 构建链（GitHub Actions）

1. 下载并编译 Linux 6.6 LTS（`aether.config` 片段合并到 defconfig）→ `vmlinuz`
2. 编译 BusyBox 1.36（静态）→ `/bin/busybox`
3. 编译 TinyCC（供 `aot` 运行时翻译）→ `/usr/bin/tcc`
4. `make -C system` 编译全部自研 C 组件
5. 用 `abcc` / `abcasm` / `aot` 构建并验证运行时示例；用 `aet build` 打包示例 `.asp` / `.axp` 到离线仓库
6. 组装 rootfs → `initrd.cpio.gz`；`grub-mkrescue` 生成混合 ISO
7. QEMU 冒烟测试：启动 ISO，串口等待 `AURORA_READY`，monitor `screendump` 截图作为证据
8. 上传 artifacts；打 tag 时创建 Release

## 7. 当前能力与边界（详见 ROADMAP.md / GAPS.md）

- 启动与系统：x86_64 + arm64 内核 6.6 LTS、aetherd（服务监管/模块/软重启）、overlay 全盘持久化、DRM/KMS + VNC/RFB 3.8 远程显示、aurora-login 多用户、SELinux LSM + 可加载最小策略（默认 permissive）。
- 运行时：AetherRT 字节码（`.abc`）、`abcc`（支持 `& | ^ << >> ~` 位运算）、`avm`（解释器 + x86_64 机器码 JIT）、`aot` 安装期翻译、Java/WASM → Aether-C 转译器。
- 安全：每应用 UID 沙箱 + 权限弹窗、Root Manager、Bootloader 锁、RSA-2048 仓库签名。
- 明确不做 / 跳过：硬件音频输出、Android APK 内直接运行真实 `.axp/.asp`（由 proot / 小小容器替代）。


## 2.8.0 "Vega" — enforcing SELinux, seccomp, session-scoped aetherd, browser JS/DOM/events

- **Control socket model** (fixes a 2.7.0 regression): `/run/aetherd.sock` is 0666 local IPC now
  (a logged-in desktop user at uid 2000 could not connect to the old 0600 root-only socket).
  Every command is authenticated from `SO_PEERCRED`: privileged commands accept uid 0 or the
  uid recorded in `/run/aether-login.uid` (written by `aurora-login` as root right before
  `setuid`; removed when the login screen appears/exits). 2000-9999 are no longer blanket-trusted;
  sandbox app uids (10000+) only get `status/ping/list/bl-status`.
- **aetherd hardening**: `harden_process()` installs a seccomp-BPF denylist right before the main
  loop (30 syscalls: ptrace, process_vm_*, kexec*, module loading, syslog, acct, clock changes,
  swap, hostname, uselib, userfaultfd, bpf, perf_event_open, keyctl, open_by_handle_at,
  io_uring_*; non-native ABI returns EPERM) and drops dangerous capabilities from the bounding
  set (SYS_MODULE, SYS_PTRACE, SYS_RAWIO, SYS_TIME, SYSLOG, SYS_PACCT, AUDIT_CONTROL, MAC_ADMIN,
  PERFMON, BPF). Children inherit both. `aetherd --harden-test` verifies the filter.
- **SELinux**: policy loads in **enforcing** mode by default (`selinux=permissive` to relax,
  `selinux=0` off). `selinux_label_tree()` applies `file_contexts` glob rules recursively to
  `/system` (before it is remounted ro; an external `/system` partition is mounted rw, labelled,
  then remounted ro). Sandboxed apps now enter `app_t` via `selinux_setexeccon`. Policy adds
  desktop_t/shell_t -> init_t control-socket IPC, app_t/shell_t <-> desktop_t AGP socket rules,
  same-domain `entrypoint`, and CAP_SYS_ADMIN/SYS_BOOT/MAC_ADMIN for init_t.
- **Bootloader state**: `/etc/aether/bootloader.conf` carries a SHA-256 digest (v1 FNV files migrate
  in place when valid; tampered state still wipes user data).
- **Browser**: JS engine adds class/extends/super/static, arrow & function expressions, first-class
  functions, try/catch/finally/throw, switch, do..while, for..of, template literals, JSON,
  Object.*, richer String/Array/Number/Math methods. Persistent JS context (`js_ctx_*`), dynamic
  DOM (createElement/appendChild/removeChild/querySelectorAll), addEventListener/onclick with click
  dispatch by line hit-testing, setTimeout/setInterval pumped from the main loop. CSS `@media`.
  GIF87a/89a decoder (LZW, GCT/LCT, transparency, interlace, first frame) added to aurora-img.h.
  Raw-text `<script>/<style>` parsing no longer treats `k<4` as a tag.

## 2.7.0 "Orion" — shared accounts, 50k UID pool, aetherd privileged jobs

- **Shared accounts**: `aether.appinfo` `shared_user=<name>`; enforced in `aet install` — same package prefix (before the last `.`) and same verification key fingerprint (`sigfp.db`), members recorded in `shared.db` (`shared|<account>|<pkg>|<fp>`). Members share one UID (`uids.db` `shared:<name>`), one private home `/home/aether/.apps/shared/<name>` (0700, `.apps/shared` 0711 uid 2000) and one permission set (`permissions.db` key `shared:<name>`, not fingerprint-bound). `aet remove` purges `shared.db`/`sigfp.db` rows and recycles the group UID + home when the last member is removed.
- **UID pool 10000..59999**: allocated by `aet install` (smallest free) and by aetherd `uid-alloc` for legacy apps; `aet remove` recycles; exhaustion refuses install (no partial state) and launch (never falls back to uid 0); `db_line_remove` is a streaming rewrite (handles 50000-row uids.db).
- **aetherd privileged jobs** (`SO_PEERCRED`, uid 0 or 2000–9999): `uninstall`, `install <abs>`, `pkg-install`, `repo-update`, `repo-upgrade`, `ab-status`, `ab-rollback`, `clear-data`, `uid-alloc`, `app-launch` (spawns sandboxed apps under their own UID, or root only when granted in permissions.db), `sysinstall`, `mod-enable/mod-disable/mod-install-sample`, `net-save/net-saveq/net-apply`, `perms-reset`, `clear-cache`; `unlock/relock-bootloader`, `soft-reboot` also accept the desktop user. Desktop, installer, store, settings, sysinstall and Root Manager all use these commands.
- **UI**: long-press App info (version, size, UID, account, data dir, Grant/Revoke, Clear data, Uninstall, Close) with working uninstall; Settings → Developer options (SELinux, UID pool usage, packages, A/B slots, root fs, USB debugging / layout bounds toggles, reset permissions, clear cache, export logs).
- **Logging**: aetherd appends `/var/log/aether.log` (0644); aurora-apps.log is 0644 for the log viewer.

## 2.6.1 "Nebula" — security hardening (audit fixes)

- **aetherd control plane**: `/run/aetherd.sock` is 0600 root:root, `/run` is 0755; `handle_client()`
  reads `SO_PEERCRED`: `start/stop/runlevel/unlock-bootloader/relock-bootloader/soft-reboot` require
  uid 0; `reboot/poweroff/perm-set/apphome` allow uid 0 or 2000-9999 (desktop user); sandbox app uids
  (10000+) get read-only `status/ping/list/bl-status`. Display/input devices (`fb0`, `dri/card*`,
  `input/event*`, `console`, `tty0/1`) default to 0600 root and are chowned to the logged-in user by
  `aurora-login` just before `setuid()`.
- **Browser**: `fetch_url()` forks and `execvp()`s curl/wget with an argv array (no shell); `-k` and
  `--no-check-certificate` are gone. **Runtime**: `NAT_EXEC_CMD` is disabled (`aetrt.c` returns -1).
- **aet**: RSA-2048-only signatures (legacy HMAC removed); `install_file()` requires `<pkg>.sig`
  (dev bypass `AETHER_ALLOW_UNSIGNED=1`); hooks run from `mkstemp` files in a 0700 dir; package names
  and archive member paths are validated; `aet remove` purges `.apps/<pkg>`, `uids.db`,
  `permissions.db`, `pkgfp.db`; `aet ab apply` verifies `<tar>.sig` and rejects `..`/absolute tar
  members; no `system()` calls remain. `permissions.db` is written only by aetherd (`perm-set`),
  grant lines carry the package fingerprint (`pkgfp.db`) so reinstalling a different package
  invalidates old grants. **Desktop**: invalid package ids are refused (no uid-0 fallback).
- **Supply chain**: `tools/repo_private.pem` was deleted and rotated (new key outside the repo,
  GitHub secret `AETHER_REPO_PRIVATE_PEM`); `tools/repo_public.pem`, `rootfs/etc/aether/repo.pub`
  and `DEFAULT_RSA_N` carry the new modulus. Kernel bumped to **6.6.140**. `abcc` has no unbounded
  `strcpy`. `.apps` is 0711; app log is 0600; `uids.db` writes take `flock`.
- Remaining known limits: SELinux still permissive by default (runtime xattr labelling cannot write
  into a read-only `/system`), bootloader-lock checksum stays in userspace, desktop identity is not
  unified, aetherd has no seccomp/capability drops.

## 2.6.0 "Nebula" additions

- **SELinux file labelling**: `tools/gen_selinux_policy.py` now emits `rootfs/etc/selinux/file_contexts`
  (30 rules, last-match-wins: aetherd -> init_t, /bin/sh busybox toybox + aurora-term/files -> shell_t,
  desktop components -> desktop_t, /usr/share/aether/apps + /opt + /system/apps -> app_t) and adds the
  relabel/associate/entrypoint allows required for labelling. `aetherd`'s `selinux_label_files()` runs
  after policy load and calls `fsetxattr("security.selinux", "system_u:object_r:<type>:s0\0")` on the
  key binaries (failures logged, non-fatal; /system is mounted read-only so build-time labelling is the
  next step; overlayfs xattr forwarding may refuse security.*).
- **Aurora Browser JS engine**: `aurora-js.h` gains heap objects/arrays (literals, member/index access,
  compound assignment, chained calls), `for..in`, `new` + `this`, ternary, `typeof`, string and array
  methods, `Math.*`/`Number`/`Boolean`/`parseFloat`, plus `document.getElementById` /
  `querySelector('#id')` returning a minimal DOM element whose `textContent` / `innerHTML` reads and
  writes re-render the corresponding text lines immediately.
- **CSS**: `.class` / `tag.class` selectors; `display:flex` (row) and `display:grid` with
  `grid-template-columns: repeat(N,1fr)` are approximated as equal-width text columns (children of the
  container are detected by block-level tags and re-flowed when the container closes);
  `flex-direction:column` keeps normal vertical flow. No real pixel geometry or media queries.
- **JPEG**: `system/aurora/aurora-jpeg.h` (header-only baseline SOF0: grey/YCbCr, 4:4:4/4:2:2/4:2:0,
  DQT 8/16-bit, DHT, DRI restarts, multi-scan, float IDCT, triangle upsampling, fixed-point YCbCr->RGB);
  `aurora-img.h` dispatches on `FF D8`. `tools/test_jpeg.sh` checks MAE vs Pillow, malformed inputs
  and runs an ASan mutation fuzz pass. No progressive/CMYK/12-bit.
- **Wi-Fi kernel config**: x86_64 and arm64 fragments enable `CONFIG_WIRELESS/CFG80211/MAC80211/
  CFG80211_WEXT/WLAN` plus `RTL8XXXU`, `MT7601U`, `ATH9K_HTC` (x86_64 also `RTW88` 8822BE/8822CE/
  8821CE; arm64 also `BRCMFMAC` and USB host/storage). Firmware files and SoC-specific Wi-Fi drivers
  still depend on the target board.

## 2.5.0 "Quasar" additions

- **Dual-architecture JIT**: `system/runtime/jit_x64.c` (x86_64) and `system/runtime/jit_arm64.c`
  (AArch64, x19=ctx x20=sp x21=st x22=locals, 48-byte frame, C helpers for div/mod/array/native).
  `tools/test_jit_arm64.sh` cross-compiles static `avm/abcc/abcasm` and compares interpreter vs JIT
  under `qemu-aarch64`; both CI workflows run it.
- **SELinux multi-domain policy**: `tools/gen_selinux_policy.py` + `tools/selinux_classes.json`
  generate `rootfs/etc/selinux/policy.conf` (kernel_t/init_t/desktop_t/shell_t/app_t/unconfined_t;
  policy version 31). `aetherd` calls `selinux_setexeccon()` (write `/proc/self/attr/exec`) before
  exec'ing desktop (`desktop_t`), root shell (`shell_t`), and `aurora-desktop` labels spawned apps
  `app_t`. Default permissive; `selinux=enforcing` enforces. File path labelling (file_contexts) was completed in 2.6.0 (see above).
- **Aurora Browser**: `aurora-js.h` (JS subset interpreter: variables, functions/recursion,
  if/while/for, arithmetic/strings, document.write/console.log/alert, external `<script src>`),
  `aurora-img.h` (BMP 24/32, PPM P6, PNG 8-bit gray/RGB/RGBA with built-in inflate) rendered as
  coloured cell rows, and CSS tag rules + inline `style=` (color/background/text-align/font-weight).
- **Settings**: Network page edits `/etc/aether/net.conf` (mode/ip/netmask/gateway/dns/wifi_ssid/
  wifi_psk); `net-start.sh` supports DHCP, static IPv4+DNS, and Wi-Fi via wpa_supplicant/iw.
  Display page has "Play test sound".
- **GUI widget natives 34–37**: `gui_input`, `gui_list`, `gui_list_item`, `gui_input_hit`
  (`native_argc[38]` in avm/aot/jit_x64/jit_arm64, `Builtin.at[8]` in abcc).
- **Installer + A/B OTA**: `aurora-sysinstall` GUI + `scripts/aether-sysinstall.sh`; `aet ab`
  commands + `aetherd` slot apply/rollback state machine in `/var/lib/aet/ab`.
- **Hardware audio**: kernel config adds ALSA/HDA/SoC; `aurora-audio` drives `/dev/snd/pcmC*D*p`
  with raw ALSA ioctls (no libasound), scaled by desktop.conf volume.
- **Architecture parity**: x86_64 rootfs now also ships `/usr/bin/aether-proot`, `.tiny.yaml`,
  and `aether-proot-x86_64.tar.xz/.tar.zst` published from `build.yml`.
