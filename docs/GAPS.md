# Aether Linux 缺口对照：Android · 主流发行版

> 目标：**只补缺点，只学他们好的地方，不学坏的。**
> 不学 Android 的预装广告 / 行为遥测 / 封闭组件；不学传统发行版的分裂包体系、臃肿依赖、默认不友好的桌面。
> 当前版本 **2.8.0 "Vega"**（详见 `docs/ROADMAP.md`）。

## 已补齐的长处（Aether 已具备）

| 能力 | Android | 主流 Linux 发行版 | Aether Linux |
|---|---|---|---|
| 自研 init / 服务监管 | ✓ init | systemd / openrc | ✓ `aetherd` + `aetherctl`（服务监管、runlevel、soft-reboot、模块） |
| 包管理 + 仓库 | Play Store / APK | apt / dnf / pacman | ✓ `aet`（`.asp` / `.axp`）+ 官方/社区双仓库 |
| 包 / 仓库签名 | APK v2/v3 | 仓库签名 | ✓ **2.6.1** 仅 RSA-2048 PKCS#1 v1.5 / SHA-256 验签（HMAC 分支已删除）；`aet install` 强制包签名（`<pkg>.sig`，开发开关 `AETHER_ALLOW_UNSIGNED=1`）；`aet ab` 镜像验签 + 路径穿越检查；**私钥不在仓库**（CI secret `AETHER_REPO_PRIVATE_PEM`） |
| 应用运行时 | ART | 原生 ELF | ✓ 原生 + 自研 **AetherRT**（`.abc` / `avm` 解释器 + **x86_64 与 ARM64 机器码 JIT** / `aot` / `abcc` / `abcasm`） |
| 字节码 JIT | ART JIT/AOT | — | ✓ **2.5.0** 函数级原生 x86_64 JIT（`jit_x64.c`）+ **ARM64 JIT**（`jit_arm64.c`，`test_jit_arm64.sh` 在 qemu-aarch64 验证），安装期 `aot` 保留；两个架构能力一致 |
| 多语言兼容层 | Kotlin/JVM、NDK | — | ✓ **2.5.0** Java `.class` 转译（浮点/对象/StringBuilder/拼接/位运算）与 WASM 转译（字节内存/data/全局/完整控制流） |
| 桌面环境 | launcher | GNOME / KDE / … | ✓ 自研 **Aurora Desktop**（合成器 + WM + 面板 + 启动器 + 控制中心） |
| 显示后端 | SurfaceFlinger / DRM | DRM/KMS | ✓ **2.0.0** DRM/KMS（dumb buffer），fbdev 回退；**2.3.0** VNC/RFB 3.8 远程显示 |
| 手机适配 | 原生 | Phosh / Plasma Mobile | ✓ Phone edition：竖屏、三键 + 全面屏手势、OSK、锁屏 |
| 应用沙箱 + 权限 | ✓ 每应用 UID | Flatpak / 可选 | ✓ 每应用 UID（10000+）+ 首次启动权限弹窗 + `permissions.db` |
| SELinux LSM | ✓ | ✓ | ✓ **2.8.0** 6 域策略（kernel_t/init_t/desktop_t/shell_t/app_t/unconfined_t）+ aetherd/desktop 自动切域 + 沙箱应用 `app_t` 切域 + `file_contexts` 递归打标 + **默认 enforcing**（`selinux=permissive` 放宽，`selinux=0` 关闭）；控制套接字按 `SO_PEERCRED` + 登录会话 uid 鉴权；aetherd seccomp-BPF + 能力 bounding set 收窄 |
| Bootloader 锁 | ✓ | Secure Boot | ✓ 默认 LOCKED，官方解锁保数据，篡改擦数据 |
| Root 管理 | 不开放 | sudo | ✓ Root Manager：按应用授权 root、模块系统、软重启/重启/关机 |
| 应用商店 | ✓ | 各自图形商店 | ✓ Aether Store（Official / Community + 恶意软件提示 + 一键卸载） |
| 安装包界面 | 系统安装器 | debconf / 图形安装器 | ✓ **2.5.0** 图形化系统安装器 `aurora-sysinstall`（选盘/二次确认/复制 rootfs/引导器尽力安装）+ 隐藏 Package Installer + Open with + 同意页 + 错误报告 |
| 应用文件夹 | ✓ | GNOME 文件夹 | ✓ 拖动合并 / 面板 / Ungroup / 重命名 / 移出 / 持久化 |
| 最近任务 | ✓ | ✓ | ✓ Recents + Clear all |
| 控制中心 / 通知 | ✓ | ✓ | ✓ 亮度 / 8 磁贴 / 通知历史 / 勿扰 |
| 系统更新 | ✓ OTA | ✓ | ✓ 设置内一键检查 + 安装（`aet update && aet upgrade`）；**2.5.0** A/B 双槽在线更新（`aet ab apply/rollback/switch`，aetherd 启动切换 + 连续失败自动回滚） |
| 多用户 / 登录 | ✓ | ✓ | ✓ **2.0.0** `aurora-login`（多用户、per-user HOME、自动登录倒计时） |
| 全盘持久化 | ✓ | ✓ | ✓ **2.0.0** overlayfs `/etc /usr /opt /root /home /var` + 持久化盘自动格式化 |
| 锁屏 | ✓ | 登录管理器 | ✓ **1.1.0/2.1.0** 大时钟锁屏 + SHA-256 锁屏密码 |
| 屏幕键盘（手机） | ✓ | 需输入法框架 | ✓ **1.1.0** 状态栏开关 OSK（QWERTY / 符号 / Shift / Del / Space / Enter） |
| 中文字形 | ✓ | 取决于字体包 | ✓ **2.1.0** 7459 字 GB2312 16×16 点阵，UTF-8 渲染 |
| 截图 / 录屏 | ✓ | ✓ | ✓ F12/SysRq 截图；**2.0.0** F11 录屏（PPM 帧序列） |
| 网络 | ✓ | ✓ | ✓ virtio-net/e1000 + udhcpc；设置 Network 页可编辑静态 IP / 掩码 / 网关 / DNS / Wi-Fi SSID+密码并保存 `/etc/aether/net.conf`（DHCP/静态/Wi-Fi） |
| 日志诊断 | adb logcat | dmesg / journal | ✓ `aetherctl` + `/var/log/*` + **2.0.0** 日志查看器 |
| 自研浏览器 | Chrome | Firefox / … | ✓ Aether Browser（自研引擎：HTML/CSS 标签+类+内联样式、flex/grid 文本列近似、BMP/PPM/PNG/JPEG 图片解码渲染、JS 子集含对象/数组/最小 DOM、表单、cookie jar、书签） |
| 音频输出 | AudioFlinger / PipeWire | ALSA / PipeWire | ✓ **2.5.0** 内核 ALSA（HDA/SoC/USB）+ `aurora-audio` 原始 ioctl 播放，按系统音量缩放，设置页试听 |
| GUI 控件库 | 系统控件 | GTK/Qt | ✓ 字节码原生按钮 + 输入框 `gui_input` + 列表 `gui_list`/`gui_list_item` |
| 容器 / 跨平台体验 | — | 各种容器 | ✓ **2.3.0** arm64 proot rootfs、Termux 一键脚本、TUR 社区包、Aether 版小小容器 |
| 共享账户（2.7.0） | `aether.appinfo` 的 `shared_user=<name>`：同包名前缀 + 同签名密钥的应用共享同一沙箱 UID、私有目录 `/home/aether/.apps/shared/<name>` 与组权限（`shared:<name>`）；`shared.db` / `sigfp.db` 强制校验，卸载自动清理 | 2.7.0 |
| 应用 UID 池（2.7.0） | 10000..59999 共 50000 个：安装时最小空闲分配、卸载回收、耗尽拒绝安装/启动（不回退 uid 0）；`uid-alloc` 为旧包补发 | 2.7.0 |
| aetherd 特权作业（2.7.0） | 桌面用户经 socket 执行 uninstall/install/pkg-install/repo-update/repo-upgrade/ab-*/clear-data/uid-alloc/app-launch/sysinstall/mod-*/net-save/net-apply/perms-reset/clear-cache | 2.7.0 |
| 应用详情与长按卸载（2.7.0） | App info：版本/大小/UID/账户/数据目录 + Clear data + Grant/Revoke + Uninstall；长按菜单卸载修复（走 aetherd） | 2.7.0 |
| 开发者选项（2.7.0） | 设置新增 Developer options：SELinux/UID 池/已装包/A-B/根分区、USB 调试与布局边界开关、重置权限、清缓存、导出日志 | 2.7.0 |

