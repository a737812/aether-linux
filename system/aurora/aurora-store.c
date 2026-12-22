/* aurora-store — Aether Store: Official + Community repositories, one-tap install.
 * Sources come from /etc/aether/repo.conf (tagged official / community) and the
 * offline repository baked into the system image. Installs are performed by aet
 * asynchronously so the UI stays responsive while downloading / verifying / AOT.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "../common/ui.h"

#define MAX_ITEMS 96
#define FOOT_H 22
#define WARN_BG 0x4a1c12u
#define WARN_FG 0xffb347u
#define RED_FG  0xff7b7bu

typedef struct {
    char name[48];
    char kind[12];
    char ver[16];
    char desc[100];
    char file[64];
    int inst;
} Item;

static Ui ui;
static Item items[2][MAX_ITEMS];
static int nitems[2];
static int tab = 0;
static int sel[2] = { 0, 0 };
static int scroll[2] = { 0, 0 };
static char status[192] = "Press R to refresh repositories";
static int status_kind = 0; /* 0 normal, 1 ok, 2 error */

/* background job: one slot shared by install (1) and repository refresh (2) */
static pid_t job_pid = -1;
static int job_fd = -1;
static int job_kind = 0;
static char job_name[48] = "";
static char job_out[1024];
static size_t job_olen = 0;

/* pointer tracking for tap vs drag-scroll */
static int pressing = 0, moved = 0, down_idx = -1, down_y = 0, down_scroll = 0;

static int abs_i(int v) { return v < 0 ? -v : v; }

static const char *state_dir(void) { const char *e = getenv("AET_STATE_DIR"); return (e && *e) ? e : "/var/lib/aet"; }
static const char *local_index_path(void) { const char *e = getenv("AETHER_LOCAL_REPO"); return (e && *e) ? e : "/usr/share/aether/repo/index.txt"; }
static const char *repo_conf_path(void) { const char *e = getenv("AETHER_REPO_CONF"); return (e && *e) ? e : "/etc/aether/repo.conf"; }
static const char *installed_db_path(void) { const char *e = getenv("AET_INSTALLED_DB"); return (e && *e) ? e : "/var/lib/aet/installed.db"; }
static const char *aet_bin(void) { const char *e = getenv("AETHER_AET"); return (e && *e) ? e : "aet"; }

static unsigned url_hash(const char *s) {
    unsigned h = 5381;
    for (; *s; s++) h = h * 33u + (unsigned char)*s;
    return h;
}

static void trim(char *s) {
    size_t l = strlen(s);
    while (l > 0 && (s[l - 1] == '\n' || s[l - 1] == '\r' || s[l - 1] == ' ' || s[l - 1] == '\t')) s[--l] = 0;
}

/* repo index name ("hello") -> installed id ("org.aether.hello"): equal or ".suffix" match */
static int installed_id(const char *name, char *out, size_t osz) {
    FILE *f = fopen(installed_db_path(), "r");
    if (!f) return 0;
    char line[256];
    size_t nl = strlen(name);
    int found = 0;
    while (fgets(line, sizeof(line), f)) {
        char *bar = strchr(line, '|');
        if (!bar) continue;
        size_t idl = (size_t)(bar - line);
        int match = (idl == nl && strncmp(line, name, nl) == 0) ||
                    (idl > nl && line[idl - nl - 1] == '.' && strncmp(line + idl - nl, name, nl) == 0);
        if (match) {
            if (out && osz) {
                size_t c = idl < osz - 1 ? idl : osz - 1;
                memcpy(out, line, c);
                out[c] = 0;
            }
            found = 1;
            break;
        }
    }
    fclose(f);
    return found;
}
static int is_installed(const char *name) { return installed_id(name, NULL, 0); }

static void refresh_installed_flags(void) {
    for (int t = 0; t < 2; t++)
        for (int i = 0; i < nitems[t]; i++)
            items[t][i].inst = is_installed(items[t][i].name);
}

