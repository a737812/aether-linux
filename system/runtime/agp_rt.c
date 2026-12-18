/* AGP client (freestanding version for AetherRT / AOT-compiled programs).
 * Protocol identical to system/common/agp_client.c. */
#include "aetrt_libc.h"
#include "../common/agp.h"

static int rt_write_all(int fd, const void *buf, rt_size_t n) {
    const char *p = (const char *)buf;
    while (n > 0) {
        rt_ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (rt_errno == RT_EINTR) continue;
            return -1;
        }
        p += w; n -= (rt_size_t)w;
    }
    return 0;
}

int agp_send_raw(int fd, uint32_t type, const int32_t *v, const void *payload, uint32_t len) {
    agp_msg m;
    memset(&m, 0, sizeof(m));
    m.type = type;
    if (v) memcpy(m.v, v, sizeof(m.v));
    m.len = len;
    if (rt_write_all(fd, &m, sizeof(m)) < 0) return -1;
    if (len && payload && rt_write_all(fd, payload, len) < 0) return -1;
    return 0;
}

int agp_open(const char *title, int w, int h) {
    int fd = socket(RT_AF_UNIX, RT_SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct rt_sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = RT_AF_UNIX;
    const char *sock = getenv("AURORA_SOCK");
    if (!sock || !*sock) sock = AGP_SOCK_DEFAULT;
    {
        rt_size_t i = 0;
        while (sock[i] && i < sizeof(a.sun_path) - 1) { a.sun_path[i] = sock[i]; i++; }
        a.sun_path[i] = 0;
    }
    if (connect(fd, (const void *)&a, sizeof(a)) < 0) { close(fd); return -1; }
    if (!title) title = "Window";
    int32_t v[6] = { w, h, 0, 0, 0, 0 };
    if (agp_send_raw(fd, AGP_WIN_CREATE, v, title, (uint32_t)strlen(title) + 1) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

void agp_fill(int fd, int x, int y, int w, int h, uint32_t color) {
    int32_t v[6] = { x, y, w, h, (int32_t)color, 0 };
    agp_send_raw(fd, AGP_FILL, v, (const void *)0, 0);
}
void agp_text(int fd, int x, int y, uint32_t color, const char *s) {
    if (!s) return;
    int32_t v[6] = { x, y, (int32_t)color, 1, 0, 0 };
    agp_send_raw(fd, AGP_TEXT, v, s, (uint32_t)strlen(s));
}
void agp_rect(int fd, int x, int y, int w, int h, uint32_t color, int thickness) {
    int32_t v[6] = { x, y, w, h, (int32_t)color, thickness > 0 ? thickness : 1 };
    agp_send_raw(fd, AGP_RECT, v, (const void *)0, 0);
}
void agp_flush(int fd) { agp_send_raw(fd, AGP_FLUSH, (const int32_t *)0, (const void *)0, 0); }
void agp_close(int fd) {
    if (fd >= 0) {
        agp_send_raw(fd, AGP_CLOSE, (const int32_t *)0, (const void *)0, 0);
        close(fd);
    }
}
int agp_poll(int fd, agp_event *ev, int timeout_ms) {
    if (fd < 0) return 0;
    struct rt_pollfd p;
    p.fd = fd; p.events = RT_POLLIN; p.revents = 0;
    int r = poll(&p, 1, timeout_ms < 0 ? 0 : timeout_ms);
    if (r <= 0) return 0;
    if (p.revents & (RT_POLLHUP | RT_POLLERR)) return 0;
    agp_msg m;
    rt_size_t got = 0;
    while (got < sizeof(m)) {
        rt_ssize_t n = read(fd, (char *)&m + got, sizeof(m) - got);
        if (n < 0) { if (rt_errno == RT_EINTR) continue; return 0; }
        if (n == 0) return 0;
        got += (rt_size_t)n;
    }
    memset(ev, 0, sizeof(*ev));
    ev->type = m.type;
    memcpy(ev->v, m.v, sizeof(ev->v));
    return 1;
}
