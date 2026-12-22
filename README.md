# Aether Linux

> **以太 Linux** — 一个从内核之上的每一层都自己写的独立 Linux 发行版：自研 init、包管理器、类 ART 运行时、桌面环境 **Aurora Desktop**、手机版、浏览器。强大、功能多、流畅，普通人和极客都能用。

[![Build](https://github.com/a737812/aether-linux/actions/workflows/build.yml/badge.svg)](https://github.com/a737812/aether-linux/actions/workflows/build.yml)
[![arm64](https://github.com/a737812/aether-linux/actions/workflows/arm64.yml/badge.svg)](https://github.com/a737812/aether-linux/actions/workflows/arm64.yml)
[![Android APK](https://github.com/a737812/aether-linux/actions/workflows/android.yml/badge.svg)](https://github.com/a737812/aether-linux/actions/workflows/android.yml)
[![Release](https://img.shields.io/github/v/release/a737812/aether-linux?color=5b8cff)](https://github.com/a737812/aether-linux/releases/latest)
[![License](https://img.shields.io/badge/license-Apache--2.0-7df9ff)](LICENSE)
![Arch](https://img.shields.io/badge/x86__64%20%7C%20aarch64%20%7C%20Android-1b2450)
![From scratch](https://img.shields.io/badge/userland-from%20scratch-b66bff)

**[官网 / Landing page](https://a737812.github.io/aether-linux/)** · **[下载 Releases](https://github.com/a737812/aether-linux/releases/latest)** · **[Gitee 镜像](https://gitee.com/geeksy/aether-linux)** · **[缺口对照 GAPS](docs/GAPS.md)** · **[路线图 ROADMAP](docs/ROADMAP.md)** · **[贡献指南 CONTRIBUTING](CONTRIBUTING.md)**

| Desktop | Phone edition | Aether Store | Root Manager |
|---|---|---|---|
| ![desktop](https://github.com/a737812/aether-linux/releases/download/v2.8.0/desktop.png) | ![phone](https://github.com/a737812/aether-linux/releases/download/v2.8.0/mobile.png) | ![store](https://github.com/a737812/aether-linux/releases/download/v2.8.0/store-phone.png) | ![settings](https://github.com/a737812/aether-linux/releases/download/v2.8.0/settings-phone.png) |

**60 秒体验**：

```bash
qemu-system-x86_64 -m 512 -cdrom aether-linux-2.8.0-x86_64.iso
# 带持久化盘（首次自动格式化 ext2）
qemu-system-x86_64 -m 512 -cdrom aether-linux-2.8.0-x86_64.iso -drive file=aether.img,format=raw,if=virtio
```

**为什么是 Aether**：没有预装广告 / 遥测 / 账号绑定 / 不可卸载应用；用户态每一层都是本仓库的 C 代码（约 1.5 万行）；
全部通过 GitHub Actions 从源码构建内核 + BusyBox + TinyCC + 自研组件 + 示例包 + ISO + QEMU 冒烟测试 + 自动 Release + aarch64 + Android APK。

**我们和 Android / 主流发行版差在哪、补了什么**：见 [`docs/GAPS.md`](docs/GAPS.md)。

## 它是什么

| 层 | 组件 | 说明 |
|---|---|---|
| 内核 | Linux 6.6 LTS (x86_64 · aarch64) | 主线内核 + Aether 配置片段（fbdev/DRM、evdev、virtio、ext4） |
| 用户态基座 | BusyBox（静态） | 基础 POSIX 工具；其余关键组件全部自研 |
| init | **aetherd** (PID 1) | 挂载、设备、服务监管（`/etc/aether/services.conf`）、runlevel、Unix socket 控制面 + **aetherctl** |
| 包管理器 | **aet** | 原子安装/卸载/依赖解析/本地仓库/远程源/构建工具 |
| 包格式 | **.asp** 软件包 · **.axp** 安装包 | 类似 `.apk` 的 ZIP 容器，带元数据、图标、桌面入口、校验清单 |
| 运行时 | **AetherRT**（类 ART） | 自研 `.abc` 字节码 · `abcc` 编译器 · `avm` 解释器 · `aot` AOT 翻译器（abc→C→tcc→原生 ELF `.oat`） |
| 桌面 | **Aurora Desktop**（极光桌面） | 自研 **DRM/KMS** 合成器（fbdev 回退）/窗口管理器/面板/启动器 + AGP 图形协议 + 内置应用；支持 VNC/RFB 远程显示 |
| 应用仓库 | **Aether Store** (`aurora-store`) | 顶部 **Official / Community** 两个标签页；一键安装（下载 → sha256 校验 → 解包 → AOT）；社区页醒目恶意软件警告 |
| 手机版 | **Phone edition** | 竖屏布局、顶部状态栏、**三大金刚键导航栏**（返回/主页/最近）+ **全面屏手势**（边缘内滑返回、底部上滑主页、上滑停顿最近任务），内核参数 `aether.mobile=1` 或 GRUB 的 Phone 菜单项；与桌面版功能一致 |
| 系统区 | **/system（只读）** | 预装应用与核心组件放在 `/system/bin`，由 aetherd 以只读方式挂载；`/usr/bin` 只是符号链接，外来包装不进系统区 |
| 持久化 | 挂载的 virtio/sata 磁盘自动格式化为 ext2 并绑定 `/etc/aether`、`/var/lib/aet`、`/var/cache/aet`、`/home` | 无盘则为 live 内存运行 |
| 网络 | 内核 virtio-net/e1000 驱动 + busybox `udhcpc`（`/etc/aether/net-start.sh`） | DHCP 自动配置 `eth0` |
| 远程源 | `aet update / remote / search / install <name|url>`，多源回退 + sha256 强制校验 | `repo.conf` 中按 `official` / `community` 标记的官方源 + 极客仓库（GitHub / Gitee 双源） |
| HTTPS | 镜像内置 `/etc/ssl/certs/ca-certificates.crt`；`aet` 用 CA 校验证书，校验失败时兜底重试（下载后仍强制 sha256 校验） | 0.4.0 修复：0.2/0.3 缺 CA 根证书导致 `aet update` 全部 failed to fetch |
| 设置 | **aurora-settings**：显示亮度（软件调光滑块 + 预设）、外观（6 套壁纸 + 6 种强调色）、导航方式（三键/手势/两者/关闭）、一键系统更新（检查 + 安装 + 日志）、关于 | 设置保存在 `/etc/aether/desktop.conf`，桌面 0.7 秒内热生效 |
| 其它 | `aet upgrade` / `aet upgrade --all`、`aet init <name>` 开发者脚手架、`F12`/`SysRq` 截图到 `~/Pictures/*.bmp` | 0.4.0 |
| 控制中心 | 点击（手机版）状态栏时间 /（桌面版）面板时钟 → 控制中心：亮度滑块、8 个快捷磁贴（亮度预设/壁纸/导航/勿扰/截图/设置/重启/关机）、通知历史 + Clear、网络与运行时间状态行 | 0.6.0；勿扰模式下通知只入历史不弹 toast |
| 应用持久化 | 持久化盘同时绑定 `/usr/share/applications`、`/usr/share/aether/apps`、`/opt`，安装的第三方应用重启后图标与文件不丢 | 0.5.0 修复 |
| GUI 控件库 | 字节码 `.axp` 可用 `gui_button(fd,x,y,w,h,label)` 画标准按钮、`gui_click_hit(x,y,w,h)` 判断点击命中（`gui_poll` 返回 2 时）；示例包 `counter.axp`（预装）演示 | 0.7.0，需 abcc ≥ 0.7 |
| 权限与沙箱 | 每个第三方 `.axp` 首次启动分配独立 UID（10000+，`/var/lib/aet/uids.db`），私有 HOME `/home/aether/.apps/<pkg>` (0700)；`aether.appinfo` 的 `permissions=` 在首次启动时弹 **Permission request** 对话框，允许后写入 `/var/lib/aet/permissions.db`；桌面长按应用 → **App info** 可逐项 Grant/Revoke，**Uninstall** 一键卸载 | 0.8.0；UID 规划见 `docs/UID-POLICY.md` |
| 软件包安装程序 | 隐藏预装应用（`NoDisplay=true`，不在桌面显示）：`aurora-installer <package>`；显示文件信息 → 勾选同意 → Install → 成功/失败报告（失败写 `~/install-error.log`）；任何应用可调 `open_file(path)` 触发桌面 **Open with** 选择器 → Package Installer | 0.8.0 |
| Bootloader 锁 | 默认 **LOCKED**（`/etc/aether/bootloader.conf` 带校验码）；「Bootloader」应用官方解锁保留全部数据；状态文件被第三方篡改 → 重启判定违规并擦除 `/home`、`/var/lib/aet`、`/var/cache/aet` 后恢复 LOCKED；控制中心状态行显示 BL 状态 | 0.8.0 |
| Root Manager | 预装 **Root Manager**（`aurora-root`）：① 列出第三方应用并逐个 **Grant / Revoke** root（写入 `/var/lib/aet/permissions.db` 的 `<pkg>|root|1`，被授予的应用启动时不再降 UID 并带 `AETHER_ROOTED=1`）；② 模块管理 `/data/aether_modules/<id>/`（`module.prop` / `post-fs-data.sh` / `service.sh`，`disabled` 文件禁用，一键 **Install sample module**）；③ **Soft reboot**（aetherd `soft-reboot`：重载 desktop + shell，不重启内核）/ **Reboot** / **Power off** | 0.9.0 |
| 模块系统 | `/data/aether_modules/<id>/`：`module.prop`（id/name/version）、`post-fs-data.sh`（开机早期同步执行）、`service.sh`（后台常驻，日志 `/var/log/modules.log`）、`disabled` 停用标记；`aetherd` 启动时由 `run_modules()` 加载，镜像自带样本模块 `rootfs/usr/share/aether/modules/sample` | 0.9.0 |
| 自研浏览器 | 预装 **Aether Browser**（`aurora-browser`）：自研 HTML/CSS/JS/图片引擎（不使用任何第三方浏览器内核）：CSS 标签/类规则与内联 `style`（颜色/背景/对齐/字重，flex/grid 文本列近似）、BMP/PPM/PNG/**JPEG** 内嵌图片解码（自带 inflate + baseline JPEG 解码，按彩色像素块渲染）、内置 JS 子集（对象/数组/成员方法/for..in/new+this/最小 DOM `getElementById`+`textContent`/`innerHTML`/`document.write`/`console.log`/`alert`/外链脚本）、表单输入、cookie jar、书签、后退/前进/刷新、`wget`/`curl` 抓取 | 2.8.0 |
| 桌面文件夹 | 启动器里拖动一个应用磁贴到另一个应用上（或已有文件夹上）→ 合并为文件夹；文件夹磁贴显示 2×2 迷你图标，点击/长按打开文件夹面板（点应用直接启动，**Ungroup** 解散），布局存 `/var/lib/aet/folders.db`，最多 8 个文件夹 | 1.0.0 |
| 浏览器书签 | Aether Browser 起始页：`b` 收藏当前页（`/var/lib/aet/browser_bookmarks.db`，最多 24 条）、`h` 回起始页，书签以可点击链接列出 | 1.0.0 |
| 屏幕键盘（手机版） | 状态栏键盘图标开关屏幕键盘：QWERTY / `?123` 符号层、Shift、Delete、Space、Enter、Hide，按键直接发送给当前前台应用（浏览器地址栏、终端、设置等） | 1.1.0 |
| 锁屏 | 大时钟 + 日期 + 锁图标，点一下或按 Enter 解锁；设置 → Navigation → **Lock screen on boot** 开关（`lock=1` 写入 `desktop.conf`） | 1.1.0 |
| 显示后端 | **DRM/KMS** 直接 modeset `/dev/dri/card0`（dumb buffer + SETCRTC + DIRTYFB，无 libdrm 依赖）；fbdev 作为回退（`AURORA_FBDEV=1` 强制 fbdev） | 2.0.0 |
| 全盘持久化 | aetherd 用 **overlayfs** 覆盖 `/etc /usr /opt /root /home /var`（lower=`/data/ovl/lower`、upper=`/data/ovl/upper`），改动全盘保留，`/system` 仍只读；overlay 不可用时自动回退目录绑定 | 2.0.0 |
| 多用户登录 | 预装 `aurora-login`（`/etc/aether/users.conf`：`name:uid:fullname`，默认 aether/hacker/guest），选用户后以其 UID 与 HOME 启动桌面，8 秒倒计时自动登录（`aether.login=0` 关闭） | 2.0.0 |
| 仓库签名 | 仅 RSA-2048 PKCS#1 v1.5 / SHA-256 验签（HMAC 已移除）；维护者用 `python3 tools/sign_repo.py <file> <private.pem>` 签名，私钥不入库（CI secret `AETHER_REPO_PRIVATE_PEM`）；`aet update` 校验 `index.sig`、`aet install` 强制 `<pkg>.sig`、`aet ab` 强制 `<tar>.sig` | 2.8.0 |
| 录屏 | `F11` 开始/停止录屏，帧写入 `~/Videos/aether-rec-<ts>/`（PPM，4fps，最多 600 帧） | 2.0.0 |
| 音量 / 网络 | 设置 → Display 增加音量 0–15；设置 → **Network** 页显示接口/链路/网关并可一键 Renew DHCP | 2.0.0 |
| 文件夹增强 | 文件夹面板 **Rename**（用屏幕/实体键盘输入）、文件夹内长按应用移出文件夹 | 2.0.0 |
| 浏览器增强 | CSS `body` 背景色、`<form>`/`<input>` 文本输入（点击字段编辑，Enter 提交 GET）、提交按钮；有 curl 时使用 cookie jar | 2.0.0 |
| 日志查看器 | 预装 **Logs**（`aurora-logs`）：浏览 `/var/log` 并查看 `aether.log` / `modules.log` / `aurora-desktop.log` 尾部 | 2.0.0 |
| 中文字形 | 桌面文字渲染支持 UTF-8：ASCII 用 8×16 点阵，中文用生成的 16×16 点阵（`common/font16_cjk.h`，7459 个 GB2312 字符 + 常用标点，来源 Noto Sans CJK SC） | 2.1.0 |
| 非对称签名 | `aet` 内置 RSA-2048（PKCS#1 v1.5 / SHA-256，自写 Montgomery 大数，无 OpenSSL 依赖）验签；`tools/sign_repo.py` 签名生成 512 位十六进制 `.sig`；`/etc/aether/repo.pub` 可替换公钥；旧 HMAC 签名兼容 | 2.1.0 |
| 锁屏密码 | `aetherctl set-lockpass <pw>` / `clear-lockpass`；密码 SHA-256 存入 `desktop.conf` 的 `lock_pw`，锁屏显示圆点掩码 | 2.1.0 |
| AetherRT JIT（机器码） | `avm` 内置 **x86_64 机器码 JIT**（`system/runtime/jit_x64.c`）：函数首次调用时直接把 `.abc` 翻译为原生 x86_64 指令（mmap 可写→可执行）并调用；虚拟机状态放在 callee-saved 寄存器（r12 上下文/rbx 栈深/r13 栈/r14 局部变量），分支/循环/算术/位运算/比较/函数调用/数组全部原生执行，复杂操作调用 C helper；编译前做栈深度数据流校验保证生成代码内存安全；不支持或未通过校验的函数自动回退解释器；`AETHER_JIT=0` 关闭。安装期 `aot`（abc→C→tcc→`.oat`）仍保留；`tools/test_jit.sh` 逐项对比解释器与 JIT 输出 | 2.5.0 |
| ARM64 机器码 JIT | `system/runtime/jit_arm64.c`：AArch64 后端，与 x86_64 同等能力（原生翻译 + C helper）；`tools/test_jit_arm64.sh` 在 qemu-aarch64 下验证 JIT==解释器，CI 自动运行 | 2.5.0 |
| 多域 SELinux 策略 | 6 域（kernel/init/desktop/shell/app/unconfined_t）+ aetherd/desktop 自动切域；`selinux=enforcing` 可强制 | 2.5.0 |
| 浏览器引擎 | 内置 JS 子集解释器（函数/循环/字符串/document.write/console.log/alert）；BMP/PPM/PNG 图片解码渲染；CSS 标签规则 + 内联 style 颜色/背景/对齐 | 2.5.0 |
| 图形化网络设置 | 设置 → Network 编辑 IP/掩码/网关/DNS/Wi-Fi SSID+密码，保存 `/etc/aether/net.conf`；`net-start.sh` 支持 DHCP/静态/Wi-Fi | 2.5.0 |
| GUI 输入框/列表控件 | 字节码原生 `gui_input`/`gui_list`/`gui_list_item`/`gui_input_hit`（NAT 34–37） | 2.5.0 |
| 图形化安装器 & A/B 更新 | `aurora-sysinstall` + `sysinstall.sh`；`aet ab status/apply/switch/rollback`，aetherd 启动切换与失败自动回滚 | 2.5.0 |
| 硬件音频输出 | ALSA 内核配置 + `aurora-audio` 原始 ioctl 播放（HDA/SoC/USB），按系统音量缩放，设置页可试听 | 2.5.0 |
| 字节码指令扩展 | 新增 `bxor`（0x19）/`shl`（0x1a）/`shr`（0x1b）三条指令，`avm`、JIT、`aot`、`abcasm` 同步支持；`abcc` 新增 `& | ^ << >> ~` 位运算语法与 C 优先级 | 2.5.0 |
| Java 转译 | `tools/java2a.py` 扩展：float/double（1e-6 定点 helper + 小数十进制输出）、String 方法（length/equals/concat/toString）、StringBuilder（new/append/toString）、`invokedynamic` 字符串拼接（`makeConcat` / `makeConcatWithConstants` 配方解析）、自研类的对象模型（new/dup/构造器/getfield/putfield/实例方法/静态字段）、位运算、long、类型转换；`tools/tests/Features.java` 为完整用例 | 2.5.0 |
| WASM 转译 | `tools/wasm2a.py` 扩展：真正按字节寻址的线性内存（1–4 页，8/16/32/64 位 load/store，含符号/零扩展）、data 段初始化、i32/i64 全局变量、i32/i64 算术/位运算/移位/循环移位/clz/ctz/popcnt/有符号与无符号比较与除余、select、block/loop/if-else/br/br_if（结构化标志位翻译，支持多级跳转）、`memory.size/grow`；新增测试 `mem_ops/globals_ops/if_else.wasm`（`tools/tests/gen_wasm.py` 生成） | 2.5.0 |
| SELinux 策略 | 内核已编入 SELinux LSM；rootfs 内置可加载最小策略 `rootfs/etc/selinux/policy`（60 KB 二进制，版本 31；可读源码 `policy.conf`，按 Linux 6.6 `classmap.h` 生成 97 个 class 的权限表）；`aetherd` 启动时挂载 `selinuxfs` 并把策略写入 `/sys/fs/selinux/load`，默认 permissive，`selinux=enforcing` 强制、`selinux=0` 关闭；加载失败只记录日志不影响启动 | 2.5.0 |
| VNC / proot 容器 | `AURORA_VNC=1 aurora-desktop` 直接提供 VNC/RFB 3.8（无需 fb0/DRM），键鼠回传；arm64 **proot rootfs** `aether-proot-arm64.tar.xz/.tar.zst`（入口 `/usr/bin/aether-proot`）；Termux 一键脚本 `scripts/termux/install-aether.sh` 生成 `aether` 命令；TUR 社区仓库包骨架 `termux/tur-package/aether-proot`；基于开源小小容器的 Aether 专版（`rootfs.tar.zst` 自动安装） | 2.5.0 |
| 安全审计修复（2.6.1） | aetherd 控制面 SO_PEERCRED 鉴权（2.8.0 已改为 0666 本地 IPC + 仅 root/当前登录会话可管理）、设备 0600 由 aurora-login 交给登录用户、浏览器无 shell/不断言证书、`NAT_EXEC_CMD` 禁用、RSA-only 强制验签、权限绑定包指纹、hook 随机路径、内核 6.6.140 | 2.6.1 |
| 共享账户（shared account） | `aether.appinfo` 的 `shared_user=<name>`：**同包名前缀 + 同签名密钥**的应用共享同一个沙箱 UID、私有目录 `/home/aether/.apps/shared/<name>` 与整组权限；`aet` 强制校验（`shared.db` / `sigfp.db`），卸载自动清理 | 2.8.0 |
| 应用 UID 池 | 10000..59999 共 50000 个：安装时最小空闲分配、卸载回收、耗尽拒绝安装/启动（绝不回退 uid 0） | 2.8.0 |
| aetherd 特权作业 | 桌面用户经 socket 执行 uninstall/install/pkg-install/repo-update/repo-upgrade/ab-*/clear-data/uid-alloc/app-launch（以沙箱 UID 启动应用）/sysinstall/mod-*/net-save/perms-reset/clear-cache | 2.8.0 |
| 应用详情与长按卸载 | App info：版本/大小/UID/账户/数据目录 + Clear data + Grant/Revoke + Uninstall；长按菜单卸载已修复（走 aetherd） | 2.8.0 |
| 开发者选项 | 设置新增 Developer options：SELinux/UID 池/已装包/A-B/根分区、USB 调试与布局边界开关、重置权限、清缓存、导出日志 | 2.8.0 |
| 控制面会话鉴权（2.8.0） | 控制套接字 0666 本地 IPC + SO_PEERCRED：仅 root 或 `/run/aether-login.uid`（aurora-login 写入）的当前登录会话 uid 可执行特权命令（修复登录桌面连不上 0600 套接字的问题；2000–9999 不再整段信任） | 2.8.0 |
| aetherd 沙箱强化（2.8.0） | seccomp-BPF 拒绝 30 个危险 syscall（模块/ptrace/kexec/改时间/swap/bpf/perf/keyctl/io_uring…，继承到所有子进程）+ capability bounding set 丢弃 10 个高危能力；`aetherd --harden-test` 自检 | 2.8.0 |
| SELinux enforcing（2.8.0） | 默认 enforcing（`selinux=permissive` 放宽 / `selinux=0` 关闭）；`file_contexts` glob 递归打标整个 /system；外部 /system rw→打标→ro；沙箱应用 `app_t` 切域；桌面/壳→aetherd IPC 规则；QEMU 冒烟断言无 avc denied | 2.8.0 |
| Bootloader SHA-256（2.8.0） | 锁状态校验从 32-bit FNV 升级为 SHA-256（v1 合法文件原地迁移；篡改仍擦除数据） | 2.8.0 |
| 浏览器 JS/DOM/事件（2.8.0） | class/extends/super/static、箭头/函数表达式、一等函数值、try/catch/finally/throw、switch、do..while、for..of、模板字符串、JSON/Object/Array/String/Number/Math 扩展；持久 JS 上下文、createElement/appendChild/removeChild/querySelectorAll、addEventListener/onclick + click 分派、setTimeout/setInterval | 2.8.0 |
| 浏览器图片/CSS（2.8.0） | GIF87a/89a 解码（LZW、全局/局部调色板、透明、隔行，首帧）；CSS `@media (max-width/min-width)`；`<script>/<style>` 原始文本里的 `<` 不再被误解析为标签 | 2.8.0 |
| 应用商店 | Store 识别 `org.aether.*` 安装名（`hello` ↔ `org.aether.hello`），已安装显示 **Uninstall**，点一下即卸载 | 0.5.0 |
| SELinux 文件标签 | `rootfs/etc/selinux/file_contexts`（30 条规则）+ aetherd `selinux_label_files()` / `selinux_label_tree()` 启动时递归写 `security.selinux` xattr（默认 enforcing；外部 /system 先 rw 打标再 ro；只读介质无法写 xattr 时保持 unlabeled_t） | 2.8.0 |
| 浏览器：JS 引擎 | 对象/数组/成员方法/`for..in`/`new`+`this`/Math + 2.8.0 的 class/继承/箭头函数/函数值/try-catch/switch/do-while/for..of/模板字符串/JSON/数组回调；DOM getElementById + textContent/innerHTML + createElement/appendChild/querySelectorAll + 事件/定时器 | 2.8.0 |
| 浏览器：CSS flex/grid + @media | `.class` 选择器；`display:flex`（row）/`display:grid`+`grid-template-columns` 等宽文本列近似（`flex-direction:column` 纵向）；`@media (max-width/min-width)` 按窗口宽度求值 | 2.8.0 |
| 浏览器：JPEG / GIF 解码 | `aurora-jpeg.h` baseline（SOF0）+ `aurora-img.h` 的 GIF87a/89a（LZW、调色板、透明、隔行，首帧）；连同 BMP/PPM/PNG | 2.8.0 |
| Wi-Fi 内核驱动配置 | x86_64/arm64 内核启用 `CFG80211/MAC80211/WLAN` + `RTL8XXXU/MT7601U/ATH9K_HTC`（x86_64 另 `RTW88`，arm64 另 `BRCMFMAC` + USB 控制器）；固件与 SoC 专用 Wi-Fi 驱动仍取决于内核配置与目标机型 | 2.8.0 |
| Android 应用 | `android/`（GitHub Actions 构建 APK） | 一个 APK 可启动 **Phone 手机版** 或 **Desktop 电脑版**界面，内置应用仓库（真实拉取索引 + sha256 校验 + 一键安装） |

## 两种包，一个容器

- **软件包 `.asp`** — *Aether Software Package*：系统组件、库、运行时、命令行工具。装进系统根，可被依赖。`aet install foo.asp`
- **安装包 `.axp`** — *Aether eXecutable Package*：面向用户的应用（类似 Android APK）。带 `aether.appinfo`、图标、桌面入口、权限声明，安装后出现在 Aurora 桌面启动器中。`aet install bar.axp`
  - `mode=native`：包内是原生 ELF
  - `mode=bytecode`：包内是 `.abc` 字节码，安装时由 `aot` 翻译成原生 `.oat`（类 ART 的 dex2oat），没有编译器时由 `avm` 直接解释执行

## 软件源与仓库

- 官方源：https://github.com/a737812/aether-linux-repo （Gitee 镜像：https://gitee.com/geeksy/aether-linux-repo）
- 极客仓库（PR 提交源码，GitHub Actions 自动审核构建，发布到 `dist` 分支；已作为默认源写入 `/etc/aether/repo.conf`）：https://github.com/a737812/aether-linux-community · https://gitee.com/geeksy/aether-linux-community
- 说明：`docs/REPOSITORIES.md`
- 在桌面里打开 **Store** 即可浏览官方 / 社区两个源并一键安装；或者在终端里：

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

# 本地运行构建出的镜像（桌面版）
qemu-system-x86_64 -m 512 -cdrom aether-linux-2.8.0-x86_64.iso

# 手机版（或在 GRUB 菜单选择 "Phone mode"）
qemu-system-x86_64 -m 512 -kernel out/vmlinuz -initrd out/initrd.cpio.gz \
  -append "rdinit=/sbin/aetherd aether.runlevel=desktop aether.mobile=1 console=tty0"
```

启动后进入 **Aurora Desktop**。极客可以在 GRUB 菜单选 *Aether Linux (shell runlevel)* 直接进 `runlevel=shell`，
或在终端里运行 `aetherctl status` / `aet list` / `abcc --help`。

多架构：`vmlinuz`/`initrd` 之外，CI 的 **arm64** workflow 会交叉构建 aarch64 内核 + initrd 并用 QEMU 冒烟（见 `docs/ARM64.md`）。
Android 应用在 CI 的 **Android APK** workflow 里构建（见 `docs/ANDROID.md`）。

## 仓库结构

```
docs/       架构、包格式、字节码规范、桌面设计、路线图、Android / ARM64 说明
system/     自研核心源码（C）
  init/       aetherd, aetherctl
  aet/        aet 包管理器 + zip/sha256
  runtime/    aetrt 运行时库, avm 解释器, aot AOT 翻译器, abcc 编译器, abcasm 汇编器
  aurora/     Aurora Desktop 合成器 + AGP 协议客户端 + 内置应用（含 Aether Store）
  common/     AGP 协议头、8x16 字体、通用工具
rootfs/     根文件系统骨架（/etc/aether 配置、默认用户）
packages/   内置示例包源码（.asp / .axp）
android/    Android 应用（WebView 壳 + Phone / Desktop 两套 UI）
scripts/    构建脚本（内核、busybox、tcc、rootfs、ISO、arm64）与测试
.github/    CI：x86_64 构建 + QEMU 冒烟 + arm64 + Android APK + Release
```

## 设计原则

1. **自研优先，但不重复造轮子到无法使用**：init、包管理、运行时、桌面全部自研；内核用主线 Linux，基础 POSIX 命令用 BusyBox。
2. **普通人与极客共用一套系统**：普通人有图形桌面 + 应用仓库 + 一键安装 + 手机版；极客有 shell runlevel、字节码编译器、AOT、`aetherctl`、`aet build`。
3. **软件包是系统的一部分，安装包是用户的资产**：`.asp` 面向依赖与系统组件，`.axp` 面向桌面应用，可签名、可校验。
4. **系统区只读，用户包隔离**：`/system` 只读，`aet` 只能写 `/opt/aet`、`/var`、`/home`（SELinux 暂不启用，理由见 `docs/ROADMAP.md`）。
5. **一切可复现**：全部在 GitHub Actions 从源码构建，产出 ISO、arm64 镜像、Android APK 与示例包。

版本：**2.8.0 "Vega"** · 许可：Apache-2.0