static void parse_index(const char *path, Item *dst, int *n, int max) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof(line), f) && *n < max) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (!l || line[0] == '#') continue;
        char *save = NULL;
        char *name = strtok_r(line, "|", &save);
        if (!name || !*name) continue;
        char *kind = strtok_r(NULL, "|", &save);
        char *ver = strtok_r(NULL, "|", &save);
        char *desc = strtok_r(NULL, "|", &save);
        char *file = strtok_r(NULL, "|", &save);
        if (!file) continue; /* 6th column (sha256) is optional for the UI */
        int dup = 0;
        for (int i = 0; i < *n; i++) if (strcmp(dst[i].name, name) == 0) { dup = 1; break; }
        if (dup) continue;
        Item *it = &dst[(*n)++];
        memset(it, 0, sizeof(*it));
        snprintf(it->name, sizeof(it->name), "%.47s", name);
        snprintf(it->kind, sizeof(it->kind), "%.11s", kind ? kind : "");
        snprintf(it->ver, sizeof(it->ver), "%.15s", ver ? ver : "");
        snprintf(it->desc, sizeof(it->desc), "%.99s", desc ? desc : "");
        snprintf(it->file, sizeof(it->file), "%.63s", file);
    }
    fclose(f);
}

static void load_repo(void) {
    nitems[0] = nitems[1] = 0;
    /* official: offline system repository first, then official remote caches */
    parse_index(local_index_path(), items[0], &nitems[0], MAX_ITEMS);
    FILE *f = fopen(repo_conf_path(), "r");
    if (f) {
        char line[320];
        while (fgets(line, sizeof(line), f)) {
            trim(line);
            if (!line[0] || line[0] == '#') continue;
            int tag = 0;
            char *u = line;
            if (strncmp(line, "community ", 10) == 0) { tag = 1; u = line + 10; }
            else if (strncmp(line, "official ", 9) == 0) { tag = 0; u = line + 9; }
            while (*u == ' ' || *u == '\t') u++;
            if (strncmp(u, "http", 4) != 0) continue;
            char cache[600];
            snprintf(cache, sizeof(cache), "%s/remote/r%08x/index.txt", state_dir(), url_hash(u));
            parse_index(cache, items[tag], &nitems[tag], MAX_ITEMS);
        }
        fclose(f);
    }
    for (int t = 0; t < 2; t++) {
        if (sel[t] >= nitems[t]) sel[t] = nitems[t] > 0 ? nitems[t] - 1 : 0;
        if (sel[t] < 0) sel[t] = 0;
    }
    refresh_installed_flags();
}

static const char *last_line(const char *buf) {
    static char out[160];
    out[0] = 0;
    const char *p = buf, *last = buf;
    while (*p) {
        const char *nl = strchr(p, '\n');
        if (!nl) break;
        if (nl > p) last = p;
        p = nl + 1;
    }
    if (*p) last = p;
    size_t n = 0;
    while (last[n] && last[n] != '\n' && n < sizeof(out) - 1) { out[n] = last[n]; n++; }
    out[n] = 0;
    return out;
}

