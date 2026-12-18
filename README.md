# Aether Linux

> **以太 Linux** — 一个从内核之上的每一层都自己写的独立 Linux 发行版。
> 目标：强大、功能多、流畅，拥有自己的桌面环境 **Aurora Desktop**，普通人和极客都能用。

```
        _______________
       /               \
      |    ∞  AETHER   |      深空藏蓝 #0b1026
      |      LINUX    |      极光 青#7df9ff → 蓝#5b8cff → 紫#b66bff
       \_______________/
```

## 它是什么

| 层 | 组件 | 说明 |
|---|---|---|
| 内核 | Linux 6.6 LTS (x86_64) | 主线内核 + Aether 配置片段（fbdev/DRM bochs、evdev、squashfs、virtio） |
| 用户态基座 | BusyBox（静态） | 基础 POSIX 工具；其余关键组件全部自研 |
| init | **aetherd** (PID 1) | 挂载、设备、服务监管、runlevel、Unix socket 控制面 + **aetherctl** |
| 包管理器 | **aet** | 原子安装/卸载/依赖解析/本地仓库/构建工具 |
| 包格式 | **.asp** 软件包 · **.axp** 安装包 | 类似 `.apk` 的 ZIP 容器，带元数据、图标、桌面入口、校验清单 |
| 运行时 | **AetherRT**（类 ART） | 自研 `.abc` 字节码 · `abcc` 编译器 · `avm` 解释器 · `aot` AOT 翻译器（abc→C→tcc→原生 ELF `.oat`） |
| 桌面 | **Aurora Desktop**（极光桌面） | 自研 fbdev 合成器/窗口管理器/面板/启动器 + AGP 图形协议 + 内置应用 |
| 应用 | 终端、文件、商店、设置、编辑器、计算器、关于 | 既可以是原生 ELF 安装包，也可以是字节码安装包 |
| 持久化 | 挂载的 virtio/sata 磁盘自动格式化为 ext2 并绑定 `/etc/aether`、`/var/lib/aet`、`/var/cache/aet`、`/home` | 无盘则为 live 内存运行 |
| 网络 | 内核 virtio-net/e1000 驱动 + busybox `udhcpc`（`/etc/aether/net-start.sh`） | DHCP 自动配置 `eth0` |
| 远程源 | `aet update / remote / search / install <name|url>`，多源回退 + sha256 强制校验 | 官方源 + 极客仓库（GitHub / Gitee 双源） |

## 两种包，一个容器

- **软件包 `.asp`** — *Aether Software Package*：系统组件、库、运行时、命令行工具。装进系统根，可被依赖。`aet install foo.asp`
- **安装包 `.axp`** — *Aether eXecutable Package*：面向用户的应用（类似 Android APK）。带 `aether.appinfo`、图标、桌面入口、权限声明，安装后出现在 Aurora 桌面启动器中。`aet install bar.axp`
  - `mode=native`：包内是原生 ELF
  - `mode=bytecode`：包内是 `.abc` 字节码，安装时由 `aot` 翻译成原生 `.oat`（类 ART 的 dex2oat），没有编译器时由 `avm` 直接解释执行

## 软件源与仓库

- 官方源：https://github.com/a737812/aether-linux-repo （Gitee 镜像：https://gitee.com/geeksy/aether-linux-repo）
- 极客仓库（PR 提交源码，GitHub Actions 自动审核构建，发布到 `dist` 分支；已作为默认源写入 `/etc/aether/repo.conf`）：https://github.com/a737812/aether-linux-community · https://gitee.com/geeksy/aether-linux-community
- 说明：`docs/REPOSITORIES.md`

```sh
aet remote          # 查看远程源
aet update          # 拉取索引
aet search          # 本地 + 远程包
aet install fib     # 远程拉包（sha256 校验 → AOT → 安装）
```

## 快速开始

```bash
# 在 GitHub Actions 里自动构建：内核 + BusyBox + tcc + 自研组件 + 示例包 + ISO + QEMU 冒烟测试
git push  # 或 Actions 页面手动 Run workflow

# 本地运行构建出的镜像
qemu-system-x86_64 -m 512 -cdrom aether-linux-0.2.0-x86_64.iso
```

启动后进入 **Aurora Desktop**。极客可以在 GRUB 菜单选 *Aether Linux (shell)* 直接进 `runlevel=shell`，
或在终端里运行 `aetherctl status` / `aet list` / `abcc --help`。

## 仓库结构

```
docs/       架构、包格式、字节码规范、桌面设计、路线图
system/     自研核心源码（C）
  init/       aetherd, aetherctl
  aet/        aet 包管理器 + zip/sha256
  runtime/    aetrt 运行时库, avm 解释器, aot AOT 翻译器, abcc 编译器, abcasm 汇编器
  aurora/     Aurora Desktop 合成器 + AGP 协议客户端 + 内置应用
  common/     AGP 协议头、8x16 字体、通用工具
rootfs/     根文件系统骨架（/etc/aether 配置、默认用户）
packages/   内置示例包源码（.asp / .axp）
scripts/    构建脚本（内核、busybox、tcc、rootfs、ISO）
.github/    CI：构建 + QEMU 冒烟测试 + Release
```

## 设计原则

1. **自研优先，但不重复造轮子到无法使用**：init、包管理、运行时、桌面全部自研；内核用主线 Linux，基础 POSIX 命令用 BusyBox。
2. **普通人与极客共用一套系统**：普通人有图形桌面 + 应用商店 + 一键安装；极客有 shell runlevel、字节码编译器、AOT、`aetherctl`、`aet build`。
3. **软件包是系统的一部分，安装包是用户的资产**：`.asp` 面向依赖与系统组件，`.axp` 面向桌面应用，可签名、可校验。
4. **一切可复现**：全部在 GitHub Actions 从源码构建，产出 ISO 与示例包。

版本：**0.2.0 "Aurora"** · 许可：Apache-2.0
