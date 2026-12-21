# AetherRT 字节码规范（AEBC v1）

AetherRT 是 Aether Linux 的类 ART 运行时：应用以字节码 `.abc` 分发，安装期由 `aot` 翻译为原生 ELF（`.oat`），否则由 `avm` 解释执行。

## 1. 类型模型

值统一为 64 位有符号整数（`int64`）：

- `int`：整数
- `string`：`char*` 指针（堆上分配，运行时库管理）
- `array`：`int64*` 指针，`array[-1]` 存长度（即 `arr[-1]`），元素为 `int64`
- 类型由编译器静态跟踪，运行时不做动态类型检查

## 2. 文件格式

全小端：

```
偏移  大小  内容
0     4     魔数 "AEBC"
4     2     版本 = 1
6     2     标志 = 0
8     4     常量池数 nconst
12    4     函数数 nfunc
16    4     全局变量数 nglob
20    4     入口函数索引 entry（通常为 main 的索引）
24    ...   常量池：nconst 个 [u32 len][bytes]
...   ...   函数表：nfunc 个：
               [u32 name_len][name]
               [u16 nlocals][u16 nparams]
               [u32 code_len][code...]
```

## 3. 指令集

每条指令 1 字节操作码，后跟操作数（小端）。`rel32` 为相对**下一条指令**的有符号偏移。

| 码 | 助记符 | 操作数 | 语义 |
|---|---|---|---|
| 0x00 | `nop` | | — |
| 0x01 | `push i32` | i32 | 压入常量 |
| 0x02 | `pushs idx` | u32 | 压入常量池字符串 |
| 0x03 | `load slot` | u16 | 压入局部变量 |
| 0x04 | `store slot` | u16 | 弹出到局部变量 |
| 0x05 | `gload idx` | u32 | 压入全局 |
| 0x06 | `gstore idx` | u32 | 弹出到全局 |
| 0x07 | `pop` | | 丢弃栈顶 |
| 0x08 | `dup` | | 复制栈顶 |
| 0x10 | `add` | | b=pop,a=pop,push(a+b) |
| 0x11 | `sub` | | a-b |
| 0x12 | `mul` | | a*b |
| 0x13 | `div` | | a/b（除零→0） |
| 0x14 | `mod` | | a%b |
| 0x15 | `neg` | | -a |
| 0x16 | `band` | | a&b |
| 0x17 | `bor` | | a\|b |
| 0x18 | `bnot` | | ~a |
| 0x19 | `bxor` | | a^b |
| 0x1a | `shl` | | a<<(b&63) |
| 0x1b | `shr` | | a>>(b&63)（算术右移） |
| 0x20 | `eq` | | a==b → 0/1（整数比较） |
| 0x21 | `ne` | | a!=b |
| 0x22 | `lt` | | a<b |
| 0x23 | `le` | | a<=b |
| 0x24 | `gt` | | a>b |
| 0x25 | `ge` | | a>=b |
| 0x26 | `lnot` | | !a |
| 0x28 | `jmp rel32` | i32 | 跳转 |
| 0x29 | `jz rel32` | i32 | pop，为 0 跳转 |
| 0x2a | `jnz rel32` | i32 | pop，非 0 跳转 |
| 0x30 | `call fidx` | u32 | 调用函数（参数在栈上，按参数顺序从栈底到栈顶），压入返回值 |
| 0x31 | `calln nidx` | u32 | 调用 native 函数，压入返回值 |
| 0x32 | `ret` | | 弹出返回值返回（栈空返回 0） |
| 0x40 | `newarr` | | pop 长度 n → push 新数组 |
| 0x41 | `aload` | | pop 下标 i, pop 数组 a → push a[i] |
| 0x42 | `astore` | | pop 值 v, pop 下标 i, pop 数组 a → a[i]=v（无返回值） |
| 0x43 | `alen` | | pop 数组 a → push 长度 |
| 0x50 | `halt` | | 结束程序（返回 0） |

## 4. Native 函数表（固定编号）

