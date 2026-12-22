# Aether Linux 路线图与发布记录

> 当前版本：**2.8.0 "Vega"**。本文件按时间顺序记录每个版本**已完成**的内容与明确**不做 / 跳过**的事项。

## 2.8.0 "Vega" — 安全强化第二轮（enforcing · seccomp · 会话级管理员）· 浏览器 JS/DOM/事件 · GIF

- [x] **控制套接字修复 + 会话级管理员**：2.7.0 的 `/run/aetherd.sock` 为 0600 root-only，真实登录后桌面以 uid 2000 运行根本连不上（2.7.0 的桌面→aetherd 特权路径在登录模式下全部静默失败，只有 `aether.nologin=1` 的 root 桌面能用）。2.8.0：套接字改本地 IPC 0666，**完全靠 `SO_PEERCRED` 鉴权**——特权命令只接受 **uid 0 或当前控制台登录会话 uid**（`aurora-login` 在 setuid 前把所选 uid 写入 root 所属的 `/run/aether-login.uid` 0644；登录界面出现/取消时清除）；2000–9999 不再整段信任；沙箱应用（10000+）仍只能读取 status/ping/list/bl-status
- [x] **aetherd seccomp-BPF + 能力收窄**：主循环前安装 seccomp 过滤器（x86_64 与 aarch64 各自 syscall 号，非本机 ABI 直接 EPERM），拒绝 30 个危险/不需要的 syscall（ptrace、process_vm_*、kexec_*、init/finit/delete_module、syslog、acct、settimeofday/clock_settime/clock_adjtime/adjtimex、swapon/swapoff、sethostname/setdomainname、uselib、userfaultfd、bpf、perf_event_open、keyctl/add_key/request_key、open_by_handle_at、io_uring_*），由 aetherd 的所有子进程（桌面/壳/应用/服务）继承；同时从 capability bounding set 丢弃 `CAP_SYS_MODULE/SYS_PTRACE/SYS_RAWIO/SYS_TIME/SYSLOG/SYS_PACCT/AUDIT_CONTROL/MAC_ADMIN/PERFMON/BPF`。内核对 x86/arm64 显式开启 `CONFIG_SECCOMP/CONFIG_SECCOMP_FILTER/CONFIG_AUDIT`；`aetherd --harden-test` 可自检（实测 30 条被拒、ptrace 返回 EPERM）
- [x] **SELinux 默认 enforcing + 递归打标**：策略加载成功后**默认进入 enforcing**（`selinux=permissive` 放宽、`selinux=0` 关闭）；新增 `selinux_label_tree()`——读取 `file_contexts` 的 glob 规则（`.*`、`[^/]*`、`(/.*)?`）递归遍历整个 `/system` 并写 `security.selinux`（最多 8000 项）；外部 `/system` 分区改为「先 rw 挂载 → 递归打标 → 再 remount ro」；沙箱应用经 `selinux_setexeccon("app_t")` 真正进入 `app_t` 域（2.7.0 之前 app-launch 只是 setuid，未切域）；策略补齐 `desktop_t/shell_t → init_t` 控制套接字 IPC、`app_t/shell_t ↔ desktop_t` AGP 套接字、同域 `entrypoint`、`init_t` 的 `CAP_SYS_ADMIN/CAP_SYS_BOOT/CAP_MAC_ADMIN`（挂载与打标）；`smoke-test.sh` 断言默认启动为 `mode=enforcing`、无 `avc: denied`
- [x] **Bootloader 状态防篡改升级**：`/etc/aether/bootloader.conf` 的 32-bit FNV 校验和 → **SHA-256**（`aether-bl-v2|<state>`）；旧的 v1 文件若 FNV 验证通过则原地迁移为 v2，否则仍按篡改处理（擦除用户数据）；Bootloader 应用经修复后的套接字对登录会话用户可用
- [x] **浏览器 JS 引擎扩展**：`class` / `extends` / `super`（`super()` 与 `super.method()`）/ `static` 方法、函数表达式与箭头函数（表达式体/块体）、一等函数值（变量/参数/返回值/数组回调可传递）、`try/catch/finally` + `throw` + `Error`、`switch/case/default`（含贯穿）、`do..while`、`for..of`（数组/字符串/对象值）、模板字符串（`${}` 含嵌套表达式）、`JSON.stringify/parse`、`Object.keys/values/entries`、`Array.isArray/from`、数组 `map/filter/forEach/reduce/find/findIndex/some/every/sort(比较器)/concat/splice/fill/includes`、字符串 `includes/startsWith/endsWith/replace/replaceAll/charCodeAt/repeat/padStart/padEnd/trimStart/trimEnd`、数字 `toFixed/toString`、`Math` 补齐 trunc/sign/log/exp/三角/atan2/cbrt/hypot
- [x] **浏览器 DOM / 事件 / 定时器**：持久 JS 上下文（`js_ctx_new/run/free`，多次脚本、事件、定时器共享同一全局环境与 token 表）；`document.createElement/createTextNode/appendChild/removeChild/querySelectorAll`；元素的 `addEventListener('click', fn)` / `onclick` / `textContent/innerHTML/value/className/id` / `remove()`；页面按行命中分派 click 事件（`event.type` / `event.target`）；`setTimeout/setInterval/clearTimeout/clearInterval` 由主循环 `pump_js_timers()` 驱动；`<script>` 原始文本解析修复（脚本里的 `k<4` 不再被误当标签）
- [x] **浏览器 CSS / 图片**：`@media` 查询（`max-width` / `min-width` 按窗口宽度求值，支持嵌套规则与递归）；新增 **GIF87a/89a** 解码器（LZW、全局/局部调色板、透明索引、隔行扫描，首帧，`aimg_decode` 自动识别）连同 BMP/PPM/PNG/JPEG
- [x] **测试**：新增 `tools/test_v28.sh`（静态断言 + `aetherd --harden-test` + `browser_v28_test.c`（class/箭头/switch/do-while/try/模板/JSON/querySelectorAll/动态 DOM/点击事件/定时器）+ `browser_v26_test.c` 回归 + GIF 三样本逐像素 sha256 + checkpolicy 编译）并接入 build.yml / arm64.yml
- **如实保留的限制**：SELinux enforcing 在 CI 的 QEMU 冒烟测试中验证，但策略仍是「按域粗粒度白名单」而非细粒度类型强制；Bootloader 锁状态校验仍是用户态 + 文件系统内 SHA-256（无硬件安全启动/TPM）；Wi-Fi 固件与手机 SoC 专用驱动取决于目标机型；浏览器仍为文本结构布局（无像素级 CSS 几何 / `position` / `flex-wrap` / WebP / 渐进式 JPEG / 正则表达式 / Promise / 闭包）；Java 转译的浮点仍为 1e-6 定点

