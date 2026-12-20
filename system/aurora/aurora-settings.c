/* aurora-settings — Aurora settings: display brightness, wallpaper & accent colour,
 * navigation mode (phone), one-tap system update, about. Settings persist in
 * /etc/aether/desktop.conf (bind-mounted on the persistent disk by aetherd). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <time.h>
#include "../common/ui.h"

#define PAGE_HOME    0
#define PAGE_DISPLAY 1
#define PAGE_APPEAR  2
#define PAGE_NAV     3
#define PAGE_UPDATE  4
#define PAGE_ABOUT   5

#define ACCENT_CYAN   0x7df9ffu
#define ACCENT_BLUE   0x5b8cffu
#define ACCENT_PURPLE 0xb66bffu
#define ACCENT_GREEN  0x5ee39au
#define ACCENT_AMBER  0xffb347u
#define ACCENT_PINK   0xff6bb5u

static Ui ui;
static int page = PAGE_HOME;
static char status[192] = "";
static int status_kind = 0; /* 0 info, 1 ok, 2 error */

static const char *wp_names[]  = { "aurora", "space", "sunset", "violet", "mono", "solid" };
static const char *wp_labels[] = { "Aurora (default)", "Deep Space", "Sunset", "Violet Nebula", "Monochrome", "Solid Midnight" };
#define NUM_WP 6
static const unsigned int ac_colors[] = { ACCENT_CYAN, ACCENT_BLUE, ACCENT_PURPLE, ACCENT_GREEN, ACCENT_AMBER, ACCENT_PINK };
static const char *ac_names[] = { "Cyan", "Blue", "Purple", "Green", "Amber", "Pink" };
#define NUM_AC 6
static const char *nav_vals[]   = { "both", "buttons", "gesture", "off" };
static const char *nav_labels[] = { "3-button bar + gestures", "3-button bar only", "Gestures only (full-screen)", "Off" };
#define NUM_NAV 4

static const char *home_titles[] = { "Display", "Appearance", "Navigation", "System Update", "About" };
static const char *home_subs[]   = { "Brightness & screen", "Wallpaper & accent colour", "Phone navigation: buttons / gestures",
                                      "Check and install updates in one tap", "Version & system information" };
#define NUM_HOME 5

/* ---------------- desktop.conf ---------------- */
static const char *conf_path(void) {
    const char *e = getenv("AETHER_DESKTOP_CONF");
    return (e && *e) ? e : "/etc/aether/desktop.conf";
}
static void conf_get_str(const char *key, char *out, size_t sz, const char *def) {
    snprintf(out, sz, "%s", def);
    FILE *f = fopen(conf_path(), "r");
    if (!f) return;
    char line[200];
    while (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (strcmp(line, key) == 0) { snprintf(out, sz, "%s", eq + 1); break; }
    }
    fclose(f);
}
static int conf_get_int(const char *key, int def) {
    char v[32], d[32];
    snprintf(d, sizeof(d), "%d", def);
    conf_get_str(key, v, sizeof(v), d);
    return atoi(v);
}
static void conf_set(const char *key, const char *val) {
    char buf[4096];
    size_t blen = 0;
    FILE *f = fopen(conf_path(), "r");
    if (f) {
        blen = fread(buf, 1, sizeof(buf) - 1, f);
        buf[blen] = 0;
        fclose(f);
    } else buf[0] = 0;
    char out[4600];
    size_t olen = 0, kl = strlen(key);
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        size_t ll = nl ? (size_t)(nl - p) : strlen(p);
        int replace = (ll > kl && strncmp(p, key, kl) == 0 && p[kl] == '=');
        if (!replace && ll > 0) {
            if (olen + ll + 1 < sizeof(out)) {
                memcpy(out + olen, p, ll); olen += ll; out[olen++] = '\n';
            }
        }
        p = nl ? nl + 1 : p + ll;
    }
    olen += (size_t)snprintf(out + olen, sizeof(out) - olen, "%s=%s\n", key, val);
    int fd = open(conf_path(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        ssize_t r = write(fd, out, olen);
        (void)r;
        close(fd);
    }
}

