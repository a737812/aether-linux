# Aether Linux — aarch64 (arm64) 多架构构建

本目录是「aarch64 多架构构建」的**独立交付物**，以一个模拟主仓的目录树存放。
把下面的文件原样拷进主仓对应路径即可生效，**不需要改动主仓任何既有文件**
（`scripts/mkrootfs.sh`、`scripts/build-kernel.sh`、`.github/workflows/build.yml` 一律保持原样）。

## 1. 文件落位表

| 本目录文件 | 主仓目标路径 | 说明 |
|---|---|---|
| `scripts/build-arm64.sh` | `scripts/build-arm64.sh` | arm64 全流程脚本（交叉 zlib → 内核 → busybox → 用户态 → 示例包 → rootfs/initrd → QEMU 冒烟 → 打包）。可整体跑也可按阶段跑 |
| `scripts/aether-arm64.config` | `scripts/aether-arm64.config` | arm64 内核配置片段，合并到 `make ARCH=arm64 defconfig` 之上 |
| `.github/workflows/arm64.yml` | `.github/workflows/arm64.yml` | 独立的 arm64 workflow（与 x86_64 的 `build.yml` 并行、互不影响） |
| `README-arm64.md` | `README-arm64.md`（或 `docs/ARM64.md`，随你） | 本文件 |

落盘命令（在主仓根目录执行）：

```bash
cp <本目录>/scripts/build-arm64.sh        scripts/build-arm64.sh
cp <本目录>/scripts/aether-arm64.config   scripts/aether-arm64.config
cp <本目录>/.github/workflows/arm64.yml   .github/workflows/arm64.yml
cp <本目录>/README-arm64.md               README-arm64.md
chmod +x scripts/build-arm64.sh
```

## 2. 产物

全部落在 `out/arm64/`（x86_64 的 `out/` 根目录不受影响）：

```
out/arm64/Image                         # arm64 原始内核镜像（QEMU -kernel 用它）
out/arm64/Image.gz                      # 压缩内核（发布用）
out/arm64/initrd.cpio.gz                # initramfs（newc + gzip，与 x86_64 同款打包方式）
out/arm64/serial-aarch64.log            # QEMU 串口日志（含 AURORA_READY）
out/arm64/aether-linux-0.2.0-arm64.tar.gz  # 上面几个的合集（Release 附件）
out/arm64/repo/{index.txt,*.asp,*.axp}  # 离线仓库（可选阶段产出）
out/arm64/screens/desktop-arm64.png     # 可选截图（拿不到就跳过，不作断言）
out/arm64/bin/                          # arm64 用户态二进制
out/arm64/busybox                       # 静态 arm64 busybox
```

工作目录（可缓存、非产物）：`work/arm64/`（`dl/` 源码包、`sysroot-zlib/` 交叉 zlib、`linux-6.6.140/` 内核树、
`busybox-1.36.1/`、`busybox-install/` applet 链接树、`host/` 打包用宿主工具、`rootfs/` 组装中的根文件系统）。

## 3. 设计要点

### 3.1 为什么是独立脚本

主仓 `scripts/mkrootfs.sh` 硬编码了 `/lib/x86_64-linux-gnu`、`/lib64/ld-linux-x86-64.so.2`、
宿主 `/usr/bin/wget` 与 `scripts/install-busybox.sh`（后者要**执行** busybox 才能列 applet，
arm64 二进制在 x86_64 宿主上跑不了）。所以 arm64 不走这些脚本，改为在 `build-arm64.sh` 内联
等价且纯交叉友好的逻辑，x86_64 路径零改动、零回归风险。

### 3.2 内核（Linux 6.6.140，与 x86_64 同版本同源）

- 版本与 URL 与主仓 `scripts/build-kernel.sh` 完全一致：
  `https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.6.140.tar.xz`，另加 edge.kernel.org /
  tuna / ustc 三个镜像兜底（`curl --retry 3 --retry-all-errors`）。
