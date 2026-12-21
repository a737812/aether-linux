# Aether Linux 路线图

## 0.1.0 "Aurora"

- [x] Linux 6.6 LTS x86_64 内核（Aether 配置片段）
- [x] aetherd（PID 1）+ aetherctl
- [x] aet 包管理器：`.asp` 软件包 / `.axp` 安装包、依赖、校验、离线仓库、`aet run`
- [x] AetherRT：`.abc` 字节码、`abcc` 编译器、`abcasm` 汇编器、`avm` 解释器、`aot` AOT 翻译器（abc→C→tcc→`.oat`）
- [x] Aurora Desktop：fbdev 合成器、窗口管理、面板、启动器、AGP 协议
- [x] 内置应用：终端、文件、商店、设置、编辑器、计算器、关于
- [x] 示例包：hello/fib/calculator(bytecode) + 命令行工具(software)
- [x] GitHub Actions 全量构建 + QEMU 冒烟测试 + 截图 + Release

## 0.2.0 "Aurora"

- [x] 持久化：挂载的 virtio/sata 盘首次自动 mkfs.ext2 并绑定 `/etc/aether /var/lib/aet /var/cache/aet /home`（无盘则 live）
- [x] 网络：virtio-net/e1000 驱动 + udhcpc DHCP 自动配置
- [x] 远程软件源：`aet update/remote/search/install <name|url>`，多源回退 + index sha256 校验
- [x] 官方源 `aether-linux-repo` + 极客仓库 `aether-linux-community`（PR + Actions 审核构建，Gitee 镜像）

## 0.3.0 "Aurora"

- [x] **Aether Store**（`aurora-store` 重写）：顶部 Official / Community 两个标签页；列表卡片 + 一键安装（异步 `aet install`，不卡界面）；社区页醒目恶意软件警告条；`R` 刷新仓库；触屏点击 / 拖动滚动
- [x] **手机版（Phone edition）**：顶部状态栏 + 底部三大金刚键导航栏 + 全面屏手势（边缘内滑返回、底部上滑主页、上滑停顿最近任务）；全屏窗口 + Recents 卡片；480×854 竖屏自适应启动器（4 列网格）；`aether.mobile=1` 或 GRUB Phone 菜单项启用
- [x] **只读 /system 系统区**：预装应用与核心组件装入 `/system/bin` 并生成 `manifest.sha256`；aetherd 启动时只读挂载（外部 `/dev/vdc` 优先，否则 bind+remount,ro）；`/usr/bin` 仅保留符号链接
- [x] 源码标签化：`repo.conf` 支持 `official <url>` / `community <url>`，`aet` 兼容旧的无标签行
- [x] 多架构：aarch64（arm64）交叉构建 workflow + QEMU 冒烟（`docs/ARM64.md`）
- [x] Android 应用（APK）：一个 APK 可启动手机版 / 电脑版，内置应用仓库（真实索引 + sha256 校验 + 一键安装）（`docs/ANDROID.md`）
- [x] 修复：`aetherctl status` 字面量 `\n`、motd 按 runlevel 生成、`services.conf` 启用 syslog 服务并由 aetherd 监管重启、`os-release` 去掉非标准 `ID_LIKE`、应用安装后启动器自动刷新
- [ ] **SELinux**：评估后默认不启用 —— 仍是单用户 root、initramfs 启动、无 libselinux/策略工具链，开启成本远高于收益；目前用「只读 /system + aet 只写用户区 + 权限最小化」达成同等隔离。等引入多用户/服务账户或应用权限沙箱时再启用（内核已可随时加 `CONFIG_SECURITY_SELINUX`）。

## 0.8.0 "Forge" — 安全与应用平台

