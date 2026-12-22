/* aurora-desktop — Aurora Desktop compositor / window manager / panel / launcher
 * framebuffer (fbdev) based. Test mode: AURORA_FAKE=1 (memory framebuffer),
 * AURORA_SHOT=file.ppm (save screenshot after AURORA_DEMO frames), AURORA_DEMO=1
 * auto-launches an app for screenshots.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <poll.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <linux/fb.h>
#include <linux/input.h>
#include "../common/agp.h"
#include "../common/font8x16.h"
#include "../common/font16_cjk.h"
#include "../common/drm_min.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "../aet/sha256.h"
static int drm_fd = -1;
static unsigned int drm_fb_id = 0, drm_crtc_id = 0, drm_conn_id = 0;
static unsigned char *drm_map = NULL;
static int try_drm_display(void);
#define TITLE_H 24
#define PANEL_H 40
#define MAX_WIN 16
#define MAX_APPS 64
#define MAX_EVFDS 8

/* palette */
#define C_DEEP     0x0b1026
static unsigned int C_CYAN = 0x7df9ff;
#define C_BLUE     0x5b8cff
#define C_PURPLE   0xb66bff
#define C_TEXT     0xe8ecff
#define C_MUTED    0x8b96c8
#define C_PANEL    0x0e1533
#define C_WINBG    0x121a36
#define C_TITLE    0x1c2857
#define C_TITLE_IDLE 0x172045

typedef struct {
    int used;
    int fd;
    int x, y, w, h;       /* total window incl. title bar */
    int cw, ch;           /* content size */
    char title[64];
    unsigned int *surf;   /* cw*ch 0xRRGGBB */
    int minimized;
    int dirty;
    unsigned char rbuf[8192];
    int rlen;
    int created;
} Win;

typedef struct { char name[40]; char exec[200]; char pkg[64]; } App;

static int SW = 1024, SH = 768;
static unsigned int *screen = NULL;
static unsigned int *bg = NULL;
static unsigned char *fbmem = NULL;
static int fbfd = -1;
static int fb_bpp = 32, fb_line = 0, fb_size = 0;
static int fake = 0;
static const char *shot_path = NULL;
static int demo_mode = 0;

static Win wins[MAX_WIN];
static int nwin = 0;
static App apps[MAX_APPS];
static int napps = 0;
static int launcher_open = 0;
static int drag_win = -1, drag_dx = 0, drag_dy = 0;
static int mouse_win = -1, mouse_down_win = -1;
static int mx = 512, my = 384;
static int listen_fd = -1;
static int evfds[MAX_EVFDS];
static int absxmax[MAX_EVFDS], absymax[MAX_EVFDS];
static int nev = 0;
static int shift_state = 0;
static volatile sig_atomic_t g_run = 1;
static int clock_last_min = -1;

/* ---- phone (mobile) mode: status bar + 3-button nav + edge/gesture navigation ---- */
#define STATUS_H 26
#define NAV_H 48
static int mobile = 0;
static int nav_buttons = 1, nav_gesture = 1;
static int recents_open = 0;
static int gdown = 0, gx0 = 0, gy0 = 0, gedge = 0, gbottom = 0;
static long long gt0 = 0;
static int gesture_fired = 0;
static long long now_ms(void);

/* user settings (/etc/aether/desktop.conf, editable by aurora-settings) */
static int g_bright = 100;
static char g_wallpaper[24] = "aurora";
static char g_nav[16] = "";
static long long g_cfg_last = 0;

/* control center (quick tiles + notifications) & toast notifications */
static int qs_open = 0;
static char notif[160] = "";
static long long notif_until = 0;
static int g_dnd = 0;
static int g_lock_enabled = 0, locked = 0;
static char g_lock_pw[80] = "";
static char pwbuf[40];
static int osk_open = 0, osk_shift = 0, osk_sym = 0;
static void draw_lock(unsigned int *s);
static void draw_osk(unsigned int *s);
static int osk_click(int x, int y);
static void notify(const char *msg);
static int qs_click(int x, int y);
static void draw_qs(unsigned int *s);
static void draw_toast(unsigned int *s);
static void load_desktop_conf(void);
static void apply_nav_conf(void);
static void take_screenshot(void);
/* sandbox + permissions + install/open-with overlays */
static void launch_raw(const char *exec, const char *pkg);
static int perm_granted(const char *pkg, const char *perm);
static void launch_app(const char *exec);
static void launch_app_checked(const char *name, const char *exec, const char *pkg);
static void draw_perm_prompt(unsigned int *s);
static void draw_menu(unsigned int *s);
static void draw_appinfo(unsigned int *s);
static void draw_openwith(unsigned int *s);
static int appinfo_click(int x, int y);
static int menu_click(int x, int y);
static int perm_prompt_click(int x, int y);
static int openwith_click(int x, int y);
static void openwith_show(Win *t, const char *path);
static void perm_request_show(const char *appname, const char *exec, const char *pkg, const char *missing);
static int pp_open = 0, menu_open = 0, ai_open = 0, ow_open = 0;
static int menu_idx = -1, ai_idx = -1;
static char pp_app[48], pp_pkg[64], pp_exec[200], pp_missing[168];
static char pp_list[8][24]; static int pp_n = 0;
static char ai_perms[8][24]; static int ai_granted[8]; static int ai_nperm = 0;
static char ai_version[32], ai_shared[32], ai_size[24]; static int ai_uid = -1;
static char ow_path[256]; static int ow_kind = 0; /* 0 = package installer */
/* long-press tracking in the launcher */
static int lp_armed = 0, lp_idx = -1, lp_moved = 0;
static int lp_x0 = 0, lp_y0 = 0; static long long lp_t0 = 0;

static const unsigned int tile_palette[] = { 0x2f6bff, 0x7d4dff, 0x00a3c4, 0x2fa36b, 0xc45a9c, 0xc47a2f, 0x3b58c9 };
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
static void draw_folder_view(unsigned int *s);
static int folder_click(int x, int y);
static void merge_folder(int a_tile, int b_tile);
static int renaming = 0;
static char rename_buf[24];
static int rec_on = 0, rec_frame = 0;
static char rec_dir[200];
static long long rec_last = 0;
static int flp_armed = 0, flp_mem = -1, flp_moved = 0, flp_x0 = 0, flp_y0 = 0;
static long long flp_t0 = 0;
static int folder_app_at(int x, int y);
static void rec_toggle(void);
static void rec_tick(void);

static void desk_conf_set(const char *key, const char *val) {
    const char *p = getenv("AETHER_DESKTOP_CONF");
    if (!p || !*p) p = "/etc/aether/desktop.conf";
    char buf[2048];
    size_t blen = 0;
    FILE *f = fopen(p, "r");
    if (f) { blen = fread(buf, 1, sizeof(buf) - 1, f); buf[blen] = 0; fclose(f); } else buf[0] = 0;
    char out[2560];
    size_t olen = 0, kl = strlen(key);
    char *q = buf;
    while (*q) {
        char *nl = strchr(q, '\n');
        size_t ll = nl ? (size_t)(nl - q) : strlen(q);
        int skip = (ll > kl && strncmp(q, key, kl) == 0 && q[kl] == '=');
        if (!skip && ll > 0 && olen + ll + 1 < sizeof(out)) { memcpy(out + olen, q, ll); olen += ll; out[olen++] = '\n'; }
        q = nl ? nl + 1 : q + ll;
    }
    olen += (size_t)snprintf(out + olen, sizeof(out) - olen, "%s=%s\n", key, val);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { ssize_t r = write(fd, out, olen); (void)r; close(fd); }
}

static void on_sig(int s) { (void)s; g_run = 0; }

/* ---------------- drawing primitives ---------------- */
static void fill_rect(unsigned int *dst, int dw, int dh, int x, int y, int w, int h, unsigned int c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > dw) w = dw - x;
    if (y + h > dh) h = dh - y;
    if (w <= 0 || h <= 0) return;
    for (int row = 0; row < h; row++) {
        unsigned int *p = dst + (long)(y + row) * dw + x;
        for (int col = 0; col < w; col++) p[col] = c;
    }
}
static void blit_rect(unsigned int *dst, int dw, int dh, int dx, int dy,
                      const unsigned int *src, int sstride, int dx0, int dy0, int sw, int sh) {
    int x0 = dx0, y0 = dy0;
    if (dx < 0) { x0 -= dx; sw += dx; dx = 0; }
    if (dy < 0) { y0 -= dy; sh += dy; dy = 0; }
    if (dx + sw > dw) sw = dw - dx;
    if (dy + sh > dh) sh = dh - dy;
    if (sw <= 0 || sh <= 0) return;
    for (int r = 0; r < sh; r++) {
        if (y0 + r < 0) continue;
        memcpy(dst + (long)(dy + r) * dw + dx, src + (long)(y0 + r) * sstride + x0, (size_t)sw * 4);
    }
}

static int cjk_glyph_index(unsigned int cp) {
    int lo = 0, hi = CJK_NGLYPHS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        unsigned int v = cjk_cp[mid];
        if (v == cp) return mid;
        if (v < cp) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}
static int utf8_next(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    unsigned int cp; int n;
    if (s[0] < 0x80) { cp = s[0]; n = 1; }
    else if ((s[0] & 0xE0) == 0xC0 && s[1]) { cp = ((unsigned)(s[0] & 0x1F) << 6) | (s[1] & 0x3F); n = 2; }
    else if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2]) { cp = ((unsigned)(s[0] & 0x0F) << 12) | ((unsigned)(s[1] & 0x3F) << 6) | (s[2] & 0x3F); n = 3; }
    else if ((s[0] & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) { cp = ((unsigned)(s[0] & 0x07) << 18) | ((unsigned)(s[1] & 0x3F) << 12) | ((unsigned)(s[2] & 0x3F) << 6) | (s[3] & 0x3F); n = 4; }
    else { cp = '?'; n = 1; }
    *ps += n;
    return (int)cp;
}
static void draw_cjk_glyph(unsigned int *dst, int dw, int dh, int x, int y, unsigned int color, int gi) {
    const unsigned char *g = cjk_bits[gi];
    for (int row = 0; row < 16; row++) {
        int py = y + row;
        if (py < 0 || py >= dh) continue;
        for (int col = 0; col < 16; col++) {
            unsigned char bits = g[row * 2 + (col >= 8 ? 1 : 0)];
            if (!(bits & (0x80 >> (col & 7)))) continue;
            int px = x + col;
            if (px >= 0 && px < dw) dst[(long)py * dw + px] = color;
        }
    }
}
static void draw_ascii_glyph(unsigned int *dst, int dw, int dh, int x, int y, unsigned int color, unsigned char c) {
    const unsigned char *g = font8x16[c - 32];
    for (int row = 0; row < 16; row++) {
        unsigned char bits = g[row];
        if (!bits) continue;
        int py = y + row;
        if (py < 0 || py >= dh) continue;
        for (int col = 0; col < 8; col++)
            if (bits & (0x80 >> col)) {
                int px = x + col;
                if (px >= 0 && px < dw) dst[(long)py * dw + px] = color;
            }
    }
}
static void text_draw(unsigned int *dst, int dw, int dh, int x, int y, unsigned int color, const char *s) {
    if (!s) return;
    const char *p = s;
    while (*p) {
        int cp = utf8_next(&p);
        if (cp < 128) {
            unsigned char c = (unsigned char)cp;
            if (c < 32) c = '?';
            draw_ascii_glyph(dst, dw, dh, x, y, color, c);
            x += 8;
        } else {
            int gi = cjk_glyph_index((unsigned)cp);
            if (gi >= 0) { draw_cjk_glyph(dst, dw, dh, x, y, color, gi); x += 16; }
            else { draw_ascii_glyph(dst, dw, dh, x, y, color, '?'); x += 8; }
        }
    }
}
static int text_w(const char *s) {
    int w = 0;
    const char *p = s ? s : "";
    while (*p) {
        int cp = utf8_next(&p);
        w += (cp < 128) ? 8 : (cjk_glyph_index((unsigned)cp) >= 0 ? 16 : 8);
    }
    return w;
}
static void text_draw_clip(unsigned int *dst, int dw, int dh, int x, int y, unsigned int color, const char *s, int maxpx) {
    if (!s || maxpx <= 0) return;
    const char *p = s;
    int used = 0;
    while (*p) {
        const char *q = p;
        int cp = utf8_next(&p);
        int adv = (cp < 128) ? 8 : (cjk_glyph_index((unsigned)cp) >= 0 ? 16 : 8);
        if (used + adv > maxpx) break;
        char tmp[8];
        int n = (int)(p - q);
        if (n > 7) n = 7;
        memcpy(tmp, q, (size_t)n);
        tmp[n] = 0;
        text_draw(dst, dw, dh, x + used, y, color, tmp);
        used += adv;
    }
}

/* ---------------- background (deep space + aurora ribbon) ---------------- */
static unsigned int lerp_color(unsigned int a, unsigned int b, int t, int max) {
    int r = (int)((a >> 16) & 0xff), g = (int)((a >> 8) & 0xff), bl = (int)(a & 0xff);
    int r2 = (int)((b >> 16) & 0xff), g2 = (int)((b >> 8) & 0xff), b2 = (int)(b & 0xff);
    r += (r2 - r) * t / max; g += (g2 - g) * t / max; bl += (b2 - bl) * t / max;
    return ((unsigned int)r << 16) | ((unsigned int)g << 8) | (unsigned int)bl;
}
static void blend_px(unsigned int *dst, unsigned int c, int alpha /*0..255*/) {
    unsigned int d = *dst;
    int dr = (int)((d >> 16) & 0xff), dg = (int)((d >> 8) & 0xff), db = (int)(d & 0xff);
    int sr = (int)((c >> 16) & 0xff), sg = (int)((c >> 8) & 0xff), sb = (int)(c & 0xff);
    dr = (dr * (255 - alpha) + sr * alpha) / 255;
    dg = (dg * (255 - alpha) + sg * alpha) / 255;
    db = (db * (255 - alpha) + sb * alpha) / 255;
    *dst = ((unsigned int)dr << 16) | ((unsigned int)dg << 8) | (unsigned int)db;
}
static double fsin(double x) {
    /* small Taylor approximation for x in [-pi, pi] */
    const double pi = 3.14159265358979;
    while (x > pi) x -= 2 * pi;
    while (x < -pi) x += 2 * pi;
    double x2 = x * x;
    return x * (1 - x2 / 6 + x2 * x2 / 120 - x2 * x2 * x2 / 5040);
}
static void make_background(void) {
    free(bg);
    bg = (unsigned int *)malloc((size_t)SW * SH * 4);
    unsigned int top = 0x070b1e, bot = 0x121d47;
    unsigned int c1 = C_CYAN, c2 = 0x5b8cff, c3 = 0xb66bff;
    int ribbons = 3, stars = 140;
    if (strcmp(g_wallpaper, "space") == 0) { top = 0x02030a; bot = 0x0a1030; c2 = 0x2a4a9c; ribbons = 2; stars = 320; }
    else if (strcmp(g_wallpaper, "sunset") == 0) { top = 0x1a0a1e; bot = 0x4a1c2c; c1 = 0xffb347; c2 = 0xff6b6b; c3 = 0xb64bff; }
    else if (strcmp(g_wallpaper, "violet") == 0) { top = 0x0b0824; bot = 0x241448; c1 = 0xb66bff; c2 = 0x7a5cff; c3 = 0xff6be0; }
    else if (strcmp(g_wallpaper, "mono") == 0) { top = 0x0b0b0e; bot = 0x2a2a33; c1 = 0x8b96c8; c2 = 0x4a5578; c3 = 0x6a7598; ribbons = 2; stars = 90; }
    else if (strcmp(g_wallpaper, "solid") == 0) { top = 0x0b1026; bot = 0x0b1026; ribbons = 0; stars = 0; }
    for (int y = 0; y < SH; y++) {
        for (int x = 0; x < SW; x++) {
            unsigned int c = lerp_color(top, bot, y * 255 / SH, 255);
            bg[(long)y * SW + x] = c;
        }
    }
    /* aurora ribbons */
    for (int pass = 0; pass < ribbons; pass++) {
        unsigned int col = pass == 0 ? c1 : (pass == 1 ? c2 : c3);
        double amp = 34 + pass * 10;
        double base = SH * (0.22 + pass * 0.09);
        double freq = 0.006 + pass * 0.002;
        double phase = pass * 1.7;
        int thick = 46 - pass * 6;
        for (int x = 0; x < SW; x++) {
            int yc = (int)(base + amp * fsin(x * freq + phase) + 14 * fsin(x * freq * 2.7 + phase * 2));
            for (int dy = -thick; dy <= thick; dy++) {
                int y = yc + dy;
                if (y < 0 || y >= SH) continue;
                int a = (thick - abs(dy)) * 150 / thick;
                if (a > 0) blend_px(&bg[(long)y * SW + x], col, a);
            }
        }
    }
    /* stars */
    for (int i = 0; i < stars; i++) {
        unsigned int h = (unsigned int)(i * 2654435761u);
        int x = (int)(h % (unsigned int)SW);
        int y = (int)((h >> 10) % (unsigned int)SH);
        bg[(long)y * SW + x] = 0x9fb4ff;
    }
}

