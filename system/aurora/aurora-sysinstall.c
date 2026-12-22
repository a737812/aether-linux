/* aurora-sysinstall — graphical Aether Linux system installer.
 * Lists block devices (/sys/block), lets the user pick a disk, requires a
 * second confirming click, then runs /usr/share/aether/sysinstall.sh <dev>
 * with a live log view and reports success/failure. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "../common/ui.h"

typedef struct { char dev[32]; char name[24]; char model[48]; unsigned long long gb10; } Disk;
#define MAX_DISKS 8
static Disk disks[MAX_DISKS];
static int ndisks = 0, sel = 0, armed = 0;
static Ui ui;
static char logbuf[8192];
static size_t loglen = 0;
static pid_t job = -1;
static int jobfd = -1;
static int exit_code = -2;
static char status[200] = "Select a target disk. ALL DATA on it will be erased.";

static void fit(int x, int y, unsigned int c, const char *s, int maxw) {
    char b[220];
    int maxc = maxw / 8;
    if (maxc < 1) return;
    if (maxc > (int)sizeof(b) - 1) maxc = (int)sizeof(b) - 1;
    snprintf(b, sizeof(b), "%.*s", maxc, s ? s : "");
    ui_text(&ui, x, y, c, b);
}
static void scan_disks(void) {
    ndisks = 0;
    DIR *d = opendir("/sys/block");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) && ndisks < MAX_DISKS) {
        if (de->d_name[0] == '.') continue;
        if (strncmp(de->d_name, "loop", 4) == 0 || strncmp(de->d_name, "ram", 3) == 0 ||
            strncmp(de->d_name, "sr", 2) == 0 || strncmp(de->d_name, "zram", 4) == 0) continue;
        char p[160], buf[128];
        unsigned long long sectors = 0;
        snprintf(p, sizeof(p), "/sys/block/%s/size", de->d_name);
        FILE *f = fopen(p, "r");
        if (f) { if (fscanf(f, "%llu", &sectors) != 1) sectors = 0; fclose(f); }
        if (sectors == 0) continue;
        Disk *dk = &disks[ndisks];
        memset(dk, 0, sizeof(*dk));
        snprintf(dk->dev, sizeof(dk->dev), "/dev/%s", de->d_name);
        snprintf(dk->name, sizeof(dk->name), "%s", de->d_name);
        snprintf(p, sizeof(p), "/sys/block/%s/device/model", de->d_name);
        f = fopen(p, "r");
        if (f) {
            if (fgets(buf, sizeof(buf), f)) {
                size_t l = strlen(buf);
                while (l > 0 && (buf[l-1] == '\n' || buf[l-1] == ' ')) buf[--l] = 0;
                snprintf(dk->model, sizeof(dk->model), "%s", buf);
            }
            fclose(f);
        }
        if (!dk->model[0]) snprintf(dk->model, sizeof(dk->model), "block device");
        dk->gb10 = sectors * 512ULL / (1024ULL * 1024ULL * 1024ULL) * 10ULL / 1ULL;
        ndisks++;
    }
    closedir(d);
}
static void render(void) {
    int W = ui.w, H = ui.h;
    ui_fill(&ui, 0, 0, W, 32, UI_BAR);
    ui_fill(&ui, 0, 32, W, 1, UI_ACCENT);
    ui_text(&ui, 10, 9, UI_CYAN, "Aether Linux Installer");
    fit(16, 44, UI_TEXT, "Choose the disk to install Aether Linux onto (layout: ext4 root, whole disk):", W - 32);
    if (ndisks == 0) fit(16, 78, 0xff7b7b, "No block devices found (are you running from live media with a disk attached?)", W - 32);
    for (int i = 0; i < ndisks; i++) {
        int y = 72 + i * 42;
        int on = i == sel;
        ui_fill(&ui, 16, y, W - 32, 36, on ? UI_SEL : 0x0b1026);
        ui_rect(&ui, 16, y, W - 32, 36, on ? UI_CYAN : 0x24346e);
        char t[128];
        snprintf(t, sizeof(t), "%s %s  %llu.%llu GB  (%s)", on ? "(o)" : "( )", disks[i].name,
                 disks[i].gb10 / 10, disks[i].gb10 % 10, disks[i].model);
        fit(28, y + 10, UI_TEXT, t, W - 56);
    }
    int by = 72 + (ndisks > 0 ? ndisks : 1) * 42 + 8;
    unsigned int bc = exit_code == 0 ? 0x1f6b46 : (armed ? 0xb02a2a : UI_ACCENT);
    ui_fill(&ui, 16, by, 300, 40, bc);
    ui_text(&ui, 30, by + 12, 0xffffff, armed ? "Click again: ERASE and INSTALL" : "Install to selected disk");
    /* log area */
    int ly = by + 52, lh = H - 24 - ly;
    if (lh > 20) {
        ui_fill(&ui, 16, ly, W - 32, lh, 0x0b1026);
        ui_rect(&ui, 16, ly, W - 32, lh, 0x24346e);
        int maxch = (W - 56) / 8, maxlines = lh / 16 - 1;
        char lines[80][110]; int nl = 0;
        char *p = logbuf;
        while (*p && nl < 80) {
            char *e = strchr(p, '\n');
            size_t l = e ? (size_t)(e - p) : strlen(p);
            if (l > (size_t)maxch) l = (size_t)maxch;
            memcpy(lines[nl], p, l); lines[nl][l] = 0; nl++;
            if (!e) break;
            p = e + 1;
        }
        int start = nl > maxlines ? nl - maxlines : 0;
        if (maxlines <= 0) start = nl;
        for (int i = start; i < nl; i++) fit(24, ly + 6 + (i - start) * 16, UI_MUTED, lines[i], W - 56);
    }
    ui_fill(&ui, 0, H - 22, W, 22, 0x0e1430);
    fit(8, H - 17, exit_code == 0 ? UI_GREEN : (exit_code > 0 ? 0xff7b7b : UI_MUTED), status, W - 16);
    ui_present(&ui);
}
static void start_install(void) {
    int pfd[2];
    if (pipe(pfd) < 0) return;
    pid_t p = fork();
    if (p == 0) {
        close(pfd[0]);
        dup2(pfd[1], 1); dup2(pfd[1], 2);
        close(pfd[1]);
        /* disk installation needs root: aetherd runs aether-sysinstall.sh */
        char cmd[160];
        snprintf(cmd, sizeof(cmd), "sysinstall %s", disks[sel].dev);
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) { printf("error: cannot open socket\n"); _exit(1); }
        struct sockaddr_un a;
        memset(&a, 0, sizeof(a));
        a.sun_family = AF_UNIX;
        snprintf(a.sun_path, sizeof(a.sun_path), "/run/aetherd.sock");
        if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { printf("error: aetherd is not reachable\n"); _exit(1); }
        if (write(fd, cmd, strlen(cmd)) <= 0) { printf("error: cannot send request\n"); _exit(1); }
        char all[3000], rb[256];
        size_t off = 0;
        ssize_t n;
        while ((n = read(fd, rb, sizeof(rb))) > 0)
            if (off + (size_t)n < sizeof(all) - 1) { memcpy(all + off, rb, (size_t)n); off += (size_t)n; }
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
    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, O_NONBLOCK);
    job = p; jobfd = pfd[0];
    loglen = 0; logbuf[0] = 0;
    exit_code = -2;
    armed = 0;
    snprintf(status, sizeof(status), "Installing to %s ...", disks[sel].dev);
}
static void pump(void) {
    if (jobfd < 0) return;
    char tmp[256]; ssize_t n;
    while ((n = read(jobfd, tmp, sizeof(tmp))) > 0) {
        for (ssize_t i = 0; i < n && loglen < sizeof(logbuf) - 1; i++) logbuf[loglen++] = tmp[i];
        logbuf[loglen] = 0;
    }
    int st = 0;
    if (job > 0 && waitpid(job, &st, WNOHANG) == job) {
        exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
        close(jobfd); jobfd = -1; job = -1;
        if (exit_code == 0) snprintf(status, sizeof(status), "Installation complete — reboot and boot from %s", disks[sel].dev);
        else snprintf(status, sizeof(status), "Installation failed (exit %d) — see log above", exit_code);
    }
}
int main(void) {
    if (ui_open(&ui, "Install Aether Linux", 640, 520) < 0) return 1;
    scan_disks();
    render();
    for (;;) {
        agp_event ev;
        int had = jobfd >= 0;
        int got = ui_poll(&ui, &ev, had ? 60 : 160);
        if (had) pump();
        if (got) {
            if (ev.type == AGP_EV_CLOSE) break;
            if (ev.type == AGP_EV_RESIZE) { render(); continue; }
            if (ev.type == AGP_EV_KEY) {
                if (ev.v[0] == AGP_KEY_ESC) break;
                if (ev.v[0] == AGP_KEY_UP && sel > 0) { sel--; armed = 0; }
                if (ev.v[0] == AGP_KEY_DOWN && sel + 1 < ndisks) { sel++; armed = 0; }
            } else if (ev.type == AGP_EV_MOUSE_DOWN) {
                int x = ev.v[0], y = ev.v[1];
                for (int i = 0; i < ndisks; i++) {
                    int ry = 72 + i * 42;
                    if (y >= ry && y < ry + 36 && x >= 16 && x < ui.w - 16) { if (sel != i) armed = 0; sel = i; }
                }
                int by = 72 + (ndisks > 0 ? ndisks : 1) * 42 + 8;
                if (ndisks > 0 && jobfd < 0 && y >= by && y < by + 40 && x >= 16 && x < 316) {
                    if (!armed) {
                        armed = 1;
                        snprintf(status, sizeof(status), "WARNING: %s will be completely erased — click again to confirm", disks[sel].dev);
                    } else {
                        start_install();
                    }
                }
            }
            render();
        } else if (had) render();
    }
    if (jobfd >= 0) { close(jobfd); }
    ui_close(&ui);
    return exit_code > 0 ? 1 : 0;
}
