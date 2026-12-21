/* aurora-js.h — tiny JavaScript subset interpreter for Aether Browser.
 * Supports: var/let/const, numbers/strings/booleans, + - * / % ++ --,
 *   == != < <= > >= && || !, assignment (= += -=), if/else, while, for(;;),
 *   break/continue, function definitions/calls/return, and host calls
 *   document.write(s), console.log(s), alert(s).
 * Not a full ES engine: no objects/arrays/classes/regex/DOM (by design).
 * Include directly in the C file that needs it (static linkage). */
#ifndef AURORA_JS_H
#define AURORA_JS_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#define JS_MAX_TOK 4096
#define JS_MAX_VARS 64
#define JS_MAX_FUNCS 24
#define JS_MAX_PARAMS 4
#define JS_MAX_NEST 256
#define JS_STR 160

typedef struct { int kind; /* 0 num 1 str 2 bool */ double n; char s[JS_STR]; } JsVal;
typedef struct { int type; /*0 num 1 str 2 id 3 op 4 eof*/ double n; char s[64]; } JsTok;
typedef struct { char name[24]; JsVal v; } JsVar;
typedef struct { char name[24]; int np; char params[JS_MAX_PARAMS][24]; int body; int end; } JsFunc;

typedef struct {
    JsTok tok[JS_MAX_TOK]; int nt, p;
    JsVar vars[JS_MAX_VARS]; int nv;
    JsFunc funcs[JS_MAX_FUNCS]; int nf;
    char *out; size_t osz, olen;
    char alert[JS_STR];
    int steps;
    int brk, cont, ret;
    JsVal rv;
} Js;

static void js_exec_stmt(Js *j);
static void js_run_func(Js *j, const char *name, JsVal *args, int nargs, JsVal *out);
static int js_peek_at(Js *j, int i, const char *s) {
    return i >= 0 && i < j->nt && strcmp(j->tok[i].s, s) == 0;
}
static JsVal js_num(double d) { JsVal v; v.kind = 0; v.n = d; v.s[0] = 0; return v; }
static JsVal js_bool(int b) { JsVal v; v.kind = 2; v.n = b ? 1 : 0; v.s[0] = 0; return v; }
static JsVal js_str(const char *s) {
    JsVal v; v.kind = 1; v.n = 0;
    snprintf(v.s, sizeof(v.s), "%s", s ? s : "");
    return v;
}
static double js_tonum(JsVal v) {
    if (v.kind == 1) return atof(v.s);
    return v.n;
}
static int js_truth(JsVal v) {
    if (v.kind == 1) return v.s[0] != 0 && strcmp(v.s, "0") != 0;
    return v.n != 0;
}
static void js_tostr(JsVal v, char *out, size_t osz) {
    if (v.kind == 1) { snprintf(out, osz, "%s", v.s); return; }
    if (v.kind == 2) { snprintf(out, osz, "%s", v.n != 0 ? "true" : "false"); return; }
    double d = v.n;
    if (d == (long long)d && d > -1e15 && d < 1e15) snprintf(out, osz, "%lld", (long long)d);
    else snprintf(out, osz, "%g", d);
}
static void js_emit(Js *j, const char *s) {
    if (!j->out || j->osz == 0) return;
    size_t l = strlen(s);
    if (j->olen + l >= j->osz) l = j->osz - 1 - j->olen;
    memcpy(j->out + j->olen, s, l);
    j->olen += l;
    j->out[j->olen] = 0;
}