/* ---------------- windows ---------------- */
static void send_msg(int fd, unsigned int type, const int *v, const void *payload, unsigned int len) {
    if (fd < 0) return;
    agp_msg m;
    memset(&m, 0, sizeof(m));
    m.type = type;
    if (v) memcpy(m.v, v, sizeof(m.v));
    m.len = len;
    ssize_t r = write(fd, &m, sizeof(m));
    if (r == (ssize_t)sizeof(m) && len && payload) r = write(fd, payload, len);
    (void)r;
}

static void win_destroy(int idx) {
    if (idx < 0 || idx >= nwin) return;
    Win *t = &wins[idx];
    if (t->fd >= 0) close(t->fd);
    free(t->surf);
    for (int i = idx; i < nwin - 1; i++) wins[i] = wins[i + 1];
    nwin--;
    memset(&wins[nwin], 0, sizeof(Win));
    if (drag_win == idx) drag_win = -1;
    else if (drag_win > idx) drag_win--;
    if (mouse_win == idx) mouse_win = -1;
    else if (mouse_win > idx) mouse_win--;
    if (mouse_down_win == idx) mouse_down_win = -1;
    else if (mouse_down_win > idx) mouse_down_win--;
}
static void win_focus(int idx) {
    if (idx < 0 || idx >= nwin - 1) return;
    Win t = wins[idx];
    for (int i = idx; i < nwin - 1; i++) wins[i] = wins[i + 1];
    wins[nwin - 1] = t;
    if (drag_win == idx) drag_win = nwin - 1;
    else if (drag_win > idx) drag_win--;
    if (mouse_win == idx) mouse_win = nwin - 1;
    else if (mouse_win > idx) mouse_win--;
    if (mouse_down_win == idx) mouse_down_win = nwin - 1;
    else if (mouse_down_win > idx) mouse_down_win--;
}
static int win_new(int fd) {
    if (nwin >= MAX_WIN) return -1;
    Win *t = &wins[nwin];
    memset(t, 0, sizeof(*t));
    t->used = 1; t->fd = fd; t->x = 60 + (nwin % 6) * 26; t->y = 36 + (nwin % 6) * 20;
    return nwin++;
}
static void win_geometry(Win *t, int w, int h) {
    free(t->surf);
    t->surf = NULL;
    if (mobile) {
        /* phone: each app gets the full screen between the status bar and the nav bar */
        t->x = 0; t->y = STATUS_H;
        t->w = SW; t->h = SH - STATUS_H - NAV_H;
        t->cw = SW; t->ch = t->h - TITLE_H;
        if (t->ch < 80) t->ch = 80;
        t->surf = (unsigned int *)malloc((size_t)t->cw * t->ch * 4);
        if (t->surf) fill_rect(t->surf, t->cw, t->ch, 0, 0, t->cw, t->ch, C_WINBG);
        return;
    }
    if (w < 220) w = 220;
    if (w > SW - 20) w = SW - 20;
    if (h < 120) h = 120;
    if (h > SH - PANEL_H - 20) h = SH - PANEL_H - 20;
    t->w = w; t->h = h;
    t->cw = w; t->ch = h - TITLE_H;
    if (t->x + t->w > SW - 6) t->x = SW - t->w - 6;
    if (t->y + t->h > SH - PANEL_H - 6) t->y = SH - PANEL_H - t->h - 6;
    if (t->x < 4) t->x = 4;
    if (t->y < 4) t->y = 4;
    t->surf = (unsigned int *)malloc((size_t)t->cw * t->ch * 4);
    fill_rect(t->surf, t->cw, t->ch, 0, 0, t->cw, t->ch, C_WINBG);
}

static void process_msg(Win *t, int idx, agp_msg *m, const unsigned char *payload) {
    char txt[600];
    switch (m->type) {
    case AGP_WIN_CREATE: {
        int tl = (int)m->len; if (tl > 600) tl = 600;
        memcpy(txt, payload, (size_t)tl); txt[tl] = 0;
        snprintf(t->title, sizeof(t->title), "%s", txt[0] ? txt : "Window");
        win_geometry(t, m->v[0], m->v[1]);
        t->created = 1;
        t->dirty = 1;
        if (mobile) {
            /* phones show one foreground app at a time */
            for (int k = 0; k < nwin; k++) if (k != idx) wins[k].minimized = 1;
            launcher_open = 0;
            recents_open = 0;
        }
        win_focus(idx);
        {
            Win *f = &wins[nwin - 1];
            int rv[6] = { f->cw, f->ch, 0, 0, 0, 0 };
            send_msg(f->fd, AGP_EV_RESIZE, rv, NULL, 0);
        }
        break;
    }
    case AGP_FILL:
        if (t->surf) fill_rect(t->surf, t->cw, t->ch, m->v[0], m->v[1], m->v[2], m->v[3], (unsigned int)m->v[4]);
        t->dirty = 1;
        break;
    case AGP_TEXT: {
        if (!t->surf) break;
        int tl = (int)m->len; if (tl > 600) tl = 600;
        memcpy(txt, payload, (size_t)tl); txt[tl] = 0;
        text_draw(t->surf, t->cw, t->ch, m->v[0], m->v[1], (unsigned int)m->v[2], txt);
        t->dirty = 1;
        break;
    }
    case AGP_RECT: {
        if (!t->surf) break;
        int x = m->v[0], y = m->v[1], w = m->v[2], h = m->v[3], th = m->v[5];
        unsigned int c = (unsigned int)m->v[4];
        if (th < 1) th = 1;
        fill_rect(t->surf, t->cw, t->ch, x, y, w, th, c);
        fill_rect(t->surf, t->cw, t->ch, x, y + h - th, w, th, c);
        fill_rect(t->surf, t->cw, t->ch, x, y, th, h, c);
        fill_rect(t->surf, t->cw, t->ch, x + w - th, y, th, h, c);
        t->dirty = 1;
        break;
    }
    case AGP_FLUSH:
        t->dirty = 1;
        break;
    case AGP_CLOSE:
        win_destroy(idx);
        break;
    case AGP_PERM_REQ: {
        int tl = (int)m->len; if (tl > 60) tl = 60;
        char perm[64]; memcpy(perm, payload, (size_t)tl); perm[tl] = 0;
        if (perm[0] && !perm_granted("*", perm)) perm_request_show(t->title, "", "*", perm);
        break;
    }
    case AGP_OPEN_FILE: {
        int tl = (int)m->len; if (tl > 250) tl = 250;
        char fp[256]; memcpy(fp, payload, (size_t)tl); fp[tl] = 0;
        if (fp[0]) openwith_show(t, fp);
        break;
    }
    default: break;
    }
}

static void client_readable(int idx) {
    Win *t = &wins[idx];
    for (;;) {
        ssize_t n = read(t->fd, t->rbuf + t->rlen, sizeof(t->rbuf) - (size_t)t->rlen);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            win_destroy(idx); return;
        }
        if (n == 0) { win_destroy(idx); return; }
        t->rlen += (int)n;
        /* process complete messages */
        for (;;) {
            if (t->rlen < (int)sizeof(agp_msg)) break;
            agp_msg m;
            memcpy(&m, t->rbuf, sizeof(m));
            int need = (int)sizeof(m) + (int)m.len;
            if (m.len > 800 || need > (int)sizeof(t->rbuf)) { win_destroy(idx); return; }
            if (t->rlen < need) break;
            process_msg(t, idx, &m, t->rbuf + sizeof(m));
            if (idx >= nwin || !wins[idx].used) return; /* window destroyed while processing */
            memmove(t->rbuf, t->rbuf + need, (size_t)(t->rlen - need));
            t->rlen -= need;
            if (nwin <= idx) return;
            t = &wins[idx];
        }
        if (t->rlen == (int)sizeof(t->rbuf)) { win_destroy(idx); return; }
    }
}

/* ---------------- apps ---------------- */
static void add_app(const char *name, const char *exec, const char *pkg) {
    if (napps >= MAX_APPS) return;
    for (int i = 0; i < napps; i++) if (strcmp(apps[i].exec, exec) == 0) return;
    snprintf(apps[napps].name, sizeof(apps[napps].name), "%s", name);
    snprintf(apps[napps].exec, sizeof(apps[napps].exec), "%s", exec);
    snprintf(apps[napps].pkg, sizeof(apps[napps].pkg), "%s", pkg ? pkg : "");
    napps++;
}
static void load_apps(void) {
    add_app("Terminal", "/usr/bin/aurora-term", "");
    add_app("Files", "/usr/bin/aurora-files", "");
    add_app("Store", "/usr/bin/aurora-store", "");
    add_app("Editor", "/usr/bin/aurora-edit", "");
    add_app("Calculator", "/usr/bin/aurora-calc", "");
    add_app("Settings", "/usr/bin/aurora-settings", "");
    add_app("About", "/usr/bin/aurora-about", "");
    DIR *d = opendir("/usr/share/applications");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        size_t l = strlen(de->d_name);
        if (l < 8 || strcmp(de->d_name + l - 8, ".desktop") != 0) continue;
        char path[512];
        snprintf(path, sizeof(path), "/usr/share/applications/%s", de->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        char line[512], nm[64] = "", ex[200] = "", pkg[64] = "";
        int hidden = 0;
        while (fgets(line, sizeof(line), f)) {
            size_t ll = strlen(line);
            while (ll > 0 && (line[ll - 1] == '\n' || line[ll - 1] == '\r')) line[--ll] = 0;
            if (strncmp(line, "Name=", 5) == 0 && !nm[0]) snprintf(nm, sizeof(nm), "%.63s", line + 5);
            else if (strncmp(line, "Exec=", 5) == 0) snprintf(ex, sizeof(ex), "%.199s", line + 5);
            else if (strcmp(line, "NoDisplay=true") == 0) hidden = 1;
        }
        fclose(f);
        if (hidden) continue; /* hidden system apps (e.g. Package Installer) are not shown on the desktop */
        if (strncmp(ex, "aet run ", 8) == 0) snprintf(pkg, sizeof(pkg), "%.63s", ex + 8);
        if (ex[0]) add_app(nm[0] ? nm : de->d_name, ex, pkg);
    }
    closedir(d);
}
/* Send a single command to aetherd (root) and return 0 if it answered "ok".
 * Used for operations the desktop (uid 2000) is not allowed to do on files it
 * does not own: permission database updates and app home creation. */
static int aetherd_cmd(const char *cmd) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof(a.sun_path), "/run/aetherd.sock");
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { close(fd); return -1; }
    ssize_t w = write(fd, cmd, strlen(cmd));
    char rb[160];
    ssize_t r = read(fd, rb, sizeof(rb) - 1);
    close(fd);
    if (w <= 0 || r <= 0) return -1;
    rb[r] = 0;
    return strncmp(rb, "ok", 2) == 0 ? 0 : -1;
}
/* same as aetherd_cmd but returns the full reply text (used for uninstall/install/uid-alloc) */
static int aetherd_cmd_str(const char *cmd, char *out, size_t osz) {
    if (osz) out[0] = 0;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof(a.sun_path), "/run/aetherd.sock");
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { close(fd); return -1; }
    ssize_t w = write(fd, cmd, strlen(cmd));
    char rb[2048];
    size_t off = 0;
    ssize_t r;
    while ((r = read(fd, rb + off, sizeof(rb) - 1 - off)) > 0) {
        off += (size_t)r;
        if (off >= sizeof(rb) - 1) break;
    }
    close(fd);
    rb[off] = 0;
    if (out && osz) snprintf(out, osz, "%s", rb);
    if (w <= 0) return -1;
    return strncmp(rb, "ok", 2) == 0 ? 0 : -1;
}
/* read a key from /usr/share/aether/apps/<pkg>/aether.appinfo */
static int appinfo_get(const char *pkg, const char *key, char *out, size_t osz) {
    if (osz) out[0] = 0;
    char path[300];
    snprintf(path, sizeof(path), "/usr/share/aether/apps/%s/aether.appinfo", pkg);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[300];
    size_t kl = strlen(key);
    int found = -1;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, key, kl) == 0 && line[kl] == '=') {
            size_t l = strlen(line + kl + 1);
            while (l > 0 && (line[kl + 1 + l - 1] == '\n' || line[kl + 1 + l - 1] == '\r' || line[kl + 1 + l - 1] == ' '))
                line[kl + 1 + (--l)] = 0;
            snprintf(out, osz, "%s", line + kl + 1);
            found = 0;
            break;
        }
    }
    fclose(f);
    return found;
}
static long dir_bytes(const char *path) {
    DIR *d = opendir(path);
    if (!d) return 0;
    long total = 0;
    struct dirent *de;
    char sub[600];
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        struct stat st;
        snprintf(sub, sizeof(sub), "%s/%s", path, de->d_name);
        if (lstat(sub, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) total += dir_bytes(sub);
        else total += (long)st.st_size;
    }
    closedir(d);
    return total;
}
static void fmt_size(long b, char *out, size_t osz) {
    if (b < 1024) snprintf(out, osz, "%ld B", b);
    else if (b < 1024L * 1024) snprintf(out, osz, "%.1f KB", (double)b / 1024.0);
    else snprintf(out, osz, "%.1f MB", (double)b / (1024.0 * 1024.0));
}
/* permission key: shared-account apps use one account-wide grant "shared:<name>" */
static void perm_key(const char *pkg, char *out, size_t osz) {
    if (strncmp(pkg, "shared:", 7) == 0) { snprintf(out, osz, "%s", pkg); return; }
    char sh[32] = "";
    appinfo_get(pkg, "shared_user", sh, sizeof(sh));
    if (sh[0]) snprintf(out, osz, "shared:%s", sh);
    else snprintf(out, osz, "%s", pkg);
}
/* /var/lib/aet/pkgfp.db: <pkg>|<sha256-of-package> written by aet install */
static int pkg_fp(const char *pkg, char *out, size_t osz) {
    if (osz) out[0] = 0;
    FILE *f = fopen("/var/lib/aet/pkgfp.db", "r");
    if (!f) return -1;
    char line[256];
    int found = -1;
    while (fgets(line, sizeof(line), f)) {
        char *b = strchr(line, '|');
        if (!b) continue;
        *b = 0;
        if (strcmp(line, pkg) == 0) {
            size_t l = strlen(b + 1);
            while (l > 0 && (b[1 + l - 1] == '\n' || b[1 + l - 1] == '\r')) b[1 + (--l)] = 0;
            snprintf(out, osz, "%s", b + 1);
            found = 0;
            break;
        }
    }
    fclose(f);
    return found;
}
/* /var/lib/aet/uids.db: <pkgid>|<uid> and shared:<account>|<uid>.
 * UIDs are allocated by `aet install` (smallest free in 10000..59999); the desktop only
 * reads them and asks aetherd (root) to allocate one for legacy packages. 0 = pool full. */