- `make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- defconfig` →
  `scripts/kconfig/merge_config.sh -m .config scripts/aether-arm64.config` →
  `make ARCH=arm64 CROSS_COMPILE=… olddefconfig` → `make -jN Image.gz`（失败回退 `Image` + gzip）。
- **配置项纠错**（按 6.x Kconfig 实际符号核对过，剔除了任务清单里 3 个 6.6 不存在的符号）：
  - `CONFIG_DEVPTS_FS` **在 6.x 不存在**（2.6.31 之后 devpts 由 `CONFIG_UNIX98_PTYS` 编译），
    片段里用 `CONFIG_UNIX98_PTYS=y`。
  - `CONFIG_DRM_SIMPLE` 不存在（6.6 对应 `CONFIG_DRM_SIMPLEDRM`，本项目用不到）；`CONFIG_FB_SIMPLE` 也不需要。
  - GPU 走 `-device virtio-gpu-pci`：QEMU `-M virt` 有 PCIe ECAM 主机桥，所以需要
    `CONFIG_PCI=y` + `CONFIG_PCI_HOST_GENERIC=y` + `CONFIG_VIRTIO_PCI=y`（`virtio-mmio` 版本设备
    `virtio-gpu-device` 也可用，已同时保留 `VIRTIO_MMIO=y`）。
  - `CONFIG_E1000`、SATA、USB、PS2 键鼠等 x86 专属项全部剔除。
- **`/dev/fb0` 是硬需求**：`system/aurora/aurora-desktop.c` 在 `open("/dev/fb0")` 失败时直接
  `exit(1)`，而 `AURORA_READY` 是它打印的（既写 stdout 也写 `/dev/console`，后者才是串口能看到的）。
  所以 `DRM + DRM_VIRTIO_GPU + DRM_FBDEV_EMULATION + FB + FRAMEBUFFER_CONSOLE + FONT_SUPPORT + FONT_8X16`
  一项都不能少，否则日志里只会看到 `cannot open /dev/fb0`，永远等不到 AURORA_READY。
- **校验闸门**：`olddefconfig` 之后 `verify_kernel_config()` 逐个断言 45 个必需符号为 `=y`
  （含 `SHMEM`、`SERIAL_CORE*`、`DRM_KMS_HELPER`、`ARM_GIC`、`ARM_GIC_V3`、`ARM_ARCH_TIMER` 这类
  非提示型符号），缺任何一项就直接失败并打印「缺项 + 该项的后果 + 常见原因」，不会带着坏配置进 QEMU。
- 串口：`-M virt` 的 PL011 → `CONFIG_SERIAL_AMBA_PL011(_CONSOLE)` + `CONFIG_ARM_AMBA`，内核参数
  `console=ttyAMA0,115200`。VT/fbcon 不会抢占 `/dev/console`（最后一个 `console=` 才是首选控制台）。

### 3.3 交叉 zlib（给 aet 的 `-lz`）

`system/aet/zip.c` 直接 `#include <zlib.h>` 并调用 `inflate/deflate/crc32`，所以必须有一份 aarch64 的 zlib：

- 下载 zlib 1.3.1 源码（GitHub release → zlib.net 旧版目录 → GitHub archive 标签页三个源兜底），
  `CC=aarch64-linux-gnu-gcc AR=… RANLIB=… CFLAGS="-O2 -fPIC" ./configure --static && make libz.a`。
- 结果装到 `work/arm64/sysroot-zlib/{include/zlib.h,zconf.h, lib/libz.a}`，并用 `readelf -h`
  断言是 AArch64（防止误用宿主 libz）。
- 用户态编译时把 `-I…/include -L…/lib` 塞进 `CFLAGS`（`system/Makefile` 只吃 `CFLAGS`，没有 `LDFLAGS`
  变量，而 `-L` 在命令行任意位置都生效），`-lz` 命中我们这份静态库，**不需要改任何 C 源码/Makefile**。
- 未采用 `apt install zlib1g-dev:arm64`：amd64 runner 的默认源不稳定提供 arm64 二进制包。

### 3.4 BusyBox（1.36.1，静态）