/* ---- tokenizer ---- */
static void js_tokenize(Js *j, const char *src, const char **err) {
    j->nt = 0; j->p = 0;
    const char *p = src;
    while (*p && j->nt < JS_MAX_TOK - 1) {
        if (isspace((unsigned char)*p)) { p++; continue; }
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; }
        if (p[0] == '/' && p[1] == '*') { p += 2; while (*p && !(p[0] == '*' && p[1] == '/')) p++; if (*p) p += 2; continue; }
        JsTok *t = &j->tok[j->nt];
        if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {
            char *e; t->type = 0; t->n = strtod(p, &e); p = e; j->nt++; continue;
        }
        if (*p == '"' || *p == '\'') {
            char q = *p++; int k = 0; t->type = 1;
            while (*p && *p != q && k < (int)sizeof(t->s) - 1) {
                if (*p == '\\' && p[1]) {
                    p++;
                    char c = *p;
                    if (c == 'n') c = '\n'; else if (c == 't') c = '\t'; else if (c == 'r') c = '\r';
                    t->s[k++] = c; p++;
                } else t->s[k++] = *p++;
            }
            if (*p == q) p++;
            t->s[k] = 0; j->nt++; continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_' || *p == '$') {
            int k = 0; t->type = 2;
            while (isalnum((unsigned char)*p) || *p == '_' || *p == '$') {
                if (k < (int)sizeof(t->s) - 1) t->s[k++] = *p;
                p++;
            }
            t->s[k] = 0; j->nt++; continue;
        }
        /* multi-char operators */
        static const char *ops[] = { "===", "!==", "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", 0 };
        int found = 0;
        for (int i = 0; ops[i]; i++) {
            size_t l = strlen(ops[i]);
            if (strncmp(p, ops[i], l) == 0) {
                t->type = 3; snprintf(t->s, sizeof(t->s), "%s", ops[i]); p += l; j->nt++; found = 1; break;
            }
        }
        if (found) continue;
        t->type = 3; t->s[0] = *p; t->s[1] = 0; p++; j->nt++;
    }
    j->tok[j->nt].type = 4; j->tok[j->nt].s[0] = 0;
    (void)err;
}

/* ---- lookups ---- */
static JsVar *js_findvar(Js *j, const char *n) {
    for (int i = j->nv - 1; i >= 0; i--) if (strcmp(j->vars[i].name, n) == 0) return &j->vars[i];
    return NULL;
}
static JsVar *js_setvar(Js *j, const char *n, JsVal v) {
    JsVar *x = js_findvar(j, n);
    if (!x && j->nv < JS_MAX_VARS) { x = &j->vars[j->nv++]; snprintf(x->name, sizeof(x->name), "%s", n); }
    if (x) x->v = v;
    return x;
}
static JsFunc *js_findfunc(Js *j, const char *n) {
    for (int i = 0; i < j->nf; i++) if (strcmp(j->funcs[i].name, n) == 0) return &j->funcs[i];
    return NULL;
}

static JsVal js_expr(Js *j);

static int js_peek(Js *j, const char *s) {
    if (j->p >= j->nt) return 0;
    return strcmp(j->tok[j->p].s, s) == 0;
}
static int js_peek_type(Js *j, int type) { return j->p < j->nt && j->tok[j->p].type == type; }
static int js_eat(Js *j, const char *s) {
    if (js_peek(j, s)) { j->p++; return 1; }
    return 0;
}

static JsVal js_call(Js *j, const char *name, JsVal *args, int nargs) {
    char a0[JS_STR];
    if (strcmp(name, "alert") == 0) {
        if (nargs > 0) { js_tostr(args[0], a0, sizeof(a0)); snprintf(j->alert, sizeof(j->alert), "%s", a0); js_emit(j, "[alert] "); js_emit(j, a0); js_emit(j, "\n"); }
        return js_bool(0);
    }
    if (strcmp(name, "parseInt") == 0 || strcmp(name, "to_int") == 0) {
        if (nargs > 0) { js_tostr(args[0], a0, sizeof(a0)); return js_num(atof(a0)); }
        return js_num(0);
    }
    if (strcmp(name, "String") == 0) {
        if (nargs > 0) { js_tostr(args[0], a0, sizeof(a0)); return js_str(a0); }
        return js_str("");
    }
    if (strcmp(name, "Math.abs") == 0 || strcmp(name, "abs") == 0) return js_num(nargs > 0 ? fabs(js_tonum(args[0])) : 0);
    if (strcmp(name, "Math.floor") == 0 || strcmp(name, "floor") == 0) return js_num(nargs > 0 ? floor(js_tonum(args[0])) : 0);
    if (strcmp(name, "Math.round") == 0 || strcmp(name, "round") == 0) return js_num(nargs > 0 ? floor(js_tonum(args[0]) + 0.5) : 0);
    {
        JsVal out;
        js_run_func(j, name, args, nargs, &out);
        return out;
    }
}

