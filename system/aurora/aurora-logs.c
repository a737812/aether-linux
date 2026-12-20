/* aurora-logs — system log viewer (developer tool): lists /var/log files and
 * shows the tail of a chosen file (aether.log, modules.log, aurora-desktop.log ...). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include "../common/ui.h"

#define MAX_FILES 24
#define MAX_LINES 400
#define LINE_CH 150
static Ui ui;
static char names[MAX_FILES][64];
static long sizes[MAX_FILES];
static int nfiles = 0;
static int view = -1;          /* -1 = file list */
static char lines[MAX_LINES][LINE_CH];
static int nlines = 0;
static int scroll_y = 0;
static char status[128] = "System logs (/var/log)";

static const char *logdir(void) {
    const char *e = getenv("AETHER_LOGDIR");
    return (e && *e) ? e : "/var/log";
}
static void load_files(void) {
    nfiles = 0;
    DIR *d = opendir(logdir());
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) && nfiles < MAX_FILES) {
        if (de->d_name[0] == '.') continue;
        char p[300];
        snprintf(p, sizeof(p), "%s/%s", logdir(), de->d_name);
        struct stat st;
        if (stat(p, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        snprintf(names[nfiles], sizeof(names[0]), "%s", de->d_name);
        sizes[nfiles] = (long)st.st_size;
        nfiles++;
    }
    closedir(d);
}
static void load_file(int idx) {
    nlines = 0; scroll_y = 0;
    char p[300];
    snprintf(p, sizeof(p), "%s/%s", logdir(), names[idx]);
    FILE *f = fopen(p, "r");
    if (!f) { snprintf(status, sizeof(status), "Cannot open %s", names[idx]); return; }
    /* read all lines, keep the last MAX_LINES */
    char buf[LINE_CH + 4];
    while (fgets(buf, sizeof(buf), f)) {
        size_t l = strlen(buf);
        while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = 0;
        if (nlines >= MAX_LINES) {
            memmove(lines[0], lines[1], sizeof(lines[0]) * (MAX_LINES - 1));
            nlines = MAX_LINES - 1;
        }
        snprintf(lines[nlines++], sizeof(lines[0]), "%s", buf);
    }
    fclose(f);
    snprintf(status, sizeof(status), "%s - %d lines - Esc back, Up/Down scroll", names[idx], nlines);
}
static void render(void) {
    int W = ui.w, H = ui.h;
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, W, 34, UI_BAR);
    ui_fill(&ui, 0, 34, W, 1, UI_ACCENT);
    ui_text(&ui, 10, 9, UI_CYAN, "Logs");
    ui_text(&ui, W - 10 - (int)strlen("logs") * 8, 9, UI_MUTED, "logs");
    int vis = (H - 34 - 24) / 16;
    if (vis < 1) vis = 1;
    if (view < 0) {
        for (int i = 0; i < nfiles && i < vis; i++) {
            int y = 40 + i * 20;
            ui_fill(&ui, 8, y - 2, W - 16, 18, i == 0 ? 0x141d40 : 0x10183a);
            ui_text(&ui, 14, y, UI_TEXT, names[i]);
            char sz[32];
            snprintf(sz, sizeof(sz), "%ld B", sizes[i]);
            ui_text(&ui, W - 14 - (int)strlen(sz) * 8, y, UI_MUTED, sz);
        }
        if (nfiles == 0) ui_text(&ui, 14, 44, UI_MUTED, "No log files in /var/log");
    } else {
        int maxc = (W - 16) / 8;
        if (maxc > LINE_CH + 2) maxc = LINE_CH + 2;
        if (maxc < 1) maxc = 1;
        if (scroll_y > nlines - vis) scroll_y = nlines - vis;
        if (scroll_y < 0) scroll_y = 0;
        char b[LINE_CH + 8];
        for (int i = 0; i < vis && scroll_y + i < nlines; i++) {
            snprintf(b, sizeof(b), "%.*s", maxc, lines[scroll_y + i]);
            ui_text(&ui, 8, 40 + i * 16, UI_TEXT, b);
        }
    }
    ui_fill(&ui, 0, H - 24, W, 24, 0x0e1430);
    ui_fill(&ui, 0, H - 24, W, 1, 0x24346e);
    ui_text(&ui, 8, H - 19, UI_MUTED, status);
    ui_present(&ui);
}
int main(void) {
    if (ui_open(&ui, "Logs", 700, 520) < 0) return 1;
    load_files();
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 200)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type == AGP_EV_KEY) {
            int k = ev.v[0];
            if (k == AGP_KEY_ESC) {
                if (view >= 0) { view = -1; status[0] = 0; snprintf(status, sizeof(status), "System logs (%s)", logdir()); }
                else break;
            } else if (k == AGP_KEY_DOWN) scroll_y += 2;
            else if (k == AGP_KEY_UP) scroll_y -= 2;
            else if (k == 'r' || k == 'R') { if (view >= 0) load_file(view); else load_files(); }
            if (scroll_y < 0) scroll_y = 0;
        } else if (ev.type == AGP_EV_MOUSE_DOWN) {
            if (view < 0) {
                int vis = (ui.h - 34 - 24) / 16;
                for (int i = 0; i < nfiles && i < vis; i++) {
                    int y = 40 + i * 20;
                    if (ev.v[1] >= y - 2 && ev.v[1] < y + 16 && ev.v[0] >= 8 && ev.v[0] < ui.w - 8) { view = i; load_file(i); break; }
                }
            } else if (ev.v[0] >= ui.w - 14) {
                if (ev.v[1] < ui.h / 2) scroll_y -= 5; else scroll_y += 5;
                if (scroll_y < 0) scroll_y = 0;
            }
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