- 源码来源与主仓一致（GitHub `mirror/busybox` 标签 `1_36_1`，busybox.net 兜底）。
- `make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- defconfig`，然后：`CONFIG_STATIC=y`、
  `# CONFIG_TC is not set`（新内核头删了 CBQ 常量），再启用主仓同款 applet
  （UDHCPC/IP/IFCONFIG/ROUTE/MKFS_EXT2/PING/NSLOOKUP）＋ 任务要求的 WGET、TAR/GZIP/AWK/SED/CP/LS/CAT/MDEV/MOUNT/ASH…
  以及 `FEATURE_IP_{ADDRESS,LINK,ROUTE}`（`net-start.sh` 用 `ip link set`，失败才回退 `ifconfig`）。
- 产物断言：AArch64 且 `readelf -l` 无 `INTERP`（静态）。
- applet 符号链接树用 `make CONFIG_PREFIX=work/arm64/busybox-install install` 生成后 `cp -a` 进 rootfs，
  **不执行** busybox 本体（宿主是 x86_64）。

### 3.5 用户态（全部交叉编译，逐个点名）

- 显式按目标名构建：`aetherd aetherctl aet avm abcc abcasm aurora-desktop` + 7 个 `aurora-*` 应用。
  注意 `system/Makefile` 的目标名是 `$(BIN)/<name>`，所以传的是绝对路径目标。
- 统一 `CC=aarch64-linux-gnu-gcc CFLAGS="-O2 -Wall -Wextra -Wno-unused-parameter -I… -L…"`，
  与主仓 `-O2 -Wall` 同级别，无 `-Werror`，不会因告警翻车。
- **不构建 TinyCC**（arm64 没有可用的静态 tcc 交付物）。
- **不构建 `aot`**：`system/runtime/aot.c` 本身是可移植 C（abc → C → 调 tcc/gcc），
  但镜像里没有目标架构的 C 编译器，装进去也用不了。`system/aet/aet.c` 的 `try_aot()` 在
  `/usr/bin/aot` 不存在且 `AET_AOT` 未设置时**直接 return**，`aet install` 仍返回 0，
  字节码应用照旧由 `avm` 解释执行（`aet run` → `/usr/bin/avm`），因此刻意跳过 `aot`。
- 产物断言：13 个二进制必须全部存在且为 AArch64。

### 3.6 示例包（.asp/.axp，best-effort）

- 包本身是 ZIP 容器，`.abc` 字节码与架构无关，唯一与架构相关的是 `native-hello` 的原生 ELF。
- 宿主机用 `gcc`（宿主架构）临时编一份 `abcc` 与 `aet` 仅当作打包工具，`native-hello` 用
  `aarch64-linux-gnu-gcc` 编成 arm64 ELF → 产出 `hello.axp / fib.axp / native-hello.axp / aether-welcome.asp`
  与 `index.txt`（格式 `name|kind|version|desc|file|sha256`）。
- 预装：用**宿主** `aet` + `AET_ROOT=rootfs` 直接把包装进 arm64 rootfs（`aet` 的路径全部经过 `root()`，
  四个示例包都没有 hook，`try_aot` 自动跳过，不需要 chroot/qemu-user）。这一步失败只告警，
  镜像仍可启动，guest 里 `aet install <name>` 照样能装。`PREINSTALL=0` 可关闭。
- 任何一步失败都降级为「空仓库 + 注释版 index.txt」，绝不阻塞启动。

### 3.7 rootfs 与 initrd

- 拷贝主仓 `rootfs/`（含 `etc/aether/{repo.conf,net-start.sh,udhcpc.script,runlevel,services.conf,version}`），
  建目录骨架，`/usr/bin` 放首方二进制，`aetherd` 进 `/sbin/aetherd` 并 `ln -sf /sbin/aetherd /sbin/init`
  （覆盖 busybox 的 init 链接），AetherRT 源码进 `/usr/share/aether/rt`、`agp.h` 进 `/usr/share/aether/common`。
