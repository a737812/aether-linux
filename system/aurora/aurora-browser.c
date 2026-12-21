/* aurora-browser — Aether Browser (self-developed, no third-party engine).
 * A text/structural HTML browser for the Aurora Desktop:
 *  - address bar (type a URL or a search phrase), back / forward / reload
 *  - fetches pages with wget/curl, parses HTML (tags, entities, <a href>, headings,
 *    lists, <img>), wraps text to the window width
 *  - CSS: tag rules from <style> + inline style= (color, background, text-align, font-weight)
 *  - inline images: BMP / PPM / PNG decoded by aurora-img.h and drawn as colour cells
 *  - JavaScript subset via aurora-js.h (vars, functions, if/while/for, document.write,
 *    console.log, alert, external <script src>)
 *  - clickable links, scrolling with keys or by clicking the scrollbar
 * Limitations (by design): single-column text layout, no tables/flex/grid, JS has no
 * DOM/objects/arrays (document.write output is appended at the end of the page).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include "../common/ui.h"
#include "aurora-js.h"
#include "aurora-img.h"

#define MAX_LINES 2000
#define MAX_LINKS 128
#define MAX_HIST 32
#define LINE_CH 114

typedef struct {
    char text[LINE_CH + 2];
    int link;
    int heading;
    unsigned int fg, bg;          /* CSS colours (0xRRGGBB) */
    unsigned char has_fg, has_bg; /* set when explicitly styled */
    unsigned char align;          /* 0 left, 1 center, 2 right */
    unsigned char img;            /* image row: cells[] holds column colours */
    unsigned char ncells;
    unsigned int cells[96];
} VLine;

static Ui ui;
static VLine lines[MAX_LINES];
static int nlines = 0;
static char links[MAX_LINKS][220];
static int nlinks = 0;
static char hist[MAX_HIST][260];
static int nhist = 0, hpos = -1;
static char cur_url[260] = "";
static char status[200] = "Type a URL or search phrase in the address bar";
static int scroll_y = 0;
static int editing = 0;
static char editbuf[220] = "";
static char page_title[96] = "";
static long page_bytes = 0;
static int content_y0 = 46;
static int add_link(const char *u);
static char bmarks[24][240];
typedef struct { char name[40]; char val[120]; } Field;
static Field fields[16];
static int nfields = 0;
static int edit_field = -1;
static unsigned int page_bg = 0x121a36u;
static unsigned int g_fg = 0, g_bg = 0;
static unsigned char g_has_fg = 0, g_has_bg = 0, g_align = 0;
static char g_action[260];
static int g_in_form = 0;
static int nbmarks = 0;

static const char *bm_path(void) {
    const char *p = getenv("AETHER_BOOKMARKS");
    return (p && *p) ? p : "/var/lib/aet/browser_bookmarks.db";
}
static void bm_load(void) {
    nbmarks = 0;
    FILE *f = fopen(bm_path(), "r");
    if (!f) return;
    char line[260];
    while (fgets(line, sizeof(line), f) && nbmarks < 24) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (l > 0) snprintf(bmarks[nbmarks++], sizeof(bmarks[0]), "%s", line);
    }
    fclose(f);
}
static void bm_add(const char *u) {
    if (!u || !u[0]) return;
    for (int i = 0; i < nbmarks; i++) if (strcmp(bmarks[i], u) == 0) return;
    if (nbmarks >= 24) return;
    snprintf(bmarks[nbmarks++], sizeof(bmarks[0]), "%s", u);
    FILE *f = fopen(bm_path(), "a");
    if (f) { fprintf(f, "%s\n", u); fclose(f); }
}
static void build_start_page(void) {
    nlines = 0; nlinks = 0;
    VLine *l = &lines[nlines++];
    memset(l, 0, sizeof(*l));
    snprintf(l->text, sizeof(l->text), "Aether Browser");
    l->heading = 1;
    l = &lines[nlines++]; memset(l, 0, sizeof(*l));
    l = &lines[nlines++]; memset(l, 0, sizeof(*l));
    snprintf(l->text, sizeof(l->text), "Type a URL or a search phrase in the address bar, then press Enter.");
    l = &lines[nlines++]; memset(l, 0, sizeof(*l));
    snprintf(l->text, sizeof(l->text), "Keys: l = edit address, r = reload, b = bookmark, h = home, Esc = close");
    l = &lines[nlines++]; memset(l, 0, sizeof(*l));
    if (nbmarks == 0) {
        l = &lines[nlines++]; memset(l, 0, sizeof(*l));
        snprintf(l->text, sizeof(l->text), "No bookmarks yet. Press b on a page to bookmark it.");
        return;
    }
    l = &lines[nlines++]; memset(l, 0, sizeof(*l));
    snprintf(l->text, sizeof(l->text), "Bookmarks");
    l->heading = 1;
    for (int i = 0; i < nbmarks && nlines < MAX_LINES - 1; i++) {
        l = &lines[nlines++]; memset(l, 0, sizeof(*l));
        snprintf(l->text, sizeof(l->text), "%.112s", bmarks[i]);
        l->link = add_link(bmarks[i]);
    }
}

/* link hit regions recorded while rendering */
#define MAX_HITS 64
typedef struct { int y0, y1, x0, x1, link; } Hit;
static Hit hits[MAX_HITS];
static int nhits = 0;

static void fit_at(int x, int y, unsigned int c, const char *s, int maxw) {
    char b[200];
    int maxc = maxw / 8;
    if (maxc < 1) return;
    if (maxc > (int)sizeof(b) - 1) maxc = (int)sizeof(b) - 1;
    snprintf(b, sizeof(b), "%.*s", maxc, s ? s : "");
    ui_text(&ui, x, y, c, b);
}