- [x] UID 策略：1–999 系统预留 / 1000 `aether-core` / 2000 `aether`（普通用户）/ 10000+ 应用沙箱（`docs/UID-POLICY.md`）
- [x] 应用沙箱：首次启动分配 UID（`/var/lib/aet/uids.db`），桌面 `setgid/setuid` 启动应用，私有 HOME `/home/aether/.apps/<pkg>`（0700）
- [x] 权限系统：appinfo `permissions=` 解析；首次启动缺权限弹 Permission request（Allow/Deny）；`/var/lib/aet/permissions.db`；内建 `request_permission(name)` → AGP_PERM_REQ 弹窗；
- [x] 桌面长按：长按图标弹应用菜单（App info / Uninstall / Cancel）；App info 面板逐项 Grant/Revoke 权限 + 卸载；点击短按仍启动
- [x] 隐藏应用「Package Installer」（`NoDisplay=true`）：同意页 → 安装 → 成功/失败报告；内建 `open_file(path)` + AGP_OPEN_FILE → 桌面 "Open with" 选择器 → Package Installer
- [x] Bootloader 锁：默认 LOCKED + 校验码；官方解锁不丢数据（「Bootloader」应用 / `aetherctl unlock-bootloader`）；检测篡改 → 擦数据并恢复 LOCKED；控制中心显示 BL 状态
- [x] 文件夹（长按拖动应用合并成文件夹）— 延后，已在 1.0.0 完成

## 0.7.0 "Ember"

- [x] **Aether GUI 控件库**（字节码应用）：新增内建 `gui_button(fd,x,y,w,h,label)`（标准按钮）与 `gui_click_hit(x,y,w,h)`（点击命中并消费），avm 解释器与 aot AOT 通路同步（native 30/31）；已用脚本化鼠标事件端到端验证点击后计数变化
- [x] 新示例包 `counter.axp`（预装）：Counter 应用演示 3 个按钮 +1 / -1 / Reset 与 gui_click_hit
- [x] 手机版最近任务（Recents）新增 **Clear all** 按钮：一键关闭所有窗口并回到启动器

## 0.6.0 "Dawn"

- [x] **控制中心（Control Center）**：桌面点面板右侧时钟 / 手机版点状态栏右侧时间打开：
  - 亮���滑块 + `−`/`+`
  - 8 个快捷磁贴：Brightness 预设循环、Wallpaper 循环、Navigation 循环、Do Not Disturb 开关、Screenshot、Settings、Reboot、Power off
  - 通知历史（最近 8 条，含截图/壁纸/更新等通知）+ Clear 一键清空；勿扰模式下只入历史不弹 toast
  - 底部状态行：网络接口与 IPv4（getifaddrs）+ 运行时间
- [x] toast 通知中心化：所有通知写入历史队列，控制中心展示

## 0.5.0 "Cascade"

- [x] **快捷设置 + 通知（toast）**：桌面点击面板时钟 / 手机版点击状态栏时间打开卡片：亮度滑块与 ±、壁纸切换、导航方式切换、截图、设置、重启、关机；截图等操作弹出 toast 通知
- [x] **应用持久化补全**：持久化盘绑定 `/usr/share/applications`、`/usr/share/aether/apps`、`/opt`（首次自动从镜像播种，兼容 0.2-0.4 旧盘）——修复第三方应用重启后图标/文件丢失
- [x] **Aether Store**：已安装判定支持 `org.aether.*` 后缀匹配；已装包显示 Uninstall，一键卸载（`aet remove <id>`）
- [x] 版本 0.5.0 "Cascade"（x86_64 + arm64 + Android 同步）

## 0.4.0 "Boreal"

- [x] 修复 HTTPS 远程源：镜像内置 CA 根证书（`/etc/ssl/certs/ca-certificates.crt`、`/etc/ssl/cert.pem`），`aet` 的 wget/curl 调用带 `--ca-certificate`/`--cacert` 并在校验失败时安全兜底重试（包内容仍强制 sha256）
- [x] 设置中心重写（`aurora-settings`）：Display 亮度滑块/预设（软件调光，写 `brightness=`）、Appearance 6 套壁纸（Aurora / Deep Space / Sunset / Violet Nebula / Monochrome / Solid Midnight）与 6 种强调色、Navigation 导航方式（both / buttons / gesture / off）、System Update 一键检查更新 + 一键安装全部更新 + 输出日志、About
- [x] 桌面热生效：`aurora-desktop` 每 0.7s 重读 `/etc/aether/desktop.conf`，亮度在 present 阶段按 LUT 缩放、壁纸/强调色即时重绘
- [x] 包管理：`aet upgrade [name|--all]` 升级已安装包；`aet init <name>` 生成 `.axp` 字节码应用脚手架（实测 abcc → aet build 通过）
- [x] 截图快捷键：`F12` / `SysRq` → `/home/aether/Pictures/screenshot-YYYYMMDD-HHMMSS.bmp`
- [x] Android 应用、arm64 构建、Aether Store、手机版等随 0.4.0 一并发版