/* ---------------- async job (aet update / upgrade) ---------------- */
static pid_t job_pid = -1;
static int job_fd = -1;
static int job_kind = 0; /* 1 = check, 2 = install all */
static char job_out[4096];
static size_t job_olen = 0;

static void start_cmd(int kind, const char *shcmd, const char *msg) {
    if (job_pid > 0) { snprintf(status, sizeof(status), "Busy, please wait..."); status_kind = 0; return; }
    int pfd[2];
    if (pipe(pfd) < 0) return;
    pid_t p = fork();
    if (p == 0) {
        close(pfd[0]);
        dup2(pfd[1], 1); dup2(pfd[1], 2);
        close(pfd[1]);
        setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin", 1);
        setenv("HOME", "/home/aether", 1);
        execl("/bin/sh", "sh", "-c", shcmd, (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, O_NONBLOCK);
    job_pid = p; job_fd = pfd[0]; job_kind = kind;
    job_olen = 0; job_out[0] = 0;
    snprintf(status, sizeof(status), "%s", msg);
    status_kind = 0;
}
static void pump_job(void) {
    if (job_fd < 0) return;
    char tmp[256];
    ssize_t n;
    while ((n = read(job_fd, tmp, sizeof(tmp))) > 0) {
        for (ssize_t i = 0; i < n && job_olen < sizeof(job_out) - 1; i++) job_out[job_olen++] = tmp[i];
        job_out[job_olen] = 0;
    }
    int st = 0;
    if (job_pid > 0 && waitpid(job_pid, &st, WNOHANG) == job_pid) {
        int ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;
        if (job_kind == 1) {
            if (!ok) { snprintf(status, sizeof(status), "Update check failed (offline?)"); status_kind = 2; }
            else if (strstr(job_out, "update(s) available")) {
                const char *l = strstr(job_out, "aet: "); /* show the summary line */
                snprintf(status, sizeof(status), "%.120s", l ? l : "Updates available - press 'Install all updates'");
                status_kind = 0;
            } else { snprintf(status, sizeof(status), "System is up to date"); status_kind = 1; }
        } else {
            snprintf(status, sizeof(status), "%s", ok ? "All updates installed" : "Update failed (see log)");
            status_kind = ok ? 1 : 2;
        }
        close(job_fd);
        job_fd = -1; job_pid = -1; job_kind = 0;
    }
}

/* ---------------- system info ---------------- */
static void first_line_of(const char *path, char *out, size_t sz) {
    snprintf(out, sz, "(unavailable)");
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, (int)sz, f)) {
        size_t l = strlen(out);
        while (l > 0 && (out[l - 1] == '\n' || out[l - 1] == '\r')) out[--l] = 0;
    }
    fclose(f);
}

/* ---------------- drawing helpers ---------------- */
static void fit(int x, int y, unsigned int c, const char *s, int maxw) {
    char buf[200];
    int maxc = maxw / 8;
    if (maxc < 1) return;
    if (maxc > (int)sizeof(buf) - 1) maxc = (int)sizeof(buf) - 1;
    snprintf(buf, sizeof(buf), "%.*s", maxc, s ? s : "");
    ui_text(&ui, x, y, c, buf);
}
static void draw_header(const char *title) {
    int W = ui.w;
    ui_fill(&ui, 0, 0, W, 32, UI_BAR);
    ui_fill(&ui, 0, 32, W, 1, UI_ACCENT);
    if (page != PAGE_HOME) {
        ui_fill(&ui, 6, 4, 64, 24, 0x22305f);
        ui_text(&ui, 14, 8, UI_TEXT, "< Back");
        fit(80, 9, UI_CYAN, title, W - 88);
    } else {
        ui_text(&ui, 10, 9, UI_CYAN, title);
    }
}
static void draw_status(void) {
    int H = ui.h, W = ui.w;
    ui_fill(&ui, 0, H - 22, W, 22, 0x0e1430);
    ui_fill(&ui, 0, H - 22, W, 1, 0x24346e);
    unsigned int sc = status_kind == 1 ? UI_GREEN : (status_kind == 2 ? 0xff7b7bu : UI_MUTED);
    fit(8, H - 17, sc, status, W - 16);
}
static int row_rect(int i, int *x, int *y, int *w, int *h) {
    *x = 8; *y = 40 + i * 58; *w = ui.w - 16; *h = 52;
    if (*y + *h > ui.h - 26) return 0;
    return 1;
}

