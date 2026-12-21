/* abcc — Aether-C compiler: .a source -> .abc bytecode
 * Subset: int, string, arrays, if/else, while, for, break, continue, return,
 * functions, globals, builtins (docs/ABC-SPEC.md §5). */
#include "abc.h"
#include "aetrt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>

/* ---------------- tokens ---------------- */
enum { TK_EOF, TK_IDENT, TK_NUM, TK_STR, TK_PUNCT, TK_KW };
typedef struct { int kind; char text[256]; long long val; int line; } Tok;
static Tok *toks; static int ntok, tpos;

static const char *keywords[] = { "int", "string", "void", "if", "else", "while", "for",
    "return", "break", "continue", NULL };

static void die(int line, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "abcc: line %d: ", line);
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

static void add_tok(int kind, const char *s, int len, long long val, int line) {
    if (ntok % 1024 == 0) toks = (Tok *)realloc(toks, sizeof(Tok) * (size_t)(ntok + 1024));
    Tok *t = &toks[ntok++];
    t->kind = kind;
    if (len > 255) len = 255;
    memcpy(t->text, s, (size_t)len); t->text[len] = 0;
    t->val = val; t->line = line;
}

static void tokenize(const char *src) {
    int i = 0, line = 1;
    while (src[i]) {
        char c = src[i];
        if (c == '\n') { line++; i++; continue; }
        if (isspace((unsigned char)c)) { i++; continue; }
        if (c == '/' && src[i + 1] == '/') { while (src[i] && src[i] != '\n') i++; continue; }
        if (c == '/' && src[i + 1] == '*') {
            i += 2;
            while (src[i] && !(src[i] == '*' && src[i + 1] == '/')) { if (src[i] == '\n') line++; i++; }
            if (src[i]) i += 2;
            continue;
        }
        if (isalpha((unsigned char)c) || c == '_') {
            int s = i, len, kw = 0;
            while (isalnum((unsigned char)src[i]) || src[i] == '_') i++;
            len = i - s;
            for (int k = 0; keywords[k]; k++)
                if ((int)strlen(keywords[k]) == len && strncmp(src + s, keywords[k], (size_t)len) == 0) kw = 1;
            add_tok(kw ? TK_KW : TK_IDENT, src + s, len, 0, line);
            continue;
        }
        if (isdigit((unsigned char)c)) {
            int s = i; long long v = 0;
            if (c == '0' && (src[i + 1] == 'x' || src[i + 1] == 'X')) {
                i += 2;
                while (isxdigit((unsigned char)src[i]) && i - s < 18) {
                    char h = src[i];
                    int d = (h >= '0' && h <= '9') ? h - '0' : ((h | 32) - 'a' + 10);
                    v = v * 16 + d; i++;
                }
            } else {
                while (isdigit((unsigned char)src[i])) { v = v * 10 + (src[i] - '0'); i++; }
            }
            add_tok(TK_NUM, src + s, i - s, v, line);
            continue;
        }
        if (c == '"') {
            char buf[256]; int n = 0, ln = line;
            i++;
            while (src[i] && src[i] != '"') {
                char ch = src[i++];
                if (ch == '\\' && src[i]) {
                    char e = src[i++];
                    if (e == 'n') ch = '\n';
                    else if (e == 't') ch = '\t';
                    else if (e == '0') ch = 0;
                    else if (e == '\\') ch = '\\';
                    else if (e == '"') ch = '"';
                    else ch = e;
                }
                if (n < 255) buf[n++] = ch;
            }
            if (src[i] != '"') die(ln, "unterminated string");
            i++;
            add_tok(TK_STR, buf, n, 0, ln);
            continue;
        }
        if (i + 1 < (int)strlen(src) &&
            ((c == '=' && src[i + 1] == '=') || (c == '!' && src[i + 1] == '=') ||
             (c == '<' && src[i + 1] == '=') || (c == '>' && src[i + 1] == '=') ||
             (c == '<' && src[i + 1] == '<') || (c == '>' && src[i + 1] == '>') ||
             (c == '&' && src[i + 1] == '&') || (c == '|' && src[i + 1] == '|'))) {
            char two[3] = { c, src[i + 1], 0 };
            add_tok(TK_PUNCT, two, 2, 0, line);
            i += 2; continue;
        }
        if (c && strchr("+-*/%(){}[];,<>=!&|^~", c)) {
            char one[2] = { c, 0 };
            add_tok(TK_PUNCT, one, 1, 0, line);
            i++; continue;
        }
        die(line, "unexpected character '%c'", c);
    }
    add_tok(TK_EOF, "", 0, 0, line);
}