## 0.9.0 "Gale" — Root 与浏览器

- [x] 预装 **Root Manager**（`aurora-root`）：第三方应用逐个 Grant / Revoke root（`permissions.db` 的 `<pkg>|root|1`）
- [x] 授予 root 的应用在 `launch_raw` 中不再降权，设置 `AETHER_ROOTED=1`（`root_granted()` 支持 `*` 通配）
- [x] 模块系统：`/data/aether_modules/<id>/`（`module.prop`、`post-fs-data.sh` 同步、`service.sh` 后台、`disabled`），`aetherd` 的 `run_modules()`，日志 `/var/log/modules.log`
- [x] 样本模块 `/usr/share/aether/modules/sample`，Root Manager 一键安装；列表内 Enable / Disable 切换
- [x] 电源操作：`aetherctl soft-reboot`（aetherd 杀 desktop/shell 后重新 `start_runlevel()`）、Reboot、Power off 均接入 Root Manager
- [x] 自研浏览器 **Aether Browser**（`aurora-browser`）：地址栏 + 后退/前进/刷新 + `wget`/`curl` 抓取 + 自研 HTML 解析（标题/段落/列表/链接/图片占位/实体/`<hr>`）+ 点击链接 + 滚动
- [ ] 浏览器后续：CSS 基础样式、表单输入、Cookie/本地存储、图片解码显示、JS 引擎（独立 AetherRT 脚本层）
- [ ] Firefox 移植：结论为不可行（目标环境无 GTK/X11/Wayland、无 Rust 工具链，体量超出镜像承载），改为自研浏览器
- [x] 应用文件夹（长按拖动合并）— 已在 1.0.0 完成

## 1.0.0 "Horizon" — 正式版

- [x] 桌面文件夹：启动器内拖动应用磁贴合并 / 拖入已有文件夹，文件夹磁贴 2×2 迷你图标，点击或长按打开文件夹面板，面板内点应用启动、Ungroup 解散，持久化 `/var/lib/aet/folders.db`（最多 8 个）
- [x] 浏览器起始页与书签：`b` 收藏当前页（`/var/lib/aet/browser_bookmarks.db`，最多 24 条），`h` 回起始页，书签可点击
- [x] 版本号进入 1.0 系列（0.9 → 1.0）
- [ ] 应用文件夹：自定义文件夹名、文件夹内长按移除单个应用（当前只能整体 Ungroup）

## 1.1.0 "Ion" — 手机输入与锁屏

- [x] 手机版屏幕键盘（OSK）：状态栏键盘按钮开关，QWERTY / 符号两层，Shift / Delete / Space / Enter / Hide，键入发送到前台窗口；返回键先收键盘
- [x] 锁屏：大时钟 + 日期 + 锁图标 + 点击/Enter 解锁；设置 → Navigation → Lock screen on boot（`desktop.conf` 的 `lock=1`）
- [x] 对照 Android / 主流发行版盘点缺口并补上输入与锁屏两项（见 `docs/GAPS.md`）

## 2.3.0 "Orbit"（当前）— SELinux / 运行时 / 转译器

- [x] `aetherd` 内置 `selinux_init()`：启动时把 `/etc/selinux/policy` 载入 `/sys/fs/selinux/load`，默认 permissive，`selinux=enforcing` / `selinux=0` 切换（`rootfs/etc/selinux/policy.cil` 为最小 CIL 策略源草稿）
- [ ] SELinux 编译产物 `policy` 尚未随 rootfs 发布（`secilc` 对 sidcontext 解析报错未解决；无策略时内核保持未激活）
- [x] `abcc` / `avm` 支持**全局数组**（`int wmem[4096];`，`__init__` 中 `NEWARR` 初始化），数组下标读写对全局生效
- [x] `wasm2a.py` 扩展：全局变量（global 段 + `global.get`/`global.set`）、线性内存（`i32.load` / `i32.store` / `load8` / `store8`，字寻址 4096 槽）、`select`（新增测试 `tools/tests/mem_global.wasm`）
- [ ] 真机器码 JIT 后端尚未完成（仍为 `aot` 现场编译 + 缓存，`AETHER_JIT=0` 可关）
- [ ] `java2a.py` 浮点 / 对象 / 字符串拼接尚未扩展
- [x] 代码检查：修复 `aetherd.c` `boot_has` 前向声明导致的编译错误；清理 `-Wimplicit-function-declaration`

