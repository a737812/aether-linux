/* aurora-ui helper implementation (AGP client shim) */
#include "ui.h"
#include <string.h>

int ui_open(Ui *u, const char *title, int w, int h) {
    u->w = w; u->h = h;
    u->fd = agp_open(title, w, h);
    return u->fd;
}
void ui_clear(Ui *u, unsigned int color) { agp_fill(u->fd, 0, 0, u->w, u->h, color); }
void ui_fill(Ui *u, int x, int y, int w, int h, unsigned int color) { agp_fill(u->fd, x, y, w, h, color); }
void ui_text(Ui *u, int x, int y, unsigned int color, const char *s) { agp_text(u->fd, x, y, color, s); }
void ui_rect(Ui *u, int x, int y, int w, int h, unsigned int color) { agp_rect(u->fd, x, y, w, h, color, 1); }
void ui_present(Ui *u) { agp_flush(u->fd); }
int ui_poll(Ui *u, agp_event *ev, int timeout_ms) {
    int r = agp_poll(u->fd, ev, timeout_ms);
    if (r && ev->type == AGP_EV_RESIZE) { u->w = ev->v[0]; u->h = ev->v[1]; }
    return r;
}
void ui_close(Ui *u) { agp_close(u->fd); u->fd = -1; }