/* ---------------- URL handling ---------------- */
static int url_safe(const char *u) {
    for (const char *p = u; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) continue;
        if (strchr(":/?&=._-%~+#@,[]!()*'", (int)c)) continue;
        return 0;
    }
    return u[0] != 0;
}
static void normalize_url(const char *in, char *out, size_t osz) {
    char b[220];
    snprintf(b, sizeof(b), "%s", in ? in : "");
    size_t l = strlen(b);
    while (l > 0 && (b[l - 1] == ' ' || b[l - 1] == '\t')) b[--l] = 0;
    char *p = b;
    while (*p == ' ') p++;
    if (strncmp(p, "http://", 7) == 0 || strncmp(p, "https://", 8) == 0 || strncmp(p, "file://", 7) == 0) {
        snprintf(out, osz, "%s", p);
    } else if (strchr(p, ' ') == 0 && strchr(p, '.') != 0) {
        snprintf(out, osz, "https://%s", p);
    } else {
        /* search phrase: spaces -> %20 (lite.duckduckgo is very light on bandwidth) */
        char enc[400];
        size_t k = 0;
        for (const char *q = p; *q && k + 4 < sizeof(enc); q++) {
            unsigned char c = (unsigned char)*q;
            if (c == ' ') { enc[k++] = '%'; enc[k++] = '2'; enc[k++] = '0'; }
            else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-') enc[k++] = (char)c;
            else { snprintf(enc + k, 4, "%%%02X", c); k += 3; }
        }
        enc[k] = 0;
        snprintf(out, osz, "https://lite.duckduckgo.com/lite/?q=%s", enc);
    }
}
static void resolve_href(const char *base, const char *href, char *out, size_t osz) {
    if (href[0] == '#') { snprintf(out, osz, "%s", base); return; }
    if (strstr(href, "://")) { snprintf(out, osz, "%s", href); return; }
    if (href[0] == '/') {
        const char *s = strstr(base, "://");
        if (s) {
            const char *h = s + 3;
            const char *slash = strchr(h, '/');
            size_t hl = slash ? (size_t)(slash - base) : strlen(base);
            if (hl > osz - 1) hl = osz - 1;
            memcpy(out, base, hl);
            out[hl] = 0;
            strncat(out, href, osz - strlen(out) - 1);
            return;
        }
        snprintf(out, osz, "%s", href);
        return;
    }
    snprintf(out, osz, "%s", base);
    char *slash = strrchr(out, '/');
    if (slash && slash > out + 7) { slash[1] = 0; strncat(out, href, osz - strlen(out) - 1); }
}

/* ---------------- fetching ---------------- */
static int is_local(const char *u) { return strncmp(u, "file://", 7) == 0; }
static int fetch_url(const char *url, char *dst, size_t dsz) {
    if (is_local(url)) {
        snprintf(dst, dsz, "%s", url + 7);
        return access(dst, R_OK) == 0 ? 0 : -1;
    }
    char cmd[900];
    const char *tmp = "/tmp/aurora-browser.html";
    snprintf(cmd, sizeof(cmd),
        "curl -fsSL -k -s --connect-timeout 10 --max-time 20 -c /tmp/aurora-browser.cookies -b /tmp/aurora-browser.cookies -o %s '%s' 2>/dev/null "
        "|| { if [ -f /etc/ssl/certs/ca-certificates.crt ]; then "
        "wget -q -T 15 -t 1 --ca-certificate=/etc/ssl/certs/ca-certificates.crt -O %s '%s' 2>/dev/null "
        "|| wget -q -T 15 -t 1 --no-check-certificate -O %s '%s' 2>/dev/null; "
        "else wget -q -T 15 -t 1 --no-check-certificate -O %s '%s' 2>/dev/null; fi; }",
        tmp, url, tmp, url, tmp, url, tmp, url);
    int r = system(cmd);
    if (r != 0) return -1;
    snprintf(dst, dsz, "%s", tmp);
    return access(dst, R_OK) == 0 ? 0 : -1;
}

/* ---------------- HTML -> lines ---------------- */
static int add_link(const char *u) {
    for (int i = 0; i < nlinks; i++) if (strcmp(links[i], u) == 0) return i;
    if (nlinks >= MAX_LINKS) return -1;
    snprintf(links[nlinks], sizeof(links[0]), "%s", u);
    return nlinks++;
}

static char g_cur_link[220];
static int g_in_link = 0;
static int g_heading = 0;
static int g_pending_space = 0;
static char g_line[LINE_CH + 2];
static int g_line_len = 0;
static int g_line_link = -1;
static int g_line_heading = 0;
static int g_list_depth = 0;

static void flush_line(void) {
    while (g_line_len > 0 && g_line[g_line_len - 1] == ' ') { g_line[g_line_len - 1] = 0; g_line_len--; }
    g_line[g_line_len] = 0;
    if (g_line_len > 0) {
        if (nlines < MAX_LINES) {
            VLine *l = &lines[nlines++];
            memset(l, 0, sizeof(*l));
            snprintf(l->text, sizeof(l->text), "%s", g_line);
            l->link = g_line_link;
            l->heading = g_line_heading;
            l->fg = g_fg; l->bg = g_bg; l->has_fg = g_has_fg; l->has_bg = g_has_bg; l->align = g_align;
        }
    } else if (nlines > 0 && lines[nlines - 1].text[0] != 0 && g_line_heading == 0 && g_line_link < 0) {
        /* blank line: at most one in a row */
        if (nlines < MAX_LINES) { memset(&lines[nlines], 0, sizeof(VLine)); lines[nlines].bg = g_bg; lines[nlines].has_bg = g_has_bg; nlines++; }
    } else if (nlines == 0 && g_line_heading == 0) {
        /* leading blank collapsed */
    }
    g_line_len = 0;
    g_line[0] = 0;
    g_line_heading = g_heading;
    g_line_link = (g_in_link && g_cur_link[0]) ? add_link(g_cur_link) : -1;
    g_pending_space = 0;
}
static void put_char(char c) {
    if (g_line_len == 0) {
        g_line_heading = g_heading;
        g_line_link = (g_in_link && g_cur_link[0]) ? add_link(g_cur_link) : -1;
        if (g_list_depth > 0) {
            if (g_line_len < LINE_CH - 2) { g_line[g_line_len++] = ' '; g_line[g_line_len++] = '-'; g_line[g_line_len++] = ' '; }
            g_pending_space = 0;
        }
    }
    if (g_line_len < LINE_CH - 1) { g_line[g_line_len++] = c; g_line[g_line_len] = 0; }
    else {
        int li = g_line_link, hd = g_line_heading;
        flush_line();
        g_line_heading = hd;
        g_line_link = li;
        if (g_line_len < LINE_CH - 1) { g_line[g_line_len++] = c; g_line[g_line_len] = 0; }
    }
}
static void put_text(const char *s) {
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { g_pending_space = 1; continue; }
        if (c < 0x20) continue;
        if (g_pending_space && g_line_len > 0 && g_line_len < LINE_CH - 1) { g_line[g_line_len++] = ' '; }
        g_pending_space = 0;
        put_char((char)c);
    }
}
static void put_nl(void) {
    if (g_line_len > 0) flush_line();
    else if (nlines > 0 && lines[nlines - 1].text[0] != 0) {
        if (nlines < MAX_LINES) { memset(&lines[nlines], 0, sizeof(VLine)); nlines++; }
    }
}
static char entity_decode(const char *at, int *consumed) {
    const char *semi = strchr(at, ';');
    *consumed = 1;
    if (!semi || semi - at > 8) return '&';
    size_t n = (size_t)(semi - at);
    *consumed = (int)n + 2;
    if (n == 2 && strncmp(at, "lt", 2) == 0) return '<';
    if (n == 2 && strncmp(at, "gt", 2) == 0) return '>';
    if (n == 3 && strncmp(at, "amp", 3) == 0) return '&';
    if (n == 4 && strncmp(at, "quot", 4) == 0) return '"';
    if (n == 4 && strncmp(at, "nbsp", 4) == 0) return ' ';
    if (n == 4 && strncmp(at, "apos", 4) == 0) return '\'';
    if (n >= 2 && at[0] == '#') {
        int v = atoi(at + 1);
        return (v > 31 && v < 127) ? (char)v : ' ';
    }
    return ' ';
}

