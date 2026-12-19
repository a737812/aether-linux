# Aether Linux 路线图

## 0.1.0 "Aurora"（当前）

- [x] Linux 6.6 LTS x86_64 内核（Aether 配置片段）
- [x] aetherd（PID 1）+ aetherctl
- [x] aet 包管理器：`.asp` 软件包 / `.axp` 安装包、依赖、校验、离线仓库、`aet run`
- [x] AetherRT：`.abc` 字节码、`abcc` 编译器、`abcasm` 汇编器、`avm` 解释器、`aot` AOT 翻译器（abc→C→tcc→`.oat`）
- [x] Aurora Desktop：fbdev 合成器、窗口管理、面板、启动器、AGP 协议
- [x] 内置应用：终端、文件、商店、设置、编辑器、计算器、关于
- [x] 示例包：hello/fib/calculator(bytecode) + 命令行工具(software)
- [x] GitHub Actions 全量构建 + QEMU 冒烟测试 + 截图 + Release

## 0.2.0 "Aurora"（当前）

- [x] 持久化：挂载的 virtio/sata 盘首次自动 mkfs.ext2 并绑定 `/etc/aether /var/lib/aet /var/cache/aet /home`（无盘则 live）
- [x] 网络：virtio-net/e1000 驱动 + udhcpc DHCP 自动配置
- [x] 远程软件源：`aet update/remote/search/install <name|url>`，多源回退 + index sha256 校验
- [x] 官方源 `aether-linux-repo` + 极客仓库 `aether-linux-community`（PR + Actions 审核构建，Gitee 镜像）

## 0.3.0 "Aurora"（当前）

- [x] **Aether Store**（`aurora-store` 重写）：顶部 Official / Community 两个标签页；列表卡片 + 一键安装（异步 `aet install`，不卡界面）；社区页醒目恶意软件警告条；`R` 刷新仓库；触屏点击 / 拖动滚动
- [x] **手机版（Phone edition）**：顶部状态栏 + 底部三大金刚键导航栏 + 全面屏手势（边缘内滑返回、底部上滑主页、上滑停顿最近任务）；全屏窗口 + Recents 卡片；480×854 竖屏自适应启动器（4 列网格）；`aether.mobile=1` 或 GRUB Phone 菜单项启用
- [x] **只读 /system 系统区**：预装应用与核心组件装入 `/system/bin` 并生成 `manifest.sha256`；aetherd 启动时只读挂载（外部 `/dev/vdc` 优先，否则 bind+remount,ro）；`/usr/bin` 仅保留符号链接
- [x] 源码标签化：`repo.conf` 支持 `official <url>` / `community <url>`，`aet` 兼容旧的无标签行
- [x] 多架构：aarch64（arm64）交叉构建 workflow + QEMU 冒烟（`docs/ARM64.md`）
- [x] Android 应用（APK）：一个 APK 可启动手机版 / 电脑版，内置应用仓库（真实索引 + sha256 校验 + 一键安装）（`docs/ANDROID.md`）
- [x] 修复：`aetherctl status` 字面量 `\n`、motd 按 runlevel 生成、`services.conf` 启用 syslog 服务并由 aetherd 监管重启、`os-release` 去掉非标准 `ID_LIKE`、应用安装后启动器自动刷新
- [ ] **SELinux**：评估后默认不启用 —— 仍是单用户 root、initramfs 启动、无 libselinux/策略工具链，开启成本远高于收益；目前用「只读 /system + aet 只写用户区 + 权限最小化」达成同等隔离。等引入多用户/服务账户或应用权限沙箱时再启用（内核已可随时加 `CONFIG_SECURITY_SELINUX`）。

## 0.3 后续（Boreal）

- [ ] 根盘 + overlay 全盘持久化（当前为关键目录绑定）
- [ ] `aurora-login` 登录管理器与多用户切换
- [ ] 中文字体（子集化点阵/矢量）与中文界面
- [ ] 包签名 ed25519 + 仓库签名校验
- [ ] `aurora-desktop` DRM/KMS 后端（去掉 fbdev 依赖）
- [ ] 通知中心、音量/亮度面板、截图快捷键
- [ ] Android 应用执行真实 `.axp/.asp`（嵌入 avm 或 WebAssembly 版运行时）

## 0.4 "Cascade"

- [ ] AetherRT JIT（avm 内嵌执行编译）
- [ ] Java 字节码 / WebAssembly 转译到 `.abc` 的兼容层
- [ ] 图形工具包（按钮/输入框/列表控件库，供 .axp 使用）
- [ ] 音频子系统与媒体播放器 .axp
- [ ] 开发者中心：SDK、示例包模板、`aet init`
- [ ] SELinux / 应用沙箱（多用户落地后再评估）

## 长期

- 图形化安装器、在线自动更新（A/B 原子更新）
- 完整的文件权限/权限弹窗（基于 appinfo 的 permissions）
- 多架构、低内存设备、虚拟机镜像（qcow2 / raw）
