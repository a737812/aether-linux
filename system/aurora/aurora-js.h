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
 * 2.8.0 additions: class/extends/super/static methods, function values
 * (function expressions, arrow functions, callbacks), try/catch/finally/throw,
 * switch/case, do..while, for..of, template literals, JSON.*, Object.*,
 * extra String/Array/Number/Math methods, DOM createElement/appendChild/
 * removeChild/querySelectorAll/addEventListener/onclick/value, setTimeout/
 * setInterval timers, and a persistent js_ctx_* context for event dispatch.
 * Still not a full ES engine: no regex, Promise/async, generators, getters/
 * setters, or prototype mutation (classes are enough for page scripts).
 * Include directly in the C file that needs it (static linkage). */
#ifndef AURORA_JS_H
#define AURORA_JS_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#define JS_MAX_TOK 8192
#define JS_MAX_VARS 96
#define JS_MAX_FUNCS 64
#define JS_MAX_PARAMS 8
#define JS_MAX_NEST 256
#define JS_STR 160
#define JS_MAX_OBJS 48
#define JS_MAX_PROPS 12
#define JS_MAX_ITEMS 48
#define JS_MAX_CLASSES 16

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
#define JSK_FUNC 9    /* function value (ref = index into Js.funcs) */
#define JSK_JSON 10   /* builtin `JSON` */
#define JSK_OBJECT 11 /* builtin `Object` */
#define JSK_CLASS 12  /* class reference (ref = index into Js.classes) */
#define JSK_ARRAYCTOR 13 /* builtin `Array` */

typedef struct { int kind; double n; char s[JS_STR]; int ref; } JsVal;
typedef struct { int type; /*0 num 1 str 2 id 3 op 4 eof*/ double n; char s[64]; } JsTok;
typedef struct { char name[24]; JsVal v; } JsVar;
typedef struct {
    char name[24]; int np; char params[JS_MAX_PARAMS][24]; int body; int end;
    char owner[24];   /* class name for methods/constructors ("" for plain functions) */
    int arrow;        /* expression body: token range [body,end) */
    int is_static;    /* static class method */
} JsFunc;
typedef struct { char name[24]; char parent[24]; int has_ctor; } JsClass;
typedef struct { char key[24]; JsVal v; } JsProp;
typedef struct {
    int used, is_arr, dom; /* dom: DOM node id (>=0) when this object is a DOM element */
    char cls[24];          /* class name for instances created with `new Class()` */
    JsProp props[JS_MAX_PROPS]; int nprops;
    JsVal items[JS_MAX_ITEMS]; int nitems;
} JsObj;

/* Optional host bridge (Aurora Browser provides DOM + re-render callbacks).
 * The first three callbacks exist since 2.6.x; the v2.8.0 callbacks are optional
 * (they may be NULL) and enable dynamic DOM, events and timers. */
typedef struct {
    void *ud;
    int (*dom_get)(void *ud, const char *id);                              /* -> node id or -1 */
    void (*dom_get_text)(void *ud, int node, char *out, size_t osz);       /* read textContent */
    void (*dom_set_text)(void *ud, int node, const char *text, int is_html); /* write textContent/innerHTML */
    int (*dom_create)(void *ud, const char *tag);                           /* -> new node id or -1 */
    int (*dom_append)(void *ud, int parent, int child);                     /* -> 0 ok */
    int (*dom_remove)(void *ud, int node);                                  /* -> 0 ok */
    int (*dom_query_all)(void *ud, const char *sel, int *out, int max);     /* -> count */
    int (*bind_event)(void *ud, int node, const char *type, int fn_ref);    /* -> id or -1 */
    int (*set_timer)(void *ud, int fn_ref, int ms, int repeat);             /* -> timer id or -1 */
    void (*clear_timer)(void *ud, int id);
    void (*dom_set_prop)(void *ud, int node, const char *key, const char *val);
} JsHost;

