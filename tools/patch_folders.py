import re
p='/sandbox/workspace/aether/system/aurora/aurora-desktop.c'
s=open(p).read()

# A) globals + prototypes
A_old = 'static int lp_armed = 0, lp_idx = -1, lp_moved = 0;\nstatic int lp_x0 = 0, lp_y0 = 0; static long long lp_t0 = 0;\n'
A_new = A_old + '''
/* launcher folders (long-press / drag an app tile onto another tile) */
#define MAX_FOLDERS 8
typedef struct { int kind; int app; int folder; } LTile;
static int app_folder[MAX_APPS];
static char folder_name[MAX_FOLDERS][24];
static int folder_used[MAX_FOLDERS];
static int folder_open = -1;
static LTile tiles[MAX_APPS + MAX_FOLDERS];
static int ntiles = 0;
static int folder_mem[MAX_APPS];
static int folder_mcnt = 0;
static void folders_load(void);
static void folders_save(void);
static void build_tiles(void);
static void tile_rect(int i, int *x, int *y, int *w, int *h);
static void draw_folder_view(unsigned int *s);
static int folder_click(int x, int y);
static void merge_folder(int a_tile, int b_tile);
'''
assert A_old in s; s = s.replace(A_old, A_new, 1)

# B) reload_apps
B_old = 'static void reload_apps(void) { napps = 0; load_apps(); }'
B_new = 'static void reload_apps(void) { napps = 0; load_apps(); folders_load(); build_tiles(); }'
assert B_old in s; s = s.replace(B_old, B_new, 1)

