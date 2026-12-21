/* aurora-js.h — tiny JavaScript subset interpreter for Aether Browser.
 * Supports: var/let/const, numbers/strings/booleans/undefined/null, + - * / %,
 *   ++ --, == != === !== < <= > >= && || !, assignment (= += -= *= /= %=),
 *   ternary ?:, typeof, if/else, while, for(;;), for..in, break/continue,
 *   function definitions/calls/return, `new` (simple constructor + `this`),
 *   object literals {a:1}, array literals [1,2], member access a.b / a[i],
 *   string methods (charAt/indexOf/substring/substr/toUpperCase/toLowerCase/
 *   split/trim), array methods (push/pop/join/indexOf/reverse/shift/unshift),
 *   Math.* / parseInt / String / Number,
 *   document.write / document.writeln / document.getElementById(id),
 *   console.log, alert, and (via JsHost callbacks) a minimal DOM:
 *   element.textContent / element.innerHTML read+write with immediate re-render.
 * Not a full ES engine: no classes/prototypes, closures, regex, promises,
 * createElement/appendChild/addEventListener, or real event loop.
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
#define JS_MAX_OBJS 32
#define JS_MAX_PROPS 12
#define JS_MAX_ITEMS 32

/* value kinds */
#define JSK_NUM 0
#define JSK_STR 1
#define JSK_BOOL 2
#define JSK_OBJ 3     /* plain object or DOM element (ref -> heap) */
#define JSK_ARR 4     /* array (ref -> heap) */
#define JSK_UNDEF 5
#define JSK_DOC 6     /* builtin `document` */
#define JSK_CONSOLE 7 /* builtin `console` */
#define JSK_MATH 8    /* builtin `Math` */

typedef struct { int kind; double n; char s[JS_STR]; int ref; } JsVal;
typedef struct { int type; /*0 num 1 str 2 id 3 op 4 eof*/ double n; char s[64]; } JsTok;
typedef struct { char name[24]; JsVal v; } JsVar;
typedef struct { char name[24]; int np; char params[JS_MAX_PARAMS][24]; int body; int end; } JsFunc;
typedef struct { char key[24]; JsVal v; } JsProp;
typedef struct {
    int used, is_arr, dom; /* dom: DOM node id (>=0) when this object is a DOM element */
    JsProp props[JS_MAX_PROPS]; int nprops;
    JsVal items[JS_MAX_ITEMS]; int nitems;
} JsObj;

/* Optional host bridge (Aurora Browser provides DOM + re-render callbacks). */
typedef struct {
    void *ud;
    int (*dom_get)(void *ud, const char *id);                              /* -> node id or -1 */
    void (*dom_get_text)(void *ud, int node, char *out, size_t osz);       /* read textContent */
    void (*dom_set_text)(void *ud, int node, const char *text, int is_html); /* write textContent/innerHTML */
} JsHost;

typedef struct {
    JsTok tok[JS_MAX_TOK]; int nt, p;
    JsVar vars[JS_MAX_VARS]; int nv;
    JsFunc funcs[JS_MAX_FUNCS]; int nf;
    char *out; size_t osz, olen;
    char alert[JS_STR];
    int steps;
    int brk, cont, ret;
    JsVal rv;
    JsObj *heap;
    JsHost *host;
    /* lvalue captured by the most recent primary/member expression */
    int lv_kind; /* 0 none, 1 var, 2 prop, 3 index */
    int lv_idx;
    JsVal lv_base;
    char lv_key[24];
    char lv_var[24];
} Js;

static void js_exec_stmt(Js *j);
static void js_run_func2(Js *j, const char *name, JsVal *args, int nargs, JsVal *out, const JsVal *thisv);
static int js_peek_at(Js *j, int i, const char *s) {
    /* string literals must never match operators/keywords (e.g. '-' or 'if') */
    if (i < 0 || i >= j->nt || j->tok[i].type == 1) return 0;
    return strcmp(j->tok[i].s, s) == 0;
}
static JsVal js_mk(int k) { JsVal v; memset(&v, 0, sizeof(v)); v.kind = k; return v; }
static JsVal js_num(double d) { JsVal v = js_mk(JSK_NUM); v.n = d; return v; }
static JsVal js_bool(int b) { JsVal v = js_mk(JSK_BOOL); v.n = b ? 1 : 0; return v; }
static JsVal js_undef(void) { return js_mk(JSK_UNDEF); }
static JsVal js_str(const char *s) {
    JsVal v = js_mk(JSK_STR);
    snprintf(v.s, sizeof(v.s), "%s", s ? s : "");
    return v;
}
static JsVal js_objref(int ref, int is_arr) {
    JsVal v = js_mk(is_arr ? JSK_ARR : JSK_OBJ);
    v.ref = ref;
    return v;
}
static double js_tonum(JsVal v) {
    if (v.kind == JSK_STR) return atof(v.s);
    if (v.kind == JSK_OBJ || v.kind == JSK_ARR || v.kind == JSK_UNDEF) return 0;
    return v.n;
}
static int js_truth(JsVal v) {
    if (v.kind == JSK_STR) return v.s[0] != 0 && strcmp(v.s, "0") != 0;
    if (v.kind == JSK_OBJ || v.kind == JSK_ARR || v.kind == JSK_DOC || v.kind == JSK_CONSOLE || v.kind == JSK_MATH) return 1;
    if (v.kind == JSK_UNDEF) return 0;
    return v.n != 0;
}
static void js_tostr(Js *j, JsVal v, char *out, size_t osz) {
    if (osz == 0) return;
    if (v.kind == JSK_STR) { snprintf(out, osz, "%s", v.s); return; }
    if (v.kind == JSK_BOOL) { snprintf(out, osz, "%s", v.n != 0 ? "true" : "false"); return; }
    if (v.kind == JSK_UNDEF) { snprintf(out, osz, "undefined"); return; }
    if (v.kind == JSK_ARR || v.kind == JSK_OBJ) {
        if (v.ref >= 0 && v.ref < JS_MAX_OBJS && j) {
            JsObj *o = &j->heap[v.ref];
            if (v.kind == JSK_ARR) {
                size_t k = 0;
                out[0] = 0;
                for (int i = 0; i < o->nitems && k + 2 < osz; i++) {
                    char e[JS_STR];
                    js_tostr(j, o->items[i], e, sizeof(e));
                    if (i) { if (k + 1 < osz) out[k++] = ','; }
                    size_t l = strlen(e);
                    if (k + l >= osz) l = osz - 1 - k;
                    memcpy(out + k, e, l); k += l; out[k] = 0;
                }
                return;
            }
        }
        snprintf(out, osz, v.kind == JSK_ARR ? "" : "[object Object]");
        return;
    }
    if (v.kind == JSK_DOC) { snprintf(out, osz, "[object document]"); return; }
    if (v.kind == JSK_CONSOLE) { snprintf(out, osz, "[object console]"); return; }
    if (v.kind == JSK_MATH) { snprintf(out, osz, "[object Math]"); return; }
    {
        double d = v.n;
        if (d == (long long)d && d > -1e15 && d < 1e15) snprintf(out, osz, "%lld", (long long)d);
        else snprintf(out, osz, "%g", d);
    }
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
        memset(t, 0, sizeof(*t));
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
        static const char *ops[] = { "===", "!==", "==", "!=", "<=", ">=", "&&", "||", "++", "--",
                                     "+=", "-=", "*=", "/=", "%=", 0 };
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
    memset(&j->tok[j->nt], 0, sizeof(JsTok));
    j->tok[j->nt].type = 4; j->tok[j->nt].s[0] = 0;
    (void)err;
}

