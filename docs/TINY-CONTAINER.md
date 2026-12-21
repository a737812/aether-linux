# Tiny Container → Aether 专版（进行中）

上游：`Cateners/tiny_container`（GPL-3.0，Kotlin/Gradle，applicationId `com.fct.tc4`，minSdk 28，arm64-v8a，AVNC + terminal-lib + CMake JNI）。

## 调研结论（读上游源码得到）
- 安装容器时 `ContainerManageViewModel` 从 `rootfs.tar.zst` 中提取根目录的 `.tiny.yaml` 解析为容器配置（`ConfigManager` 读写 `dataDir/<code>/.tiny.yaml`；字段含 `name`、`boot_command`、`feature[]`、`options[]`）。
- 启动后用 `.tiny.vnc`（unix socket）与容器内 VNC 服务通信，AVNC 通过 `UnixSocket` 参数连接；音频走 `.tiny.audio`，存储走 `.tiny.storage`，均位于 `filesDir/tmp/`。
- 因此 Aether 版 rootfs 必须提供：`.tiny.yaml`（指向 `AURORA_VNC=1` + `/usr/bin/aether-proot` 的启动命令）以及让 VNC 服务监听 `.tiny.vnc` 的适配（当前 `aurora-desktop` 的 VNC 监听 TCP 127.0.0.1:5900，需要加 unix socket 支持或在 rootfs 里用 socat/busybox 桥接）。

## 改造清单
1. fork 仓库 → 改 `applicationId`（如 `cd.aether.linux.tiny`）、`namespace`、`versionName`、应用名 `Aether Linux`（所有 `values*/strings.xml` 的 `tc4_app_name`）。
2. 图标：替换 `mipmap-*/ic_launcher*` 为 Aether 图标。
3. 内置 rootfs：CI 下载 `aether-proot-arm64.tar.zst` 放进 `app/src/main/assets/rootfs.tar.zst`（或首次启动时从 assets 拷贝），并在 rootfs 根放 `.tiny.yaml`（boot_command 启动 `aether-proot`）。
4. 让 `aurora-desktop` 的 VNC 后端支持 Unix socket 路径（`AURORA_VNC_SOCK`），或容器内加桥接。
5. 保持 GPL-3.0（上游许可），源码公开在 fork 仓库；CI 出 debug APK 并挂 Release。
