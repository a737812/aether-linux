/* aurora-about — Aurora Desktop about dialog */
#include <stdio.h>
#include <string.h>
#include "../common/ui.h"

int main(void) {
    Ui ui;
    if (ui_open(&ui, "About Aether Linux", 560, 340) < 0) return 1;
    ui_clear(&ui, 0x0b1026);
    /* aurora ribbon strip */
    for (int i = 0; i < 8; i++) {
        unsigned int cols[4] = { UI_CYAN, UI_ACCENT, 0x8f7dff, 0xb66bff };
        ui_fill(&ui, 0, i * 3, ui.w, 3, cols[i % 4]);
    }
    /* emblem: two rings */
    ui_rect(&ui, 20, 60, 70, 70, UI_CYAN);
    ui_rect(&ui, 60, 60, 70, 70, UI_ACCENT);
    ui_fill(&ui, 60, 60, 30, 70, 0x0b1026);
    ui_text(&ui, 70, 92, UI_CYAN, "AE");
    ui_text(&ui, 160, 62, UI_CYAN, "AETHER LINUX");
    ui_text(&ui, 160, 84, UI_TEXT, "Version 0.1.0 \"Aurora\"");
    ui_text(&ui, 160, 104, UI_MUTED, "The independent Linux distribution:");
    ui_text(&ui, 160, 120, UI_MUTED, "own init, package manager, runtime & desktop");
    ui_text(&ui, 24, 160, UI_TEXT, "aetherd  - PID 1 init + aetherctl control");
    ui_text(&ui, 24, 178, UI_TEXT, "aet      - .asp software / .axp app packages");
    ui_text(&ui, 24, 196, UI_TEXT, "AetherRT - .abc bytecode + aot (.oat) like ART");
    ui_text(&ui, 24, 214, UI_TEXT, "Aurora   - compositor, windows, panel, launcher");
    ui_text(&ui, 24, 232, UI_TEXT, "Apps     - Terminal Files Store Editor Calc");
    ui_fill(&ui, 0, ui.h - 26, ui.w, 26, 0x0e1430);
    ui_text(&ui, 12, ui.h - 19, UI_MUTED, "Apache-2.0  |  press Esc or click x to close");
    ui_present(&ui);
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 300)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type == AGP_EV_KEY && ev.v[0] == AGP_KEY_ESC) break;
    }
    ui_close(&ui);
    return 0;
}
