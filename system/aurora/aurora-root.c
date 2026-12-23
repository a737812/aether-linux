/* aurora-root — Root Manager: app root grants, modules, soft reboot / reboot / poweroff.
 * Root grants live in /var/lib/aet/permissions.db as "<pkg>|root|1" (or "*|root|1").
 * Modules live in /data/aether_modules/<id>/ (module.prop + post-fs-data.sh + service.sh;
 * a "disabled" file disables a module; aetherd loads them on boot).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <dirent.h>
#include "../common/ui.h"

#define MAX_APPS 64
#define MAX_MODS 32
#define PERM_DB "/var/lib/aet/permissions.db"
#define MOD_DIR "/data/aether_modules"
#define SAMPLE_MOD "/usr/share/aether/modules/sample"
#define APP_DIR "/usr/share/applications"

static char perm_db[256] = PERM_DB;
static char mod_dir[256] = MOD_DIR;
static char app_dir[256] = APP_DIR;
static char sample_mod[256] = SAMPLE_MOD;
static void init_paths(void) {
    const char *e;
    if ((e = getenv("AETHER_PERM_DB")) && *e) snprintf(perm_db, sizeof(perm_db), "%s", e);
    if ((e = getenv("AETHER_MOD_DIR")) && *e) snprintf(mod_dir, sizeof(mod_dir), "%s", e);
    if ((e = getenv("AETHER_APP_DIR")) && *e) snprintf(app_dir, sizeof(app_dir), "%s", e);
    if ((e = getenv("AETHER_SAMPLE_MOD")) && *e) snprintf(sample_mod, sizeof(sample_mod), "%s", e);
}

typedef struct { char name[48]; char pkg[64]; } AppE;
typedef struct { char id[32]; char name[48]; char ver[16]; int disabled; } ModE;

static Ui ui;
static AppE apps[MAX_APPS];
static int napps = 0;
static ModE mods[MAX_MODS];
static int nmods = 0;
static int sample_installed = 0;
static int scroll_apps = 0;
static char status[160] = "Root: ACTIVE  (aetherd PID 1)";
static int status_ok = 1;

static void fit(int x, int y, unsigned int c, const char *s, int maxw) {
    char b[180];
    int maxc = maxw / 8;
    if (maxc < 1) return;
    if (maxc > (int)sizeof(b) - 1) maxc = (int)sizeof(b) - 1;
    snprintf(b, sizeof(b), "%.*s", maxc, s ? s : "");
    ui_text(&ui, x, y, c, b);
}

static int root_granted(const char *pkg) {
    FILE *f = fopen(perm_db, "r");
    if (!f) return 0;
    char line[200];
    int ok = 0;
    while (fgets(line, sizeof(line), f)) {
        char *b1 = strchr(line, '|');
        if (!b1) continue;
        *b1 = 0;
        char *b2 = strchr(b1 + 1, '|');
        if (!b2) continue;
        *b2 = 0;
        if (atoi(b2 + 1) && strcmp(b1 + 1, "root") == 0 &&
            (strcmp(line, pkg) == 0 || strcmp(line, "*") == 0)) { ok = 1; break; }
    }
    fclose(f);
    return ok;
}

/* permissions.db is owned by root: ask aetherd (desktop user only accepted) */
static int aetherd_perm(const char *pkg, int on) {
    if (strcmp(perm_db, PERM_DB) != 0) return -1; /* test override: plain file */
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof(a.sun_path), "/run/aetherd.sock");
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { close(fd); return -1; }
    char c[240];
    snprintf(c, sizeof(c), "perm-set %s root %d", pkg, on);
    ssize_t w = write(fd, c, strlen(c));
    char rb[64];
    ssize_t r = read(fd, rb, sizeof(rb) - 1);
    close(fd);
    return (w > 0 && r > 0 && strncmp(rb, "ok", 2) == 0) ? 0 : -1;
}
/* generic aetherd command (module toggles, sample module) */
static int root_daemon_cmd(const char *cmd) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof(a.sun_path), "/run/aetherd.sock");
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { close(fd); return -1; }
    ssize_t w = write(fd, cmd, strlen(cmd));
    char rb[64];
    ssize_t r = read(fd, rb, sizeof(rb) - 1);
    close(fd);
    return (w > 0 && r > 0 && strncmp(rb, "ok", 2) == 0) ? 0 : -1;
}
static void grant_root(const char *pkg) {
    if (aetherd_perm(pkg, 1) == 0) return;
    FILE *f = fopen(perm_db, "a");
    if (f) { fprintf(f, "%s|root|1|\n", pkg); fclose(f); }
}
static void revoke_root(const char *pkg) {
    if (aetherd_perm(pkg, 0) == 0) return;
    FILE *f = fopen(perm_db, "r");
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
        int match = (strcmp(cp, pkg) == 0 && strcmp(b1 + 1, "root") == 0);
        size_t ll = strlen(line);
        if (!match && kl + ll < sizeof(keep) - 1) { memcpy(keep + kl, line, ll); kl += ll; }
    }
    fclose(f);
    keep[kl] = 0;
    f = fopen(perm_db, "w");
    if (f) { fwrite(keep, 1, kl, f); fclose(f); }
}