/* ---- scope lookups ---- */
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
    if (j->tok[j->p].type == 1) return 0;
    return strcmp(j->tok[j->p].s, s) == 0;
}
static int js_peek_type(Js *j, int type) { return j->p < j->nt && j->tok[j->p].type == type; }
static int js_eat(Js *j, const char *s) {
    if (js_peek(j, s)) { j->p++; return 1; }
    return 0;
}

/* ---- heap objects / arrays ---- */
static int js_is_numkey(const char *k, int *out) {
    if (!k || !k[0]) return 0;
    for (const char *p = k; *p; p++) if (*p < '0' || *p > '9') return 0;
    if (out) *out = atoi(k);
    return 1;
}
static int js_new_obj(Js *j, int is_arr) {
    if (!j->heap) return -1;
    for (int i = 0; i < JS_MAX_OBJS; i++) {
        if (!j->heap[i].used) {
            JsObj *o = &j->heap[i];
            memset(o, 0, sizeof(*o));
            o->used = 1; o->is_arr = is_arr; o->dom = -1;
            return i;
        }
    }
    return -1;
}
static int js_prop_find(JsObj *o, const char *key) {
    for (int i = 0; i < o->nprops; i++) if (strcmp(o->props[i].key, key) == 0) return i;
    return -1;
}
static JsVal js_getprop(Js *j, JsVal base, const char *key);
static void js_setprop(Js *j, JsVal base, const char *key, JsVal val);
static JsVal js_method(Js *j, JsVal recv, const char *name, JsVal *args, int na);

static JsVal js_getprop(Js *j, JsVal base, const char *key) {
    if (base.kind == JSK_ARR || base.kind == JSK_OBJ) {
        if (base.ref < 0 || base.ref >= JS_MAX_OBJS || !j->heap) return js_undef();
        JsObj *o = &j->heap[base.ref];
        if (base.kind == JSK_ARR) {
            if (strcmp(key, "length") == 0) return js_num(o->nitems);
            int idx;
            if (js_is_numkey(key, &idx)) return (idx >= 0 && idx < o->nitems) ? o->items[idx] : js_undef();
        }
        if (base.kind == JSK_OBJ && o->dom >= 0 && j->host &&
            (strcmp(key, "textContent") == 0 || strcmp(key, "innerHTML") == 0)) {
            char buf[JS_STR * 4];
            buf[0] = 0;
            if (j->host->dom_get_text) j->host->dom_get_text(j->host->ud, o->dom, buf, sizeof(buf));
            return js_str(buf);
        }
        if (base.kind == JSK_OBJ && o->dom >= 0 && j->host &&
            (strcmp(key, "tagName") == 0 || strcmp(key, "innerText") == 0)) {
            if (strcmp(key, "innerText") == 0) {
                char buf[JS_STR * 4];
                buf[0] = 0;
                if (j->host->dom_get_text) j->host->dom_get_text(j->host->ud, o->dom, buf, sizeof(buf));
                return js_str(buf);
            }
            return js_str("DIV");
        }
        int pi = js_prop_find(o, key);
        if (pi >= 0) return o->props[pi].v;
        return js_undef();
    }
    if (base.kind == JSK_STR) {
        if (strcmp(key, "length") == 0) return js_num((double)strlen(base.s));
        int idx;
        if (js_is_numkey(key, &idx) && idx >= 0 && idx < (int)strlen(base.s)) {
            char b[2] = { base.s[idx], 0 };
            return js_str(b);
        }
        return js_undef();
    }
    if (base.kind == JSK_MATH) {
        if (strcmp(key, "PI") == 0) return js_num(3.14159265358979323846);
        if (strcmp(key, "E") == 0) return js_num(2.71828182845904523536);
        return js_undef();
    }
    if (base.kind == JSK_DOC && strcmp(key, "title") == 0) return js_str("");
    if (base.kind == JSK_DOC && strcmp(key, "body") == 0) return js_undef();
    return js_undef();
}