## 2.7.0 "Orion" — 共享账户 · 50k UID 池 · aetherd 特权作业 · 应用详情 / 卸载 · 开发者选项

- [x] **共享账户（shared account）**：`aether.appinfo` 新增 `shared_user=<name>`。加入同一共享账户要求：① **包名前缀相同**（包名最后一个 `.` 之前，如 `com.acme.a` / `com.acme.b` → `com.acme`）② **签名验证密钥相同**（`/var/lib/aet/sigfp.db` 记录验证公钥指纹，无签名或不同密钥拒绝）③ 与组内已有成员一致（`/var/lib/aet/shared.db`：`shared|<账户>|<pkg>|<公钥指纹>`）。共享后：组内应用共用**同一个沙箱 UID**（`uids.db` 的 `shared:<name>` 行与各成员行同值）、**同一个私有目录** `/home/aether/.apps/shared/<name>`（0700，组内可读写；`.apps/shared` 0711 属 2000）、**同一组权限**（`permissions.db` 键 `shared:<name>`，组级授权不做包指纹绑定）。`aet remove` 清理 `shared.db`/`sigfp.db`，卸载组内最后一个成员时回收 `shared:<name>` UID 行与组目录
- [x] **UID 池扩容与耗尽处理**：应用 UID 池 10000..19999（1 万个）→ **10000..59999（5 万个）**；`aet install` 安装时以**最小空闲**分配并写入 `uids.db`（不再 `max+1` 回绕撞已用 UID）；`aet remove` 回收；池满时 `aet install` 拒绝安装且不留半成品、桌面拒绝启动并提示（**绝不回退 uid 0**）；aetherd 新命令 `uid-alloc <pkg|shared:name>` 为旧包补发 UID；`db_line_remove` 改为流式重写（不再 16KB 截断 50000 行的 `uids.db`）
- [x] **aetherd 特权作业（桌面用户不再直接跑需 root 的命令）**：新 socket 命令（均需 uid 0 或 2000–9999）：`uninstall <pkg>`、`install <abs path>`、`pkg-install <name>`（商店按仓库名安装）、`repo-update`、`repo-upgrade`、`ab-status`、`ab-rollback`、`clear-data <pkg|shared:name>`、`uid-alloc`、`app-launch <pkg> <uid> <homekey> <len> <sock>\n<exec>`（**以应用沙箱 UID 启动应用**，或 root 仅当 Root Manager 已授权 `root`——此前桌面以普通用户运行，`setuid()` 到应用 UID 实际失败，沙箱未真正生效）、`sysinstall <dev>`（图形安装器）、`mod-enable/mod-disable/mod-install-sample`（Root Manager 模块）、`net-save/net-saveq/net-apply`（写 `/etc/aether/net.conf` 0600 并应用）、`perms-reset`、`clear-cache`；`unlock/relock-bootloader` 与 `soft-reboot` 也接受桌面用户（UI 有确认）
- [x] **应用详情 / 长按卸载**：长按菜单与 App info 的 Uninstall 改走 aetherd（此前桌面用户跑 `aet remove` 必然失败）；App info 页面补全：版本、大小（递归统计应用目录）、UID、账户（私有 / 共享账户名）、数据目录、权限 Grant/Revoke、**Clear data**、Uninstall、Close
- [x] **设置 → 开发者选项**：系统信息（版本、内核、SELinux 状态、已用 UID / 50000、已装包数、A/B active/pending、根分区用量），开关（USB 调试、显示布局边界，写 desktop.conf），工具（重置所有权限、清空 AOT 缓存、导出系统日志到 `~/aether-logs-<ts>.txt`）；系统更新的检查/升级、A/B 状态/回滚、网络应用/保存全部走 aetherd
- [x] **其他**：安装器、软件商店、图形安装器、Root Manager 模块与网络设置均通过 aetherd 执行 root 操作；`aetherd` 日志同时写 `/var/log/aether.log`（0644，日志查看器可读）；新增 `tools/test_v27.sh`（共享账户前缀/签名校验、UID 池最小空闲/回收/耗尽、大 `uids.db` 不截断、静态检查）并接入 CI