static void load_apps(void) {
    napps = 0;
    DIR *d = opendir(app_dir);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) && napps < MAX_APPS) {
        size_t l = strlen(de->d_name);
        if (l < 8 || strcmp(de->d_name + l - 8, ".desktop") != 0) continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", app_dir, de->d_name);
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
        if (hidden) continue;
        if (strncmp(ex, "aet run ", 8) == 0) snprintf(pkg, sizeof(pkg), "%.63s", ex + 8);
        if (pkg[0]) {
            snprintf(apps[napps].name, sizeof(apps[napps].name), "%s", nm[0] ? nm : pkg);
            snprintf(apps[napps].pkg, sizeof(apps[napps].pkg), "%s", pkg);
            napps++;
        }
    }
    closedir(d);
}

static void load_mods(void) {
    nmods = 0;
    sample_installed = 0;
    DIR *d = opendir(mod_dir);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) && nmods < MAX_MODS) {
            if (de->d_name[0] == '.') continue;
            char dir[300], path[360], flag[360];
            snprintf(dir, sizeof(dir), "%s/%s", mod_dir, de->d_name);
            snprintf(path, sizeof(path), "%s/module.prop", dir);
            FILE *f = fopen(path, "r");
            if (!f) continue;
            ModE *m = &mods[nmods];
            memset(m, 0, sizeof(*m));
            char line[200];
            while (fgets(line, sizeof(line), f)) {
                size_t ll = strlen(line);
                while (ll > 0 && (line[ll - 1] == '\n' || line[ll - 1] == '\r')) line[--ll] = 0;
                if (strncmp(line, "name=", 5) == 0) snprintf(m->name, sizeof(m->name), "%.47s", line + 5);
                else if (strncmp(line, "version=", 8) == 0) snprintf(m->ver, sizeof(m->ver), "%.15s", line + 8);
            }
            fclose(f);
            snprintf(m->id, sizeof(m->id), "%.31s", de->d_name);
            if (!m->name[0]) snprintf(m->name, sizeof(m->name), "%s", m->id);
            snprintf(flag, sizeof(flag), "%s/disabled", dir);
            m->disabled = (access(flag, F_OK) == 0);
            if (strcmp(m->id, "sample") == 0) sample_installed = 1;
            nmods++;
        }
        closedir(d);
    }
}

static int rows_visible(void) { return 4; }