| 控制面会话鉴权（2.8.0） | 套接字 0666 本地 IPC + `SO_PEERCRED`：仅 root 或 `/run/aether-login.uid` 记录的当前登录会话 uid 可执行特权命令；登录界面出现即清除会话 | 2.8.0 |
| aetherd 沙箱强化（2.8.0） | seccomp-BPF 拒绝 30 个危险 syscall（继承到所有子进程）+ capability bounding set 丢弃 10 个高危能力；`aetherd --harden-test` | 2.8.0 |
| SELinux enforcing（2.8.0） | 默认 enforcing；`file_contexts` glob 递归打标 `/system`；外部 /system rw→打标→ro；app_t 切域；桌面/壳 → init_t IPC 规则；QEMU 冒烟断言无 AVC 拒绝 | 2.8.0 |
| 浏览器 JS/DOM/事件（2.8.0） | class/继承/箭头/函数值/try-catch/switch/do-while/for-of/模板字符串/JSON、动态 DOM（createElement/appendChild/querySelectorAll）、addEventListener/onclick + click 分派、setTimeout/setInterval | 2.8.0 |
| 图片 / CSS（2.8.0） | GIF87a/89a（LZW、透明、隔行）；CSS `@media (max-width/min-width)` | 2.8.0 |

## 仍未覆盖的缺口（如实列出）

