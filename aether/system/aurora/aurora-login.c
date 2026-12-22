/* aurora-login — multi-user login manager for Aurora Desktop.
 * Reads /etc/aether/users.conf (lines: name:uid:fullname), shows the users,
 * and starts aurora-desktop as the chosen user (setgid/setuid + HOME). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include "../common/ui.h"

#define MAX_USERS 8
typedef struct { char name[24]; int uid; char full[40]; } UEnt;
static UEnt users[MAX_USERS];
static int nusers = 0;
static Ui ui;
static int sel = 0;
static int auto_left = 8;

static const char *users_path(void) {
    const char *e = getenv("AETHER_USERS");
    return (e && *e) ? e : "/etc/aether/users.conf";
}
static void load_users(void) {
    nusers = 0;
    FILE *f = fopen(users_path(), "r");
    if (f) {
        char line[160];
        while (fgets(line, sizeof(line), f) && nusers < MAX_USERS) {
            char *nl = strchr(line, '\n'); if (nl) *nl = 0;
            if (!line[0] || line[0] == '#') continue;
            char nm[24] = "", full[40] = "";
            int uid = 0;
            if (sscanf(line, "%23[^:]:%d:%39[^\n]", nm, &uid, full) >= 2 && nm[0]) {
                snprintf(users[nusers].name, sizeof(users[nusers].name), "%s", nm);
                users[nusers].uid = uid;
                snprintf(users[nusers].full, sizeof(users[nusers].full), "%s", full[0] ? full : nm);
                nusers++;
            }
        }
        fclose(f);
    }
    if (nusers == 0) {
        snprintf(users[0].name, sizeof(users[0].name), "aether");
        users[0].uid = 2000;
        snprintf(users[0].full, sizeof(users[0].full), "Aether");
        nusers = 1;
    }
}
static int row_geom(int i, int *x, int *y, int *w, int *h) {
    *x = 16; *w = ui.w - 32; *h = 54;
    *y = 78 + i * 62;
    return *y + *h <= ui.h - 30;
}
static void render(void) {
    int W = ui.w, H = ui.h;
    ui_clear(&ui, 0x0b1026);
    ui_fill(&ui, 0, 0, W, 64, 0x101a3e);
    ui_fill(&ui, 0, 63, W, 1, UI_ACCENT);
    ui_text(&ui, 16, 12, UI_CYAN, "Aether Linux 2.0");
    ui_text(&ui, 16, 36, UI_MUTED, "Choose a user to sign in");
    for (int i = 0; i < nusers; i++) {
        int x, y, w, h;
        if (!row_geom(i, &x, &y, &w, &h)) break;
        int s = (i == sel);
        ui_fill(&ui, x, y, w, h, s ? UI_SEL : 0x141d40);
        if (s) ui_fill(&ui, x, y, 4, h, UI_CYAN);
        ui_fill(&ui, x + 16, y + 11, 32, 32, 0x2f6bff);
        char ini[2] = { users[i].name[0] >= 'a' && users[i].name[0] <= 'z' ? (char)(users[i].name[0] - 32) : users[i].name[0], 0 };
        ui_text(&ui, x + 28, y + 19, 0xffffff, ini);
        ui_text(&ui, x + 60, y + 10, UI_TEXT, users[i].full);
        char sub[64];
        snprintf(sub, sizeof(sub), "%s  -  uid %d", users[i].name, users[i].uid);
        ui_text(&ui, x + 60, y + 30, UI_MUTED, sub);
    }
    ui_text(&ui, 16, H - 22, UI_MUTED, "Tap a user or press Enter to sign in");
    char auto_t[64];
    snprintf(auto_t, sizeof(auto_t), "Auto sign-in in %ds (aether.login=0 disables)", auto_left);
    ui_text(&ui, 16, H - 42, UI_MUTED, auto_t);
    ui_present(&ui);
}
#define SESSION_UID_FILE "/run/aether-login.uid"
int main(void) {
    load_users();
    /* no active desktop session while the login screen is shown: aetherd only
     * authorises the uid recorded here (root-written) for privileged commands */
    if (geteuid() == 0) unlink(SESSION_UID_FILE);
    if (ui_open(&ui, "Aether Login", 520, 480) < 0) {
        /* no compositor socket: just start the desktop as the first user */
        goto launch;
    }
    render();
    time_t t0 = time(NULL);
    int autologin = 8;
    { const char *e = getenv("AETHER_AUTOLOGIN_SEC"); if (e && *e) autologin = atoi(e); }
    int last_left = -1;
    for (;;) {
        if (autologin >= 0) {
            int left = autologin - (int)(time(NULL) - t0);
            if (left <= 0) break;
            if (left != last_left) { auto_left = left; last_left = left; render(); }
        }
        agp_event ev;
        if (!ui_poll(&ui, &ev, 200)) continue;
        if (ev.type == AGP_EV_CLOSE) { ui_close(&ui); if (geteuid() == 0) unlink(SESSION_UID_FILE); return 0; }
        if (ev.type == AGP_EV_KEY) {
            int k = ev.v[0];
            if (k == AGP_KEY_DOWN) sel = (sel + 1) % nusers;
            else if (k == AGP_KEY_UP) sel = (sel + nusers - 1) % nusers;
            else if (k == AGP_KEY_ENTER) break;
            else if (k == AGP_KEY_ESC) { ui_close(&ui); if (geteuid() == 0) unlink(SESSION_UID_FILE); return 0; }
        } else if (ev.type == AGP_EV_MOUSE_DOWN) {
            for (int i = 0; i < nusers; i++) {
                int x, y, w, h;
                if (!row_geom(i, &x, &y, &w, &h)) break;
                if (ev.v[0] >= x && ev.v[0] < x + w && ev.v[1] >= y && ev.v[1] < y + h) { sel = i; goto chosen; }
            }
        }
        render();
    }
