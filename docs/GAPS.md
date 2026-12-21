# Aether Linux 缺口对照：Android · 主流发行版

> 目标：**只补缺点，只学他们好的地方，不学坏的。**
> 不学 Android 的预装广告 / 行为遥测 / 封闭组件；不学传统发行版的分裂包体系、臃肿依赖、默认不友好的桌面。
> 当前版本 **2.4.0 "Pulsar"**（详见 `docs/ROADMAP.md`）。

## 已补齐的长处（Aether 已具备）

| 能力 | Android | 主流 Linux 发行版 | Aether Linux |
|---|---|---|---|
| 自研 init / 服务监管 | ✓ init | systemd / openrc | ✓ `aetherd` + `aetherctl`（服务监管、runlevel、soft-reboot、模块） |
| 包管理 + 仓库 | Play Store / APK | apt / dnf / pacman | ✓ `aet`（`.asp` / `.axp`）+ 官方/社区双仓库 |
| 包 / 仓库签名 | APK v2/v3 | 仓库签名 | ✓ **2.1.0/2.4.0** RSA-2048 PKCS#1 v1.5 / SHA-256 验签（兼容旧 HMAC） |
| 应用运行时 | ART | 原生 ELF | ✓ 原生 + 自研 **AetherRT**（`.abc` / `avm` 解释器 + **x86_64 机器码 JIT** / `aot` / `abcc` / `abcasm`） |
| 字节码 JIT | ART JIT/AOT | — | ✓ **2.4.0** 函数级原生 x86_64 JIT（`jit_x64.c`），安装期 `aot` 保留 |
| 多语言兼容层 | Kotlin/JVM、NDK | — | ✓ **2.4.0** Java `.class` 转译（浮点/对象/StringBuilder/拼接/位运算）与 WASM 转译（字节内存/data/全局/完整控制流） |
| 桌面环境 | launcher | GNOME / KDE / … | ✓ 自研 **Aurora Desktop**（合成器 + WM + 面板 + 启动器 + 控制中心） |
| 显示后端 | SurfaceFlinger / DRM | DRM/KMS | ✓ **2.0.0** DRM/KMS（dumb buffer），fbdev 回退；**2.3.0** VNC/RFB 3.8 远程显示 |
| 手机适配 | 原生 | Phosh / Plasma Mobile | ✓ Phone edition：竖屏、三键 + 全面屏手势、OSK、锁屏 |
| 应用沙箱 + 权限 | ✓ 每应用 UID | Flatpak / 可选 | ✓ 每应用 UID（10000+）+ 首次启动权限弹窗 + `permissions.db` |
| SELinux LSM | ✓ | ✓ | ✓ **2.4.0** 内核 LSM + 最小策略加载（默认 permissive，`selinux=enforcing` 强制，`selinux=0` 关闭） |
| Bootloader 锁 | ✓ | Secure Boot | ✓ 默认 LOCKED，官方解锁保数据，篡改擦数据 |
| Root 管理 | 不开放 | sudo | ✓ Root Manager：按应用授权 root、模块系统、软重启/重启/关机 |
| 应用商店 | ✓ | 各自图形商店 | ✓ Aether Store（Official / Community + 恶意软件提示 + 一键卸载） |
| 安装包界面 | 系统安装器 | debconf / 图形安装器 | ✓ 隐藏 Package Installer + Open with + 同意页 + 错误报告 |
| 应用文件夹 | ✓ | GNOME 文件夹 | ✓ 拖动合并 / 面板 / Ungroup / 重命名 / 移出 / 持久化 |
| 最近任务 | ✓ | ✓ | ✓ Recents + Clear all |
| 控制中心 / 通知 | ✓ | ✓ | ✓ 亮度 / 8 磁贴 / 通知历史 / 勿扰 |
| 系统更新 | ✓ OTA | ✓ | ✓ 设置内一键检查 + 安装（`aet update && aet upgrade`） |
| 多用户 / 登录 | ✓ | ✓ | ✓ **2.0.0** `aurora-login`（多用户、per-user HOME、自动登录倒计时） |
| 全盘持久化 | ✓ | ✓ | ✓ **2.0.0** overlayfs `/etc /usr /opt /root /home /var` + 持久化盘自动格式化 |
| 锁屏 | ✓ | 登录管理器 | ✓ **1.1.0/2.1.0** 大时钟锁屏 + SHA-256 锁屏密码 |
| 屏幕键盘（手机） | ✓ | 需输入法框架 | ✓ **1.1.0** 状态栏开关 OSK（QWERTY / 符号 / Shift / Del / Space / Enter） |
| 中文字形 | ✓ | 取决于字体包 | ✓ **2.1.0** 7459 字 GB2312 16×16 点阵，UTF-8 渲染 |
| 截图 / 录屏 | ✓ | ✓ | ✓ F12/SysRq 截图；**2.0.0** F11 录屏（PPM 帧序列） |
| 网络 | ✓ | ✓ | ✓ virtio-net/e1000 + udhcpc；设置 Network 页（接口/链路/网关/Renew DHCP） |
| 日志诊断 | adb logcat | dmesg / journal | ✓ `aetherctl` + `/var/log/*` + **2.0.0** 日志查看器 |
| 自研浏览器 | Chrome | Firefox / … | ✓ Aether Browser（自研 HTML 文本渲染 + 书签 + CSS 背景 + 表单 + cookie jar） |
| 容器 / 跨平台体验 | — | 各种容器 | ✓ **2.3.0** arm64 proot rootfs、Termux 一键脚本、TUR 社区包、Aether 版小小容器 |

## 仍未覆盖的缺口（如实列出）

| 缺口 | Android / 发行版做法 | Aether 现状 | 说明 |
|---|---|---|---|
| 硬件音频输出 | AudioFlinger / PipeWire | 无音频输出驱动 | **明确跳过**（用户确认）；音量设置项保留 |
| 浏览器 JS 引擎 / 内嵌图片 | 完整浏览器引擎 | 文本结构 + 基础 CSS/表单/Cookie | 后续迭代 |
| Wi-Fi / 静态 IP 图形设置 | 系统设置 | 自动 DHCP + Network 状态页 | 后续迭代 |
| GUI 输入框 / 列表控件 | 原生控件 | 按钮 + 点击命中 + 自绘 | 后续迭代 |
| arm64 机器码 JIT | ART 全架构 | JIT 仅 x86_64，arm64 走解释器 | 后续迭代 |
| 细粒度 SELinux 域策略 | 大量域 + 沙箱 | 最小允许策略（permissive 默认） | 当前保证策略可加载与强制模式可用，域细分后续迭代 |
| 图形化安装器 / A/B OTA | 系统 OTA | CLI/ISO live + 一键更新 | 后续迭代 |
| float/double 精确 IEEE 语义 | 硬件 FPU | Java 转译用 1e-6 定点 | 后续迭代（可接 AetherRT 浮点类型） |
| Android APK 内运行真实 `.axp/.asp` | — | 改由小小容器 Aether 版 / Termux proot 真实运行 | **明确不做** |

## 明确不学的

- 预装商业应用 / 广告 / 行为遥测 / 账号绑定
- 不可卸载的系统应用
- 强制在线激活或云端依赖
- 分裂且互不兼容的包格式（Aether 只有 `.asp` + `.axp`）
- 默认臃肿的后台服务与依赖树