## 2.6.1 "Nebula" — 安全审计修复（S1–S6 · H1–H4 · M3/M7/M8/M9）

外部安全审计发现的权限/信任边界问题已修复：

- [x] **S1 aetherd 控制面**：`/run/aetherd.sock` 改 **0600 root:root**、`/run` 0755；`/dev/fb0`、`/dev/dri/card*`、`/dev/input/event*`、`/dev/console`、`/dev/tty0/1` 默认 **0600 root**（`aurora-login` 在 setuid 前 chown 给登录用户）；`handle_client()` 用 **`SO_PEERCRED`** 校验对端 uid：`start/stop/runlevel/unlock-bootloader/relock-bootloader/soft-reboot` 仅 uid 0；`reboot/poweroff/perm-set/apphome` 仅 uid 0 或 2000–9999（已登录桌面用户）；沙箱应用（10000+）只能读 `status/ping/list/bl-status`
- [x] **S2 浏览器抓取**：`fetch_url` 改为 fork + **execvp 传 argv**（不再经过 shell，消除 URL 单引号命令注入）；移除 curl `-k` 与 wget `--no-check-certificate`（证书校验失败直接报错）
- [x] **S3 字节码 exec_cmd**：`NAT_EXEC_CMD`（native 29）**永久禁用**，解释器返回 -1 并记录日志，不再调用 `system()`
- [x] **S4 A/B 更新**：`aet ab apply <tar>` 要求 `<tar>.sig` 的 **RSA-2048** 签名（默认拒绝未签名）；解包前 `tar -tf` 逐条检查，拒绝绝对路径与 `..` 穿越；准备/解包/覆盖/清理改为内部实现 + execvp（无 shell，manifest 不再用 `printf` 拼接）
- [x] **S5 权限库与卸载**：`permissions.db` 只能由 aetherd（root）写入——新 socket 命令 **`perm-set <pkg> <perm> <0|1>`**（桌面用户允许、沙箱应用拒绝）；每条授权绑定**包指纹**（`/var/lib/aet/pkgfp.db`，`aet install` 写入），换包即失效；`aet remove` 连带清理 `/home/aether/.apps/<pkg>`、`uids.db`、`permissions.db`、`pkgfp.db`；Root Manager 的 grant/revoke 也改走 `perm-set`
- [x] **S6 非法包名**：`launch_raw()` 遇到非法包 id **拒绝启动**（不再回退 uid 0 / `/home/aether`）；`aet install` 同样拒绝非法包名、绝对路径与 `..` 成员
- [x] **H1 输入/显示设备**：全部从 0666 收窄为 0600 且只授予登录用户（见 S1）
- [x] **H2 包验签与 hook**：`aet install` 默认要求有效的 RSA-2048 包签名（`<pkg>.sig`，仅开发开关 `AETHER_ALLOW_UNSIGNED=1` 可绕过并打印警告）；post-install hook 改用 **mkstemp 随机路径**（root-only 目录、执行后立即删除）；`aet install <url>` 同时下载 `.sig`
- [x] **H3 仓库私钥轮换**：删除仓库内的 `tools/repo_private.pem` 并生成新 RSA-2048 密钥对（**私钥不入库**，由维护者保管 / GitHub Secret `AETHER_REPO_PRIVATE_PEM`）；`DEFAULT_RSA_N`、`rootfs/etc/aether/repo.pub`、`tools/repo_public.pem` 同步为新公钥；`tools/sign_repo.py` 去掉仓库内默认私钥路径；CI（build.yml / arm64.yml）增加「有 secret 时给 out/repo 包签名」步骤
- [x] **H4 删除 HMAC 分支**：`aet` 的 `repo_key`/`hmac_sha256_hex`/64-hex 验签路径删除，仅保留 RSA-2048 验签；`aet sign` 改为提示使用 `tools/sign_repo.py`；`mkrootfs.sh` 不再生成 `repo.key`
- [x] **M7 内核升级**：6.6.63 → **6.6.140**（含 GhostLock 修复；x86_64/arm64 内核配置/缓存键/workflow/文档同步）
- [x] **M8 abcc**：所有 `strcpy` 改为带长度上界的 `snprintf`
- [x] **M3 / M9 / 低危**：`/home/aether/.apps` 改 0711（可穿越不可枚举）；应用日志 0600；`uids.db` 写入加 `flock`；`/dev/console` 0600；`aet` 内已无 `system()` 调用
- [x] **回归测试**：`tools/test_security.sh`（静态断言 + aet 验签/拒装/指纹/卸载行为测试），已接入 build.yml 与 arm64.yml
- **如实保留的限制**：`/system` 只读挂载下运行时 SELinux xattr 打标会失败（需构建期 setfiles）；SELinux 仍默认 permissive、Bootloader 锁校验仍在用户态（FNV 校验和）；桌面身份（root / 2000）未完全统一到 aetherd；内置 Bootloader 应用以桌面用户运行时解锁命令会被拒绝（提示改用 root shell 的 `aetherctl unlock-bootloader`）；Wi-Fi 固件与 SoC 专用驱动取决于目标机型；`aetherd` 未启用 seccomp/能力收窄

