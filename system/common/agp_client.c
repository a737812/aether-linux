/* AGP client library — used by aetrt (bytecode apps) and native GUI apps */
#include "agp.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <poll.h>

static const char *agp_sock_path(void) {
    const char *p = getenv("AURORA_SOCK");
    return (p && *p) ? p : AGP_SOCK_DEFAULT;
}

static int write_all(int fd, const void *buf, size_t n) {
    const char *p = (const char *)buf;
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += w; n -= (size_t)w;
    }
    return 0;
}

int agp_send_raw(int fd, uint32_t type, const int32_t *v, const void *payload, uint32_t len) {
    agp_msg m;
    memset(&m, 0, sizeof(m));
    m.type = type;
    if (v) memcpy(m.v, v, sizeof(m.v));
    m.len = len;
    if (write_all(fd, &m, sizeof(m)) < 0) return -1;
    if (len && payload && write_all(fd, payload, len) < 0) return -1;
    return 0;
}

int agp_open(const char *title, int w, int h) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    strncpy(a.sun_path, agp_sock_path(), sizeof(a.sun_path) - 1);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
        close(fd);
        return -1;
    }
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
    agp_send_raw(fd, AGP_FILL, v, NULL, 0);
}

void agp_text(int fd, int x, int y, uint32_t color, const char *s) {
    if (!s) return;
    int32_t v[6] = { x, y, (int32_t)color, 1, 0, 0 };
    agp_send_raw(fd, AGP_TEXT, v, s, (uint32_t)strlen(s));
}

void agp_rect(int fd, int x, int y, int w, int h, uint32_t color, int thickness) {
    int32_t v[6] = { x, y, w, h, (int32_t)color, thickness > 0 ? thickness : 1 };
    agp_send_raw(fd, AGP_RECT, v, NULL, 0);
}

void agp_flush(int fd) {
    agp_send_raw(fd, AGP_FLUSH, NULL, NULL, 0);
}

void agp_close(int fd) {
    if (fd >= 0) {
        agp_send_raw(fd, AGP_CLOSE, NULL, NULL, 0);
        close(fd);
    }
}

/* Read one full event. Returns 1 if event read, 0 on timeout/EOF. */
int agp_poll(int fd, agp_event *ev, int timeout_ms) {
    if (fd < 0) return 0;
    struct pollfd p;
    p.fd = fd; p.events = POLLIN; p.revents = 0;
    int r = poll(&p, 1, timeout_ms < 0 ? 0 : timeout_ms);
    if (r <= 0) return 0;
    if (p.revents & (POLLHUP | POLLERR)) return 0;
    agp_msg m;
    size_t got = 0;
    while (got < sizeof(m)) {
        ssize_t n = read(fd, (char *)&m + got, sizeof(m) - got);
        if (n < 0) {
            if (errno == EINTR) continue;
            return 0;
        }
        if (n == 0) return 0;
        got += (size_t)n;
    }
    /* no client->server payload expected from server besides msg header */
    memset(ev, 0, sizeof(*ev));
    ev->type = m.type;
    memcpy(ev->v, m.v, sizeof(ev->v));
    return 1;
}
