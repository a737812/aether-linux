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
#include <dirent.h>
#include "../common/ui.h"

#define PAGE_HOME    0
#define PAGE_DISPLAY 1
#define PAGE_APPEAR  2
#define PAGE_NAV     3
#define PAGE_UPDATE  4
#define PAGE_ABOUT   5
#define PAGE_NETWORK 6

#define ACCENT_CYAN   0x7df9ffu
#define ACCENT_BLUE   0x5b8cffu
#define ACCENT_PURPLE 0xb66bffu
#define ACCENT_GREEN  0x5ee39au
#define ACCENT_AMBER  0xffb347u
#define ACCENT_PINK   0xff6bb5u

static Ui ui;
static int page = PAGE_HOME;
static void render_network(void);
static void click_network(int x, int y);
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

static const char *home_titles[] = { "Display", "Appearance", "Navigation", "System Update", "About", "Network" };
static const char *home_subs[]   = { "Brightness, volume & screen", "Wallpaper & accent colour", "Phone navigation: buttons / gestures",
                                      "Check and install updates in one tap", "Version & system information", "Ethernet status & DHCP" };
#define NUM_HOME 6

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
        } else if (job_kind == 3) {
            snprintf(status, sizeof(status), "%s", ok ? "Network configuration applied" : "Network configuration failed (see /var/log/net.log)");
            status_kind = ok ? 1 : 2;
        } else if (job_kind == 5 || job_kind == 6) {
            const char *l = strrchr(job_out, '\n');
            if (l && l[1]) snprintf(status, sizeof(status), "%.150s", l + 1);
            else snprintf(status, sizeof(status), "%.150s", ok ? (job_kind == 5 ? "A/B status ready" : "Rollback done") : "A/B operation failed");
            status_kind = ok ? 1 : 2;
        } else if (job_kind == 4) {
            snprintf(status, sizeof(status), "%s", ok ? "Test tone played via ALSA" : "Audio failed (no ALSA playback device?)");
            status_kind = ok ? 1 : 2;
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
    /* volume row (0..15) - stored in desktop.conf */
    int vy = py + 36 + 18;
    int vol = conf_get_int("volume", 10);
    if (vol < 0) vol = 0;
    if (vol > 15) vol = 15;
    snprintf(t, sizeof(t), "Volume: %d/15", vol);
    ui_text(&ui, 16, vy, UI_TEXT, t);
    ui_fill(&ui, 16, vy + 18, W - 32, 14, 0x1b2450);
    ui_fill(&ui, 16, vy + 18, (W - 32) * vol / 15, 14, UI_ACCENT);
    ui_fill(&ui, 16, vy + 38, 72, 30, 0x22305f);
    ui_text(&ui, 46, vy + 45, UI_TEXT, "-");
    ui_fill(&ui, 96, vy + 38, 72, 30, 0x22305f);
    ui_text(&ui, 126, vy + 45, UI_TEXT, "+");
    ui_fill(&ui, 180, vy + 38, 190, 30, 0x1b6e4a);
    ui_text(&ui, 194, vy + 45, 0xffffff, "Play test sound");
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
    char ver[64] = "2.6.0";
    first_line_of("/etc/aether/version", ver, sizeof(ver));
    char t[128];
    snprintf(t, sizeof(t), "Installed: %s", ver);
    fit(16, 44, UI_TEXT, t, W - 32);
    ui_fill(&ui, 16, 72, 220, 40, UI_ACCENT);
    ui_text(&ui, 30, 84, 0xffffff, "Check for updates");
    ui_fill(&ui, 16 + 232, 72, 220, 40, 0x1f6b46);
    ui_text(&ui, 16 + 246, 84, 0xffffff, "Install all updates");
    ui_fill(&ui, 16, 120, 190, 32, 0x24346e);
    ui_text(&ui, 30, 128, UI_TEXT, "A/B status");
    ui_fill(&ui, 216, 120, 190, 32, 0x5a3d1e);
    ui_text(&ui, 230, 128, 0xffffff, "A/B rollback");
    ui_text(&ui, 16, 160, UI_MUTED, "Uses the official + community repositories configured in /etc/aether/repo.conf");
    /* output log area */
    int ly = 180, lh = H - 22 - 8 - ly;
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
    char ver[64] = "2.6.0", kern[96] = "", host[64] = "aether";
    first_line_of("/etc/aether/version", ver, sizeof(ver));
    first_line_of("/proc/sys/kernel/osrelease", kern, sizeof(kern));
    first_line_of("/proc/sys/kernel/hostname", host, sizeof(host));
    int y = 42;
    snprintf(buf, sizeof(buf), "Aether Linux %s", ver); fit(16, y, UI_CYAN, buf, W - 32); y += 22;
    snprintf(buf, sizeof(buf), "Kernel: Linux %s", kern); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
    snprintf(buf, sizeof(buf), "Hostname: %s", host); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
    snprintf(buf, sizeof(buf), "Desktop: Aurora Desktop 2.6.0 \"Nebula\""); fit(16, y, UI_TEXT, buf, W - 32); y += 18;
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
    case PAGE_NETWORK: render_network(); break;
    }
    ui_present(&ui);
}