/* ---- expression parser ---- */
static JsVal js_primary(Js *j) {
    if (j->p >= j->nt) return js_num(0);
    JsTok *t = &j->tok[j->p];
    if (t->type == 0) { j->p++; return js_num(t->n); }
    if (t->type == 1) { j->p++; return js_str(t->s); }
    if (t->type == 3 && strcmp(t->s, "(") == 0) {
        j->p++;
        JsVal v = js_expr(j);
        js_eat(j, ")");
        return v;
    }
    if (t->type == 3 && strcmp(t->s, "!") == 0) { j->p++; return js_bool(!js_truth(js_primary(j))); }
    if (t->type == 3 && strcmp(t->s, "-") == 0) { j->p++; return js_num(-js_tonum(js_primary(j))); }
    if (t->type == 3 && strcmp(t->s, "+") == 0) { j->p++; return js_num(js_tonum(js_primary(j))); }
    if (t->type == 2) {
        char name[64];
        snprintf(name, sizeof(name), "%s", t->s);
        if (strcmp(name, "true") == 0) { j->p++; return js_bool(1); }
        if (strcmp(name, "false") == 0) { j->p++; return js_bool(0); }
        if (strcmp(name, "null") == 0 || strcmp(name, "undefined") == 0) { j->p++; return js_num(0); }
        j->p++;
        /* member access: document.write, console.log, Math.floor, arr.length */
        if (j->p + 1 < j->nt && j->tok[j->p].type == 3 && strcmp(j->tok[j->p].s, ".") == 0 && j->tok[j->p + 1].type == 2) {
            char full[96];
            snprintf(full, sizeof(full), "%s.%s", name, j->tok[j->p + 1].s);
            j->p += 2;
            if (js_eat(j, "(")) {
                JsVal args[4]; int na = 0;
                if (!js_peek(j, ")")) {
                    do {
                        JsVal a = js_expr(j);
                        if (na < 4) args[na++] = a;
                    } while (js_eat(j, ","));
                }
                js_eat(j, ")");
                if (strcmp(full, "document.write") == 0 || strcmp(full, "document.writeln") == 0) {
                    char s[JS_STR];
                    if (na > 0) js_tostr(args[0], s, sizeof(s)); else s[0] = 0;
                    js_emit(j, s);
                    if (strcmp(full, "document.writeln") == 0) js_emit(j, "\n");
                    return js_num(0);
                }
                if (strcmp(full, "console.log") == 0) {
                    char s[JS_STR];
                    for (int i = 0; i < na; i++) {
                        if (i) js_emit(j, " ");
                        js_tostr(args[i], s, sizeof(s));
                        js_emit(j, s);
                    }
                    js_emit(j, "\n");
                    return js_num(0);
                }
                return js_call(j, full, args, na);
            }
            /* property read */
            if (strcmp(full, "Math.PI") == 0) return js_num(3.14159265358979);
            if (strcmp(full, "document.title") == 0) return js_str("");
            return js_num(0);
        }
        if (js_eat(j, "(")) {
            JsVal args[4]; int na = 0;
            if (!js_peek(j, ")")) {
                do {
                    JsVal a = js_expr(j);
                    if (na < 4) args[na++] = a;
                } while (js_eat(j, ","));
            }
            js_eat(j, ")");
            if (strcmp(name, "document") == 0) return js_num(0);
            return js_call(j, name, args, na);
        }
        JsVar *v = js_findvar(j, name);
        if (v) {
            if (js_peek(j, "++")) { j->p++; v->v = js_num(js_tonum(v->v) + 1); return v->v; }
            if (js_peek(j, "--")) { j->p++; v->v = js_num(js_tonum(v->v) - 1); return v->v; }
            return v->v;
        }
        return js_num(0);
    }
    j->p++;
    return js_num(0);
}