- glibc 运行库按「与 x86_64 相同思路的 aarch64 版」放置：
  - `libc.so.6 / libm.so.6 / libpthread.so.0 / libdl.so.2 / librt.so.1 / libgcc_s.so.1 / libresolv.so.2`
    → `/lib`、`/lib/aarch64-linux-gnu`、`/usr/lib/aarch64-linux-gnu`（用 `find` 兜住
    `/usr/aarch64-linux-gnu/lib` 与 `/usr/lib/gcc-cross/aarch64-linux-gnu/*/libgcc_s.so.1` 两处来源）；
  - 动态加载器 `ld-linux-aarch64.so.1` → `/lib`、`/lib64`、`/lib/aarch64-linux-gnu`。
    **aarch64 ELF 的 PT_INTERP 硬编码 `/lib/ld-linux-aarch64.so.1`，这个路径必须一字不差地存在**。
- 两道闸门：① 对 `aetherd/aet/avm/aurora-desktop/aetherctl` 读 `PT_INTERP`，确认 rootfs 里存在该解释器；
  ② `/lib/libc.so.6`、`/lib/libm.so.6` 存在且为 AArch64（防宿主库混入）。
- 打包与主仓一致：`find . -print0 | LC_ALL=C sort -z | cpio --null -o -H newc | gzip -9`，
  打完 `gzip -t` 自检。

### 3.8 冒烟测试（qemu-system-aarch64）

```
qemu-system-aarch64 -M virt -cpu cortex-a57 -m 512 -smp 2 -display none -no-reboot \
  -kernel out/arm64/Image -initrd out/arm64/initrd.cpio.gz \
  -append "console=ttyAMA0,115200 rdinit=/sbin/init aether.runlevel=desktop loglevel=7" \
  -serial file:out/arm64/serial-aarch64.log -monitor unix:work/arm64/qemu-mon.sock,server,nowait \
  -device virtio-gpu-pci -netdev user,id=n0 -device virtio-net-pci,netdev=n0
```

- 不加 `-bios`：QEMU 自带 boot stub 直接加载 `Image`（内核头 magic `ARM\x64` 已在 `kernel` 阶段校验，
  `dd ... skip=56 count=4` 比对 `ARMd`）。
- **不传 `aether.net=0`**：`aetherd.c` 的 `detect_runlevel()` 只识别 `aether.runlevel=`，没有 net 开关，
  传了也只会是被忽略的未知参数。无盘时 `setup_persist()` 会打 `no persistent disk found, running live`；
  联网靠 `-netdev user + virtio-net-pci` 让 `/etc/aether/net-start.sh` 走 DHCP（脚本自身对「无网卡」
  也有 12 秒轮询兜底，`SMOKE_NIC=0` 可关掉网卡）。
- 断言：`serial-aarch64.log` 中出现 `AURORA_READY`（最多等 `SMOKE_TIMEOUT`=180s）；失败时打印日志尾部
  和定向诊断（`Kernel panic` / `Failed to execute` / `cannot open /dev/fb0` / 是否解析到 cmdline /
  是否执行了 `/sbin/init` / 是否有 fb0 证据），并直接指向对应的缺失内核配置。
- 截图：通过 monitor socket 做 best-effort `screendump`（+ 主仓 `scripts/ppm2png.py` 转 PNG），
  **拿不到只记一行日志，不影响成败**——串口断言是唯一判据。

## 4. 本地/CI 怎么跑

```bash
bash scripts/build-arm64.sh              # 全流程（= all）
bash scripts/build-arm64.sh kernel       # 单跑某阶段
bash scripts/build-arm64.sh deps zlib system rootfs smoke pack   # 按需组合
```

阶段：`deps zlib kernel busybox system packages rootfs smoke pack all`。
环境变量：`WORK OUT KVER BBVER ZLIBVER CROSS CC JOBS FORCE=1 SMOKE_TIMEOUT SMOKE_NIC SMOKE_SCREENSHOT
PREINSTALL QEMU AETHER_VERSION`。

