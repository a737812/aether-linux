/* aurora-bl — Bootloader unlock application.
 * Shows the bootloader lock state (LOCKED by default). Official unlock keeps all
 * data; tampering with the state file outside of this app wipes user data on boot.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../common/ui.h"

#define BL_CONF "/etc/aether/bootloader.conf"

static Ui ui;
static int unlocked = 0;
static int confirm = 0;
static char msg[160] = "";

static void read_state(void) {
    unlocked = 0;
    FILE *f = fopen(BL_CONF, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "state=unlocked", 14) == 0) unlocked = 1;
    }
    fclose(f);
}
static void run_ctl(const char *cmd) {
    char c[200];
    snprintf(c, sizeof(c), "aetherctl %s > /tmp/aurora-bl.out 2>&1", cmd);
    int r = system(c);
    (void)r;
    confirm = 0;
    read_state();
    snprintf(msg, sizeof(msg), "%s", unlocked ? "Bootloader is now UNLOCKED (data preserved)" : "Bootloader is now LOCKED");
    /* Since 2.8.0 aetherd authorises the logged-in session user (SO_PEERCRED +
     * /run/aether-login.uid); the refusal path only triggers outside a session. */
    {
        FILE *of = fopen("/tmp/aurora-bl.out", "r");
        if (of) {
            char ob[200];
            if (fgets(ob, sizeof(ob), of) && strstr(ob, "permission denied"))
                snprintf(msg, sizeof(msg), "Root required: run 'aetherctl' in a root shell (shell runlevel)");
            fclose(of);
        }
    }
}

static void fit(int x, int y, unsigned int c, const char *s, int maxw) {
    char b[160];
    int maxc = maxw / 8;
    if (maxc < 1) return;
    if (maxc > (int)sizeof(b) - 1) maxc = (int)sizeof(b) - 1;
    snprintf(b, sizeof(b), "%.*s", maxc, s);
    ui_text(&ui, x, y, c, b);
}

static void render(void) {
    int W = ui.w, H = ui.h;
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, W, 32, UI_BAR);
    ui_fill(&ui, 0, 32, W, 1, UI_ACCENT);
    ui_text(&ui, 10, 8, UI_CYAN, "Bootloader");
    char t[160];
    unsigned int sc = unlocked ? UI_GREEN : 0xff7b7b;
    snprintf(t, sizeof(t), "Status: %s", unlocked ? "UNLOCKED" : "LOCKED");
    ui_text(&ui, 14, 48, sc, t);
    fit(14, 76, UI_TEXT, unlocked ? "The bootloader is unlocked (official)." : "The bootloader is locked (default, maximum safety).",
        W - 28);
    fit(14, 98, UI_MUTED, "Official unlock (this app) keeps all your data.", W - 28);
    fit(14, 114, UI_MUTED, "Modifying the lock state by third-party tools or", W - 28);
    fit(14, 130, UI_MUTED, "outside this app is treated as a violation and will", W - 28);
    fit(14, 146, UI_MUTED, "ERASE user data on the next boot.", W - 28);
    const char *lbl = unlocked ? (confirm ? "Tap again to re-lock" : "Re-lock bootloader")
                               : (confirm ? "Tap again to unlock" : "Unlock bootloader");
    ui_fill(&ui, 14, 186, W - 28, 44, confirm ? 0xc47a2f : (unlocked ? 0x5a2330 : 0x1f6b46));
    ui_text(&ui, 14 + (W - 28 - (int)strlen(lbl) * 8) / 2, 200, 0xffffff, lbl);
    ui_fill(&ui, 14, 240, W - 28, 34, 0x16214a);
    ui_text(&ui, 14 + (W - 28 - 48) / 2, 249, UI_TEXT, "Close");
    if (msg[0]) fit(14, 290, UI_CYAN, msg, W - 28);
    (void)H;
    ui_present(&ui);
}

int main(void) {
    if (ui_open(&ui, "Bootloader", 520, 380) < 0) return 1;
    read_state();
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 180)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type == AGP_EV_KEY && ev.v[0] == AGP_KEY_ESC) break;
        if (ev.type == AGP_EV_MOUSE_DOWN) {
            int x = ev.v[0], y = ev.v[1], W = ui.w;
            if (y >= 186 && y < 230 && x >= 14 && x < W - 14) {
                if (!confirm) { confirm = 1; msg[0] = 0; }
                else run_ctl(unlocked ? "relock-bootloader" : "unlock-bootloader");
            } else if (y >= 240 && y < 274) {
                break;
            }
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
