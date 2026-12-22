/* aurora-installer — hidden system app: Package Installer.
 * Usage: aurora-installer <file.axp|file.asp>
 * Shows file info, requires explicit agreement, asks aetherd (root) to run `aet install <file>` and
 * reports success or a readable error report (also saved to ~/install-error.log).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "../common/ui.h"

#define PH_CONSENT 0
#define PH_RUN     1
#define PH_OK      2
#define PH_ERR     3

static Ui ui;
static char path[256] = "";
static char fname[128] = "";
static int phase = PH_CONSENT;
static int agree = 0;
static int confirm_close = 0;
static pid_t job_pid = -1;
static int job_fd = -1;
static char out[6000];
static size_t outlen = 0;
static int exit_code = -1;

static void fit(int x, int y, unsigned int c, const char *s, int maxw) {
    char b[200];
    int maxc = maxw / 8;
    if (maxc < 1) return;
    if (maxc > (int)sizeof(b) - 1) maxc = (int)sizeof(b) - 1;
    snprintf(b, sizeof(b), "%.*s", maxc, s ? s : "");
    ui_text(&ui, x, y, c, b);
}

static void start_install(void) {
    int pfd[2];
    if (pipe(pfd) < 0) return;
    pid_t p = fork();
    if (p == 0) {
        close(pfd[0]);
        dup2(pfd[1], 1);
        dup2(pfd[1], 2);
        close(pfd[1]);
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) { printf("error: cannot open socket\n"); _exit(1); }
        struct sockaddr_un a;
        memset(&a, 0, sizeof(a));
        a.sun_family = AF_UNIX;
        snprintf(a.sun_path, sizeof(a.sun_path), "/run/aetherd.sock");
        if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) {
            printf("error: aetherd is not reachable\n");
            _exit(1);
        }
        char cmd[400];
        snprintf(cmd, sizeof(cmd), "install %s", path);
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
        if (ok) {
            char *nl = strchr(all, '\n');
            if (nl) msg = nl + 1;
        }
        if (!msg[0]) msg = "done";
        fputs(msg, stdout);
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }
    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, O_NONBLOCK);
    job_pid = p;
    job_fd = pfd[0];
    outlen = 0;
    out[0] = 0;
    exit_code = -1;
    phase = PH_RUN;
}

static void pump(void) {
    if (job_fd < 0) return;
    char tmp[256];
    ssize_t n;
    while ((n = read(job_fd, tmp, sizeof(tmp))) > 0) {
        for (ssize_t i = 0; i < n && outlen < sizeof(out) - 1; i++) out[outlen++] = tmp[i];
        out[outlen] = 0;
    }
    int st = 0;
    if (job_pid > 0 && waitpid(job_pid, &st, WNOHANG) == job_pid) {
        exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
        close(job_fd);
        job_fd = -1;
        job_pid = -1;
        if (exit_code == 0) {
            phase = PH_OK;
        } else {
            phase = PH_ERR;
            /* error report: keep a readable copy in the user's home */
            FILE *f = fopen("/home/aether/install-error.log", "w");
            if (f) {
                fprintf(f, "Aether Package Installer error report\npackage: %s\nexit code: %d\n\n%s\n", path, exit_code, out);
                fclose(f);
            }
        }
    }
}

static void draw_log(int x, int y, int maxw, int maxlines) {
    char lines[64][100];
    int nl = 0;
    char *p = out;
    int maxch = maxw / 8;
    if (maxch < 4) maxch = 4;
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
    for (int i = start; i < nl; i++)
        fit(x, y + (i - start) * 16, UI_MUTED, lines[i], maxw);
    if (nl == 0) fit(x, y, UI_MUTED, "(no output yet)", maxw);
}