static Tok *cur(void) { return &toks[tpos]; }
static Tok *peek(int k) { return &toks[tpos + k < ntok ? tpos + k : ntok - 1]; }
static int is_p(const char *s) { return cur()->kind == TK_PUNCT && strcmp(cur()->text, s) == 0; }
static int is_kw(const char *s) { return cur()->kind == TK_KW && strcmp(cur()->text, s) == 0; }
static void next(void) { if (tpos < ntok - 1) tpos++; }
static void expect(const char *s) {
    if (strcmp(cur()->text, s) != 0) die(cur()->line, "expected '%s' but got '%s'", s, cur()->text);
    next();
}

/* ---------------- types & symbols ---------------- */
enum { TY_INT = 1, TY_STR = 2, TY_VOID = 3 };

typedef struct { char name[64]; int type; int slot; } Local;
typedef struct { char name[64]; int type; int idx; } Global;
typedef struct {
    char name[64]; int nparams; int nlocals; int defined; int rettype;
    uint8_t *code; uint32_t len, cap;
} Func;

static Func *funcs; static int nfunc;
static Func g_tmp;                      /* scratch code buffer for for-step */
static Func *g_out = NULL;              /* where emit goes */
static Global *globals; static int nglob;
static Local locals[256]; static int nlocals;
static int saw_main = -1;

static Func *out(void) { return g_out; }
static void emit1(int b) {
    Func *f = out();
    if (f->len + 1 > f->cap) { f->cap = f->cap ? f->cap * 2 : 256; f->code = (uint8_t *)realloc(f->code, f->cap); }
    f->code[f->len++] = (uint8_t)b;
}
static void emit32(uint32_t v) {
    emit1((int)(v & 0xff)); emit1((int)((v >> 8) & 0xff));
    emit1((int)((v >> 16) & 0xff)); emit1((int)((v >> 24) & 0xff));
}
static void emit16(uint16_t v) { emit1(v & 0xff); emit1((v >> 8) & 0xff); }
static void patch32(uint32_t at, int32_t v) {
    Func *f = out();
    f->code[at] = (uint8_t)(v & 0xff); f->code[at + 1] = (uint8_t)((v >> 8) & 0xff);
    f->code[at + 2] = (uint8_t)((v >> 16) & 0xff); f->code[at + 3] = (uint8_t)((v >> 24) & 0xff);
}
static uint32_t emit_jmp(uint8_t op) { emit1(op); uint32_t at = out()->len; emit32(0); return at; }
static uint32_t here(void) { return out()->len; }
static void patch_to(uint32_t at, uint32_t target) { patch32(at, (int32_t)((int64_t)target - (int64_t)(at + 4))); }
static void patch_here(uint32_t at) { patch_to(at, here()); }

/* const pool */
static char *consts[4096]; static int nconst;
static uint32_t const_idx(const char *s) {
    for (int i = 0; i < nconst; i++) if (strcmp(consts[i], s) == 0) return (uint32_t)i;
    if (nconst >= 4096) die(cur()->line, "too many string constants");
    consts[nconst] = strdup(s);
    return (uint32_t)nconst++;
}

static int func_idx(const char *name) {
    for (int i = 0; i < nfunc; i++) if (strcmp(funcs[i].name, name) == 0) return i;
    if (nfunc >= 4096) die(cur()->line, "too many functions");
    funcs = (Func *)realloc(funcs, sizeof(Func) * (size_t)(nfunc + 1));
    memset(&funcs[nfunc], 0, sizeof(Func));
    snprintf(funcs[nfunc].name, sizeof(funcs[nfunc].name), "%s", name);
    funcs[nfunc].nparams = 0;
    return nfunc++;
}

typedef struct { int brk[64]; int nbrk; int cont[64]; int ncont; } Loop;
static Loop loops[32]; static int nloop;

typedef struct { int gidx; int type; int32_t ival; int alen; char sval[256]; } GInit;
static GInit ginits[512]; static int nginits;