## 2.6.0 "Nebula" — SELinux 文件标签 · JS 对象/数组 + 最小 DOM · flex/grid · JPEG · Wi-Fi 驱动

- [x] **SELinux 文件级标签**：`tools/gen_selinux_policy.py` 增加文件打标所需规则（`relabelfrom/relabelto`、`filesystem associate`、打标后各域读/执行及 `entrypoint`），并生成 `rootfs/etc/selinux/file_contexts`（30 条规则，遵循 libselinux「后匹配优先」，覆盖 aetherd / shell / 桌面 / 应用真实安装路径 + `/system/aurora/*`、`/system/apps`、`/opt`）；`aetherd` 新增 `selinux_label_files()`，启动时对关键文件 `fsetxattr("security.selinux", "system_u:object_r:<type>:s0\0")`（失败只记日志不致命）；`policy` 由 checkpolicy -c 31 重新编译（~65 KB）
- [x] **Aether Browser JS 引擎扩展**：对象字面量 `{a:1}`、数组 `[1,2]`、成员/下标读写与复合赋值、链式成员访问、`for (x in obj)`、`new` + `this`、三元 `? :`、`typeof`、字符串方法（charAt/indexOf/substring/substr/slice/toUpperCase/toLowerCase/split/trim/concat）、数组方法（push/pop/shift/unshift/join/indexOf/reverse/slice）、`Math.*`、`Number`/`Boolean`/`parseFloat`；修复 `js_peek` 把 `'-'` 字符串字面量误当运算符与 for-in 单语句 off-by-one 的 bug
- [x] **最小 DOM**：`document.getElementById`/`querySelector('#id')` 返回元素对象，`textContent` / `innerHTML` 可读可写，写入后即时重写对应文本行并重排（解析时记录带 `id` 元素的行区间；`innerHTML` 去标签处理）
- [x] **CSS 布局扩展**：`.class` 选择器（`tag.class` 亦可）；`display:flex`（默认 row，子块按等宽文本列并排）/ `display:grid` + `grid-template-columns: repeat(N,1fr)`（每行 N 列并排）；`flex-direction: column` 保持纵向；子块边界按块级标签切分、容器闭合时重排
- [x] **JPEG 内嵌图片解码**：新增 `system/aurora/aurora-jpeg.h`（header-only baseline SOF0：灰度/YCbCr，1/2 采样 4:4:4/4:2:2/4:2:0，DQT 8/16-bit、DHT、DRI restart、多 scan；浮点 IDCT + 三角形上采样 + 定点 YCbCr→RGB），`aurora-img.h` 的 `aimg_decode()` 自动识别 `FF D8`；`tools/test_jpeg.sh` 用 Pillow 逐像素对比（MAE < 0.4）+ 畸形输入 + ASan 模糊测试
- [x] **Wi-Fi 内核配置**：x86_64/arm64 均启用 `CONFIG_WIRELESS/CFG80211/MAC80211/CFG80211_WEXT/WLAN` + `RTL8XXXU`/`MT7601U`/`ATH9K_HTC`/`ATH_COMMON`（x86_64 另含 `RTW88` 8822BE/8822CE/8821CE，arm64 另含 `BRCMFMAC` + USB 控制器与存储）；`build-arm64.sh` 的 `KCONFIG_REQUIRED` 增加 SOUND/SND/CFG80211/MAC80211/WLAN 校验
- **如实保留的限制**：SELinux 文件仍为 unlabeled_t（域隔离靠进程切域+能力规则，file_contexts 留后续——见 GAPS）、JS 无 DOM/对象/数组之外的高级特性（无 class/闭包/事件）、CSS 单列布局无真 flex/grid 几何、图片不含 JPEG、Wi-Fi 硬件驱动取决于内核配置与目标机型（2.6.0 已把内核驱动配置补齐并支持 JPEG、JS 对象数组与最小 DOM、flex/grid 文本列近似，上述限制中仍存在的是：SELinux 运行时打标受只读 /system 与 overlayfs 限制、JS 无事件/class/闭包、CSS 无像素几何/媒体查询、JPEG 不含 progressive/CMYK、Wi-Fi 固件与 SoC 专用驱动取决于机型）

