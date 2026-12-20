p='/sandbox/workspace/aether/system/aurora/aurora-browser.c'
s=open(p).read()

# globals + prototypes
a='static char bmarks[24][240];\n'
assert a in s
s=s.replace('static int add_link(const char *u);\n'+a, 'static int add_link(const char *u);\n'+a+'''typedef struct { char name[40]; char val[120]; } Field;
static Field fields[16];
static int nfields = 0;
static int edit_field = -1;
static unsigned int page_bg = 0x121a36u;
static char g_action[260];
static int g_in_form = 0;
''', 1)

# fetch: add curl with cookie jar first
old='''    snprintf(cmd, sizeof(cmd),
        "if [ -f /etc/ssl/certs/ca-certificates.crt ]; then "
        "wget -q -T 15 -t 1 --ca-certificate=/etc/ssl/certs/ca-certificates.crt -O %s '%s' 2>/dev/null "
        "|| wget -q -T 15 -t 1 --no-check-certificate -O %s '%s' 2>/dev/null; "
        "else wget -q -T 15 -t 1 --no-check-certificate -O %s '%s' 2>/dev/null; fi "
        "|| curl -fsSL -k --connect-timeout 10 --max-time 20 -o %s '%s' 2>/dev/null",
        tmp, url, tmp, url, tmp, url, tmp, url);'''
new='''    snprintf(cmd, sizeof(cmd),
        "curl -fsSL -k -s --connect-timeout 10 --max-time 20 -c /tmp/aurora-browser.cookies -b /tmp/aurora-browser.cookies -o %s '%s' 2>/dev/null "
        "|| { if [ -f /etc/ssl/certs/ca-certificates.crt ]; then "
        "wget -q -T 15 -t 1 --ca-certificate=/etc/ssl/certs/ca-certificates.crt -O %s '%s' 2>/dev/null "
        "|| wget -q -T 15 -t 1 --no-check-certificate -O %s '%s' 2>/dev/null; "
        "else wget -q -T 15 -t 1 --no-check-certificate -O %s '%s' 2>/dev/null; fi; }",
        tmp, url, tmp, url, tmp, url, tmp, url);'''
assert old in s; s=s.replace(old,new,1)

# parse_html resets + css buffer
old='''static void parse_html(const char *html, size_t len) {
    nlines = 0; nlinks = 0;
    page_title[0] = 0;'''
new='''static unsigned int css_hex(const char *p) {
    while (*p && *p != '#') p++;
    if (*p == '#') return (unsigned int)strtoul(p + 1, NULL, 16) & 0xffffffu;
    return 0;
}
static void parse_css(const char *css) {
    const char *b = strstr(css, "body");
    if (!b) return;
    const char *ob = strchr(b, '{');
    const char *cb = ob ? strchr(ob, '}') : NULL;
    if (!ob || !cb) return;
    char block[256];
    size_t n = (size_t)(cb - ob - 1);
    if (n > 255) n = 255;
    memcpy(block, ob + 1, n);
    block[n] = 0;
    const char *bg = strstr(block, "background");
    if (bg) { unsigned int c = css_hex(bg); if (c) page_bg = c | 0xff000000u; }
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
    if (*q == '"' || *q == '\\'') quote = *q++;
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
    static char cssbuf[512];
    int csslen = 0;
    cssbuf[0] = 0;'''
assert old in s; s=s.replace(old,new,1)

# style capture: entering style resets buffer; while skip==2 append chars; closing style parses
old='''                if (closing && ((skip == 1 && strcmp(name, "script") == 0) || (skip == 2 && strcmp(name, "style") == 0))) skip = 0;
                continue;'''
new='''                if (closing && ((skip == 1 && strcmp(name, "script") == 0) || (skip == 2 && strcmp(name, "style") == 0))) {
                    if (skip == 2) parse_css(cssbuf);
                    skip = 0;
                }
                continue;'''
assert old in s; s=s.replace(old,new,1)
old='''                skip = strcmp(name, "style") == 0 ? 2 : 1;
                continue;'''
new='''                skip = strcmp(name, "style") == 0 ? 2 : 1;
                if (skip == 2) { csslen = 0; cssbuf[0] = 0; }
                continue;'''