/* ---------------- builtins ---------------- */
typedef struct { const char *name; int native; int nargs; int ret; int at[8]; } Builtin;
static const Builtin builtins[] = {
    { "str_len",  NAT_STR_LEN,  1, TY_INT, {TY_STR} },
    { "str_eq",   NAT_STR_EQ,   2, TY_INT, {TY_STR, TY_STR} },
    { "read_line",NAT_READ_LINE,0, TY_STR, {0} },
    { "time_ms",  NAT_TIME_MS,  0, TY_INT, {0} },
    { "rand",     NAT_RAND,     0, TY_INT, {0} },
    { "sleep_ms", NAT_SLEEP_MS, 1, TY_INT, {TY_INT} },
    { "exit",     NAT_EXIT,     1, TY_INT, {TY_INT} },
    { "file_read",NAT_FILE_READ,1, TY_STR, {TY_STR} },
    { "file_write",NAT_FILE_WRITE,2,TY_INT,{TY_STR,TY_STR} },
    { "to_int",   NAT_TO_INT,   1, TY_INT, {TY_STR} },
    { "to_str",   NAT_TO_STR,   1, TY_STR, {TY_INT} },
    { "str_sub",  NAT_STR_SUB,  3, TY_STR, {TY_STR,TY_INT,TY_INT} },
    { "arg_count",NAT_ARG_COUNT,0, TY_INT, {0} },
    { "arg_get",  NAT_ARG_GET,  1, TY_STR, {TY_INT} },
    { "gui_open", NAT_GUI_OPEN, 3, TY_INT, {TY_STR,TY_INT,TY_INT} },
    { "gui_close",NAT_GUI_CLOSE,1, TY_INT, {TY_INT} },
    { "gui_fill", NAT_GUI_FILL, 6, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT,TY_INT,TY_INT} },
    { "gui_text", NAT_GUI_TEXT, 5, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT,TY_STR} },
    { "gui_flush",NAT_GUI_FLUSH,1, TY_INT, {TY_INT} },
    { "gui_poll", NAT_GUI_POLL, 1, TY_INT, {TY_INT} },
    { "gui_evt_a",NAT_GUI_EVT_A,1, TY_INT, {TY_INT} },
    { "gui_evt_b",NAT_GUI_EVT_B,1, TY_INT, {TY_INT} },
    { "gui_width",NAT_GUI_WIDTH,1, TY_INT, {TY_INT} },
    { "gui_height",NAT_GUI_HEIGHT,1,TY_INT, {TY_INT} },
    { "gui_rect", NAT_GUI_RECT, 6, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT,TY_INT,TY_INT} },
    { "gui_button", NAT_GUI_BUTTON, 6, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT,TY_INT,TY_STR} },
    { "gui_click_hit", NAT_GUI_CLICK_HIT, 4, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT} },
    { "request_permission", NAT_PERM_REQ, 1, TY_INT, {TY_STR} },
    { "open_file", NAT_OPEN_FILE, 1, TY_INT, {TY_STR} },
    { "exec_cmd", NAT_EXEC_CMD, 1, TY_INT, {TY_STR} },
    { "gui_input", NAT_GUI_INPUT, 6, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT,TY_INT,TY_STR} },
    { "gui_list", NAT_GUI_LIST, 6, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT,TY_INT,TY_INT} },
    { "gui_list_item", NAT_GUI_LIST_ITEM, 7, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT,TY_INT,TY_INT,TY_STR} },
    { "gui_input_hit", NAT_GUI_INPUT_HIT, 4, TY_INT, {TY_INT,TY_INT,TY_INT,TY_INT} },
    { NULL, 0, 0, 0, {0} }
};

static int parse_expr(int *type_out);
static void parse_stmt(void);
static void parse_block(void);
static int parse_type(void);

static int find_local(const char *name) {
    for (int i = 0; i < nlocals; i++) if (strcmp(locals[i].name, name) == 0) return i;
    return -1;
}
static int find_global(const char *name) {
    for (int i = 0; i < nglob; i++) if (strcmp(globals[i].name, name) == 0) return i;
    return -1;
}
static int add_local(const char *name, int ty, int line) {
    int li = find_local(name);
    if (li >= 0) return locals[li].slot;
    if (nlocals >= 250) die(line, "too many local variables");
    snprintf(locals[nlocals].name, sizeof(locals[nlocals].name), "%s", name);
    locals[nlocals].type = ty;
    locals[nlocals].slot = nlocals;
    return nlocals++;
}