/* ---------------- pages ---------------- */
static void render_home(void) {
    draw_header("Settings");
    for (int i = 0; i < NUM_HOME; i++) {
        int x, y, w, h;
        if (!row_rect(i, &x, &y, &w, &h)) break;
        ui_fill(&ui, x, y, w, h, 0x16214a);
        ui_fill(&ui, x, y, 4, h, UI_ACCENT);
        fit(x + 14, y + 10, UI_TEXT, home_titles[i], w - 30);
        fit(x + 14, y + 28, UI_MUTED, home_subs[i], w - 30);
        ui_text(&ui, x + w - 18, y + 18, UI_CYAN, ">");
    }
    draw_status();
}

static int brightness_now(void) {
    int b = conf_get_int("brightness", 100);
    if (b < 10) b = 10;
    if (b >100) b = 100;
    return b;
}
static void set_brightness(int b) {
    if (b < 10) b = 10;
    if (b > 100) b = 100;
    char v[16];
    snprintf(v, sizeof(v), "%d", b);
    conf_set("brightness", v);
    snprintf(status, sizeof(status), "Brightness %d%%", b);
    status_kind = 1;
}
static void render_display(void) {
    int W = ui.w, H = ui.h;
    draw_header("Display");
    int b = brightness_now();
    char t[64];
    snprintf(t, sizeof(t), "Brightness: %d%%", b);
    ui_text(&ui, 16, 48, UI_TEXT, t);
    /* slider track */
    int tx = 16, tw = W - 32, ty = 76, th = 20;
    ui_fill(&ui, tx, ty, tw, th, 0x1b2450);
    ui_fill(&ui, tx, ty, tw * b / 100, th, UI_ACCENT);
    ui_fill(&ui, tx, ty, 1, th, 0x2c3f86);
    ui_fill(&ui, tx + tw - 1, ty, 1, th, 0x2c3f86);
    ui_text(&ui, tx, ty + th + 6, UI_MUTED, "Tap or drag on the bar to change the display brightness");
    /* - / + buttons */
    int by = ty + th + 34, bh = 44;
    ui_fill(&ui, 16, by, 84, bh, 0x22305f);
    ui_text(&ui, 46, by + 14, UI_TEXT, "-");
    ui_fill(&ui, W - 100, by, 84, bh, 0x22305f);
    ui_text(&ui, W - 70, by + 14, UI_TEXT, "+");
    /* presets */
    int py = by + bh + 18;
    int pw = (W - 32 - 3 * 8) / 4;
    const int presets[4] = { 25, 50, 75, 100 };
    for (int i = 0; i < 4; i++) {
        int px = 16 + i * (pw + 8);
        ui_fill(&ui, px, py, pw, 36, (b == presets[i]) ? UI_ACCENT : 0x1b2450);
        char lb[16];
        snprintf(lb, sizeof(lb), "%d%%", presets[i]);
        ui_text(&ui, px + (pw - (int)strlen(lb) * 8) / 2, py + 10, UI_TEXT, lb);
    }
    (void)H;
    draw_status();
}