static unsigned int css_hex(const char *p) {
    while (*p && *p != '#') p++;
    if (*p == '#') {
        char h[16]; int k = 0; p++;
        while (*p && ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F')) && k < 12) h[k++] = *p++;
        h[k] = 0;
        if (k == 3) { char e[8]; snprintf(e, sizeof(e), "%c%c%c%c%c%c", h[0],h[0],h[1],h[1],h[2],h[2]); return (unsigned int)strtoul(e, NULL, 16) & 0xffffffu; }
        return (unsigned int)strtoul(h, NULL, 16) & 0xffffffu;
    }
    return 0;
}
static unsigned int css_named(const char *name) {
    static const struct { const char *n; unsigned int c; } tab[] = {
        { "black",0x000000 }, { "white",0xffffff }, { "red",0xff0000 }, { "green",0x008000 },
        { "lime",0x00ff00 }, { "blue",0x0000ff }, { "yellow",0xffff00 }, { "orange",0xffa500 },
        { "purple",0x800080 }, { "gray",0x808080 }, { "grey",0x808080 }, { "silver",0xc0c0c0 },
        { "cyan",0x00ffff }, { "aqua",0x00ffff }, { "magenta",0xff00ff }, { "fuchsia",0xff00ff },
        { "pink",0xffc0cb }, { "brown",0xa52a2a }, { "navy",0x000080 }, { "teal",0x008080 },
        { "maroon",0x800000 }, { "olive",0x808000 }, { "gold",0xffd700 }, { "indigo",0x4b0082 },
        { "violet",0xee82ee }, { "beige",0xf5f5dc }, { "crimson",0xdc143c }, { "tomato",0xff6347 },
        { "skyblue",0x87ceeb }, { "lightblue",0xadd8e6 }, { "lightgreen",0x90ee90 }, { "darkred",0x8b0000 },
        { "darkblue",0x00008b }, { "darkgreen",0x006400 }, { "whitesmoke",0xf5f5f5 }, { NULL,0 }
    };
    char low[24]; int k = 0;
    while (name[k] && k < 23) { low[k] = (char)tolower((unsigned char)name[k]); k++; }
    low[k] = 0;
    for (int i = 0; tab[i].n; i++) if (strcmp(low, tab[i].n) == 0) return tab[i].c;
    return 0;
}
static unsigned int css_color(const char *v) {
    while (*v == ' ' || *v == ':' || *v == ';') v++;
    if (*v == '#') return css_hex(v);
    unsigned int n = css_named(v);
    if (n) return n;
    if (strncmp(v, "rgb(", 4) == 0) {
        int r = atoi(v + 4); const char *c = strchr(v + 4, ','); int g = c ? atoi(c + 1) : 0;
        c = c ? strchr(c + 1, ',') : NULL; int b = c ? atoi(c + 1) : 0;
        return (((unsigned)r & 255) << 16) | (((unsigned)g & 255) << 8) | ((unsigned)b & 255);
    }
    return 0;
}
typedef struct { char tag[10]; unsigned int fg, bg; unsigned char has_fg, has_bg, align, bold; } CssRule;
#define MAX_CSS_RULES 64
static CssRule css_rules[MAX_CSS_RULES];
static int ncss_rules = 0;
static int css_ucolor(const char *v) { return v[0] == '#' || v[0] == 'r' ? (int)css_color(v) : (int)css_color(v); }
static void css_apply_props(CssRule *r, const char *props) {
    const char *p = props;
    while (*p) {
        while (*p == ' ' || *p == ';' || *p == '\n' || *p == '\t') p++;
        const char *ks = p;
        while (*p && *p != ':' && *p != ';') p++;
        size_t kl = (size_t)(p - ks);
        while (kl > 0 && ks[kl - 1] == ' ') kl--;
        if (*p != ':') break;
        p++;
        while (*p == ' ') p++;
        const char *vs = p;
        while (*p && *p != ';' && *p != '}') p++;
        size_t vl = (size_t)(p - vs);
        while (vl > 0 && vs[vl - 1] == ' ') vl--;
        char val[64]; if (vl > 63) vl = 63; memcpy(val, vs, vl); val[vl] = 0;
        if ((kl == 5 && strncmp(ks, "color", 5) == 0) || (kl == 10 && strncmp(ks, "background", 10) == 0 && 0)) {
            unsigned int c = (unsigned int)css_ucolor(val);
            if (c) { r->fg = c; r->has_fg = 1; }
        } else if (kl >= 10 && strncmp(ks, "background", 10) == 0) {
            unsigned int c = (unsigned int)css_ucolor(val);
            if (c) { r->bg = c; r->has_bg = 1; }
        } else if (kl == 10 && strncmp(ks, "text-align", 10) == 0) {
            if (val[0] == 'c') r->align = 1; else if (val[0] == 'r') r->align = 2; else r->align = 0;
        } else if (kl == 11 && strncmp(ks, "font-weight", 11) == 0) {
            r->bold = (val[0] == 'b' || (val[0] >= '6' && val[0] <= '9')) ? 1 : 0;
        }
        p++;
    }
}
static void parse_css(const char *css) {
    const char *p = css;
    while (*p && ncss_rules < MAX_CSS_RULES) {
        while (*p == ' ' || *p == '\n' || *p == '\t') p++;
        if (!*p || *p == '}') break;
        const char *sel = p;
        while (*p && *p != '{') p++;
        if (!*p) break;
        char sels[160]; size_t sl = (size_t)(p - sel);
        if (sl > 159) sl = 159;
        memcpy(sels, sel, sl); sels[sl] = 0;
        p++;
        const char *body = p;
        while (*p && *p != '}') p++;
        char props[512]; size_t bl = (size_t)(p - body);
        if (bl > 511) bl = 511;
        memcpy(props, body, bl); props[bl] = 0;
        if (*p == '}') p++;
        /* split selector list on commas */
        char *sp = sels;
        while (sp && *sp) {
            char *comma = strchr(sp, ',');
            if (comma) *comma = 0;
            char *t = sp;
            while (*t == ' ' || *t == '\n') t++;
            char *te = t + strlen(t);
            while (te > t && (te[-1] == ' ' || te[-1] == '\n' || te[-1] == '\t')) *--te = 0;
            /* strip pseudo-classes (:hover, :link) -> base tag */
            char *colon = strchr(t, ':');
            if (colon) *colon = 0;
            char tagn[10]; int k = 0;
            while (*t && *t != '.' && *t != '#' && *t != ' ' && k < 9) tagn[k++] = (char)tolower((unsigned char)*t++);
            tagn[k] = 0;
            if (tagn[0] && ncss_rules < MAX_CSS_RULES) {
                CssRule rule; memset(&rule, 0, sizeof(rule));
                snprintf(rule.tag, sizeof(rule.tag), "%s", tagn);
                css_apply_props(&rule, props);
                css_rules[ncss_rules++] = rule;
            }
            sp = comma ? comma + 1 : NULL;
            if (!sp) break;
        }
    }
}
static CssRule *css_find(const char *tag) {
    CssRule *found = NULL;
    for (int i = 0; i < ncss_rules; i++) if (strcmp(css_rules[i].tag, tag) == 0) found = &css_rules[i];
    return found;
}
/* current inline style state (globals declared near page_bg) */
typedef struct { unsigned int fg, bg; unsigned char has_fg, has_bg, align; } StyleSave;
static StyleSave style_stack[16];
static int style_sp = 0;
static void style_push(void) {
    if (style_sp < 16) { style_stack[style_sp].fg = g_fg; style_stack[style_sp].bg = g_bg; style_stack[style_sp].has_fg = g_has_fg; style_stack[style_sp].has_bg = g_has_bg; style_stack[style_sp].align = g_align; }
    style_sp++;
}
static void style_pop(void) {
    if (style_sp > 0) style_sp--;
    if (style_sp < 16) { g_fg = style_stack[style_sp].fg; g_bg = style_stack[style_sp].bg; g_has_fg = style_stack[style_sp].has_fg; g_has_bg = style_stack[style_sp].has_bg; g_align = style_stack[style_sp].align; }
}
static void style_apply_tag(const char *name) {
    CssRule *r = css_find(name);
    if (!r) return;
    if (r->has_fg) { g_fg = r->fg; g_has_fg = 1; }
    if (r->has_bg) { g_bg = r->bg; g_has_bg = 1; }
    if (r->align) g_align = r->align;
}
static void tag_attr(const char *p, const char *key, char *out, size_t osz) {
    out[0] = 0;
    const char *a = strstr(p, key);
    if (!a) return;
    const char *q = strchr(a, '=');
    if (!q) return;
    q++;
    while (*q == ' ') q++;
    char quote = 0;
    if (*q == '"' || *q == '\'') quote = *q++;
    size_t k = 0;
    while (*q && k + 1 < osz) {
        if (quote) { if (*q == quote) break; }
        else if (*q == ' ' || *q == '>') break;
        out[k++] = *q++;
    }
    out[k] = 0;
}
static void parse_html(const char *html, size_t len) {
    nlines = 0; nlinks = 0;
    page_title[0] = 0;
    nfields = 0; edit_field = -1;
    page_bg = 0x121a36u;
    g_action[0] = 0;
    g_in_form = 0;
    ncss_rules = 0;
    g_fg = 0; g_bg = 0; g_has_fg = 0; g_has_bg = 0; g_align = 0; style_sp = 0;
    static char cssbuf[4096];
    int csslen = 0;
    cssbuf[0] = 0;
    static char jsbuf[8192];
    int jslen = 0; jsbuf[0] = 0;
    static char extjs[4][260];
    int nextjs = 0;
    g_in_link = 0; g_cur_link[0] = 0; g_heading = 0; g_list_depth = 0;
    g_line_len = 0; g_line[0] = 0; g_line_link = -1; g_line_heading = 0; g_pending_space = 0;
    int in_title = 0, skip = 0;
    size_t i = 0;
    while (i < len && nlines < MAX_LINES) {
        char c = html[i];
        if (c == '<') {
            if (i + 3 < len && strncmp(html + i, "<!--", 4) == 0) {
                const char *e = strstr(html + i + 4, "-->");
                if (e) i = (size_t)(e - html) + 3;
                else {
                    /* strstr needs NUL: search within remaining buffer via memmem-like loop */
                    i = len;
                }
                continue;
            }
            size_t searchmax = (len - i) > 400 ? 400 : (len - i);
            const char *e = memchr(html + i, '>', searchmax);
            if (!e) { i++; continue; }
            size_t tl = (size_t)(e - (html + i + 1));
            char tag[400];
            if (tl > sizeof(tag) - 1) tl = sizeof(tag) - 1;
            memcpy(tag, html + i + 1, tl);
            tag[tl] = 0;
            i = (size_t)(e - html) + 1;
            char name[24] = "";
            size_t k = 0;
            int closing = 0;
            char *p = tag;
            while (*p == ' ') p++;
            if (*p == '/') { closing = 1; p++; }
            while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9')) {
                if (k < sizeof(name) - 1) name[k++] = (char)((*p >= 'A' && *p <= 'Z') ? *p + 32 : *p);
                p++;
            }
            name[k] = 0;
            if (skip) {
                if (closing && ((skip == 1 && strcmp(name, "script") == 0) || (skip == 2 && strcmp(name, "style") == 0) || (skip == 3 && strcmp(name, "noscript") == 0))) {
                    if (skip == 2) parse_css(cssbuf);
                    skip = 0;
                }
                continue;
            }
            if (!closing && (strcmp(name, "script") == 0 || strcmp(name, "style") == 0 || strcmp(name, "noscript") == 0)) {
                if (strcmp(name, "style") == 0) { skip = 2; csslen = 0; cssbuf[0] = 0; }
                else if (strcmp(name, "script") == 0) {
                    skip = 1;
                    char srcv[220]; tag_attr(p, "src", srcv, sizeof(srcv));
                    if (srcv[0] && nextjs < 4) { char abs[260]; resolve_href(cur_url, srcv, abs, sizeof(abs)); snprintf(extjs[nextjs++], 260, "%s", abs); }
                } else skip = 3;
                continue;
            }
            /* CSS: tag rules + inline style="..." */
            {
                static const char *styled[] = { "h1","h2","h3","h4","h5","h6","p","div","span","a","pre","code","blockquote","li","td","th","body","section","article","header","footer","nav","b","strong","i","em","u","small","caption","dt","dd", NULL };
                int is_styled = 0;
                for (int si = 0; styled[si]; si++) if (strcmp(name, styled[si]) == 0) { is_styled = 1; break; }
                if (is_styled) {
                    static const char *inlines[] = { "span","a","b","strong","i","em","u","small","code", NULL };
                    int is_inline = 0;
                    for (int ii = 0; inlines[ii]; ii++) if (strcmp(name, inlines[ii]) == 0) { is_inline = 1; break; }
                    if (!closing) {
                        unsigned int nf = g_fg, nb = g_bg;
                        unsigned char nhf = g_has_fg, nhb = g_has_bg, na = g_align;
                        CssRule *cr = css_find(name);
                        if (cr) {
                            if (cr->has_fg) { nf = cr->fg; nhf = 1; }
                            if (cr->has_bg) { nb = cr->bg; nhb = 1; }
                            if (cr->align) na = cr->align;
                        }
                        char stv[300]; tag_attr(p, "style", stv, sizeof(stv));
                        if (stv[0]) {
                            CssRule tmp; memset(&tmp, 0, sizeof(tmp));
                            css_apply_props(&tmp, stv);
                            if (tmp.has_fg) { nf = tmp.fg; nhf = 1; }
                            if (tmp.has_bg) { nb = tmp.bg; nhb = 1; }
                            if (tmp.align) na = tmp.align;
                        }
                        /* inline style change mid-line: flush the previous segment first */
                        if (is_inline && g_line_len > 0 && (nf != g_fg || nb != g_bg || nhf != g_has_fg || nhb != g_has_bg))
                            flush_line();
                        style_push();
                        g_fg = nf; g_bg = nb; g_has_fg = nhf; g_has_bg = nhb; g_align = na;
                    } else {
                        if ((strcmp(name, "p") == 0 || strncmp(name, "h", 1) == 0 || strcmp(name, "div") == 0 || strcmp(name, "pre") == 0 || strcmp(name, "blockquote") == 0 || strcmp(name, "li") == 0) && g_line_len > 0) put_nl();
                        else if (is_inline && g_line_len > 0) flush_line();
                        style_pop();
                    }
                }
                if ((strcmp(name, "h1") == 0 || strcmp(name, "h2") == 0 || strcmp(name, "h3") == 0) && !closing) { /* keep */ }
            }
            if (strcmp(name, "title") == 0) { in_title = !closing; continue; }
            if (strcmp(name, "a") == 0) {
                if (!closing) {
                    char *hp = strstr(p, "href");
                    g_cur_link[0] = 0;
                    if (hp) {
                        char *q = strchr(hp, '=');
                        if (q) {
                            q++;
                            while (*q == ' ') q++;
                            char quote = 0;
                            if (*q == '"' || *q == '\'') quote = *q++;
                            char *val = q;
                            if (quote) { char *end = strchr(val, quote); if (end) *end = 0; }
                            else { char *end = strpbrk(val, " >\t"); if (end) *end = 0; }
                            char abs[260];
                            resolve_href(cur_url, val, abs, sizeof(abs));
                            snprintf(g_cur_link, sizeof(g_cur_link), "%s", abs);
                        }
                    }
                    g_in_link = 1;
                    if (g_line_len > 0) flush_line();
                } else {
                    g_in_link = 0;
                    g_cur_link[0] = 0;
                }
                continue;
            }
            if (strcmp(name, "h1") == 0 || strcmp(name, "h2") == 0 || strcmp(name, "h3") == 0 ||
                strcmp(name, "h4") == 0 || strcmp(name, "h5") == 0 || strcmp(name, "h6") == 0) {
                put_nl();
                g_heading = !closing;
                if (closing) put_nl();
                continue;
            }
            if (strcmp(name, "br") == 0 || strcmp(name, "p") == 0 || strcmp(name, "div") == 0 || strcmp(name, "tr") == 0 ||
                strcmp(name, "table") == 0 || strcmp(name, "section") == 0 ||
                strcmp(name, "article") == 0 || strcmp(name, "header") == 0 || strcmp(name, "footer") == 0 || strcmp(name, "nav") == 0 ||
                strcmp(name, "blockquote") == 0 || strcmp(name, "pre") == 0 || strcmp(name, "form") == 0 || strcmp(name, "body") == 0 ||
                strcmp(name, "dt") == 0 || strcmp(name, "dd") == 0) {
                put_nl();
                continue;
            }
            if (strcmp(name, "li") == 0) {
                put_nl();
                if (!closing) { g_list_depth = 1; g_pending_space = 1; }
                continue;
            }
            if (strcmp(name, "ul") == 0 || strcmp(name, "ol") == 0) {
                put_nl();
                if (closing) g_list_depth = 0;
                continue;
            }
            if (strcmp(name, "hr") == 0) {
                put_nl();
                put_text("----------------------------------------");
                put_nl();
                continue;
            }
            if (strcmp(name, "img") == 0) {
                char alt[80] = "image", srcv[240] = "";
                tag_attr(p, "alt", alt, sizeof(alt));
                tag_attr(p, "src", srcv, sizeof(srcv));
                int shown = 0;
                if (srcv[0]) {
                    char abs[260], local[280];
                    if (strncmp(srcv, "data:", 5) == 0) local[0] = 0;
                    else {
                        resolve_href(cur_url, srcv, abs, sizeof(abs));
                        if (strncmp(abs, "file://", 7) == 0) snprintf(local, sizeof(local), "%s", abs + 7);
                        else if (abs[0] == '/') snprintf(local, sizeof(local), "%s", abs);
                        else { fetch_url(abs, local, sizeof(local)); }
                    }
                    AImg im;
                    if (local[0] && aimg_load_file(local, &im) && im.w > 0 && im.h > 0) {
                        if (g_line_len > 0) flush_line();
                        int maxc = 88;
                        int outw = im.w > maxc ? maxc : im.w;
                        int outh = (int)((long)im.h * outw / im.w);
                        int rows = (outh + 1) / 2;
                        if (rows > 40) rows = 40;
                        for (int ry = 0; ry < rows && nlines < MAX_LINES; ry++) {
                            VLine *l = &lines[nlines++];
                            memset(l, 0, sizeof(*l));
                            l->img = 1;
                            l->align = g_align;
                            l->bg = g_bg; l->has_bg = g_has_bg;
                            l->ncells = (unsigned char)outw;
                            for (int cx = 0; cx < outw && cx < 96; cx++) {
                                /* sample cell: 2 vertical source rows averaged, nearest horizontally */
                                int sx = (int)((long)(cx * 2 + 1) * im.w / (outw * 2));
                                int sy0 = (int)((double)(ry * 2) * im.h / (double)(rows * 2));
                                int sy1 = (int)((double)(ry * 2 + 1) * im.h / (double)(rows * 2));
                                if (sx >= im.w) sx = im.w - 1;
                                if (sy0 >= im.h) sy0 = im.h - 1;
                                if (sy1 >= im.h) sy1 = im.h - 1;
                                unsigned char *a = im.rgb + ((size_t)sy0 * im.w + sx) * 3;
                                unsigned char *b = im.rgb + ((size_t)sy1 * im.w + sx) * 3;
                                unsigned int r = (a[0] + b[0]) / 2, g2 = (a[1] + b[1]) / 2, bl = (a[2] + b[2]) / 2;
                                l->cells[cx] = 0xff000000u | (r << 16) | (g2 << 8) | bl;
                            }
                        }
                        aimg_free(&im);
                        shown = 1;
                    }
                }
                if (!shown) {
                    char ib[100];
                    snprintf(ib, sizeof(ib), "[%s]", alt);
                    put_text(ib);
                }
                continue;
            }
            if (strcmp(name, "body") == 0 && !closing) {
                const char *stp = strstr(p, "style");
                if (stp) {
                    const char *bg = strstr(stp, "background");
                    if (bg) { unsigned int c = css_hex(bg); if (c) page_bg = c | 0xff000000u; }
                }
                put_nl();
                continue;
            }
            if (strcmp(name, "form") == 0) {
                if (!closing) {
                    char act[220];
                    tag_attr(p, "action", act, sizeof(act));
                    if (act[0]) { char abs[260]; resolve_href(cur_url, act, abs, sizeof(abs)); snprintf(g_action, sizeof(g_action), "%s", abs); }
                    g_in_form = 1;
                } else g_in_form = 0;
                continue;
            }
            if (strcmp(name, "input") == 0) {
                char typ[16], nm[40], val[110];
                tag_attr(p, "type", typ, sizeof(typ));
                tag_attr(p, "name", nm, sizeof(nm));
                tag_attr(p, "value", val, sizeof(val));
                if (!typ[0]) snprintf(typ, sizeof(typ), "text");
                if (strcmp(typ, "hidden") == 0) {
                    if (nfields < 16) { snprintf(fields[nfields].name, sizeof(fields[0].name), "%s", nm); snprintf(fields[nfields].val, sizeof(fields[0].val), "%s", val); nfields++; }
                    continue;
                }
                if (strcmp(typ, "submit") == 0 || strcmp(typ, "button") == 0 || strcmp(typ, "reset") == 0) {
                    put_nl();
                    const char *lab = val[0] ? val : "Submit";
                    char sb[110];
                    snprintf(sb, sizeof(sb), "[%s]", lab);
                    put_text(sb);
                    put_nl();
                    if (g_action[0]) {
                        for (int li = nlines - 1; li >= 0; li--) if (lines[li].text[0]) { lines[li].link = -1000; break; }
                    }
                    continue;
                }
                int fi = -1;
                if (nfields < 16) {
                    fi = nfields;
                    snprintf(fields[fi].name, sizeof(fields[0].name), "%s", nm[0] ? nm : "q");
                    snprintf(fields[fi].val, sizeof(fields[0].val), "%s", val);
                    nfields++;
                }
                put_nl();
                char sb[160];
                snprintf(sb, sizeof(sb), "[ %s ]", val[0] ? val : (nm[0] ? nm : "text"));
                put_text(sb);
                put_nl();
                if (fi >= 0) {
                    for (int li = nlines - 1; li >= 0; li--) if (lines[li].text[0]) { lines[li].link = -2 - fi; break; }
                }
                continue;
            }
            if (strcmp(name, "td") == 0 || strcmp(name, "th") == 0) {
                if (g_line_len > 0) g_pending_space = 1;
                continue;
            }
            continue;
        }
        if (skip) {
            if (skip == 2 && csslen < (int)sizeof(cssbuf) - 1) { cssbuf[csslen++] = c; cssbuf[csslen] = 0; }
            else if (skip == 1 && jslen < (int)sizeof(jsbuf) - 2) { jsbuf[jslen++] = c; jsbuf[jslen] = 0; }
            i++;
            continue;
        }
        if (c == '&') {
            int used = 1;
            char e = entity_decode(html + i + 1, &used);
            char tmp[2] = { e, 0 };
            if (in_title) {
                if (strlen(page_title) < 70) {
                    size_t tl2 = strlen(page_title);
                    page_title[tl2] = e;
                    page_title[tl2 + 1] = 0;
                }
            } else {
                if (e == ' ') { g_pending_space = 1; }
                else put_text(tmp);
            }
            i += (size_t)used;
            continue;
        }
        if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
            if (in_title) {
                size_t tl3 = strlen(page_title);
                if (tl3 > 0 && page_title[tl3 - 1] != ' ' && tl3 < 70) { page_title[tl3] = ' '; page_title[tl3 + 1] = 0; }
            }
            g_pending_space = 1; i++; continue;
        }
        if (in_title) {
            if (strlen(page_title) < 70) {
                size_t tl2 = strlen(page_title);
                page_title[tl2] = c;
                page_title[tl2 + 1] = 0;
            }
            i++;
            continue;
        }
        char tmp[2] = { c, 0 };
        put_text(tmp);
        i++;
    }
    if (g_line_len > 0) flush_line();
    while (nlines > 0 && lines[nlines - 1].text[0] == 0) nlines--;
    if (nlines == 0) {
        memset(&lines[0], 0, sizeof(VLine));
        snprintf(lines[0].text, sizeof(lines[0].text), "(empty page or no readable text)");
        nlines = 1;
    }

    /* execute inline + external <script> blocks with the built-in JS subset engine */
    if (jslen > 0 || nextjs > 0) {
        static char jsout[4096], jsalert[160];
        for (int ei = 0; ei < nextjs; ei++) {
            char local[280];
            if (fetch_url(extjs[ei], local, sizeof(local)) == 0) {
                FILE *sf = fopen(local, "rb");
                if (sf) {
                    size_t room = sizeof(jsbuf) - 1 - (size_t)jslen;
                    size_t got = fread(jsbuf + jslen, 1, room, sf);
                    jslen += (int)got;
                    jsbuf[jslen] = 0;
                    fclose(sf);
                }
            }
        }
        if (jslen > 0) {
            js_run(jsbuf, jsout, sizeof(jsout), jsalert, sizeof(jsalert));
            if (jsalert[0]) snprintf(status, sizeof(status), "JS alert: %s", jsalert);
            char *q = jsout;
            while (*q && nlines < MAX_LINES) {
                char *nl = strchr(q, '\n');
                size_t ll = nl ? (size_t)(nl - q) : strlen(q);
                char lbuf[256];
                if (ll > sizeof(lbuf) - 1) ll = sizeof(lbuf) - 1;
                memcpy(lbuf, q, ll); lbuf[ll] = 0;
                put_nl();
                put_text(lbuf);
                put_nl();
                q = nl ? nl + 1 : q + strlen(q);
            }
        }
    }
}