在 GitHub Actions 上由 `.github/workflows/arm64.yml` 逐阶段调用（日志按阶段切分，便于定位）。
workflow 触发条件：`push` 到 `main`（改动 `system/**`、`scripts/**`、`rootfs/**`、`packages/**`、
`.github/workflows/arm64.yml` 才触发）、`push` tag `v*`、`workflow_dispatch`。
tag 触发时用 `gh release view || gh release create` 再 `gh release upload --clobber`（带 3 次重试），
与 x86_64 作业并发创建同一个 Release 是安全的。

### CI 预期耗时（ubuntu-latest，4 vCPU，TCG 无 KVM）

| 阶段 | 冷启动 | 命中内核树缓存 |
|---|---|---|
| apt 安装（交叉工具链 + qemu） | 1–2 min | 1–2 min |
| zlib 交叉编译 | <1 min | <1 min |
| 内核 `Image.gz`（`-j4`） | 12–20 min | 2–4 min |
| busybox（静态） | 1–2 min | 1–2 min |
| 用户态 13 个二进制 | <1 min | <1 min |
| 示例包 + rootfs + initrd | <1 min | <1 min |
| QEMU TCG 冒烟 | 1–3 min | 1–3 min |
| 合计 | **约 20–30 min** | **约 10–15 min** |

（job `timeout-minutes: 180` 留足余量。）

## 5. 失败排查手册

| 症状 | 大概率原因 | 处理 |
|---|---|---|
| `deps` 阶段报缺 `…/libc.a`、`crt1.o` | 只装了 `libc6-arm64-cross`（只有运行时） | 再装 `libc6-dev-arm64-cross`（提供头文件 + `libc.a` + `crt1.o`）；workflow 已同时装两者 |
| busybox `cannot find -lc` / 静态链接失败 | 同上，或 `CONFIG_STATIC` 没生效 | 看 `deps` 输出里的 `libc.a` 一行；`readelf -l busybox` 若出现 `INTERP` 说明还是动态的 |
| aet 链接报 `zlib.h: No such file` 或 `-lz` 找不到 | 交叉 zlib 没建 / `-L` 没传 | 单跑 `bash scripts/build-arm64.sh zlib`，确认 `work/arm64/sysroot-zlib/lib/libz.a` 是 AArch64；`system` 阶段会自动补建 |
| 链接报 `file in wrong format`、`incompatible` | 命中了宿主的 x86_64 libz | 检查 `-L…/sysroot-zlib/lib` 是否在 `CFLAGS` 里；确认 `/usr/lib/aarch64-linux-gnu/libz.so` 不存在 |
| `kernel config check FAILED` + `CONFIG_DRM_VIRTIO_GPU` 等 | 依赖未满足（`VIRTIO`/`PCI`/`DRM`）被 kconfig 丢掉，或版本里符号改名 | 按提示 `grep -E 'DRM_VIRTIO|FBDEV|PL011|VIRTIO' work/arm64/linux-6.6.140/.config`；对照 `drivers/gpu/drm/virtio/Kconfig`；补进 `aether-arm64.config` 后 `FORCE=1` 重跑 `kernel` |
| `merge_config.sh` 告警某符号未知 | 写了 6.6 不存在的符号（如 `CONFIG_DEVPTS_FS`） | 片段已剔除；新增符号前先在 6.6 源码里 `grep` 一下 Kconfig |
| `initrd.cpio.gz does not contain ./sbin/init` / `cpio not installed` | 宿主缺 `cpio`，或打包管道写入失败 | `apt-get install -y cpio`；rootfs 阶段已对空/截断的 initrd 做硬断言（避免产出「合法但为空」的 initrd） |
| QEMU 无任何串口输出 | 缺 `SERIAL_AMBA_PL011(_CONSOLE)`/`ARM_AMBA`/`ARM_GIC*`，或 `-append` 里没有 `console=ttyAMA0` | 先确认 `verify_kernel_config` 通过；再核对 `-serial file:` 与 `console=ttyAMA0,115200` |
| 串口停在 `Failed to execute /sbin/init` / `No such file or directory` | rootfs 缺 `/lib/ld-linux-aarch64.so.1` 或 `/lib/libc.so.6`（或架构不对） | rootfs 阶段的两道闸门会先失败；手工查 `readelf -l out/arm64/bin/aetherd \| grep interpreter` 与 `ls work/arm64/rootfs/lib` |
| 内核起来了，但等不到 `AURORA_READY` | ① 无 `/dev/fb0`（`aurora-desktop` 直接 exit(1)）② 缺 `qemu -device virtio-gpu-pci` ③ `/etc/aether/runlevel` 不是 `desktop` | 看日志里 `cannot open /dev/fb0`；确认内核 `DRM_VIRTIO_GPU=y` + `DRM_FBDEV_EMULATION=y` + `FB=y`；确认 QEMU 参数带 `-device virtio-gpu-pci` |
| 冒烟超时但日志正常在跑 | TCG 慢，或 `SMOKE_TIMEOUT` 太小 | 提高 `SMOKE_TIMEOUT`（如 300）；`-smp 2` 已开 |
| `screendump` 拿不到 PNG | `-display none` 下没有可截表面 / 时序太早 | 只告警不影响；该文件缺失不会让 `upload-artifact` 失败（其他文件仍在） |
| Release 步骤报 tag 不存在 | x86_64 作业刚创建同名 Release 时的竞争 | 已用 `gh release view \|\| gh release create … \|\| true` + 上传 3 次重试 + `--clobber` |
| 缓存越来越大 / 命中率低 | key 含 `hashFiles('scripts/aether-arm64.config','scripts/build-arm64.sh')`，改脚本就失效 | 正常行为；内核树缓存命中可省 10+ 分钟 |

