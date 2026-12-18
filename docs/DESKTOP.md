# Aurora Desktop 设计（极光桌面）

Aurora 是 Aether Linux 的官方桌面环境：一个自研的 **fbdev 合成器 + 窗口管理器 + 面板 + 启动器**，所有应用通过 **AGP（Aurora Graphics Protocol）** 绘制窗口。

## 1. 视觉

- 背景：深空藏蓝 `#0b1026` + 极光三色（青 `#7df9ff` → 蓝 `#5b8cff` → 紫 `#b66bff`）程序化渐变与光带
- 面板：底部 40px，深色半透明；左「Aether」开始按钮，中任务按钮，右时钟
- 窗口：圆角感标题栏（20px 高，标题左、`×` 右），1px 极光描边，聚焦窗口描边提亮
- 字体：内置 8×16 点阵 ASCII 字体（`common/font8x16.h`）

## 2. 运行模式

| 模式 | 说明 |
|---|---|
| 正常 | 打开 `/dev/fb0`（`FBIOGET_VSCREENINFO`/`FBIOPUT_VSCREENINFO` + `mmap`），扫描 `/dev/input/event*` |
| 测试 `AURORA_FAKE=1` | 使用内存帧缓冲，不依赖 fbdev/evdev；`AURORA_SHOT=/path.ppm` 在主循环若干帧后保存截图并退出（CI / 沙盒验证用） |
| 分辨率 | 跟随 fb；小于 800×600 时用 800×600 逻辑坐标缩放 |

启动就绪后在控制台输出 `AURORA_READY`。

## 3. 输入

- evdev：键盘（`EV_KEY`，用内置 keymap 转 ASCII）与鼠标（`EV_REL` 相对移动，或 `EV_ABS` 绝对坐标如 QEMU USB tablet；`BTN_LEFT`）
- 交互：
  - 点击「Aether」：打开/关闭启动器（应用网格，含内置应用与 `/usr/share/applications/*.desktop`）
  - 点击任务按钮：聚焦/最小化窗口
  - 点击窗口：聚焦并转发事件；点击 `×` 关闭（发送 `AGP_EV_CLOSE` 后销毁）
  - 拖动标题栏：移动窗口
  - 键盘：转发给聚焦窗口；`Esc` 关启动器
- 启动器项被点击：按 `.desktop` 的 `Exec=`（`aet run <id>`）`fork+exec` 启动应用；内置工具直接启动 `/usr/bin/aurora-*`

## 4. AGP 协议

Unix 流式 socket：`/run/aurora.sock`（可用环境变量 `AURORA_SOCK` 覆盖）。

**一个连接 = 一个窗口**。客户端连接后第一条消息必须是 `WIN_CREATE`。

所有消息为定长头 + 可选负载：

```c
struct agp_msg {
    uint32_t type;
    int32_t  v[6];
    uint32_t len;       /* 负载字节数，紧跟在头之后 */
};                      /* 32 字节 */
```

### 客户端 → 服务端

| type | v[] | 负载 | 含义 |
|---|---|---|---|
| 1 `AGP_WIN_CREATE` | v0=w, v1=h | 标题字符串 | 创建窗口 |
| 2 `AGP_FILL` | v0=x,v1=y,v2=w,v3=h,v4=color | — | 填充矩形（0xRRGGBB） |
| 3 `AGP_TEXT` | v0=x,v1=y,v2=color, v3=scale(1) | UTF-8 文本 | 8×16 点阵文本 |
| 4 `AGP_FLUSH` | — | — | 提交当前绘制缓冲到屏幕 |
| 5 `AGP_RECT` | v0=x,v1=y,v2=w,v3=h,v4=color,v5=t | — | 描边矩形（线宽 t） |
| 6 `AGP_CLOSE` | — | — | 请求关闭窗口 |

### 服务端 → 客户端

| type | v[] | 含义 |
|---|---|---|
| 10 `AGP_EV_KEY` | v0=ASCII, v1=修饰 | 键盘按下 |
| 11 `AGP_EV_MOUSE_DOWN` | v0=x,v1=y,v2=button | 窗口内坐标 |
| 12 `AGP_EV_MOUSE_UP` | v0=x,v1=y | |
| 13 `AGP_EV_MOUSE_MOVE` | v0=x,v1=y | |
| 14 `AGP_EV_CLOSE` | — | 桌面要求关闭 |
| 15 `AGP_EV_RESIZE` | v0=w,v1=h | |

客户端库（`common/agp_client.c`，同时被 `aetrt` 与原生 GUI 应用使用）：

```c
int  agp_open(const char *title, int w, int h);   /* 连接并建窗，返回 fd */
void agp_fill(int fd, int x, int y, int w, int h, uint32_t color);
void agp_text(int fd, int x, int y, uint32_t color, const char *s);
void agp_rect(int fd, int x, int y, int w, int h, uint32_t color, int t);
void agp_flush(int fd);
int  agp_poll(int fd, agp_event *ev, int timeout_ms);  /* >0 有事件 */
void agp_close(int fd);
```

服务端按连接维护窗口后备缓冲（`uint32_t w*h`），收到 `FILL/TEXT/RECT` 立即画入后备缓冲，收到 `FLUSH` 标记脏 → 合成器重绘。窗口被移动/遮挡后重绘直接复用后备缓冲，不丢内容。

## 5. 内置应用

| 程序 | 功能 |
|---|---|
| `aurora-term` | 终端：内建命令（help/clear/ls/cd/pwd/cat/echo/uname/date/whoami/aet/axp/reboot/poweroff）+ 通过 `fork+exec /bin/sh -c` 执行外部命令并回显输出 |
| `aurora-files` | 文件管理器：浏览目录，↑↓ 选择，Enter 进入/查看文本，Backspace 上级 |
| `aurora-store` | 应用商店：读取离线仓库 `/usr/share/aether/repo/index.txt`，Enter 一键 `aet install` |
| `aurora-settings` | 设置/系统信息：内核版本、内存、已装包数、桌面主题信息 |
| `aurora-edit` | 文本编辑器：打开/编辑/保存文件（Ctrl+S 或 F2 保存） |
| `aurora-calc` | 计算器：键盘输入四则表达式回车求值 |
| `aurora-about` | 关于 Aether Linux（徽标、版本、许可） |

## 6. 合成器实现要点

- 单线程 `poll()` 事件循环：监听 listening socket、各客户端 fd、evdev fd；超时 50ms 以刷新时钟与合帧
- Z 序：`zorder[]` 数组，聚焦窗口置顶
- 窗口几何：`(x, y, w, h)` 含标题栏 `TITLE_H=24`，内容区从 `y+TITLE_H` 开始
- 全屏重绘：背景缓存 + 按 z 序 blit 各窗口后备缓冲 + 面板 + 启动器遮罩
- 点击命中测试：启动器 → 面板 → 窗口（从顶到底）
- 无 fbdev 设备时也可工作于 `AURORA_FAKE` 模式，用 `AURORA_SHOT` 输出 PPM 便于 CI 断言画面非空