# C) folder functions after launcher_tile_rect
C_anchor = '''    *x = x0 + (i % cols) * (tw + gap);
    *y = y0 + (i / cols) * (th + gap);
    *w = tw; *h = th;
}
'''
C_new = C_anchor + '''
static const char *folders_db_path(void) {
    const char *p = getenv("AETHER_FOLDERS");
    return (p && *p) ? p : "/var/lib/aet/folders.db";
}
static void folders_reset_mem(void) {
    for (int i = 0; i < MAX_APPS; i++) app_folder[i] = -1;
    for (int i = 0; i < MAX_FOLDERS; i++) { folder_used[i] = 0; folder_name[i][0] = 0; }
    folder_open = -1;
}
static int folder_member_count(int fid) {
    int c = 0;
    for (int i = 0; i < napps; i++) if (app_folder[i] == fid) c++;
    return c;
}
static void folders_load(void) {
    folders_reset_mem();
    FILE *f = fopen(folders_db_path(), "r");
    if (!f) return;
    char line[240];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == 'f' && line[1] == ' ') {
            int id; char nm[24];
            if (sscanf(line + 2, "%d %23s", &id, nm) == 2 && id >= 0 && id < MAX_FOLDERS) {
                folder_used[id] = 1;
                snprintf(folder_name[id], sizeof(folder_name[id]), "%s", nm);
            }
        } else if (line[0] == 'm' && line[1] == ' ') {
            int id; char nm[160];
            if (sscanf(line + 2, "%d %159[^\\n]", &id, nm) == 2 && id >= 0 && id < MAX_FOLDERS && folder_used[id]) {
                size_t l = strlen(nm);
                while (l > 0 && (nm[l - 1] == ' ' || nm[l - 1] == '\\r')) nm[--l] = 0;
                for (int i = 0; i < napps; i++)
                    if (app_folder[i] < 0 && strcmp(apps[i].name, nm) == 0) { app_folder[i] = id; break; }
            }
        }
    }
    fclose(f);
    for (int k = 0; k < MAX_FOLDERS; k++) if (folder_used[k] && folder_member_count(k) == 0) folder_used[k] = 0;
}
static void folders_save(void) {
    FILE *f = fopen(folders_db_path(), "w");
    if (!f) return;
    for (int k = 0; k < MAX_FOLDERS; k++) {
        if (!folder_used[k]) continue;
        fprintf(f, "f %d %s\\n", k, folder_name[k][0] ? folder_name[k] : "Folder");
        for (int i = 0; i < napps; i++)
            if (app_folder[i] == k) fprintf(f, "m %d %s\\n", k, apps[i].name);
    }
    fclose(f);
}
static void build_tiles(void) {
    ntiles = 0;
    for (int i = 0; i < napps && ntiles < MAX_APPS + MAX_FOLDERS; i++) {
        if (app_folder[i] >= 0 && app_folder[i] < MAX_FOLDERS && folder_used[app_folder[i]]) continue;
        tiles[ntiles].kind = 0; tiles[ntiles].app = i; tiles[ntiles].folder = -1; ntiles++;
    }
    for (int k = 0; k < MAX_FOLDERS && ntiles < MAX_APPS + MAX_FOLDERS; k++) {
        if (!folder_used[k]) continue;
        tiles[ntiles].kind = 1; tiles[ntiles].app = -1; tiles[ntiles].folder = k; ntiles++;
    }
}
static void tile_rect(int i, int *x, int *y, int *w, int *h) { launcher_tile_rect(i, x, y, w, h); }
static int tile_at(int px, int py) {
    for (int i = 0; i < ntiles; i++) {
        int tx, ty, tw, th;
        launcher_tile_rect(i, &tx, &ty, &tw, &th);
        if (px >= tx && px < tx + tw && py >= ty && py < ty + th) return i;
    }
    return -1;
}
static void merge_folder(int a_tile, int b_tile) {
    if (a_tile < 0 || b_tile < 0 || a_tile >= ntiles || b_tile >= ntiles || a_tile == b_tile) return;
    if (tiles[a_tile].kind != 0) return;
    int fid = -1;
    if (tiles[b_tile].kind == 1) fid = tiles[b_tile].folder;
    else {
        for (int k = 0; k < MAX_FOLDERS; k++) if (!folder_used[k]) { fid = k; break; }
        if (fid < 0) { notify("Too many folders (max 8)"); return; }
        folder_used[fid] = 1;
        snprintf(folder_name[fid], sizeof(folder_name[fid]), "Folder %d", fid + 1);
    }
    int ai = tiles[a_tile].app;
    app_folder[ai] = fid;
    if (tiles[b_tile].kind == 0) { app_folder[tiles[b_tile].app] = fid; }
    folders_save();
    build_tiles();
    notify("Folder created - tap to open");
}
static void folder_view_geom(int *bx, int *by, int *bw, int *bh) {
    folder_mcnt = 0;
    if (folder_open < 0 || folder_open >= MAX_FOLDERS) return;
    for (int i = 0; i < napps && folder_mcnt < MAX_APPS; i++)
        if (app_folder[i] == folder_open) folder_mem[folder_mcnt++] = i;
    int cols = (SW < 560) ? 2 : 3;
    int tw = (SW < 560) ? 104 : 118;
    int th = tw + 16;
    int gap = 10;
    int rows = (folder_mcnt + cols - 1) / cols; if (rows < 1) rows = 1;
    *bw = cols * tw + (cols - 1) * gap + 28;
    if (*bw > SW - 24) *bw = SW - 24;
    *bh = 44 + rows * (th + gap) + 46;
    if (*bh > SH - 80) *bh = SH - 80;
    *bx = (SW - *bw) / 2;
    *by = (SH - *bh) / 2 - 10;
    if (*by < 10) *by = 10;
}
static void draw_folder_view(unsigned int *s) {
    if (folder_open < 0) return;
    int bx, by, bw, bh;
    folder_view_geom(&bx, &by, &bw, &bh);
    fill_rect(s, SW, SH, 0, 0, SW, SH, 0x05081a);
    fill_rect(s, SW, SH, bx, by, bw, bh, 0x101a3e);
    fill_rect(s, SW, SH, bx, by, bw, 1, C_BLUE);
    fill_rect(s, SW, SH, bx, by + bh - 1, bw, 1, C_BLUE);
    fill_rect(s, SW, SH, bx, by, 1, bh, C_BLUE);
    fill_rect(s, SW, SH, bx + bw - 1, by, 1, bh, C_BLUE);
    text_draw(s, SW, SH, bx + 14, by + 12, C_CYAN, folder_name[folder_open][0] ? folder_name[folder_open] : "Folder");
    char cnt[32]; snprintf(cnt, sizeof(cnt), "%d apps", folder_mcnt);
    text_draw(s, SW, SH, bx + bw - 14 - text_w(cnt), by + 12, C_MUTED, cnt);
    int cols = (SW < 560) ? 2 : 3;
    int tw = (SW < 560) ? 104 : 118;
    int th = tw + 16;
    int gap = 10;
    for (int i = 0; i < folder_mcnt; i++) {
        int tx = bx + 14 + (i % cols) * (tw + gap);
        int ty = by + 42 + (i / cols) * (th + gap);
        if (ty + th > by + bh - 44) break;
        int ai = folder_mem[i];
        fill_rect(s, SW, SH, tx, ty, tw, th, 0x121c44);
        fill_rect(s, SW, SH, tx, ty, tw, 1, 0x2c3f86);
        fill_rect(s, SW, SH, tx, ty + th - 1, tw, 1, 0x2c3f86);
        unsigned int ic = tile_palette[ai % (int)(sizeof(tile_palette) / sizeof(tile_palette[0]))];
        int isz = 46;
        fill_rect(s, SW, SH, tx + (tw - isz) / 2, ty + 10, isz, isz, ic);
        char ini[2] = { apps[ai].name[0] ? apps[ai].name[0] : '?', 0 };
        text_draw(s, SW, SH, tx + (tw - 8) / 2, ty + 10 + (isz - 16) / 2, 0xffffff, ini);
        int nw_ = (int)strlen(apps[ai].name) * 8;
        if (nw_ > tw - 8) nw_ = tw - 8;
        if (nw_ < 0) nw_ = 0;
        text_draw_clip(s, SW, SH, tx + (tw - nw_) / 2, ty + 10 + isz + 6, C_TEXT, apps[ai].name, tw - 8);
    }
    fill_rect(s, SW, SH, bx + 14, by + bh - 32, 92, 24, 0x5a2536);
    text_draw(s, SW, SH, bx + 26, by + bh - 28, C_TEXT, "Ungroup");
    fill_rect(s, SW, SH, bx + bw - 106, by + bh - 32, 92, 24, 0x22305f);
    text_draw(s, SW, SH, bx + bw - 94, by + bh - 28, C_TEXT, "Close");
}
static int folder_click(int x, int y) {
    if (folder_open < 0) return 0;
    int bx, by, bw, bh;
    folder_view_geom(&bx, &by, &bw, &bh);
    if (x < bx || x >= bx + bw || y < by || y >= by + bh) { folder_open = -1; return 1; }
    if (y >= by + bh - 36 && y < by + bh - 4) {
        if (x >= bx + 10 && x < bx + 110) { /* Ungroup */
            for (int i = 0; i < napps; i++) if (app_folder[i] == folder_open) app_folder[i] = -1;
            folder_used[folder_open] = 0;
            folder_open = -1;
            folders_save();
            build_tiles();
            notify("Folder removed");
            return 1;
        }
        if (x >= bx + bw - 110 && x < bx + bw - 10) { folder_open = -1; return 1; }
    }
    int cols = (SW < 560) ? 2 : 3;
    int tw = (SW < 560) ? 104 : 118;
    int th = tw + 16;
    int gap = 10;
    for (int i = 0; i < folder_mcnt; i++) {
        int tx = bx + 14 + (i % cols) * (tw + gap);
        int ty = by + 42 + (i / cols) * (th + gap);
        if (ty + th > by + bh - 44) break;
        if (x >= tx && x < tx + tw && y >= ty && y < ty + th) {
            int ai = folder_mem[i];
            folder_open = -1;
            launcher_open = 0;
            launch_app_checked(apps[ai].name, apps[ai].exec, apps[ai].pkg);
            return 1;
        }
    }
    return 1;
}
'''
assert C_anchor in s; s = s.replace(C_anchor, C_new, 1)