static void js_setprop(Js *j, JsVal base, const char *key, JsVal val) {
    if (base.kind != JSK_OBJ && base.kind != JSK_ARR) return;
    if (base.ref < 0 || base.ref >= JS_MAX_OBJS || !j->heap) return;
    JsObj *o = &j->heap[base.ref];
    if (base.kind == JSK_OBJ && o->dom >= 0 && j->host &&
        (strcmp(key, "textContent") == 0 || strcmp(key, "innerHTML") == 0 || strcmp(key, "innerText") == 0)) {
        char buf[JS_STR * 4];
        js_tostr(j, val, buf, sizeof(buf));
        if (j->host->dom_set_text) j->host->dom_set_text(j->host->ud, o->dom, buf, strcmp(key, "innerHTML") == 0);
        return;
    }
    if (base.kind == JSK_ARR) {
        if (strcmp(key, "length") == 0) {
            int n = (int)js_tonum(val);
            if (n < 0) n = 0;
            if (n > JS_MAX_ITEMS) n = JS_MAX_ITEMS;
            for (int i = o->nitems; i < n; i++) o->items[i] = js_undef();
            o->nitems = n;
            return;
        }
        int idx;
        if (js_is_numkey(key, &idx)) {
            if (idx < 0 || idx >= JS_MAX_ITEMS) return;
            for (int i = o->nitems; i < idx; i++) o->items[i] = js_undef();
            o->items[idx] = val;
            if (idx + 1 > o->nitems) o->nitems = idx + 1;
            return;
        }
    }
    int pi = js_prop_find(o, key);
    if (pi < 0) {
        if (o->nprops >= JS_MAX_PROPS) return;
        pi = o->nprops++;
        snprintf(o->props[pi].key, sizeof(o->props[pi].key), "%s", key);
    }
    o->props[pi].v = val;
}