/* ---------------- input ---------------- */
static void set_volume(int v) {
    if (v < 0) v = 0;
    if (v > 15) v = 15;
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", v);
    conf_set("volume", buf);
    snprintf(status, sizeof(status), "Volume %d/15", v);
    status_kind = 1;
}
static void click_display(int x, int y) {
    int W = ui.w;
    int tx = 16, tw = W - 32, ty = 76, th = 20;
    {   /* volume buttons */
        int by = ty + th + 34, bh = 44;
        int py = by + bh + 18;
        int vy = py + 36 + 18;
        if (y >= vy + 36 && y < vy + 72) {
            if (x >= 16 && x < 88) { set_volume(conf_get_int("volume", 10) - 1); return; }
            if (x >= 96 && x < 168) { set_volume(conf_get_int("volume", 10) + 1); return; }
            if (x >= 180 && x < 370) { start_cmd(4, "aurora-audio beep 880 350", "Playing test tone ..."); return; }
        }
    }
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
static int net_read_first(const char *path, char *out, size_t osz) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[256];
    if (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        snprintf(out, osz, "%s", line);
    }
    fclose(f);
    return out[0] != 0;
}
static void net_info(char *ifname, size_t nsz, char *state, size_t ssz, char *gw, size_t gsz) {
    snprintf(ifname, nsz, "none"); snprintf(state, ssz, "down"); snprintf(gw, gsz, "-");
    DIR *d = opendir("/sys/class/net");
    if (d) {
        struct dirent *de;
        while ((de = readdir(d))) {
            if (strcmp(de->d_name, "lo") == 0 || de->d_name[0] == '.') continue;
            snprintf(ifname, nsz, "%s", de->d_name);
            char p[128], op[32];
            snprintf(p, sizeof(p), "/sys/class/net/%s/operstate", de->d_name);
            if (net_read_first(p, op, sizeof(op))) snprintf(state, ssz, "%s", op);
            break;
        }
        closedir(d);
    }
    FILE *f = fopen("/proc/net/route", "r");
    if (f) {
        char line[256];
        if (fgets(line, sizeof(line), f)) {
            while (fgets(line, sizeof(line), f)) {
                char ifn[32]; unsigned dest = 0, g = 0; int fl = 0;
                if (sscanf(line, "%31s %x %x %*x %*d %*d %*d %*x %d", ifn, &dest, &g, &fl) >= 3 && dest == 0 && g) {
                    unsigned char b0 = (unsigned char)(g & 255), b1 = (unsigned char)((g >> 8) & 255), b2 = (unsigned char)((g >> 16) & 255), b3 = (unsigned char)((g >> 24) & 255);
                    snprintf(gw, gsz, "%u.%u.%u.%u", b0, b1, b2, b3);
                    break;
                }
            }
        }
        fclose(f);
    }
}
/* ---------------- Network: DHCP / static IP / Wi-Fi editor ---------------- */
#define NET_FIELDS 7
static const char *net_keys[NET_FIELDS] = { "mode", "ip", "netmask", "gateway", "dns", "wifi_ssid", "wifi_psk" };
static const char *net_labels[NET_FIELDS] = { "Mode", "IP address", "Netmask", "Gateway", "DNS", "Wi-Fi SSID", "Wi-Fi password" };
static char net_vals[NET_FIELDS][80];
static int net_loaded = 0;
static int net_editing = -1;
static char net_edit_buf[80];
static const char *net_conf_path(void) {
    const char *e = getenv("AETHER_NET_CONF");
    return (e && *e) ? e : "/etc/aether/net.conf";
}
static void net_conf_load(void) {
    if (net_loaded) return;
    net_loaded = 1;
    snprintf(net_vals[0], sizeof(net_vals[0]), "dhcp");
    for (int i = 1; i < NET_FIELDS; i++) net_vals[i][0] = 0;
    FILE *f = fopen(net_conf_path(), "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq = 0;
        for (int i = 0; i < NET_FIELDS; i++) {
            if (strcmp(line, net_keys[i]) == 0) {
                snprintf(net_vals[i], sizeof(net_vals[i]), "%s", eq + 1);
                break;
            }
        }
    }
    fclose(f);
    if (!net_vals[0][0]) snprintf(net_vals[0], sizeof(net_vals[0]), "dhcp");
}
static int net_conf_save(void) {
    mkdir("/etc/aether", 0755);
    FILE *f = fopen(net_conf_path(), "w");
    if (!f) return -1;
    for (int i = 0; i < NET_FIELDS; i++) fprintf(f, "%s=%s\n", net_keys[i], net_vals[i]);
    fclose(f);
    return 0;
}
static void render_network(void) {
    net_conf_load();
    draw_header("Network");
    int W = ui.w;
    char ifn[32], st[32], gw[32], t[160];
    net_info(ifn, sizeof(ifn), st, sizeof(st), gw, sizeof(gw));
    snprintf(t, sizeof(t), "Interface: %s   Link: %s   Gateway: %s", ifn, st, gw);
    fit(16, 46, strcmp(st, "up") == 0 ? UI_GREEN : UI_MUTED, t, W - 32);
    snprintf(t, sizeof(t), "Mode: %s  (edit fields below, then Apply; static uses IP + gateway/DNS, Wi-Fi uses SSID/password)",
             strcmp(net_vals[0], "static") == 0 ? "static IP" : "DHCP");
    fit(16, 68, UI_MUTED, t, W - 32);
    int fy = 96, bh = 34;
    for (int i = 0; i < NET_FIELDS; i++) {
        ui_text(&ui, 16, fy + 9, UI_MUTED, net_labels[i]);
        int bx = 150, bw = W - 166;
        int active = (net_editing == i);
        ui_fill(&ui, bx, fy, bw, bh, active ? UI_SEL : 0x0b1026);
        ui_rect(&ui, bx, fy, bw, bh, active ? UI_CYAN : 0x24346e);
        char disp[128];
        if (i == 6) {
            /* mask password with bullets */
            size_t l = strlen(net_editing == i ? net_edit_buf : net_vals[i]);
            if (l > 40) l = 40;
            for (size_t j = 0; j < l; j++) disp[j] = '*';
            disp[l] = 0;
            if (active) { disp[l] = '_'; disp[l + 1] = 0; }
        } else if (active) {
            snprintf(disp, sizeof(disp), "%s_", net_edit_buf);
        } else {
            snprintf(disp, sizeof(disp), "%s", net_vals[i]);
        }
        fit(bx + 10, fy + 9, UI_TEXT, disp, bw - 20);
        fy += bh + 4;
    }
    int by = fy + 8, bw2 = (W - 44) / 3;
    if (by + 40 < ui.h - 26) {
        ui_fill(&ui, 16, by, bw2, 38, UI_ACCENT);
        ui_text(&ui, 34, by + 11, 0xffffff, "Apply");
        ui_fill(&ui, 28 + bw2, by, bw2, 38, 0x24346e);
        ui_text(&ui, 46 + bw2, by + 11, UI_TEXT, "Use DHCP");
        ui_fill(&ui, 40 + bw2 * 2, by, bw2, 38, 0x24346e);
        ui_text(&ui, 58 + bw2 * 2, by + 11, UI_TEXT, "Save only");
    }
    draw_status();
}
static void click_network(int x, int y) {
    net_conf_load();
    int W = ui.w, fy = 96, bh = 34;
    if (net_editing >= 0) {
        /* commit current edit on clicking elsewhere */
        snprintf(net_vals[net_editing], sizeof(net_vals[net_editing]), "%s", net_edit_buf);
        net_editing = -1;
    }
    for (int i = 0; i < NET_FIELDS; i++) {
        if (y >= fy && y < fy + bh && x >= 150 && x < W - 16) {
            net_editing = i;
            snprintf(net_edit_buf, sizeof(net_edit_buf), "%s", net_vals[i]);
            snprintf(status, sizeof(status), "Editing %s — type, Enter to confirm, Esc to cancel", net_labels[i]);
            status_kind = 0;
            return;
        }
        fy += bh + 4;
    }
    int by = fy + 8, bw2 = (W - 44) / 3;
    if (y >= by && y < by + 38) {
        if (x >= 16 && x < 16 + bw2) {
            if (strcmp(net_vals[0], "static") == 0 && !net_vals[1][0]) {
                snprintf(status, sizeof(status), "Static mode needs an IP address"); status_kind = 2; return;
            }
            if (net_conf_save() == 0)
                start_cmd(3, "sh /etc/aether/net-start.sh", "Applying network configuration ...");
            else { snprintf(status, sizeof(status), "Cannot write %s", net_conf_path()); status_kind = 2; }
            return;
        }
        if (x >= 28 + bw2 && x < 28 + bw2 * 2) {
            snprintf(net_vals[0], sizeof(net_vals[0]), "dhcp");
            for (int i = 1; i <= 4; i++) net_vals[i][0] = 0;
            if (net_conf_save() == 0)
                start_cmd(3, "sh /etc/aether/net-start.sh", "Switching to DHCP ...");
            return;
        }
        if (x >= 40 + bw2 * 2 && x < 40 + bw2 * 3) {
            if (net_conf_save() == 0) { snprintf(status, sizeof(status), "Saved %s", net_conf_path()); status_kind = 1; }
            else { snprintf(status, sizeof(status), "Cannot write %s", net_conf_path()); status_kind = 2; }
            return;
        }
    }
}
static void network_key(int k) {
    if (net_editing < 0) return;
    size_t l = strlen(net_edit_buf);
    if (k == 13) { /* Enter: commit */
        snprintf(net_vals[net_editing], sizeof(net_vals[net_editing]), "%s", net_edit_buf);
        /* convenience: lowercase/normalise mode */
        if (net_editing == 0 && strcmp(net_vals[0], "static") != 0 && strcmp(net_vals[0], "dhcp") != 0)
            snprintf(net_vals[0], sizeof(net_vals[0]), "dhcp");
        snprintf(status, sizeof(status), "%s set to %s", net_labels[net_editing],
                 net_editing == 6 ? "********" : net_vals[net_editing]);
        status_kind = 1;
        net_editing = -1;
        return;
    }
    if (k == AGP_KEY_ESC) { net_editing = -1; status[0] = 0; return; }
    if (k == AGP_KEY_BACKSPACE || k == 127) {
        if (l > 0) net_edit_buf[l - 1] = 0;
        return;
    }
    if (k >= 32 && k < 127 && l < sizeof(net_edit_buf) - 1) {
        net_edit_buf[l] = (char)k;
        net_edit_buf[l + 1] = 0;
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
    if (y >= 120 && y < 152) {
        if (x >= 16 && x < 206) { start_cmd(5, "aet ab status", "Reading A/B slots ..."); return; }
        if (x >= 216 && x < 406) { start_cmd(6, "aet ab rollback", "Rolling back to the previous A/B slot ..."); return; }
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
    case PAGE_NETWORK: click_network(x, y); break;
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
                if (page == PAGE_NETWORK && net_editing >= 0) {
                    network_key(k);
                } else if (k == AGP_KEY_ESC) {
                    if (page != PAGE_HOME) { page = PAGE_HOME; render(); } else break;
                } else if (page == PAGE_NETWORK) {
                    network_key(k);
                }
            } else if (ev.type == AGP_EV_MOUSE_DOWN) {
                handle_click(ev.v[0], ev.v[1]);
            }
            render();
        } else if (had) render();
    }
    ui_close(&ui);
    return 0;
}