static void load_url(const char *raw) {
    char url[260];
    normalize_url(raw, url, sizeof(url));
    if (!url_safe(url)) { snprintf(status, sizeof(status), "Invalid URL (only letters, digits and :/?#&=.-_~%%+@ allowed)"); return; }
    snprintf(cur_url, sizeof(cur_url), "%s", url);
    /* record history */
    if (hpos + 1 < MAX_HIST) {
        hpos++;
        nhist = hpos + 1;
        snprintf(hist[hpos], sizeof(hist[0]), "%s", cur_url);
    }
    scroll_y = 0;
    char filepath[300];
    int rc = fetch_url(cur_url, filepath, sizeof(filepath));
    if (rc != 0) {
        nlines = 1; nlinks = 0;
        memset(&lines[0], 0, sizeof(VLine));
        snprintf(lines[0].text, sizeof(lines[0].text), "Could not load %s", cur_url);
        snprintf(status, sizeof(status), "Load failed (network / certificate / DNS). Check network and retry.");
        return;
    }
    FILE *f = fopen(filepath, "rb");
    if (!f) { snprintf(status, sizeof(status), "Cannot open downloaded file"); return; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) sz = 0;
    if (sz > 2 * 1024 * 1024) sz = 2 * 1024 * 1024;
    char *buf = (char *)malloc((size_t)sz + 1);
    size_t rd = buf ? fread(buf, 1, (size_t)sz, f) : 0;
    fclose(f);
    if (!buf) { snprintf(status, sizeof(status), "Out of memory"); return; }
    buf[rd] = 0;
    page_bytes = (long)rd;
    parse_html(buf, rd);
    free(buf);
    snprintf(status, sizeof(status), "%ld bytes - %d lines - %d links - %s", page_bytes, nlines, nlinks,
             page_title[0] ? page_title : cur_url);
}

