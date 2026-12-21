/* AetherRT runtime library implementation — freestanding (no system headers).
 * Shared by avm (interpreter) and AOT-compiled natives (.oat). */
#include "aetrt.h"
#include "aetrt_libc.h"
#include "../common/agp.h"

static int g_argc = 0;
static char **g_argv = 0;

void aetrt_init(int argc, char **argv) {
    g_argc = argc;
    g_argv = argv;
}

static void *xmalloc(rt_size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        fprintf(stderr, "aetrt: out of memory\n");
        _exit(127);
    }
    return p;
}

/* ---------------- arrays ---------------- */
int64_t *rt_newarr(int64_t n) {
    if (n < 0) n = 0;
    int64_t *raw = (int64_t *)xmalloc((rt_size_t)(n + 1) * sizeof(int64_t));
    raw[0] = n;
    for (int64_t i = 1; i <= n; i++) raw[i] = 0;
    return raw + 1;
}
int64_t rt_arr_len(const int64_t *a) { return a ? a[-1] : 0; }
int64_t rt_arr_get(const int64_t *a, int64_t i) {
    if (!a || i < 0 || i >= a[-1]) return 0;
    return a[i];
}
void rt_arr_set(int64_t *a, int64_t i, int64_t v) {
    if (!a || i < 0 || i >= a[-1]) return;
    a[i] = v;
}

/* ---------------- strings ---------------- */
static char *str_dup(const char *s) {
    if (!s) s = "";
    rt_size_t n = strlen(s);
    char *r = (char *)xmalloc(n + 1);
    memcpy(r, s, n + 1);
    return r;
}
char *rt_str_concat(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    rt_size_t la = strlen(a), lb = strlen(b);
    char *r = (char *)xmalloc(la + lb + 1);
    memcpy(r, a, la);
    memcpy(r + la, b, lb + 1);
    return r;
}
int64_t rt_str_eq(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    return strcmp(a, b) == 0 ? 1 : 0;
}
static char *rt_i64_to_str(int64_t v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", (long long)v);
    return str_dup(buf);
}
static int64_t rt_str_to_i64(const char *s) {
    if (!s) return 0;
    return (int64_t)strtoll(s, (char **)0, 10);
}
static char *rt_str_sub(const char *s, int64_t pos, int64_t len) {
    if (!s) s = "";
    int64_t n = (int64_t)strlen(s);
    if (pos < 0) pos = 0;
    if (pos > n) pos = n;
    if (len < 0) len = 0;
    if (pos + len > n) len = n - pos;
    char *r = (char *)xmalloc((rt_size_t)len + 1);
    memcpy(r, s + pos, (rt_size_t)len);
    r[len] = 0;
    return r;
}

/* ---------------- GUI (AGP) state ---------------- */
#define RT_MAX_GUI 32
typedef struct {
    int used;
    int fd;
    int w, h;
    int64_t ev_a, ev_b;
} RtGui;
static RtGui g_gui[RT_MAX_GUI];
/* last mouse-down position (client coords), consumed by gui_click_hit() */
static int64_t g_click_x = 0, g_click_y = 0;
static int g_click_valid = 0;

static RtGui *gui_find(int fd) {
    int i;
    for (i = 0; i < RT_MAX_GUI; i++)
        if (g_gui[i].used && g_gui[i].fd == fd) return &g_gui[i];
    return 0;
}

