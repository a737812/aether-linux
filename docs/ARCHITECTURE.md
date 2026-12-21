# Aether Linux 架构设计

版本 2.4.0 "Pulsar"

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
- `aether`（uid 1000，桌面默认用户，`/home/aether`）
- 无需登录管理器：0.1 直接进桌面；后续加 `aurora-login`。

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