/* built-in methods on strings / arrays / document / console / Math */
static JsVal js_method(Js *j, JsVal recv, const char *name, JsVal *args, int na) {
    if (recv.kind == JSK_DOC) {
        if (strcmp(name, "write") == 0 || strcmp(name, "writeln") == 0) {
            char s[JS_STR];
            if (na > 0) js_tostr(j, args[0], s, sizeof(s)); else s[0] = 0;
            js_emit(j, s);
            if (strcmp(name, "writeln") == 0) js_emit(j, "\n");
            return js_undef();
        }
        if (strcmp(name, "getElementById") == 0 || strcmp(name, "querySelector") == 0) {
            char id[JS_STR];
            if (na > 0) js_tostr(j, args[0], id, sizeof(id)); else id[0] = 0;
            if (strcmp(name, "querySelector") == 0) {
                /* accept "#id" only */
                if (id[0] == '#') memmove(id, id + 1, strlen(id));
                else return js_undef();
            }
            if (!j->host || !j->host->dom_get) return js_undef();
            int node = j->host->dom_get(j->host->ud, id);
            if (node < 0) return js_undef();
            int r = js_new_obj(j, 0);
            if (r < 0) return js_undef();
            j->heap[r].dom = node;
            return js_objref(r, 0);
        }
        return js_undef();
    }
    if (recv.kind == JSK_CONSOLE) {
        if (strcmp(name, "log") == 0 || strcmp(name, "warn") == 0 || strcmp(name, "error") == 0) {
            char s[JS_STR];
            for (int i = 0; i < na; i++) {
                if (i) js_emit(j, " ");
                js_tostr(j, args[i], s, sizeof(s));
                js_emit(j, s);
            }
            js_emit(j, "\n");
        }
        return js_undef();
    }
    if (recv.kind == JSK_MATH) {
        double a = na > 0 ? js_tonum(args[0]) : 0, b = na > 1 ? js_tonum(args[1]) : 0;
        if (strcmp(name, "abs") == 0) return js_num(fabs(a));
        if (strcmp(name, "floor") == 0) return js_num(floor(a));
        if (strcmp(name, "ceil") == 0) return js_num(ceil(a));
        if (strcmp(name, "round") == 0) return js_num(floor(a + 0.5));
        if (strcmp(name, "max") == 0) return js_num(na > 1 ? (a > b ? a : b) : a);
        if (strcmp(name, "min") == 0) return js_num(na > 1 ? (a < b ? a : b) : a);
        if (strcmp(name, "pow") == 0) return js_num(pow(a, b));
        if (strcmp(name, "sqrt") == 0) return js_num(a > 0 ? sqrt(a) : 0);
        if (strcmp(name, "sin") == 0) return js_num(sin(a));
        if (strcmp(name, "cos") == 0) return js_num(cos(a));
        if (strcmp(name, "random") == 0) return js_num((double)(rand() % 100000) / 100000.0);
        return js_num(0);
    }
    if (recv.kind == JSK_STR) {
        const char *s = recv.s;
        int len = (int)strlen(s);
        if (strcmp(name, "charAt") == 0) {
            int i = na > 0 ? (int)js_tonum(args[0]) : 0;
            char b[2] = { (i >= 0 && i < len) ? s[i] : 0, 0 };
            return js_str(b);
        }
        if (strcmp(name, "indexOf") == 0 || strcmp(name, "lastIndexOf") == 0) {
            char sub[JS_STR];
            if (na > 0) js_tostr(j, args[0], sub, sizeof(sub)); else sub[0] = 0;
            const char *f = strstr(s, sub);
            if (strcmp(name, "lastIndexOf") == 0) {
                int last = -1;
                const char *q = s;
                while ((q = strstr(q, sub)) != NULL) { last = (int)(q - s); q++; }
                return js_num(last);
            }
            return js_num(f ? (double)(f - s) : -1);
        }
        if (strcmp(name, "substring") == 0 || strcmp(name, "substr") == 0 || strcmp(name, "slice") == 0) {
            int a = na > 0 ? (int)js_tonum(args[0]) : 0;
            int b = na > 1 ? (int)js_tonum(args[1]) : len;
            if (a < 0) a = 0;
            if (strcmp(name, "substr") == 0) { if (b < 0) b = 0; b = a + b; }
            if (b > len) b = len;
            if (a > b) { int t = a; a = b; b = t; }
            if (a >= len) return js_str("");
            if (a < 0) a = 0;
            char out[JS_STR];
            int n = b - a; if (n > JS_STR - 1) n = JS_STR - 1;
            memcpy(out, s + a, (size_t)n); out[n] = 0;
            return js_str(out);
        }
        if (strcmp(name, "toUpperCase") == 0 || strcmp(name, "toLowerCase") == 0) {
            char out[JS_STR];
            int n = len < JS_STR - 1 ? len : JS_STR - 1;
            for (int i = 0; i < n; i++) out[i] = (char)(strcmp(name, "toUpperCase") == 0 ? toupper((unsigned char)s[i]) : tolower((unsigned char)s[i]));
            out[n] = 0;
            return js_str(out);
        }
        if (strcmp(name, "trim") == 0) {
            char out[JS_STR];
            while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
            snprintf(out, sizeof(out), "%s", s);
            size_t l = strlen(out);
            while (l > 0 && (out[l - 1] == ' ' || out[l - 1] == '\t' || out[l - 1] == '\n' || out[l - 1] == '\r')) out[--l] = 0;
            return js_str(out);
        }
        if (strcmp(name, "split") == 0) {
            char sep[JS_STR];
            if (na > 0) js_tostr(j, args[0], sep, sizeof(sep)); else sep[0] = 0;
            int r = js_new_obj(j, 1);
            if (r < 0) return js_undef();
            JsObj *o = &j->heap[r];
            if (!sep[0]) {
                for (int i = 0; i < len && o->nitems < JS_MAX_ITEMS; i++) {
                    char b[2] = { s[i], 0 };
                    o->items[o->nitems++] = js_str(b);
                }
            } else {
                const char *q = s;
                size_t sl = strlen(sep);
                for (;;) {
                    const char *f = strstr(q, sep);
                    char piece[JS_STR];
                    size_t pl = f ? (size_t)(f - q) : strlen(q);
                    if (pl > JS_STR - 1) pl = JS_STR - 1;
                    memcpy(piece, q, pl); piece[pl] = 0;
                    if (o->nitems < JS_MAX_ITEMS) o->items[o->nitems++] = js_str(piece);
                    if (!f) break;
                    q = f + sl;
                }
            }
            return js_objref(r, 1);
        }
        if (strcmp(name, "concat") == 0) {
            char a[JS_STR], b[JS_STR];
            snprintf(a, sizeof(a), "%s", s);
            if (na > 0) js_tostr(j, args[0], b, sizeof(b)); else b[0] = 0;
            char out[JS_STR];
            snprintf(out, sizeof(out), "%s%s", s, b);
            (void)a;
            return js_str(out);
        }
        return js_undef();
    }
    if (recv.kind == JSK_ARR) {
        if (recv.ref < 0 || recv.ref >= JS_MAX_OBJS || !j->heap) return js_undef();
        JsObj *o = &j->heap[recv.ref];
        if (strcmp(name, "push") == 0) {
            for (int i = 0; i < na && o->nitems < JS_MAX_ITEMS; i++) o->items[o->nitems++] = args[i];
            return js_num(o->nitems);
        }
        if (strcmp(name, "pop") == 0) {
            if (o->nitems <= 0) return js_undef();
            return o->items[--o->nitems];
        }
        if (strcmp(name, "shift") == 0) {
            if (o->nitems <= 0) return js_undef();
            JsVal first = o->items[0];
            for (int i = 1; i < o->nitems; i++) o->items[i - 1] = o->items[i];
            o->nitems--;
            return first;
        }
        if (strcmp(name, "unshift") == 0) {
            if (na <= 0 || o->nitems >= JS_MAX_ITEMS) return js_num(o->nitems);
            int add = na; if (o->nitems + add > JS_MAX_ITEMS) add = JS_MAX_ITEMS - o->nitems;
            for (int i = o->nitems - 1; i >= 0; i--) o->items[i + add] = o->items[i];
            for (int i = 0; i < add; i++) o->items[i] = args[i];
            o->nitems += add;
            return js_num(o->nitems);
        }
        if (strcmp(name, "join") == 0) {
            char sep[JS_STR];
            if (na > 0) js_tostr(j, args[0], sep, sizeof(sep)); else snprintf(sep, sizeof(sep), ",");
            char out[JS_STR * 2]; size_t k = 0; out[0] = 0;
            for (int i = 0; i < o->nitems; i++) {
                char e[JS_STR];
                js_tostr(j, o->items[i], e, sizeof(e));
                if (i) { size_t sl = strlen(sep); if (k + sl < sizeof(out) - 1) { memcpy(out + k, sep, sl); k += sl; out[k] = 0; } }
                size_t el = strlen(e); if (k + el >= sizeof(out)) el = sizeof(out) - 1 - k;
                memcpy(out + k, e, el); k += el; out[k] = 0;
            }
            return js_str(out);
        }
        if (strcmp(name, "indexOf") == 0) {
            if (na <= 0) return js_num(-1);
            for (int i = 0; i < o->nitems; i++) {
                if (o->items[i].kind == args[0].kind) {
                    if (args[0].kind == JSK_STR ? strcmp(o->items[i].s, args[0].s) == 0
                        : o->items[i].n == args[0].n) return js_num(i);
                } else if (args[0].kind == JSK_STR && js_tonum(o->items[i]) == js_tonum(args[0])) {
                    /* loose: fallthrough */
                }
            }
            return js_num(-1);
        }
        if (strcmp(name, "reverse") == 0) {
            for (int i = 0, k = o->nitems - 1; i < k; i++, k--) { JsVal t = o->items[i]; o->items[i] = o->items[k]; o->items[k] = t; }
            return recv;
        }
        if (strcmp(name, "slice") == 0) {
            int a = na > 0 ? (int)js_tonum(args[0]) : 0;
            int b = na > 1 ? (int)js_tonum(args[1]) : o->nitems;
            if (a < 0) a = o->nitems + a;
            if (a < 0) a = 0;
            if (b < 0) b = o->nitems + b;
            if (b > o->nitems) b = o->nitems;
            int r = js_new_obj(j, 1);
            if (r < 0) return js_undef();
            for (int i = a; i < b && j->heap[r].nitems < JS_MAX_ITEMS; i++) j->heap[r].items[j->heap[r].nitems++] = o->items[i];
            return js_objref(r, 1);
        }
        return js_undef();
    }
    return js_undef();
}