assert old in s; s=s.replace(old,new,1)
old='''        if (skip) { i++; continue; }'''
new='''        if (skip) {
            if (skip == 2 && csslen < (int)sizeof(cssbuf) - 1) { cssbuf[csslen++] = c; cssbuf[csslen] = 0; }
            i++;
            continue;
        }'''
assert old in s; s=s.replace(old,new,1)

# body inline style + form + input handling before generic continue in tag processing
old='''            if (strcmp(name, "td") == 0 || strcmp(name, "th") == 0) {'''
new='''            if (strcmp(name, "body") == 0 && !closing) {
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
            if (strcmp(name, "td") == 0 || strcmp(name, "th") == 0) {'''
assert old in s; s=s.replace(old,new,1)

# render: background + field coloring + hit records
old='''    ui_clear(&ui, UI_BG);'''
assert old in s; s=s.replace(old,'    ui_clear(&ui, page_bg);',1)
old='''        if (l->heading) col = UI_CYAN;
        else if (l->link >= 0) col = 0x7fb8ff;
        fit_at(8, y, col, l->text, W - 24);
        if (l->link >= 0 && nhits < MAX_HITS) {'''
new='''        if (l->heading) col = UI_CYAN;
        else if (l->link <= -1000) col = 0x5ee39a;
        else if (l->link <= -2) col = 0xffb347;
        else if (l->link >= 0) col = 0x7fb8ff;
        fit_at(8, y, col, l->text, W - 24);
        if ((l->link >= 0 || l->link <= -2) && nhits < MAX_HITS) {'''
assert old in s; s=s.replace(old,new,1)

# click: fields + submit
old='''        if (y >= hits[i].y0 && y < hits[i].y1 && x >= hits[i].x0 && x < hits[i].x1) {
            char u[260];
            snprintf(u, sizeof(u), "%s", links[hits[i].link]);
            navigate(u);
            return;
        }'''
new='''        if (y >= hits[i].y0 && y < hits[i].y1 && x >= hits[i].x0 && x < hits[i].x1) {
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
        }'''
assert old in s; s=s.replace(old,new,1)

# submit_form function before click
old='''static void click(int x, int y) {'''
new='''static void submit_form(void) {
    if (!g_action[0]) return;
    char u[400];
    size_t k = (size_t)snprintf(u, sizeof(u), "%s", g_action);
    for (int i = 0; i < nfields && k + 160 < sizeof(u); i++) {
        k += (size_t)snprintf(u + k, sizeof(u) - k, "%s%s=%s", strchr(g_action, '?') ? (i == 0 && g_action[strlen(g_action)-1] == '?' ? "" : "&") : (i == 0 ? "?" : "&"), fields[i].name, fields[i].val);
    }
    navigate(u);
}
static void click(int x, int y) {'''
assert old in s; s=s.replace(old,new,1)

# address bar click resets edit_field
old='''        if (x >= 8 + 3 * 36) {
            editing = 1;
            snprintf(editbuf, sizeof(editbuf), "%s", cur_url);
            return;
        }'''
new='''        if (x >= 8 + 3 * 36) {
            editing = 1;
            edit_field = -1;
            snprintf(editbuf, sizeof(editbuf), "%s", cur_url);
            return;
        }'''
assert old in s; s=s.replace(old,new,1)

# editing enter: field save -> submit; also l key resets edit_field
old='''                else if (k == AGP_KEY_ENTER) {
                    char u[220];
                    snprintf(u, sizeof(u), "%s", editbuf);
                    editing = 0;
                    if (u[0]) navigate(u);
                }'''
new='''                else if (k == AGP_KEY_ENTER) {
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
                }'''
assert old in s; s=s.replace(old,new,1)
old='''                else if (k == 'l' || k == 'L') { editing = 1; snprintf(editbuf, sizeof(editbuf), "%s", cur_url); }'''
new='''                else if (k == 'l' || k == 'L') { editing = 1; edit_field = -1; snprintf(editbuf, sizeof(editbuf), "%s", cur_url); }'''
assert old in s; s=s.replace(old,new,1)

open(p,'w').write(s)
print('browser 2.0 ok')