/* ---------------- native dispatcher ---------------- */
int64_t aetrt_native(int idx, const int64_t *a, int argc) {
    (void)argc;
    switch (idx) {
    case NAT_PRINT_INT:
        printf("%lld\n", (long long)a[0]);
        fflush(stdout);
        return 0;
    case NAT_PRINT_STR:
        printf("%s\n", a[0] ? (const char *)(intptr_t)a[0] : "");
        fflush(stdout);
        return 0;
    case NAT_STR_LEN:
        return a[0] ? (int64_t)strlen((const char *)(intptr_t)a[0]) : 0;
    case NAT_STR_CONCAT:
        return (int64_t)(intptr_t)rt_str_concat((const char *)(intptr_t)a[0], (const char *)(intptr_t)a[1]);
    case NAT_STR_EQ:
        return rt_str_eq((const char *)(intptr_t)a[0], (const char *)(intptr_t)a[1]);
    case NAT_READ_LINE: {
        char buf[4096];
        rt_size_t n;
        if (!fgets(buf, sizeof(buf), stdin)) return (int64_t)(intptr_t)str_dup("");
        n = strlen(buf);
        while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
        return (int64_t)(intptr_t)str_dup(buf);
    }
    case NAT_EXIT:
        fflush(stdout);
        _exit((int)(a[0] & 0xff));
        return 0;
    case NAT_TIME_MS: {
        struct rt_timespec ts;
        clock_gettime(RT_CLOCK_MONOTONIC, &ts);
        return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000);
    }
    case NAT_RAND:
        return (int64_t)(rand() & 0x7fff);
    case NAT_SLEEP_MS:
        if (a[0] > 0) usleep((unsigned int)(a[0] * 1000));
        return 0;
    case NAT_FILE_READ: {
        const char *path = (const char *)(intptr_t)a[0];
        FILE *f = path ? fopen(path, "rb") : (FILE *)0;
        long sz;
        rt_size_t rd;
        char *buf;
        if (!f) return (int64_t)(intptr_t)str_dup("");
        fseek(f, 0, RT_SEEK_END);
        sz = ftell(f);
        fseek(f, 0, RT_SEEK_SET);
        if (sz < 0) sz = 0;
        if (sz > 4 * 1024 * 1024) sz = 4 * 1024 * 1024;
        buf = (char *)xmalloc((rt_size_t)sz + 1);
        rd = fread(buf, 1, (rt_size_t)sz, f);
        buf[rd] = 0;
        fclose(f);
        return (int64_t)(intptr_t)buf;
    }
    case NAT_FILE_WRITE: {
        const char *path = (const char *)(intptr_t)a[0];
        const char *data = (const char *)(intptr_t)a[1];
        FILE *f = path ? fopen(path, "wb") : (FILE *)0;
        if (!f) return 0;
        if (data) fwrite(data, 1, strlen(data), f);
        fclose(f);
        return 1;
    }
    case NAT_ARG_COUNT:
        return g_argc;
    case NAT_ARG_GET: {
        int i = (int)a[0];
        const char *s = (i >= 0 && i < g_argc && g_argv[i]) ? g_argv[i] : "";
        return (int64_t)(intptr_t)str_dup(s);
    }
    case NAT_TO_INT:
        return rt_str_to_i64((const char *)(intptr_t)a[0]);
    case NAT_TO_STR:
        return (int64_t)(intptr_t)rt_i64_to_str(a[0]);
    case NAT_STR_SUB:
        return (int64_t)(intptr_t)rt_str_sub((const char *)(intptr_t)a[0], a[1], a[2]);

    /* ---- GUI ---- */
    case NAT_GUI_OPEN: {
        const char *title = (const char *)(intptr_t)a[0];
        int w = (int)a[1], h = (int)a[2];
        int fd;
        RtGui *g = 0;
        int i;
        if (w <= 0) w = 480;
        if (h <= 0) h = 320;
        fd = agp_open(title, w, h);
        if (fd < 0) return -1;
        for (i = 0; i < RT_MAX_GUI; i++) if (!g_gui[i].used) { g = &g_gui[i]; break; }
        if (!g) { agp_close(fd); return -1; }
        g->used = 1;
        g->fd = fd;
        g->w = w;
        g->h = h;
        g->ev_a = g->ev_b = 0;
        return fd;
    }
    case NAT_GUI_CLOSE: {
        RtGui *g = gui_find((int)a[0]);
        if (g) { agp_close(g->fd); g->used = 0; }
        return 0;
    }
    case NAT_GUI_FILL:
        agp_fill((int)a[0], (int)a[1], (int)a[2], (int)a[3], (int)a[4], (uint32_t)a[5]);
        return 0;
    case NAT_GUI_TEXT:
        agp_text((int)a[0], (int)a[1], (int)a[2], (uint32_t)a[3], (const char *)(intptr_t)a[4]);
        return 0;
    case NAT_GUI_FLUSH:
        agp_flush((int)a[0]);
        return 0;
    case NAT_GUI_RECT:
        agp_rect((int)a[0], (int)a[1], (int)a[2], (int)a[3], (int)a[4], (uint32_t)a[5], 1);
        return 0;
    case NAT_GUI_POLL: {
        RtGui *g = gui_find((int)a[0]);
        agp_event ev;
        if (!g) return 0;
        if (!agp_poll(g->fd, &ev, 0)) return 0;
        g->ev_a = 0; g->ev_b = 0;
        switch (ev.type) {
        case AGP_EV_KEY:        g->ev_a = ev.v[0]; return 1;
        case AGP_EV_MOUSE_DOWN: g->ev_a = ev.v[0]; g->ev_b = ev.v[1];
            g_click_x = ev.v[0]; g_click_y = ev.v[1]; g_click_valid = 1; return 2;
        case AGP_EV_MOUSE_UP:   g->ev_a = ev.v[0]; g->ev_b = ev.v[1]; return 3;
        case AGP_EV_MOUSE_MOVE: g->ev_a = ev.v[0]; g->ev_b = ev.v[1]; return 4;
        case AGP_EV_CLOSE:      return 5;
        case AGP_EV_RESIZE:     g->w = ev.v[0]; g->h = ev.v[1]; return 6;
        default: return 0;
        }
    }
    case NAT_GUI_EVT_A: {
        RtGui *g = gui_find((int)a[0]);
        return g ? g->ev_a : 0;
    }
    case NAT_GUI_EVT_B: {
        RtGui *g = gui_find((int)a[0]);
        return g ? g->ev_b : 0;
    }
    case NAT_GUI_WIDTH: {
        RtGui *g = gui_find((int)a[0]);
        return g ? g->w : 0;
    }
    case NAT_GUI_HEIGHT: {
        RtGui *g = gui_find((int)a[0]);
        return g ? g->h : 0;
    }
    case NAT_GUI_BUTTON: {
        int fd = (int)a[0], x = (int)a[1], y = (int)a[2], w = (int)a[3], h = (int)a[4];
        const char *lbl = (const char *)(intptr_t)a[5];
        RtGui *g = gui_find(fd);
        if (!lbl) lbl = "";
        if (g) {
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (x + w > g->w) w = g->w - x;
            if (y + h > g->h) h = g->h - y;
        }
        if (w <= 0 || h <= 0) return 0;
        agp_fill(fd, x, y, w, h, 0x22305f);
        agp_rect(fd, x, y, w, h, 0x5b8cff, 1);
        agp_fill(fd, x + 1, y + 1, w - 2, 2, 0x7df9ff);
        {
            int tw = (int)strlen(lbl) * 8;
            int tx = x + (w - tw) / 2;
            int ty = y + (h - 16) / 2;
            if (tx < x + 4) tx = x + 4;
            if (ty < y + 2) ty = y + 2;
            agp_text(fd, tx, ty, 0xe8ecff, lbl);
        }
        return 1;
    }
    case NAT_GUI_CLICK_HIT: {
        int64_t x = a[0], y = a[1], w = a[2], h = a[3];
        if (!g_click_valid) return 0;
        if (g_click_x >= x && g_click_x < x + w && g_click_y >= y && g_click_y < y + h) {
            g_click_valid = 0;
            return 1;
        }
        return 0;
    }
    case NAT_GUI_INPUT: {
        int fd = (int)a[0], x = (int)a[1], y = (int)a[2], w = (int)a[3], h = (int)a[4];
        const char *txt = (const char *)(intptr_t)a[5];
        RtGui *g = gui_find(fd);
        if (!txt) txt = "";
        if (g) {
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (x + w > g->w) w = g->w - x;
            if (y + h > g->h) h = g->h - y;
        }
        if (w <= 0 || h <= 0) return 0;
        agp_fill(fd, x, y, w, h, 0x0b1026);
        agp_rect(fd, x, y, w, h, 0x5b8cff, 1);
        {
            int ty = y + (h - 16) / 2;
            if (ty < y + 2) ty = y + 2;
            char buf[256];
            snprintf(buf, sizeof(buf), "%s", txt);
            agp_text(fd, x + 8, ty, 0xe8ecff, buf);
        }
        return 1;
    }
    case NAT_GUI_LIST: {
        int fd = (int)a[0], x = (int)a[1], y = (int)a[2], w = (int)a[3], h = (int)a[4];
        int count = (int)a[5];
        RtGui *g = gui_find(fd);
        if (g) {
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (x + w > g->w) w = g->w - x;
            if (y + h > g->h) h = g->h - y;
        }
        if (w <= 0 || h <= 0) return 0;
        agp_fill(fd, x, y, w, h, 0x0e1430);
        agp_rect(fd, x, y, w, h, 0x24346e, 1);
        (void)count;
        return 1;
    }
    case NAT_GUI_LIST_ITEM: {
        int fd = (int)a[0], x = (int)a[1], y = (int)a[2], w = (int)a[3], h = (int)a[4];
        int sel = (int)a[5];
        const char *lbl = (const char *)(intptr_t)a[6];
        RtGui *g = gui_find(fd);
        if (!lbl) lbl = "";
        if (g) {
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (x + w > g->w) w = g->w - x;
            if (y + h > g->h) h = g->h - y;
        }
        if (w <= 0 || h <= 0) return 0;
        if (sel) {
            agp_fill(fd, x, y, w, h, 0x24346e);
            agp_fill(fd, x, y, 3, h, 0x7df9ff);
        } else {
            agp_fill(fd, x, y, w, h, 0x121a36);
        }
        {
            int ty = y + (h - 16) / 2;
            if (ty < y + 2) ty = y + 2;
            char buf[256];
            snprintf(buf, sizeof(buf), "%s", lbl);
            agp_text(fd, x + 10, ty, sel ? 0xffffff : 0xc9d2f5, buf);
        }
        return 1;
    }
    case NAT_GUI_INPUT_HIT: {
        int64_t x = a[0], y = a[1], w = a[2], h = a[3];
        if (!g_click_valid) return 0;
        if (g_click_x >= x && g_click_x < x + w && g_click_y >= y && g_click_y < y + h) {
            g_click_valid = 0;
            return 1;
        }
        return 0;
    }
    case NAT_PERM_REQ: {
        /* send AGP_PERM_REQ with the permission name on the first open window */
        const char *perm = (const char *)(intptr_t)a[0];
        int i;
        int32_t z[6] = { 0, 0, 0, 0, 0, 0 };
        if (!perm) perm = "";
        for (i = 0; i < RT_MAX_GUI; i++) {
            if (g_gui[i].used) {
                agp_send_raw(g_gui[i].fd, AGP_PERM_REQ, z, perm, (uint32_t)strlen(perm));
                return 1;
            }
        }
        return 0;
    }
    case NAT_OPEN_FILE: {
        const char *path = (const char *)(intptr_t)a[0];
        int i;
        int32_t z[6] = { 0, 0, 0, 0, 0, 0 };
        if (!path) path = "";
        for (i = 0; i < RT_MAX_GUI; i++) {
            if (g_gui[i].used) {
                agp_send_raw(g_gui[i].fd, AGP_OPEN_FILE, z, path, (uint32_t)strlen(path));
                return 1;
            }
        }
        return 0;
    }
    case NAT_EXEC_CMD: {
        /* Security (audit S3): exec_cmd allowed any .abc app to run arbitrary shell
         * commands with no permission prompt. The native is permanently disabled;
         * the interpreter returns an error instead of executing anything. */
        (void)a;
        fprintf(stderr, "aetrt: exec_cmd native is disabled (security)\n");
        return -1;
    }
    default:
        fprintf(stderr, "aetrt: unknown native %d\n", idx);
        return 0;
    }
}
