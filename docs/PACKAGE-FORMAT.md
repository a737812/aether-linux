# Aether 包格式规范（v1）

Aether 的包分为两种，共用同一个 ZIP 容器：

| 类型 | 扩展名 | 全称 | 用途 | 元数据文件 |
|---|---|---|---|---|
| 软件包 | `.asp` | Aether Software Package | 系统组件、库、运行时、命令行工具；可被依赖 | `aether.pkginfo` |
| 安装包 | `.axp` | Aether eXecutable Package | 面向用户的应用（类似 Android APK）；带图标与桌面入口 | `aether.appinfo` |

容器：标准 ZIP（条目可用 STORE 或 DEFLATE）。元数据文件必须是**第一个**条目，且用 UTF-8 文本，格式为 `key=value` 每行一条（`#` 开头为注释）。

## 1. 软件包 `.asp`

```
foo.asp
├── aether.pkginfo          # 必须，第一条目
├── files/                  # 必须。files/ 下的相对路径按根目录安装
│   └── usr/bin/foo
├── hooks/post-install      # 可选，安装后以 sh 执行（$AET_ROOT 为根，默认 /）
└── aether.sha256           # 可选，条目路径→SHA-256 校验清单
```

`aether.pkginfo` 字段：

| 字段 | 必须 | 说明 |
|---|---|---|
| `type=software` | 是 | 固定值 |
| `name` | 是 | 包名，小写字母数字 `-_.`，唯一 |
| `version` | 是 | 如 `1.0.0` |
| `arch` | 否 | `any` / `x86_64` / `aarch64`，默认 `any` |
| `description` | 否 | 一句话描述 |
| `depends` | 否 | 逗号分隔的包名，安装前递归解析 |
| `provides` | 否 | 逗号分隔的虚拟能力 |
| `maintainer` | 否 | 维护者 |

安装行为：解包 `files/*` 到 `${AET_ROOT}/<路径>`，记录文件清单到 `/var/lib/aet/files/<name>.list`，写入 `/var/lib/aet/installed.db`。

## 2. 安装包 `.axp`

```
bar.axp
├── aether.appinfo          # 必须，第一条目
├── icon.png                # 可选，应用图标（0.1 桌面用程序化图标，保留字段）
├── code/                   # 必须，二者其一：
│   ├── app                 #   mode=native：原生 ELF 可执行文件
│   └── app.abc             #   mode=bytecode：Aether 字节码
├── res/                    # 可选，应用资源
└── aether.sha256           # 可选，校验清单
```

`aether.appinfo` 字段：

| 字段 | 必须 | 说明 |
|---|---|---|
| `type=application` | 是 | 固定值 |
| `id` | 是 | 反向域名风格，如 `org.aether.hello`，唯一 |
| `name` | 是 | 英文显示名 |
| `name.zh` | 否 | 中文显示名 |
| `version` | 是 | 版本号 |
| `mode` | 是 | `native` 或 `bytecode` |
| `entry` | 是 | `native` 时为 `code/app`；`bytecode` 时为 `code/app.abc` |
| `category` | 否 | `Utility` / `Development` / `Game` / `Graphics` / `System` |
| `description` | 否 | 描述 |
| `description.zh` | 否 | 中文描述 |
| `depends` | 否 | 依赖的 `.asp` 软件包，安装前解析 |
| `permissions` | 否 | 逗号分隔：`net` `files` `exec` `gui`（0.1 声明用，预留执行时校验） |
| `terminal` | 否 | `1` 表示命令行应用，不生成图形入口（默认 `0`） |

安装行为：

1. 校验 `aether.sha256`（若存在）。
2. 解包到 `/usr/share/aether/apps/<id>/`。
3. 生成桌面入口 `/usr/share/applications/<id>.desktop`：
   ```ini
   [Desktop Entry]
   Type=Application
   Name=<name>
   Name[zh]=<name.zh>
   Comment=<description>
   Exec=aet run <id>
   Icon=<id>
   Categories=<category>;
   ```
4. `mode=bytecode` 且系统存在编译器（`/usr/bin/tcc` 或 `cc`）时调用 `aot` 把 `code/app.abc` 翻译成 `/var/cache/aet/oat/<id>/app.oat`（类 ART 的 dex2oat 安装期 AOT）。
5. 写入 installed.db。

### 运行 `.axp`

`aet run <id>`（桌面 Exec 调用的入口）：

| 情况 | 执行 |
|---|---|
| `mode=native` | `exec` `code/app` |
| `mode=bytecode` 且存在 `app.oat` | `exec` `app.oat` |
| `mode=bytecode` 且无 oat | `avm run code/app.abc`（解释执行） |

无 oat 时（例如系统没有 tcc）首次运行会尝试 `aot` 翻译，失败则回退解释器，保证应用永远能跑。

## 3. SHA-256 校验清单 `aether.sha256`

纯文本，每行 `<sha256-hex>  <zip内路径>`（除清单文件本身外所有条目）。`aet install` 时逐条目校验，不匹配立即中止。

## 4. 本地仓库

离线仓库目录（默认 `/usr/share/aether/repo`，可在 `/etc/aether/repo.conf` 增加更多 `repo=<dir>`）：

```
/usr/share/aether/repo/
├── index.txt      # 每行：name|kind|version|description|filename
├── *.asp
└── *.axp
```

`aet install <name>` 先在已安装库查找，再从 index.txt 找到文件名并安装。

## 5. 示例

```bash
# 软件包
mkdir -p pkg/files/usr/bin
cp mytool pkg/files/usr/bin/
cat > pkg/aether.pkginfo <<'EOF'
type=software
name=mytool
version=1.0.0
description=My CLI tool
EOF
aet build pkg -o mytool.asp
aet install mytool.asp

# 安装包（字节码）
cat > pkg/aether.appinfo <<'EOF'
type=application
id=org.aether.hello
name=Hello
name.zh=你好
version=1.0.0
mode=bytecode
entry=code/app.abc
category=Utility
permissions=gui
EOF
aet build pkg -o hello.axp
aet install hello.axp     # 自动 aot 成 app.oat
aet run org.aether.hello
```