/* ---------------- expression codegen ---------------- */
static int parse_primary(int *t) {
    Tok *tk = cur();
    if (tk->kind == TK_NUM) {
        emit1(OP_PUSH); emit32((uint32_t)tk->val); next(); *t = TY_INT; return 0;
    }
    if (tk->kind == TK_STR) {
        uint32_t ci = const_idx(tk->text);
        emit1(OP_PUSHS); emit32(ci); next(); *t = TY_STR; return 0;
    }
    if (is_p("(")) {
        next();
        if (parse_expr(t) < 0) return -1;
        expect(")");
        return 0;
    }
    if (is_p("-")) {
        next();
        if (parse_primary(t) < 0) return -1;
        if (*t == TY_STR) die(tk->line, "cannot negate string");
        emit1(OP_NEG); *t = TY_INT; return 0;
    }
    if (is_p("!")) {
        next();
        if (parse_expr(t) < 0) return -1;
        if (*t == TY_STR) die(tk->line, "cannot apply ! to string");
        emit1(OP_LNOT); *t = TY_INT; return 0;
    }
    if (is_p("~")) {
        next();
        if (parse_primary(t) < 0) return -1;
        if (*t == TY_STR) die(tk->line, "cannot apply ~ to string");
        emit1(OP_BNOT); *t = TY_INT; return 0;
    }
    if (tk->kind == TK_IDENT) {
        char name[64]; int line = tk->line;
        strncpy(name, tk->text, 63); name[63] = 0;
        next();
        if (is_p("(")) { /* call */
            next();
            if (strcmp(name, "print") == 0) {
                int at;
                if (parse_expr(&at) < 0) return -1;
                expect(")");
                emit1(OP_CALLN); emit32(at == TY_STR ? NAT_PRINT_STR : NAT_PRINT_INT);
                *t = TY_INT; return 0;
            }
            const Builtin *b = NULL;
            for (int i = 0; builtins[i].name; i++) if (strcmp(builtins[i].name, name) == 0) { b = &builtins[i]; break; }
            if (b) {
                for (int i = 0; i < b->nargs; i++) {
                    int at;
                    if (i > 0) expect(",");
                    if (parse_expr(&at) < 0) return -1;
                    if (b->at[i] == TY_STR && at != TY_STR) die(line, "arg %d of %s must be string", i + 1, b->name);
                    if (b->at[i] == TY_INT && at != TY_INT) die(line, "arg %d of %s must be int", i + 1, b->name);
                }
                expect(")");
                emit1(OP_CALLN); emit32((uint32_t)b->native);
                *t = b->ret; return 0;
            }
            int fi = func_idx(name);
            int n = 0;
            if (!is_p(")")) {
                for (;;) {
                    int at;
                    if (parse_expr(&at) < 0) return -1;
                    n++;
                    if (is_p(",")) { next(); continue; }
                    break;
                }
            }
            expect(")");
            if (funcs[fi].defined && n != funcs[fi].nparams)
                die(line, "function '%s' expects %d args, got %d", name, funcs[fi].nparams, n);
            emit1(OP_CALL); emit32((uint32_t)fi);
            *t = funcs[fi].rettype ? funcs[fi].rettype : TY_INT;
            return 0;
        }
        if (is_p("[")) {
            next();
            int li = find_local(name);
            if (li >= 0) { emit1(OP_LOAD); emit16((uint16_t)locals[li].slot); }
            else {
                int gi = find_global(name);
                if (gi < 0) die(line, "undefined variable '%s'", name);
                emit1(OP_GLOAD); emit32((uint32_t)globals[gi].idx);
            }
            int it;
            if (parse_expr(&it) < 0) return -1;
            expect("]");
            emit1(OP_ALOAD); *t = TY_INT; return 0;
        }
        int li = find_local(name);
        if (li >= 0) { emit1(OP_LOAD); emit16((uint16_t)locals[li].slot); *t = locals[li].type; return 0; }
        int gi = find_global(name);
        if (gi >= 0) { emit1(OP_GLOAD); emit32((uint32_t)globals[gi].idx); *t = globals[gi].type; return 0; }
        die(line, "undefined identifier '%s'", name);
    }
    die(tk->line, "unexpected token '%s' in expression", tk->text);
    return -1;
}