## 2.5.0 "Quasar" — 全架构 JIT · 浏览器引擎 · 安装器/A-B · 音频

- [x] **ARM64 机器码 JIT**：新增 `system/runtime/jit_arm64.c`（AArch64 指令生成：x19=ctx/x20=sp/x21=st/x22=locals，48 字节栈帧，全部字节码 opcode 原生翻译，div/mod/数组/内建走 C helper；mmap RW→RX、`AETHER_JIT_DUMP`、栈深度静态校验）；`jit_x64.c` 改为 x86_64 专属、非 x86 由 arm64 或 stub 提供；`tools/test_jit_arm64.sh` 交叉编译静态 avm/abcc/abcasm 并在 `qemu-aarch64` 下对比解释器与 JIT，CI（arm64.yml）自动运行
- [x] **x86_64 / arm64 架构对齐**：x86_64 rootfs 同样打包 `/usr/bin/aether-proot` + `.tiny.yaml` + `aether-proot-x86_64.tar.xz/.tar.zst`；`build.yml` 安装 zstd 并发布这两个资产；两个 CI 都跑 `test_new_features.sh`
- [x] **更完整的 SELinux 策略**：`tools/gen_selinux_policy.py` 从 97 个 Linux 6.6 class 生成 6 域策略（`kernel_t` / `init_t` / `desktop_t` / `shell_t` / `app_t` / `unconfined_t`，policy 版本 31，~64 KB），`aetherd` 启动桌面/Shell 前写 `/proc/self/attr/exec` 自动切域，`aurora-desktop` 启动应用前切到 `app_t`；默认 permissive，`selinux=enforcing` 可强制
- [x] **Aether Browser 引擎升级**：内置 JS 子集解释器（`aurora-js.h`：var/let/const、函数/递归/return、if/else、while、for(;;)、break/continue、算术比较逻辑字符串拼接、`document.write`、`console.log`、`alert`、`Math.*`/parseInt；`<script src>` 外链也执行）；内嵌图片解码（`aurora-img.h`：BMP 24/32、PPM P6、PNG 8-bit 灰度/RGB/RGBA，自带 inflate，图片按字符单元渲染成彩色像素块）；CSS 布局扩展（`body/h1..h6/p/div/span/a/pre/code/blockquote/li/td/th` 等标签规则 + `style="..."` 内联样式：`color`、`background[/-color]`、`text-align`、`font-weight`，支持 hex/命名色/rgb()）
- [x] **设置：Wi-Fi / 静态 IP 图形化配置**：Network 页 7 个可编辑字段（mode/ip/netmask/gateway/dns/wifi_ssid/wifi_psk，ASCII 输入 + Enter 提交 + Esc 取消、密码掩码），Apply / Use DHCP / Save only 写入 `/etc/aether/net.conf`；`net-start.sh` 支持 static IPv4 + DNS、Wi-Fi（wpa_supplicant 优先，回退 `iw`）与 DHCP
- [x] **GUI 控件库**：新增字节码原生 `gui_input`（NAT 34）、`gui_list`（35）、`gui_list_item`（36）、`gui_input_hit`（37），`avm`/`aot`/`jit_x64`/`jit_arm64` 同步 native_argc（38 项），`abcc` 内建表与 `Builtin.at[8]`
- [x] **图形化系统安装器**：`aurora-sysinstall`（枚举 `/sys/block` 磁盘、二次确认防误删、实时日志）+ `scripts/aether-sysinstall.sh`（整盘 ext4/ext2、复制 rootfs、写 `/etc/aether/installed.conf`、尽力安装 extlinux/syslinux/grub 并拷贝内核）
- [x] **A/B 在线自动更新**：`aet ab status|apply <tar>|switch|rollback [--reboot-only]`（双槽 `/var/lib/aet/ab/slot_{a,b}`）；`aetherd` 启动时应用 pending 槽、连续 3 次未确认自动回滚；设置 → System Update 增加 A/B status / A/B rollback 按钮
- [x] **硬件音频输出**：内核配置新增 ALSA（`CONFIG_SOUND/SND/SND_PCM/SND_HDA_INTEL/USB_AUDIO`，arm64 另加 `SND_SOC/SIMPLE_CARD`）；`aurora-audio` 用原始 ALSA ioctl（无 libasound：INFO/HW_PARAMS/PREPARE/WRITEI_FRAMES/DRAIN，S16_LE 2ch 44100）播放正弦测试音，按 `desktop.conf` volume 0..15 缩放，设置 → Display 增加 Play test sound 按钮
- [x] **测试**：`tools/test_new_features.sh`（GUI 控件 abcc+avm 解释器/JIT、浏览器 CSS/内联样式/PNG 解码/JS、网络与安装脚本 `sh -n`、/dev/snd 存在时真实 ALSA 播放）
- [x] 文档与版本号统一升级到 **2.5.0 "Quasar"**