/* ---------------- UI ---------------- */
static void toolbar_btn(int i, int *x, int *y, int *w, int *h) {
    *y = 8; *h = 24; *w = 30;
    *x = 8 + i * 36;
}
static void render(void) {
    int W = ui.w, H = ui.h;
    ui_clear(&ui, page_bg);
    ui_fill(&ui, 0, 0, W, 40, UI_BAR);
    ui_fill(&ui, 0, 40, W, 1, UI_ACCENT);
    const char *tb[3] = { "<", ">", "R" };
    for (int i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        toolbar_btn(i, &bx, &by, &bw, &bh);
        ui_fill(&ui, bx, by, bw, bh, 0x22305f);
        ui_text(&ui, bx + 11, by + 4, UI_TEXT, tb[i]);
    }
    int ax = 8 + 3 * 36, aw = W - ax - 14;
    ui_fill(&ui, ax, 6, aw, 28, editing ? 0x0e1430 : 0x141d40);
    ui_fill(&ui, ax, 6, aw, 1, editing ? UI_CYAN : 0x2c3f86);
    const char *shown = editing ? editbuf : cur_url;
    int maxc = (aw - 12) / 8;
    if (maxc < 1) maxc = 1;
    if (editing) {
        int l = (int)strlen(shown);
        fit_at(ax + 6, 12, UI_TEXT, l > maxc ? shown + (l - maxc) : shown, aw - 12);
    } else {
        fit_at(ax + 6, 12, cur_url[0] ? UI_TEXT : UI_MUTED, shown[0] ? shown : "Address or search...", aw - 12);
    }
    int ctop = content_y0, cbot = H - 24;
    int vis = (cbot - ctop) / 16;
    if (vis < 1) vis = 1;
    if (scroll_y > nlines - vis) scroll_y = nlines - vis;
    if (scroll_y < 0) scroll_y = 0;
    nhits = 0;
    for (int i = 0; i < vis && scroll_y + i < nlines; i++) {
        VLine *l = &lines[scroll_y + i];
        int y = ctop + i * 16;
        if (l->img) {
            if (l->has_bg) ui_fill(&ui, 0, y, W, 16, l->bg);
            int tw = (int)l->ncells * 8;
            int xo = 8;
            if (l->align == 1) xo = (W - tw) / 2; else if (l->align == 2) xo = W - 16 - tw;
            if (xo < 4) xo = 4;
            for (int cx = 0; cx < l->ncells; cx++)
                ui_fill(&ui, xo + cx * 8, y, 8, 16, l->cells[cx]);
            continue;
        }
        if (!l->text[0]) {
            if (l->has_bg) ui_fill(&ui, 0, y, W, 16, l->bg);
            continue;
        }
        if (l->has_bg) ui_fill(&ui, 0, y - 1, W, 18, l->bg);
        unsigned int col = UI_TEXT;
        if (l->heading) col = UI_CYAN;
        else if (l->link <= -1000) col = 0x5ee39a;
        else if (l->link <= -2) col = 0xffb347;
        else if (l->link >= 0) col = 0x7fb8ff;
        if (l->has_fg) col = l->fg;
        int tx = 8, tw2 = (int)strlen(l->text) * 8;
        if (l->align == 1) tx = (W - tw2) / 2; else if (l->align == 2) tx = W - 16 - tw2;
        if (tx < 6) tx = 6;
        fit_at(tx, y, col, l->text, W - 24 - (tx - 8));
        if ((l->link >= 0 || l->link <= -2) && nhits < MAX_HITS) {
            int tw = (int)strlen(l->text) * 8;
            if (tw > W - 24) tw = W - 24;
            hits[nhits].y0 = y - 2; hits[nhits].y1 = y + 16; hits[nhits].x0 = 4; hits[nhits].x1 = 8 + tw + 4;
            hits[nhits].link = l->link;
            nhits++;
        }
    }
    if (nlines > vis) {
        int track = cbot - ctop - 8;
        int th = track * vis / nlines;
        if (th < 20) th = 20;
        int ty = ctop + 4 + (track - th) * scroll_y / (nlines - vis);
        ui_fill(&ui, W - 8, ctop + 4, 4, track, 0x1b2450);
        ui_fill(&ui, W - 8, ty, 4, th, UI_CYAN);
    }
    ui_fill(&ui, 0, H - 24, W, 24, 0x0e1430);
    ui_fill(&ui, 0, H - 24, W, 1, 0x24346e);
    char st[260];
    if (nlines > vis) snprintf(st, sizeof(st), "%.120s  [%d-%d/%d]", status, scroll_y + 1, scroll_y + vis > nlines ? nlines : scroll_y + vis, nlines);
    else snprintf(st, sizeof(st), "%.150s", status);
    fit_at(8, H - 19, UI_MUTED, st, W - 16);
    ui_present(&ui);
}