static int pkg_uid(const char *pkg) {
    char key[80] = "";
    char sh[32] = "";
    appinfo_get(pkg, "shared_user", sh, sizeof(sh));
    if (sh[0]) snprintf(key, sizeof(key), "shared:%s", sh);
    else snprintf(key, sizeof(key), "%s", pkg);
    FILE *f = fopen("/var/lib/aet/uids.db", "r");
    char line[160];
    int uid = -1;
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            char *bar = strchr(line, '|');
            if (!bar) continue;
            *bar = 0;
            if (strcmp(line, key) == 0) { uid = atoi(bar + 1); break; }
        }
        fclose(f);
    }
    if (uid < 10000 || uid > 59999) { /* missing or out of range -> ask root to allocate */
        uid = 0; /* no fallback: refuse to launch when the pool is exhausted */
        char cmd[160], rb[64];
        snprintf(cmd, sizeof(cmd), "uid-alloc %s", key);
        if (aetherd_cmd_str(cmd, rb, sizeof(rb)) == 0) {
            int u = atoi(rb + 3);
            if (u >= 10000 && u <= 59999) uid = u;
        }
    }
    if (!uid) fprintf(stderr, "aurora-desktop: no free app UID for %s\n", key);
    return uid;
}
static int perm_granted(const char *pkg_in, const char *perm) {
    char pkbuf[80];
    perm_key(pkg_in, pkbuf, sizeof(pkbuf));
    const char *pkg = pkbuf;
    FILE *f = fopen("/var/lib/aet/permissions.db", "r");
    if (!f) return 0;
    char curfp[80];
    int havefp = (pkg_fp(pkg, curfp, sizeof(curfp)) == 0);
    char line[256];
    int ok = 0;
    while (fgets(line, sizeof(line), f)) {
        char *b1 = strchr(line, '|');
        if (!b1) continue;
        *b1 = 0;
        char *b2 = strchr(b1 + 1, '|');
        if (!b2) continue;
        *b2 = 0;
        char *b3 = strchr(b2 + 1, '|');
        char *stored = "";
        if (b3) { *b3 = 0; stored = b3 + 1; }
        int val = atoi(b2 + 1);
        if (!val) continue;
        int pmatch = (strcmp(line, pkg) == 0) || (strcmp(line, "*") == 0);
        if (!pmatch || strcmp(b1 + 1, perm) != 0) continue;
        if (strcmp(line, "*") == 0) { ok = 1; break; } /* wildcard grants are system-level */
        /* a grant is only valid for the exact package fingerprint it was issued for */
        size_t sl = strlen(stored);
        while (sl > 0 && (stored[sl - 1] == '\n' || stored[sl - 1] == '\r')) stored[--sl] = 0;
        if (strncmp(pkg, "shared:", 7) == 0) { ok = 1; break; } /* account-wide grants are not fp-bound */
        if (havefp && stored[0] && strcmp(stored, curfp) == 0) { ok = 1; break; }
    }
    fclose(f);
    return ok;
}
static int root_granted(const char *pkg) {
    return perm_granted(pkg, "root") || perm_granted("*", "root");
}
static void perm_grant(const char *pkg_in, const char *perm) {
    char pkbuf[80];
    perm_key(pkg_in, pkbuf, sizeof(pkbuf));
    const char *pkg = pkbuf;
    if (perm_granted(pkg, perm)) return;
    /* permissions.db is root-owned: ask aetherd to record the grant (bound to the
     * current package fingerprint). Only the desktop user (uid 2000) is accepted. */
    char cmd[240];
    snprintf(cmd, sizeof(cmd), "perm-set %s %s 1", pkg, perm);
    if (aetherd_cmd(cmd) == 0) return;
    if (geteuid() == 0) {
        FILE *f = fopen("/var/lib/aet/permissions.db", "a");
        if (f) { fprintf(f, "%s|%s|1|\n", pkg, perm); fclose(f); }
    }
}
static void perm_revoke(const char *pkg_in, const char *perm) {
    char pkbuf[80];
    perm_key(pkg_in, pkbuf, sizeof(pkbuf));
    const char *pkg = pkbuf;
    char cmd[240];
    snprintf(cmd, sizeof(cmd), "perm-set %s %s 0", pkg, perm);
    if (aetherd_cmd(cmd) == 0) return;
    if (geteuid() != 0) return;
    FILE *f = fopen("/var/lib/aet/permissions.db", "r");
    if (!f) return;
    static char keep[4096];
    size_t kl = 0;
    char line[200];
    while (fgets(line, sizeof(line), f)) {
        char cp[200];
        snprintf(cp, sizeof(cp), "%s", line);
        char *b1 = strchr(cp, '|');
        if (!b1) continue;
        *b1 = 0;
        char *b2 = strchr(b1 + 1, '|');
        if (!b2) continue;
        *b2 = 0;
        int match = (strcmp(cp, pkg) == 0 && strcmp(b1 + 1, perm) == 0);
        size_t ll = strlen(line);
        if (!match && kl + ll < sizeof(keep) - 1) { memcpy(keep + kl, line, ll); kl += ll; }
    }
    fclose(f);
    keep[kl] = 0;
    f = fopen("/var/lib/aet/permissions.db", "w");
    if (f) { fwrite(keep, 1, kl, f); fclose(f); }
}
static int app_perms(const char *pkg, char perms[][24], int max) {
    char path[300];
    snprintf(path, sizeof(path), "/usr/share/aether/apps/%s/aether.appinfo", pkg);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[300], raw[160] = "";
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "permissions=", 12) == 0) snprintf(raw, sizeof(raw), "%s", line + 12);
    }
    fclose(f);
    int n = 0;
    char *save = NULL;
    for (char *t = strtok_r(raw, ", \n\r", &save); t && n < max; t = strtok_r(NULL, ", \n\r", &save)) {
        snprintf(perms[n], 24, "%s", t);
        n++;
    }
    return n;
}

static void selinux_setexeccon(const char *type) {
    char ctx[128];
    snprintf(ctx, sizeof(ctx), "system_u:system_r:%s:s0", type);
    int fd = open("/proc/self/attr/exec", O_WRONLY);
    if (fd < 0) return;
    ssize_t n = write(fd, ctx, strlen(ctx));
    (void)n;
    close(fd);
}
/* refresh everything the App info panel shows for apps[ai_idx] */
static void appinfo_refresh(void) {
    ai_nperm = 0; ai_version[0] = 0; ai_shared[0] = 0; ai_size[0] = 0; ai_uid = -1;
    if (!(ai_idx >= 0 && ai_idx < napps && apps[ai_idx].pkg[0])) return;
    const char *pkg = apps[ai_idx].pkg;
    appinfo_get(pkg, "version", ai_version, sizeof(ai_version));
    appinfo_get(pkg, "shared_user", ai_shared, sizeof(ai_shared));
    ai_uid = pkg_uid(pkg);
    char p[300];
    snprintf(p, sizeof(p), "/usr/share/aether/apps/%s", pkg);
    fmt_size(dir_bytes(p), ai_size, sizeof(ai_size));
    ai_nperm = app_perms(pkg, ai_perms, 8);
    for (int i = 0; i < ai_nperm; i++) ai_granted[i] = perm_granted(pkg, ai_perms[i]);
}
static void launch_raw(const char *exec, const char *pkg) {
    int uid = 0, rooted = 0;
    char apphome[180] = "/home/aether";
    char hkey[80] = "";
    if (pkg && *pkg) {
        int safe = 1;
        for (const char *q = pkg; *q; q++)
            if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '.' || *q == '_' || *q == '-')) safe = 0;
        if (!safe) {
            /* Security: never fall back to the desktop identity for an invalid package id */
            fprintf(stderr, "aurora-desktop: refusing to launch app with invalid package id '%s'\n", pkg);
            return;
        }
        if (root_granted(pkg)) {
            rooted = 1; /* root access granted by the Root Manager: run as root via aetherd */
            snprintf(hkey, sizeof(hkey), "%s", pkg);
            snprintf(apphome, sizeof(apphome), "/home/aether");
        } else {
            uid = pkg_uid(pkg);
            if (uid < 10000 || uid > 59999) {
                /* UID pool (10000..59999) exhausted: never fall back to the desktop identity */
                fprintf(stderr, "aurora-desktop: no free app UID for %s — refusing to launch\n", pkg);
                notify("Cannot start: app UID pool exhausted");
                return;
            }
            char shacct[32] = "";
            appinfo_get(pkg, "shared_user", shacct, sizeof(shacct));
            if (shacct[0]) {
                snprintf(hkey, sizeof(hkey), "shared:%s", shacct);
                snprintf(apphome, sizeof(apphome), "/home/aether/.apps/shared/%s", shacct);
            } else {
                snprintf(hkey, sizeof(hkey), "%s", pkg);
                snprintf(apphome, sizeof(apphome), "/home/aether/.apps/%s", pkg);
            }
            char hcmd[260];
            snprintf(hcmd, sizeof(hcmd), "apphome %s %d", hkey, uid);
            if (aetherd_cmd(hcmd) != 0 && geteuid() == 0) {
                /* fallback for a root desktop (no aetherd): create it directly */
                mkdir("/home/aether", 0755);
                mkdir("/home/aether/.apps", 0711);
                chown("/home/aether/.apps", 2000, 2000);
                chmod("/home/aether/.apps", 0711);
                if (strncmp(hkey, "shared:", 7) == 0) {
                    mkdir("/home/aether/.apps/shared", 0711);
                    chown("/home/aether/.apps/shared", 2000, 2000);
                    chmod("/home/aether/.apps/shared", 0711);
                }
                if (mkdir(apphome, 0700) == 0 || errno == EEXIST) { chown(apphome, uid, uid); chmod(apphome, 0700); }
            }
        }
        /* Sandboxed (and rooted) apps must be spawned by aetherd (root): the desktop runs
         * as an unprivileged user and cannot setuid() to app UIDs (or 0) by itself. */
        {
            const char *as = getenv("AURORA_SOCK");
            char sock[96] = "/run/aurora.sock";
            if (as && *as) snprintf(sock, sizeof(sock), "%s", as);
            char cmd[1900], rb[64];
            int n = snprintf(cmd, sizeof(cmd), "app-launch %s %d %s %zu %s\n%s",
                             pkg, rooted ? 0 : uid, hkey, strlen(exec), sock, exec);
            if (n > 0 && n < (int)sizeof(cmd)) {
                int sfd = socket(AF_UNIX, SOCK_STREAM, 0);
                if (sfd >= 0) {
                    struct sockaddr_un sa;
                    memset(&sa, 0, sizeof(sa));
                    sa.sun_family = AF_UNIX;
                    snprintf(sa.sun_path, sizeof(sa.sun_path), "/run/aetherd.sock");
                    if (connect(sfd, (struct sockaddr *)&sa, sizeof(sa)) == 0) {
                        ssize_t wr = write(sfd, cmd, (size_t)n);
                        ssize_t rd = read(sfd, rb, sizeof(rb) - 1);
                        close(sfd);
                        if (wr > 0 && rd > 0) {
                            rb[rd] = 0;
                            if (strncmp(rb, "ok", 2) == 0) return; /* launched by aetherd */
                            fprintf(stderr, "aurora-desktop: app-launch refused: %s", rb);
                            notify("Launch failed");
                            return;
                        }
                    } else close(sfd);
                }
            }
        }
        if (geteuid() != 0) return; /* cannot enter the sandbox -> do not run as desktop uid */
    }
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        int dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }
        int lg = open("/var/log/aurora-apps.log", O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (lg >= 0) { dup2(lg, 1); dup2(lg, 2); if (lg > 2) close(lg); }
        setenv("HOME", apphome, 1);
        setenv("USER", (uid > 0) ? pkg : "aether", 1);
        setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin", 1);
        setenv("LANG", "C.UTF-8", 1);
        if (rooted) setenv("AETHER_ROOTED", "1", 1);
        if (uid > 0) {
            /* per-app sandbox UID (10000+): cannot touch other apps' data or system files */
            if (setgid(uid) != 0) fprintf(stderr, "aurora-desktop: setgid(%s=%d) failed\n", pkg, uid);
            if (setuid(uid) != 0) fprintf(stderr, "aurora-desktop: setuid(%s=%d) failed\n", pkg, uid);
        }
        selinux_setexeccon("app_t");
        execl("/bin/sh", "sh", "-c", exec, (char *)NULL);
        _exit(127);
    }
}
static void launch_app(const char *exec) { launch_raw(exec, NULL); }
static void launch_app_checked(const char *name, const char *exec, const char *pkg) {
    if (!pkg || !*pkg) { launch_raw(exec, NULL); return; }
    char perms[8][24];
    int n = app_perms(pkg, perms, 8);
    pp_n = 0;
    pp_missing[0] = 0;
    for (int i = 0; i < n; i++) {
        if (!perm_granted(pkg, perms[i])) {
            snprintf(pp_list[pp_n], 24, "%s", perms[i]);
            size_t l = strlen(pp_missing);
            snprintf(pp_missing + l, sizeof(pp_missing) - l, "%s%s", pp_n ? ", " : "", perms[i]);
            pp_n++;
        }
    }
    if (pp_n == 0) { launch_raw(exec, pkg); return; }
    pp_open = 1;
    snprintf(pp_app, sizeof(pp_app), "%s", name ? name : pkg);
    snprintf(pp_pkg, sizeof(pp_pkg), "%s", pkg);
    snprintf(pp_exec, sizeof(pp_exec), "%s", exec);
}

