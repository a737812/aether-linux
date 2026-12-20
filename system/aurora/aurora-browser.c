/* aurora-browser — Aether Browser (self-developed, no third-party engine).
 * A text/structural HTML browser for the Aurora Desktop:
 *  - address bar (type a URL or a search phrase), back / forward / reload
 *  - fetches pages with wget/curl, parses HTML (tags, entities, <a href>, headings,
 *    lists, <img alt>, skips <script>/<style>), wraps text to the window width
 *  - clickable links, scrolling with keys or by clicking the scrollbar
 * Limitations (by design, v1): no CSS layout, no inline images, no JavaScript.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include "../common/ui.h"

#define MAX_LINES 2000
#define MAX_LINKS 128
#define MAX_HIST 32
#define LINE_CH 114

typedef struct { char text[LINE_CH + 2]; int link; int heading; } VLine;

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
        "if [ -f /etc/ssl/certs/ca-certificates.crt ]; then "
        "wget -q -T 15 -t 1 --ca-certificate=/etc/ssl/certs/ca-certificates.crt -O %s '%s' 2>/dev/null "
        "|| wget -q -T 15 -t 1 --no-check-certificate -O %s '%s' 2>/dev/null; "
        "else wget -q -T 15 -t 1 --no-check-certificate -O %s '%s' 2>/dev/null; fi "
        "|| curl -fsSL -k --connect-timeout 10 --max-time 20 -o %s '%s' 2>/dev/null",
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
        }
    } else if (nlines > 0 && lines[nlines - 1].text[0] != 0 && g_line_heading == 0 && g_line_link < 0) {
        /* blank line: at most one in a row */
        if (nlines < MAX_LINES) { memset(&lines[nlines], 0, sizeof(VLine)); nlines++; }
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

static void parse_html(const char *html, size_t len) {
    nlines = 0; nlinks = 0;
    page_title[0] = 0;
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
                if (closing && ((skip == 1 && strcmp(name, "script") == 0) || (skip == 2 && strcmp(name, "style") == 0))) skip = 0;
                continue;
            }
            if (!closing && (strcmp(name, "script") == 0 || strcmp(name, "style") == 0 || strcmp(name, "noscript") == 0)) {
                skip = strcmp(name, "style") == 0 ? 2 : 1;
                continue;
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
                char *ap = strstr(p, "alt=");
                char alt[80] = "image";
                if (ap) {
                    char *q = ap + 4;
                    if (*q == '"' || *q == '\'') {
                        char quote = *q++;
                        char *end = strchr(q, quote);
                        if (end && end - q < 60) { memcpy(alt, q, (size_t)(end - q)); alt[end - q] = 0; }
                    }
                }
                char ib[100];
                snprintf(ib, sizeof(ib), "[%s]", alt);
                put_text(ib);
                continue;
            }
            if (strcmp(name, "td") == 0 || strcmp(name, "th") == 0) {
                if (g_line_len > 0) g_pending_space = 1;
                continue;
            }
            continue;
        }
        if (skip) { i++; continue; }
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
    ui_clear(&ui, UI_BG);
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
        if (!l->text[0]) continue;
        int y = ctop + i * 16;
        unsigned int col = UI_TEXT;
        if (l->heading) col = UI_CYAN;
        else if (l->link >= 0) col = 0x7fb8ff;
        fit_at(8, y, col, l->text, W - 24);
        if (l->link >= 0 && nhits < MAX_HITS) {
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
            snprintf(editbuf, sizeof(editbuf), "%s", cur_url);
            return;
        }
    }
    for (int i = 0; i < nhits; i++) {
        if (y >= hits[i].y0 && y < hits[i].y1 && x >= hits[i].x0 && x < hits[i].x1) {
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
                    char u[220];
                    snprintf(u, sizeof(u), "%s", editbuf);
                    editing = 0;
                    if (u[0]) navigate(u);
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
                else if (k == 'l' || k == 'L') { editing = 1; snprintf(editbuf, sizeof(editbuf), "%s", cur_url); }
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