/* child side: ask aetherd (root) to run a privileged package job and stream its reply */
static void daemon_exec(const char *cmd) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) { printf("error: cannot open socket\n"); _exit(1); }
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof(a.sun_path), "/run/aetherd.sock");
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { printf("error: aetherd is not reachable\n"); _exit(1); }
    if (write(fd, cmd, strlen(cmd)) <= 0) { printf("error: cannot send request\n"); _exit(1); }
    char all[2048], rb[256];
    size_t off = 0;
    ssize_t n;
    while ((n = read(fd, rb, sizeof(rb))) > 0) {
        if (off + (size_t)n < sizeof(all) - 1) { memcpy(all + off, rb, (size_t)n); off += (size_t)n; }
    }
    all[off] = 0;
    close(fd);
    int ok = strncmp(all, "ok", 2) == 0;
    char *msg = all;
    if (ok) { char *nl = strchr(all, '\n'); if (nl) msg = nl + 1; }
    if (!msg[0]) msg = "done";
    fputs(msg, stdout);
    fflush(stdout);
    _exit(ok ? 0 : 1);
}
static void start_job(int kind, const char *name) {
    if (job_pid > 0) {
        snprintf(status, sizeof(status), "Busy: %s ...", job_kind == 2 ? "refreshing repositories" : job_name);
        status_kind = 0;
        return;
    }
    if (kind == 1 && name && is_installed(name)) {
        snprintf(status, sizeof(status), "%s is already installed", name);
        status_kind = 1;
        return;
    }
    char target[128] = "";
    if (kind == 3) {
        if (!name || !installed_id(name, target, sizeof(target))) {
            snprintf(status, sizeof(status), "%s is not installed", name ? name : "?");
            status_kind = 0;
            return;
        }
    }
    int pfd[2];
    if (pipe(pfd) < 0) return;
    pid_t p = fork();
    if (p == 0) {
        close(pfd[0]);
        dup2(pfd[1], 1); dup2(pfd[1], 2);
        close(pfd[1]);
        /* package jobs need root: aet install/remove/update go through aetherd */
        char cmd[256];
        if (kind == 1) snprintf(cmd, sizeof(cmd), "pkg-install %s", name ? name : "");
        else if (kind == 3) snprintf(cmd, sizeof(cmd), "uninstall %s", target);
        else snprintf(cmd, sizeof(cmd), "repo-update");
        daemon_exec(cmd);
        _exit(127);
    }
    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, O_NONBLOCK);
    job_pid = p; job_fd = pfd[0]; job_kind = kind;
    job_olen = 0; job_out[0] = 0;
    if (kind == 1) {
        snprintf(job_name, sizeof(job_name), "%s", name ? name : "");
        snprintf(status, sizeof(status), "Installing %s ...", job_name);
    } else if (kind == 3) {
        snprintf(job_name, sizeof(job_name), "%s", name ? name : "");
        snprintf(status, sizeof(status), "Removing %s ...", job_name);
    } else {
        snprintf(status, sizeof(status), "Refreshing repositories ...");
    }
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
            if (ok) { snprintf(status, sizeof(status), "Installed %s", job_name); status_kind = 1; }
            else { snprintf(status, sizeof(status), "Failed: %.150s", last_line(job_out)); status_kind = 2; }
        } else if (job_kind == 3) {
            if (ok) { snprintf(status, sizeof(status), "Removed %s", job_name); status_kind = 1; }
            else { snprintf(status, sizeof(status), "Failed: %.150s", last_line(job_out)); status_kind = 2; }
        } else {
            load_repo();
            if (ok) { snprintf(status, sizeof(status), "Repositories updated"); status_kind = 1; }
            else { snprintf(status, sizeof(status), "Refresh failed (offline?)"); status_kind = 2; }
        }
        close(job_fd);
        job_fd = -1; job_pid = -1; job_kind = 0;
        refresh_installed_flags();
    }
}

/* ---------------- rendering ---------------- */

static void fit_text(int x, int y, unsigned int c, const char *s, int maxw) {
    char buf[160];
    int maxc = maxw / 8;
    if (maxc < 1) return;
    if (maxc > (int)sizeof(buf) - 1) maxc = (int)sizeof(buf) - 1;
    snprintf(buf, sizeof(buf), "%.*s", maxc, s ? s : "");
    ui_text(&ui, x, y, c, buf);
}

static int row_height(void) { return (ui.w < 520) ? 62 : 54; }
static int list_top(void) { return 60 + (tab == 1 ? 30 : 0) + 4; }
static int visible_rows(void) {
    int v = (ui.h - FOOT_H - list_top()) / row_height();
    return v < 1 ? 1 : v;
}

