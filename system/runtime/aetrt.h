/* AetherRT runtime library — shared by the interpreter (avm) and AOT-compiled natives (.oat) */
#ifndef AETRT_H
#define AETRT_H

#include "aetrt_libc.h"

/* Native function indices (see docs/ABC-SPEC.md §4) */
enum {
    NAT_PRINT = 0,       /* unused directly */
    NAT_PRINT_INT = 1,
    NAT_PRINT_STR = 2,
    NAT_STR_LEN = 3,
    NAT_STR_CONCAT = 4,
    NAT_STR_EQ = 5,
    NAT_READ_LINE = 6,
    NAT_EXIT = 7,
    NAT_TIME_MS = 8,
    NAT_RAND = 9,
    NAT_SLEEP_MS = 10,
    NAT_FILE_READ = 11,
    NAT_FILE_WRITE = 12,
    NAT_ARG_COUNT = 13,
    NAT_ARG_GET = 14,
    NAT_TO_INT = 15,
    NAT_TO_STR = 16,
    NAT_STR_SUB = 17,
    NAT_GUI_OPEN = 18,
    NAT_GUI_CLOSE = 19,
    NAT_GUI_FILL = 20,
    NAT_GUI_TEXT = 21,
    NAT_GUI_FLUSH = 22,
    NAT_GUI_POLL = 23,
    NAT_GUI_EVT_A = 24,
    NAT_GUI_EVT_B = 25,
    NAT_GUI_WIDTH = 26,
    NAT_GUI_HEIGHT = 27,
    NAT_GUI_RECT = 28,
    NAT_EXEC_CMD = 29,
    NAT_GUI_BUTTON = 30,     /* gui_button(fd,x,y,w,h,label)  - draw a widget button */
    NAT_GUI_CLICK_HIT = 31,  /* gui_click_hit(x,y,w,h)        - consume latest click if inside */
    NAT_PERM_REQ = 32,       /* request_permission(name)      - asks the desktop to prompt the user */
    NAT_OPEN_FILE = 33,      /* open_file(path)               - "open with" chooser in the desktop */
    NAT_GUI_INPUT = 34,      /* gui_input(fd,x,y,w,h,text)    - labelled text input field */
    NAT_GUI_LIST = 35,       /* gui_list(fd,x,y,w,h,count)    - list container frame */
    NAT_GUI_LIST_ITEM = 36,  /* gui_list_item(fd,x,y,w,h,sel,label) - list row (highlight if sel) */
    NAT_GUI_INPUT_HIT = 37   /* gui_input_hit(x,y,w,h)        - consume latest click if inside */
};

/* runtime helpers used by AOT-generated C code */
int64_t *rt_newarr(int64_t n);
int64_t rt_arr_get(const int64_t *a, int64_t i);
void rt_arr_set(int64_t *a, int64_t i, int64_t v);
int64_t rt_arr_len(const int64_t *a);
char *rt_str_concat(const char *a, const char *b);
int64_t rt_str_eq(const char *a, const char *b);

/* unified native dispatcher */
int64_t aetrt_native(int idx, const int64_t *args, int argc);

/* must be called once at program start with argv */
void aetrt_init(int argc, char **argv);

#endif
