p='/sandbox/workspace/aether/system/aurora/aurora-desktop.c'
s=open(p).read()

# 1 globals
a='static int g_dnd = 0;\n'
assert a in s
s=s.replace(a, a+'static int g_lock_enabled = 0, locked = 0;\nstatic int osk_open = 0, osk_shift = 0, osk_sym = 0;\nstatic void draw_lock(unsigned int *s);\nstatic void draw_osk(unsigned int *s);\nstatic int osk_click(int x, int y);\n', 1)

# 2 conf
a='        else if (strcmp(k, "dnd") == 0) g_dnd = atoi(v) ? 1 : 0;\n'
assert a in s
s=s.replace(a, a+'        else if (strcmp(k, "lock") == 0) g_lock_enabled = atoi(v) ? 1 : 0;\n', 1)

# 3 main init
a='    setup_mobile();\n'
assert a in s
s=s.replace(a, a+'    if (getenv("AURORA_LOCK_DEMO")) locked = 1;\n    else if (g_lock_enabled && !demo_mode) locked = 1;\n', 1)

# 4 key_press
a='static void key_press(int ch) {\n    if (ch == 1010) { take_screenshot(); return; }\n'
assert a in s
s=s.replace(a, 'static void key_press(int ch) {\n    if (locked) { if (ch == AGP_KEY_ENTER || ch == \' \' || ch == AGP_KEY_ESC) locked = 0; return; }\n    if (ch == 1010) { take_screenshot(); return; }\n', 1)

# 5 mouse down intercept
a='    if (type == 1) { /* down */\n        if (pp_open) { perm_prompt_click(mx, my); return; }\n'
assert a in s
s=s.replace(a, '    if (type == 1) { /* down */\n        if (locked) { locked = 0; return; }\n        if (mobile && osk_open && osk_click(mx, my)) return;\n        if (pp_open) { perm_prompt_click(mx, my); return; }\n', 1)

# 6 status bar keyboard button
a='''            if (my < STATUS_H) {
                gdown = 0;
                if (mx >= SW - 100) { qs_open = !qs_open; return; }
                nav_home();
                return;
            }'''
assert a in s
s=s.replace(a, '''            if (my < STATUS_H) {
                gdown = 0;
                if (mx >= SW - 100) { qs_open = !qs_open; return; }
                if (mx >= SW - 128 && mx < SW - 102) { osk_open = !osk_open; return; }
                nav_home();
                return;
            }''', 1)

# 7 nav_back
a='''static void nav_back(void) {
    if (recents_open) { recents_open = 0; return; }
'''
assert a in s
s=s.replace(a, '''static void nav_back(void) {
    if (locked) { locked = 0; return; }
    if (osk_open) { osk_open = 0; return; }
    if (recents_open) { recents_open = 0; return; }
''', 1)

# 8 chrome icon + title clip
a='    if (SW > 200) text_draw_clip(s, SW, SH, 66, 5, C_MUTED, ttl, SW - 66 - 58);\n'
assert a in s
s=s.replace(a, '''    if (SW > 200) text_draw_clip(s, SW, SH, 66, 5, C_MUTED, ttl, SW - 66 - 86);
    /* soft keyboard toggle button */
    fill_rect(s, SW, SH, SW - 124, 6, 18, 14, osk_open ? C_CYAN : 0x2a3766);
    for (int kx = 0; kx < 3; kx++) fill_rect(s, SW, SH, SW - 120 + kx * 5, 9, 3, 3, 0x0a1024);
    fill_rect(s, SW, SH, SW - 120, 14, 10, 2, 0x0a1024);
''', 1)

