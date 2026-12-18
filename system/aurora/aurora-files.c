/* aurora-files — Aurora Desktop file manager */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include "../common/ui.h"

typedef struct { char name[64]; int isdir; } Ent;
static Ent ents[256];
static int nent = 0, sel = 0, top = 0;
static char curdir[256] = "/home/aether";
static int viewer = 0;
static char vlines[120][84];
static int nv = 0;
static Ui ui;

static int cmp_ent(const void *a, const void *b) {
    const Ent *x = (const Ent *)a, *y = (const Ent *)b;
    if (x->isdir != y->isdir) return y->isdir - x->isdir;
    return strcmp(x->name, y->name);
}
static void load_dir(void) {
    nent = 0;
    struct stat st;
    if (stat(curdir, &st) != 0 || !S_ISDIR(st.st_mode)) snprintf(curdir, sizeof(curdir), "/");
    DIR *d = opendir(curdir);
    if (!d) { nent = 0; return; }
    struct dirent *de;
    while ((de = readdir(d)) && nent < 255) {
        if (strcmp(de->d_name, ".") == 0) continue;
        Ent *e = &ents[nent++];
        snprintf(e->name, sizeof(e->name), "%.63s", de->d_name);
        char p[512];
        snprintf(p, sizeof(p), "%s/%s", curdir, de->d_name);
        e->isdir = (stat(p, &st) == 0 && S_ISDIR(st.st_mode));
    }
    closedir(d);
    qsort(ents, (size_t)nent, sizeof(Ent), cmp_ent);
    sel = 0; top = 0;
}
static void open_sel(void) {
    if (nent == 0) return;
    char p[512];
    snprintf(p, sizeof(p), "%s/%s", curdir, ents[sel].name);
    if (ents[sel].isdir) {
        if (strcmp(ents[sel].name, "..") == 0) {
            char *sl = strrchr(curdir, '/');
            if (sl && sl != curdir) *sl = 0;
            else snprintf(curdir, sizeof(curdir), "/");
        } else {
            char np[256];
            snprintf(np, sizeof(np), "%s/%s", strcmp(curdir, "/") == 0 ? "" : curdir, ents[sel].name);
            snprintf(curdir, sizeof(curdir), "%s", np);
        }
        load_dir();
    } else {
        FILE *f = fopen(p, "r");
        if (!f) return;
        nv = 0;
        char line[256];
        while (fgets(line, sizeof(line), f) && nv < 120) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
            snprintf(vlines[nv++], sizeof(vlines[0]), "%.83s", line);
        }
        fclose(f);
        viewer = 1;
    }
}
static void render(void) {
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, ui.w, 24, UI_BAR);
    ui_fill(&ui, 0, 24, ui.w, 1, UI_ACCENT);
    if (viewer) {
        ui_text(&ui, 8, 4, UI_CYAN, "File Viewer - any key returns");
        for (int i = 0; i < nv && 28 + i * 16 < ui.h - 4; i++)
            ui_text(&ui, 8, 30 + i * 16, UI_TEXT, vlines[i]);
        ui_present(&ui);
        return;
    }
    ui_text(&ui, 8, 4, UI_CYAN, curdir);
    int rows = (ui.h - 24) / 16;
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;
    for (int i = top; i < nent && i < top + rows; i++) {
        int y = 28 + (i - top) * 16;
        if (i == sel) ui_fill(&ui, 0, y - 1, ui.w, 16, UI_SEL);
        char label[96];
        snprintf(label, sizeof(label), "%c %s", ents[i].isdir ? '[' : '-', ents[i].name);
        ui_text(&ui, 10, y, ents[i].isdir ? UI_CYAN : UI_TEXT, label);
    }
    ui_fill(&ui, 0, ui.h - 18, ui.w, 18, 0x0e1430);
    ui_text(&ui, 8, ui.h - 16, UI_MUTED, "Up/Down: select  Enter: open  Backspace: up");
    ui_present(&ui);
}
int main(int argc, char **argv) {
    if (argc > 1) snprintf(curdir, sizeof(curdir), "%.255s", argv[1]);
    if (ui_open(&ui, "Files", 600, 380) < 0) return 1;
    load_dir();
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 150)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (viewer) {
            if (ev.type == AGP_EV_KEY || ev.type == AGP_EV_MOUSE_DOWN) { viewer = 0; render(); }
            continue;
        }
        if (ev.type == AGP_EV_KEY) {
            int k = ev.v[0];
            if (k == AGP_KEY_ESC) break;
            if (k == AGP_KEY_UP) { if (sel > 0) sel--; }
            else if (k == AGP_KEY_DOWN) { if (sel < nent - 1) sel++; }
            else if (k == AGP_KEY_ENTER) open_sel();
            else if (k == AGP_KEY_BACKSPACE) {
                char *sl = strrchr(curdir, '/');
                if (sl && sl != curdir) { *sl = 0; load_dir(); }
                else if (strcmp(curdir, "/") != 0) { snprintf(curdir, sizeof(curdir), "/"); load_dir(); }
            }
        } else if (ev.type == AGP_EV_MOUSE_DOWN) {
            int row = (ev.v[1] - 28) / 16 + top;
            if (row >= 0 && row < nent) {
                if (row == sel) open_sel();
                else sel = row;
            }
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