static void navigate(const char *u) {
    editing = 0;
    load_url(u);
    render();
}

static void submit_form(void) {
    if (!g_action[0]) return;
    char u[400];
    size_t k = (size_t)snprintf(u, sizeof(u), "%s", g_action);
    for (int i = 0; i < nfields && k + 160 < sizeof(u); i++) {
        k += (size_t)snprintf(u + k, sizeof(u) - k, "%s%s=%s", strchr(g_action, '?') ? (i == 0 && g_action[strlen(g_action)-1] == '?' ? "" : "&") : (i == 0 ? "?" : "&"), fields[i].name, fields[i].val);
    }
    navigate(u);
}
static void click(int x, int y) {
    int W = ui.w, H = ui.h;
    if (y < 40) {
        for (int i = 0; i < 3; i++) {
            int bx, by, bw, bh;
            toolbar_btn(i, &bx, &by, &bw, &bh);
            if (x >= bx && x < bx + bw && y >= by && y < by + bh) {
                if (i == 0 && hpos > 0) { hpos--; snprintf(cur_url, sizeof(cur_url), "%s", hist[hpos]); editing = 0; load_url(cur_url); }
                else if (i == 1 && hpos + 1 < nhist) { hpos++; snprintf(cur_url, sizeof(cur_url), "%s", hist[hpos]); editing = 0; load_url(cur_url); }
                else if (i == 2 && cur_url[0]) load_url(cur_url);
                return;
            }
        }
        if (x >= 8 + 3 * 36) {
            editing = 1;
            edit_field = -1;
            snprintf(editbuf, sizeof(editbuf), "%s", cur_url);
            return;
        }
    }
    for (int i = 0; i < nhits; i++) {
        if (y >= hits[i].y0 && y < hits[i].y1 && x >= hits[i].x0 && x < hits[i].x1) {
            if (hits[i].link <= -2) {
                edit_field = -2 - hits[i].link;
                if (edit_field >= 0 && edit_field < nfields) {
                    editing = 1;
                    snprintf(editbuf, sizeof(editbuf), "%s", fields[edit_field].val);
                }
                return;
            }
            if (hits[i].link <= -1000) { submit_form(); return; }
            char u[260];
            snprintf(u, sizeof(u), "%s", links[hits[i].link]);
            navigate(u);
            return;
        }
    }
    if (x >= W - 12) {
        if (y < (content_y0 + H - 24) / 2) scroll_y -= 6; else scroll_y += 6;
        if (scroll_y < 0) scroll_y = 0;
    }
}