static JsVal js_unary(Js *j) {
    if (js_eat(j, "++")) { JsVal v = js_primary(j); return v; }
    if (js_eat(j, "--")) { JsVal v = js_primary(j); return v; }
    return js_primary(j);
}

static JsVal js_mul(Js *j) {
    JsVal a = js_unary(j);
    for (;;) {
        if (js_eat(j, "*")) { JsVal b = js_unary(j); a = js_num(js_tonum(a) * js_tonum(b)); }
        else if (js_eat(j, "/")) { JsVal b = js_unary(j); double d = js_tonum(b); a = js_num(d != 0 ? js_tonum(a) / d : 0); }
        else if (js_eat(j, "%")) { JsVal b = js_unary(j); double d = js_tonum(b); a = js_num(d != 0 ? fmod(js_tonum(a), d) : 0); }
        else break;
    }
    return a;
}
static JsVal js_add(Js *j) {
    JsVal a = js_mul(j);
    for (;;) {
        if (js_eat(j, "+")) {
            JsVal b = js_mul(j);
            if (a.kind == 1 || b.kind == 1) {
                char x[JS_STR], y[JS_STR], z[JS_STR * 2];
                js_tostr(a, x, sizeof(x)); js_tostr(b, y, sizeof(y));
                snprintf(z, sizeof(z), "%s%s", x, y);
                a = js_str(z);
            } else a = js_num(js_tonum(a) + js_tonum(b));
        } else if (js_eat(j, "-")) {
            JsVal b = js_mul(j); a = js_num(js_tonum(a) - js_tonum(b));
        } else break;
    }
    return a;
}
static JsVal js_rel(Js *j) {
    JsVal a = js_add(j);
    for (;;) {
        if (js_eat(j, "<")) { JsVal b = js_add(j); a = js_bool(js_tonum(a) < js_tonum(b)); }
        else if (js_eat(j, "<=")) { JsVal b = js_add(j); a = js_bool(js_tonum(a) <= js_tonum(b)); }
        else if (js_eat(j, ">")) { JsVal b = js_add(j); a = js_bool(js_tonum(a) > js_tonum(b)); }
        else if (js_eat(j, ">=")) { JsVal b = js_add(j); a = js_bool(js_tonum(a) >= js_tonum(b)); }
        else break;
    }
    return a;
}
static JsVal js_eq(Js *j) {
    JsVal a = js_rel(j);
    for (;;) {
        if (js_eat(j, "==") || js_eat(j, "===")) {
            JsVal b = js_rel(j);
            int eq;
            if (a.kind == 1 && b.kind == 1) eq = strcmp(a.s, b.s) == 0;
            else if (a.kind == 1 || b.kind == 1) {
                char x[JS_STR], y[JS_STR];
                js_tostr(a, x, sizeof(x)); js_tostr(b, y, sizeof(y));
                eq = strcmp(x, y) == 0;
            } else eq = js_tonum(a) == js_tonum(b);
            a = js_bool(eq);
        } else if (js_eat(j, "!=") || js_eat(j, "!==")) {
            JsVal b = js_rel(j);
            int eq;
            if (a.kind == 1 && b.kind == 1) eq = strcmp(a.s, b.s) == 0;
            else eq = js_tonum(a) == js_tonum(b);
            a = js_bool(!eq);
        } else break;
    }
    return a;
}
static JsVal js_and(Js *j) {
    JsVal a = js_eq(j);
    while (js_eat(j, "&&")) {
        JsVal b = js_eq(j);
        a = js_bool(js_truth(a) && js_truth(b));
    }
    return a;
}
static JsVal js_or(Js *j) {
    JsVal a = js_and(j);
    while (js_eat(j, "||")) {
        JsVal b = js_and(j);
        a = js_bool(js_truth(a) || js_truth(b));
    }
    return a;
}
static JsVal js_assign(Js *j) {
    /* check identifier assignment: id (=|+=|-=) expr ; handled by peeking token */
    if (j->p < j->nt && j->tok[j->p].type == 2 &&
        j->p + 1 < j->nt && j->tok[j->p + 1].type == 3 &&
        (strcmp(j->tok[j->p + 1].s, "=") == 0 || strcmp(j->tok[j->p + 1].s, "+=") == 0 || strcmp(j->tok[j->p + 1].s, "-=") == 0)) {
        /* don't treat member calls as assignment */
        char name[64];
        snprintf(name, sizeof(name), "%s", j->tok[j->p].s);
        const char *op = j->tok[j->p + 1].s;
        int isop = 1;
        j->p += 2;
        JsVal rhs = js_assign(j);
        JsVal lhs = js_findvar(j, name) ? js_findvar(j, name)->v : js_num(0);
        if (isop) {
            if (strcmp(op, "+=") == 0) {
                if (lhs.kind == 1 || rhs.kind == 1) {
                    char x[JS_STR], y[JS_STR], z[JS_STR * 2];
                    js_tostr(lhs, x, sizeof(x)); js_tostr(rhs, y, sizeof(y));
                    snprintf(z, sizeof(z), "%s%s", x, y);
                    lhs = js_str(z);
                } else lhs = js_num(js_tonum(lhs) + js_tonum(rhs));
            } else if (strcmp(op, "-=") == 0) lhs = js_num(js_tonum(lhs) - js_tonum(rhs));
            else lhs = rhs;
        }
        js_setvar(j, name, lhs);
        return lhs;
    }
    return js_or(j);
}
static JsVal js_expr(Js *j) { return js_assign(j); }