static int swatch_rect(int i, int *x, int *y, int *w, int *h) {
    int W = ui.w;
    int gap = 6;
    int cw = (W - 32 - gap * (NUM_AC - 1)) / NUM_AC;
    if (cw < 24) cw = 24;
    *x = 16 + i * (cw + gap); *y = 300; *w = cw; *h = 40;
    return 1;
}
static void render_appear(void) {
    int W = ui.w;
    draw_header("Appearance");
    char cur[32];
    conf_get_str("wallpaper", cur, sizeof(cur), "aurora");
    ui_text(&ui, 16, 42, UI_CYAN, "Wallpaper");
    for (int i = 0; i < NUM_WP; i++) {
        int y = 60 + i * 36;
        if (y + 32 > ui.h - 140) break;
        int sel = (strcmp(cur, wp_names[i]) == 0);
        ui_fill(&ui, 16, y, W - 32, 32, sel ? UI_SEL : 0x141d40);
        if (sel) ui_fill(&ui, 16, y, 4, 32, UI_CYAN);
        ui_text(&ui, 30, y + 8, sel ? UI_TEXT : UI_MUTED, wp_labels[i]);
        if (sel) ui_text(&ui, W - 34, y + 8, UI_CYAN, "*");
    }
    ui_text(&ui, 16, 282, UI_CYAN, "Accent colour");
    unsigned int cur_ac = (unsigned int)conf_get_int("accent", (int)ACCENT_CYAN);
    for (int i = 0; i < NUM_AC; i++) {
        int x, y, w, h;
        swatch_rect(i, &x, &y, &w, &h);
        ui_fill(&ui, x, y, w, h, ac_colors[i]);
        if (cur_ac == ac_colors[i]) ui_rect(&ui, x - 2, y - 2, w + 4, h + 4, 0xffffff);
        int nl = (int)strlen(ac_names[i]) * 8;
        if (nl <= w) ui_text(&ui, x + (w - nl) / 2, y + h + 6, UI_MUTED, ac_names[i]);
    }
    draw_status();
}

static void render_nav(void) {
    int W = ui.w;
    draw_header("Navigation");
    char cur[16];
    conf_get_str("nav", cur, sizeof(cur), "both");
    ui_text(&ui, 16, 42, UI_MUTED, "Phone / tablet navigation (applies to the phone edition)");
    for (int i = 0; i < NUM_NAV; i++) {
        int y = 68 + i * 52;
        int sel = (strcmp(cur, nav_vals[i]) == 0);
        ui_fill(&ui, 16, y, W - 32, 44, sel ? UI_SEL : 0x141d40);
        if (sel) ui_fill(&ui, 16, y, 4, 44, UI_CYAN);
        ui_text(&ui, 30, y + 14, sel ? UI_TEXT : UI_MUTED, nav_labels[i]);
        if (sel) ui_text(&ui, W - 34, y + 14, UI_CYAN, "*");
    }
    ui_text(&ui, 16, 68 + NUM_NAV * 52 + 10, UI_MUTED, "Gestures: swipe from edge = Back, swipe up = Home, hold = Recents");
    int ly = 68 + NUM_NAV * 52 + 36;
    int lockv = conf_get_int("lock", 0);
    ui_fill(&ui, 16, ly, W - 32, 40, lockv ? UI_SEL : 0x141d40);
    if (lockv) ui_fill(&ui, 16, ly, 4, 40, UI_CYAN);
    ui_text(&ui, 30, ly + 12, UI_TEXT, "Lock screen on boot");
    ui_text(&ui, W - 66, ly + 12, lockv ? UI_CYAN : UI_MUTED, lockv ? "ON" : "OFF");
    draw_status();
}

static void render_update(void) {
    int W = ui.w, H = ui.h;
    draw_header("System Update");
    char ver[64] = "1.1.0";
    first_line_of("/etc/aether/version", ver, sizeof(ver));
    char t[128];
    snprintf(t, sizeof(t), "Installed: %s", ver);
    fit(16, 44, UI_TEXT, t, W - 32);
    ui_fill(&ui, 16, 72, 220, 40, UI_ACCENT);
    ui_text(&ui, 30, 84, 0xffffff, "Check for updates");
    ui_fill(&ui, 16 + 232, 72, 220, 40, 0x1f6b46);
    ui_text(&ui, 16 + 246, 84, 0xffffff, "Install all updates");
    ui_text(&ui, 16, 122, UI_MUTED, "Uses the official + community repositories configured in /etc/aether/repo.conf");
    /* output log area */
    int ly = 144, lh = H - 22 - 8 - ly;
    if (lh > 20) {
        ui_fill(&ui, 16, ly, W - 32, lh, 0x0b1026);
        ui_fill(&ui, 16, ly, 1, lh, 0x24346e);
        ui_fill(&ui, W - 17, ly, 1, lh, 0x24346e);
        /* last lines of job output */
        int maxch = (W - 56) / 8;
        if (maxch < 4) maxch = 4;
        const int maxlines = lh / 16 - 1;
        char lines[64][100];
        int nl = 0;
        char *p = job_out;
        while (*p && nl < 64) {
            char *e = strchr(p, '\n');
            size_t l = e ? (size_t)(e - p) : strlen(p);
            if (l > (size_t)maxch) l = (size_t)maxch;
            memcpy(lines[nl], p, l);
            lines[nl][l] = 0;
            nl++;
            if (!e) break;
            p = e + 1;
        }
        int start = nl > maxlines ? nl - maxlines : 0;
        if (maxlines < 1) start = nl;
        for (int i = start; i < nl; i++)
            fit(24, ly + 6 + (i - start) * 16, UI_MUTED, lines[i], W - 56);
        if (nl == 0) fit(24, ly + 6, UI_MUTED, "Update log will appear here.", W - 56);
    }
    draw_status();
}