# D) render launcher tiles + folder view
D_old = '''        for (int i = 0; i < napps; i++) {
            int tx, ty, tw, th;
            launcher_tile_rect(i, &tx, &ty, &tw, &th);
            fill_rect(screen, SW, SH, tx, ty, tw, th, 0x121c44);
            fill_rect(screen, SW, SH, tx, ty, tw, 1, 0x2c3f86);
            fill_rect(screen, SW, SH, tx, ty + th - 1, tw, 1, 0x2c3f86);
            unsigned int ic = tile_palette[i % (int)(sizeof(tile_palette) / sizeof(tile_palette[0]))];
            int isz = (tw < 74) ? 44 : 52;
            fill_rect(screen, SW, SH, tx + (tw - isz) / 2, ty + 14, isz, isz, ic);
            char ini[2] = { apps[i].name[0] ? apps[i].name[0] : '?', 0 };
            text_draw(screen, SW, SH, tx + (tw - 8) / 2, ty + 14 + (isz - 16) / 2, 0xffffff, ini);
            int nw_ = (int)strlen(apps[i].name) * 8;
            if (nw_ > tw - 8) nw_ = tw - 8;
            if (nw_ < 0) nw_ = 0;
            text_draw_clip(screen, SW, SH, tx + (tw - nw_) / 2, ty + 14 + isz + 6, C_TEXT, apps[i].name, tw - 8);
        }
    }'''
