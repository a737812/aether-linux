p='/sandbox/workspace/aether/system/aurora/aurora-browser.c'
s=open(p).read()

g_old='static int content_y0 = 46;\n'
g_new=g_old+'''static char bmarks[24][240];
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
        while (l > 0 && (line[l - 1] == '\\n' || line[l - 1] == '\\r')) line[--l] = 0;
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
    if (f) { fprintf(f, "%s\\n", u); fclose(f); }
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
'''
assert g_old in s; s=s.replace(g_old,g_new,1)

st_old='''    } else {
        nlines = 1;
        nlinks = 0;
        memset(&lines[0], 0, sizeof(VLine));
        snprintf(lines[0].text, sizeof(lines[0].text), "Aether Browser");
    }'''
st_new='''    } else {
        build_start_page();
    }'''
assert st_old in s; s=s.replace(st_old,st_new,1)

in_old='''    if (ui_open(&ui, "Aether Browser", 760, 540) < 0) return 1;'''
in_new='''    if (ui_open(&ui, "Aether Browser", 760, 540) < 0) return 1;
    bm_load();'''
assert in_old in s; s=s.replace(in_old,in_new,1)

k_old='''                else if (k == 'r' || k == 'R') { if (cur_url[0]) load_url(cur_url); }'''
k_new='''                else if (k == 'r' || k == 'R') { if (cur_url[0]) load_url(cur_url); }
                else if (k == 'b' || k == 'B') { if (cur_url[0]) { bm_add(cur_url); snprintf(status, sizeof(status), "Bookmarked: %.120s", cur_url); } }
                else if (k == 'h' || k == 'H') { cur_url[0] = 0; build_start_page(); scroll_y = 0; snprintf(status, sizeof(status), "Home - %d bookmarks", nbmarks); }'''
assert k_old in s; s=s.replace(k_old,k_new,1)
open(p,'w').write(s)
print('browser patched')