static void render(void) {
    int W = ui.w, H = ui.h;
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, W, 32, UI_BAR);
    ui_fill(&ui, 0, 32, W, 1, UI_ACCENT);
    ui_text(&ui, 10, 8, UI_CYAN, "Package Installer");
    /* header: file */
    char t[300];
    snprintf(t, sizeof(t), "Package: %.80s", fname);
    fit(12, 42, UI_TEXT, t, W - 24);
    if (phase == PH_CONSENT) {
        struct stat st;
        long sz = (stat(path, &st) == 0) ? (long)st.st_size : -1;
        snprintf(t, sizeof(t), "Size: %ld bytes   Path: %.60s", sz, path);
        fit(12, 62, UI_MUTED, t, W - 24);
        fit(12, 90, UI_TEXT, "This installer will:", W - 24);
        fit(20, 108, UI_MUTED, "- verify the package integrity (sha256 manifest)", W - 28);
        fit(20, 124, UI_MUTED, "- copy its files and register the application", W - 28);
        fit(20, 140, UI_MUTED, "- compile bytecode apps with AOT when available", W - 28);
        fit(12, 166, 0xffb347, "Permissions requested by the app are shown on first launch.", W - 24);
        /* agreement checkbox */
        int cy = 196;
        ui_fill(&ui, 12, cy, 20, 20, agree ? UI_GREEN : 0x1b2450);
        if (agree) ui_text(&ui, 16, cy + 2, 0x0b1026, "x");
        fit(40, cy + 2, UI_TEXT, "I agree to install this package", W - 52);
        int by = cy + 40;
        ui_fill(&ui, 12, by, W - 24, 40, agree ? UI_GREEN : 0x1a2444);
        ui_text(&ui, 12 + (W - 24 - 56) / 2, by + 12, agree ? 0x0b1026 : UI_MUTED, "Install");
        ui_fill(&ui, 12, by + 50, W - 24, 34, 0x16214a);
        ui_text(&ui, 12 + (W - 24 - 48) / 2, by + 59, UI_TEXT, "Cancel");
    } else if (phase == PH_RUN) {
        fit(12, 66, UI_CYAN, "Installing, please wait ...", W - 24);
        draw_log(12, 94, W - 24, (H - 110) / 16);
    } else if (phase == PH_OK) {
        fit(12, 66, UI_GREEN, "Installation complete.", W - 24);
        draw_log(12, 94, W - 24, (H - 170) / 16);
        ui_fill(&ui, 12, H - 52, W - 24, 36, UI_ACCENT);
        ui_text(&ui, 12 + (W - 24 - 40) / 2, H - 42, 0xffffff, "Close");
    } else {
        fit(12, 66, 0xff7b7b, "Installation failed - error report:", W - 24);
        fit(12, 86, UI_MUTED, "Saved to /home/aether/install-error.log", W - 24);
        draw_log(12, 112, W - 24, (H - 170) / 16);
        ui_fill(&ui, 12, H - 52, W - 24, 36, 0x5a2330);
        ui_text(&ui, 12 + (W - 24 - 40) / 2, H - 42, 0xffffff, "Close");
    }
    ui_present(&ui);
}

static void click(int x, int y) {
    int W = ui.w, H = ui.h;
    if (phase == PH_CONSENT) {
        int cy = 196;
        if (y >= cy - 6 && y <= cy + 32) { agree = !agree; return; }
        int by = cy + 40;
        if (y >= by && y < by + 40 && agree) { start_install(); return; }
        if (y >= by + 50 && y < by + 84) { ui_close(&ui); exit(0); }
    } else if (phase == PH_OK || phase == PH_ERR) {
        if (y >= H - 52 && y < H - 16) { ui_close(&ui); exit(0); }
    }
    (void)x;
}

int main(int argc, char **argv) {
    if (argc >= 2) snprintf(path, sizeof(path), "%s", argv[1]);
    const char *bn = strrchr(path, '/');
    snprintf(fname, sizeof(fname), "%s", bn ? bn + 1 : (path[0] ? path : "(no package)"));
    if (ui_open(&ui, "Package Installer", 560, 440) < 0) return 1;
    render();
    for (;;) {
        agp_event ev;
        int had = (job_fd >= 0);
        int got = ui_poll(&ui, &ev, job_fd >= 0 ? 50 : 150);
        if (job_fd >= 0) pump();
        if (got) {
            if (ev.type == AGP_EV_CLOSE) break;
            if (ev.type == AGP_EV_RESIZE) { render(); continue; }
            if (ev.type == AGP_EV_KEY) {
                int k = ev.v[0];
                if (k == AGP_KEY_ESC) {
                    if (phase == PH_CONSENT || phase == PH_OK || phase == PH_ERR) break;
                } else if (k == AGP_KEY_ENTER) {
                    if (phase == PH_CONSENT) agree = 1;
                    else if (phase == PH_OK || phase == PH_ERR) break;
                }
            } else if (ev.type == AGP_EV_MOUSE_DOWN) {
                click(ev.v[0], ev.v[1]);
            }
            render();
        } else if (had) render();
    }
    ui_close(&ui);
    return phase == PH_ERR ? 1 : 0;
}