static void render_about(void) {
    int W = ui.w, H = ui.h;
    draw_header("About");
    char buf[160];
    char ver[64] = "1.1.0", kern[96] = "", host[64] = "aether";
    first_line_of("/etc/aether/version", ver, sizeof(ver));
    first_line_of("/proc/sys/kernel/osrelease", kern, sizeof(kern));
    first_line_of("/proc/sys/kernel/hostname", host, sizeof(host));
    int y = 42;
    snprintf(buf, sizeof(buf), "Aether Linux %s", ver); fit(16, y, UI_CYAN, buf, W - 32); y += 22;
    snprintf(buf, sizeof(buf), "Kernel: Linux %s", kern); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
    snprintf(buf, sizeof(buf), "Hostname: %s", host); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
    snprintf(buf, sizeof(buf), "Desktop: Aurora Desktop 1.1.0 \"Ion\""); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
    snprintf(buf, sizeof(buf), "Runtime: AetherRT (.abc bytecode, avm + AOT .oat)"); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
    long up = 0;
    FILE *f = fopen("/proc/uptime", "r");
    if (f) { if (fscanf(f, "%ld", &up) != 1) up = 0; fclose(f); }
    snprintf(buf, sizeof(buf), "Uptime: %ld min %ld s", up / 60, up % 60); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
    snprintf(buf, sizeof(buf), "License: Apache-2.0"); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
    y += 8;
    fit(16, y, UI_MUTED, "Aether Linux is an independent distribution: own init (aetherd),", W - 32); y += 16;
    fit(16, y, UI_MUTED, "package manager (aet), runtime (AetherRT) and Aurora Desktop.", W - 32); y += 16;
    fit(16, y, UI_MUTED, "https://github.com/a737812/aether-linux", W - 32);
    (void)H;
    draw_status();
}

static void render(void) {
    ui_clear(&ui, UI_BG);
    switch (page) {
    case PAGE_HOME:    render_home(); break;
    case PAGE_DISPLAY: render_display(); break;
    case PAGE_APPEAR:  render_appear(); break;
    case PAGE_NAV:     render_nav(); break;
    case PAGE_UPDATE:  render_update(); break;
    case PAGE_ABOUT:   render_about(); break;
    }
    ui_present(&ui);
}