static JsVal js_call(Js *j, const char *name, JsVal *args, int nargs) {
    char a0[JS_STR];
    if (strcmp(name, "alert") == 0) {
        if (nargs > 0) {
            js_tostr(j, args[0], a0, sizeof(a0));
            snprintf(j->alert, sizeof(j->alert), "%s", a0);
            js_emit(j, "[alert] "); js_emit(j, a0); js_emit(j, "\n");
        }
        return js_bool(0);
    }
    if (strcmp(name, "parseInt") == 0 || strcmp(name, "to_int") == 0) {
        if (nargs > 0) { js_tostr(j, args[0], a0, sizeof(a0)); return js_num(atof(a0)); }
        return js_num(0);
    }
    if (strcmp(name, "parseFloat") == 0 || strcmp(name, "Number") == 0) {
        if (nargs > 0) return js_num(js_tonum(args[0]));
        return js_num(0);
    }
    if (strcmp(name, "String") == 0) {
        if (nargs > 0) { js_tostr(j, args[0], a0, sizeof(a0)); return js_str(a0); }
        return js_str("");
    }
    if (strcmp(name, "Boolean") == 0) return js_bool(nargs > 0 ? js_truth(args[0]) : 0);
    if (strcmp(name, "isNaN") == 0) return js_bool(nargs > 0 ? (js_tonum(args[0]) != js_tonum(args[0])) : 0);
    if (strcmp(name, "Math.abs") == 0 || strcmp(name, "abs") == 0) return js_num(nargs > 0 ? fabs(js_tonum(args[0])) : 0);
    if (strcmp(name, "Math.floor") == 0 || strcmp(name, "floor") == 0) return js_num(nargs > 0 ? floor(js_tonum(args[0])) : 0);
    if (strcmp(name, "Math.ceil") == 0 || strcmp(name, "ceil") == 0) return js_num(nargs > 0 ? ceil(js_tonum(args[0])) : 0);
    if (strcmp(name, "Math.round") == 0 || strcmp(name, "round") == 0) return js_num(nargs > 0 ? floor(js_tonum(args[0]) + 0.5) : 0);
    {
        JsVal out = js_undef();
        js_run_func2(j, name, args, nargs, &out, NULL);
        return out;
    }
}

/* ---- expression parser ---- */
static int js_parse_args(Js *j, JsVal *args, int maxargs) {
    int na = 0;
    if (js_eat(j, "(")) {
        if (!js_peek(j, ")")) {
            do {
                JsVal a = js_expr(j);
                if (na < maxargs) args[na++] = a;
            } while (js_eat(j, ","));
        }
        js_eat(j, ")");
    }
    return na;
}