D_new = '''        for (int i = 0; i < ntiles; i++) {
            int tx, ty, tw, th;
            launcher_tile_rect(i, &tx, &ty, &tw, &th);
            fill_rect(screen, SW, SH, tx, ty, tw, th, 0x121c44);
            fill_rect(screen, SW, SH, tx, ty, tw, 1, 0x2c3f86);
            fill_rect(screen, SW, SH, tx, ty + th - 1, tw, 1, 0x2c3f86);
            if (tiles[i].kind == 1) {
                /* folder: 2x2 mini icons + name */
                int fid = tiles[i].folder;
                int isz = (tw < 82) ? 22 : 26;
                int bx0 = tx + (tw - (isz * 2 + 6)) / 2;
                int by0 = ty + 12;
                int k = 0;
                fill_rect(screen, SW, SH, bx0 - 4, by0 - 4, isz * 2 + 14, isz * 2 + 14, 0x1b2757);
                for (int a = 0; a < napps && k < 4; a++) {
                    if (app_folder[a] != fid) continue;
                    unsigned int ic = tile_palette[a % (int)(sizeof(tile_palette) / sizeof(tile_palette[0]))];
                    fill_rect(screen, SW, SH, bx0 + (k % 2) * (isz + 6), by0 + (k / 2) * (isz + 6), isz, isz, ic);
                    k++;
                }
                int isz2 = (tw < 74) ? 44 : 52;
                const char *nm = folder_name[fid][0] ? folder_name[fid] : "Folder";
                int nw_ = (int)strlen(nm) * 8;
                if (nw_ > tw - 8) nw_ = tw - 8;
                if (nw_ < 0) nw_ = 0;
                text_draw_clip(screen, SW, SH, tx + (tw - nw_) / 2, ty + 14 + isz2 + 6, C_CYAN, nm, tw - 8);
                (void)isz2;
            } else {
                int ai = tiles[i].app;
                unsigned int ic = tile_palette[ai % (int)(sizeof(tile_palette) / sizeof(tile_palette[0]))];
                int isz = (tw < 74) ? 44 : 52;
                fill_rect(screen, SW, SH, tx + (tw - isz) / 2, ty + 14, isz, isz, ic);
                char ini[2] = { apps[ai].name[0] ? apps[ai].name[0] : '?', 0 };
                text_draw(screen, SW, SH, tx + (tw - 8) / 2, ty + 14 + (isz - 16) / 2, 0xffffff, ini);
                int nw_ = (int)strlen(apps[ai].name) * 8;
                if (nw_ > tw - 8) nw_ = tw - 8;
                if (nw_ < 0) nw_ = 0;
                text_draw_clip(screen, SW, SH, tx + (tw - nw_) / 2, ty + 14 + isz + 6, C_TEXT, apps[ai].name, tw - 8);
            }
        }
        if (folder_open >= 0) draw_folder_view(screen);
    } else {
        folder_open = -1;
    }'''
assert D_old in s; s = s.replace(D_old, D_new, 1)