/* ---------------- input ---------------- */
static void click_display(int x, int y) {
    int W = ui.w;
    int tx = 16, tw = W - 32, ty = 76, th = 20;
    if (y >= ty - 8 && y <= ty + th + 8 && x >= tx && x <= tx + tw) {
        int b = 10 + (x - tx) * 90 / tw;
        set_brightness(b);
        return;
    }
    int by = ty + th + 34, bh = 44;
    if (y >= by && y < by + bh) {
        if (x >= 16 && x < 100) { set_brightness(brightness_now() - 5); return; }
        if (x >= W - 100 && x < W - 16) { set_brightness(brightness_now() + 5); return; }
    }
    int py = by + bh + 18;
    if (y >= py && y < py + 36) {
        int pw = (W - 32 - 3 * 8) / 4;
        const int presets[4] = { 25, 50, 75, 100 };
        for (int i = 0; i < 4; i++) {
            int px = 16 + i * (pw + 8);
            if (x >= px && x < px + pw) { set_brightness(presets[i]); return; }
        }
    }
}
static void click_appear(int x, int y) {
    int W = ui.w;
    for (int i = 0; i < NUM_WP; i++) {
        int ry = 60 + i * 36;
        if (y >= ry && y < ry + 32 && x >= 16 && x < W - 16) {
            conf_set("wallpaper", wp_names[i]);
            snprintf(status, sizeof(status), "Wallpaper: %s", wp_labels[i]);
            status_kind = 1;
            return;
        }
    }
    for (int i = 0; i < NUM_AC; i++) {
        int sx, sy, sw, sh;
        swatch_rect(i, &sx, &sy, &sw, &sh);
        if (x >= sx && x < sx + sw && y >= sy && y < sy + sh) {
            char v[16];
            snprintf(v, sizeof(v), "0x%06x", ac_colors[i]);
            conf_set("accent", v);
            snprintf(status, sizeof(status), "Accent colour: %s", ac_names[i]);
            status_kind = 1;
            return;
        }
    }
}
static void click_nav(int x, int y) {
    int W = ui.w;
    int ly = 68 + NUM_NAV * 52 + 36;
    if (y >= ly && y < ly + 40 && x >= 16 && x < W - 16) {
        int lockv = conf_get_int("lock", 0) ? 0 : 1;
        conf_set("lock", lockv ? "1" : "0");
        snprintf(status, sizeof(status), "Lock screen on boot: %s", lockv ? "ON" : "OFF");
        status_kind = 1;
        return;
    }
    for (int i = 0; i < NUM_NAV; i++) {
        int ry = 68 + i * 52;
        if (y >= ry && y < ry + 44 && x >= 16 && x < W - 16) {
            conf_set("nav", nav_vals[i]);
            snprintf(status, sizeof(status), "Navigation: %s", nav_labels[i]);
            status_kind = 1;
            return;
        }
    }
}
static void click_update(int x, int y) {
    if (y >= 72 && y < 112) {
        if (x >= 16 && x < 236) {
            start_cmd(1, "aet update; aet upgrade", "Checking for updates ...");
            return;
        }
        if (x >= 248 && x < 468) {
            start_cmd(2, "aet upgrade --all", "Installing updates ...");
            return;
        }
    }
}
static void handle_click(int x, int y) {
    if (y < 32) {
        if (page != PAGE_HOME && x < 74) { page = PAGE_HOME; }
        return;
    }
    switch (page) {
    case PAGE_HOME:
        for (int i = 0; i < NUM_HOME; i++) {
            int rx, ry, rw, rh;
            if (!row_rect(i, &rx, &ry, &rw, &rh)) break;
            if (x >= rx && x < rx + rw && y >= ry && y < ry + rh) {
                page = i + 1;
                status[0] = 0;
                return;
            }
        }
        break;
    case PAGE_DISPLAY: click_display(x, y); break;
    case PAGE_APPEAR:  click_appear(x, y); break;
    case PAGE_NAV:     click_nav(x, y); break;
    case PAGE_UPDATE:  click_update(x, y); break;
    default: break;
    }
}

int main(void) {
    if (ui_open(&ui, "Settings", 640, 520) < 0) return 1;
    render();
    for (;;) {
        agp_event ev;
        int had = (job_fd >= 0);
        int got = ui_poll(&ui, &ev, job_fd >= 0 ? 60 : 160);
        if (job_fd >= 0) pump_job();
        if (got) {
            if (ev.type == AGP_EV_CLOSE) break;
            if (ev.type == AGP_EV_RESIZE) { render(); continue; }
            if (ev.type == AGP_EV_KEY) {
                int k = ev.v[0];
                if (k == AGP_KEY_ESC) { if (page != PAGE_HOME) { page = PAGE_HOME; render(); } else break; }
            } else if (ev.type == AGP_EV_MOUSE_DOWN) {
                handle_click(ev.v[0], ev.v[1]);
            }
            render();
        } else if (had) render();
    }
    ui_close(&ui);
    return 0;
}