/* ---- statement execution & function tables ---- */
static void js_skip_block(Js *j) {
    int depth = 0;
    while (j->p < j->nt) {
        if (js_peek(j, "{")) depth++;
        else if (js_peek(j, "}")) { if (depth == 0) return; depth--; if (depth == 0) { j->p++; return; } }
        j->p++;
    }
}
static void js_exec_stmt(Js *j);

/* find matching '}' index from a '{' at current p */
static int js_match_brace(Js *j, int start) {
    int depth = 0;
    for (int i = start; i < j->nt; i++) {
        if (j->tok[i].type == 3 && strcmp(j->tok[i].s, "{") == 0) depth++;
        else if (j->tok[i].type == 3 && strcmp(j->tok[i].s, "}") == 0) { depth--; if (depth == 0) return i; }
    }
    return j->nt - 1;
}

static void js_parse_func(Js *j) {
    if (j->nf >= JS_MAX_FUNCS) { js_skip_block(j); return; }
    JsFunc *f = &j->funcs[j->nf];
    f->np = 0;
    j->p++; /* function */
    if (!js_peek_type(j, 2)) return;
    snprintf(f->name, sizeof(f->name), "%s", j->tok[j->p].s);
    j->p++;
    if (js_eat(j, "(")) {
        while (!js_peek(j, ")") && j->p < j->nt) {
            if (js_peek_type(j, 2)) {
                if (f->np < JS_MAX_PARAMS) snprintf(f->params[f->np++], 24, "%s", j->tok[j->p].s);
                j->p++;
            } else j->p++;
            js_eat(j, ",");
        }
        js_eat(j, ")");
    }
    if (js_eat(j, "{")) {
        f->body = j->p;
        f->end = js_match_brace(j, j->p - 1);
        j->p = f->end + 1;
        j->nf++;
    }
}
/* Need call-by-name execution during expression evaluation; patch js_call via
 * forward-declared runner. */
