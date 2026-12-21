# Aether Linux 缺口对照：Android · 主流发行版

> 目标：**只补缺点，只学他们好的地方，不学坏的。**
> 不学 Android 的预装广告 / 行为遥测 / 封闭组件；不学传统发行版的分裂包体系、臃肿依赖、默认不友好的桌面。

## 已补齐的长处（Aether 已具备）

| 能力 | Android | 主流 Linux 发行版 | Aether Linux |
|---|---|---|---|
| 自研 init / 服务监管 | ✓ init | systemd / openrc | ✓ `aetherd` + `aetherctl` |
| 包管理 + 仓库 | Play Store / APK | apt / dnf / pacman | ✓ `aet`（`.asp` 软件包 / `.axp` 安装包）+ 官方/社区双仓库 |
| 应用运行时 | ART | 原生 ELF | ✓ 原生 + 自研 **AetherRT**（`.abc` / `avm` / `aot` / `abcc`） |
| 桌面环境 | launcher | GNOME / KDE / … | ✓ 自研 **Aurora Desktop**（合成器 + WM + 面板 + 启动器） |
| 手机适配 | 原生 | Phosh / Plasma Mobile | ✓ Phone edition：三键 + 全面屏手势 + 竖屏布局 |
| 应用沙箱 + 权限 | ✓ 每应用 UID | Flatpak / 可选 | ✓ 每应用 UID（10000+）+ 首次启动权限弹窗 + `permissions.db` |
| 应用商店 | ✓ | 各自图形商店 | ✓ Aether Store（Official / Community + 恶意软件提示） |
| 安装包界面 | 系统安装器 | debconf / 图形安装器 | ✓ 隐藏 Package Installer + Open with + 同意页 + 错误报告 |
| 应用文件夹 | ✓ | GNOME 文件夹 | ✓ 1.0 启动器文件夹（拖动合并 / 解散 / 持久化） |
| 最近任务 | ✓ | ✓ | ✓ Recents + Clear all |
| 控制中心 / 通知 | ✓ | ✓ | ✓ 亮度 / 8 磁贴 / 通知历史 / 勿扰 |
| 系统更新 | ✓ OTA | ✓ | ✓ 设置内一键检查 + 安装（`aet update && aet upgrade`） |
| 权限提权管理 | 无（不 root） | sudo | ✓ **Root Manager**：按应用授权 root、模块系统、软重启/重启/关机 |
| Bootloader 锁 | ✓ | Secure Boot | ✓ 默认 LOCKED，官方解锁保数据，篡改擦数据 |
| 屏幕键盘（手机） | ✓ | 需装输入法框架 | ✓ **1.1.0** 状态栏开关 OSK：QWERTY / 符号 / Shift / Del / Space / Enter |
| 多用户 / 登录 | ✓ | ✓ | ✓ **2.0.0** `aurora-login` |
| 全盘 overlay 持久化 | ✓ | ✓ | ✓ **2.0.0** overlayfs /etc /usr /opt /root /home /var |
| 显示后端 DRM/KMS | ✓ | ✓ | ✓ **2.0.0** 直连 /dev/dri/card0 dumb buffer |
| 包/仓库签名 | ✓ | ✓ | ✓ **2.0.0** HMAC-SHA256 仓库签名校验 |
| 录屏 / 音量 / 网络页 / 日志 | ✓ | ✓ | ✓ **2.0.0** |
| 锁屏 | ✓ | 登录管理器 | ✓ **1.1.0** 大时钟 + 日期 + 点击解锁（设置可开关） |
| 截图 | ✓ | ✓ | ✓ F12 / SysRq / 控制中心磁贴 |
| 自研浏览器 | Chrome | Firefox / … | ✓ Aether Browser（自研 HTML 文本引擎 + 书签） |

## 还没补的缺点（写入 ROADMAP，继续迭代）

| 缺口 | Android / 发行版做法 | Aether 现状 | 计划 |
|---|---|---|---|
| 多用户 / 登录会话 | Android 多用户；Linux 登录管理器 | 单用户 `aether` | 1.x：`aurora-login` |
| 全盘 overlay 持久化 | 系统分区读写 + OTA 双槽 | 仅关键目录绑定持久化 | 1.x：根盘 + overlay |
| 包签名 | APK v2/v3 签名 | 仅 sha256 校验 | 1.x：ed25519 签名 + 仓库签名 |
| 显示后端 | DRM/KMS + 合成器 | fbdev（QEMU 足够） | 1.x：DRM/KMS 后端 |
| 音频 / 音量 | AudioFlinger / PipeWire | 无音频子系统 | 1.x：极简音频 + 音量面板 |
| 录屏 | ✓ | 仅截图 | 1.x |
| 网络设置 GUI | 系统设置 | 仅 `udhcpc` 自动 DHCP | 1.x 设置页加 Wi-Fi/静态 IP |
| 浏览器引擎能力 | JS / CSS / 图片 | 纯文本结构渲染 | 1.x：CSS 基础 / 表单 / Cookie / 图片解码 / JS 层 |
| 开发者工具 | adb logcat | dmesg / journal | `aetherctl` + `/var/log/*`；1.x 加日志查看器 |
| 中文字体 | ✓ | 无（偏好全英文点阵） | ✓ **2.1.0** 7459 字 GB2312 点阵 |
| Android 应用跑真实 `.axp` | — | 改由小小容器 Aether 版 / Termux proot 真实运行 | 不做 |

## 明确不学的

- 预装商业应用 / 广告 / 行为遥测 / 账号绑定
- 不可卸载的系统应用
- 强制在线激活或云端依赖
- 分裂且互不兼容的包格式（Aether 只有 `.asp` + `.axp`）
- 默认臃肿的后台服务与依赖树
