p='/sandbox/workspace/aether/system/aurora/aurora-desktop.c'
s=open(p).read()

# 1. globals + prototypes near folder globals
a='static void merge_folder(int a_tile, int b_tile);\n'
assert a in s
s=s.replace(a, a+'''static int renaming = 0;
static char rename_buf[24];
static int rec_on = 0, rec_frame = 0;
static char rec_dir[200];
static long long rec_last = 0;
static int flp_armed = 0, flp_mem = -1, flp_moved = 0, flp_x0 = 0, flp_y0 = 0;
static long long flp_t0 = 0;
static int folder_app_at(int x, int y);
static void rec_toggle(void);
static void rec_tick(void);
''', 1)

# 2. key2ascii F11 -> 1011
a='    case KEY_F12: return 1010;\n'
assert a in s
s=s.replace(a, a+'    case KEY_F11: return 1011;\n', 1)

# 3. key_press: record toggle + rename editing
a='    if (ch == 1010) { take_screenshot(); return; }\n'
assert a in s
s=s.replace(a, a+'''    if (ch == 1011) { rec_toggle(); return; }
    if (launcher_open && folder_open >= 0 && renaming) {
        if (ch == AGP_KEY_ESC) { renaming = 0; }
        else if (ch == AGP_KEY_ENTER) {
            size_t l = strlen(rename_buf);
            while (l > 0 && rename_buf[l - 1] == ' ') rename_buf[--l] = 0;
            snprintf(folder_name[folder_open], sizeof(folder_name[folder_open]), "%s", rename_buf[0] ? rename_buf : "Folder");
            renaming = 0;
            folders_save();
            notify("Folder renamed");
        } else if (ch == AGP_KEY_BACKSPACE) {
            size_t l = strlen(rename_buf);
            if (l > 0) rename_buf[l - 1] = 0;
        } else if (ch >= 32 && ch < 127) {
            size_t l = strlen(rename_buf);
            if (l < sizeof(rename_buf) - 2) { rename_buf[l] = (char)ch; rename_buf[l + 1] = 0; }
        }
        return;
    }
''', 1)

# 4. folder view buttons + rename display
old='''    text_draw(s, SW, SH, bx + 14, by + 12, C_CYAN, folder_name[folder_open][0] ? folder_name[folder_open] : "Folder");'''
new='''    if (renaming) {
        char rb[40];
        snprintf(rb, sizeof(rb), "Rename: %s_", rename_buf);
        text_draw(s, SW, SH, bx + 14, by + 12, C_CYAN, rb);
    } else {
        text_draw(s, SW, SH, bx + 14, by + 12, C_CYAN, folder_name[folder_open][0] ? folder_name[folder_open] : "Folder");
    }'''
assert old in s; s=s.replace(old,new,1)
old='''    fill_rect(s, SW, SH, bx + 14, by + bh - 32, 92, 24, 0x5a2536);
    text_draw(s, SW, SH, bx + 26, by + bh - 28, C_TEXT, "Ungroup");
    fill_rect(s, SW, SH, bx + bw - 106, by + bh - 32, 92, 24, 0x22305f);
    text_draw(s, SW, SH, bx + bw - 94, by + bh - 28, C_TEXT, "Close");'''
new='''    fill_rect(s, SW, SH, bx + 14, by + bh - 32, 92, 24, 0x5a2536);
    text_draw(s, SW, SH, bx + 26, by + bh - 28, C_TEXT, "Ungroup");
    fill_rect(s, SW, SH, bx + bw / 2 - 46, by + bh - 32, 92, 24, 0x22305f);
    text_draw(s, SW, SH, bx + bw / 2 - 34, by + bh - 28, C_TEXT, "Rename");
    fill_rect(s, SW, SH, bx + bw - 106, by + bh - 32, 92, 24, 0x22305f);
    text_draw(s, SW, SH, bx + bw - 94, by + bh - 28, C_TEXT, "Close");'''
assert old in s; s=s.replace(old,new,1)

# 5. folder_click buttons
old='''    if (y >= by + bh - 36 && y < by + bh - 4) {
        if (x >= bx + 10 && x < bx + 110) { /* Ungroup */'''
new='''    if (renaming) return 1;
    if (y >= by + bh - 36 && y < by + bh - 4) {
        if (x >= bx + bw / 2 - 50 && x < bx + bw / 2 + 50) { /* Rename */
            renaming = 1;
            snprintf(rename_buf, sizeof(rename_buf), "%s", folder_name[folder_open][0] ? folder_name[folder_open] : "Folder");
            return 1;
        }
        if (x >= bx + 10 && x < bx + 110) { /* Ungroup */'''
assert old in s; s=s.replace(old,new,1)