static JsVal js_primary(Js *j) {
    JsVal v = js_undef();
    int have_lv = 0;
    j->lv_kind = 0;
    if (j->p >= j->nt) return v;
    JsTok *t = &j->tok[j->p];
    if (t->type == 0) { j->p++; v = js_num(t->n); }
    else if (t->type == 1) { j->p++; v = js_str(t->s); }
    else if (t->type == 3) {
        if (strcmp(t->s, "(") == 0) {
            j->p++;
            v = js_expr(j);
            js_eat(j, ")");
        } else if (strcmp(t->s, "[") == 0) {
            /* array literal */
            j->p++;
            int r = js_new_obj(j, 1);
            if (r < 0) return js_undef();
            JsObj *o = &j->heap[r];
            if (!js_peek(j, "]")) {
                do {
                    if (js_peek(j, "]")) break;
                    JsVal e = js_expr(j);
                    if (o->nitems < JS_MAX_ITEMS) o->items[o->nitems++] = e;
                } while (js_eat(j, ","));
            }
            js_eat(j, "]");
            v = js_objref(r, 1);
        } else if (strcmp(t->s, "{") == 0) {
            /* object literal */
            j->p++;
            int r = js_new_obj(j, 0);
            if (r < 0) return js_undef();
            JsObj *o = &j->heap[r];
            while (!js_peek(j, "}") && j->p < j->nt) {
                char key[24] = "";
                if (js_peek_type(j, 2) || js_peek_type(j, 1) || js_peek_type(j, 0)) {
                    snprintf(key, sizeof(key), "%s", j->tok[j->p].s);
                    j->p++;
                } else { j->p++; continue; }
                if (!js_eat(j, ":")) { continue; }
                JsVal val = js_expr(j);
                if (o->nprops < JS_MAX_PROPS) {
                    snprintf(o->props[o->nprops].key, sizeof(o->props[o->nprops].key), "%s", key);
                    o->props[o->nprops].v = val;
                    o->nprops++;
                }
                js_eat(j, ",");
            }
            js_eat(j, "}");
            v = js_objref(r, 0);
        } else {
            j->p++;
            return js_undef(); /* stray operator */
        }
    } else if (t->type == 2) {
        char name[64];
        snprintf(name, sizeof(name), "%s", t->s);
        if (strcmp(name, "true") == 0) { j->p++; return js_bool(1); }
        if (strcmp(name, "false") == 0) { j->p++; return js_bool(0); }
        if (strcmp(name, "null") == 0 || strcmp(name, "undefined") == 0) { j->p++; return js_undef(); }
        if (strcmp(name, "document") == 0) { j->p++; v = js_mk(JSK_DOC); goto postfix; }
        if (strcmp(name, "console") == 0) { j->p++; v = js_mk(JSK_CONSOLE); goto postfix; }
        if (strcmp(name, "Math") == 0) { j->p++; v = js_mk(JSK_MATH); goto postfix; }
        if (strcmp(name, "this") == 0) {
            j->p++;
            JsVar *tv = js_findvar(j, "this");
            v = tv ? tv->v : js_undef();
            goto postfix;
        }
        if (strcmp(name, "new") == 0) {
            j->p++;
            char cname[64] = "";
            if (js_peek_type(j, 2)) { snprintf(cname, sizeof(cname), "%s", j->tok[j->p].s); j->p++; }
            JsVal args[6]; int na = 0;
            if (js_peek(j, "(")) na = js_parse_args(j, args, 6);
            int r = js_new_obj(j, 0);
            if (r < 0) return js_undef();
            JsVal obj = js_objref(r, 0);
            JsVal out = obj;
            if (cname[0] && js_findfunc(j, cname)) js_run_func2(j, cname, args, na, &out, &obj);
            if (out.kind == JSK_OBJ) v = out; else v = obj;
        } else if (j->p + 1 < j->nt && j->tok[j->p + 1].type == 3 && strcmp(j->tok[j->p + 1].s, "(") == 0) {
            j->p++;
            JsVal args[6]; int na = js_parse_args(j, args, 6);
            if (strcmp(name, "document") == 0) { v = js_undef(); }
            else if (js_findfunc(j, name)) {
                JsVal out = js_undef();
                js_run_func2(j, name, args, na, &out, NULL);
                v = out;
            } else v = js_call(j, name, args, na);
        } else {
            j->p++;
            JsVar *vr = js_findvar(j, name);
            v = vr ? vr->v : js_undef();
            j->lv_kind = 1;
            snprintf(j->lv_var, sizeof(j->lv_var), "%s", name);
            have_lv = 1;
        }
    } else {
        j->p++;
        return js_undef();
    }

    /* postfix chain: .prop / [expr] / ++ / -- */
postfix:
    for (;;) {
        if (j->p + 1 < j->nt && j->tok[j->p].type == 3 && strcmp(j->tok[j->p].s, ".") == 0 && j->tok[j->p + 1].type == 2) {
            char prop[64];
            snprintf(prop, sizeof(prop), "%s", j->tok[j->p + 1].s);
            j->p += 2;
            if (js_peek(j, "(")) {
                JsVal args[6]; int na = js_parse_args(j, args, 6);
                v = js_method(j, v, prop, args, na);
                j->lv_kind = 0;
                have_lv = 0;
            } else {
                JsVal base = v;
                v = js_getprop(j, base, prop);
                j->lv_kind = 2;
                j->lv_base = base;
                snprintf(j->lv_key, sizeof(j->lv_key), "%s", prop);
                have_lv = 1;
            }
        } else if (j->p < j->nt && j->tok[j->p].type == 3 && strcmp(j->tok[j->p].s, "[") == 0) {
            j->p++;
            JsVal idxv = js_expr(j);
            js_eat(j, "]");
            JsVal base = v;
            char key[24];
            if (idxv.kind == JSK_STR) snprintf(key, sizeof(key), "%s", idxv.s);
            else {
                double d = js_tonum(idxv);
                if (d == (long long)d) snprintf(key, sizeof(key), "%lld", (long long)d);
                else snprintf(key, sizeof(key), "%g", d);
            }
            v = js_getprop(j, base, key);
            j->lv_kind = 3;
            j->lv_base = base;
            int ki = 0; js_is_numkey(key, &ki);
            j->lv_idx = ki;
            snprintf(j->lv_key, sizeof(j->lv_key), "%s", key);
            have_lv = 1;
        } else if (j->p < j->nt && j->tok[j->p].type == 3 &&
                   (strcmp(j->tok[j->p].s, "++") == 0 || strcmp(j->tok[j->p].s, "--") == 0)) {
            int inc = strcmp(j->tok[j->p].s, "++") == 0 ? 1 : -1;
            j->p++;
            JsVal old = v;
            JsVal nv = js_num(js_tonum(old) + inc);
            if (j->lv_kind == 1) js_setvar(j, j->lv_var, nv);
            else if (j->lv_kind == 2) js_setprop(j, j->lv_base, j->lv_key, nv);
            else if (j->lv_kind == 3) js_setprop(j, j->lv_base, j->lv_key, nv);
            v = old;
        } else break;
    }
    (void)have_lv;
    return v;
}

