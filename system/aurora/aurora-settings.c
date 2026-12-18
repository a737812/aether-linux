/* aurora-settings — Aurora Desktop settings & system info */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../common/ui.h"

static Ui ui;
static char lines[24][128];
static int nlines = 0;

static void add(const char *s) {
    if (nlines < 24) snprintf(lines[nlines++], sizeof(lines[0]), "%.127s", s);
}
static void first_line(const char *path, const char *label) {
    FILE *f = fopen(path, "r");
    char buf[200] = "(unavailable)";
    if (f) { if (!fgets(buf, sizeof(buf), f)) buf[0] = 0; fclose(f); }
    size_t l = strlen(buf);
    while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = 0;
    char out[160];
    snprintf(out, sizeof(out), "%s: %s", label, buf);
    add(out);
}
static void gather(void) {
    nlines = 0;
    char buf[160];
    add("== System Information ==");
    FILE *f = fopen("/etc/aether/version", "r");
    if (f) {
        char v[128] = "";
        if (fgets(v, sizeof(v), f)) { size_t l = strlen(v); while (l > 0 && (v[l - 1] == '\n' || v[l - 1] == '\r')) v[--l] = 0; }
        fclose(f);
        snprintf(buf, sizeof(buf), "OS: %.110s", v);
        add(buf);
    }
    first_line("/proc/version", "Kernel");
    f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof(line), f)) {
            if (strncmp(line, "MemTotal:", 9) == 0) {
                char *sp = strchr(line, ' '); if (sp) *sp = ' ';
                snprintf(buf, sizeof(buf), "Memory: %.100s", line);
                add(buf);
                break;
            }
        }
        fclose(f);
    }
    /* installed packages */
    int npkg = 0, napp = 0;
    f = fopen("/var/lib/aet/installed.db", "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            npkg++;
            if (strstr(line, "|application|")) napp++;
        }
        fclose(f);
    }
    snprintf(buf, sizeof(buf), "Packages installed: %d (applications: %d)", npkg, napp);
    add(buf);
    add("== Aurora Desktop ==");
    add("Compositor: aurora-desktop (fbdev, AGP protocol)");
    add("Theme: Deep Space + Aurora Ribbon");
    add("Colors: #0b1026 / #7df9ff / #5b8cff / #b66bff");
    add("Font: 8x16 bitmap (DejaVuSansMono derived)");
    add("== Tips ==");
    add("Open the Aether launcher from the bottom-left button.");
    add("Root shell runlevel: add aether.runlevel=shell in GRUB.");
    add("Packages: aet list | aet search | aet version");
    add("Runtime: abcc, abcasm, avm, aot (ART-like .abc/.oat)");
}
static void render(void) {
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, ui.w, 24, UI_BAR);
    ui_fill(&ui, 0, 24, ui.w, 1, UI_ACCENT);
    ui_text(&ui, 8, 4, UI_CYAN, "Settings - System Information");
    for (int i = 0; i < nlines && 30 + i * 16 < ui.h - 4; i++) {
        unsigned int c = UI_TEXT;
        if (lines[i][0] == '=') c = UI_CYAN;
        ui_text(&ui, 10, 30 + i * 16, c, lines[i]);
    }
    ui_present(&ui);
}
int main(void) {
    if (ui_open(&ui, "Settings", 600, 380) < 0) return 1;
    gather();
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 150)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type == AGP_EV_KEY && ev.v[0] == AGP_KEY_ESC) break;
    }
    ui_close(&ui);
    return 0;
}
