/* aurora-ui — tiny helper layer over AGP for built-in Aurora apps */
#ifndef AURORA_UI_H
#define AURORA_UI_H
#include "agp.h"

typedef struct { int fd; int w, h; } Ui;

int  ui_open(Ui *u, const char *title, int w, int h);
void ui_clear(Ui *u, unsigned int color);
void ui_fill(Ui *u, int x, int y, int w, int h, unsigned int color);
void ui_text(Ui *u, int x, int y, unsigned int color, const char *s);
void ui_rect(Ui *u, int x, int y, int w, int h, unsigned int color);
void ui_present(Ui *u);
int  ui_poll(Ui *u, agp_event *ev, int timeout_ms);
void ui_close(Ui *u);

#define UI_BG      0x121a36u
#define UI_BAR     0x1b2450u
#define UI_TEXT    0xe8ecffu
#define UI_MUTED   0x8b96c8u
#define UI_ACCENT  0x5b8cffu
#define UI_CYAN    0x7df9ffu
#define UI_GREEN   0x5ee39au
#define UI_SEL     0x24346eu

#endif