## 2.4.0 "Pulsar" — 安全策略 · 机器码 JIT · 转译器

- [x] **SELinux 策略加载**：`rootfs/etc/selinux/policy` 为可加载的最小二进制策略（版本 31，60 KB；可读源码 `policy.conf`，由 Linux 6.6 `classmap.h` 的 97 个 class/权限表生成，允许 `kernel_t` / `unconfined_t` 全权限）；`aetherd` 的 `selinux_init()` 自动挂载 `selinuxfs` 并写入 `/sys/fs/selinux/load`，默认 permissive，`selinux=enforcing` 强制、`selinux=0` 禁用，加载失败只记日志不阻塞启动
- [x] **真机器码 JIT 后端**：`system/runtime/jit_x64.c` + `jit.h`，x86_64 函数级 JIT：字节码逐条翻译为原生 x86_64 指令（算术/位运算/比较/分支/局部变量/全局变量/常量/函数调用/数组全原生，div/mod/数组/原生内建/call 走 C helper），生成前做栈深度数据流校验，代码页 mmap RW→RX，无法编译的函数回退解释器；不再 fork `/usr/bin/aot` 现场编译（安装期 `aot` 仍保留）；`AETHER_JIT=0` 关闭
- [x] **字节码指令集扩展**：`bxor`（0x19）、`shl`（0x1a）、`shr`（0x1b）——`avm` 解释器、JIT、`aot`、`abcasm` 同步，`docs/ABC-SPEC.md` 已更新
- [x] **`abcc` 位运算语法**：`& | ^ << >> ~`（C 优先级）与 `<< >>` token
- [x] **Java 转译器扩展**（`tools/java2a.py`）：float/double 定点（1e-6）运算与小数打印、String 方法（length/equals/concat/toString）、StringBuilder（new/append/toString）、`invokedynamic` 字符串拼接（`makeConcat` / `makeConcatWithConstants`）、类对象模型（new/dup/构造器/getfield/putfield/实例方法/静态字段）、long、位运算、类型转换；新增 `tools/tests/Features.java`
- [x] **WASM 转译器扩展**（`tools/wasm2a.py`）：按字节寻址线性内存（1–4 页）+ data 段、8/16/32/64 位 load/store（含符号/零扩展）、i32/i64 全局、完整 i32/i64 算术/位运算/移位/旋转/前导零/尾随零/置位计数、有符号/无符号比较与除余、`select`、`block/loop/if-else/br/br_if` 结构化翻译（多级跳转）、`memory.size/grow`；新增 `mem_ops / globals_ops / if_else.wasm`（`tools/tests/gen_wasm.py`）
- [x] **测试**：`tools/test_jit.sh`（解释器 vs JIT 逐行对比）、`tools/test_transpilers.sh`（全部 WASM/Java 用例，含 JIT/解释器一致性）
- [x] **全代码检查**：清理未使用函数（`aurora-desktop.c` `tile_rect`）；JIT 增加栈深度静态校验；`-Wall -Wextra` 全量编译仅剩 `snprintf` 截断类提示
- [x] 文档全面刷新（README / ROADMAP / GAPS / ARCHITECTURE / index.html / 版本号 2.4.0 "Pulsar" 全量同步）
- [x] 明确不做 / 跳过：硬件音频输出（用户确认跳过，音量设置保留）；Android APK 内运行真实 `.axp/.asp`（改由小小容器 Aether 版 / Termux proot 真实运行）