typedef struct {
    JsTok tok[JS_MAX_TOK]; int nt, p;
    JsVar vars[JS_MAX_VARS]; int nv;
    JsFunc funcs[JS_MAX_FUNCS]; int nf;
    JsClass classes[JS_MAX_CLASSES]; int ncls;
    char cur_class[24];     /* class whose method is currently executing (for super) */
    char *out; size_t osz, olen;
    char alert[JS_STR];
    int steps;
    int brk, cont, ret;
    int throwing; JsVal throwv;   /* throw / try..catch unwinding */
    int call_depth;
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
static void js_run_func_idx(Js *j, int fi, JsVal *args, int nargs, JsVal *out, const JsVal *thisv);
static int js_find_method(Js *j, const char *cls, const char *name, int want_static);
static JsClass *js_class_find(Js *j, const char *name);
static int js_find_ctor(Js *j, const char *cls);
static JsVal js_mk(int k);
static JsVal js_str(const char *s);
static JsVal js_funcval(int idx);
static JsVal js_parse_arrow(Js *j, char params[][24], int np);
static JsVal js_parse_func_expr(Js *j);
static void js_parse_class(Js *j);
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
static JsVal js_funcval(int idx) { JsVal v = js_mk(JSK_FUNC); v.ref = idx; return v; }
static double js_tonum(JsVal v) {
    if (v.kind == JSK_STR) return atof(v.s);
    if (v.kind == JSK_OBJ || v.kind == JSK_ARR || v.kind == JSK_UNDEF) return 0;
    return v.n;
}
static int js_truth(JsVal v) {
    if (v.kind == JSK_STR) return v.s[0] != 0 && strcmp(v.s, "0") != 0;
    if (v.kind == JSK_OBJ || v.kind == JSK_ARR || v.kind == JSK_DOC || v.kind == JSK_CONSOLE ||
        v.kind == JSK_MATH || v.kind == JSK_FUNC || v.kind == JSK_JSON || v.kind == JSK_OBJECT ||
        v.kind == JSK_CLASS || v.kind == JSK_ARRAYCTOR) return 1;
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
    if (v.kind == JSK_FUNC) { snprintf(out, osz, "function () { [code] }"); return; }
    if (v.kind == JSK_JSON) { snprintf(out, osz, "[object JSON]"); return; }
    if (v.kind == JSK_OBJECT) { snprintf(out, osz, "[object Object]"); return; }
    if (v.kind == JSK_CLASS) { snprintf(out, osz, "[class %s]", (j && v.ref >= 0 && v.ref < j->ncls) ? j->classes[v.ref].name : "?"); return; }
    if (v.kind == JSK_ARRAYCTOR) { snprintf(out, osz, "[function Array]"); return; }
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
                                     "+=", "-=", "*=", "/=", "%=", "=>", 0 };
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
static JsClass *js_class_find(Js *j, const char *name) {
    if (!name || !name[0]) return NULL;
    for (int i = 0; i < j->ncls; i++) if (strcmp(j->classes[i].name, name) == 0) return &j->classes[i];
    return NULL;
}
/* walk the class chain (own class first, then parent) */
static int js_find_method(Js *j, const char *cls, const char *name, int want_static) {
    char full[64];
    int depth = 0;
    while (cls && cls[0] && depth++ < 8) {
        snprintf(full, sizeof(full), "%s.%s", cls, name);
        for (int i = j->nf - 1; i >= 0; i--)
            if (j->funcs[i].owner[0] && strcmp(j->funcs[i].name, full) == 0 &&
                (want_static ? j->funcs[i].is_static : !j->funcs[i].is_static)) return i;
        JsClass *c = js_class_find(j, cls);
        if (!c) break;
        cls = c->parent;
    }
    return -1;
}
static int js_find_ctor(Js *j, const char *cls) {
    char full[64];
    int depth = 0;
    while (cls && cls[0] && depth++ < 8) {
        snprintf(full, sizeof(full), "%s.constructor", cls);
        for (int i = j->nf - 1; i >= 0; i--)
            if (j->funcs[i].owner[0] && !j->funcs[i].is_static && strcmp(j->funcs[i].name, full) == 0) return i;
        JsClass *c = js_class_find(j, cls);
        if (!c) break;
        cls = c->parent;
    }
    return -1;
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
            (strcmp(key, "value") == 0 || strcmp(key, "text") == 0)) {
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
        (strcmp(key, "textContent") == 0 || strcmp(key, "innerHTML") == 0 ||
         strcmp(key, "innerText") == 0 || strcmp(key, "value") == 0)) {
        char buf[JS_STR * 4];
        js_tostr(j, val, buf, sizeof(buf));
        if (j->host->dom_set_text) j->host->dom_set_text(j->host->ud, o->dom, buf, strcmp(key, "innerHTML") == 0);
        return;
    }
    if (base.kind == JSK_OBJ && o->dom >= 0 && j->host && strcmp(key, "onclick") == 0 && val.kind == JSK_FUNC) {
        if (j->host->bind_event) j->host->bind_event(j->host->ud, o->dom, "click", val.ref);
        return;
    }
    if (base.kind == JSK_OBJ && o->dom >= 0 && j->host && j->host->dom_set_prop &&
        (strcmp(key, "id") == 0 || strcmp(key, "className") == 0)) {
        char buf[JS_STR];
        js_tostr(j, val, buf, sizeof(buf));
        j->host->dom_set_prop(j->host->ud, o->dom, key, buf);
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

/* ---- JSON.stringify / JSON.parse (v2.8.0) ---- */
static JsVal js_str_int(int i) { char b[24]; snprintf(b, sizeof(b), "%d", i); return js_str(b); }
static void js_jstr_add(char *out, size_t osz, size_t *k, const char *s) {
    size_t l = strlen(s);
    if (*k + l >= osz) l = osz - 1 - *k;
    memcpy(out + *k, s, l);
    *k += l;
    out[*k] = 0;
}
static void js_json_stringify(Js *j, JsVal v, char *out, size_t osz, size_t *k) {
    char tmp[JS_STR];
    if (v.kind == JSK_STR) {
        js_jstr_add(out, osz, k, "\"");
        for (const char *p = v.s; *p && *k + 2 < osz; p++) {
            if (*p == '"' || *p == '\\') { char e[3] = { '\\', *p, 0 }; js_jstr_add(out, osz, k, e); }
            else if (*p == '\n') js_jstr_add(out, osz, k, "\\n");
            else if (*p == '\t') js_jstr_add(out, osz, k, "\\t");
            else if (*p == '\r') js_jstr_add(out, osz, k, "\\r");
            else { char e[2] = { *p, 0 }; js_jstr_add(out, osz, k, e); }
        }
        js_jstr_add(out, osz, k, "\"");
    } else if (v.kind == JSK_NUM) {
        double d = v.n;
        if (d == (long long)d && d > -1e15 && d < 1e15) snprintf(tmp, sizeof(tmp), "%lld", (long long)d);
        else snprintf(tmp, sizeof(tmp), "%.12g", d);
        js_jstr_add(out, osz, k, tmp);
    } else if (v.kind == JSK_BOOL) {
        js_jstr_add(out, osz, k, v.n != 0 ? "true" : "false");
    } else if (v.kind == JSK_UNDEF) {
        js_jstr_add(out, osz, k, "null");
    } else if (v.kind == JSK_ARR || v.kind == JSK_OBJ) {
        if (v.ref < 0 || v.ref >= JS_MAX_OBJS || !j->heap) { js_jstr_add(out, osz, k, "null"); return; }
        JsObj *o = &j->heap[v.ref];
        if (v.kind == JSK_ARR) {
            js_jstr_add(out, osz, k, "[");
            for (int i = 0; i < o->nitems; i++) {
                if (i) js_jstr_add(out, osz, k, ",");
                js_json_stringify(j, o->items[i], out, osz, k);
            }
            js_jstr_add(out, osz, k, "]");
        } else {
            js_jstr_add(out, osz, k, "{");
            for (int i = 0; i < o->nprops; i++) {
                if (i) js_jstr_add(out, osz, k, ",");
                JsVal kv = js_str(o->props[i].key);
                js_json_stringify(j, kv, out, osz, k);
                js_jstr_add(out, osz, k, ":");
                js_json_stringify(j, o->props[i].v, out, osz, k);
            }
            js_jstr_add(out, osz, k, "}");
        }
    } else {
        js_jstr_add(out, osz, k, "null");
    }
}
static void js_jskip(const char *s, int len, int *p) {
    while (*p < len && (s[*p] == ' ' || s[*p] == '\t' || s[*p] == '\n' || s[*p] == '\r')) (*p)++;
}
static int js_json_parse_val(Js *j, const char *s, int len, int *p, JsVal *out) {
    js_jskip(s, len, p);
    if (*p >= len) return 0;
    char c = s[*p];
    if (c == '{') {
        (*p)++;
        int r = js_new_obj(j, 0);
        if (r < 0) return 0;
        JsObj *o = &j->heap[r];
        js_jskip(s, len, p);
        if (*p < len && s[*p] == '}') { (*p)++; *out = js_objref(r, 0); return 1; }
        for (;;) {
            js_jskip(s, len, p);
            JsVal kv;
            if (!js_json_parse_val(j, s, len, p, &kv) || kv.kind != JSK_STR) return 0;
            js_jskip(s, len, p);
            if (*p >= len || s[*p] != ':') return 0;
            (*p)++;
            JsVal vv;
            if (!js_json_parse_val(j, s, len, p, &vv)) return 0;
            if (o->nprops < JS_MAX_PROPS) {
                snprintf(o->props[o->nprops].key, sizeof(o->props[o->nprops].key), "%s", kv.s);
                o->props[o->nprops].v = vv;
                o->nprops++;
            }
            js_jskip(s, len, p);
            if (*p < len && s[*p] == ',') { (*p)++; continue; }
            if (*p < len && s[*p] == '}') { (*p)++; break; }
            return 0;
        }
        *out = js_objref(r, 0);
        return 1;
    }
    if (c == '[') {
        (*p)++;
        int r = js_new_obj(j, 1);
        if (r < 0) return 0;
        JsObj *o = &j->heap[r];
        js_jskip(s, len, p);
        if (*p < len && s[*p] == ']') { (*p)++; *out = js_objref(r, 1); return 1; }
        for (;;) {
            JsVal vv;
            if (!js_json_parse_val(j, s, len, p, &vv)) return 0;
            if (o->nitems < JS_MAX_ITEMS) o->items[o->nitems++] = vv;
            js_jskip(s, len, p);
            if (*p < len && s[*p] == ',') { (*p)++; continue; }
            if (*p < len && s[*p] == ']') { (*p)++; break; }
            return 0;
        }
        *out = js_objref(r, 1);
        return 1;
    }
    if (c == '"') {
        (*p)++;
        char buf[JS_STR]; int k = 0;
        while (*p < len && s[*p] != '"') {
            char ch = s[(*p)++];
            if (ch == '\\' && *p < len) {
                char e = s[(*p)++];
                if (e == 'n') ch = '\n'; else if (e == 't') ch = '\t'; else if (e == 'r') ch = '\r'; else ch = e;
            }
            if (k < JS_STR - 1) buf[k++] = ch;
        }
        if (*p < len && s[*p] == '"') (*p)++;
        buf[k] = 0;
        *out = js_str(buf);
        return 1;
    }
    if (strncmp(s + *p, "true", 4) == 0) { *p += 4; *out = js_bool(1); return 1; }
    if (strncmp(s + *p, "false", 5) == 0) { *p += 5; *out = js_bool(0); return 1; }
    if (strncmp(s + *p, "null", 4) == 0) { *p += 4; *out = js_undef(); return 1; }
    {
        char *e = NULL;
        char nb[48];
        int k = 0;
        while (*p < len && k < 46 && (isdigit((unsigned char)s[*p]) || s[*p] == '-' || s[*p] == '+' ||
                                      s[*p] == '.' || s[*p] == 'e' || s[*p] == 'E')) nb[k++] = s[(*p)++];
        nb[k] = 0;
        if (k == 0) return 0;
        double d = strtod(nb, &e);
        if (e == nb) return 0;
        *out = js_num(d);
        return 1;
    }
}
static int js_sort_cmp(Js *j, JsVal a, JsVal b, int cmpfi) {
    if (cmpfi >= 0) {
        JsVal ca[2]; ca[0] = a; ca[1] = b;
        JsVal r = js_undef();
        js_run_func_idx(j, cmpfi, ca, 2, &r, NULL);
        return (int)js_tonum(r);
    }
    if (a.kind == JSK_NUM && b.kind == JSK_NUM) return a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
    char x[JS_STR], y[JS_STR];
    js_tostr(j, a, x, sizeof(x));
    js_tostr(j, b, y, sizeof(y));
    return strcmp(x, y);
}

/* built-in methods on strings / arrays / document / console / Math */
static JsVal js_method(Js *j, JsVal recv, const char *name, JsVal *args, int na) {
    if (recv.kind == JSK_OBJ) {
        if (recv.ref >= 0 && recv.ref < JS_MAX_OBJS && j->heap) {
            JsObj *o = &j->heap[recv.ref];
            if (o->dom >= 0 && j->host) {
                if (strcmp(name, "addEventListener") == 0 && na >= 2 && args[1].kind == JSK_FUNC && j->host->bind_event) {
                    j->host->bind_event(j->host->ud, o->dom, args[0].kind == JSK_STR ? args[0].s : "click", args[1].ref);
                    return js_undef();
                }
                if (strcmp(name, "appendChild") == 0 && na >= 1 && args[0].kind == JSK_OBJ &&
                    args[0].ref >= 0 && args[0].ref < JS_MAX_OBJS) {
                    int ch = j->heap[args[0].ref].dom;
                    if (ch >= 0 && j->host->dom_append) j->host->dom_append(j->host->ud, o->dom, ch);
                    return args[0];
                }
                if (strcmp(name, "removeChild") == 0 && na >= 1 && args[0].kind == JSK_OBJ &&
                    args[0].ref >= 0 && args[0].ref < JS_MAX_OBJS) {
                    int ch = j->heap[args[0].ref].dom;
                    if (ch >= 0 && j->host->dom_remove) j->host->dom_remove(j->host->ud, ch);
                    return args[0];
                }
                if (strcmp(name, "remove") == 0) {
                    if (j->host->dom_remove) j->host->dom_remove(j->host->ud, o->dom);
                    return js_undef();
                }
                if (strcmp(name, "setAttribute") == 0 && na >= 2 && j->host->dom_set_prop) {
                    char kv[JS_STR];
                    js_tostr(j, args[1], kv, sizeof(kv));
                    j->host->dom_set_prop(j->host->ud, o->dom, args[0].kind == JSK_STR ? args[0].s : "", kv);
                    return js_undef();
                }
            }
            int pi = js_prop_find(o, name);
            if (pi >= 0 && o->props[pi].v.kind == JSK_FUNC) {
                JsVal out = js_undef();
                js_run_func_idx(j, o->props[pi].v.ref, args, na, &out, &recv);
                return out;
            }
            if (o->cls[0]) {
                int fi = js_find_method(j, o->cls, name, 0);
                if (fi >= 0) {
                    JsVal out = js_undef();
                    js_run_func_idx(j, fi, args, na, &out, &recv);
                    return out;
                }
            }
        }
        return js_undef();
    }
    if (recv.kind == JSK_CLASS) {
        if (recv.ref >= 0 && recv.ref < j->ncls) {
            int fi = js_find_method(j, j->classes[recv.ref].name, name, 1);
            if (fi >= 0) {
                JsVal out = js_undef();
                js_run_func_idx(j, fi, args, na, &out, NULL);
                return out;
            }
        }
        return js_undef();
    }
    if (recv.kind == JSK_JSON) {
        if (strcmp(name, "stringify") == 0) {
            char out[JS_STR * 4]; size_t k = 0; out[0] = 0;
            js_json_stringify(j, na > 0 ? args[0] : js_undef(), out, sizeof(out), &k);
            return js_str(out);
        }
        if (strcmp(name, "parse") == 0) {
            char txt[JS_STR * 4];
            if (na > 0) js_tostr(j, args[0], txt, sizeof(txt)); else txt[0] = 0;
            int p = 0, len = (int)strlen(txt);
            JsVal v = js_undef();
            if (!js_json_parse_val(j, txt, len, &p, &v)) return js_undef();
            return v;
        }
        return js_undef();
    }
    if (recv.kind == JSK_OBJECT) {
        if (na < 1 || (args[0].kind != JSK_OBJ && args[0].kind != JSK_ARR)) return js_undef();
        if (args[0].ref < 0 || args[0].ref >= JS_MAX_OBJS || !j->heap) return js_undef();
        JsObj *o = &j->heap[args[0].ref];
        int is_arr = args[0].kind == JSK_ARR;
        int want_vals = strcmp(name, "values") == 0;
        int r = js_new_obj(j, 1);
        if (r < 0) return js_undef();
        JsObj *ro = &j->heap[r];
        int n = is_arr ? o->nitems : o->nprops;
        for (int i = 0; i < n && ro->nitems < JS_MAX_ITEMS; i++) {
            if (is_arr) {
                if (strcmp(name, "keys") == 0) ro->items[ro->nitems++] = js_str_int(i);
                else ro->items[ro->nitems++] = o->items[i];
            } else {
                if (strcmp(name, "keys") == 0) ro->items[ro->nitems++] = js_str(o->props[i].key);
                else if (want_vals) ro->items[ro->nitems++] = o->props[i].v;
                else {
                    int e = js_new_obj(j, 1);
                    if (e < 0) break;
                    j->heap[e].items[0] = js_str(o->props[i].key);
                    j->heap[e].items[1] = o->props[i].v;
                    j->heap[e].nitems = 2;
                    ro->items[ro->nitems++] = js_objref(e, 1);
                }
            }
        }
        return js_objref(r, 1);
    }
    if (recv.kind == JSK_ARRAYCTOR) {
        if (strcmp(name, "isArray") == 0) return js_bool(na > 0 && args[0].kind == JSK_ARR);
        if (strcmp(name, "from") == 0 && na > 0) {
            int r = js_new_obj(j, 1);
            if (r < 0) return js_undef();
            JsObj *ro = &j->heap[r];
            if (args[0].kind == JSK_ARR && args[0].ref >= 0 && args[0].ref < JS_MAX_OBJS) {
                JsObj *ao = &j->heap[args[0].ref];
                for (int i = 0; i < ao->nitems && ro->nitems < JS_MAX_ITEMS; i++) ro->items[ro->nitems++] = ao->items[i];
            } else if (args[0].kind == JSK_STR) {
                for (const char *q = args[0].s; *q && ro->nitems < JS_MAX_ITEMS; q++) {
                    char b[2] = { *q, 0 };
                    ro->items[ro->nitems++] = js_str(b);
                }
            }
            return js_objref(r, 1);
        }
        return js_undef();
    }
    if (recv.kind == JSK_NUM) {
        if (strcmp(name, "toFixed") == 0) {
            int d = na > 0 ? (int)js_tonum(args[0]) : 0;
            if (d < 0) d = 0;
            if (d > 10) d = 10;
            char b[64];
            snprintf(b, sizeof(b), "%.*f", d, recv.n);
            return js_str(b);
        }
        if (strcmp(name, "toString") == 0) {
            int base = na > 0 ? (int)js_tonum(args[0]) : 10;
            char b[64];
            if (base == 16) snprintf(b, sizeof(b), "%llx", (unsigned long long)(long long)recv.n);
            else if (base == 2) { unsigned long long v = (unsigned long long)(long long)recv.n; char t[64]; int k = 0; if (!v) t[k++] = '0'; while (v && k < 63) { t[k++] = (char)('0' + (v & 1)); v >>= 1; } for (int i = 0; i < k / 2; i++) { char c = t[i]; t[i] = t[k - 1 - i]; t[k - 1 - i] = c; } t[k] = 0; snprintf(b, sizeof(b), "%s", t); }
            else { double d = recv.n; if (d == (long long)d) snprintf(b, sizeof(b), "%lld", (long long)d); else snprintf(b, sizeof(b), "%g", d); }
            return js_str(b);
        }
        return js_undef();
    }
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
        if (strcmp(name, "createElement") == 0 || strcmp(name, "createTextNode") == 0) {
            char tag[24] = "div";
            if (na > 0) js_tostr(j, args[0], tag, sizeof(tag));
            int node = -1;
            if (j->host && j->host->dom_create) node = j->host->dom_create(j->host->ud, tag);
            int r = js_new_obj(j, 0);
            if (r < 0) return js_undef();
            j->heap[r].dom = node;
            return js_objref(r, 0);
        }
        if (strcmp(name, "querySelectorAll") == 0) {
            char sel[JS_STR];
            if (na > 0) js_tostr(j, args[0], sel, sizeof(sel)); else sel[0] = 0;
            int nodes[24]; int nn = 0;
            if (j->host && j->host->dom_query_all) nn = j->host->dom_query_all(j->host->ud, sel, nodes, 24);
            int r = js_new_obj(j, 1);
            if (r < 0) return js_undef();
            for (int i = 0; i < nn && j->heap[r].nitems < JS_MAX_ITEMS; i++) {
                int oi = js_new_obj(j, 0);
                if (oi < 0) break;
                j->heap[oi].dom = nodes[i];
                j->heap[r].items[j->heap[r].nitems++] = js_objref(oi, 0);
            }
            return js_objref(r, 1);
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
        if (strcmp(name, "trunc") == 0) return js_num(a >= 0 ? floor(a) : ceil(a));
        if (strcmp(name, "sign") == 0) return js_num(a > 0 ? 1 : a < 0 ? -1 : 0);
        if (strcmp(name, "log") == 0) return js_num(a > 0 ? log(a) : 0);
        if (strcmp(name, "log2") == 0) return js_num(a > 0 ? log2(a) : 0);
        if (strcmp(name, "log10") == 0) return js_num(a > 0 ? log10(a) : 0);
        if (strcmp(name, "exp") == 0) return js_num(exp(a));
        if (strcmp(name, "tan") == 0) return js_num(tan(a));
        if (strcmp(name, "atan") == 0) return js_num(atan(a));
        if (strcmp(name, "atan2") == 0) return js_num(atan2(a, b));
        if (strcmp(name, "asin") == 0) return js_num(asin(a));
        if (strcmp(name, "acos") == 0) return js_num(acos(a));
        if (strcmp(name, "cbrt") == 0) return js_num(cbrt(a));
        if (strcmp(name, "hypot") == 0) return js_num(sqrt(a * a + b * b));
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
        if (strcmp(name, "includes") == 0) {
            char sub[JS_STR];
            if (na > 0) js_tostr(j, args[0], sub, sizeof(sub)); else sub[0] = 0;
            return js_bool(strstr(s, sub) != NULL);
        }
        if (strcmp(name, "startsWith") == 0) {
            char sub[JS_STR];
            if (na > 0) js_tostr(j, args[0], sub, sizeof(sub)); else sub[0] = 0;
            return js_bool(strncmp(s, sub, strlen(sub)) == 0);
        }
        if (strcmp(name, "endsWith") == 0) {
            char sub[JS_STR];
            if (na > 0) js_tostr(j, args[0], sub, sizeof(sub)); else sub[0] = 0;
            size_t sl = strlen(sub);
            return js_bool(sl <= (size_t)len && strcmp(s + len - sl, sub) == 0);
        }
        if (strcmp(name, "replace") == 0 || strcmp(name, "replaceAll") == 0) {
            char from[JS_STR], to[JS_STR];
            if (na > 0) js_tostr(j, args[0], from, sizeof(from)); else from[0] = 0;
            if (na > 1) js_tostr(j, args[1], to, sizeof(to)); else to[0] = 0;
            size_t fl = strlen(from);
            if (fl == 0) return recv;
            char out[JS_STR * 2]; size_t k = 0; out[0] = 0;
            const char *q = s;
            int all = strcmp(name, "replaceAll") == 0;
            while (*q && k + 2 < sizeof(out)) {
                const char *f2 = strstr(q, from);
                if (!f2) break;
                size_t chunk = (size_t)(f2 - q);
                if (k + chunk >= sizeof(out) - 1) chunk = sizeof(out) - 1 - k;
                memcpy(out + k, q, chunk); k += chunk; out[k] = 0;
                size_t tl = strlen(to);
                if (k + tl >= sizeof(out) - 1) tl = sizeof(out) - 1 - k;
                memcpy(out + k, to, tl); k += tl; out[k] = 0;
                q = f2 + fl;
                if (!all) break;
            }
            size_t rl = strlen(q);
            if (k + rl >= sizeof(out) - 1) rl = sizeof(out) - 1 - k;
            memcpy(out + k, q, rl); k += rl; out[k] = 0;
            return js_str(out);
        }
        if (strcmp(name, "charCodeAt") == 0) {
            int i = na > 0 ? (int)js_tonum(args[0]) : 0;
            return js_num((i >= 0 && i < len) ? (double)(unsigned char)s[i] : 0);
        }
        if (strcmp(name, "repeat") == 0) {
            int cnt = na > 0 ? (int)js_tonum(args[0]) : 0;
            if (cnt < 0) cnt = 0;
            char out[JS_STR]; size_t k = 0; out[0] = 0;
            for (int i = 0; i < cnt; i++) {
                if (k + (size_t)len >= sizeof(out) - 1) break;
                memcpy(out + k, s, (size_t)len); k += (size_t)len; out[k] = 0;
            }
            return js_str(out);
        }
        if (strcmp(name, "padStart") == 0 || strcmp(name, "padEnd") == 0) {
            int target = na > 0 ? (int)js_tonum(args[0]) : len;
            char pad[JS_STR];
            if (na > 1) js_tostr(j, args[1], pad, sizeof(pad)); else pad[0] = ' ';
            if (!pad[0]) pad[0] = ' ';
            if (target <= len) return recv;
            if (target > JS_STR - 1) target = JS_STR - 1;
            int need = target - len;
            char out[JS_STR]; size_t k = 0; out[0] = 0;
            if (strcmp(name, "padStart") == 0) {
                for (int i = 0; i < need; i++) out[k++] = pad[i % (int)strlen(pad)];
                memcpy(out + k, s, (size_t)len); k += (size_t)len; out[k] = 0;
            } else {
                memcpy(out, s, (size_t)len); k = (size_t)len;
                for (int i = 0; i < need; i++) out[k++] = pad[i % (int)strlen(pad)];
                out[k] = 0;
            }
            return js_str(out);
        }
        if (strcmp(name, "trimStart") == 0 || strcmp(name, "trimEnd") == 0) {
            char out[JS_STR];
            snprintf(out, sizeof(out), "%s", s);
            if (strcmp(name, "trimStart") == 0) {
                char *q = out; while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
                return js_str(q);
            }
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
        if (strcmp(name, "includes") == 0) {
            if (na <= 0) return js_bool(0);
            for (int i = 0; i < o->nitems; i++) {
                if (o->items[i].kind == args[0].kind && (args[0].kind == JSK_STR ? strcmp(o->items[i].s, args[0].s) == 0
                    : o->items[i].n == args[0].n)) return js_bool(1);
            }
            return js_bool(0);
        }
        if (strcmp(name, "forEach") == 0 || strcmp(name, "map") == 0 || strcmp(name, "filter") == 0 ||
            strcmp(name, "find") == 0 || strcmp(name, "findIndex") == 0 || strcmp(name, "some") == 0 ||
            strcmp(name, "every") == 0) {
            if (na < 1 || args[0].kind != JSK_FUNC) return js_undef();
            int is_map = strcmp(name, "map") == 0, is_filter = strcmp(name, "filter") == 0;
            int nr = -1;
            if (is_map || is_filter) { nr = js_new_obj(j, 1); if (nr < 0) return js_undef(); }
            int nitems = o->nitems;
            JsVal res = js_undef();
            int found = 0;
            for (int i = 0; i < nitems; i++) {
                JsVal cargs[3];
                cargs[0] = o->items[i]; cargs[1] = js_num(i); cargs[2] = recv;
                JsVal r = js_undef();
                js_run_func_idx(j, args[0].ref, cargs, 3, &r, NULL);
                if (j->throwing) return js_undef();
                if (is_map) { if (j->heap[nr].nitems < JS_MAX_ITEMS) j->heap[nr].items[j->heap[nr].nitems++] = r; }
                else if (is_filter) {
                    if (js_truth(r) && j->heap[nr].nitems < JS_MAX_ITEMS) j->heap[nr].items[j->heap[nr].nitems++] = o->items[i];
                } else if (strcmp(name, "forEach") == 0) { }
                else if (strcmp(name, "find") == 0) { if (js_truth(r)) { res = o->items[i]; found = 1; break; } }
                else if (strcmp(name, "findIndex") == 0) { if (js_truth(r)) { res = js_num(i); found = 1; break; } }
                else if (strcmp(name, "some") == 0) { if (js_truth(r)) { res = js_bool(1); found = 1; break; } }
                else if (strcmp(name, "every") == 0) { if (!js_truth(r)) { res = js_bool(0); found = 1; break; } }
            }
            if (is_map || is_filter) return js_objref(nr, 1);
            if (strcmp(name, "forEach") == 0) return js_undef();
            if (strcmp(name, "some") == 0) return found ? res : js_bool(0);
            if (strcmp(name, "every") == 0) return found ? res : js_bool(1);
            if (strcmp(name, "findIndex") == 0) return found ? res : js_num(-1);
            return found ? res : js_undef();
        }
        if (strcmp(name, "reduce") == 0) {
            if (na < 1 || args[0].kind != JSK_FUNC) return js_undef();
            int i = 0;
            JsVal acc;
            if (na > 1) acc = args[1];
            else { if (o->nitems == 0) return js_undef(); acc = o->items[0]; i = 1; }
            for (; i < o->nitems; i++) {
                JsVal cargs[3];
                cargs[0] = acc; cargs[1] = o->items[i]; cargs[2] = js_num(i);
                JsVal r = js_undef();
                js_run_func_idx(j, args[0].ref, cargs, 3, &r, NULL);
                if (j->throwing) return js_undef();
                acc = r;
            }
            return acc;
        }
        if (strcmp(name, "sort") == 0) {
            int cmpfi = (na > 0 && args[0].kind == JSK_FUNC) ? args[0].ref : -1;
            for (int i = 1; i < o->nitems; i++) {
                JsVal key = o->items[i];
                int k = i - 1;
                while (k >= 0 && js_sort_cmp(j, o->items[k], key, cmpfi) > 0) {
                    if (j->throwing) return recv;
                    o->items[k + 1] = o->items[k];
                    k--;
                }
                o->items[k + 1] = key;
            }
            return recv;
        }
        if (strcmp(name, "concat") == 0) {
            int r = js_new_obj(j, 1);
            if (r < 0) return js_undef();
            JsObj *ro = &j->heap[r];
            for (int i = 0; i < o->nitems && ro->nitems < JS_MAX_ITEMS; i++) ro->items[ro->nitems++] = o->items[i];
            for (int a = 0; a < na && ro->nitems < JS_MAX_ITEMS; a++) {
                if (args[a].kind == JSK_ARR && args[a].ref >= 0 && args[a].ref < JS_MAX_OBJS) {
                    JsObj *ao = &j->heap[args[a].ref];
                    for (int i = 0; i < ao->nitems && ro->nitems < JS_MAX_ITEMS; i++) ro->items[ro->nitems++] = ao->items[i];
                } else ro->items[ro->nitems++] = args[a];
            }
            return js_objref(r, 1);
        }
        if (strcmp(name, "splice") == 0) {
            int start = na > 0 ? (int)js_tonum(args[0]) : 0;
            if (start < 0) start = o->nitems + start;
            if (start < 0) start = 0;
            if (start > o->nitems) start = o->nitems;
            int del = na > 1 ? (int)js_tonum(args[1]) : (o->nitems - start);
            if (del < 0) del = 0;
            if (start + del > o->nitems) del = o->nitems - start;
            int r = js_new_obj(j, 1);
            if (r < 0) return js_undef();
            JsObj *ro = &j->heap[r];
            for (int i = 0; i < del && ro->nitems < JS_MAX_ITEMS; i++) ro->items[ro->nitems++] = o->items[start + i];
            /* remove [start, start+del) */
            for (int i = start + del; i < o->nitems; i++) o->items[i - del] = o->items[i];
            o->nitems -= del;
            int ins = na > 2 ? na - 2 : 0;
            if (ins > 0) {
                int room = JS_MAX_ITEMS - o->nitems;
                if (ins > room) ins = room;
                for (int i = o->nitems - 1; i >= start; i--) o->items[i + ins] = o->items[i];
                for (int i = 0; i < ins; i++) o->items[start + i] = args[2 + i];
                o->nitems += ins;
            }
            return js_objref(r, 1);
        }
        if (strcmp(name, "fill") == 0) {
            int a = na > 1 ? (int)js_tonum(args[1]) : 0;
            int b = na > 2 ? (int)js_tonum(args[2]) : o->nitems;
            if (a < 0) a = 0;
            if (b > o->nitems) b = o->nitems;
            for (int i = a; i < b; i++) o->items[i] = na > 0 ? args[0] : js_undef();
            return recv;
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
    if (strcmp(name, "Error") == 0) {
        int r = js_new_obj(j, 0);
        if (r < 0) return js_undef();
        char mb[JS_STR];
        if (nargs > 0) js_tostr(j, args[0], mb, sizeof(mb)); else mb[0] = 0;
        snprintf(j->heap[r].cls, sizeof(j->heap[r].cls), "Error");
        JsVal eo = js_objref(r, 0);
        js_setprop(j, eo, "message", js_str(mb));
        return eo;
    }
    if (strcmp(name, "setTimeout") == 0 || strcmp(name, "setInterval") == 0) {
        if (nargs >= 1 && args[0].kind == JSK_FUNC && j->host && j->host->set_timer) {
            int ms = nargs > 1 ? (int)js_tonum(args[1]) : 0;
            if (ms < 0) ms = 0;
            return js_num(j->host->set_timer(j->host->ud, args[0].ref, ms, strcmp(name, "setInterval") == 0));
        }
        return js_num(0);
    }
    if (strcmp(name, "clearTimeout") == 0 || strcmp(name, "clearInterval") == 0) {
        if (nargs >= 1 && j->host && j->host->clear_timer) j->host->clear_timer(j->host->ud, (int)js_tonum(args[0]));
        return js_undef();
    }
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
            /* arrow function: () => ... or (a, b) => ... */
            int q = j->p + 1;
            if (q < j->nt && js_peek_at(j, q, ")") && q + 1 < j->nt &&
                j->tok[q + 1].type == 3 && strcmp(j->tok[q + 1].s, "=>") == 0) {
                j->p = q + 2;
                v = js_parse_arrow(j, NULL, 0);
                goto postfix;
            }
            {
                char pm[8][24]; int np = 0; int ok = 1; int r2 = j->p + 1;
                while (r2 < j->nt) {
                    if (j->tok[r2].type == 2 && np < 8) { snprintf(pm[np++], 24, "%s", j->tok[r2].s); r2++; }
                    else { ok = 0; break; }
                    if (r2 < j->nt && j->tok[r2].type == 3 && strcmp(j->tok[r2].s, ",") == 0) { r2++; continue; }
                    break;
                }
                if (ok && np > 0 && r2 + 1 < j->nt && j->tok[r2].type == 3 && strcmp(j->tok[r2].s, ")") == 0 &&
                    j->tok[r2 + 1].type == 3 && strcmp(j->tok[r2 + 1].s, "=>") == 0) {
                    j->p = r2 + 2;
                    v = js_parse_arrow(j, pm, np);
                    goto postfix;
                }
            }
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
                if (!js_eat(j, ":")) {
                    /* shorthand property {a, b} */
                    if (js_peek(j, ",") || js_peek(j, "}")) {
                        JsVar *sv = js_findvar(j, key);
                        JsVal val = sv ? sv->v : js_undef();
                        if (o->nprops < JS_MAX_PROPS) {
                            snprintf(o->props[o->nprops].key, sizeof(o->props[o->nprops].key), "%s", key);
                            o->props[o->nprops].v = val;
                            o->nprops++;
                        }
                        js_eat(j, ",");
                    }
                    continue;
                }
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
        /* single-param arrow function: x => expr */
        if (j->p + 1 < j->nt && j->tok[j->p + 1].type == 3 && strcmp(j->tok[j->p + 1].s, "=>") == 0) {
            char pm[8][24];
            snprintf(pm[0], 24, "%s", name);
            j->p += 2;
            v = js_parse_arrow(j, pm, 1);
            goto postfix;
        }
        if (strcmp(name, "function") == 0 && j->p + 1 < j->nt && j->tok[j->p + 1].type == 3 &&
            strcmp(j->tok[j->p + 1].s, "(") == 0) {
            v = js_parse_func_expr(j);
            goto postfix;
        }
        if (strcmp(name, "super") == 0) {
            j->p++;
            if (js_peek(j, ".") && j->p + 2 < j->nt && j->tok[j->p + 1].type == 2) {
                char mname[24];
                snprintf(mname, sizeof(mname), "%s", j->tok[j->p + 1].s);
                j->p += 2;
                JsVal args[8]; int na = 0;
                if (js_peek(j, "(")) na = js_parse_args(j, args, 8);
                JsVal out = js_undef();
                JsClass *cc = js_class_find(j, j->cur_class);
                if (cc && cc->parent[0]) {
                    int fi = js_find_method(j, cc->parent, mname, 0);
                    if (fi >= 0) {
                        JsVar *tv = js_findvar(j, "this");
                        JsVal thisv = tv ? tv->v : js_undef();
                        js_run_func_idx(j, fi, args, na, &out, &thisv);
                    }
                }
                return out;
            }
            return js_undef();
        }
        if (strcmp(name, "true") == 0) { j->p++; return js_bool(1); }
        if (strcmp(name, "false") == 0) { j->p++; return js_bool(0); }
        if (strcmp(name, "null") == 0 || strcmp(name, "undefined") == 0) { j->p++; return js_undef(); }
        if (strcmp(name, "document") == 0) { j->p++; v = js_mk(JSK_DOC); goto postfix; }
        if (strcmp(name, "console") == 0) { j->p++; v = js_mk(JSK_CONSOLE); goto postfix; }
        if (strcmp(name, "Math") == 0) { j->p++; v = js_mk(JSK_MATH); goto postfix; }
        if (strcmp(name, "JSON") == 0) { j->p++; v = js_mk(JSK_JSON); goto postfix; }
        if (strcmp(name, "Object") == 0) { j->p++; v = js_mk(JSK_OBJECT); goto postfix; }
        if (strcmp(name, "Array") == 0) { j->p++; v = js_mk(JSK_ARRAYCTOR); goto postfix; }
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
            JsVal args[8]; int na = 0;
            if (js_peek(j, "(")) na = js_parse_args(j, args, 8);
            int r = js_new_obj(j, 0);
            if (r < 0) return js_undef();
            JsVal obj = js_objref(r, 0);
            JsVal out = obj;
            if (strcmp(cname, "Error") == 0) {
                char mb[JS_STR];
                if (na > 0) js_tostr(j, args[0], mb, sizeof(mb)); else mb[0] = 0;
                snprintf(j->heap[r].cls, sizeof(j->heap[r].cls), "Error");
                js_setprop(j, obj, "message", js_str(mb));
                v = obj;
            } else if (js_class_find(j, cname)) {
                snprintf(j->heap[r].cls, sizeof(j->heap[r].cls), "%s", cname);
                int ci = js_find_ctor(j, cname);
                if (ci >= 0) js_run_func_idx(j, ci, args, na, &out, &obj);
                if (out.kind == JSK_OBJ) v = out; else v = obj;
            } else {
                if (cname[0] && js_findfunc(j, cname)) js_run_func2(j, cname, args, na, &out, &obj);
                if (out.kind == JSK_OBJ) v = out; else v = obj;
            }
        } else if (j->p + 1 < j->nt && j->tok[j->p + 1].type == 3 && strcmp(j->tok[j->p + 1].s, "(") == 0) {
            j->p++;
            JsVal args[8]; int na = js_parse_args(j, args, 8);
            JsVar *fv = js_findvar(j, name);
            if (strcmp(name, "document") == 0) { v = js_undef(); }
            else if (fv && fv->v.kind == JSK_FUNC) {
                JsVal out = js_undef();
                js_run_func_idx(j, fv->v.ref, args, na, &out, NULL);
                v = out;
            } else if (js_findfunc(j, name)) {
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
                if (v.kind == JSK_UNDEF && base.kind == JSK_OBJ && base.ref >= 0 && base.ref < JS_MAX_OBJS && j->heap) {
                    JsObj *bo = &j->heap[base.ref];
                    if (bo->cls[0]) { int fi = js_find_method(j, bo->cls, prop, 0); if (fi >= 0) v = js_funcval(fi); }
                }
                if (v.kind == JSK_UNDEF && base.kind == JSK_CLASS && base.ref >= 0 && base.ref < j->ncls) {
                    int fi = js_find_method(j, j->classes[base.ref].name, prop, 1);
                    if (fi >= 0) v = js_funcval(fi);
                }
                j->lv_kind = 2;
                j->lv_base = base;
                snprintf(j->lv_key, sizeof(j->lv_key), "%s", prop);
                have_lv = 1;
            }
        } else if (j->p < j->nt && j->tok[j->p].type == 3 && strcmp(j->tok[j->p].s, "(") == 0 && v.kind == JSK_FUNC) {
            JsVal args[8]; int na = js_parse_args(j, args, 8);
            JsVal out = js_undef();
            js_run_func_idx(j, v.ref, args, na, &out, NULL);
            v = out;
            j->lv_kind = 0;
            have_lv = 0;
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
static void js_parse_params(Js *j, JsFunc *f) {
    f->np = 0;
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
}
static void js_parse_func(Js *j) {
    if (j->nf >= JS_MAX_FUNCS) { js_skip_block(j); return; }
    int idx = j->nf;
    JsFunc *f = &j->funcs[idx];
    memset(f, 0, sizeof(*f));
    j->p++; /* function */
    if (!js_peek_type(j, 2)) return;
    snprintf(f->name, sizeof(f->name), "%s", j->tok[j->p].s);
    j->p++;
    js_parse_params(j, f);
    if (js_eat(j, "{")) {
        f->body = j->p;
        f->end = js_match_brace(j, j->p - 1);
        j->p = f->end + 1;
        j->nf++;
        /* a function declaration is also a first-class function value */
        js_setvar(j, f->name, js_funcval(idx));
    }
}
/* anonymous function expression: function (params) { body } -> JSK_FUNC */
static JsVal js_parse_func_expr(Js *j) {
    if (j->nf >= JS_MAX_FUNCS) { js_skip_block(j); return js_undef(); }
    int idx = j->nf;
    JsFunc *f = &j->funcs[idx];
    memset(f, 0, sizeof(*f));
    j->p++; /* function */
    if (js_peek_type(j, 2)) { snprintf(f->name, sizeof(f->name), "%s", j->tok[j->p].s); j->p++; }
    js_parse_params(j, f);
    if (!js_eat(j, "{")) return js_undef();
    f->body = j->p;
    f->end = js_match_brace(j, j->p - 1);
    j->p = f->end + 1;
    j->nf++;
    return js_funcval(idx);
}
/* index just past an expression (used to bound arrow expression bodies) */
static int js_skip_expr_end(Js *j, int start) {
    int depth = 0;
    int i = start;
    for (; i < j->nt; i++) {
        if (j->tok[i].type != 3) continue;
        const char *x = j->tok[i].s;
        if (strcmp(x, "(") == 0 || strcmp(x, "[") == 0 || strcmp(x, "{") == 0) depth++;
        else if (strcmp(x, ")") == 0 || strcmp(x, "]") == 0 || strcmp(x, "}") == 0) { if (depth == 0) break; depth--; }
        else if (depth == 0 && (strcmp(x, ";") == 0 || strcmp(x, ",") == 0)) break;
    }
    return i;
}
/* p points just past '=>' */
static JsVal js_parse_arrow(Js *j, char params[][24], int np) {
    if (j->nf >= JS_MAX_FUNCS) return js_undef();
    int idx = j->nf;
    JsFunc *f = &j->funcs[idx];
    memset(f, 0, sizeof(*f));
    f->np = np > JS_MAX_PARAMS ? JS_MAX_PARAMS : np;
    for (int i = 0; i < f->np; i++) snprintf(f->params[i], 24, "%s", params[i]);
    if (js_eat(j, "{")) {
        f->body = j->p;
        f->end = js_match_brace(j, j->p - 1);
        j->p = f->end + 1;
    } else {
        f->arrow = 1;
        f->body = j->p;
        int e = js_skip_expr_end(j, j->p);
        f->end = e;
        j->p = e;
    }
    j->nf++;
    return js_funcval(idx);
}
/* class Name [extends Parent] { constructor(...) {...} method(...) {...} static f() {...} } */
static void js_parse_class(Js *j) {
    j->p++; /* class */
    if (!js_peek_type(j, 2)) return;
    char cname[24], parent[24] = "";
    snprintf(cname, sizeof(cname), "%s", j->tok[j->p].s);
    j->p++;
    if (js_peek(j, "extends")) {
        j->p++;
        if (js_peek_type(j, 2)) { snprintf(parent, sizeof(parent), "%s", j->tok[j->p].s); j->p++; }
    }
    if (!js_eat(j, "{")) return;
    int ci = -1;
    for (int i = 0; i < j->ncls; i++) if (strcmp(j->classes[i].name, cname) == 0) { ci = i; break; }
    if (ci < 0) {
        if (j->ncls >= JS_MAX_CLASSES) {
            int depth = 1;
            while (j->p < j->nt && depth) {
                if (js_peek(j, "{")) depth++;
                else if (js_peek(j, "}")) depth--;
                j->p++;
            }
            return;
        }
        ci = j->ncls++;
        memset(&j->classes[ci], 0, sizeof(JsClass));
        snprintf(j->classes[ci].name, sizeof(j->classes[ci].name), "%s", cname);
    }
    JsClass *c = &j->classes[ci];
    snprintf(c->parent, sizeof(c->parent), "%s", parent);
    c->has_ctor = 0;
    JsVal cv = js_mk(JSK_CLASS);
    cv.ref = ci;
    js_setvar(j, cname, cv);
    while (j->p < j->nt && !js_peek(j, "}")) {
        if (js_peek(j, ";")) { j->p++; continue; }
        int is_static = 0;
        if (js_peek(j, "static")) { is_static = 1; j->p++; }
        if (!js_peek_type(j, 2)) { j->p++; continue; }
        char mname[24];
        snprintf(mname, sizeof(mname), "%s", j->tok[j->p].s);
        j->p++;
        if (!js_peek(j, "(")) { while (j->p < j->nt && !js_peek(j, ";") && !js_peek(j, "}")) j->p++; continue; }
        if (j->nf >= JS_MAX_FUNCS) break;
        int idx = j->nf;
        JsFunc *f = &j->funcs[idx];
        memset(f, 0, sizeof(*f));
        snprintf(f->name, sizeof(f->name), "%s.%s", cname, mname);
        snprintf(f->owner, sizeof(f->owner), "%s", cname);
        f->is_static = is_static;
        js_parse_params(j, f);
        if (js_eat(j, "{")) {
            f->body = j->p;
            f->end = js_match_brace(j, j->p - 1);
            j->p = f->end + 1;
            j->nf++;
            if (!is_static && strcmp(mname, "constructor") == 0) c->has_ctor = 1;
        }
    }
    js_eat(j, "}");
}
static void js_run_func_idx(Js *j, int fi, JsVal *args, int nargs, JsVal *out, const JsVal *thisv) {
    if (fi < 0 || fi >= j->nf || j->call_depth > 40) { *out = js_mk(JSK_UNDEF); return; }
    JsFunc *f = &j->funcs[fi];
    JsVar savedvars[JS_MAX_VARS]; int savednv = j->nv;
    memcpy(savedvars, j->vars, sizeof(JsVar) * (size_t)(savednv > 0 ? savednv : 1));
    for (int i = 0; i < f->np; i++) js_setvar(j, f->params[i], i < nargs ? args[i] : js_mk(JSK_UNDEF));
    if (thisv) js_setvar(j, "this", *thisv);
    int savep = j->p, saveret = j->ret, savebrk = j->brk, savecont = j->cont;
    JsVal savedrv = j->rv;
    char save_cc[24];
    snprintf(save_cc, sizeof(save_cc), "%s", j->cur_class);
    if (f->owner[0]) snprintf(j->cur_class, sizeof(j->cur_class), "%s", f->owner);
    else j->cur_class[0] = 0;
    j->p = f->body; j->ret = 0; j->brk = 0; j->cont = 0;
    j->call_depth++;
    if (f->arrow) {
        j->p = f->body;
        JsVal ev = js_expr(j);
        *out = j->throwing ? js_mk(JSK_UNDEF) : ev;
    } else {
        while (j->p < f->end && !j->ret && !j->throwing && j->steps < 400000) {
            j->steps++;
            js_exec_stmt(j);
        }
        *out = j->ret ? j->rv : js_mk(JSK_UNDEF);
    }
    j->call_depth--;
    j->p = savep; j->ret = saveret; j->rv = savedrv; j->brk = savebrk; j->cont = savecont;
    snprintf(j->cur_class, sizeof(j->cur_class), "%s", save_cc);
    j->nv = savednv;
    memcpy(j->vars, savedvars, sizeof(JsVar) * (size_t)(savednv > 0 ? savednv : 1));
}
static void js_run_func2(Js *j, const char *name, JsVal *args, int nargs, JsVal *out, const JsVal *thisv) {
    JsFunc *f = js_findfunc(j, name);
    if (!f) { *out = js_mk(JSK_UNDEF); return; }
    js_run_func_idx(j, (int)(f - j->funcs), args, nargs, out, thisv);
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

static void js_run_range(Js *j, int start, int end) {
    if (start >= j->nt) return;
    j->p = start;
    if (js_peek_at(j, start, "{")) {
        j->p++;
        while (j->p < end && !js_peek(j, "}") && !j->ret && !j->brk && !j->cont && !j->throwing) js_exec_stmt(j);
    } else if (j->p < end) {
        js_exec_stmt(j);
    }
}
static void js_exec_stmt(Js *j) {
    if (j->p >= j->nt) return;
    if (j->steps++ > 300000) return;
    if (j->throwing) return;
    if (js_peek(j, ";")) { j->p++; return; }
    if (js_peek(j, "{")) {
        j->p++;
        while (j->p < j->nt && !js_peek(j, "}") && !j->ret && !j->brk && !j->cont && !j->throwing) js_exec_stmt(j);
        js_eat(j, "}");
        return;
    }
    if (js_peek(j, "function")) { js_parse_func(j); return; }
    if (js_peek(j, "class")) { js_parse_class(j); return; }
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
            while (j->p < runEnd && !j->ret && !j->brk && !j->cont && !j->throwing) js_exec_stmt(j);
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
                while (j->p < bodyend && !j->ret && !j->brk && !j->cont && !j->throwing) js_exec_stmt(j);
            } else js_exec_stmt(j);
            if (j->brk) { j->brk = 0; break; }
            if (j->ret || j->throwing) break;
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
        if (fi + 1 < j->nt && j->tok[fi].type == 2 && (js_peek_at(j, fi + 1, "in") || js_peek_at(j, fi + 1, "of"))) {
            int is_of = js_peek_at(j, fi + 1, "of");
            char varname[64];
            snprintf(varname, sizeof(varname), "%s", j->tok[fi].s);
            j->p = fi + 2;
            JsVal coll = js_expr(j);
            js_eat(j, ")");
            int bodystart = j->p;
            int bodyend;
            if (js_peek(j, "{")) bodyend = js_match_brace(j, bodystart);
            else bodyend = js_stmt_end(j, bodystart) - 1;
            /* value snapshot: for..of iterates values/chars, for..in iterates keys */
            JsVal vals[48]; int nk = 0;
            if (coll.kind == JSK_ARR || coll.kind == JSK_OBJ) {
                if (coll.ref >= 0 && coll.ref < JS_MAX_OBJS && j->heap) {
                    JsObj *o = &j->heap[coll.ref];
                    if (coll.kind == JSK_ARR) {
                        for (int i = 0; i < o->nitems && nk < 48; i++)
                            vals[nk++] = is_of ? o->items[i] : js_str_int(i);
                    } else {
                        for (int i = 0; i < o->nprops && nk < 48; i++)
                            vals[nk++] = is_of ? o->props[i].v : js_str(o->props[i].key);
                    }
                }
            } else if (coll.kind == JSK_STR) {
                size_t l = strlen(coll.s);
                for (size_t i = 0; i < l && nk < 48; i++) {
                    if (is_of) { char cb[2] = { coll.s[i], 0 }; vals[nk++] = js_str(cb); }
                    else vals[nk++] = js_str_int((int)i);
                }
            }
            (void)fin;
            for (int k = 0; k < nk; k++) {
                js_setvar(j, varname, vals[k]);
                j->p = bodystart;
                if (j->tok[bodystart].type == 3 && strcmp(j->tok[bodystart].s, "{") == 0) {
                    j->p++;
                    while (j->p < bodyend && !j->ret && !j->brk && !j->cont && !j->throwing) js_exec_stmt(j);
                } else js_exec_stmt(j);
                if (j->brk) { j->brk = 0; break; }
                if (j->ret || j->throwing) break;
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
                while (j->p < bodyend && !j->ret && !j->brk && !j->cont && !j->throwing) js_exec_stmt(j);
            } else js_exec_stmt(j);
            if (j->brk) { j->brk = 0; break; }
            if (j->ret || j->throwing) break;
            j->cont = 0;
            j->p = step;
            if (j->p < rp) js_exec_stmt(j);
            if (++guard > 100000 || j->steps > 300000) break;
        }
        j->p = bodyend + 1;
        return;
    }
    if (js_peek(j, "super") && js_peek_at(j, j->p + 1, "(")) {
        /* super(args) inside a subclass constructor */
        j->p++;
        JsVal args[8]; int na = js_parse_args(j, args, 8);
        JsClass *cc = js_class_find(j, j->cur_class);
        if (cc && cc->parent[0]) {
            int ci = js_find_ctor(j, cc->parent);
            if (ci >= 0) {
                JsVar *tv = js_findvar(j, "this");
                JsVal thisv = tv ? tv->v : js_undef();
                JsVal out = thisv;
                js_run_func_idx(j, ci, args, na, &out, &thisv);
            }
        }
        js_eat(j, ";");
        return;
    }
    if (js_peek(j, "throw")) {
        j->p++;
        j->throwv = js_expr(j);
        j->throwing = 1;
        js_eat(j, ";");
        return;
    }
    if (js_peek(j, "try")) {
        j->p++;
        int tryStart = j->p;
        int tryEnd = js_stmt_end(j, tryStart);
        int catchStart = -1, catchEnd = -1, finallyStart = -1, finallyEnd = -1;
        char catchVar[24] = "e";
        int after = tryEnd;
        if (after < j->nt && js_peek_at(j, after, "catch")) {
            int p2 = after + 1;
            if (p2 < j->nt && js_peek_at(j, p2, "(")) {
                p2++;
                if (p2 < j->nt && j->tok[p2].type == 2) { snprintf(catchVar, sizeof(catchVar), "%s", j->tok[p2].s); p2++; }
                if (p2 < j->nt && js_peek_at(j, p2, ")")) p2++;
            }
            catchStart = p2;
            catchEnd = js_stmt_end(j, catchStart);
            after = catchEnd;
        }
        if (after < j->nt && js_peek_at(j, after, "finally")) {
            finallyStart = after + 1;
            finallyEnd = js_stmt_end(j, finallyStart);
            after = finallyEnd;
        }
        js_run_range(j, tryStart, tryEnd);
        if (j->throwing && catchStart >= 0) {
            j->throwing = 0;
            js_setvar(j, catchVar, j->throwv);
            js_run_range(j, catchStart, catchEnd);
        }
        if (finallyStart >= 0) {
            int save_throwing = j->throwing;
            JsVal save_tv = j->throwv;
            JsVal save_rv = j->rv;
            int save_ret = j->ret;
            j->throwing = 0; j->ret = 0; j->brk = 0; j->cont = 0;
            js_run_range(j, finallyStart, finallyEnd);
            if (!j->throwing && !j->ret && !j->brk && !j->cont) {
                j->throwing = save_throwing;
                if (save_throwing) j->throwv = save_tv;
            }
            j->ret = save_ret; j->rv = save_rv;
        }
        j->p = after;
        return;
    }
    if (js_peek(j, "switch")) {
        j->p++;
        js_eat(j, "(");
        JsVal v = js_expr(j);
        js_eat(j, ")");
        if (!js_peek(j, "{")) return;
        int open = j->p, close = js_match_brace(j, open);
        int lpos[32], lbody[32], ncl = 0;
        int depth = 0;
        for (int i = open + 1; i < close; i++) {
            if (j->tok[i].type == 3) {
                const char *x = j->tok[i].s;
                if (strcmp(x, "{") == 0 || strcmp(x, "(") == 0 || strcmp(x, "[") == 0) depth++;
                else if (strcmp(x, "}") == 0 || strcmp(x, ")") == 0 || strcmp(x, "]") == 0) depth--;
                continue;
            }
            if (j->tok[i].type != 2 || depth != 0) continue;
            if (strcmp(j->tok[i].s, "case") == 0 || strcmp(j->tok[i].s, "default") == 0) {
                if (ncl < 32) { lpos[ncl] = i; lbody[ncl] = -1; ncl++; }
            }
        }
        for (int c = 0; c < ncl; c++) {
            int d2 = 0, i = lpos[c] + 1;
            for (; i < close; i++) {
                if (j->tok[i].type == 3) {
                    const char *x = j->tok[i].s;
                    if (strcmp(x, "(") == 0 || strcmp(x, "[") == 0 || strcmp(x, "{") == 0) d2++;
                    else if (strcmp(x, ")") == 0 || strcmp(x, "]") == 0 || strcmp(x, "}") == 0) d2--;
                    else if (d2 == 0 && strcmp(x, ":") == 0) { lbody[c] = i + 1; break; }
                }
            }
            if (lbody[c] < 0) lbody[c] = close;
        }
        int startIdx = -1, defIdx = -1;
        for (int c = 0; c < ncl; c++) {
            if (strcmp(j->tok[lpos[c]].s, "default") == 0) { defIdx = c; continue; }
            if (startIdx >= 0) continue;
            int savep = j->p;
            j->p = lpos[c] + 1;
            JsVal cv = js_expr(j);
            j->p = savep;
            int eq;
            if (v.kind == JSK_STR && cv.kind == JSK_STR) eq = strcmp(v.s, cv.s) == 0;
            else eq = js_tonum(v) == js_tonum(cv);
            if (eq) startIdx = c;
        }
        if (startIdx < 0) startIdx = defIdx;
        if (startIdx >= 0) {
            for (int c = startIdx; c < ncl; c++) {
                int e = (c + 1 < ncl) ? lpos[c + 1] : close;
                j->p = lbody[c];
                while (j->p < e && !j->ret && !j->brk && !j->cont && !j->throwing) js_exec_stmt(j);
                if (j->brk) { j->brk = 0; break; }
                if (j->ret || j->throwing) break;
            }
        }
        j->p = close + 1;
        return;
    }
    if (js_peek(j, "do")) {
        j->p++;
        int bodystart = j->p;
        int bodyEnd;
        if (js_peek(j, "{")) bodyEnd = js_match_brace(j, bodystart);
        else bodyEnd = js_stmt_end(j, bodystart) - 1;
        int whilePos = bodyEnd + 1;
        if (whilePos < j->nt && js_peek_at(j, whilePos, "while")) {
            int condOpen = whilePos + 1;
            int d2 = 0, i = condOpen;
            for (; i < j->nt; i++) {
                if (js_peek_at(j, i, "(")) d2++;
                else if (js_peek_at(j, i, ")")) { d2--; if (d2 == 0) break; }
            }
            int condPos = condOpen + 1;
            int afterWhile = i + 1;
            if (afterWhile < j->nt && js_peek_at(j, afterWhile, ";")) afterWhile++;
            int guard = 0;
            for (;;) {
                j->p = bodystart;
                if (js_peek(j, "{")) {
                    j->p++;
                    while (j->p < bodyEnd && !j->ret && !j->brk && !j->cont && !j->throwing) js_exec_stmt(j);
                } else js_exec_stmt(j);
                if (j->brk) { j->brk = 0; break; }
                if (j->ret || j->throwing) break;
                j->cont = 0;
                j->p = condPos;
                JsVal c = js_expr(j);
                if (!js_truth(c)) break;
                if (++guard > 100000 || j->steps > 300000) break;
            }
            j->p = afterWhile;
            return;
        }
        j->p = bodyEnd + 1;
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

/* ---- template literal expansion (`...${expr}...` -> ("..."+(expr)+"...")) ---- */
static void js_expand_tpl_rec(const char *src, size_t len, char *out, size_t osz, size_t *k) {
    size_t i = 0;
    while (i < len && *k + 8 < osz) {
        char c = src[i];
        if (c == '"' || c == '\'') {
            size_t st = i; char q = c; i++;
            while (i < len && src[i] != q) { if (src[i] == '\\' && i + 1 < len) i++; i++; }
            if (i < len) i++;
            for (size_t j = st; j < i && *k + 1 < osz; j++) { char e[2] = { src[j], 0 }; js_jstr_add(out, osz, k, e); }
            continue;
        }
        if (c == '/' && i + 1 < len && src[i + 1] == '/') {
            while (i < len && src[i] != '\n') { char e[2] = { src[i], 0 }; js_jstr_add(out, osz, k, e); i++; }
            continue;
        }
        if (c == '/' && i + 1 < len && src[i + 1] == '*') {
            while (i < len && !(src[i] == '*' && i + 1 < len && src[i + 1] == '/')) { char e[2] = { src[i], 0 }; js_jstr_add(out, osz, k, e); i++; }
            if (i < len) { js_jstr_add(out, osz, k, "*/"); i += 2; }
            continue;
        }
        if (c == '`') {
            i++;
            js_jstr_add(out, osz, k, "(");
            int npieces = 0;
            size_t seg = i;
            for (;;) {
                while (i < len && src[i] != '`' && !(src[i] == '$' && i + 1 < len && src[i + 1] == '{')) {
                    if (src[i] == '\\' && i + 1 < len) i++;
                    i++;
                }
                if (i > seg || npieces == 0) {
                    if (npieces) js_jstr_add(out, osz, k, "+");
                    js_jstr_add(out, osz, k, "\"");
                    for (size_t j = seg; j < i && *k + 3 < osz; j++) {
                        char ch = src[j];
                        if (ch == '"' || ch == '\\') { char e[3] = { '\\', ch, 0 }; js_jstr_add(out, osz, k, e); }
                        else if (ch == '\n') js_jstr_add(out, osz, k, "\\n");
                        else if (ch == '\t') js_jstr_add(out, osz, k, "\\t");
                        else if (ch == '\r') js_jstr_add(out, osz, k, "\\r");
                        else { char e[2] = { ch, 0 }; js_jstr_add(out, osz, k, e); }
                    }
                    js_jstr_add(out, osz, k, "\"");
                    npieces++;
                }
                if (i < len && src[i] == '`') { i++; break; }
                if (i >= len) break;
                size_t j = i + 2; int depth = 1;
                while (j < len && depth > 0) {
                    if (src[j] == '"' || src[j] == '\'') {
                        char q = src[j++];
                        while (j < len && src[j] != q) { if (src[j] == '\\' && j + 1 < len) j++; j++; }
                        if (j < len) j++;
                        continue;
                    }
                    if (src[j] == '{') depth++;
                    else if (src[j] == '}') { depth--; if (depth == 0) break; }
                    j++;
                }
                js_jstr_add(out, osz, k, "+(");
                js_expand_tpl_rec(src + i + 2, j - (i + 2), out, osz, k);
                js_jstr_add(out, osz, k, ")");
                npieces++;
                i = (j < len) ? j + 1 : j;
                seg = i;
            }
            js_jstr_add(out, osz, k, ")");
            continue;
        }
        { char e[2] = { c, 0 }; js_jstr_add(out, osz, k, e); i++; }
    }
}
static void js_expand_templates(const char *src, char *out, size_t osz) {
    size_t k = 0;
    if (osz) out[0] = 0;
    js_expand_tpl_rec(src, strlen(src), out, osz, &k);
}

/* ---- persistent context (v2.8.0) ----
 * Scripts can be appended with js_ctx_run(); functions, variables and heap
 * objects persist so the browser can dispatch DOM events and timers later
 * (function bodies reference token indices that stay valid because tokens
 * are only ever appended). */
static Js *js_ctx_new(JsHost *host) {
    Js *j = (Js *)calloc(1, sizeof(Js));
    if (!j) return NULL;
    j->heap = (JsObj *)calloc(JS_MAX_OBJS, sizeof(JsObj));
    if (!j->heap) { free(j); return NULL; }
    j->host = host;
    return j;
}
static void js_ctx_free(Js *j) {
    if (!j) return;
    free(j->heap);
    free(j);
}
static int js_ctx_run(Js *j, const char *src, char *out, size_t osz, char *alert, size_t asz) {
    if (!j) return -1;
    j->out = out; j->osz = osz; j->olen = 0;
    if (out && osz) out[0] = 0;
    if (alert && asz) alert[0] = 0;
    j->throwing = 0;
    size_t sl = strlen(src);
    char *xsrc = (char *)malloc(sl * 2 + 64);
    if (!xsrc) return -1;
    js_expand_templates(src, xsrc, sl * 2 + 64);
    Js *tmp = (Js *)calloc(1, sizeof(Js));
    if (!tmp) { free(xsrc); return -1; }
    js_tokenize(tmp, xsrc, NULL);
    free(xsrc);
    int start = j->nt;
    int room = JS_MAX_TOK - 2 - j->nt;
    int take = tmp->nt < room ? tmp->nt : room;
    for (int i = 0; i < take; i++) j->tok[j->nt + i] = tmp->tok[i];
    j->nt += take;
    memset(&j->tok[j->nt], 0, sizeof(JsTok));
    j->tok[j->nt].type = 4;
    free(tmp);
    j->p = start;
    while (j->p < j->nt && j->steps < 400000 && !j->throwing) {
        int before = j->p;
        js_exec_stmt(j);
        if (j->p <= before) j->p = before + 1;
    }
    if (j->throwing) { j->throwing = 0; }
    if (alert && asz) snprintf(alert, asz, "%s", j->alert);
    return j->steps;
}
static int js_ctx_call0(Js *j, int fi) {
    if (!j || fi < 0 || fi >= j->nf) return -1;
    JsVal out = js_undef();
    j->throwing = 0;
    j->out = NULL; j->osz = 0;
    js_run_func_idx(j, fi, NULL, 0, &out, NULL);
    j->throwing = 0;
    return 0;
}
static int js_ctx_call_event(Js *j, int fi, const char *type, int target) {
    if (!j || fi < 0 || fi >= j->nf) return -1;
    int r = js_new_obj(j, 0);
    JsVal ev = js_undef();
    if (r >= 0) {
        ev = js_objref(r, 0);
        js_setprop(j, ev, "type", js_str(type ? type : "click"));
        if (target >= 0) {
            int tr = js_new_obj(j, 0);
            if (tr >= 0) { j->heap[tr].dom = target; js_setprop(j, ev, "target", js_objref(tr, 0)); }
        }
    }
    JsVal arg = ev, out = js_undef();
    j->throwing = 0;
    j->out = NULL; j->osz = 0;
    js_run_func_idx(j, fi, &arg, 1, &out, NULL);
    j->throwing = 0;
    return 0;
}

static int js_run_h(const char *src, char *out, size_t osz, char *alert, size_t asz, JsHost *host) {
    Js *j = js_ctx_new(host);
    if (!j) return -1;
    int steps = js_ctx_run(j, src, out, osz, alert, asz);
    js_ctx_free(j);
    return steps;
}
static int js_run(const char *src, char *out, size_t osz, char *alert, size_t asz) {
    return js_run_h(src, out, osz, alert, asz, NULL);
}
#endif