# 6. folder_app_at helper before folder_click
old='''static int folder_click(int x, int y) {'''
new='''static int folder_app_at(int x, int y) {
    if (folder_open < 0) return -1;
    int bx, by, bw, bh;
    folder_view_geom(&bx, &by, &bw, &bh);
    int cols = (SW < 560) ? 2 : 3;
    int tw = (SW < 560) ? 104 : 118;
    int th = tw + 16;
    int gap = 10;
    for (int i = 0; i < folder_mcnt; i++) {
        int tx = bx + 14 + (i % cols) * (tw + gap);
        int ty = by + 42 + (i / cols) * (th + gap);
        if (ty + th > by + bh - 44) break;
        if (x >= tx && x < tx + tw && y >= ty && y < ty + th) return i;
    }
    return -1;
}
static int folder_click(int x, int y) {'''
assert old in s; s=s.replace(old,new,1)

# 7. mouse move: flp_moved tracking
old='''        if (lp_armed && !lp_moved) {
            int dx = mx - lp_x0, dy = my - lp_y0;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx + dy > 14) lp_moved = 1;
        }
'''
new='''        if (lp_armed && !lp_moved) {
            int dx = mx - lp_x0, dy = my - lp_y0;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx + dy > 14) lp_moved = 1;
        }
        if (flp_armed && !flp_moved) {
            int dx = mx - flp_x0, dy = my - flp_y0;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx + dy > 14) flp_moved = 1;
        }
'''
assert old in s; s=s.replace(old,new,1)

# 8. mouse down in folder: arm long-press remove
old='''        if (launcher_open) {
            if (folder_open >= 0) { folder_click(mx, my); return; }'''
new='''        if (launcher_open) {
            if (folder_open >= 0) {
                if (renaming) return;
                int fi = folder_app_at(mx, my);
                if (fi >= 0) {
                    flp_armed = 1; flp_mem = fi; flp_moved = 0; flp_x0 = mx; flp_y0 = my; flp_t0 = now_ms();
                    return;
                }
                folder_click(mx, my);
                return;
            }'''
assert old in s; s=s.replace(old,new,1)

# 9. mouse up: folder long-press remove / tap
old='''    } else if (type == 2) { /* up */
        if (lp_armed) {'''
new='''    } else if (type == 2) { /* up */
        if (flp_armed) {
            int fi = flp_mem, moved = flp_moved;
            long long dur = now_ms() - flp_t0;
            flp_armed = 0;
            if (!moved && folder_open >= 0 && fi >= 0 && fi < folder_mcnt) {
                if (dur >= 550) {
                    int ai = folder_mem[fi];
                    if (ai >= 0 && ai < napps) {
                        app_folder[ai] = -1;
                        folders_save();
                        build_tiles();
                        notify("Removed from folder");
                    }
                } else {
                    folder_click(mx, my);
                }
            }
            return;
        }
        if (lp_armed) {'''
assert old in s; s=s.replace(old,new,1)

# 10. recording functions before render
old='''static void render(void) {
    memcpy(screen, bg, (size_t)SW * SH * 4);'''
new='''static void rec_toggle(void) {
    if (rec_on) { rec_on = 0; notify("Recording stopped"); return; }
    const char *home = getenv("HOME");
    if (!home || !*home) home = "/home/aether";
    time_t now = time(NULL);
    snprintf(rec_dir, sizeof(rec_dir), "%s/Videos/aether-rec-%ld", home, (long)now);
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s' 2>/dev/null", rec_dir);
    int r = system(cmd); (void)r;
    rec_frame = 0; rec_last = 0; rec_on = 1;
    notify("Recording started (F11 to stop) -> ~/Videos");
}
static void rec_tick(void) {
    if (!rec_on) return;
    long long now = now_ms();
    if (now - rec_last < 250) return;
    if (rec_frame >= 600) { rec_on = 0; notify("Recording complete (600 frames)"); return; }
    rec_last = now;
    char p[300];
    snprintf(p, sizeof(p), "%s/f%05d.ppm", rec_dir, rec_frame++);
    FILE *f = fopen(p, "wb");
    if (!f) { rec_on = 0; return; }
    fprintf(f, "P6\\n%d %d\\n255\\n", SW, SH);
    for (int i = 0; i < SW * SH; i++) {
        unsigned int c = screen[i];
        unsigned char rgb[3] = { (unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void render(void) {
    memcpy(screen, bg, (size_t)SW * SH * 4);'''
assert old in s; s=s.replace(old,new,1)

# 11. main loop: rec tick
old='''        if (dirty) { render(); present(); }
        frame++;'''
new='''        if (dirty) { render(); present(); }
        if (rec_on && now_ms() - rec_last >= 250) { render(); present(); rec_tick(); }
        frame++;'''
assert old in s; s=s.replace(old,new,1)

open(p,'w').write(s)
print('desktop 2.0 ok')