/* ---------------- launcher layout & hit tests ---------------- */
static void reload_apps(void) { napps = 0; load_apps(); folders_load(); build_tiles(); }
static int launcher_cols(void) {
    if (mobile) {
        int cols = SW / 118;
        if (cols < 2) cols = 2;
        if (cols > 4) cols = 4;
        return cols;
    }
    int cols = (SW - 80) / 150;
    if (cols < 1) cols = 1;
    if (cols > 6) cols = 6;
    return cols;
}
static void launcher_tile_rect(int i, int *x, int *y, int *w, int *h) {
    int cols = launcher_cols();
    int gap = 10, tw, th, y0;
    if (mobile) {
        int margin = 16;
        tw = (SW - margin * 2 - gap * (cols - 1)) / cols;
        if (tw < 72) tw = 72;
        th = tw + 20;
        y0 = STATUS_H + 44;
    } else {
        tw = 140; th = 108; y0 = 80;
    }
    int gridw = cols * tw + (cols - 1) * gap;
    int x0 = (SW - gridw) / 2;
    *x = x0 + (i % cols) * (tw + gap);
    *y = y0 + (i / cols) * (th + gap);
    *w = tw; *h = th;
}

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
            if (sscanf(line + 2, "%d %159[^\n]", &id, nm) == 2 && id >= 0 && id < MAX_FOLDERS && folder_used[id]) {
                size_t l = strlen(nm);
                while (l > 0 && (nm[l - 1] == ' ' || nm[l - 1] == '\r')) nm[--l] = 0;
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
        fprintf(f, "f %d %s\n", k, folder_name[k][0] ? folder_name[k] : "Folder");
        for (int i = 0; i < napps; i++)
            if (app_folder[i] == k) fprintf(f, "m %d %s\n", k, apps[i].name);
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
    if (renaming) {
        char rb[40];
        snprintf(rb, sizeof(rb), "Rename: %s_", rename_buf);
        text_draw(s, SW, SH, bx + 14, by + 12, C_CYAN, rb);
    } else {
        text_draw(s, SW, SH, bx + 14, by + 12, C_CYAN, folder_name[folder_open][0] ? folder_name[folder_open] : "Folder");
    }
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
    fill_rect(s, SW, SH, bx + bw / 2 - 46, by + bh - 32, 92, 24, 0x22305f);
    text_draw(s, SW, SH, bx + bw / 2 - 34, by + bh - 28, C_TEXT, "Rename");
    fill_rect(s, SW, SH, bx + bw - 106, by + bh - 32, 92, 24, 0x22305f);
    text_draw(s, SW, SH, bx + bw - 94, by + bh - 28, C_TEXT, "Close");
}
static int folder_app_at(int x, int y) {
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
static int folder_click(int x, int y) {
    if (folder_open < 0) return 0;
    int bx, by, bw, bh;
    folder_view_geom(&bx, &by, &bw, &bh);
    if (x < bx || x >= bx + bw || y < by || y >= by + bh) { folder_open = -1; return 1; }
    if (renaming) return 1;
    if (y >= by + bh - 36 && y < by + bh - 4) {
        if (x >= bx + bw / 2 - 50 && x < bx + bw / 2 + 50) { /* Rename */
            renaming = 1;
            snprintf(rename_buf, sizeof(rename_buf), "%s", folder_name[folder_open][0] ? folder_name[folder_open] : "Folder");
            return 1;
        }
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

/* phone navigation actions */
static void nav_back(void) {
    if (locked) { if (!g_lock_pw[0]) locked = 0; return; }
    if (osk_open) { osk_open = 0; return; }
    if (recents_open) { recents_open = 0; return; }
    if (folder_open >= 0) { folder_open = -1; return; }
    if (launcher_open) { launcher_open = 0; return; }
    for (int i = nwin - 1; i >= 0; i--) {
        if (wins[i].minimized) continue;
        int v[6] = { AGP_KEY_ESC, 0, 0, 0, 0, 0 };
        send_msg(wins[i].fd, AGP_EV_KEY, v, NULL, 0);
        return;
    }
}
static void nav_home(void) {
    recents_open = 0;
    for (int i = 0; i < nwin; i++) wins[i].minimized = 1;
    reload_apps();
    launcher_open = 1;
}
static void nav_recents(void) {
    launcher_open = 0;
    recents_open = !recents_open;
}
static int recents_card_rect(int i, int *x, int *y, int *w, int *h) {
    int cx = 12, cw = SW - 24, ch = 64, gap = 8;
    int y0 = STATUS_H + 40;
    *x = cx; *y = y0 + i * (ch + gap); *w = cw; *h = ch;
    if (*y + ch > SH - NAV_H - 8) return 0;
    return 1;
}
static void recents_clear_rect(int *x, int *y, int *w, int *h) {
    *w = 140; *h = 34;
    *x = (SW - *w) / 2;
    *y = SH - NAV_H - *h - 14;
}

/* ---------------- input ---------------- */
static int key2ascii(unsigned short code, int shift) {
    {
        static const char *low = "qwertyuiop" "asdfghjkl" "zxcvbnm";
        static const unsigned short codes[] = {
            KEY_Q,KEY_W,KEY_E,KEY_R,KEY_T,KEY_Y,KEY_U,KEY_I,KEY_O,KEY_P,
            KEY_A,KEY_S,KEY_D,KEY_F,KEY_G,KEY_H,KEY_J,KEY_K,KEY_L,
            KEY_Z,KEY_X,KEY_C,KEY_V,KEY_B,KEY_N,KEY_M
        };
        for (int i = 0; i < 26; i++)
            if (code == codes[i]) return shift ? low[i] - 32 : low[i];
    }
    switch (code) {
    case KEY_1: return shift ? '!' : '1';
    case KEY_2: return shift ? '@' : '2';
    case KEY_3: return shift ? '#' : '3';
    case KEY_4: return shift ? '$' : '4';
    case KEY_5: return shift ? '%' : '5';
    case KEY_6: return shift ? '^' : '6';
    case KEY_7: return shift ? '&' : '7';
    case KEY_8: return shift ? '*' : '8';
    case KEY_9: return shift ? '(' : '9';
    case KEY_0: return shift ? ')' : '0';
    case KEY_SPACE: return ' ';
    case KEY_ENTER: return AGP_KEY_ENTER;
    case KEY_BACKSPACE: return AGP_KEY_BACKSPACE;
    case KEY_ESC: return AGP_KEY_ESC;
    case KEY_TAB: return AGP_KEY_TAB;
    case KEY_UP: return AGP_KEY_UP;
    case KEY_DOWN: return AGP_KEY_DOWN;
    case KEY_LEFT: return AGP_KEY_LEFT;
    case KEY_RIGHT: return AGP_KEY_RIGHT;
    case KEY_MINUS: return shift ? '_' : '-';
    case KEY_EQUAL: return shift ? '+' : '=';
    case KEY_LEFTBRACE: return shift ? '{' : '[';
    case KEY_RIGHTBRACE: return shift ? '}' : ']';
    case KEY_SEMICOLON: return shift ? ':' : ';';
    case KEY_APOSTROPHE: return shift ? '"' : '\'';
    case KEY_GRAVE: return shift ? '~' : '`';
    case KEY_BACKSLASH: return shift ? '|' : '\\';
    case KEY_COMMA: return shift ? '<' : ',';
    case KEY_DOT: return shift ? '>' : '.';
    case KEY_SLASH: return shift ? '?' : '/';
    case KEY_KPASTERISK: return '*';
    case KEY_KPPLUS: return '+';
    case KEY_KPMINUS: return '-';
    case KEY_KPENTER: return AGP_KEY_ENTER;
    case KEY_F2: return 1005;
    case KEY_SYSRQ: return 1010;
    case KEY_PRINT: return 1010;
    case KEY_F12: return 1010;
    case KEY_F11: return 1011;
    default: return 0;
    }
}

static void panel_task_rect(int i, int *x, int *w) {
    *x = 100 + i * 146;
    *w = 140;
}

static void take_screenshot(void) {
    mkdir("/home/aether/Pictures", 0755);
    time_t tt = time(NULL);
    struct tm *tm = localtime(&tt);
    char path[160];
    snprintf(path, sizeof(path), "/home/aether/Pictures/screenshot-%04d%02d%02d-%02d%02d%02d.bmp",
             tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    int row = (SW * 3 + 3) & ~3;
    int isz = row * SH, fsz = 54 + isz;
    unsigned char h[54];
    memset(h, 0, sizeof(h));
    h[0] = 'B'; h[1] = 'M';
    h[2] = (unsigned char)(fsz & 255); h[3] = (unsigned char)((fsz >> 8) & 255);
    h[4] = (unsigned char)((fsz >> 16) & 255); h[5] = (unsigned char)((fsz >> 24) & 255);
    h[10] = 54; h[14] = 40;
    h[18] = (unsigned char)(SW & 255); h[19] = (unsigned char)((SW >> 8) & 255); h[20] = (unsigned char)((SW >> 16) & 255);
    h[22] = (unsigned char)(SH & 255); h[23] = (unsigned char)((SH >> 8) & 255); h[24] = (unsigned char)((SH >> 16) & 255);
    h[26] = 1; h[28] = 24;
    h[34] = (unsigned char)(isz & 255); h[35] = (unsigned char)((isz >> 8) & 255);
    h[36] = (unsigned char)((isz >> 16) & 255); h[37] = (unsigned char)((isz >> 24) & 255);
    fwrite(h, 1, 54, f);
    unsigned char *line = (unsigned char *)malloc((size_t)row);
    for (int y = SH - 1; y >= 0; y--) {
        memset(line, 0, (size_t)row);
        for (int x = 0; x < SW; x++) {
            unsigned int c = screen[(long)y * SW + x];
            line[x * 3 + 0] = (unsigned char)(c & 255);
            line[x * 3 + 1] = (unsigned char)((c >> 8) & 255);
            line[x * 3 + 2] = (unsigned char)((c >> 16) & 255);
        }
        fwrite(line, 1, (size_t)row, f);
    }
    free(line);
    fclose(f);
    fprintf(stderr, "aurora-desktop: screenshot saved to %s\n", path);
    notify("Screenshot saved to ~/Pictures");
}

static void key_press(int ch) {
    if (locked) {
        if (g_lock_pw[0]) {
            if (ch == AGP_KEY_ENTER) {
                char hx[65];
                sha256_hex(pwbuf, strlen(pwbuf), hx);
                if (strcmp(hx, g_lock_pw) == 0) { locked = 0; pwbuf[0] = 0; }
                else { pwbuf[0] = 0; notify("Wrong password"); }
            } else if (ch == AGP_KEY_BACKSPACE) {
                size_t l = strlen(pwbuf);
                if (l > 0) pwbuf[l - 1] = 0;
            } else if (ch >= 32 && ch < 127) {
                size_t l = strlen(pwbuf);
                if (l < sizeof(pwbuf) - 2) { pwbuf[l] = (char)ch; pwbuf[l + 1] = 0; }
            }
        } else if (ch == AGP_KEY_ENTER || ch == ' ' || ch == AGP_KEY_ESC) locked = 0;
        return;
    }
    if (ch == 1010) { take_screenshot(); return; }
    if (ch == 1011) { rec_toggle(); return; }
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
    if (launcher_open) {
        if (ch == AGP_KEY_ESC) { if (folder_open >= 0) folder_open = -1; else launcher_open = 0; }
        return;
    }
    if (nwin > 0) {
        int v[6] = { ch, shift_state, 0, 0, 0, 0 };
        send_msg(wins[nwin - 1].fd, AGP_EV_KEY, v, NULL, 0);
    }
}

static void mouse_event(int type, int button) {
    /* type: 0 move, 1 down, 2 up */
    if (type == 0) {
        if (lp_armed && !lp_moved) {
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
        if (mobile && gdown) {
            if (nav_gesture && !gesture_fired) {
                long long dt = now_ms() - gt0;
                if (gedge == 1 && mx - gx0 > 48) { gesture_fired = 1; nav_back(); return; }
                if (gedge == 2 && gx0 - mx > 48) { gesture_fired = 1; nav_back(); return; }
                /* hold after a bottom swipe-up = Recents; a quick swipe-up (on release) = Home */
                if (gbottom && gy0 - my > 60 && dt >= 420) { gesture_fired = 1; nav_recents(); return; }
            }
            if (!gesture_fired && mouse_win >= 0 && mouse_win < nwin) {
                Win *t = &wins[mouse_win];
                int rv[6] = { mx - t->x, my - (t->y + TITLE_H), 0, 0, 0, 0 };
                if (rv[0] >= 0 && rv[0] < t->cw && rv[1] >= 0 && rv[1] < t->ch)
                    send_msg(t->fd, AGP_EV_MOUSE_MOVE, rv, NULL, 0);
            }
            return;
        }
        if (drag_win >= 0 && drag_win < nwin) {
            wins[drag_win].x = mx - drag_dx;
            wins[drag_win].y = my - drag_dy;
            if (wins[drag_win].y < 0) wins[drag_win].y = 0;
            if (wins[drag_win].x < -wins[drag_win].w + 60) wins[drag_win].x = -wins[drag_win].w + 60;
            if (wins[drag_win].x > SW - 60) wins[drag_win].x = SW - 60;
            if (wins[drag_win].y > SH - PANEL_H - TITLE_H) wins[drag_win].y = SH - PANEL_H - TITLE_H;
        } else if (mouse_win >= 0 && mouse_win < nwin) {
            Win *t = &wins[mouse_win];
            int rv[6] = { mx - t->x, my - (t->y + TITLE_H), 0, 0, 0, 0 };
            if (rv[0] >= 0 && rv[0] < t->cw && rv[1] >= 0 && rv[1] < t->ch)
                send_msg(t->fd, AGP_EV_MOUSE_MOVE, rv, NULL, 0);
        }
        return;
    }
    if (type == 1) { /* down */
        if (locked) { if (!g_lock_pw[0]) locked = 0; return; }
        if (mobile && osk_open && osk_click(mx, my)) return;
        if (pp_open) { perm_prompt_click(mx, my); return; }
        if (menu_open) { menu_click(mx, my); return; }
        if (ai_open) { appinfo_click(mx, my); return; }
        if (ow_open) { openwith_click(mx, my); return; }
        if (qs_open) { qs_click(mx, my); return; }
        if (mobile) {
            /* start tracking a possible navigation gesture */
            gdown = 1; gx0 = mx; gy0 = my; gt0 = now_ms(); gesture_fired = 0;
            gedge = (mx < 24) ? 1 : ((mx > SW - 24) ? 2 : 0);
            gbottom = (my >= SH - 24) ? 1 : 0;
            if (nav_buttons && my >= SH - NAV_H) {
                int b = mx * 3 / SW;
                gdown = 0;
                if (b == 0) nav_back(); else if (b == 1) nav_home(); else nav_recents();
                return;
            }
            if (recents_open) {
                for (int i = 0; i < nwin; i++) {
                    int rx_, ry_, rw_, rh_;
                    if (!recents_card_rect(i, &rx_, &ry_, &rw_, &rh_)) break;
                    if (mx >= rx_ && mx < rx_ + rw_ && my >= ry_ && my < ry_ + rh_) {
                        for (int k = 0; k < nwin; k++) wins[k].minimized = (k != i);
                        win_focus(i);
                        recents_open = 0;
                        break;
                    }
                }
                {
                    int cbx, cby, cbw, cbh;
                    recents_clear_rect(&cbx, &cby, &cbw, &cbh);
                    if (mx >= cbx && mx < cbx + cbw && my >= cby && my < cby + cbh) {
                        while (nwin > 0) win_destroy(nwin - 1);
                        nav_home();
                    }
                }
                return;
            }
            if (my < STATUS_H) {
                gdown = 0;
                if (mx >= SW - 100) { qs_open = !qs_open; return; }
                if (mx >= SW - 128 && mx < SW - 102) { osk_open = !osk_open; return; }
                nav_home();
                return;
            }
        }
        if (launcher_open) {
            if (folder_open >= 0) {
                if (renaming) return;
                int fi = folder_app_at(mx, my);
                if (fi >= 0) {
                    flp_armed = 1; flp_mem = fi; flp_moved = 0; flp_x0 = mx; flp_y0 = my; flp_t0 = now_ms();
                    return;
                }
                folder_click(mx, my);
                return;
            }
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
        }
        /* panel */
        if (!mobile && my >= SH - PANEL_H) {
            if (mx >= 8 && mx < 92 && my >= SH - PANEL_H + 6 && my < SH - 6) {
                launcher_open = !launcher_open;
                if (launcher_open) reload_apps();
                return;
            }
            if (mx >= SW - 110) { qs_open = !qs_open; return; }
            for (int i = 0; i < nwin; i++) {
                int bx, bw;
                panel_task_rect(i, &bx, &bw);
                if (mx >= bx && mx < bx + bw && my >= SH - PANEL_H + 6) {
                    if (i == nwin - 1 && !wins[i].minimized) win_focus(i);
                    else { win_focus(i); wins[nwin - 1].minimized = 0; }
                    return;
                }
            }
            return;
        }
        /* windows top-down */
        for (int i = nwin - 1; i >= 0; i--) {
            Win *t = &wins[i];
            if (t->minimized) continue;
            if (mx >= t->x && mx < t->x + t->w && my >= t->y && my < t->y + t->h) {
                /* close button */
                if (mx >= t->x + t->w - 24 && my < t->y + TITLE_H) {
                    int rv[6] = {0};
                    send_msg(t->fd, AGP_EV_CLOSE, rv, NULL, 0);
                    win_destroy(i);
                    return;
                }
                win_focus(i);
                t = &wins[nwin - 1];
                if (my < t->y + TITLE_H) {
                    drag_win = nwin - 1;
                    drag_dx = mx - t->x;
                    drag_dy = my - t->y;
                } else {
                    int rv[6] = { mx - t->x, my - (t->y + TITLE_H), button, 0, 0, 0 };
                    mouse_win = nwin - 1;
                    mouse_down_win = nwin - 1;
                    if (rv[0] >= 0 && rv[0] < t->cw && rv[1] >= 0 && rv[1] < t->ch)
                        send_msg(t->fd, AGP_EV_MOUSE_DOWN, rv, NULL, 0);
                }
                return;
            }
        }
    } else if (type == 2) { /* up */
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
        if (lp_armed) {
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
        }
        if (mobile && gdown) {
            int fired = gesture_fired;
            gdown = 0;
            if (!fired && nav_gesture && gbottom && (gy0 - my) > 60) {
                /* quick swipe up from the bottom edge = Home */
                nav_home();
                return;
            }
        }
        drag_win = -1;
        if (mouse_down_win >= 0 && mouse_down_win < nwin) {
            Win *t = &wins[mouse_down_win];
            int rv[6] = { mx - t->x, my - (t->y + TITLE_H), 0, 0, 0, 0 };
            send_msg(t->fd, AGP_EV_MOUSE_UP, rv, NULL, 0);
        }
        mouse_down_win = -1;
    }
}

static void handle_evdev(int idx) {
    struct input_event ie;
    while (read(evfds[idx], &ie, sizeof(ie)) == (ssize_t)sizeof(ie)) {
        if (ie.type == EV_KEY) {
            if (ie.code == KEY_LEFTSHIFT || ie.code == KEY_RIGHTSHIFT) shift_state = ie.value ? 1 : 0;
            else if (ie.value == 1) {
                int ch = key2ascii(ie.code, shift_state);
                if (ch) key_press(ch);
            }
        } else if (ie.type == EV_REL) {
            if (ie.code == REL_X) { mx += ie.value; if (mx < 0) mx = 0; if (mx >= SW) mx = SW - 1; if (ie.value) mouse_event(0, 0); }
            else if (ie.code == REL_Y) { my += ie.value; if (my < 0) my = 0; if (my >= SH) my = SH - 1; if (ie.value) mouse_event(0, 0); }
        } else if (ie.type == EV_ABS) {
            int maxx = absxmax[idx] > 0 ? absxmax[idx] : 32767;
            int maxy = absymax[idx] > 0 ? absymax[idx] : 32767;
            if (ie.code == ABS_X) { mx = ie.value * (SW - 1) / maxx; mouse_event(0, 0); }
            else if (ie.code == ABS_Y) { my = ie.value * (SH - 1) / maxy; mouse_event(0, 0); }
        }
        if (ie.type == EV_KEY && ie.value == 1 && (ie.code == BTN_LEFT || ie.code == BTN_TOUCH)) {
            mouse_event(1, 1);
        }
        if (ie.type == EV_KEY && ie.value == 0 && (ie.code == BTN_LEFT || ie.code == BTN_TOUCH)) {
            mouse_event(2, 1);
        }
    }
}

/* ---------------- render ---------------- */
static void draw_mobile_chrome(unsigned int *s) {
    /* top status bar */
    fill_rect(s, SW, SH, 0, 0, SW, STATUS_H, 0x0a1024);
    fill_rect(s, SW, SH, 0, STATUS_H - 1, SW, 1, 0x24346e);
    text_draw(s, SW, SH, 10, 5, C_CYAN, "Aether");
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char ck[16];
    snprintf(ck, sizeof(ck), "%02d:%02d", tm->tm_hour, tm->tm_min);
    text_draw(s, SW, SH, SW - 52, 5, C_TEXT, ck);
    int act = -1;
    for (int i = nwin - 1; i >= 0; i--) if (!wins[i].minimized && wins[i].created) { act = i; break; }
    const char *ttl = (act >= 0 && wins[act].title[0]) ? wins[act].title : "Aurora Phone";
    if (SW > 200) text_draw_clip(s, SW, SH, 66, 5, C_MUTED, ttl, SW - 66 - 86);
    /* soft keyboard toggle button */
    fill_rect(s, SW, SH, SW - 124, 6, 18, 14, osk_open ? C_CYAN : 0x2a3766);
    for (int kx = 0; kx < 3; kx++) fill_rect(s, SW, SH, SW - 120 + kx * 5, 9, 3, 3, 0x0a1024);
    fill_rect(s, SW, SH, SW - 120, 14, 10, 2, 0x0a1024);
    /* bottom 3-button navigation bar */
    if (nav_buttons) {
        int ny = SH - NAV_H, third = SW / 3;
        fill_rect(s, SW, SH, 0, ny, SW, NAV_H, 0x0e1533);
        fill_rect(s, SW, SH, 0, ny, SW, 1, 0x24346e);
        for (int b = 0; b < 3; b++) {
            int cx = b * third + third / 2, cy = ny + NAV_H / 2;
            if (b == 0) { /* back: chevron */
                for (int k = 0; k < 8; k++) {
                    fill_rect(s, SW, SH, cx + 3 - k, cy - 8 + k, 2, 2, C_TEXT);
                    fill_rect(s, SW, SH, cx + 3 - k, cy + 7 - k, 2, 2, C_TEXT);
                }
            } else if (b == 1) { /* home: circle-ish ring */
                static const int dx[12] = { 0, 5, 8, 9, 9, 9, 8, 5, 0, -5, -8, -9 };
                static const int dy[12] = { -8, -8, -5, -2, 2, 6, 8, 9, 9, 9, 8, 5 };
                for (int k = 0; k < 12; k++) fill_rect(s, SW, SH, cx + dx[k] - 1, cy + dy[k] - 1, 3, 3, C_TEXT);
                fill_rect(s, SW, SH, cx - 8, cy - 1, 17, 2, C_TEXT);
                fill_rect(s, SW, SH, cx - 1, cy - 8, 2, 17, C_TEXT);
                fill_rect(s, SW, SH, cx - 5, cy - 5, 9, 9, 0x0e1533);
            } else { /* recents: two overlapping windows */
                fill_rect(s, SW, SH, cx - 9, cy - 9, 13, 13, 0x8b96c8);
                fill_rect(s, SW, SH, cx - 6, cy - 6, 8, 8, 0x0e1533);
                fill_rect(s, SW, SH, cx - 4, cy - 3, 13, 13, C_CYAN);
                fill_rect(s, SW, SH, cx - 1, cy, 7, 7, 0x0e1533);
            }
        }
    }
    /* thin gesture hint zone at the bottom when buttons are hidden */
    if (!nav_buttons && nav_gesture) {
        fill_rect(s, SW, SH, SW / 2 - 24, SH - 6, 48, 3, 0x2c3f86);
    }
}

static void draw_recents(unsigned int *s) {
    fill_rect(s, SW, SH, 0, STATUS_H, SW, SH - STATUS_H, 0x05081a);
    text_draw(s, SW, SH, 12, STATUS_H + 10, C_CYAN, "Recent apps");
    if (nwin == 0) text_draw(s, SW, SH, 12, STATUS_H + 56, C_MUTED, "No recent apps");
    for (int i = 0; i < nwin; i++) {
        int x, y, w, h;
        if (!recents_card_rect(i, &x, &y, &w, &h)) break;
        fill_rect(s, SW, SH, x, y, w, h, 0x16214a);
        fill_rect(s, SW, SH, x, y, 4, h, C_BLUE);
        fill_rect(s, SW, SH, x, y, w, 1, 0x2c3f86);
        text_draw_clip(s, SW, SH, x + 14, y + 12, C_TEXT, wins[i].title[0] ? wins[i].title : "Window", w - 24);
        text_draw(s, SW, SH, x + 14, y + 34, C_MUTED, wins[i].minimized ? "background - tap to switch" : "active - tap to switch");
    }
    {
        int bx, by, bw, bh;
        recents_clear_rect(&bx, &by, &bw, &bh);
        fill_rect(s, SW, SH, bx, by, bw, bh, 0x5a2330);
        text_draw(s, SW, SH, bx + (bw - 72) / 2, by + 9, C_TEXT, "Clear all");
    }
}

/* ---------------- control center: quick tiles, notifications, status ---------------- */
static const char *qs_wp[]  = { "aurora", "space", "sunset", "violet", "mono", "solid" };
static const char *qs_wpl[] = { "Aurora", "Deep Space", "Sunset", "Violet", "Mono", "Solid" };
static const char *qs_navv[] = { "both", "buttons", "gesture", "off" };
static const char *qs_navl[] = { "Both", "Buttons", "Gesture", "Off" };

#define MAX_NOTIFS 8
static char notif_hist[MAX_NOTIFS][96];
static int nnotif = 0;

static void notify(const char *msg) {
    for (int i = MAX_NOTIFS - 1; i > 0; i--) memcpy(notif_hist[i], notif_hist[i - 1], sizeof(notif_hist[0]));
    snprintf(notif_hist[0], sizeof(notif_hist[0]), "%.95s", msg ? msg : "");
    if (nnotif < MAX_NOTIFS) nnotif++;
    if (g_dnd) return; /* do not disturb: history only, no toast */
    snprintf(notif, sizeof(notif), "%s", msg ? msg : "");
    notif_until = now_ms() + 3500;
}
static void qs_set_bright(int b) {
    if (b < 10) b = 10;
    if (b > 100) b = 100;
    g_bright = b;
    char v[16];
    snprintf(v, sizeof(v), "%d", b);
    desk_conf_set("brightness", v);
}
static void qs_cycle_bright(void) {
    int b = (g_bright >= 100) ? 25 : (g_bright >= 75 ? 100 : (g_bright >= 50 ? 75 : (g_bright >= 25 ? 50 : 25)));
    qs_set_bright(b);
}
static void qs_cycle_wallpaper(void) {
    int cur = 0;
    for (int i = 0; i < 6; i++) if (strcmp(g_wallpaper, qs_wp[i]) == 0) cur = i;
    int nx = (cur + 1) % 6;
    snprintf(g_wallpaper, sizeof(g_wallpaper), "%s", qs_wp[nx]);
    desk_conf_set("wallpaper", g_wallpaper);
    make_background();
    char m[64];
    snprintf(m, sizeof(m), "Wallpaper: %s", qs_wpl[nx]);
    notify(m);
}
static void qs_cycle_nav(void) {
    int cur = 0;
    for (int i = 0; i < 4; i++) if (strcmp(g_nav, qs_navv[i]) == 0) cur = i;
    int nx = (cur + 1) % 4;
    snprintf(g_nav, sizeof(g_nav), "%s", qs_navv[nx]);
    desk_conf_set("nav", g_nav);
    apply_nav_conf();
    char m[64];
    snprintf(m, sizeof(m), "Navigation: %s", qs_navl[nx]);
    notify(m);
}
static void qs_toggle_dnd(void) {
    g_dnd = !g_dnd;
    desk_conf_set("dnd", g_dnd ? "1" : "0");
    notify(g_dnd ? "Do not disturb: on" : "Do not disturb: off");
}
static const char *qs_nav_label(void) {
    for (int i = 0; i < 4; i++) if (strcmp(g_nav, qs_navv[i]) == 0) return qs_navl[i];
    if (nav_buttons && nav_gesture) return "Both";
    if (nav_buttons) return "Buttons";
    if (nav_gesture) return "Gesture";
    return "Off";
}
static const char *qs_wp_label(void) {
    for (int i = 0; i < 6; i++) if (strcmp(g_wallpaper, qs_wp[i]) == 0) return qs_wpl[i];
    return qs_wpl[0];
}
static void net_status(char *out, size_t sz) {
    snprintf(out, sz, "Net: offline");
    struct ifaddrs *ifs = NULL;
    if (getifaddrs(&ifs) != 0) return;
    for (struct ifaddrs *ifa = ifs; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
        if (ifa->ifa_flags & IFF_LOOPBACK) continue;
        if (!(ifa->ifa_flags & IFF_UP)) continue;
        char ip[INET_ADDRSTRLEN] = "";
        struct sockaddr_in *sin = (struct sockaddr_in *)ifa->ifa_addr;
        inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip));
        snprintf(out, sz, "Net: %s %s", ifa->ifa_name, ip);
        break;
    }
    freeifaddrs(ifs);
}
static void qs_rect(int *x, int *y, int *w, int *h) {
    if (mobile) { *w = SW - 16; *h = 432; *x = 8; *y = SH - NAV_H - *h - 8; }
    else { *w = 380; *h = 432; *x = SW - *w - 12; *y = SH - PANEL_H - *h - 12; }
}
static void qs_tile_rect(int qx, int qy, int qw, int i, int *tx, int *ty, int *tw, int *th) {
    int cols = 4, gap = 6;
    int bw = (qw - 28 - gap * (cols - 1)) / cols;
    *tx = qx + 14 + (i % cols) * (bw + gap);
    *ty = qy + 116 + (i / cols) * 48;
    *tw = bw;
    *th = 40;
}
static int qs_click(int x, int y) {
    int qx, qy, qw, qh;
    qs_rect(&qx, &qy, &qw, &qh);
    if (x < qx || x > qx + qw || y < qy || y > qy + qh) { qs_open = 0; return 1; }
    if (y >= qy + 54 && y <= qy + 68 && x >= qx + 14 && x <= qx + qw - 14) {
        qs_set_bright(10 + (x - (qx + 14)) * 90 / (qw - 28));
        return 1;
    }
    if (y >= qy + 74 && y < qy + 102) {
        if (x >= qx + 14 && x < qx + 60) { qs_set_bright(g_bright - 10); return 1; }
        if (x >= qx + 66 && x < qx + 112) { qs_set_bright(g_bright + 10); return 1; }
    }
    /* Clear notifications button */
    if (y >= qy + 210 && y < qy + 234 && x >= qx + qw - 78 && x < qx + qw - 14) {
        nnotif = 0;
        notif[0] = 0;
        notif_until = 0;
        return 1;
    }
    for (int i = 0; i < 8; i++) {
        int tx, ty, tw, th;
        qs_tile_rect(qx, qy, qw, i, &tx, &ty, &tw, &th);
        if (x < tx || x >= tx + tw || y < ty || y >= ty + th) continue;
        switch (i) {
        case 0: qs_cycle_bright(); break;
        case 1: qs_cycle_wallpaper(); break;
        case 2: qs_cycle_nav(); break;
        case 3: qs_toggle_dnd(); break;
        case 4: qs_open = 0; take_screenshot(); break;
        case 5: qs_open = 0; launch_app("/usr/bin/aurora-settings"); break;
        case 6: qs_open = 0; launch_app("aetherctl reboot"); break;
        case 7: qs_open = 0; launch_app("aetherctl poweroff"); break;
        }
        return 1;
    }
    return 1;
}
static void draw_qs(unsigned int *s) {
    for (int i = 0; i < SW * SH; i++) {
        unsigned int c = s[i];
        s[i] = (c >> 1) & 0x7f7f7f;
    }
    int qx, qy, qw, qh;
    qs_rect(&qx, &qy, &qw, &qh);
    fill_rect(s, SW, SH, qx + 4, qy + 4, qw, qh, 0x050816);
    fill_rect(s, SW, SH, qx, qy, qw, qh, C_PANEL);
    fill_rect(s, SW, SH, qx, qy, qw, 1, C_BLUE);
    fill_rect(s, SW, SH, qx, qy + qh - 1, qw, 1, C_BLUE);
    fill_rect(s, SW, SH, qx, qy, 1, qh, C_BLUE);
    fill_rect(s, SW, SH, qx + qw - 1, qy, 1, qh, C_BLUE);
    text_draw(s, SW, SH, qx + 14, qy + 10, C_CYAN, "Control center");
    if (qw > 330) text_draw_clip(s, SW, SH, qx + qw - 174, qy + 10, C_MUTED, "tap outside to close", 164);
    /* brightness row */
    char t[96];
    snprintf(t, sizeof(t), "Brightness %d%%", g_bright);
    text_draw(s, SW, SH, qx + 14, qy + 34, C_TEXT, t);
    fill_rect(s, SW, SH, qx + 14, qy + 54, qw - 28, 14, 0x1b2450);
    fill_rect(s, SW, SH, qx + 14, qy + 54, (qw - 28) * g_bright / 100, 14, C_CYAN);
    fill_rect(s, SW, SH, qx + 14, qy + 74, 46, 28, 0x22305f);
    text_draw(s, SW, SH, qx + 33, qy + 80, C_TEXT, "-");
    fill_rect(s, SW, SH, qx + 66, qy + 74, 46, 28, 0x22305f);
    text_draw(s, SW, SH, qx + 85, qy + 80, C_TEXT, "+");
    /* quick tiles 4x2 */
    for (int i = 0; i < 8; i++) {
        int tx, ty, tw, th;
        qs_tile_rect(qx, qy, qw, i, &tx, &ty, &tw, &th);
        unsigned int bg = 0x16214a;
        if (i == 3 && g_dnd) bg = 0x24346e;
        if (i == 6 || i == 7) bg = 0x5a2330;
        fill_rect(s, SW, SH, tx, ty, tw, th, bg);
        fill_rect(s, SW, SH, tx, ty, tw, 1, 0x2c3f86);
        switch (i) {
        case 0: snprintf(t, sizeof(t), "Bright %d%%", g_bright); break;
        case 1: snprintf(t, sizeof(t), "Wall: %s", qs_wp_label()); break;
        case 2: snprintf(t, sizeof(t), "Nav: %s", qs_nav_label()); break;
        case 3: snprintf(t, sizeof(t), "DND: %s", g_dnd ? "on" : "off"); break;
        case 4: snprintf(t, sizeof(t), "Shot"); break;
        case 5: snprintf(t, sizeof(t), "Settings"); break;
        case 6: snprintf(t, sizeof(t), "Reboot"); break;
        case 7: snprintf(t, sizeof(t), "Power off"); break;
        }
        int lw = (int)strlen(t) * 8;
        int lx = tx + (tw - lw) / 2;
        if (lx < tx + 4) lx = tx + 4;
        text_draw_clip(s, SW, SH, lx, ty + 12, C_TEXT, t, tw - 6);
    }
    /* notifications */
    snprintf(t, sizeof(t), "Notifications (%d)", nnotif);
    text_draw(s, SW, SH, qx + 14, qy + 216, C_CYAN, t);
    fill_rect(s, SW, SH, qx + qw - 78, qy + 210, 64, 24, 0x22305f);
    text_draw(s, SW, SH, qx + qw - 70, qy + 214, C_TEXT, "Clear");
    if (nnotif == 0) text_draw(s, SW, SH, qx + 16, qy + 242, C_MUTED, "(no notifications)");
    for (int i = 0; i < nnotif && i < 7; i++) {
        int y = qy + 240 + i * 22;
        if (y + 18 > qy + qh - 30) break;
        fill_rect(s, SW, SH, qx + 14, y + 4, 3, 14, i == 0 ? C_CYAN : 0x3a4a8a);
        text_draw_clip(s, SW, SH, qx + 24, y + 2, C_TEXT, notif_hist[i], qw - 44);
    }
    /* status line */
    char net[80];
    net_status(net, sizeof(net));
    long up = 0;
    FILE *uf = fopen("/proc/uptime", "r");
    if (uf) { if (fscanf(uf, "%ld", &up) != 1) up = 0; fclose(uf); }
    char bls[16] = "locked";
    FILE *bf = fopen("/etc/aether/bootloader.conf", "r");
    if (bf) {
        char bl[64];
        while (fgets(bl, sizeof(bl), bf)) {
            if (strncmp(bl, "state=", 6) == 0) {
                size_t ll = strlen(bl + 6);
                while (ll > 0 && (bl[6 + ll - 1] == '\n' || bl[6 + ll - 1] == '\r')) bl[6 + --ll] = 0;
                snprintf(bls, sizeof(bls), "%.12s", bl + 6);
            }
        }
        fclose(bf);
    }
    snprintf(t, sizeof(t), "%s   BL: %s   up %ldm", net, bls, up / 60);
    fill_rect(s, SW, SH, qx, qy + qh - 28, qw, 1, 0x24346e);
    text_draw_clip(s, SW, SH, qx + 14, qy + qh - 22, C_MUTED, t, qw - 28);
}
static void draw_toast(unsigned int *s) {
    if (!notif[0]) return;
    int maxch = (SW - 40) / 8;
    char t[64];
    snprintf(t, sizeof(t), "%.*s", maxch, notif);
    int w = (int)strlen(t) * 8 + 24;
    int x = (SW - w) / 2, y = (mobile ? STATUS_H : 0) + 10;
    fill_rect(s, SW, SH, x, y, w, 30, 0x1e2c5e);
    fill_rect(s, SW, SH, x, y, 3, 30, C_CYAN);
    text_draw(s, SW, SH, x + 12, y + 7, C_TEXT, t);
}

/* ---------------- overlays: permissions, app menu, app info, open with ---------------- */
static void dim_screen(unsigned int *s) {
    for (int i = 0; i < SW * SH; i++) {
        unsigned int c = s[i];
        s[i] = (c >> 1) & 0x7f7f7f;
    }
}
static void card_box(unsigned int *s, int x, int y, int w, int h) {
    fill_rect(s, SW, SH, x + 4, y + 4, w, h, 0x050816);
    fill_rect(s, SW, SH, x, y, w, h, C_PANEL);
    fill_rect(s, SW, SH, x, y, w, 1, C_BLUE);
    fill_rect(s, SW, SH, x, y + h - 1, w, 1, C_BLUE);
    fill_rect(s, SW, SH, x, y, 1, h, C_BLUE);
    fill_rect(s, SW, SH, x + w - 1, y, 1, h, C_BLUE);
}
static void cbtn(unsigned int *s, int x, int y, int w, int h, const char *lbl, unsigned int bg) {
    fill_rect(s, SW, SH, x, y, w, h, bg);
    int tw = (int)strlen(lbl) * 8;
    if (tw > w - 6) tw = w - 6;
    text_draw_clip(s, SW, SH, x + (w - tw) / 2, y + (h - 16) / 2, C_TEXT, lbl, w - 6);
}
static void draw_perm_prompt(unsigned int *s) {
    dim_screen(s);
    int w = (SW < 560) ? SW - 16 : 440;
    int h = 136 + pp_n * 22;
    int x = (SW - w) / 2, y = (SH - h) / 2;
    card_box(s, x, y, w, h);
    text_draw(s, SW, SH, x + 14, y + 10, C_CYAN, "Permission request");
    char t[160];
    snprintf(t, sizeof(t), "%.60s wants access to:", pp_app);
    text_draw_clip(s, SW, SH, x + 14, y + 34, C_TEXT, t, w - 28);
    for (int i = 0; i < pp_n; i++) {
        snprintf(t, sizeof(t), "  - %.20s", pp_list[i]);
        text_draw(s, SW, SH, x + 14, y + 58 + i * 22, 0xffb347, t);
    }
    int by = y + h - 46;
    cbtn(s, x + 14, by, (w - 40) / 2, 34, "Deny", 0x5a2330);
    cbtn(s, x + 26 + (w - 40) / 2, by, (w - 40) / 2, 34, "Allow", 0x1f6b46);
}
static void perm_request_show(const char *appname, const char *exec, const char *pkg, const char *missing) {
    pp_n = 0;
    pp_missing[0] = 0;
    char buf[168];
    snprintf(buf, sizeof(buf), "%s", missing ? missing : "");
    char *save = NULL;
    for (char *t = strtok_r(buf, ", ", &save); t && pp_n < 8; t = strtok_r(NULL, ", ", &save)) {
        snprintf(pp_list[pp_n], 24, "%s", t);
        pp_n++;
    }
    if (pp_n == 0) return;
    pp_open = 1;
    snprintf(pp_app, sizeof(pp_app), "%s", appname ? appname : "Application");
    snprintf(pp_pkg, sizeof(pp_pkg), "%s", pkg ? pkg : "*");
    snprintf(pp_exec, sizeof(pp_exec), "%s", exec ? exec : "");
}
static int perm_prompt_click(int x, int y) {
    int w = (SW < 560) ? SW - 16 : 440;
    int h = 136 + pp_n * 22;
    int gx = (SW - w) / 2, gy = (SH - h) / 2;
    if (x < gx || x > gx + w || y < gy || y > gy + h) return 1;
    int by = gy + h - 46;
    if (y >= by && y < by + 34) {
        int half = (w - 40) / 2;
        if (x >= gx + 14 && x < gx + 14 + half) { /* Deny */
            pp_open = 0;
            pp_exec[0] = 0;
            notify("Permission denied");
            return 1;
        }
        if (x >= gx + 26 + half && x < gx + 26 + 2 * half) { /* Allow */
            for (int i = 0; i < pp_n; i++) perm_grant(pp_pkg, pp_list[i]);
            char msg[96];
            snprintf(msg, sizeof(msg), "Permission granted: %.60s", pp_missing);
            notify(msg);
            char ex[200];
            snprintf(ex, sizeof(ex), "%s", pp_exec);
            char pk[64];
            snprintf(pk, sizeof(pk), "%s", pp_pkg);
            pp_open = 0;
            pp_exec[0] = 0;
            if (ex[0]) launch_raw(ex, pk);
            return 1;
        }
    }
    return 1;
}
/* uninstall through aetherd (runs `aet remove` as root; the desktop user cannot) */
static void do_uninstall(const char *pkg) {
    char cmd[200], rb[512];
    snprintf(cmd, sizeof(cmd), "uninstall %s", pkg);
    if (aetherd_cmd_str(cmd, rb, sizeof(rb)) == 0) notify("Uninstalled");
    else notify("Uninstall failed");
    reload_apps();
}
static void menu_geom(int *x, int *y, int *w, int *h) {
    *w = (SW < 340) ? SW - 20 : 280;
    *h = 172;
    *x = (SW - *w) / 2;
    *y = (SH - *h) / 2;
}
static void draw_menu(unsigned int *s) {
    dim_screen(s);
    int x, y, w, h;
    menu_geom(&x, &y, &w, &h);
    card_box(s, x, y, w, h);
    const char *nm = (menu_idx >= 0 && menu_idx < napps) ? apps[menu_idx].name : "App";
    text_draw_clip(s, SW, SH, x + 14, y + 10, C_CYAN, nm, w - 28);
    cbtn(s, x + 14, y + 38, w - 28, 34, "App info", 0x22305f);
    cbtn(s, x + 14, y + 78, w - 28, 34, "Uninstall", 0x5a2330);
    cbtn(s, x + 14, y + 118, w - 28, 34, "Cancel", 0x16214a);
}
static int menu_click(int x, int y) {
    int mx_, my_, mw, mh;
    menu_geom(&mx_, &my_, &mw, &mh);
    if (x < mx_ || x > mx_ + mw || y < my_ || y > my_ + mh) { menu_open = 0; return 1; }
    if (y >= my_ + 38 && y < my_ + 72) { /* App info */
        ai_open = 1;
        ai_idx = menu_idx;
        menu_open = 0;
        appinfo_refresh();
        return 1;
    }
    if (y >= my_ + 78 && y < my_ + 112) { /* Uninstall */
        if (menu_idx >= 0 && menu_idx < napps && apps[menu_idx].pkg[0]) {
            do_uninstall(apps[menu_idx].pkg);
        } else {
            notify("System app cannot be uninstalled");
        }
        menu_open = 0;
        menu_idx = -1;
        return 1;
    }
    menu_open = 0;
    return 1;
}
static int ai_rows(void) {
    int r = ai_nperm > 4 ? 4 : ai_nperm;
    return r < 1 ? 1 : r;
}
static int ai_by1(int y) { return y + 134 + ai_rows() * 32 + 6; }
static int ai_by2(int y) { return ai_by1(y) + 40; }
static void ai_geom(int *x, int *y, int *w, int *h) {
    *w = (SW < 460) ? SW - 16 : 400;
    int hh = ai_by2(0) + 34 + 12;
    if (hh > SH - 8) hh = SH - 8;
    *h = hh;
    *x = (SW - *w) / 2;
    *y = (SH - *h) / 2;
}
static void draw_appinfo(unsigned int *s) {
    dim_screen(s);
    int x, y, w, h;
    ai_geom(&x, &y, &w, &h);
    card_box(s, x, y, w, h);
    const char *nm = (ai_idx >= 0 && ai_idx < napps) ? apps[ai_idx].name : "App";
    text_draw_clip(s, SW, SH, x + 14, y + 8, C_CYAN, nm, w - 28);
    char t[220];
    if (ai_idx >= 0 && ai_idx < napps && apps[ai_idx].pkg[0]) {
        const char *pkg = apps[ai_idx].pkg;
        snprintf(t, sizeof(t), "Package: %.60s", pkg);
        text_draw_clip(s, SW, SH, x + 14, y + 30, C_MUTED, t, w - 28);
        snprintf(t, sizeof(t), "Version: %.20s   Size: %s", ai_version[0] ? ai_version : "?", ai_size[0] ? ai_size : "?");
        text_draw_clip(s, SW, SH, x + 14, y + 50, C_MUTED, t, w - 28);
        if (ai_shared[0]) snprintf(t, sizeof(t), "Account: shared \"%.20s\"  UID: %d", ai_shared, ai_uid);
        else snprintf(t, sizeof(t), "Account: private  UID: %d", ai_uid);
        text_draw_clip(s, SW, SH, x + 14, y + 70, C_TEXT, t, w - 28);
        if (ai_shared[0]) snprintf(t, sizeof(t), "Data: ~/.apps/shared/%.20s", ai_shared);
        else snprintf(t, sizeof(t), "Data: ~/.apps/%.60s", pkg);
        text_draw_clip(s, SW, SH, x + 14, y + 90, C_MUTED, t, w - 28);
        text_draw(s, SW, SH, x + 14, y + 112, C_TEXT, "Permissions:");
        for (int i = 0; i < ai_nperm && i < 4; i++) {
            int ry = y + 134 + i * 32;
            snprintf(t, sizeof(t), "%.20s", ai_perms[i]);
            text_draw_clip(s, SW, SH, x + 16, ry + 6, C_TEXT, t, w - 120);
            cbtn(s, x + w - 100, ry, 86, 26, ai_granted[i] ? "Revoke" : "Grant", ai_granted[i] ? 0x1f6b46 : 0x22305f);
        }
        if (ai_nperm == 0) text_draw(s, SW, SH, x + 16, y + 136, C_MUTED, "(no permissions requested)");
    } else {
        text_draw(s, SW, SH, x + 14, y + 32, C_MUTED, "System application (no sandbox)");
    }
    int b1 = ai_by1(y), b2 = ai_by2(y);
    int half = (w - 40) / 2;
    cbtn(s, x + 14, b1, half, 34, "Clear data", 0x22305f);
    cbtn(s, x + 26 + half, b1, half, 34, "Uninstall", 0x5a2330);
    cbtn(s, x + 14, b2, w - 28, 34, "Close", 0x16214a);
}
static int appinfo_click(int x, int y) {
    int gx, gy, gw, gh;
    ai_geom(&gx, &gy, &gw, &gh);
    if (x < gx || x > gx + gw || y < gy || y > gy + gh) { ai_open = 0; return 1; }
    int have = (ai_idx >= 0 && ai_idx < napps && apps[ai_idx].pkg[0]);
    const char *pkg = have ? apps[ai_idx].pkg : "";
    if (have) {
        for (int i = 0; i < ai_nperm && i < 4; i++) {
            int ry = gy + 134 + i * 32;
            if (y >= ry && y < ry + 26 && x >= gx + gw - 100 && x < gx + gw - 14) {
                if (ai_granted[i]) perm_revoke(pkg, ai_perms[i]);
                else perm_grant(pkg, ai_perms[i]);
                ai_granted[i] = !ai_granted[i];
                return 1;
            }
        }
    }
    int b1 = ai_by1(gy), b2 = ai_by2(gy);
    int half = (gw - 40) / 2;
    if (y >= b1 && y < b1 + 34) {
        if (x >= gx + 14 && x < gx + 14 + half) { /* Clear data */
            if (have) {
                char cmd[200], key[80], rb[64];
                char sh[32] = "";
                appinfo_get(pkg, "shared_user", sh, sizeof(sh));
                if (sh[0]) snprintf(key, sizeof(key), "shared:%s", sh);
                else snprintf(key, sizeof(key), "%s", pkg);
                snprintf(cmd, sizeof(cmd), "clear-data %s", key);
                if (aetherd_cmd_str(cmd, rb, sizeof(rb)) == 0) notify("App data cleared");
                else notify("Clear data failed");
            }
            return 1;
        }
        if (x >= gx + 26 + half) { /* Uninstall */
            if (have) {
                do_uninstall(pkg);
                ai_open = 0;
                launcher_open = 1;
            } else notify("System app cannot be uninstalled");
            return 1;
        }
        return 1;
    }
    if (y >= b2 && y < b2 + 34) { ai_open = 0; return 1; }
    return 1;
}
static void ow_geom(int *x, int *y, int *w, int *h) {
    *w = (SW < 400) ? SW - 16 : 360;
    *h = 180;
    *x = (SW - *w) / 2;
    *y = (SH - *h) / 2;
}
static void openwith_show(Win *t, const char *path) {
    (void)t;
    snprintf(ow_path, sizeof(ow_path), "%s", path ? path : "");
    ow_kind = 0;
    ow_open = 1;
}
static void draw_openwith(unsigned int *s) {
    dim_screen(s);
    int x, y, w, h;
    ow_geom(&x, &y, &w, &h);
    card_box(s, x, y, w, h);
    text_draw(s, SW, SH, x + 14, y + 10, C_CYAN, "Open with");
    const char *bn = strrchr(ow_path, '/');
    bn = bn ? bn + 1 : ow_path;
    char t[220];
    snprintf(t, sizeof(t), "File: %.60s", bn);
    text_draw_clip(s, SW, SH, x + 14, y + 34, C_MUTED, t, w - 28);
    cbtn(s, x + 14, y + 62, w - 28, 36, "Package Installer", 0x22305f);
    text_draw_clip(s, SW, SH, x + 16, y + 104, C_MUTED, "Installs .axp / .asp packages (asks for agreement)", w - 30);
    cbtn(s, x + 14, y + 130, w - 28, 34, "Cancel", 0x16214a);
}
static int openwith_click(int x, int y) {
    int gx, gy, gw, gh;
    ow_geom(&gx, &gy, &gw, &gh);
    if (x < gx || x > gx + gw || y < gy || y > gy + gh) { ow_open = 0; return 1; }
    if (y >= gy + 62 && y < gy + 98) {
        ow_open = 0;
        int safe = ow_path[0] == '/';
        for (const char *q = ow_path; *q; q++)
            if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '.' || *q == '_' || *q == '-' || *q == '/')) safe = 0;
        if (!safe) { notify("Invalid file path"); return 1; }
        char cmd[320];
        snprintf(cmd, sizeof(cmd), "/usr/bin/aurora-installer '%s'", ow_path);
        launch_app(cmd);
        return 1;
    }
    if (y >= gy + 130 && y < gy + 164) ow_open = 0;
    return 1;
}

/* ---------------- lock screen + soft keyboard ---------------- */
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
    if (g_lock_pw[0]) {
        size_t pl = strlen(pwbuf);
        if (pl > 16) pl = 16;
        int bx = SW / 2 - (int)(pl * 14) / 2;
        for (size_t i = 0; i < pl; i++) fill_rect(s, SW, SH, bx + (int)i * 14, ly + 48, 8, 8, C_CYAN);
        const char *hint = "Enter password to unlock";
        text_draw(s, SW, SH, (SW - text_w(hint)) / 2, SH - 64, C_MUTED, hint);
    } else {
        const char *hint = "Tap or press Enter to unlock";
        text_draw(s, SW, SH, (SW - text_w(hint)) / 2, SH - 64, C_MUTED, hint);
    }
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

static void rec_toggle(void) {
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
    fprintf(f, "P6\n%d %d\n255\n", SW, SH);
    for (int i = 0; i < SW * SH; i++) {
        unsigned int c = screen[i];
        unsigned char rgb[3] = { (unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void render(void) {
    memcpy(screen, bg, (size_t)SW * SH * 4);
    if (launcher_open) {
        fill_rect(screen, SW, SH, 0, 0, SW, SH, 0x05081a);
        /* subtle re-blend: dim bg */
        for (int i = 0; i < SW * SH; i++) {
            unsigned int d = screen[i], b = bg[i];
            screen[i] = lerp_color(b, d, 150, 255);
        }
    }
    for (int i = 0; i < nwin; i++) {
        Win *t = &wins[i];
        if (t->minimized || !t->created) continue;
        int active = (i == nwin - 1);
        fill_rect(screen, SW, SH, t->x + 4, t->y + 4, t->w, t->h, 0x050816);
        fill_rect(screen, SW, SH, t->x, t->y, t->w, t->h, active ? C_TITLE : C_TITLE_IDLE);
        if (t->surf) blit_rect(screen, SW, SH, t->x, t->y + TITLE_H, t->surf, t->cw, 0, 0, t->cw, t->ch);
        /* border */
        unsigned int bc = active ? C_BLUE : 0x2a3766;
        fill_rect(screen, SW, SH, t->x, t->y, t->w, 1, bc);
        fill_rect(screen, SW, SH, t->x, t->y + t->h - 1, t->w, 1, bc);
        fill_rect(screen, SW, SH, t->x, t->y, 1, t->h, bc);
        fill_rect(screen, SW, SH, t->x + t->w - 1, t->y, 1, t->h, bc);
        /* title bar decorations */
        fill_rect(screen, SW, SH, t->x + 8, t->y + 8, 8, 8, active ? C_CYAN : C_BLUE);
        text_draw_clip(screen, SW, SH, t->x + 22, t->y + 4, C_TEXT, t->title, t->w - 60);
        /* close button */
        fill_rect(screen, SW, SH, t->x + t->w - 22, t->y + 4, 18, 16, active ? 0x8c2f4a : 0x3a2a44);
        text_draw(screen, SW, SH, t->x + t->w - 18, t->y + 4, C_TEXT, "x");
    }
    /* panel (desktop) or phone chrome (status bar + navigation bar) */
    int py = SH - PANEL_H;
    if (mobile) {
        draw_mobile_chrome(screen);
    } else {
    fill_rect(screen, SW, SH, 0, py, SW, PANEL_H, C_PANEL);
    fill_rect(screen, SW, SH, 0, py, SW, 1, C_BLUE);
    /* start button */
    fill_rect(screen, SW, SH, 8, py + 6, 84, 28, C_BLUE);
    fill_rect(screen, SW, SH, 8, py + 6, 84, 2, C_CYAN);
    text_draw(screen, SW, SH, 18, py + 12, C_TEXT, "Aether");
    /* task buttons */
    for (int i = 0; i < nwin && i < 6; i++) {
        int bx, bw;
        panel_task_rect(i, &bx, &bw);
        if (bx + bw > SW - 100) break;
        int active = (i == nwin - 1);
        fill_rect(screen, SW, SH, bx, py + 6, bw, 28, active ? 0x24346e : 0x182252);
        fill_rect(screen, SW, SH, bx, py + 6, 3, 28, active ? C_CYAN : 0x3a4a8a);
        text_draw_clip(screen, SW, SH, bx + 10, py + 12, C_TEXT, wins[i].title, bw - 16);
    }
    /* clock */
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char ck[16];
    snprintf(ck, sizeof(ck), "%02d:%02d", tm->tm_hour, tm->tm_min);
    text_draw(screen, SW, SH, SW - 60, py + 12, C_TEXT, ck);
    }
    if (recents_open) draw_recents(screen);
    if (qs_open) draw_qs(screen);
    if (notif[0] && now_ms() < notif_until) draw_toast(screen);
    if (ow_open) draw_openwith(screen);
    if (ai_open) draw_appinfo(screen);
    if (menu_open) draw_menu(screen);
    if (pp_open) draw_perm_prompt(screen);

    if (launcher_open) {
        text_draw(screen, SW, SH, 40, 30, C_CYAN, "Aether");
        text_draw(screen, SW, SH, 40 + text_w("Aether") + 12, 30, C_MUTED, "Launcher  -  Esc to close");
        for (int i = 0; i < ntiles; i++) {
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
    }
    if (mobile && osk_open && !locked) draw_osk(screen);
    if (locked) draw_lock(screen);
    /* pointer */
    for (int yy = 0; yy < 12; yy++) {
        for (int xx = 0; xx < 8; xx++) {
            if (xx <= yy / 2 && !(xx == 0 && yy > 0)) {
                int px = mx + xx, pyy = my + yy;
                if (px >= 0 && px < SW && pyy >= 0 && pyy < SH) {
                    if (xx == 0 || yy - xx * 2 < 2) screen[(long)pyy * SW + px] = 0xffffff;
                }
            }
        }
    }
}

static void present(void) {
    if (fake || !fbmem) return;
    int bri = g_bright; if (bri < 10) bri = 10; if (bri > 100) bri = 100;
    if (fb_bpp == 32) {
        if (bri >= 100) {
            for (int y = 0; y < SH; y++)
                memcpy(fbmem + (long)y * fb_line + 0, screen + (long)y * SW, (size_t)SW * 4);
        } else {
            /* software display brightness (no backlight hardware in QEMU) */
            unsigned int lut[256];
            for (int i = 0; i < 256; i++) lut[i] = (unsigned int)(i * bri / 100);
            for (int y = 0; y < SH; y++) {
                unsigned int *dst = (unsigned int *)(fbmem + (long)y * fb_line);
                const unsigned int *src = screen + (long)y * SW;
                for (int x = 0; x < SW; x++) {
                    unsigned int c = src[x];
                    dst[x] = (lut[(c >> 16) & 255] << 16) | (lut[(c >> 8) & 255] << 8) | lut[c & 255];
                }
            }
        }
    } else if (fb_bpp == 16) {
        unsigned short *d = (unsigned short *)fbmem;
        int stride = fb_line / 2;
        for (int y = 0; y < SH; y++)
            for (int x = 0; x < SW; x++) {
                unsigned int c = screen[(long)y * SW + x];
                unsigned int r = (c >> 19) & 0x1f, g = (c >> 10) & 0x3f, b = (c >> 3) & 0x1f;
                if (bri < 100) { r = r * bri / 100; g = g * bri / 100; b = b * bri / 100; }
                d[(long)y * stride + x] = (unsigned short)((r << 11) | (g << 5) | b);
            }
    }
    if (drm_fd >= 0) {
        struct aether_drm_mode_fb_dirty_cmd df;
        memset(&df, 0, sizeof(df));
        df.fb_id = drm_fb_id;
        ioctl(drm_fd, AETHER_DRM_IOCTL_MODE_DIRTYFB, &df);
    }
}

static void write_ppm(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SW, SH);
    for (int i = 0; i < SW * SH; i++) {
        unsigned int c = screen[i];
        unsigned char rgb[3] = { (unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    fprintf(stderr, "aurora-desktop: screenshot saved to %s (%dx%d)\n", path, SW, SH);
}

/* ---------------- setup ---------------- */
/* ---------------- VNC/RFB 3.8 server (proot / phone-container display) ----------------
 * Enabled with AURORA_VNC=1 (port AURORA_VNC_PORT or 5900). No framebuffer device is
 * needed: screen memory is served directly as raw 32bpp pixels to any VNC client
 * (AVNC, RealVNC, noVNC). Input (pointer + keysym) is fed into the desktop input path. */
static int vnc_listen = -1, vnc_client = -1, vnc_state = 0;
static unsigned char vnc_in[4096];
static int vnc_inlen = 0;
static void vnc_start(void) {
    const char *us = getenv("AURORA_VNC_SOCK");
    vnc_listen = socket(AF_UNIX, SOCK_STREAM, 0);
    if (vnc_listen < 0) return;
    if (us && *us) {
        /* unix-socket VNC endpoint (Tiny Container: filesDir/tmp/.tiny.vnc) */
        struct sockaddr_un ua;
        memset(&ua, 0, sizeof(ua));
        ua.sun_family = AF_UNIX;
        strncpy(ua.sun_path, us, sizeof(ua.sun_path) - 1);
        unlink(us);
        if (bind(vnc_listen, (struct sockaddr *)&ua, sizeof(ua)) < 0 || listen(vnc_listen, 2) < 0) {
            close(vnc_listen);
            vnc_listen = -1;
            return;
        }
        chmod(us, 0666);
        fprintf(stderr, "aurora-desktop: VNC server on unix:%s (%dx%d)\n", us, SW, SH);
        return;
    }
    close(vnc_listen);
    vnc_listen = socket(AF_INET, SOCK_STREAM, 0);
    if (vnc_listen < 0) return;
    int one = 1;
    setsockopt(vnc_listen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    int port = 5900;
    const char *pe = getenv("AURORA_VNC_PORT");
    if (pe && *pe) port = atoi(pe);
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((unsigned short)port);
    if (bind(vnc_listen, (struct sockaddr *)&a, sizeof(a)) < 0 || listen(vnc_listen, 2) < 0) {
        close(vnc_listen);
        vnc_listen = -1;
        return;
    }
    fprintf(stderr, "aurora-desktop: VNC server on 127.0.0.1:%d (%dx%d)\n", port, SW, SH);
}
static void vnc_send(const void *buf, size_t n) {
    if (vnc_client < 0) return;
    const unsigned char *p = (const unsigned char *)buf;
    while (n > 0) {
        ssize_t w = send(vnc_client, p, n, MSG_NOSIGNAL);
        if (w <= 0) { close(vnc_client); vnc_client = -1; vnc_state = 0; return; }
        p += w; n -= (size_t)w;
    }
}
static void vnc_send_u16(unsigned v) { unsigned char b[2] = { (unsigned char)(v >> 8), (unsigned char)v }; vnc_send(b, 2); }
static void vnc_send_u32(unsigned v) { unsigned char b[4] = { (unsigned char)(v >> 24), (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v }; vnc_send(b, 4); }
static void vnc_send_frame(void) {
    render();
    unsigned char hdr[16];
    hdr[0] = 0; hdr[1] = 0; hdr[2] = 0; hdr[3] = 1;          /* FramebufferUpdate, 1 rect */
    hdr[4] = 0; hdr[5] = 0; hdr[6] = 0; hdr[7] = 0;          /* x, y */
    hdr[8] = (unsigned char)(SW >> 8); hdr[9] = (unsigned char)SW;
    hdr[10] = (unsigned char)(SH >> 8); hdr[11] = (unsigned char)SH;
    hdr[12] = 0; hdr[13] = 0; hdr[14] = 0; hdr[15] = 0;      /* Raw encoding */
    vnc_send(hdr, 16);
    vnc_send(screen, (size_t)SW * SH * 4);
}
static int vnc_keysym_to_key(unsigned ks) {
    if (ks >= 0x20 && ks < 0x7f) return (int)ks;
    switch (ks) {
    case 0xff08: return AGP_KEY_BACKSPACE;
    case 0xff09: return AGP_KEY_TAB;
    case 0xff0d: return AGP_KEY_ENTER;
    case 0xff1b: return AGP_KEY_ESC;
    case 0xff51: return AGP_KEY_LEFT;
    case 0xff52: return AGP_KEY_UP;
    case 0xff53: return AGP_KEY_RIGHT;
    case 0xff54: return AGP_KEY_DOWN;
    default: return 0;
    }
}
static void vnc_consume(int n) {
    if (n <= 0 || n > vnc_inlen) return;
    memmove(vnc_in, vnc_in + n, (size_t)(vnc_inlen - n));
    vnc_inlen -= n;
}
static void vnc_process(void) {
    if (vnc_client < 0) return;
    for (;;) {
        if (vnc_state == 0) { /* waiting client version (12 bytes) */
            if (vnc_inlen < 12) return;
            vnc_consume(12);
            unsigned char sec[2] = { 1, 1 }; /* 1 type: None */
            vnc_send(sec, 2);
            vnc_state = 1;
        } else if (vnc_state == 1) { /* waiting chosen security type (1) */
            if (vnc_inlen < 1) return;
            vnc_consume(1);
            unsigned char ok[4] = { 0, 0, 0, 0 };
            vnc_send(ok, 4);
            vnc_state = 2;
        } else if (vnc_state == 2) { /* ClientInit (1) then send ServerInit */
            if (vnc_inlen < 1) return;
            vnc_consume(1);
            vnc_send_u16((unsigned)SW);
            vnc_send_u16((unsigned)SH);
            unsigned char pf[16] = { 32, 24, 0, 1, 0, 255, 0, 255, 0, 255, 16, 8, 0, 0, 0, 0 };
            vnc_send(pf, 16);
            const char *nm = "Aether Linux Desktop";
            vnc_send_u32((unsigned)strlen(nm));
            vnc_send(nm, strlen(nm));
            vnc_state = 3;
        } else if (vnc_state == 3) { /* normal messages */
            if (vnc_inlen < 1) return;
            unsigned char type = vnc_in[0];
            if (type == 0) { /* SetPixelFormat: 20 bytes */
                if (vnc_inlen < 20) return;
                vnc_consume(20);
            } else if (type == 2) { /* SetEncodings: 4 + 4*n */
                if (vnc_inlen < 4) return;
                int n = (vnc_in[2] << 8) | vnc_in[3];
                if (vnc_inlen < 4 + n * 4) return;
                vnc_consume(4 + n * 4);
            } else if (type == 3) { /* FramebufferUpdateRequest: 10 bytes */
                if (vnc_inlen < 10) return;
                int inc = vnc_in[1];
                vnc_consume(10);
                (void)inc;
                vnc_send_frame();
            } else if (type == 4) { /* KeyEvent: 8 bytes */
                if (vnc_inlen < 8) return;
                int down = vnc_in[1];
                unsigned ks = ((unsigned)vnc_in[4] << 24) | ((unsigned)vnc_in[5] << 16) | ((unsigned)vnc_in[6] << 8) | vnc_in[7];
                vnc_consume(8);
                if (down) { int k = vnc_keysym_to_key(ks); if (k) key_press(k); }
            } else if (type == 5) { /* PointerEvent: 6 bytes */
                if (vnc_inlen < 6) return;
                unsigned mask = vnc_in[1];
                int x = (vnc_in[2] << 8) | vnc_in[3];
                int y = (vnc_in[4] << 8) | vnc_in[5];
                vnc_consume(6);
                static unsigned prev_mask = 0;
                if (x >= SW) x = SW - 1;
                if (y >= SH) y = SH - 1;
                if (x != mx || y != my) { mx = x; my = y; mouse_event(0, 0); }
                if ((mask & 1) && !(prev_mask & 1)) mouse_event(1, 1);
                else if (!(mask & 1) && (prev_mask & 1)) mouse_event(2, 1);
                prev_mask = mask;
            } else { /* unknown: drop connection */
                close(vnc_client); vnc_client = -1; vnc_state = 0; return;
            }
        }
    }
}
static void vnc_accept(void) {
    int c = accept(vnc_listen, NULL, NULL);
    if (c < 0) return;
    if (vnc_client >= 0) close(vnc_client);
    vnc_client = c;
    vnc_state = 0;
    vnc_inlen = 0;
    static const char ver[] = "RFB 003.008\n";
    vnc_send(ver, 12);
}
static void vnc_readable(void) {
    if (vnc_client < 0) return;
    if (vnc_inlen >= (int)sizeof(vnc_in)) vnc_inlen = 0;
    ssize_t r = recv(vnc_client, vnc_in + vnc_inlen, sizeof(vnc_in) - (size_t)vnc_inlen, MSG_DONTWAIT);
    if (r == 0) { close(vnc_client); vnc_client = -1; vnc_state = 0; return; }
    if (r < 0) return; /* EAGAIN: spurious wakeup */
    vnc_inlen += (int)r;
    vnc_process();
}

/* ---------------- DRM/KMS backend (dumb buffer, no libdrm) ---------------- */
static int try_drm_display(void) {
    static const char *paths[] = { "/dev/dri/card0", "/dev/dri/card1", NULL };
    for (int pi = 0; paths[pi]; pi++) {
        int fd = open(paths[pi], O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        struct aether_drm_mode_card_res res;
        memset(&res, 0, sizeof(res));
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) { close(fd); continue; }
        if (res.count_connectors == 0 || res.count_crtcs == 0 || res.count_connectors > 32 || res.count_crtcs > 32) { close(fd); continue; }
        uint32_t conns[32], crtcs[32], encs[32], fbs[32];
        memset(&res, 0, sizeof(res));
        res.connector_id_ptr = (uint64_t)(uintptr_t)conns;
        res.crtc_id_ptr = (uint64_t)(uintptr_t)crtcs;
        res.encoder_id_ptr = (uint64_t)(uintptr_t)encs;
        res.fb_id_ptr = (uint64_t)(uintptr_t)fbs;
        res.count_connectors = 32; res.count_crtcs = 32; res.count_encoders = 32; res.count_fbs = 32;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) { close(fd); continue; }
        int found = 0;
        struct aether_drm_mode_modeinfo chosen;
        memset(&chosen, 0, sizeof(chosen));
        uint32_t chosen_conn = 0, chosen_enc = 0;
        for (uint32_t ci = 0; ci < res.count_connectors && ci < 32 && !found; ci++) {
            struct aether_drm_mode_get_connector c;
            memset(&c, 0, sizeof(c));
            c.connector_id = conns[ci];
            if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0) continue;
            if (c.connection != AETHER_DRM_MODE_CONNECTED || c.count_modes == 0 || c.count_modes > 128) continue;
            struct aether_drm_mode_modeinfo modes[128];
            struct aether_drm_mode_get_connector c2;
            memset(&c2, 0, sizeof(c2));
            c2.connector_id = conns[ci];
            c2.modes_ptr = (uint64_t)(uintptr_t)modes;
            c2.count_modes = c.count_modes > 128 ? 128 : c.count_modes;
            if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETCONNECTOR, &c2) < 0) continue;
            int pick = 0;
            for (uint32_t mi = 0; mi < c2.count_modes && mi < 128; mi++) {
                if (modes[mi].flags & AETHER_DRM_MODE_TYPE_PREFERRED) { pick = (int)mi; break; }
                if (modes[mi].hdisplay == 1024 && modes[mi].vdisplay == 768) pick = (int)mi;
            }
            chosen = modes[pick];
            chosen_conn = conns[ci];
            chosen_enc = c2.encoder_id;
            found = 1;
        }
        if (!found) { close(fd); continue; }
        uint32_t crtc = 0;
        if (chosen_enc) {
            struct aether_drm_mode_get_encoder e;
            memset(&e, 0, sizeof(e));
            e.encoder_id = chosen_enc;
            if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETENCODER, &e) == 0 && e.crtc_id) crtc = e.crtc_id;
        }
        if (!crtc && res.count_crtcs > 0) crtc = crtcs[0];
        struct aether_drm_mode_create_dumb cd;
        memset(&cd, 0, sizeof(cd));
        cd.width = chosen.hdisplay; cd.height = chosen.vdisplay; cd.bpp = 32;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_CREATE_DUMB, &cd) < 0) { close(fd); continue; }
        struct aether_drm_mode_map_dumb md;
        memset(&md, 0, sizeof(md));
        md.handle = cd.handle;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_MAP_DUMB, &md) < 0) { close(fd); continue; }
        void *map = mmap(NULL, cd.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)md.offset);
        if (map == MAP_FAILED) { close(fd); continue; }
        struct aether_drm_mode_fb_cmd fb;
        memset(&fb, 0, sizeof(fb));
        fb.width = cd.width; fb.height = cd.height; fb.pitch = cd.pitch; fb.bpp = 32; fb.depth = 24; fb.handle = cd.handle;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_ADDFB, &fb) < 0) { munmap(map, cd.size); close(fd); continue; }
        struct aether_drm_mode_crtc crtc_req;
        memset(&crtc_req, 0, sizeof(crtc_req));
        crtc_req.crtc_id = crtc;
        crtc_req.fb_id = fb.fb_id;
        crtc_req.x = 0; crtc_req.y = 0;
        crtc_req.set_connectors_ptr = (uint64_t)(uintptr_t)&chosen_conn;
        crtc_req.count_connectors = 1;
        crtc_req.mode_valid = 1;
        crtc_req.mode = chosen;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_SETCRTC, &crtc_req) < 0) { munmap(map, cd.size); close(fd); continue; }
        drm_fd = fd;
        drm_fb_id = fb.fb_id;
        drm_crtc_id = crtc;
        drm_conn_id = chosen_conn;
        drm_map = (unsigned char *)map;
        SW = (int)cd.width; SH = (int)cd.height;
        fb_bpp = 32; fb_line = (int)cd.pitch; fb_size = (int)cd.size;
        fbmem = drm_map;
        return 1;
    }
    return 0;
}

