/* org.aether.nativehello — native ELF .axp app using Aurora Graphics Protocol */
#include "../../system/common/agp.h"
#include <stdio.h>
#include <unistd.h>

int main(void) {
    int fd = agp_open("Native Hello", 460, 230);
    if (fd < 0) { fprintf(stderr, "nativehello: cannot connect to Aurora desktop\n"); return 1; }
    fprintf(stderr, "nativehello: window opened (native app)\n");
    for (int i = 0; i < 3000; i++) {
        agp_fill(fd, 0, 0, 460, 230, 0x10203a);
        agp_fill(fd, 0, 0, 460, 28, 0x1b2450);
        agp_text(fd, 10, 6, 0x7df9ff, "org.aether.nativehello  -  native app");
        agp_text(fd, 20, 50, 0xe8ecff, "Hello from a NATIVE ELF .axp app!");
        agp_text(fd, 20, 84, 0x8b96c8, "mode=native (no bytecode runtime)");
        agp_text(fd, 20, 104, 0x8b96c8, "Drawn via Aurora Graphics Protocol (AGP)");
        agp_fill(fd, 20, 140, 140, 4, 0x5b8cff);
        agp_fill(fd, 160, 140, 140, 4, 0x7df9ff);
        agp_fill(fd, 300, 140, 140, 4, 0xb66bff);
        agp_text(fd, 20, 180, 0x8b96c8, "Press Esc to close");
        agp_flush(fd);
        agp_event ev;
        if (agp_poll(fd, &ev, 50)) {
            if (ev.type == AGP_EV_CLOSE) break;
            if (ev.type == AGP_EV_KEY && ev.v[0] == AGP_KEY_ESC) break;
        }
    }
    agp_close(fd);
    return 0;
}