int main(int argc, char **argv) {
    if (ui_open(&ui, "Aether Browser", 760, 540) < 0) return 1;
    bm_load();
    if (argc >= 2 && argv[1][0] && strncmp(argv[1], "aet", 3) != 0) {
        load_url(argv[1]);
    } else {
        build_start_page();
    }
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 180)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type == AGP_EV_RESIZE) { render(); continue; }
        if (ev.type == AGP_EV_KEY) {
            int k = ev.v[0];
            if (editing) {
                if (k == AGP_KEY_ESC) { editing = 0; }
                else if (k == AGP_KEY_ENTER) {
                    if (edit_field >= 0 && edit_field < nfields) {
                        snprintf(fields[edit_field].val, sizeof(fields[0].val), "%s", editbuf);
                        edit_field = -1;
                        editing = 0;
                        if (g_action[0]) submit_form();
                    } else {
                        char u[220];
                        snprintf(u, sizeof(u), "%s", editbuf);
                        editing = 0;
                        if (u[0]) navigate(u);
                    }
                } else if (k == AGP_KEY_BACKSPACE) {
                    size_t l = strlen(editbuf);
                    if (l > 0) editbuf[l - 1] = 0;
                } else if (k >= 32 && k < 127) {
                    size_t l = strlen(editbuf);
                    if (l < sizeof(editbuf) - 2) { editbuf[l] = (char)k; editbuf[l + 1] = 0; }
                }
            } else {
                if (k == AGP_KEY_ESC) break;
                else if (k == AGP_KEY_DOWN) scroll_y += 3;
                else if (k == AGP_KEY_UP) scroll_y -= 3;
                else if (k == AGP_KEY_BACKSPACE) { if (hpos > 0) { hpos--; snprintf(cur_url, sizeof(cur_url), "%s", hist[hpos]); load_url(cur_url); } }
                else if (k == 'l' || k == 'L') { editing = 1; edit_field = -1; snprintf(editbuf, sizeof(editbuf), "%s", cur_url); }
                else if (k == 'r' || k == 'R') { if (cur_url[0]) load_url(cur_url); }
                else if (k == 'b' || k == 'B') { if (cur_url[0]) { bm_add(cur_url); snprintf(status, sizeof(status), "Bookmarked: %.120s", cur_url); } }
                else if (k == 'h' || k == 'H') { cur_url[0] = 0; build_start_page(); scroll_y = 0; snprintf(status, sizeof(status), "Home - %d bookmarks", nbmarks); }
                if (scroll_y < 0) scroll_y = 0;
            }
        } else if (ev.type == AGP_EV_MOUSE_DOWN) {
            click(ev.v[0], ev.v[1]);
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
