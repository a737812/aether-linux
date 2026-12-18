/* aurora-store — Aurora Desktop app store (offline repo) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../common/ui.h"

#define REPO_INDEX "/usr/share/aether/repo/index.txt"
typedef struct { char name[64]; char kind[24]; char ver[24]; char desc[120]; char file[64]; } Item;
static Item items[64];
static int nitems = 0, sel = 0;
static char status[128] = "Enter: install selected package";
static Ui ui;

static int is_installed(const char *name) {
    FILE *f = fopen("/var/lib/aet/installed.db", "r");
    if (!f) return 0;
    char line[256];
    size_t nl = strlen(name);
    int found = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, name, nl) == 0 && line[nl] == '|') { found = 1; break; }
    }
    fclose(f);
    return found;
}
static void load_repo(void) {
    nitems = 0;
    FILE *f = fopen(REPO_INDEX, "r");
    if (!f) { snprintf(status, sizeof(status), "no repository at " REPO_INDEX); return; }
    char line[512];
    while (fgets(line, sizeof(line), f) && nitems < 64) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (!l || line[0] == '#') continue;
        Item *it = &items[nitems];
        memset(it, 0, sizeof(*it));
        char *p = line;
        char *f1 = strsep(&p, "|"), *f2 = strsep(&p, "|"), *f3 = strsep(&p, "|"), *f4 = strsep(&p, "|"), *f5 = strsep(&p, "|");
        if (!f5) continue;
        snprintf(it->name, sizeof(it->name), "%.63s", f1);
        snprintf(it->kind, sizeof(it->kind), "%.23s", f2);
        snprintf(it->ver, sizeof(it->ver), "%.23s", f3);
        snprintf(it->desc, sizeof(it->desc), "%.119s", f4);
        snprintf(it->file, sizeof(it->file), "%.63s", f5);
        nitems++;
    }
    fclose(f);
}
static void install_sel(void) {
    if (nitems == 0) return;
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "aet install '%s' > /tmp/aurora-store.out 2>&1", items[sel].file);
    int r = system(cmd); (void)r;
    FILE *f = fopen("/tmp/aurora-store.out", "r");
    char last[128] = "";
    if (f) {
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
            if (l) snprintf(last, sizeof(last), "%.127s", line);
        }
        fclose(f);
    }
    snprintf(status, sizeof(status), "%s", last[0] ? last : "done");
}
static void render(void) {
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, ui.w, 24, UI_BAR);
    ui_fill(&ui, 0, 24, ui.w, 1, UI_ACCENT);
    ui_text(&ui, 8, 4, UI_CYAN, "Aether Store - offline repository");
    for (int i = 0; i < nitems; i++) {
        int y = 32 + i * 34;
        if (y + 30 > ui.h - 22) break;
        if (i == sel) ui_fill(&ui, 6, y - 2, ui.w - 12, 30, UI_SEL);
        char t[128];
        snprintf(t, sizeof(t), "%s  %s  [%s]%s", items[i].name, items[i].ver, items[i].kind,
                 is_installed(items[i].name) ? "  *installed*" : "");
        ui_text(&ui, 14, y, UI_TEXT, t);
        ui_text(&ui, 14, y + 14, UI_MUTED, items[i].desc);
    }
    if (nitems == 0) ui_text(&ui, 14, 40, UI_MUTED, "(no packages)");
    ui_fill(&ui, 0, ui.h - 20, ui.w, 20, 0x0e1430);
    ui_text(&ui, 8, ui.h - 17, UI_GREEN, status);
    ui_present(&ui);
}
int main(void) {
    if (ui_open(&ui, "Store", 640, 400) < 0) return 1;
    load_repo();
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 150)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type == AGP_EV_KEY) {
            int k = ev.v[0];
            if (k == AGP_KEY_ESC) break;
            if (k == AGP_KEY_UP && sel > 0) sel--;
            else if (k == AGP_KEY_DOWN && sel < nitems - 1) sel++;
            else if (k == AGP_KEY_ENTER) install_sel();
        } else if (ev.type == AGP_EV_MOUSE_DOWN) {
            int row = (ev.v[1] - 30) / 34;
            if (row >= 0 && row < nitems) sel = row;
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