static void render(void) {
    int W = ui.w, H = ui.h;
    ui_clear(&ui, UI_BG);
    /* header */
    ui_fill(&ui, 0, 0, W, 30, UI_BAR);
    ui_fill(&ui, 0, 30, W, 1, UI_ACCENT);
    ui_text(&ui, 10, 7, UI_CYAN, "Aether Store");
    int rw = 72, rx = W - rw - 8;
    ui_fill(&ui, rx, 4, rw, 22, 0x22305f);
    ui_text(&ui, rx + (rw - 56) / 2, 8, UI_TEXT, "Refresh");
    /* tabs: Official | Community */
    int tw = W / 2;
    for (int t = 0; t < 2; t++) {
        int x = t * tw, w = (t == 0) ? tw : W - tw;
        ui_fill(&ui, x, 31, w, 29, t == tab ? 0x24346e : 0x141d40);
        const char *lbl = (t == 0) ? "Official" : "Community";
        ui_text(&ui, x + (w - (int)strlen(lbl) * 8) / 2, 39, t == tab ? UI_CYAN : UI_MUTED, lbl);
        if (t == tab) ui_fill(&ui, x, 58, w, 2, UI_CYAN);
    }
    /* community warning */
    if (tab == 1) {
        ui_fill(&ui, 0, 60, W, 30, WARN_BG);
        ui_fill(&ui, 0, 60, 4, 30, WARN_FG);
        fit_text(12, 69, WARN_FG, "! Community may contain malware. Review carefully.", W - 20);
    }
    /* list */
    int t = tab, n = nitems[t], rh = row_height(), top = list_top();
    int vis = visible_rows();
    if (scroll[t] > n - vis) scroll[t] = n - vis;
    if (scroll[t] < 0) scroll[t] = 0;
    if (sel[t] < scroll[t]) scroll[t] = sel[t];
    if (sel[t] >= scroll[t] + vis) scroll[t] = sel[t] - vis + 1;
    if (n == 0) {
        const char *m = (t == 0) ? "No official packages available." : "No community packages cached. Press R to refresh.";
        fit_text(14, top + 16, UI_MUTED, m, W - 28);
    }
    for (int i = scroll[t]; i < n && i < scroll[t] + vis; i++) {
        int ry = top + (i - scroll[t]) * rh;
        if (i == sel[t]) ui_fill(&ui, 8, ry, W - 16, rh - 4, UI_SEL);
        char title[128];
        snprintf(title, sizeof(title), "%s  %s  [%s]", items[t][i].name, items[t][i].ver, items[t][i].kind);
        fit_text(14, ry + 7, UI_TEXT, title, W - 20 - 96);
        fit_text(14, ry + 24, UI_MUTED, items[t][i].desc, W - 20 - 96);
        int busy = (job_kind != 2 && strcmp(job_name, items[t][i].name) == 0);
        unsigned int bc = busy ? 0x6b5320 : (items[t][i].inst ? 0x1f6b46 : UI_ACCENT);
        int bx = W - 92, by = ry + (rh - 4 - 26) / 2;
        ui_fill(&ui, bx, by, 84, 26, bc);
        const char *bl = busy ? "Working" : (items[t][i].inst ? "Uninstall" : "Install");
        ui_text(&ui, bx + (84 - (int)strlen(bl) * 8) / 2, by + 5, 0xffffff, bl);
    }
    /* footer */
    ui_fill(&ui, 0, H - FOOT_H, W, FOOT_H, 0x0e1430);
    ui_fill(&ui, 0, H - FOOT_H, W, 1, 0x24346e);
    unsigned int sc = (status_kind == 1) ? UI_GREEN : (status_kind == 2 ? RED_FG : UI_MUTED);
    fit_text(8, H - FOOT_H + 5, sc, status, W - 16);
    ui_present(&ui);
}