## 2.3.0 "Orbit" — proot 与容器

- [x] Aurora Desktop **VNC/RFB 3.8** 后端（`AURORA_VNC=1`，TCP 5900 或 `AURORA_VNC_SOCK` Unix socket，键鼠回传）
- [x] arm64 **proot rootfs**（`aether-proot-arm64.tar.xz` / `.tar.zst`，含 `.tiny.yaml`、`/usr/bin/aether-proot`）
- [x] Termux 一键脚本 `scripts/termux/install-aether.sh` 与 TUR 社区仓库包（PR #3355）
- [x] 基于开源小小容器的 Aether 专版（`a737812/tiny_container`，`cdn.aether.tiny`，内置 rootfs）
- [x] Aether 版小小容器修正：CI 构建前拉取预编译 `jniLibs.zip`（busybox / proot / zstd 等原生二进制），修复缺少 zstd 导致 `tar: exec zstd: Permission denied` 与「找不到 .tiny.yaml」

## 2.2.0 "Nova" — 运行时扩展

- [x] `abcc` / `avm` 全局数组、`wasm2a.py` 全局变量与基础线性内存
- [x] AetherRT 运行时与 `aot` 安装期翻译流水线稳定

## 2.1.0 "Lumen" — 语言与加密

- [x] 真中文字形（GB2312 7459 字 16×16 点阵，桌面 UTF-8 渲染）
- [x] 非对称仓库签名（RSA-2048 PKCS#1 v1.5 / SHA-256，`aet` 自写 Montgomery 验签，`tools/sign_repo.py`）
- [x] 锁屏密码（`aetherctl set-lockpass / clear-lockpass`，SHA-256）
- [x] AetherRT 运行期 JIT（2.1.0 为 `aot` 现场编译 + 缓存；**2.4.0 已替换为真机器码 JIT**）
- [x] Java / WASM → Aether-C 转译器（初版子集；**2.4.0 已大幅扩展**）
- [x] 内核编入 SELinux LSM（策略加载在 2.4.0 完成）

## 2.0.0 "Zenith" — 补齐 1.x 路线图

- [x] DRM/KMS 后端（dumb buffer modeset，fbdev 回退）
- [x] 根盘 overlay 全盘持久化（`/etc /usr /opt /root /home /var`）
- [x] 多用户登录 `aurora-login`（`users.conf`，per-user HOME，8 秒自动登录）
- [x] 仓库签名校验、录屏 F11、音量 0–15、设置 Network 页（Renew DHCP）
- [x] 文件夹 Rename + 长按移出、浏览器 CSS 背景 / 表单 / cookie jar、Logs 查看器

## 1.1.0 "Ion" — 手机输入与锁屏