static int parse_mul(int *t) {
    if (parse_primary(t) < 0) return -1;
    while (is_p("*") || is_p("/") || is_p("%")) {
        char op = cur()->text[0]; next();
        int rt;
        if (parse_primary(&rt) < 0) return -1;
        if (*t == TY_STR || rt == TY_STR) die(cur()->line, "arithmetic on string");
        emit1(op == '*' ? OP_MUL : op == '/' ? OP_DIV : OP_MOD); *t = TY_INT;
    }
    return 0;
}
static int parse_add(int *t) {
    if (parse_mul(t) < 0) return -1;
    while (is_p("+") || is_p("-")) {
        char op = cur()->text[0]; next();
        int rt;
        if (parse_mul(&rt) < 0) return -1;
        if (op == '+') {
            if (*t == TY_STR || rt == TY_STR) {
                if (*t != TY_STR || rt != TY_STR) die(cur()->line, "cannot add int and string");
                emit1(OP_CALLN); emit32(NAT_STR_CONCAT); *t = TY_STR;
                continue;
            }
            emit1(OP_ADD);
        } else {
            if (*t == TY_STR || rt == TY_STR) die(cur()->line, "cannot subtract strings");
            emit1(OP_SUB);
        }
        *t = TY_INT;
    }
    return 0;
}
static int parse_shift(int *t) {
    if (parse_add(t) < 0) return -1;
    while (is_p("<<") || is_p(">>")) {
        int shl = cur()->text[0] == '<'; next();
        int rt;
        if (parse_add(&rt) < 0) return -1;
        if (*t == TY_STR || rt == TY_STR) die(cur()->line, "bitwise ops need int");
        emit1(shl ? OP_SHL : OP_SHR); *t = TY_INT;
    }
    return 0;
}
static int parse_rel(int *t) {
    if (parse_shift(t) < 0) return -1;
    while (is_p("<") || is_p("<=") || is_p(">") || is_p(">=")) {
        char op0 = cur()->text[0], op1 = cur()->text[1]; next();
        int rt;
        if (parse_shift(&rt) < 0) return -1;
        if (*t == TY_STR || rt == TY_STR) die(cur()->line, "cannot compare strings with < >");
        emit1(op0 == '<' ? (op1 == '=' ? OP_LE : OP_LT) : (op1 == '=' ? OP_GE : OP_GT));
        *t = TY_INT;
    }
    return 0;
}
static int parse_eq(int *t) {
    if (parse_rel(t) < 0) return -1;
    while (is_p("==") || is_p("!=")) {
        int ne = cur()->text[0] == '!'; next();
        int rt;
        if (parse_rel(&rt) < 0) return -1;
        if (*t == TY_STR || rt == TY_STR) {
            if (*t != TY_STR || rt != TY_STR) die(cur()->line, "cannot compare int and string");
            emit1(OP_CALLN); emit32(NAT_STR_EQ);
            if (ne) emit1(OP_LNOT);
        } else {
            emit1(ne ? OP_NE : OP_EQ);
        }
        *t = TY_INT;
    }
    return 0;
}
static int parse_band(int *t) {
    if (parse_eq(t) < 0) return -1;
    while (is_p("&")) {
        next();
        int rt;
        if (parse_eq(&rt) < 0) return -1;
        if (*t == TY_STR || rt == TY_STR) die(cur()->line, "bitwise ops need int");
        emit1(OP_BAND); *t = TY_INT;
    }
    return 0;
}
static int parse_bxor(int *t) {
    if (parse_band(t) < 0) return -1;
    while (is_p("^")) {
        next();
        int rt;
        if (parse_band(&rt) < 0) return -1;
        if (*t == TY_STR || rt == TY_STR) die(cur()->line, "bitwise ops need int");
        emit1(OP_BXOR); *t = TY_INT;
    }
    return 0;
}
static int parse_bor(int *t) {
    if (parse_bxor(t) < 0) return -1;
    while (is_p("|")) {
        next();
        int rt;
        if (parse_bxor(&rt) < 0) return -1;
        if (*t == TY_STR || rt == TY_STR) die(cur()->line, "bitwise ops need int");
        emit1(OP_BOR); *t = TY_INT;
    }
    return 0;
}
static int parse_and(int *t) {
    if (parse_bor(t) < 0) return -1;
    while (is_p("&&")) {
        next();
        if (*t == TY_STR) die(cur()->line, "&& needs int");
        uint32_t jfalse = emit_jmp(OP_JZ);
        int rt;
        if (parse_bor(&rt) < 0) return -1;
        if (rt == TY_STR) die(cur()->line, "&& needs int");
        uint32_t jfalse2 = emit_jmp(OP_JZ);
        emit1(OP_PUSH); emit32(1);
        uint32_t jend = emit_jmp(OP_JMP);
        patch_to(jfalse, here());
        patch_to(jfalse2, here());
        emit1(OP_PUSH); emit32(0);
        patch_to(jend, here());
        *t = TY_INT;
    }
    return 0;
}
static int parse_or(int *t) {
    if (parse_and(t) < 0) return -1;
    while (is_p("||")) {
        next();
        if (*t == TY_STR) die(cur()->line, "|| needs int");
        uint32_t jtrue = emit_jmp(OP_JNZ);
        int rt;
        if (parse_and(&rt) < 0) return -1;
        if (rt == TY_STR) die(cur()->line, "|| needs int");
        uint32_t jtrue2 = emit_jmp(OP_JNZ);
        emit1(OP_PUSH); emit32(0);
        uint32_t jend = emit_jmp(OP_JMP);
        patch_to(jtrue, here());
        patch_to(jtrue2, here());
        emit1(OP_PUSH); emit32(1);
        patch_to(jend, here());
        *t = TY_INT;
    }
    return 0;
}
static int parse_expr(int *t) { return parse_or(t); }

/* ---------------- statements ---------------- */
static int parse_type(void) {
    if (is_kw("int")) { next(); return TY_INT; }
    if (is_kw("string")) { next(); return TY_STR; }
    if (is_kw("void")) { next(); return TY_VOID; }
    die(cur()->line, "expected type but got '%s'", cur()->text);
    return 0;
}

static void parse_decl(void) {
    int line = cur()->line;
    int ty = parse_type();
    if (ty == TY_VOID) die(line, "variable cannot be void");
    for (;;) {
        if (cur()->kind != TK_IDENT) die(cur()->line, "expected identifier in declaration");
        char name[64];
        strncpy(name, cur()->text, 63); name[63] = 0;
        next();
        int slot = add_local(name, ty, line);
        if (is_p("[")) {
            next();
            if (cur()->kind != TK_NUM) die(cur()->line, "array size must be a number");
            uint32_t sz = (uint32_t)cur()->val; next();
            expect("]");
            emit1(OP_PUSH); emit32(sz);
            emit1(OP_NEWARR);
            emit1(OP_STORE); emit16((uint16_t)slot);
        } else if (is_p("=")) {
            next();
            int et;
            if (parse_expr(&et) < 0) return;
            if (et != ty) die(line, "type mismatch in initializer of '%s'", name);
            emit1(OP_STORE); emit16((uint16_t)slot);
        }
        if (is_p(",")) { next(); continue; }
        break;
    }
    expect(";");
}