static void render(void) {
    int W = ui.w, H = ui.h;
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, W, 32, UI_BAR);
    ui_fill(&ui, 0, 32, W, 1, UI_ACCENT);
    ui_text(&ui, 10, 8, UI_CYAN, "Root Manager");
    fit(10, 40, UI_GREEN, status, W - 20);
    /* apps */
    char t[160];
    snprintf(t, sizeof(t), "App root access (%d third-party app%s)", napps, napps == 1 ? "" : "s");
    fit(10, 62, UI_CYAN, t, W - 20);
    if (napps == 0) fit(16, 86, UI_MUTED, "(no third-party applications installed)", W - 32);
    int vis = rows_visible();
    if (scroll_apps > napps - vis) scroll_apps = napps - vis;
    if (scroll_apps < 0) scroll_apps = 0;
    for (int r = 0; r < vis && scroll_apps + r < napps; r++) {
        int i = scroll_apps + r;
        int y = 82 + r * 34;
        ui_fill(&ui, 10, y, W - 20, 30, 0x141d40);
        fit(18, y + 7, UI_TEXT, apps[i].name, W - 140);
        fit(W - 122, y + 7, UI_MUTED, apps[i].pkg, 76);
        int g = root_granted(apps[i].pkg);
        ui_fill(&ui, W - 104, y + 3, 86, 24, g ? 0x1f6b46 : 0x22305f);
        ui_text(&ui, W - 96, y + 7, 0xffffff, g ? "Revoke" : "Grant");
    }
    /* modules */
    int my = 82 + vis * 34 + 10;
    snprintf(t, sizeof(t), "Modules (%d)", nmods);
    fit(10, my, UI_CYAN, t, W - 20);
    int mvis = ((H - 70) - (my + 24)) / 34 - (sample_installed ? 0 : 1);
    if (mvis < 1) mvis = 1;
    if (mvis > 3) mvis = 3;
    for (int i = 0; i < nmods && i < mvis; i++) {
        int y = my + 24 + i * 34;
        ui_fill(&ui, 10, y, W - 20, 30, 0x141d40);
        snprintf(t, sizeof(t), "%s  %s", mods[i].name, mods[i].ver);
        fit(18, y + 7, UI_TEXT, t, W - 120);
        ui_fill(&ui, W - 104, y + 3, 86, 24, mods[i].disabled ? 0x22305f : 0x1f6b46);
        ui_text(&ui, W - 96, y + 7, 0xffffff, mods[i].disabled ? "Enable" : "Disable");
    }
    if (nmods == 0) fit(16, my + 30, UI_MUTED, "(no modules installed)", W - 32);
    if (!sample_installed) {
        int y = my + 24 + (nmods < mvis ? nmods : mvis) * 34;
        ui_fill(&ui, 10, y, W - 20, 30, 0x22305f);
        ui_text(&ui, 18, y + 7, 0xffffff, "Install sample module");
    }
    /* bottom actions */
    int by = H - 58;
    int bw = (W - 20 - 2 * 8) / 3;
    ui_fill(&ui, 10, by, bw, 34, 0x22305f);
    ui_text(&ui, 10 + (bw - 88) / 2, by + 9, 0xffffff, "Soft reboot");
    ui_fill(&ui, 10 + bw + 8, by, bw, 34, 0x5a2330);
    ui_text(&ui, 10 + bw + 8 + (bw - 48) / 2, by + 9, 0xffffff, "Reboot");
    ui_fill(&ui, 10 + 2 * (bw + 8), by, bw, 34, 0x5a2330);
    ui_text(&ui, 10 + 2 * (bw + 8) + (bw - 80) / 2, by + 9, 0xffffff, "Power off");
    ui_present(&ui);
}

