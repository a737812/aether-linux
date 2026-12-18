/* aurora-edit — Aurora Desktop simple text editor */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "../common/ui.h"

#define MAXL 200
#define MAXC 80
static char lines[MAXL][MAXC];
static int nl = 1, cur_l = 0;
static char path[256] = "/home/aether/notes.txt";
static char status[128] = "F2: save   ESC: quit";
static Ui ui;

static void load(void) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char buf[512];
    nl = 0;
    while (fgets(buf, sizeof(buf), f) && nl < MAXL) {
        size_t l = strlen(buf);
        while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = 0;
        snprintf(lines[nl], MAXC, "%.*s", MAXC - 1, buf);
        nl++;
    }
    if (nl == 0) nl = 1;
    cur_l = nl - 1;
    fclose(f);
}
static void save(void) {
    FILE *f = fopen(path, "w");
    if (!f) { snprintf(status, sizeof(status), "ERROR: cannot save %s", path); return; }
    for (int i = 0; i < nl; i++) fprintf(f, "%s\n", lines[i]);
    fclose(f);
    snprintf(status, sizeof(status), "Saved %d line(s) to %s", nl, path);
}
static void render(void) {
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, ui.w, 24, UI_BAR);
    ui_fill(&ui, 0, 24, ui.w, 1, UI_ACCENT);
    char t[300];
    snprintf(t, sizeof(t), "Editor - %s", path);
    ui_text(&ui, 8, 4, UI_CYAN, t);
    int rows = (ui.h - 24 - 20) / 16;
    int top = 0;
    if (cur_l >= rows) top = cur_l - rows + 1;
    for (int i = 0; i < rows && top + i < nl; i++) {
        int y = 28 + i * 16;
        if (top + i == cur_l) {
            ui_fill(&ui, 0, y - 1, ui.w, 16, UI_SEL);
            ui_fill(&ui, 6 + (int)strlen(lines[top + i]) * 8, y, 7, 14, UI_CYAN);
        }
        ui_text(&ui, 6, y, UI_TEXT, lines[top + i]);
    }
    ui_fill(&ui, 0, ui.h - 18, ui.w, 18, 0x0e1430);
    ui_text(&ui, 8, ui.h - 16, UI_GREEN, status);
    ui_present(&ui);
}
int main(int argc, char **argv) {
    if (argc > 1) snprintf(path, sizeof(path), "%.255s", argv[1]);
    if (ui_open(&ui, "Editor", 640, 400) < 0) return 1;
    load();
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 150)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type != AGP_EV_KEY) continue;
        int k = ev.v[0];
        int len = (int)strlen(lines[cur_l]);
        if (k == AGP_KEY_ESC) break;
        else if (k == 1005 /* F2 */) save();
        else if (k == AGP_KEY_ENTER) {
            if (nl < MAXL) {
                for (int i = nl; i > cur_l + 1; i--) memcpy(lines[i], lines[i - 1], MAXC);
                lines[cur_l + 1][0] = 0;
                nl++;
                cur_l++;
            }
        } else if (k == AGP_KEY_BACKSPACE) {
            if (len > 0) lines[cur_l][len - 1] = 0;
            else if (cur_l > 0) {
                for (int i = cur_l; i < nl - 1; i++) memcpy(lines[i], lines[i + 1], MAXC);
                nl--; cur_l--;
            }
        } else if (k == AGP_KEY_UP) { if (cur_l > 0) cur_l--; }
        else if (k == AGP_KEY_DOWN) { if (cur_l < nl - 1) cur_l++; }
        else if (k >= 32 && k < 127 && len < MAXC - 2) {
            lines[cur_l][len] = (char)k;
            lines[cur_l][len + 1] = 0;
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
