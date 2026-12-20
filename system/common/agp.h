/* AGP — Aurora Graphics Protocol (shared by compositor and clients) */
#ifndef AETHER_AGP_H
#define AETHER_AGP_H

#define AGP_SOCK_DEFAULT "/run/aurora.sock"

/* client -> server */
#define AGP_WIN_CREATE 1
#define AGP_FILL       2
#define AGP_TEXT       3
#define AGP_FLUSH      4
#define AGP_RECT       5
#define AGP_CLOSE      6
#define AGP_PERM_REQ   7   /* client->server: payload = permission name (runtime permission request) */
#define AGP_OPEN_FILE  8   /* client->server: payload = file path ("open with...") */

/* server -> client */
#define AGP_EV_KEY        10
#define AGP_EV_MOUSE_DOWN 11
#define AGP_EV_MOUSE_UP   12
#define AGP_EV_MOUSE_MOVE 13
#define AGP_EV_CLOSE      14
#define AGP_EV_RESIZE     15

#define AGP_KEY_BACKSPACE 8
#define AGP_KEY_ENTER     13
#define AGP_KEY_TAB       9
#define AGP_KEY_ESC       27
#define AGP_KEY_UP        1001
#define AGP_KEY_DOWN      1002
#define AGP_KEY_LEFT      1003
#define AGP_KEY_RIGHT     1004

typedef struct __attribute__((packed)) {
    unsigned int type;
    int v[6];
    unsigned int len;
} agp_msg;

typedef struct {
    unsigned int type;
    int v[6];
} agp_event;

/* Client API (implemented in common/agp_client.c for native apps,
 * and runtime/agp_rt.c for AetherRT / AOT-compiled programs). */
int  agp_open(const char *title, int w, int h);
void agp_fill(int fd, int x, int y, int w, int h, unsigned int color);
void agp_text(int fd, int x, int y, unsigned int color, const char *s);
void agp_rect(int fd, int x, int y, int w, int h, unsigned int color, int thickness);
void agp_flush(int fd);
int  agp_poll(int fd, agp_event *ev, int timeout_ms);
int  agp_send_raw(int fd, unsigned int type, const int *v, const void *payload, unsigned int len);
void agp_close(int fd);

#endif