/* ---------------- input ---------------- */

static void switch_tab(int t) {
    tab = t;
    scroll[t] = 0;
    if (sel[t] < 0) sel[t] = 0;
}

static void key_event(int k) {
    int t = tab, n = nitems[t];
    if (k == AGP_KEY_ESC) {
        /* ESC closes the store (main loop checks via flag) */
        return;
    }
    if (k == AGP_KEY_TAB || k == AGP_KEY_RIGHT) { switch_tab(tab ? 0 : 1); return; }
    if (k == AGP_KEY_LEFT) { switch_tab(0); return; }
    if (k == AGP_KEY_UP && sel[t] > 0) sel[t]--;
    else if (k == AGP_KEY_DOWN && sel[t] < n - 1) sel[t]++;
    else if (k == AGP_KEY_ENTER && n > 0)
        start_job(items[t][sel[t]].inst ? 3 : 1, items[t][sel[t]].name);
    else if (k == 'r' || k == 'R') start_job(2, NULL);
}

static void mouse_down(int x, int y) {
    int W = ui.w;
    int rw = 72, rx = W - rw - 8;
    if (y >= 4 && y < 26 && x >= rx && x < rx + rw) { start_job(2, NULL); return; }
    if (y >= 31 && y < 60) { switch_tab(x >= W / 2 ? 1 : 0); return; }
    int t = tab, top = list_top(), rh = row_height();
    if (y >= top && y < ui.h - FOOT_H) {
        int idx = scroll[t] + (y - top) / rh;
        if (idx >= 0 && idx < nitems[t]) {
            sel[t] = idx;
            pressing = 1; moved = 0; down_idx = idx; down_y = y; down_scroll = scroll[t];
        }
    }
}

static void mouse_move(int x, int y) {
    (void)x;
    if (!pressing || down_idx < 0) return;
    int t = tab;
    int dy = y - down_y;
    if (abs_i(dy) > 10) moved = 1;
    if (moved) {
        int ns = down_scroll - dy / row_height();
        int n = nitems[t];
        int maxs = n - visible_rows();
        if (maxs < 0) maxs = 0;
        if (ns < 0) ns = 0;
        if (ns > maxs) ns = maxs;
        scroll[t] = ns;
    }
}

static void mouse_up(int x, int y) {
    (void)x; (void)y;
    if (pressing && !moved && down_idx >= 0 && down_idx < nitems[tab]) {
        /* one tap = install the whole package (download + verify + unpack + AOT);
         * tapping an installed package removes it */
        start_job(items[tab][down_idx].inst ? 3 : 1, items[tab][down_idx].name);
    }
    pressing = 0; moved = 0; down_idx = -1;
}

int main(void) {
    if (ui_open(&ui, "Aether Store", 640, 470) < 0) return 1;
    load_repo();
    render();
    for (;;) {
        agp_event ev;
        int had_job = (job_fd >= 0);
        int got = ui_poll(&ui, &ev, job_fd >= 0 ? 40 : 150);
        if (job_fd >= 0) pump_job();
        if (got) {
            if (ev.type == AGP_EV_CLOSE) break;
            if (ev.type == AGP_EV_RESIZE) { render(); continue; }
            if (ev.type == AGP_EV_KEY) {
                int k = ev.v[0];
                if (k == AGP_KEY_ESC) break;
                key_event(k);
            } else if (ev.type == AGP_EV_MOUSE_DOWN) {
                mouse_down(ev.v[0], ev.v[1]);
            } else if (ev.type == AGP_EV_MOUSE_MOVE) {
                mouse_move(ev.v[0], ev.v[1]);
            } else if (ev.type == AGP_EV_MOUSE_UP) {
                mouse_up(ev.v[0], ev.v[1]);
            }
        }
        if (got || had_job || job_fd >= 0) render();
    }
    ui_close(&ui);
    return 0;
}
