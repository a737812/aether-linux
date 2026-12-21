p='/sandbox/workspace/aether/system/aurora/aurora-desktop.c'
s=open(p).read()

# includes for sockets
a='#include "../common/drm_min.h"\n'
assert a in s
s=s.replace(a, a+'#include <sys/socket.h>\n#include <netinet/in.h>\n#include <arpa/inet.h>\n', 1)

# VNC globals + forward decls after drm globals
a='static int try_drm_display(void);\n'
assert a in s
vnc = r'''/* ---------------- VNC/RFB 3.8 server (proot / phone-container display) ----------------
 * Enabled with AURORA_VNC=1 (port AURORA_VNC_PORT or 5900). No framebuffer device is
 * needed: screen memory is served directly as raw 32bpp pixels to any VNC client
 * (AVNC, RealVNC, noVNC). Input (pointer + keysym) is fed into the desktop input path. */
static int vnc_listen = -1, vnc_client = -1, vnc_state = 0;
static unsigned char vnc_in[4096];
static int vnc_inlen = 0;
static void vnc_start(void) {
    int port = 5900;
    const char *pe = getenv("AURORA_VNC_PORT");
    if (pe && *pe) port = atoi(pe);
    vnc_listen = socket(AF_INET, SOCK_STREAM, 0);
    if (vnc_listen < 0) return;
    int one = 1;
    setsockopt(vnc_listen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((unsigned short)port);
    if (bind(vnc_listen, (struct sockaddr *)&a, sizeof(a)) < 0 || listen(vnc_listen, 2) < 0) {
        close(vnc_listen);
        vnc_listen = -1;
        return;
    }
    fprintf(stderr, "aurora-desktop: VNC server on 127.0.0.1:%d (%dx%d)\n", port, SW, SH);
}
static void vnc_send(const void *buf, size_t n) {
    if (vnc_client < 0) return;
    const unsigned char *p = (const unsigned char *)buf;
    while (n > 0) {
        ssize_t w = send(vnc_client, p, n, MSG_NOSIGNAL);
        if (w <= 0) { close(vnc_client); vnc_client = -1; vnc_state = 0; return; }
        p += w; n -= (size_t)w;
    }
}
static void vnc_send_u16(unsigned v) { unsigned char b[2] = { (unsigned char)(v >> 8), (unsigned char)v }; vnc_send(b, 2); }
static void vnc_send_u32(unsigned v) { unsigned char b[4] = { (unsigned char)(v >> 24), (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v }; vnc_send(b, 4); }
static void vnc_send_frame(void) {
    render();
    unsigned char hdr[16];
    hdr[0] = 0; hdr[1] = 0; hdr[2] = 0; hdr[3] = 1;          /* FramebufferUpdate, 1 rect */
    hdr[4] = 0; hdr[5] = 0; hdr[6] = 0; hdr[7] = 0;          /* x, y */
    hdr[8] = (unsigned char)(SW >> 8); hdr[9] = (unsigned char)SW;
    hdr[10] = (unsigned char)(SH >> 8); hdr[11] = (unsigned char)SH;
    hdr[12] = 0; hdr[13] = 0; hdr[14] = 0; hdr[15] = 0;      /* Raw encoding */
    vnc_send(hdr, 16);
    vnc_send(screen, (size_t)SW * SH * 4);
}
static int vnc_keysym_to_key(unsigned ks) {
    if (ks >= 0x20 && ks < 0x7f) return (int)ks;
    switch (ks) {
    case 0xff08: return AGP_KEY_BACKSPACE;
    case 0xff09: return AGP_KEY_TAB;
    case 0xff0d: return AGP_KEY_ENTER;
    case 0xff1b: return AGP_KEY_ESC;
    case 0xff51: return AGP_KEY_LEFT;
    case 0xff52: return AGP_KEY_UP;
    case 0xff53: return AGP_KEY_RIGHT;
    case 0xff54: return AGP_KEY_DOWN;
    default: return 0;
    }
}
static void vnc_consume(int n) {
    if (n <= 0 || n > vnc_inlen) return;
    memmove(vnc_in, vnc_in + n, (size_t)(vnc_inlen - n));
    vnc_inlen -= n;
}
static void vnc_process(void) {
    if (vnc_client < 0) return;
    for (;;) {
        if (vnc_state == 0) { /* waiting client version (12 bytes) */
            if (vnc_inlen < 12) return;
            vnc_consume(12);
            unsigned char sec[2] = { 1, 1 }; /* 1 type: None */
            vnc_send(sec, 2);
            vnc_state = 1;
        } else if (vnc_state == 1) { /* waiting chosen security type (1) */
            if (vnc_inlen < 1) return;
            vnc_consume(1);
            unsigned char ok[4] = { 0, 0, 0, 0 };
            vnc_send(ok, 4);
            vnc_state = 2;
        } else if (vnc_state == 2) { /* ClientInit (1) then send ServerInit */
            if (vnc_inlen < 1) return;
            vnc_consume(1);
            vnc_send_u16((unsigned)SW);
            vnc_send_u16((unsigned)SH);
            unsigned char pf[16] = { 32, 24, 0, 1, 0, 255, 0, 255, 0, 255, 16, 8, 0, 0, 0, 0 };
            vnc_send(pf, 16);
            const char *nm = "Aether Linux Desktop";
            vnc_send_u32((unsigned)strlen(nm));
            vnc_send(nm, strlen(nm));
            vnc_state = 3;
        } else if (vnc_state == 3) { /* normal messages */
            if (vnc_inlen < 1) return;
            unsigned char type = vnc_in[0];
            if (type == 0) { /* SetPixelFormat: 20 bytes */
                if (vnc_inlen < 20) return;
                vnc_consume(20);
            } else if (type == 2) { /* SetEncodings: 4 + 4*n */
                if (vnc_inlen < 4) return;
                int n = (vnc_in[2] << 8) | vnc_in[3];
                if (vnc_inlen < 4 + n * 4) return;
                vnc_consume(4 + n * 4);
            } else if (type == 3) { /* FramebufferUpdateRequest: 10 bytes */
                if (vnc_inlen < 10) return;
                int inc = vnc_in[1];
                vnc_consume(10);
                (void)inc;
                vnc_send_frame();
            } else if (type == 4) { /* KeyEvent: 8 bytes */
                if (vnc_inlen < 8) return;
                int down = vnc_in[1];
                unsigned ks = ((unsigned)vnc_in[4] << 24) | ((unsigned)vnc_in[5] << 16) | ((unsigned)vnc_in[6] << 8) | vnc_in[7];
                vnc_consume(8);
                if (down) { int k = vnc_keysym_to_key(ks); if (k) key_press(k); }
            } else if (type == 5) { /* PointerEvent: 6 bytes */
                if (vnc_inlen < 6) return;
                unsigned mask = vnc_in[1];
                int x = (vnc_in[2] << 8) | vnc_in[3];
                int y = (vnc_in[4] << 8) | vnc_in[5];
                vnc_consume(6);
                static unsigned prev_mask = 0;
                if (x >= SW) x = SW - 1;
                if (y >= SH) y = SH - 1;
                if (x != mx || y != my) { mx = x; my = y; mouse_event(0, 0); }
                if ((mask & 1) && !(prev_mask & 1)) mouse_event(1, 1);
                else if (!(mask & 1) && (prev_mask & 1)) mouse_event(2, 1);
                prev_mask = mask;
            } else { /* unknown: drop connection */
                close(vnc_client); vnc_client = -1; vnc_state = 0; return;
            }
        }
    }
}
static void vnc_accept(void) {
    int c = accept(vnc_listen, NULL, NULL);
    if (c < 0) return;
    if (vnc_client >= 0) close(vnc_client);
    vnc_client = c;
    vnc_state = 0;
    vnc_inlen = 0;
    static const char ver[] = "RFB 003.008\n";
    vnc_send(ver, 12);
}
static void vnc_readable(void) {
    if (vnc_client < 0) return;
    if (vnc_inlen >= (int)sizeof(vnc_in)) vnc_inlen = 0;
    ssize_t r = recv(vnc_client, vnc_in + vnc_inlen, sizeof(vnc_in) - (size_t)vnc_inlen, 0);
    if (r <= 0) { close(vnc_client); vnc_client = -1; vnc_state = 0; return; }
    vnc_inlen += (int)r;
    vnc_process();
}

'''
s=s.replace(a, a+vnc, 1)