static void setup_display(void) {
    const char *fke = getenv("AURORA_FAKE");
    fake = (fke && *fke && strcmp(fke, "0") != 0) ? 1 : 0;
    if (fake) {
        const char *w = getenv("AURORA_W"), *h = getenv("AURORA_H");
        if (w) SW = atoi(w);
        if (h) SH = atoi(h);
        screen = (unsigned int *)malloc((size_t)SW * SH * 4);
        return;
    }
    {
        const char *ve = getenv("AURORA_VNC");
        if (ve && *ve && strcmp(ve, "0") != 0) {
            const char *w = getenv("AURORA_W"), *h = getenv("AURORA_H");
            if (w) SW = atoi(w);
            if (h) SH = atoi(h);
            screen = (unsigned int *)malloc((size_t)SW * SH * 4);
            memset(screen, 0, (size_t)SW * SH * 4);
            vnc_start();
            fprintf(stderr, "aurora-desktop: vnc/headless %dx%d\n", SW, SH);
            return;
        }
    }
    if (!getenv("AURORA_FBDEV") && try_drm_display()) {
        screen = (unsigned int *)malloc((size_t)SW * SH * 4);
        fprintf(stderr, "aurora-desktop: drm/kms %dx%d 32bpp pitch=%d (card fd %d)\n", SW, SH, fb_line, drm_fd);
        return;
    }
    fbfd = open("/dev/fb0", O_RDWR);
    if (fbfd < 0) { fprintf(stderr, "aurora-desktop: cannot open /dev/fb0: %s\n", strerror(errno)); exit(1); }
    struct fb_var_screeninfo vi;
    struct fb_fix_screeninfo fi;
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vi) < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fi) < 0) {
        perror("aurora-desktop: fb ioctl"); exit(1);
    }
    SW = (int)vi.xres; SH = (int)vi.yres; fb_bpp = (int)vi.bits_per_pixel; fb_line = (int)fi.line_length;
    fb_size = fb_line * SH;
    if (fb_size <= 0) fb_size = SW * SH * 4;
    fbmem = (unsigned char *)mmap(NULL, (size_t)fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fbmem == MAP_FAILED) { perror("aurora-desktop: mmap fb"); exit(1); }
    screen = (unsigned int *)malloc((size_t)SW * SH * 4);
    fprintf(stderr, "aurora-desktop: fbdev %dx%d %dbpp stride=%d\n", SW, SH, fb_bpp, fb_line);
}

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
static int cmdline_has(const char *key) {
    FILE *f = fopen("/proc/cmdline", "r");
    if (!f) return 0;
    char buf[1024];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    buf[n] = 0;
    fclose(f);
    return strstr(buf, key) != NULL;
}
static void load_desktop_conf(void) {
    const char *p = getenv("AETHER_DESKTOP_CONF");
    if (!p || !*p) p = "/etc/aether/desktop.conf";
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[200];
    while (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        if (!line[0] || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (strcmp(k, "brightness") == 0) { int b = atoi(v); if (b < 10) b = 10; if (b > 100) b = 100; g_bright = b; }
        else if (strcmp(k, "wallpaper") == 0) { if (*v) snprintf(g_wallpaper, sizeof(g_wallpaper), "%.15s", v); }
        else if (strcmp(k, "accent") == 0) { unsigned int c = (unsigned int)strtoul(v, NULL, 0); if (c) C_CYAN = c; }
        else if (strcmp(k, "nav") == 0) snprintf(g_nav, sizeof(g_nav), "%.9s", v);
        else if (strcmp(k, "dnd") == 0) g_dnd = atoi(v) ? 1 : 0;
        else if (strcmp(k, "lock") == 0) g_lock_enabled = atoi(v) ? 1 : 0;
        else if (strcmp(k, "lock_pw") == 0) snprintf(g_lock_pw, sizeof(g_lock_pw), "%.79s", v);
    }
    fclose(f);
}
static void apply_nav_conf(void) {
    if (!g_nav[0]) return;
    if (strcmp(g_nav, "buttons") == 0) { nav_buttons = 1; nav_gesture = 0; }
    else if (strcmp(g_nav, "gesture") == 0) { nav_buttons = 0; nav_gesture = 1; }
    else if (strcmp(g_nav, "both") == 0) { nav_buttons = 1; nav_gesture = 1; }
    else if (strcmp(g_nav, "off") == 0) { nav_buttons = 0; nav_gesture = 0; }
}
static void setup_mobile(void) {
    const char *m = getenv("AURORA_MOBILE");
    const char *n = getenv("AURORA_NAV");
    if (m && *m && strcmp(m, "0") != 0) mobile = 1;
    if (cmdline_has("aether.mobile=1")) mobile = 1;
    if (SW < 600 && SH > SW) mobile = 1; /* portrait framebuffer => phone layout */
    if (n && strcmp(n, "gesture") == 0) nav_buttons = 0;
    else if (n && strcmp(n, "buttons") == 0) nav_gesture = 0;
    load_desktop_conf();
    apply_nav_conf();
    fprintf(stderr, "aurora-desktop: mode=%s nav=%s%s\n", mobile ? "phone" : "desktop",
            nav_buttons ? "buttons" : "", nav_gesture ? (nav_buttons ? "+gesture" : "gesture") : "");
}

static void setup_input(void) {
    if (fake) return;
    DIR *d = opendir("/dev/input");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) && nev < MAX_EVFDS) {
        if (strncmp(de->d_name, "event", 5) != 0) continue;
        char path[256];
        snprintf(path, sizeof(path), "/dev/input/%s", de->d_name);
        int fd = open(path, O_RDWR | O_NONBLOCK);
        if (fd < 0) fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        struct input_absinfo ai;
        if (ioctl(fd, EVIOCGABS(ABS_X), &ai) == 0 && ai.maximum > 0) absxmax[nev] = ai.maximum;
        if (ioctl(fd, EVIOCGABS(ABS_Y), &ai) == 0 && ai.maximum > 0) absymax[nev] = ai.maximum;
        evfds[nev++] = fd;
    }
    closedir(d);
    fprintf(stderr, "aurora-desktop: %d input device(s)\n", nev);
}