chosen:
    ui_close(&ui);
launch:;
    const char *nm = users[sel].name;
    int uid = users[sel].uid;
    char home[128];
    snprintf(home, sizeof(home), "/home/%s", nm);
    if (access(home, F_OK) != 0) snprintf(home, sizeof(home), "/home/aether");
    setenv("HOME", home, 1);
    setenv("USER", nm, 1);
    setenv("LOGNAME", nm, 1);
    setenv("AETHER_USER", nm, 1);
    if (geteuid() == 0) {
        /* Record the active console login session for aetherd (SO_PEERCRED admin
         * checks accept only root or this uid). Written as root, 0644, in /run. */
        int sf = open(SESSION_UID_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (sf >= 0) {
            char sb[32];
            int sn = snprintf(sb, sizeof(sb), "%d\n", uid);
            ssize_t wr = write(sf, sb, (size_t)sn);
            (void)wr;
            close(sf);
            chown(SESSION_UID_FILE, 0, 0);
            chmod(SESSION_UID_FILE, 0644);
        }
        /* Security: display + input devices are root-only by default; hand them to the
         * logged-in desktop user right before dropping privileges (0600 owned by uid). */
        static const char *devs[] = { "/dev/fb0", "/dev/dri/card0", "/dev/dri/card1", "/dev/tty0",
                                       "/dev/console", NULL };
        for (int di = 0; devs[di]; di++) { chown(devs[di], uid, uid); chmod(devs[di], 0600); }
        DIR *dd = opendir("/dev/input");
        if (dd) {
            struct dirent *de;
            while ((de = readdir(dd))) {
                if (strncmp(de->d_name, "event", 5) != 0) continue;
                char dp[160];
                snprintf(dp, sizeof(dp), "/dev/input/%s", de->d_name);
                chown(dp, uid, uid);
                chmod(dp, 0600);
            }
            closedir(dd);
        }
        setgid(uid); setuid(uid);
    }
    if (chdir(home) != 0) { /* keep cwd */ }
    execl("/usr/bin/aurora-desktop", "aurora-desktop", (char *)NULL);
    execl("/system/bin/aurora-desktop", "aurora-desktop", (char *)NULL);
    perror("aurora-login: exec aurora-desktop");
    return 1;
}