# E) mouse down launcher hit -> tiles + folder overlay
E_old = '''        if (launcher_open) {
            for (int i = 0; i < napps; i++) {
                int tx, ty, tw, th;
                launcher_tile_rect(i, &tx, &ty, &tw, &th);
                if (mx >= tx && mx < tx + tw && my >= ty && my < ty + th) {
                    /* press-and-hold opens the app menu; release = tap to launch */
                    lp_armed = 1; lp_idx = i; lp_moved = 0;
                    lp_x0 = mx; lp_y0 = my; lp_t0 = now_ms();
                    return;
                }
            }
            launcher_open = 0;
            return;
        }'''
E_new = '''        if (launcher_open) {
            if (folder_open >= 0) { folder_click(mx, my); return; }
            int ti = tile_at(mx, my);
            if (ti >= 0) {
                /* press-and-hold opens the app menu; drag onto another tile = folder; release = tap */
                lp_armed = 1; lp_idx = ti; lp_moved = 0;
                lp_x0 = mx; lp_y0 = my; lp_t0 = now_ms();
                return;
            }
            launcher_open = 0;
            folder_open = -1;
            return;
        }'''
assert E_old in s; s = s.replace(E_old, E_new, 1)

# F) mouse up handling
F_old = '''        if (lp_armed) {
            int idx = lp_idx, moved = lp_moved;
            lp_armed = 0;
            if (!moved && idx >= 0 && idx < napps) {
                launcher_open = 0;
                launch_app_checked(apps[idx].name, apps[idx].exec, apps[idx].pkg);
                return;
            }
            return;
        }'''
F_new = '''        if (lp_armed) {
            int idx = lp_idx, moved = lp_moved;
            lp_armed = 0;
            if (!moved && idx >= 0 && idx < ntiles) {
                if (tiles[idx].kind == 1) { folder_open = tiles[idx].folder; return; }
                int ai = tiles[idx].app;
                launcher_open = 0;
                folder_open = -1;
                launch_app_checked(apps[ai].name, apps[ai].exec, apps[ai].pkg);
                return;
            }
            if (moved && idx >= 0 && idx < ntiles && tiles[idx].kind == 0 && launcher_open) {
                int target = tile_at(mx, my);
                if (target >= 0 && target != idx) merge_folder(idx, target);
                return;
            }
            return;
        }'''
assert F_old in s; s = s.replace(F_old, F_new, 1)

# G) long-press timer -> tiles
G_old = '''        if (lp_armed && !lp_moved && lp_idx >= 0 && now_ms() - lp_t0 >= 550) {
            menu_open = 1; menu_idx = lp_idx; lp_armed = 0; dirty = 1;
        }'''
G_new = '''        if (lp_armed && !lp_moved && lp_idx >= 0 && now_ms() - lp_t0 >= 550) {
            if (lp_idx < ntiles && tiles[lp_idx].kind == 0) { menu_open = 1; menu_idx = tiles[lp_idx].app; }
            else if (lp_idx < ntiles && tiles[lp_idx].kind == 1) { folder_open = tiles[lp_idx].folder; }
            lp_armed = 0; dirty = 1;
        }'''
assert G_old in s; s = s.replace(G_old, G_new, 1)

# H) nav_back closes folder view first
H_old = '''static void nav_back(void) {
    if (recents_open) { recents_open = 0; return; }
    if (launcher_open) { launcher_open = 0; return; }'''
H_new = '''static void nav_back(void) {
    if (recents_open) { recents_open = 0; return; }
    if (folder_open >= 0) { folder_open = -1; return; }
    if (launcher_open) { launcher_open = 0; return; }'''
assert H_old in s; s = s.replace(H_old, H_new, 1)

# I) startup load_apps -> also folders_load + build_tiles
I_old = '\n    load_apps();\n'
assert s.count(I_old) >= 1
s = s.replace(I_old, '\n    load_apps();\n    folders_load();\n    build_tiles();\n', 1)

# J) ESC in launcher closes folder overlay first
J_old = '''    if (launcher_open) {
        if (ch == AGP_KEY_ESC) { launcher_open = 0; }
        return;
    }'''
J_new = '''    if (launcher_open) {
        if (ch == AGP_KEY_ESC) { if (folder_open >= 0) folder_open = -1; else launcher_open = 0; }
        return;
    }'''
assert J_old in s; s = s.replace(J_old, J_new, 1)

open(p,'w').write(s)
print('patched')