## 6. 与 x86_64 流水线的差异（有意为之）

| 项 | x86_64（`build.yml` + 既有脚本） | arm64（本目录） |
|---|---|---|
| 引导介质 | GRUB + ISO（`mkiso.sh`） | `-kernel Image -initrd initrd.cpio.gz` 直接启动，不打 ISO、不装 grub/xorriso |
| 内核 | `x86_64 defconfig` + `aether.config` | `arm64 defconfig` + `aether-arm64.config`（PL011 / virtio-gpu / PCI ECAM 等） |
| TinyCC / AOT | 编 tcc，`aot` 装进镜像做 install-time AOT | 都不做；`avm` 解释执行，`aet` 的 `try_aot` 自动跳过 |
| 用户态构建 | `build-system.sh`（`make all`） | 内联显式目标列表（排除 `aot`）+ 交叉 zlib 的 `-I/-L` |
| rootfs | `mkrootfs.sh`（宿主 x86_64 库 + 宿主 wget） | 内联组装（`/usr/aarch64-linux-gnu` 库 + 无宿主二进制） |
| 冒烟 | ISO + 虚拟磁盘两趟 + 截图断言（像素色彩数） | initrd 单趟 + 串口 `AURORA_READY` 断言，截图仅 best-effort |
| chroot 自测 | `chroot-test.sh`（需要 sudo + 同架构） | 跳过（依赖 qemu-user，收益低，未纳入） |

## 7. 上线前建议核对

1. `libc6-dev-arm64-cross` 是否需要在 `apt` 列表里（当前**已加**，因为静态 busybox 需要 `libc.a`/`crt1.o`/头文件）。
2. `CONFIG_DRM_VIRTIO_GPU` 在你锁定的 6.6.x 上的依赖是否仍为 `DRM && VIRTIO`（`kernel` 阶段的校验会兜住）。
3. `aurora-desktop` 对 `/dev/fb0` 的硬依赖后续若改成可降级，arm64 可省掉 GPU 设备与相关配置项。
4. `out/arm64/screens/desktop-arm64.png` 只在截图成功时存在；若希望 CI 更严格，可把它从
   `upload-artifact` 列表移除，或改成断言（当前刻意不设断言）。
5. tag 发布时与 x86_64 作业共用同一 Release 的并发行为（已做幂等处理，但值得在一次真实 `v*` 推送上验证一次）。
6. 若后续想让 arm64 也出 ISO，可复用 `mkiso.sh` 思路换成 `grub-mkrescue` 的 arm64-efi 目标 + `qemu-efi-aarch64`，与当前 initrd 方案并存即可。