| 缺口 | Android / 发行版做法 | Aether 现状 | 说明 |
|---|---|---|---|
| SELinux 文件级标签 | file_contexts + setfiles，按路径分型 | **2.8.0** `file_contexts` 的 glob 规则由 aetherd `selinux_label_tree()` 递归应用到整个 `/system`（外部 `/system` 先 rw 打标再 remount ro），外部 rw 挂载下运行时打标成功；默认 enforcing 并接入 QEMU 冒烟测试（断言无 `avc: denied`） | 只读介质（ISO 里只读 /system 分区）无法写 xattr 时仍保持 unlabeled_t（靠域+能力规则隔离） |
| 浏览器 JS 完整性 | 完整 ECMAScript + DOM | **2.8.0** class/extends/super/static、箭头与函数表达式、一等函数值、try/catch/finally/throw、switch、do..while、for..of、模板字符串、JSON、Object/Array/String/Number/Math 方法；持久上下文 + createElement/appendChild/removeChild/querySelectorAll + addEventListener/onclick + click 事件分派 + setTimeout/setInterval | 无正则表达式 / Promise / async / 闭包 / 原型链修改 / module |
| CSS 布局完整性 | Flex/Grid/定位/媒体查询 | **2.8.0** `.class` 选择器、`display:flex/grid` 等宽文本列近似、`@media (max-width/min-width)` 按窗口宽度求值 | 文本结构布局：无像素级几何、`flex-wrap`/`justify-content`/`align-items`/`position`/`display:none` |
| 图片格式 | WebP/GIF/AVIF/JPEG | **2.8.0** 增加 **GIF87a/89a**（LZW、全局/局部调色板、透明、隔行，首帧）；连同 BMP/PPM/PNG/JPEG baseline | 不支持 progressive JPEG / CMYK / 12-bit；无 WebP/AVIF/动画 GIF |
| float/double 精确 IEEE 语义 | 硬件 FPU | Java 转译用 1e-6 定点 | 后续迭代（可接 AetherRT 浮点类型） |
| 安装器引导器 | grub/systemd-boot | 有 extlinux/grub 时自动安装，否则仅拷贝内核到 /boot | 取决于 live 环境工具 |
| 硬件 Wi-Fi 驱动 | 厂商/内核驱动 | **2.6.0** 内核配置已启用 cfg80211/mac80211 + 常见 USB/PCI 驱动（rtl8xxxu/rtw88/mt7601u/ath9k_htc，arm64 另含 brcmfmac + USB 控制器）；用户态 wpa_supplicant/iw | 固件文件（/lib/firmware）与手机 SoC 内嵌 Wi-Fi 驱动取决于内核配置与目标机型 |
| Android APK 内运行真实 `.axp/.asp` | — | 改由小小容器 Aether 版 / Termux proot 真实运行 | **明确不做** |
| 安全审计遗留（2.8.0 后如实保留） | polkit / 内核强制 / 统一权限服务 | S1–S6、H1–H4、M3/M7/M8/M9 + 2.8.0（控制套接字本地 IPC + 会话级 `SO_PEERCRED` 管理员、aetherd seccomp-BPF + 能力收窄、SELinux 默认 enforcing + 递归打标、沙箱应用 app_t 切域、Bootloader 状态 SHA-256）；仍存在：SELinux 策略为按域粗粒度白名单（非细粒度类型强制）、Bootloader 锁校验在用户态 + 文件系统内 SHA-256（无硬件安全启动/TPM）、单机单会话信任模型（登录会话用户可管理本机）、只读介质上的 /system 无法运行时打标 | 后续迭代 |

## 明确不学的

- 预装商业应用 / 广告 / 行为遥测 / 账号绑定
- 不可卸载的系统应用
- 强制在线激活或云端依赖
- 分裂且互不兼容的包格式（Aether 只有 `.asp` + `.axp`）
- 默认臃肿的后台服务与依赖树