| idx | 函数 | 签名 | 说明 |
|---|---|---|---|
| 0 | `print` | `(any) -> 0` | 打印并换行（按调用方静态类型选 `print_int`/`print_str`） |
| 1 | `print_int` | `(i64) -> 0` | |
| 2 | `print_str` | `(str) -> 0` | 打印并换行 |
| 3 | `str_len` | `(str) -> i64` | |
| 4 | `str_concat` | `(a,b) -> str` | |
| 5 | `str_eq` | `(a,b) -> 0/1` | |
| 6 | `read_line` | `() -> str` | 读一行（去掉换行） |
| 7 | `exit` | `(code) -> 0` | 退出进程 |
| 8 | `time_ms` | `() -> i64` | 毫秒时间戳 |
| 9 | `rand` | `() -> i64` | 0..32767 |
| 10 | `sleep_ms` | `(ms) -> 0` | |
| 11 | `file_read` | `(path) -> str` | 失败返回空串 |
| 12 | `file_write` | `(path, data) -> 0/1` | 1=成功 |
| 13 | `arg_count` | `() -> i64` | |
| 14 | `arg_get` | `(i) -> str` | |
| 15 | `to_int` | `(str) -> i64` | 解析失败 0 |
| 16 | `to_str` | `(i64) -> str` | |
| 17 | `str_sub` | `(s, pos, len) -> str` | |
| 18 | `gui_open` | `(title, w, h) -> fd` | 打开 Aurora 窗口，失败 <0 |
| 19 | `gui_close` | `(fd) -> 0` | |
| 20 | `gui_fill` | `(fd,x,y,w,h,color)` | 填充矩形，color=0xRRGGBB |
| 21 | `gui_text` | `(fd,x,y,color,str)` | 绘制文本（8x16） |
| 22 | `gui_flush` | `(fd) -> 0` | 提交 framebuffer |
| 23 | `gui_poll` | `(fd) -> 事件类型` | 非阻塞：0 无 / 1 按键 / 2 鼠标按下 / 3 鼠标松开 / 4 鼠标移动 / 5 窗口关闭 |
| 24 | `gui_evt_a` | `(fd) -> i64` | 键=ASCII 码；鼠标=x |
| 25 | `gui_evt_b` | `(fd) -> i64` | 鼠标=y |
| 26 | `gui_width` | `(fd) -> i64` | 窗口宽 |
| 27 | `gui_height` | `(fd) -> i64` | 窗口高 |
| 28 | `gui_rect` | `(fd,x,y,w,h,color)` | 描边矩形（4px） |
| 30 | `gui_button` | `(fd,x,y,w,h,label)` | 绘制标准控件按钮（深蓝底 + 青色高亮边 + 居中文字），自动裁剪到窗口内 |
| 31 | `gui_click_hit` | `(x,y,w,h)` | 最近一次鼠标按下（`gui_poll` 返回 2）是否落在该矩形内；命中则消费这次点击并返回 1，可连续判断多个控件 |
| 29 | `exec_cmd` | `(cmd) -> i64` | **已禁用（2.6.1 安全修复 S3）**：调用直接返回 -1 并记录日志，不执行任何命令 |
| 32 | `request_permission` | `(name) -> i64` | 向桌面请求权限（AGP_PERM_REQ） |
| 33 | `open_file` | `(path) -> i64` | 桌面 "open with" 选择器 |
| 34 | `gui_input` | `(fd,x,y,w,h,text)` | 文本输入框（深色底 + 强调边 + 文字），自动裁剪 |
| 35 | `gui_list` | `(fd,x,y,w,h,count)` | 列表容器外框 |
| 36 | `gui_list_item` | `(fd,x,y,w,h,selected,label)` | 列表行；选中时高亮底色 + 左侧青色指示条 |
| 37 | `gui_input_hit` | `(x,y,w,h) -> i64` | 与 `gui_click_hit` 相同的输入框点击命中判定 |

`gui_*` 通过 AGP 协议（见 DESKTOP.md）与桌面合成器通信；`aetrt.aetrt_native(idx, args, argc)` 统一分派，`avm` 与 AOT 生成的 `.oat` 共用同一份 `aetrt.c`。