# setup_display: VNC / headless mode before DRM/fbdev
old='''    if (!getenv("AURORA_FBDEV") && try_drm_display()) {'''
new='''    {
        const char *ve = getenv("AURORA_VNC");
        if (ve && *ve && strcmp(ve, "0") != 0) {
            const char *w = getenv("AURORA_W"), *h = getenv("AURORA_H");
            if (w) SW = atoi(w);
            if (h) SH = atoi(h);
            screen = (unsigned int *)malloc((size_t)SW * SH * 4);
            memset(screen, 0, (size_t)SW * SH * 4);
            vnc_start();
            fprintf(stderr, "aurora-desktop: vnc/headless %dx%d\\n", SW, SH);
            return;
        }
    }
    if (!getenv("AURORA_FBDEV") && try_drm_display()) {'''
assert old in s; s=s.replace(old,new,1)

# poll loop: add vnc fds after listen_fd registration
old='''        pfds[nf].fd = listen_fd; pfds[nf].events = POLLIN; pfds[nf].revents = 0; idx_map[nf] = -1; idx_map2[nf] = 0; nf++;'''
new='''        pfds[nf].fd = listen_fd; pfds[nf].events = POLLIN; pfds[nf].revents = 0; idx_map[nf] = -1; idx_map2[nf] = 0; nf++;
        if (vnc_listen >= 0) { pfds[nf].fd = vnc_listen; pfds[nf].events = POLLIN; pfds[nf].revents = 0; idx_map[nf] = -3; idx_map2[nf] = 0; nf++; }
        if (vnc_client >= 0) { pfds[nf].fd = vnc_client; pfds[nf].events = POLLIN; pfds[nf].revents = 0; idx_map[nf] = -4; idx_map2[nf] = 0; nf++; }'''
assert old in s; s=s.replace(old,new,1)
old='''                if (idx_map[i] == -1) {
                    int cfd = accept(listen_fd, NULL, NULL);'''
new='''                if (idx_map[i] == -3) { vnc_accept(); dirty = 1; continue; }
                if (idx_map[i] == -4) { vnc_readable(); dirty = 1; continue; }
                if (idx_map[i] == -1) {
                    int cfd = accept(listen_fd, NULL, NULL);'''
assert old in s; s=s.replace(old,new,1)

# allow demo in VNC/proot mode: if AURORA_DEMO_APP given & no fake, existing demo loop still runs after ready? demo_mode set from AURORA_DEMO works.
open(p,'w').write(s)
print('vnc patch ok')