static void setup_socket(void) {
    const char *sp = getenv("AURORA_SOCK");
    if (!sp || !*sp) sp = AGP_SOCK_DEFAULT;
    unlink(sp);
    listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listen_fd < 0) { perror("aurora-desktop: socket"); exit(1); }
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    strncpy(a.sun_path, sp, sizeof(a.sun_path) - 1);
    if (bind(listen_fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
        /* /run may be unwritable (proot, unprivileged user): fall back to /tmp */
        sp = "/tmp/aurora.sock";
        unlink(sp);
        memset(&a, 0, sizeof(a));
        a.sun_family = AF_UNIX;
        strncpy(a.sun_path, sp, sizeof(a.sun_path) - 1);
        if (bind(listen_fd, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("aurora-desktop: bind"); exit(1); }
    }
    setenv("AURORA_SOCK", sp, 1);   /* child apps inherit the same socket path */
    chmod(sp, 0666);
    listen(listen_fd, 16);
}

int main(void) {
    signal(SIGTERM, on_sig);
    signal(SIGINT, on_sig);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
    shot_path = getenv("AURORA_SHOT");
    demo_mode = getenv("AURORA_DEMO") && *getenv("AURORA_DEMO") ? atoi(getenv("AURORA_DEMO")) : 0;
    setup_display();
    setup_mobile();
    if (getenv("AURORA_LOCK_DEMO")) locked = 1;
    else if (g_lock_enabled && !demo_mode) locked = 1;
    make_background();
    load_apps();
    folders_load();
    build_tiles();
    setup_socket();
    setup_input();
    if (getenv("AURORA_QS")) qs_open = 1;
    if (getenv("AURORA_DEMO_OSK")) osk_open = 1;
    if (getenv("AURORA_DEMO_LOCK")) locked = 1;
    render();
    present();
    fprintf(stderr, "AURORA_READY %dx%d apps=%d wins=%d\n", SW, SH, napps, nwin);
    fflush(stderr);
    printf("AURORA_READY\n");
    fflush(stdout);
    {
        int cfd = open("/dev/console", O_WRONLY | O_NOCTTY);
        if (cfd >= 0) { ssize_t r = write(cfd, "AURORA_READY\n", 13); (void)r; close(cfd); }
    }

    int frame = 0;
    int demo_launched = 0;
    while (g_run) {
        struct pollfd pfds[2 + MAX_WIN + MAX_EVFDS];
        int nf = 0;
        int idx_map[2 + MAX_WIN + MAX_EVFDS]; /* >=0: win idx, -1 listen, -2 evdev (use map2) */
        int idx_map2[2 + MAX_WIN + MAX_EVFDS];
        pfds[nf].fd = listen_fd; pfds[nf].events = POLLIN; pfds[nf].revents = 0; idx_map[nf] = -1; idx_map2[nf] = 0; nf++;
        if (vnc_listen >= 0) { pfds[nf].fd = vnc_listen; pfds[nf].events = POLLIN; pfds[nf].revents = 0; idx_map[nf] = -3; idx_map2[nf] = 0; nf++; }
        if (vnc_client >= 0) { pfds[nf].fd = vnc_client; pfds[nf].events = POLLIN; pfds[nf].revents = 0; idx_map[nf] = -4; idx_map2[nf] = 0; nf++; }
        for (int i = 0; i < nwin; i++) {
            pfds[nf].fd = wins[i].fd; pfds[nf].events = POLLIN; pfds[nf].revents = 0;
            idx_map[nf] = i; idx_map2[nf] = 0; nf++;
        }
        for (int i = 0; i < nev; i++) {
            pfds[nf].fd = evfds[i]; pfds[nf].events = POLLIN; pfds[nf].revents = 0;
            idx_map[nf] = -2; idx_map2[nf] = i; nf++;
        }
        int pr = poll(pfds, (nfds_t)nf, 30);
        int dirty = 0;
        if (pr > 0) {
            for (int i = 0; i < nf; i++) {
                if (!(pfds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
                if (idx_map[i] == -3) { vnc_accept(); dirty = 1; continue; }
                if (idx_map[i] == -4) { vnc_readable(); dirty = 1; continue; }
                if (idx_map[i] == -1) {
                    int cfd = accept(listen_fd, NULL, NULL);
                    if (cfd >= 0) {
                        fcntl(cfd, F_SETFL, fcntl(cfd, F_GETFL) | O_NONBLOCK);
                        if (win_new(cfd) < 0) close(cfd);
                        dirty = 1;
                    }
                } else if (idx_map[i] >= 0) {
                    /* win index may shift if a prior fd event destroyed a window; verify fd */
                    int wi = idx_map[i];
                    if (wi < nwin && wins[wi].fd == pfds[i].fd) { client_readable(wi); dirty = 1; }
                    else {
                        for (int k = 0; k < nwin; k++) if (wins[k].fd == pfds[i].fd) { client_readable(k); dirty = 1; break; }
                    }
                } else {
                    int evi = idx_map2[i];
                    if (evi < nev) { handle_evdev(evi); dirty = 1; }
                }
            }
        }
        for (int i = 0; i < nwin; i++) if (wins[i].dirty) { dirty = 1; wins[i].dirty = 0; }
        time_t now = time(NULL);
        struct tm *tm = localtime(&now);
        if (tm->tm_min != clock_last_min) { clock_last_min = tm->tm_min; dirty = 1; }
        if (now_ms() - g_cfg_last >= 700) {
            char oldwall[24];
            snprintf(oldwall, sizeof(oldwall), "%s", g_wallpaper);
            g_cfg_last = now_ms();
            load_desktop_conf();
            apply_nav_conf();
            if (strcmp(oldwall, g_wallpaper) != 0) { make_background(); dirty = 1; }
            dirty = 1; /* cheap full redraw also refreshes accent colour */
        }
        if (notif_until) {
            if (now_ms() < notif_until) dirty = 1;
            else if (now_ms() > notif_until + 200) notif_until = 0;
        }
        if (lp_armed && !lp_moved && lp_idx >= 0 && now_ms() - lp_t0 >= 550) {
            if (lp_idx < ntiles && tiles[lp_idx].kind == 0) { menu_open = 1; menu_idx = tiles[lp_idx].app; }
            else if (lp_idx < ntiles && tiles[lp_idx].kind == 1) { folder_open = tiles[lp_idx].folder; }
            lp_armed = 0; dirty = 1;
        }
        if (dirty) { render(); present(); }
        if (rec_on && now_ms() - rec_last >= 250) { render(); present(); rec_tick(); }
        frame++;
        if (demo_mode) {
            if (!demo_launched && frame == 10) {
                demo_launched = 1;
                const char *appexec = getenv("AURORA_DEMO_APP");
                if (!appexec || !*appexec) appexec = "/usr/bin/aurora-about";
                launch_app(appexec);
                /* open launcher too if requested */
                if (getenv("AURORA_DEMO_LAUNCHER")) launcher_open = 1;
                render(); present();
                dirty = 1;
            }
            if (frame == 70) {
                if (shot_path && *shot_path) write_ppm(shot_path);
                break;
            }
        }
    }
    for (int i = 0; i < nwin; i++) win_destroy(0);
    if (listen_fd >= 0) close(listen_fd);
    return 0;
}