static JsVal js_unary(Js *j) {
    if (js_eat(j, "!")) { JsVal v = js_unary(j); return js_bool(!js_truth(v)); }
    if (js_eat(j, "-")) { JsVal v = js_unary(j); return js_num(-js_tonum(v)); }
    if (js_eat(j, "+")) { JsVal v = js_unary(j); return js_num(js_tonum(v)); }
    if (j->p < j->nt && j->tok[j->p].type == 2 && strcmp(j->tok[j->p].s, "typeof") == 0) {
        j->p++;
        JsVal v = js_unary(j);
        const char *tn = v.kind == JSK_NUM ? "number" : v.kind == JSK_STR ? "string" :
                         v.kind == JSK_BOOL ? "boolean" : v.kind == JSK_ARR ? "object" :
                         v.kind == JSK_OBJ ? "object" : "undefined";
        return js_str(tn);
    }
    if (js_eat(j, "++")) { JsVal v = js_unary(j); return v; }
    if (js_eat(j, "--")) { JsVal v = js_unary(j); return v; }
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
            if (a.kind == JSK_STR || b.kind == JSK_STR) {
                char x[JS_STR], y[JS_STR], z[JS_STR * 2];
                js_tostr(j, a, x, sizeof(x)); js_tostr(j, b, y, sizeof(y));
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
        int strict = 0;
        if (js_eat(j, "===")) strict = 1;
        else if (js_eat(j, "!==")) strict = 2;
        else if (js_eat(j, "==")) strict = 0;
        else if (js_eat(j, "!=")) strict = -1;
        else break;
        JsVal b = js_rel(j);
        int eq;
        if (a.kind == JSK_STR && b.kind == JSK_STR) eq = strcmp(a.s, b.s) == 0;
        else if ((a.kind == JSK_OBJ || a.kind == JSK_ARR) || (b.kind == JSK_OBJ || b.kind == JSK_ARR))
            eq = (a.kind == b.kind && a.ref == b.ref);
        else if (a.kind == JSK_UNDEF || b.kind == JSK_UNDEF) {
            if (strict == 0) eq = (a.kind == b.kind);
            else eq = (a.kind == b.kind && a.kind == JSK_UNDEF);
        } else if (a.kind == JSK_STR || b.kind == JSK_STR) {
            char x[JS_STR], y[JS_STR];
            js_tostr(j, a, x, sizeof(x)); js_tostr(j, b, y, sizeof(y));
            if (strict == 1 || strict == 2) eq = 0;
            else eq = strcmp(x, y) == 0;
        } else eq = js_tonum(a) == js_tonum(b);
        if (strict < 0) eq = !eq;
        a = js_bool(eq);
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
static JsVal js_assign(Js *j);
static JsVal js_cond(Js *j) {
    JsVal c = js_or(j);
    if (js_eat(j, "?")) {
        JsVal a = js_assign(j);
        js_eat(j, ":");
        JsVal b = js_assign(j);
        return js_truth(c) ? a : b;
    }
    return c;
}
static JsVal js_assign(Js *j) {
    JsVal v = js_cond(j);
    static const char *aops[] = { "=", "+=", "-=", "*=", "/=", "%=", 0 };
    for (int ai = 0; aops[ai]; ai++) {
        if (!js_peek(j, aops[ai])) continue;
        /* capture the lvalue before RHS evaluation can clobber it */
        int lvk = j->lv_kind;
        JsVal lvb = j->lv_base;
        char lvk_key[24], lvvar[24];
        snprintf(lvk_key, sizeof(lvk_key), "%s", j->lv_key);
        snprintf(lvvar, sizeof(lvvar), "%s", j->lv_var);
        j->p++;
        JsVal rhs = js_assign(j);
        JsVal nv = rhs;
        if (strcmp(aops[ai], "=") != 0) {
            char op = aops[ai][0];
            if (op == '+') {
                if (v.kind == JSK_STR || rhs.kind == JSK_STR) {
                    char x[JS_STR], y[JS_STR], z[JS_STR * 2];
                    js_tostr(j, v, x, sizeof(x)); js_tostr(j, rhs, y, sizeof(y));
                    snprintf(z, sizeof(z), "%s%s", x, y);
                    nv = js_str(z);
                } else nv = js_num(js_tonum(v) + js_tonum(rhs));
            } else if (op == '-') nv = js_num(js_tonum(v) - js_tonum(rhs));
            else if (op == '*') nv = js_num(js_tonum(v) * js_tonum(rhs));
            else if (op == '/') { double d = js_tonum(rhs); nv = js_num(d != 0 ? js_tonum(v) / d : 0); }
            else if (op == '%') { double d = js_tonum(rhs); nv = js_num(d != 0 ? fmod(js_tonum(v), d) : 0); }
        }
        if (lvk == 1) js_setvar(j, lvvar, nv);
        else if (lvk == 2) js_setprop(j, lvb, lvk_key, nv);
        else if (lvk == 3) js_setprop(j, lvb, lvk_key, nv);
        j->lv_kind = 0;
        return nv;
    }
    return v;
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
/* find matching '}' index from a '{' at start */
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
static void js_run_func2(Js *j, const char *name, JsVal *args, int nargs, JsVal *out, const JsVal *thisv) {
    JsFunc *f = js_findfunc(j, name);
    if (!f) { *out = js_mk(JSK_UNDEF); return; }
    JsVar savedvars[JS_MAX_VARS]; int savednv = j->nv;
    memcpy(savedvars, j->vars, sizeof(JsVar) * (size_t)j->nv);
    for (int i = 0; i < f->np; i++) js_setvar(j, f->params[i], i < nargs ? args[i] : js_mk(JSK_UNDEF));
    if (thisv) js_setvar(j, "this", *thisv);
    int savep = j->p, saveret = j->ret, savebrk = j->brk, savecont = j->cont;
    JsVal savedrv = j->rv;
    j->p = f->body; j->ret = 0; j->brk = 0; j->cont = 0;
    while (j->p < f->end && !j->ret && j->steps < 280000) {
        j->steps++;
        js_exec_stmt(j);
    }
    *out = j->ret ? j->rv : js_mk(JSK_UNDEF);
    j->p = savep; j->ret = saveret; j->rv = savedrv; j->brk = savebrk; j->cont = savecont;
    j->nv = savednv;
    memcpy(j->vars, savedvars, sizeof(JsVar) * (size_t)savednv);
}

/* index of token just after the statement starting at idx (handles blocks) */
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
            JsVal v = js_mk(JSK_UNDEF);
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
        j->p = hasElse ? elseEnd : thenEnd;
        return;
    }
    if (js_peek(j, "while")) {
        j->p++;
        js_eat(j, "(");
        int cond = j->p;
        int depth = 0, i = cond;
        for (; i < j->nt; i++) {
            if (js_peek_at(j, i, "(")) depth++;
            else if (js_peek_at(j, i, ")")) { if (depth == 0) break; depth--; }
        }
        int bodystart = i + 1;
        int bodyend;
        if (js_peek_at(j, bodystart, "{")) bodyend = js_match_brace(j, bodystart);
        else bodyend = js_stmt_end(j, bodystart) - 1;
        int guard = 0;
        for (;;) {
            j->p = cond;
            JsVal c = js_expr(j);
            if (!js_truth(c)) break;
            j->p = bodystart;
            if (js_peek_at(j, bodystart, "{")) {
                j->p++;
                while (j->p < bodyend && !j->ret && !j->brk && !j->cont) js_exec_stmt(j);
            } else js_exec_stmt(j);
            if (j->brk) { j->brk = 0; break; }
            if (j->ret) break;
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
        /* for (var|let|const? ident in expr) */
        int fi = init, fin = 0;
        if (js_peek_at(j, fi, "var") || js_peek_at(j, fi, "let") || js_peek_at(j, fi, "const")) { fi++; fin = 1; }
        if (fi + 1 < j->nt && j->tok[fi].type == 2 && js_peek_at(j, fi + 1, "in")) {
            char varname[64];
            snprintf(varname, sizeof(varname), "%s", j->tok[fi].s);
            j->p = fi + 2;
            JsVal coll = js_expr(j);
            js_eat(j, ")");
            int bodystart = j->p;
            int bodyend;
            if (js_peek(j, "{")) bodyend = js_match_brace(j, bodystart);
            else bodyend = js_stmt_end(j, bodystart) - 1;
            /* key list snapshot */
            char keys[32][24]; int nk = 0;
            if (coll.kind == JSK_ARR || coll.kind == JSK_OBJ) {
                if (coll.ref >= 0 && coll.ref < JS_MAX_OBJS && j->heap) {
                    JsObj *o = &j->heap[coll.ref];
                    if (coll.kind == JSK_ARR) {
                        for (int i = 0; i < o->nitems && nk < 32; i++) snprintf(keys[nk++], 24, "%d", i);
                    } else {
                        for (int i = 0; i < o->nprops && nk < 32; i++) snprintf(keys[nk++], 24, "%s", o->props[i].key);
                    }
                }
            } else if (coll.kind == JSK_STR) {
                size_t l = strlen(coll.s);
                for (size_t i = 0; i < l && nk < 32; i++) snprintf(keys[nk++], 24, "%d", (int)i);
            }
            (void)fin;
            for (int k = 0; k < nk; k++) {
                js_setvar(j, varname, js_str(keys[k]));
                j->p = bodystart;
                if (j->tok[bodystart].type == 3 && strcmp(j->tok[bodystart].s, "{") == 0) {
                    j->p++;
                    while (j->p < bodyend && !j->ret && !j->brk && !j->cont) js_exec_stmt(j);
                } else js_exec_stmt(j);
                if (j->brk) { j->brk = 0; break; }
                if (j->ret) break;
                j->cont = 0;
            }
            j->p = bodyend + 1;
            return;
        }
        /* classic for (init; cond; step) */
        int depth = 0, s1 = -1, s2 = -1;
        for (int i = init; i < j->nt; i++) {
            if (js_peek_at(j, i, "(") || js_peek_at(j, i, "[")) depth++;
            else if (js_peek_at(j, i, ")") || js_peek_at(j, i, "]")) { if (depth == 0) break; depth--; }
            else if (js_peek_at(j, i, ";") && depth == 0) { if (s1 < 0) s1 = i; else { s2 = i; break; } }
        }
        if (s1 < 0 || s2 < 0) { j->p = init; j->steps++; return; }
        int cond = s1 + 1, step = s2 + 1;
        int rp = 0, i = cond;
        depth = 0;
        for (; i < j->nt; i++) {
            if (js_peek_at(j, i, "(")) depth++;
            else if (js_peek_at(j, i, ")")) { if (depth == 0) break; depth--; }
        }
        rp = i;
        int bodystart = rp + 1;
        int bodyend;
        if (js_peek_at(j, bodystart, "{")) bodyend = js_match_brace(j, bodystart);
        else bodyend = js_stmt_end(j, bodystart) - 1;
        j->p = init;
        js_exec_stmt(j); /* init statement */
        int guard = 0;
        for (;;) {
            j->p = cond;
            if (j->p < s2 && !js_peek(j, ";")) {
                JsVal c = js_expr(j);
                if (!js_truth(c)) break;
            }
            j->p = bodystart;
            if (js_peek_at(j, bodystart, "{")) {
                j->p++;
                while (j->p < bodyend && !j->ret && !j->brk && !j->cont) js_exec_stmt(j);
            } else js_exec_stmt(j);
            if (j->brk) { j->brk = 0; break; }
            if (j->ret) break;
            j->cont = 0;
            j->p = step;
            if (j->p < rp) js_exec_stmt(j);
            if (++guard > 100000 || j->steps > 300000) break;
        }
        j->p = bodyend + 1;
        return;
    }
    if (js_peek(j, "return")) {
        j->p++;
        j->rv = (js_peek(j, ";") || js_peek(j, "}")) ? js_mk(JSK_UNDEF) : js_expr(j);
        j->ret = 1;
        js_eat(j, ";");
        return;
    }
    if (js_peek(j, "break")) { j->p++; js_eat(j, ";"); j->brk = 1; return; }
    if (js_peek(j, "continue")) { j->p++; js_eat(j, ";"); j->cont = 1; return; }
    js_expr(j);
    js_eat(j, ";");
}

static int js_run_h(const char *src, char *out, size_t osz, char *alert, size_t asz, JsHost *host) {
    Js *j = (Js *)calloc(1, sizeof(Js));
    if (!j) return -1;
    j->heap = (JsObj *)calloc(JS_MAX_OBJS, sizeof(JsObj));
    if (!j->heap) { free(j); return -1; }
    j->host = host;
    j->out = out; j->osz = osz; j->olen = 0;
    if (out && osz) out[0] = 0;
    js_tokenize(j, src, NULL);
    while (j->p < j->nt && j->steps < 300000) {
        js_exec_stmt(j);
    }
    if (alert && asz) snprintf(alert, asz, "%s", j->alert);
    int steps = j->steps;
    free(j->heap);
    free(j);
    return steps;
}
static int js_run(const char *src, char *out, size_t osz, char *alert, size_t asz) {
    return js_run_h(src, out, osz, alert, asz, NULL);
}
#endif