## 2.2.0 "Nova" — proot 与容器

- [x] VNC/RFB 3.8 后端（含 Unix socket `AURORA_VNC_SOCK`）
- [x] arm64 proot rootfs（含 `.tiny.yaml`）+ Termux 一键脚本 + TUR 社区 PR
- [x] Aether 版小小容器（fork，`cdn.aether.tiny`，内置 rootfs）
- [x] Android APK 内跑真实 .axp/.asp 明确不做

## 2.1.0 "Lumen"（当前）— 语言与加密

- [x] 真中文字形（GB2312 7459 字 16×16 点阵，桌面 UTF-8 渲染）
- [x] 非对称仓库签名（RSA-2048 PKCS#1 v1.5 / SHA-256，`aet` 自写 Montgomery 验签，`tools/sign_repo.py`）
- [x] 锁屏密码（`aetherctl set-lockpass / clear-lockpass`，SHA-256）
- [x] AetherRT JIT（首次运行现场 aot 编译 + 缓存执行）
- [x] Java / WASM → Aether-C 转译器（子集，`tools/java2a.py` / `tools/wasm2a.py`）
- [x] 内核编入 SELinux LSM（无策略，未激活）
- [ ] 仍未做：硬件音频输出（用户同意跳过）、Android APK 内执行真实 .axp/.asp、SELinux 策略、JIT 手写机器码后端、转译器覆盖更多指令

## 2.0.0 "Zenith"— 补齐 1.x 路线图

- [x] DRM/KMS 后端（dumb buffer modeset，fbdev 回退）
- [x] 根盘 overlay 全盘持久化（/etc /usr /opt /root /home /var）
- [x] 多用户登录 `aurora-login`（users.conf，per-user HOME）
- [x] 仓库签名 `aet sign` + `aet update` 校验（HMAC-SHA256）
- [x] 录屏 F11、音量 0–15、设置 Network 页（Renew DHCP）
- [x] 文件夹 Rename + 文件夹内长按移出、浏览器 CSS 背景 / 表单 / cookie jar、Logs 查看器
- [ ] 仍未做（明确列出，不再含糊）：JS 引擎、真中文字形、非对称 ed25519、硬件音频输出、Android APK 内执行真实 .axp、AetherRT JIT、Java/WASM 转译、SELinux、锁屏密码

## 1.x 规划（未完成，按优先级）

- [ ] 根盘 + overlay 全盘持久化（当前仍为关键目录绑定）
- [ ] `aurora-login` 登录管理器与多用户切换
- [ ] 包签名 ed25519 + 仓库签名校验
- [ ] `aurora-desktop` DRM/KMS 后端（去掉 fbdev 依赖）
- [ ] 通知中心、音量面板、快速设置（当前亮度在设置内调）
- [ ] 中文字体与中文界面（与「全英文点阵」偏好冲突，待确认后再做）
- [ ] Android 应用执行真实 `.axp/.asp`（已决定不做，改由小小容器 / proot 真实运行）

## 0.4 "Cascade"

- [ ] AetherRT JIT（avm 内嵌执行编译）
- [ ] Java 字节码 / WebAssembly 转译到 `.abc` 的兼容层
- [x] 图形基础：`gui_open/fill/text/flush/poll/evt_a/evt_b`（0.1 起）
- [x] 图形工具包基础：`gui_button` / `gui_click_hit`（0.7.0）；输入框 / 列表控件仍待做
- [ ] 音频子系统与媒体播放器 .axp
- [x] 开发者中心（基础）：`aet init <name>` 模板脚手架（0.4.0）
- [ ] SELinux / 应用沙箱（多用户落地后再评估）

## 长期

- 图形化安装器、在线自动更新（A/B 原子更新）
- 完整的文件权限/权限弹窗（基于 appinfo 的 permissions）
- 多架构、低内存设备、虚拟机镜像（qcow2 / raw）