- [x] 手机版屏幕键盘（OSK）：状态栏开关，QWERTY / 符号两层，Shift/Delete/Space/Enter/Hide
- [x] 锁屏：大时钟 + 日期 + 锁图标 + 点击/Enter 解锁；设置开关
- [x] 对照 Android / 主流发行版盘点缺口（`docs/GAPS.md`）

## 1.0.0 "Horizon" — 正式版

- [x] 桌面文件夹：拖动合并 / 文件夹面板 / Ungroup / `/var/lib/aet/folders.db`
- [x] 浏览器起始页与书签（`/var/lib/aet/browser_bookmarks.db`）

## 0.9.0 "Gale" — Root 与浏览器

- [x] 预装 **Root Manager**（按应用授权 root、模块系统、软重启/重启/关机）
- [x] 模块系统 `/data/aether_modules/<id>/`（`module.prop`、`post-fs-data.sh`、`service.sh`、`disabled`）+ 样本模块
- [x] 自研浏览器 **Aether Browser**（自研 HTML 解析与文本渲染，无第三方内核）
- [x] Firefox 移植结论：不可行（无 GTK/X11/Rust 环境、体量超限），改为自研浏览器

## 0.8.0 "Forge" — 安全与应用平台

- [x] UID 策略与应用沙箱（10000+ 每应用 UID、私有 HOME）
- [x] 权限系统（appinfo `permissions=`、首次启动弹窗、`permissions.db`、App info 逐项 Grant/Revoke）
- [x] 隐藏 Package Installer + Open with + 同意页 + 错误报告
- [x] Bootloader 锁：默认 LOCKED、官方解锁保数据、篡改擦数据

## 0.7.0 "Ember" — GUI 控件库

- [x] 字节码应用内建 `gui_button` / `gui_click_hit`（avm + aot 同步）
- [x] 示例包 `counter.axp`；手机版 Recents 的 Clear all

## 0.6.0 "Dawn" — 控制中心

- [x] 控制中心：亮度滑块、8 个快捷磁贴、通知历史 + Clear、勿扰、网络/运行时间状态行

## 0.5.0 "Cascade" — 快捷设置与持久化补全

- [x] 快捷设置卡片 + toast 通知；持久化盘绑定应用目录、`/opt`
- [x] Store 已安装判定与一键 Uninstall

## 0.4.0 "Boreal" — HTTPS 与设置中心

- [x] 内置 CA 证书，HTTPS 远程源可用；`aet upgrade`、`aet init` 脚手架；F12/SysRq 截图
- [x] 设置中心重写（亮度、6 壁纸、6 强调色、导航方式、一键系统更新、About）

## 0.3.0 "Aurora" — Store / 手机版 / 多架构

- [x] Aether Store（Official / Community 双标签 + 恶意软件警告）
- [x] 手机版 Phone edition（状态栏、三键 + 全面屏手势、竖屏布局）
- [x] 只读 `/system` 系统区 + `manifest.sha256`
- [x] aarch64 交叉构建；Android APK 启动器

## 0.2.0 "Aurora" — 持久化与网络

- [x] 磁盘自动 mkfs.ext2 + 关键目录绑定持久化；udhcpc DHCP
- [x] 远程软件源（官方源 + 极客仓库，sha256 校验）

## 0.1.0 "Aurora" — 第一版

- [x] Linux 6.6 LTS 内核（x86_64）+ aetherd（PID 1）+ aetherctl
- [x] `aet` 包管理器（`.asp` / `.axp`）；AetherRT（`.abc` / `abcc` / `abcasm` / `avm` / `aot`）
- [x] Aurora Desktop（fbdev 合成器、WM、面板、启动器、AGP 协议）+ 内置应用
- [x] GitHub Actions 全量构建 + QEMU 冒烟测试 + 截图 + Release

## 后续方向（尚未做，按需迭代）

- [ ] 浏览器：JS 引擎、内嵌图片解码、更完整的 CSS 布局
- [ ] 设置：Wi-Fi / 静态 IP 图形化配置
- [ ] GUI 控件：输入框 / 列表控件（当前字节码控件库有按钮与点击命中）
- [ ] 图形化安装器、A/B 在线自动更新
- [ ] arm64 机器码 JIT（当前真机器码 JIT 仅 x86_64，arm64 使用解释器）
- [ ] 更完整的 SELinux 策略（当前为最小允许策略，默认 permissive；按服务/应用细化域在后续版本）
- [ ] 硬件音频输出（用户已确认跳过；音量设置保留）
- [ ] Android APK 内直接运行真实 `.axp/.asp`（**明确不做**：已由小小容器 Aether 版与 Termux proot 真实运行替代）