static int try_parse_assign(void) {
    if (cur()->kind != TK_IDENT || peek(1)->kind != TK_PUNCT) return 0;
    if (strcmp(peek(1)->text, "=") == 0) {
        char nm[64]; int ln = cur()->line;
        strncpy(nm, cur()->text, 63); nm[63] = 0;
        next(); next();
        int vt;
        if (parse_expr(&vt) < 0) return 1;
        int li = find_local(nm);
        if (li >= 0) {
            if (locals[li].type != vt) die(ln, "type mismatch assigning to '%s'", nm);
            emit1(OP_STORE); emit16((uint16_t)locals[li].slot);
        } else {
            int gi = find_global(nm);
            if (gi < 0) die(ln, "undefined variable '%s'", nm);
            emit1(OP_GSTORE); emit32((uint32_t)globals[gi].idx);
        }
        return 1;
    }
    if (strcmp(peek(1)->text, "[") == 0) {
        char nm[64]; int ln = cur()->line;
        strncpy(nm, cur()->text, 63); nm[63] = 0;
        next(); next();
        int li = find_local(nm);
        if (li >= 0) { emit1(OP_LOAD); emit16((uint16_t)locals[li].slot); }
        else {
            int gi = find_global(nm);
            if (gi < 0) die(ln, "undefined variable '%s'", nm);
            emit1(OP_GLOAD); emit32((uint32_t)globals[gi].idx);
        }
        int it;
        if (parse_expr(&it) < 0) return 1;
        expect("]");
        expect("=");
        int vt;
        if (parse_expr(&vt) < 0) return 1;
        emit1(OP_ASTORE);
        return 1;
    }
    return 0;
}

static void parse_stmt(void) {
    int line = cur()->line;
    if (is_p("{")) { parse_block(); return; }
    if (is_kw("int") || is_kw("string")) { parse_decl(); return; }
    if (is_kw("if")) {
        next(); expect("(");
        int t;
        if (parse_expr(&t) < 0) return;
        if (t == TY_STR) die(line, "if condition must be int");
        expect(")");
        uint32_t jelse = emit_jmp(OP_JZ);
        parse_stmt();
        if (is_kw("else")) {
            next();
            uint32_t jend = emit_jmp(OP_JMP);
            patch_here(jelse);
            parse_stmt();
            patch_here(jend);
        } else {
            patch_here(jelse);
        }
        return;
    }
    if (is_kw("while")) {
        next(); expect("(");
        uint32_t top = here();
        int t;
        if (parse_expr(&t) < 0) return;
        if (t == TY_STR) die(line, "while condition must be int");
        expect(")");
        uint32_t jend = emit_jmp(OP_JZ);
        if (nloop >= 32) die(line, "nested loops too deep");
        int li = nloop++;
        memset(&loops[li], 0, sizeof(Loop));
        parse_stmt();
        nloop--;
        Loop *lp = &loops[li];
        emit1(OP_JMP); emit32((uint32_t)((int32_t)top - (int32_t)(here() + 4)));
        patch_here(jend);
        for (int i = 0; i < lp->nbrk; i++) patch_here((uint32_t)lp->brk[i]);
        for (int i = 0; i < lp->ncont; i++) patch_to((uint32_t)lp->cont[i], top);
        return;
    }
    if (is_kw("for")) {
        next(); expect("(");
        if (is_kw("int") || is_kw("string")) parse_decl();
        else if (!is_p(";")) { if (!try_parse_assign()) { int t; parse_expr(&t); emit1(OP_POP); } expect(";"); }
        else expect(";");
        uint32_t top = here();
        if (!is_p(";")) {
            int t;
            if (parse_expr(&t) < 0) return;
            if (t == TY_STR) die(line, "for condition must be int");
        } else {
            emit1(OP_PUSH); emit32(1);
        }
        expect(";");
        /* compile step expression(s) into scratch buffer */
        memset(&g_tmp, 0, sizeof(g_tmp));
        Func *saved = g_out;
        g_out = &g_tmp;
        if (!is_p(")")) {
            for (;;) {
                if (!try_parse_assign()) {
                    int t;
                    if (parse_expr(&t) < 0) break;
                    emit1(OP_POP);
                }
                if (is_p(",")) { next(); continue; }
                break;
            }
        }
        expect(")");
        g_out = saved;
        uint32_t jend = emit_jmp(OP_JZ);
        if (nloop >= 32) die(line, "nested loops too deep");
        int li2 = nloop++;
        memset(&loops[li2], 0, sizeof(Loop));
        parse_stmt();
        nloop--;
        Loop *lp = &loops[li2];
        uint32_t step_pos = here();
        for (uint32_t i = 0; i < g_tmp.len; i++) emit1(g_tmp.code[i]);
        emit1(OP_JMP); emit32((uint32_t)((int32_t)top - (int32_t)(here() + 4)));
        patch_here(jend);
        for (int i = 0; i < lp->nbrk; i++) patch_here((uint32_t)lp->brk[i]);
        for (int i = 0; i < lp->ncont; i++) patch_to((uint32_t)lp->cont[i], step_pos);
        free(g_tmp.code); memset(&g_tmp, 0, sizeof(g_tmp));
        return;
    }
    if (is_kw("return")) {
        next();
        if (is_p(";")) {
            emit1(OP_PUSH); emit32(0);
        } else {
            int t;
            if (parse_expr(&t) < 0) return;
        }
        expect(";");
        emit1(OP_RET);
        return;
    }
    if (is_kw("break")) {
        next(); expect(";");
        if (nloop == 0) die(line, "break outside loop");
        Loop *lp = &loops[nloop - 1];
        emit1(OP_JMP);
        if (lp->nbrk < 64) lp->brk[lp->nbrk++] = (int)here();
        emit32(0);
        return;
    }
    if (is_kw("continue")) {
        next(); expect(";");
        if (nloop == 0) die(line, "continue outside loop");
        Loop *lp = &loops[nloop - 1];
        emit1(OP_JMP);
        if (lp->ncont < 64) lp->cont[lp->ncont++] = (int)here();
        emit32(0);
        return;
    }
    if (try_parse_assign()) { expect(";"); return; }
    {
        int t;
        if (parse_expr(&t) < 0) return;
        emit1(OP_POP);
        expect(";");
    }
}