# 9 functions before render
a='static void render(void) {\n'
assert a in s
funcs = r'''/* ---------------- lock screen + soft keyboard ---------------- */
static void big_text(unsigned int *dst, int dw, int dh, int x, int y, unsigned int color, const char *str, int sc) {
    for (; *str; str++, x += 8 * sc) {
        unsigned char c = (unsigned char)*str;
        if (c < 32 || c > 127) c = '?';
        const unsigned char *g = font8x16[c - 32];
        for (int row = 0; row < 16; row++) {
            unsigned char bits = g[row];
            if (!bits) continue;
            for (int col = 0; col < 8; col++) if (bits & (0x80 >> col)) {
                for (int sy = 0; sy < sc; sy++) {
                    int py = y + row * sc + sy;
                    if (py < 0 || py >= dh) continue;
                    for (int sx = 0; sx < sc; sx++) {
                        int px = x + col * sc + sx;
                        if (px >= 0 && px < dw) dst[(long)py * dw + px] = color;
                    }
                }
            }
        }
    }
}
static void draw_lock(unsigned int *s) {
    for (int y = 0; y < SH; y += 2) {
        unsigned int c = lerp_color(0x070b18, 0x101c40, y * 255 / SH, 255);
        fill_rect(s, SW, SH, 0, y, SW, 2, c);
    }
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char ck[16];
    snprintf(ck, sizeof(ck), "%02d:%02d", tm->tm_hour, tm->tm_min);
    static const char *wd[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *mo[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    char dt[40];
    snprintf(dt, sizeof(dt), "%s %s %d", wd[tm->tm_wday % 7], mo[tm->tm_mon % 12], tm->tm_mday);
    int sc = (SW < 600) ? 5 : 6;
    int cw = 5 * 8 * sc, cx = (SW - cw) / 2, cy = SH / 3 - 30;
    big_text(s, SW, SH, cx, cy, C_TEXT, ck, sc);
    text_draw(s, SW, SH, (SW - text_w(dt)) / 2, cy + 16 * sc + 18, C_CYAN, dt);
    /* padlock icon */
    int lx = SW / 2 - 14, ly = cy + 16 * sc + 54;
    fill_rect(s, SW, SH, lx, ly + 14, 28, 22, C_TEXT);
    fill_rect(s, SW, SH, lx + 5, ly, 4, 16, C_TEXT);
    fill_rect(s, SW, SH, lx + 19, ly, 4, 16, C_TEXT);
    fill_rect(s, SW, SH, lx + 5, ly, 18, 4, C_TEXT);
    fill_rect(s, SW, SH, lx + 12, ly + 22, 4, 8, 0x070b18);
    const char *hint = "Tap or press Enter to unlock";
    text_draw(s, SW, SH, (SW - text_w(hint)) / 2, SH - 64, C_MUTED, hint);
}
static const char *osk_abc[4][11] = {
    { "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", NULL },
    { "a", "s", "d", "f", "g", "h", "j", "k", "l", NULL, NULL },
    { "SH", "z", "x", "c", "v", "b", "n", "m", "BK", NULL, NULL },
    { "NUM", "SP", "EN", "HIDE", NULL, NULL, NULL, NULL, NULL, NULL, NULL },
};
static const char *osk_symrows[4][11] = {
    { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", NULL },
    { "-", "_", "=", "+", "/", ":", ";", "(", ")", "\"", NULL },
    { "SH", "@", "#", "$", "%", "&", "*", "!", "?", "BK" },
    { "ABC", "SP", "EN", "HIDE", NULL, NULL, NULL, NULL, NULL, NULL, NULL },
};
static int osk_top(void) { return SH - (nav_buttons ? NAV_H : 24) - 180; }
static const char *osk_lab(int r, int c) {
    const char *lab = (osk_sym ? osk_symrows : osk_abc)[r][c];
    return lab;
}
static int osk_rcnt(int r) {
    int cnt = 0;
    while ((osk_sym ? osk_symrows : osk_abc)[r][cnt]) cnt++;
    return cnt;
}
static void osk_key_text(const char *lab, char *out, size_t osz, unsigned int *bg) {
    *bg = 0x22305f;
    if (strcmp(lab, "SH") == 0) { *bg = osk_shift ? C_CYAN : 0x1b2450; snprintf(out, osz, "SFT"); }
    else if (strcmp(lab, "BK") == 0) { *bg = 0x1b2450; snprintf(out, osz, "DEL"); }
    else if (strcmp(lab, "NUM") == 0) { *bg = 0x1b2450; snprintf(out, osz, "?123"); }
    else if (strcmp(lab, "ABC") == 0) { *bg = 0x1b2450; snprintf(out, osz, "ABC"); }
    else if (strcmp(lab, "SP") == 0) { snprintf(out, osz, "Space"); }
    else if (strcmp(lab, "EN") == 0) { *bg = 0x1f6b46; snprintf(out, osz, "Enter"); }
    else if (strcmp(lab, "HIDE") == 0) { *bg = 0x5a2536; snprintf(out, osz, "Hide"); }
    else if (osk_shift && strlen(lab) == 1 && lab[0] >= 'a' && lab[0] <= 'z') { out[0] = (char)(lab[0] - 32); out[1] = 0; }
    else snprintf(out, osz, "%s", lab);
}
static void draw_osk(unsigned int *s) {
    int y0 = osk_top();
    fill_rect(s, SW, SH, 0, y0, SW, SH - y0, 0x0a1024);
    fill_rect(s, SW, SH, 0, y0, SW, 1, 0x24346e);
    for (int r = 0; r < 4; r++) {
        int cnt = osk_rcnt(r);
        int kh = 40, kw = (SW - 8 - (cnt - 1) * 4) / cnt;
        int y = y0 + 4 + r * 44;
        for (int c = 0; c < cnt; c++) {
            int x = 4 + c * (kw + 4);
            unsigned int bg;
            char disp[16];
            osk_key_text(osk_lab(r, c), disp, sizeof(disp), &bg);
            fill_rect(s, SW, SH, x, y, kw, kh, bg);
            if (strcmp(osk_lab(r, c), "SH") == 0 && osk_shift) fill_rect(s, SW, SH, x, y, kw, 2, 0xffffff);
            int tw_ = text_w(disp);
            if (tw_ > kw - 2) { snprintf(disp, sizeof(disp), "%s", osk_lab(r, c)); tw_ = text_w(disp); }
            text_draw(s, SW, SH, x + (kw - tw_) / 2, y + (kh - 16) / 2, C_TEXT, disp);
        }
    }
}
static int osk_click(int x, int y) {
    int y0 = osk_top();
    if (y < y0) return 0;
    for (int r = 0; r < 4; r++) {
        int cnt = osk_rcnt(r);
        int kh = 40, kw = (SW - 8 - (cnt - 1) * 4) / cnt;
        int ky = y0 + 4 + r * 44;
        if (y < ky || y >= ky + kh) continue;
        for (int c = 0; c < cnt; c++) {
            int kx = 4 + c * (kw + 4);
            if (x < kx || x >= kx + kw) continue;
            const char *lab = osk_lab(r, c);
            if (strcmp(lab, "SH") == 0) osk_shift = !osk_shift;
            else if (strcmp(lab, "BK") == 0) key_press(AGP_KEY_BACKSPACE);
            else if (strcmp(lab, "NUM") == 0) osk_sym = 1;
            else if (strcmp(lab, "ABC") == 0) osk_sym = 0;
            else if (strcmp(lab, "SP") == 0) key_press(' ');
            else if (strcmp(lab, "EN") == 0) key_press(AGP_KEY_ENTER);
            else if (strcmp(lab, "HIDE") == 0) osk_open = 0;
            else {
                char ch = lab[0];
                if (osk_shift && ch >= 'a' && ch <= 'z') { ch = (char)(ch - 32); osk_shift = 0; }
                key_press(ch);
            }
            return 1;
        }
    }
    return 1;
}

'''
s=s.replace(a, funcs+a, 1)

# 10 render hooks
a='    /* pointer */\n'
assert a in s
s=s.replace(a, '    if (mobile && osk_open && !locked) draw_osk(screen);\n    if (locked) draw_lock(screen);\n    /* pointer */\n', 1)

# 11 main demo env
a='    if (getenv("AURORA_QS")) qs_open = 1;\n'
assert a in s
s=s.replace(a, a+'    if (getenv("AURORA_DEMO_OSK")) osk_open = 1;\n    if (getenv("AURORA_DEMO_LOCK")) locked = 1;\n', 1)

open(p,'w').write(s)
print('desktop patched')