static void js_run_func(Js *j, const char *name, JsVal *args, int nargs, JsVal *out) {
    JsFunc *f = js_findfunc(j, name);
    if (!f) { *out = js_num(0); return; }
    JsVar savedvars[JS_MAX_VARS]; int savednv = j->nv;
    memcpy(savedvars, j->vars, sizeof(JsVar) * (size_t)j->nv);
    for (int i = 0; i < f->np; i++) js_setvar(j, f->params[i], i < nargs ? args[i] : js_num(0));
    int savep = j->p, saveret = j->ret, savebrk = j->brk, savecont = j->cont;
    JsVal savedrv = j->rv;
    j->p = f->body; j->ret = 0; j->brk = 0; j->cont = 0;
    while (j->p < f->end && !j->ret && j->steps < 280000) {
        j->steps++;
        js_exec_stmt(j);
    }
    *out = j->ret ? j->rv : js_num(0);
    j->p = savep; j->ret = saveret; j->rv = savedrv; j->brk = savebrk; j->cont = savecont;
    j->nv = savednv;
    memcpy(j->vars, savedvars, sizeof(JsVar) * (size_t)savednv);
}

/* returns index of token just after the statement starting at idx (handles blocks) */
static int js_stmt_end(Js *j, int idx) {
    if (idx >= j->nt) return j->nt;
    if (js_peek_at(j, idx, "{")) return js_match_brace(j, idx) + 1;
    int depth = 0;
    for (int i = idx; i < j->nt; i++) {
        if (j->tok[i].type == 3) {
            const char *x = j->tok[i].s;
            if (strcmp(x, "(") == 0 || strcmp(x, "{") == 0) depth++;
            else if (strcmp(x, ")") == 0 || strcmp(x, "}") == 0) { if (depth == 0) return i; depth--; }
            else if (strcmp(x, ";") == 0 && depth == 0) return i + 1;
        }
    }
    return j->nt;
}
static void js_exec_stmt(Js *j) {
    if (j->p >= j->nt) return;
    if (j->steps++ > 300000) return;
    if (js_peek(j, ";")) { j->p++; return; }
    if (js_peek(j, "{")) {
        j->p++;
        while (j->p < j->nt && !js_peek(j, "}") && !j->ret && !j->brk && !j->cont) js_exec_stmt(j);
        js_eat(j, "}");
        return;
    }
    if (js_peek(j, "function")) { js_parse_func(j); return; }
    if (js_peek(j, "var") || js_peek(j, "let") || js_peek(j, "const")) {
        j->p++;
        for (;;) {
            if (!js_peek_type(j, 2)) break;
            char name[64];
            snprintf(name, sizeof(name), "%s", j->tok[j->p].s);
            j->p++;
            JsVal v = js_num(0);
            if (js_eat(j, "=")) v = js_expr(j);
            js_setvar(j, name, v);
            if (!js_eat(j, ",")) break;
        }
        js_eat(j, ";");
        return;
    }
    if (js_peek(j, "if")) {
        j->p++;
        js_eat(j, "(");
        JsVal c = js_expr(j);
        js_eat(j, ")");
        int thenStart = j->p;
        int thenEnd = js_stmt_end(j, thenStart);
        int hasElse = 0, elseStart = thenEnd + 1, elseEnd = 0;
        if (thenEnd < j->nt && js_peek_at(j, thenEnd, "else")) {
            hasElse = 1;
            elseStart = thenEnd + 1;
            elseEnd = js_stmt_end(j, elseStart);
        }
        int runStart = -1, runEnd = -1;
        if (js_truth(c)) { runStart = thenStart; runEnd = thenEnd; }
        else if (hasElse) { runStart = elseStart; runEnd = elseEnd; }
        if (runStart >= 0) {
            j->p = runStart;
            while (j->p < runEnd && !j->ret && !j->brk && !j->cont) js_exec_stmt(j);
        }
        j->p = hasElse ? elseEnd : (thenEnd < j->nt && js_peek_at(j, thenEnd, "else") ? thenEnd + 1 : thenEnd);
        return;
    }
    if (js_peek(j, "while")) {
        j->p++;
        js_eat(j, "(");
        int cond = j->p;
        /* find matching ')' */
        int depth = 0, i = cond;
        for (; i < j->nt; i++) {
            if (js_peek_at(j, i, "(")) depth++;
            else if (js_peek_at(j, i, ")")) { if (depth == 0) break; depth--; }
        }
        int bodystart = i + 1;
        int bodyend;
        if (js_peek_at(j, bodystart, "{")) bodyend = js_match_brace(j, bodystart);
        else bodyend = bodystart;
        int guard = 0;
        for (;;) {
            j->p = cond;
            JsVal c = js_expr(j);
            if (!js_truth(c)) break;
            j->p = bodystart;
            if (j->tok[bodystart].type == 3 && strcmp(j->tok[bodystart].s, "{") == 0) {
                j->p++; 
                while (j->p < bodyend && !j->brk && !j->cont) js_exec_stmt(j);
            } else js_exec_stmt(j);
            if (j->brk) { j->brk = 0; break; }
            j->cont = 0;
            if (++guard > 100000 || j->steps > 300000) break;
        }
        j->p = bodyend + 1;
        return;
    }
    if (js_peek(j, "for")) {
        j->p++;
        js_eat(j, "(");
        int init = j->p;
        /* locate two ';' at depth 0 */
        int depth = 0, s1 = -1, s2 = -1;
        for (int i = init; i < j->nt; i++) {
            if (js_peek_at(j, i, "(")) depth++;
            else if (js_peek_at(j, i, ")")) depth--;
            else if (depth == 0 && js_peek_at(j, i, ";")) { if (s1 < 0) s1 = i; else { s2 = i; break; } }
        }
        if (s1 < 0 || s2 < 0) { j->p++; return; }
        int cond = s1 + 1, step = s2 + 1;
        int rp = s2 + 1; depth = 0;
        for (; rp < j->nt; rp++) {
            if (js_peek_at(j, rp, "(")) depth++;
            else if (js_peek_at(j, rp, ")")) { if (depth == 0) break; depth--; }
        }
        int bodystart = rp + 1, bodyend;
        if (js_peek_at(j, bodystart, "{")) bodyend = js_match_brace(j, bodystart);
        else bodyend = bodystart;
        j->p = init;
        js_exec_stmt(j); /* init */
        int guard = 0;
        for (;;) {
            j->p = cond;
            JsVal c = js_expr(j);
            if (!js_truth(c)) break;
            j->p = bodystart;
            if (j->tok[bodystart].type == 3 && strcmp(j->tok[bodystart].s, "{") == 0) {
                j->p++;
                while (j->p < bodyend && !j->brk && !j->cont) js_exec_stmt(j);
            } else js_exec_stmt(j);
            if (j->brk) { j->brk = 0; break; }
            j->cont = 0;
            j->p = step;
            js_expr(j);
            if (++guard > 100000 || j->steps > 300000) break;
        }
        j->p = bodyend + 1;
        return;
    }
    if (js_peek(j, "return")) {
        j->p++;
        j->rv = js_peek(j, ";") || js_peek(j, "}") ? js_num(0) : js_expr(j);
        j->ret = 1;
        js_eat(j, ";");
        return;
    }
    if (js_peek(j, "break")) { j->p++; js_eat(j, ";"); j->brk = 1; return; }
    if (js_peek(j, "continue")) { j->p++; js_eat(j, ";"); j->cont = 1; return; }
    js_expr(j);
    js_eat(j, ";");
}

static int js_run(const char *src, char *out, size_t osz, char *alert, size_t asz) {
    Js *j = (Js *)calloc(1, sizeof(Js));
    if (!j) return -1;
    j->out = out; j->osz = osz; j->olen = 0;
    if (out && osz) out[0] = 0;
    js_tokenize(j, src, NULL);
    while (j->p < j->nt && j->steps < 300000) {
        js_exec_stmt(j);
    }
    if (alert && asz) snprintf(alert, asz, "%s", j->alert);
    int steps = j->steps;
    free(j);
    return steps;
}
#endif