static void parse_block(void) {
    expect("{");
    while (!is_p("}") && cur()->kind != TK_EOF) parse_stmt();
    expect("}");
}

/* ---------------- top level ---------------- */
static void parse_function(int rettype) {
    int line = cur()->line;
    if (cur()->kind != TK_IDENT) die(cur()->line, "expected function name");
    char name[64];
    strncpy(name, cur()->text, 63); name[63] = 0;
    next();
    int fi = func_idx(name);
    if (funcs[fi].defined) die(line, "duplicate function '%s'", name);
    expect("(");
    nlocals = 0;
    int nparams = 0;
    if (!is_p(")")) {
        for (;;) {
            int ty = parse_type();
            if (cur()->kind != TK_IDENT) die(cur()->line, "expected parameter name");
            char pn[64];
            strncpy(pn, cur()->text, 63); pn[63] = 0;
            next();
            int slot = add_local(pn, ty, line);
            if (slot != nparams) die(line, "internal param slot mismatch");
            nparams++;
            if (is_p(",")) { next(); continue; }
            break;
        }
    }
    expect(")");
    funcs[fi].defined = 1;
    funcs[fi].nparams = nparams;
    funcs[fi].rettype = rettype;
    g_out = &funcs[fi];
    funcs[fi].len = 0;
    if (!is_p("{")) die(cur()->line, "expected '{' for function body");
    parse_block();
    /* implicit return 0 */
    emit1(OP_PUSH); emit32(0);
    emit1(OP_RET);
    funcs[fi].nlocals = nlocals;
    if (strcmp(name, "main") == 0) saw_main = fi;
    g_out = NULL;
}

static void parse_global(int ty) {
    int line = cur()->line;
    if (cur()->kind != TK_IDENT) die(cur()->line, "expected name");
    char name[64];
    strncpy(name, cur()->text, 63); name[63] = 0;
    next();
    if (is_p("(")) die(line, "global variable cannot be a function");
    if (is_p("[")) {
        /* global array: int wmem[4096]; (int elements only) */
        next();
        if (cur()->kind != TK_NUM) die(line, "expected array size");
        int alen = (int)cur()->val; next();
        expect("]");
        globals = (Global *)realloc(globals, sizeof(Global) * (size_t)(nglob + 1));
        snprintf(globals[nglob].name, sizeof(globals[nglob].name), "%s", name);
        globals[nglob].type = TY_INT;
        globals[nglob].idx = nglob;
        int gidx = nglob++;
        GInit gi; memset(&gi, 0, sizeof(gi));
        gi.gidx = gidx; gi.type = TY_INT; gi.alen = alen;
        if (nginits < 512) ginits[nginits++] = gi;
        expect(";");
        return;
    }
    globals = (Global *)realloc(globals, sizeof(Global) * (size_t)(nglob + 1));
    snprintf(globals[nglob].name, sizeof(globals[nglob].name), "%s", name);
    globals[nglob].type = ty;
    globals[nglob].idx = nglob;
    int gidx = nglob++;
    if (is_p("=")) {
        next();
        GInit gi;
        memset(&gi, 0, sizeof(gi));
        gi.gidx = gidx;
        gi.type = ty;
        if (ty == TY_INT) {
            int neg = 0;
            if (is_p("-")) { neg = 1; next(); }
            if (cur()->kind != TK_NUM) die(line, "global initializer must be a constant");
            gi.ival = (int32_t)(neg ? -cur()->val : cur()->val);
            next();
        } else {
            if (cur()->kind != TK_STR) die(line, "global string initializer must be a literal");
            strncpy(gi.sval, cur()->text, 255);
            next();
        }
        if (nginits < 512) ginits[nginits++] = gi;
    }
    expect(";");
}