static void set_status(const char *s, int ok) { snprintf(status, sizeof(status), "%s", s); status_ok = ok; (void)status_ok; }
static void run_ctl(const char *cmd, const char *okmsg) {
    /* No shell / predictable /tmp redirect (symlink attack): fork aetherctl directly. */
    pid_t pid = fork();
    if (pid == 0) {
        int dn = open("/dev/null", O_WRONLY);
        if (dn >= 0) { dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
        execlp("aetherctl", "aetherctl", cmd, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) { int st = 0; waitpid(pid, &st, 0); }
    set_status(okmsg, 1);
}

static void click(int x, int y) {
    int W = ui.w, H = ui.h;
    int vis = rows_visible();
    for (int r = 0; r < vis && scroll_apps + r < napps; r++) {
        int i = scroll_apps + r;
        int ry = 82 + r * 34;
        if (y >= ry && y < ry + 30) {
            if (x >= W - 104 && x < W - 18) {
                int g = root_granted(apps[i].pkg);
                if (g) revoke_root(apps[i].pkg); else grant_root(apps[i].pkg);
                char msg[120];
                snprintf(msg, sizeof(msg), "%s root %s", g ? "Revoked" : "Granted", apps[i].name);
                set_status(msg, 1);
            }
            return;
        }
    }
    int my = 82 + vis * 34 + 10;
    int mvis = ((H - 70) - (my + 24)) / 34 - (sample_installed ? 0 : 1);
    if (mvis < 1) mvis = 1;
    if (mvis > 3) mvis = 3;
    for (int i = 0; i < nmods && i < mvis; i++) {
        int ry = my + 24 + i * 34;
        if (y >= ry && y < ry + 30 && x >= W - 104 && x < W - 18) {
            char flag[360];
            snprintf(flag, sizeof(flag), "%s/%s/disabled", mod_dir, mods[i].id);
            char mc[128];
            snprintf(mc, sizeof(mc), "%s %s", mods[i].disabled ? "mod-enable" : "mod-disable", mods[i].id);
            if (root_daemon_cmd(mc) != 0) {
                /* fallback when running as root without aetherd */
                if (mods[i].disabled) unlink(flag);
                else { FILE *f = fopen(flag, "w"); if (f) fclose(f); }
            }
            snprintf(status, sizeof(status), "%s %s (takes effect on next boot / soft reboot)",
                     mods[i].disabled ? "Enabled" : "Disabled", mods[i].name);
            return;
        }
    }
    if (!sample_installed) {
        int ry = my + 24 + (nmods < mvis ? nmods : mvis) * 34;
        if (y >= ry && y < ry + 30 && x >= 10 && x < W - 10) {
            if (root_daemon_cmd("mod-install-sample") != 0) {
                /* fallback when running as root without aetherd */
                char sc[700];
                snprintf(sc, sizeof(sc), "mkdir -p '%s' && cp -a '%s' '%s/sample'", mod_dir, sample_mod, mod_dir);
                int r = system(sc);
                (void)r;
            }
            set_status("Sample module installed - enable it above, then Soft reboot", 1);
            return;
        }
    }
    int by = H - 58;
    int bw = (W - 20 - 2 * 8) / 3;
    if (y >= by && y < by + 34) {
        if (x >= 10 && x < 10 + bw) { run_ctl("soft-reboot", "Soft reboot requested"); }
        else if (x >= 10 + bw + 8 && x < 10 + 2 * bw + 8) { run_ctl("reboot", "Rebooting..."); }
        else if (x >= 10 + 2 * (bw + 8)) { run_ctl("poweroff", "Powering off..."); }
    }
}

int main(void) {
    init_paths();
    if (ui_open(&ui, "Root Manager", 620, 520) < 0) return 1;
    load_apps();
    load_mods();
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 200)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type == AGP_EV_RESIZE) { render(); continue; }
        if (ev.type == AGP_EV_KEY) {
            int k = ev.v[0];
            if (k == AGP_KEY_ESC) break;
            if (k == AGP_KEY_DOWN && scroll_apps + rows_visible() < napps) scroll_apps++;
            if (k == AGP_KEY_UP && scroll_apps > 0) scroll_apps--;
        } else if (ev.type == AGP_EV_MOUSE_DOWN) {
            click(ev.v[0], ev.v[1]);
            load_mods();
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
