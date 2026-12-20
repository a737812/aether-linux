# Aether UID / 沙箱策略

| UID | 角色 | 说明 |
|---|---|---|
| 0 | root | 内核级进程：aetherd (PID 1)、内核线程 |
| 1–999 | 系统预留 | 系统服务账号（syslogd 等） |
| 1000 | `aether-core` | 系统核心进程账号（非 root 的 system daemon 将来使用） |
| 2000 | `aether` | 普通用户 / shell 用户（桌面用户的 home：`/home/aether`） |
| 10000–19999 | 应用沙箱 | 每个第三方包独占一个 UID，由 `aet` 自动分配，记录在 `/var/lib/aet/uids.db` |

## 应用沙箱（0.8.0 起）

- `aet install` 之后，桌面第一次启动该应用时，`aurora-desktop` 通过 `/var/lib/aet/uids.db` 给它分配一个 10000+ 的 UID；
- 应用进程以 `setgid(uid)` + `setuid(uid)` 启动（无法读写其他应用的文件，也无法写系统目录）；
- 应用私有目录：`/home/aether/.apps/<pkgid>/`（0700，属主为该应用 UID），作为应用的 `HOME`；
- 系统自带应用（aurora-* 等，`Exec` 不含 `aet run <pkgid>`）不参与沙箱。

## 权限

- 包的 `aether.appinfo` 里的 `permissions=` 声明权限（`gui`、`storage`、`network` …）；
- 首次启动缺权限时桌面弹「Permission request」授权框；允许后写入 `/var/lib/aet/permissions.db`（`pkgid|perm|1`）；全局允许记作 `*|perm|1`；
- 桌面启动器长按应用 → **App info** 可逐项授予/撤销，也可卸载；
- 应用运行中可用内建 `request_permission("perm")` 主动申请（AGP_PERM_REQ）。

## Bootloader 锁

- 默认 `LOCKED`（`/etc/aether/bootloader.conf`，带校验码）；
- 官方解锁（「Bootloader」应用 / `aetherctl unlock-bootloader`）保留全部数据；
- 若检测到状态文件被第三方篡改（校验不匹配），aetherd 判定为违规解锁：擦除 `/data/{home,var/lib/aet,var/cache/aet,etc/aether}` 数据并恢复 LOCKED。