static void build_init_function(void) {
    /* append __init__: run global initializers then call main */
    int fi = nfunc;
    funcs = (Func *)realloc(funcs, sizeof(Func) * (size_t)(nfunc + 1));
    memset(&funcs[fi], 0, sizeof(Func));
    snprintf(funcs[fi].name, sizeof(funcs[fi].name), "%s", "__init__");
    funcs[fi].defined = 1;
    nfunc++;
    g_out = &funcs[fi];
    for (int i = 0; i < nginits; i++) {
        GInit *g = &ginits[i];
        if (g->alen > 0) {
            emit1(OP_PUSH); emit32((uint32_t)g->alen);
            emit1(OP_NEWARR);
        } else if (g->type == TY_INT) {
            emit1(OP_PUSH); emit32((uint32_t)g->ival);
        } else {
            emit1(OP_PUSHS); emit32(const_idx(g->sval));
        }
        emit1(OP_GSTORE); emit32((uint32_t)g->gidx);
    }
    emit1(OP_CALL); emit32((uint32_t)saw_main);
    emit1(OP_RET);
    g_out = NULL;
    funcs[fi].nlocals = 0;
}

static void write_u16(FILE *f, uint16_t v) { fputc(v & 0xff, f); fputc((v >> 8) & 0xff, f); }
static void write_u32(FILE *f, uint32_t v) {
    fputc((int)(v & 0xff), f); fputc((int)((v >> 8) & 0xff), f);
    fputc((int)((v >> 16) & 0xff), f); fputc((int)((v >> 24) & 0xff), f);
}
static void write_str(FILE *f, const char *s) {
    uint32_t n = (uint32_t)strlen(s);
    write_u32(f, n);
    fwrite(s, 1, n, f);
}

int main(int argc, char **argv) {
    const char *in = NULL, *ou = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) ou = argv[++i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("usage: abcc <source.a> -o <out.abc>\n");
            return 0;
        } else in = argv[i];
    }
    if (!in || !ou) {
        fprintf(stderr, "usage: abcc <source.a> -o <out.abc>\n");
        return 2;
    }
    FILE *f = fopen(in, "rb");
    if (!f) { fprintf(stderr, "abcc: cannot open %s\n", in); return 1; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *src = (char *)malloc((size_t)sz + 1);
    fread(src, 1, (size_t)sz, f);
    src[sz] = 0;
    fclose(f);
    tokenize(src);

    while (cur()->kind != TK_EOF) {
        int ty = parse_type();
        if (peek(1)->kind == TK_PUNCT && strcmp(peek(1)->text, "(") == 0) {
            parse_function(ty);
        } else {
            if (ty == TY_VOID) die(cur()->line, "void global");
            parse_global(ty);
        }
    }
    for (int i = 0; i < nfunc; i++)
        if (!funcs[i].defined) {
            fprintf(stderr, "abcc: undefined function '%s'\n", funcs[i].name);
            return 1;
        }
    if (saw_main < 0) { fprintf(stderr, "abcc: no main function\n"); return 1; }
    build_init_function();
    int entry = nfunc - 1;

    FILE *o = fopen(ou, "wb");
    if (!o) { fprintf(stderr, "abcc: cannot write %s\n", ou); return 1; }
    fwrite(ABC_MAGIC, 1, 4, o);
    write_u16(o, ABC_VERSION);
    write_u16(o, 0);
    write_u32(o, (uint32_t)nconst);
    write_u32(o, (uint32_t)nfunc);
    write_u32(o, (uint32_t)nglob);
    write_u32(o, (uint32_t)entry);
    for (int i = 0; i < nconst; i++) write_str(o, consts[i]);
    for (int i = 0; i < nfunc; i++) {
        write_str(o, funcs[i].name);
        write_u16(o, (uint16_t)funcs[i].nlocals);
        write_u16(o, (uint16_t)funcs[i].nparams);
        write_u32(o, funcs[i].len);
        fwrite(funcs[i].code, 1, funcs[i].len, o);
    }
    fclose(o);
    return 0;
}
