# 软件源与仓库（REPOSITORIES）

Aether Linux 0.2.0 起支持 **远程软件源**，生态分为三个仓库：

| 仓库 | 角色 | 地址 |
|---|---|---|
| `aether-linux` | 主仓库：内核配置、系统组件、桌面、CI、ISO/Release | https://github.com/a737812/aether-linux |
| `aether-linux-repo` | **官方源**：官方构建出的 `.axp/.asp` + `index.txt`（主源 + Gitee 镜像） | https://github.com/a737812/aether-linux-repo · https://gitee.com/geeksy/aether-linux-repo |
| `aether-linux-community` | **极客仓库**：社区提交源码，GitHub PR + Actions 审核构建后发布 | https://github.com/a737812/aether-linux-community · https://gitee.com/geeksy/aether-linux-community |

## 源索引格式

`<base>/index.txt`，每行：

```
name|kind|version|description|filename|sha256
```

- 兼容旧 5 列格式（无 sha256 时跳过强制校验）
- `aet` 下载包后强制校验 `sha256`，不一致直接删除并报错

## 远程源配置

`/etc/aether/repo.conf`，每行一个源基础 URL（或通过环境变量 `AET_REMOTE=url1,url2` 覆盖），默认：

```
https://raw.githubusercontent.com/a737812/aether-linux-repo/main
https://gitee.com/geeksy/aether-linux-repo/raw/master
https://raw.githubusercontent.com/a737812/aether-linux-community/dist
https://gitee.com/geeksy/aether-linux-community/raw/master
```

`aet` 行为：

- `aet update`：对每个源下载 `index.txt` 到 `/var/lib/aet/remote/r<hash>/index.txt`；任一成功即返回 0
- `aet remote`：列出当前配置的远程源
- `aet search [kw]`：检索本地离线仓库 + 所有远程缓存索引（无缓存时自动 update 一次）
- `aet install <name>`：本地源优先，其次按顺序查远程源，下载到 `/var/lib/aet/downloads/` 后安装；依赖解析同样支持远程
- `aet install <url>`：直接下载安装（安装包自带 `aether.sha256` 条目校验）
- 下载工具：`wget`（ISO 内置 `/usr/bin/wget` 及全部依赖库），失败回退 `curl`

在图形界面里：**Aurora Store** 读取本地离线仓库；命令行 `aet` 额外支持远程源（`aet update` 后 `aet search` 会看到远程包）。

## 极客仓库审核机制（aether-linux-community）

1. 贡献者 Fork → 在 `packages/<name>/` 放 **源码**（`aether.appinfo` + `app.a` 或 `main.c`，可带 `icon.png`/`res/`）。
2. 提 PR 自动触发 **PR check**（`.github/workflows/pr-check.yml`）：
   - 从主仓库构建 `abcc` / `aet` 工具链；
   - 禁止 `packages/` 下存在 `.axp/.asp/.abc/.oat/.elf` 或 ELF 文件；
   - 用 `scripts/build-repo.sh` 真正编译、打包、检查字段（type/id/version/mode/entry）、包体 ≤ 1 MiB；
   - 结果写入 PR 的 Step Summary。
3. **人工审核**：CODEOWNERS `@a737812` 自动要求评审，需维护者 Approve 后合并。
4. **合并即发布**（`.github/workflows/build-repo.yml`）：自动重建包并发布到无保护的 `dist` 分支（平铺 `index.txt` + `*.axp`，提交人 `aether-bot`；`main` 只保留经审核的源码，受分支保护规则约束）。远程源地址：GitHub `.../raw/dist`，Gitee 镜像 `.../raw/master`。用户 `aet update && aet install geek-paint` 即可拉取。
5. 已上线验证：社区示例包 `geek-paint`、`geek-clock`（均通过 PR #1 流程合入 → 自动构建发布）。

## 官方源发布流程

主仓库发版时（打 `v*` tag），CI 构建的示例包即官方源内容（`out/repo/index.txt` + 4 个包），同步推送到 `aether-linux-repo` 并镜像到 Gitee。

## 示例

```sh
# 在 Aether Linux 0.2.0 中
aet remote                                   # 查看已配置源
aet update                                   # 刷新索引
aet search                                   # 本地 + 远程全部包
aet install fib                              # 从远程源拉取并安装（sha256 校验 + AOT）
aet install https://gitee.com/geeksy/aether-linux-community/raw/master/geek-paint.axp
```