## 5. Aether-C 语言（`abcc` 输入）

类 C 子集，后缀 `.a`：

- 顶层：全局变量 `int g = 0;` / `string g = "x";`，函数 `int f(int a, string b) { ... }`
- 类型：`int`、`string`、`int`（数组 `int a[10]` 仅函数内局部）
- 语句：变量声明、赋值、`if / else`、`while`、`for (init; cond; step)`、`break`、`continue`、`return`、表达式语句
- 表达式：`+ - * / %`、`== != < <= > >=`、`&& || !`、函数调用、下标、括号、字符串字面量；字符串 `+` 走 `str_concat`，`==` 走 `str_eq`
- 内建函数：`print(x)`、`str_len`、`str_eq`、`read_line`、`time_ms`、`rand`、`sleep_ms`、`exit`、`file_read`、`file_write`、`to_int`、`to_str`、`str_sub`、`arg_count`、`arg_get`、`gui_open`、`gui_close`、`gui_fill`、`gui_text`、`gui_rect`、`gui_button`、`gui_click_hit`、`gui_input`、`gui_list`、`gui_list_item`、`gui_input_hit`、`gui_flush`、`gui_poll`、`gui_evt_a`、`gui_evt_b`、`gui_width`、`gui_height`、`exec_cmd`

示例：

```
int fib(int n) {
  if (n < 2) { return n; }
  return fib(n - 1) + fib(n - 2);
}
int main() {
  int i = 0;
  while (i < 10) {
    print("fib = ");
    print(fib(i));
    i = i + 1;
  }
  return 0;
}
```

## 6. 翻译流水线

```
app.a ──abcc──▶ app.abc ──aot──▶ app.c ──tcc──▶ app.oat (原生 ELF)
                   │
                   └──avm run──▶ x86_64 机器码 JIT（默认，失败回退解释器）
app.aba ──abcasm──▶ app.abc
```

### 运行期 JIT（2.5.0 起：x86_64 + ARM64）

`avm` 内置 x86_64 机器码 JIT（`system/runtime/jit_x64.c`）。函数首次被调用时，
其字节码被直接翻译为原生 x86_64 指令（`mmap` RW → 写入 → `mprotect` RX），之后
直接以函数指针调用：

- `r12` = 虚拟机上下文，`rbx` = 操作数栈深度，`r13` = 值栈，`r14` = 局部变量区
- 栈操作、算术/位运算/比较/分支、`load/store`、`gload/gstore`、`push/pushs`、
  `jmp/jz/jnz` 全部生成原生指令；`div/mod`、函数调用、原生内建、数组操作调用 C helper
- 编译前做栈深度数据流校验（每个字节码位置栈深度一致且不越界），不通过或含非法
  指令的函数回退解释器，保证生成代码内存安全
- `AETHER_JIT=0` 关闭 JIT；`AETHER_JIT_DUMP=1` 可把生成代码导出到 `/tmp/jit-f*.bin`
  以便 `objdump` 检查
- ARM64：`jit_arm64.c` 生成 AArch64 机器码（x19=ctx/x20=sp/x21=st/x22=locals，C helper 处理 div/mod/数组/内建），qemu-aarch64 下与解释器逐项对比；其他架构回退解释器；安装期 `aot` 通路保留

AOT 输出代码把每条字节码翻译为对显式栈数组的操作，`calln` 直接内联为 `aetrt_native` 调用，函数间调用直接 C 调用，消除解释器的取指/分发开销。`.oat` 是标准 ELF 可执行文件，但命名沿用 ART 的 "oat" 概念。

## 7. 安装期 AOT

`aet install app.axp` 时若 `mode=bytecode`：

```
aot code/app.abc -o /var/cache/aet/oat/<id>/app.oat
```

`aot` 自动选择编译器：`$AOT_CC` → `tcc` → `gcc` → `cc`，并附带 `/usr/share/aether/rt/aetrt.c` 与头文件路径。翻译失败（如无编译器）不阻断安装，运行时回退 `avm`。
