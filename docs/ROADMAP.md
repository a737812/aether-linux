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

## 0.2 后续（Boreal）

- [ ] 根盘 + overlay 全盘持久化（当前为关键目录绑定）
- [ ] `aurora-login` 登录管理器与多用户切换
- [ ] 中文字体（子集化点阵/矢量）与中文界面
- [ ] 包签名 ed25519 + 仓库签名校验
- [ ] `aurora-desktop` Wayland/DRM 合成后端（KMS dumb buffer，去掉 fbdev 依赖）
- [ ] 网络配置工具（`aet` 远程仓库、DHCP 客户端）
- [ ] 通知中心、音量/亮度面板、截图快捷键

## 0.3 "Cascade"

- [ ] aarch64 移植（内核 + 组件）
- [ ] AetherRT JIT（avm 内嵌执行编译）
- [ ] Java 字节码 / WebAssembly 转译到 `.abc` 的兼容层
- [ ] 图形工具包（按钮/输入框/列表控件库，供 .axp 使用）
- [ ] 音频子系统与媒体播放器 .axp
- [ ] 开发者中心：SDK、示例包模板、`aet init`

## 长期

- 图形化安装器、在线自动更新（A/B 原子更新）
- 完整的文件权限/权限弹窗（基于 appinfo 的 permissions）
- 多架构、低内存设备、虚拟机镜像（qcow2 / raw）
