import os
os.chdir('/sandbox/workspace/aether')

# README
p='README.md'; s=open(p).read()
anchor='| 应用商店 | Store 识别 `org.aether.*` 安装名'
row = (
"| Root Manager | 预装 **Root Manager**（`aurora-root`）：① 列出第三方应用并逐个 **Grant / Revoke** root（写入 `/var/lib/aet/permissions.db` 的 `<pkg>|root|1`，"
"被授予的应用启动时不再降 UID 并带 `AETHER_ROOTED=1`）；② 模块管理 `/data/aether_modules/<id>/`（`module.prop` / `post-fs-data.sh` / `service.sh`，"
"`disabled` 文件禁用，一键 **Install sample module**）；③ **Soft reboot**（aetherd `soft-reboot`：重载 desktop + shell，不重启内核）/ **Reboot** / **Power off** | 0.9.0 |\n"
"| 模块系统 | `/data/aether_modules/<id>/`：`module.prop`（id/name/version）、`post-fs-data.sh`（开机早期同步执行）、`service.sh`（后台常驻，日志 `/var/log/modules.log`）、`disabled` 停用标记；`aetherd` 启动时由 `run_modules()` 加载，镜像自带样本模块 `rootfs/usr/share/aether/modules/sample` | 0.9.0 |\n"
"| 自研浏览器 | 预装 **Aether Browser**（`aurora-browser`）：自研 HTML 解析与文本渲染引擎（不使用任何第三方浏览器内核）。地址栏（输入网址或搜索词，走 lite.duckduckgo）、后退/前进/刷新、`wget`/`curl` 抓取（CA 校验失败自动兜底）、"
"标题/段落/列表/`<hr>`/`<img alt>`、`<a href>` 可点击、实体解码、跳过 `<script>/<style>`、键盘与滚动条翻页。v1 不含 CSS 布局、内嵌图片与 JS | 0.9.0 |\n")
assert anchor in s
s=s.replace(anchor, row+anchor,1)
s=s.replace('aether-linux-0.8.0-x86_64.iso','aether-linux-0.9.0-x86_64.iso')
s=s.replace('版本：**0.8.0 "Forge"**','版本：**0.9.0 "Gale"**')
open(p,'w').write(s)

# ROADMAP
p='docs/ROADMAP.md'; s=open(p).read()
s=s.replace('## 0.9 规划（未完成，按优先级）','## 0.10 规划（未完成，按优先级）')
sec = '''## 0.9.0 "Gale"（当前）— Root 与浏览器

- [x] 预装 **Root Manager**（`aurora-root`）：第三方应用逐个 Grant / Revoke root（`permissions.db` 的 `<pkg>|root|1`）
- [x] 授予 root 的应用在 `launch_raw` 中不再降权，设置 `AETHER_ROOTED=1`（`root_granted()` 支持 `*` 通配）
- [x] 模块系统：`/data/aether_modules/<id>/`（`module.prop`、`post-fs-data.sh` 同步、`service.sh` 后台、`disabled`），`aetherd` 的 `run_modules()`，日志 `/var/log/modules.log`
- [x] 样本模块 `/usr/share/aether/modules/sample`，Root Manager 一键安装；列表内 Enable / Disable 切换
- [x] 电源操作：`aetherctl soft-reboot`（aetherd 杀 desktop/shell 后重新 `start_runlevel()`）、Reboot、Power off 均接入 Root Manager
- [x] 自研浏览器 **Aether Browser**（`aurora-browser`）：地址栏 + 后退/前进/刷新 + `wget`/`curl` 抓取 + 自研 HTML 解析（标题/段落/列表/链接/图片占位/实体/`<hr>`）+ 点击链接 + 滚动
- [ ] 浏览器后续：CSS 基础样式、表单输入、Cookie/本地存储、图片解码显示、JS 引擎（独立 AetherRT 脚本层）
- [ ] Firefox 移植：结论为不可行（目标环境无 GTK/X11/Wayland、无 Rust 工具链，体量超出镜像承载），改为自研浏览器
- [ ] 应用文件夹（长按拖动合并）仍延后（0.8 遗留）

'''
anchor='## 0.10 规划（未完成，按优先级）'
assert anchor in s
s=s.replace(anchor, sec+anchor,1)
s=s.replace('## 0.8.0 "Forge"（当前）— 安全与应用平台','## 0.8.0 "Forge" — 安全与应用平台')
open(p,'w').write(s)
print('docs ok')
