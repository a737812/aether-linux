p='/sandbox/workspace/aether/system/aurora/aurora-desktop.c'
s=open(p).read()

a='#include "../common/font8x16.h"\n'
assert a in s
s=s.replace(a, a+'#include "../common/drm_min.h"\n', 1)

a='static void setup_display(void) {\n'
assert a in s
drm = r'''/* ---------------- DRM/KMS backend (dumb buffer, no libdrm) ---------------- */
static int drm_fd = -1;
static unsigned int drm_fb_id = 0, drm_crtc_id = 0, drm_conn_id = 0;
static unsigned char *drm_map = NULL;

static int try_drm_display(void) {
    static const char *paths[] = { "/dev/dri/card0", "/dev/dri/card1", NULL };
    for (int pi = 0; paths[pi]; pi++) {
        int fd = open(paths[pi], O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        struct aether_drm_mode_card_res res;
        memset(&res, 0, sizeof(res));
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) { close(fd); continue; }
        if (res.count_connectors == 0 || res.count_crtcs == 0 || res.count_connectors > 32 || res.count_crtcs > 32) { close(fd); continue; }
        uint32_t conns[32], crtcs[32], encs[32], fbs[32];
        memset(&res, 0, sizeof(res));
        res.connector_id_ptr = (uint64_t)(uintptr_t)conns;
        res.crtc_id_ptr = (uint64_t)(uintptr_t)crtcs;
        res.encoder_id_ptr = (uint64_t)(uintptr_t)encs;
        res.fb_id_ptr = (uint64_t)(uintptr_t)fbs;
        res.count_connectors = 32; res.count_crtcs = 32; res.count_encoders = 32; res.count_fbs = 32;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) { close(fd); continue; }
        int found = 0;
        struct aether_drm_mode_modeinfo chosen;
        memset(&chosen, 0, sizeof(chosen));
        uint32_t chosen_conn = 0, chosen_enc = 0;
        for (uint32_t ci = 0; ci < res.count_connectors && ci < 32 && !found; ci++) {
            struct aether_drm_mode_get_connector c;
            memset(&c, 0, sizeof(c));
            c.connector_id = conns[ci];
            if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0) continue;
            if (c.connection != AETHER_DRM_MODE_CONNECTED || c.count_modes == 0 || c.count_modes > 128) continue;
            struct aether_drm_mode_modeinfo modes[128];
            struct aether_drm_mode_get_connector c2;
            memset(&c2, 0, sizeof(c2));
            c2.connector_id = conns[ci];
            c2.modes_ptr = (uint64_t)(uintptr_t)modes;
            c2.count_modes = c.count_modes > 128 ? 128 : c.count_modes;
            if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETCONNECTOR, &c2) < 0) continue;
            int pick = 0;
            for (uint32_t mi = 0; mi < c2.count_modes && mi < 128; mi++) {
                if (modes[mi].flags & AETHER_DRM_MODE_TYPE_PREFERRED) { pick = (int)mi; break; }
                if (modes[mi].hdisplay == 1024 && modes[mi].vdisplay == 768) pick = (int)mi;
            }
            chosen = modes[pick];
            chosen_conn = conns[ci];
            chosen_enc = c2.encoder_id;
            found = 1;
        }
        if (!found) { close(fd); continue; }
        uint32_t crtc = 0;
        if (chosen_enc) {
            struct aether_drm_mode_get_encoder e;
            memset(&e, 0, sizeof(e));
            e.encoder_id = chosen_enc;
            if (ioctl(fd, AETHER_DRM_IOCTL_MODE_GETENCODER, &e) == 0 && e.crtc_id) crtc = e.crtc_id;
        }
        if (!crtc && res.count_crtcs > 0) crtc = crtcs[0];
        struct aether_drm_mode_create_dumb cd;
        memset(&cd, 0, sizeof(cd));
        cd.width = chosen.hdisplay; cd.height = chosen.vdisplay; cd.bpp = 32;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_CREATE_DUMB, &cd) < 0) { close(fd); continue; }
        struct aether_drm_mode_map_dumb md;
        memset(&md, 0, sizeof(md));
        md.handle = cd.handle;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_MAP_DUMB, &md) < 0) { close(fd); continue; }
        void *map = mmap(NULL, cd.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)md.offset);
        if (map == MAP_FAILED) { close(fd); continue; }
        struct aether_drm_mode_fb_cmd fb;
        memset(&fb, 0, sizeof(fb));
        fb.width = cd.width; fb.height = cd.height; fb.pitch = cd.pitch; fb.bpp = 32; fb.depth = 24; fb.handle = cd.handle;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_ADDFB, &fb) < 0) { munmap(map, cd.size); close(fd); continue; }
        struct aether_drm_mode_crtc crtc_req;
        memset(&crtc_req, 0, sizeof(crtc_req));
        crtc_req.crtc_id = crtc;
        crtc_req.fb_id = fb.fb_id;
        crtc_req.x = 0; crtc_req.y = 0;
        crtc_req.set_connectors_ptr = (uint64_t)(uintptr_t)&chosen_conn;
        crtc_req.count_connectors = 1;
        crtc_req.mode_valid = 1;
        crtc_req.mode = chosen;
        if (ioctl(fd, AETHER_DRM_IOCTL_MODE_SETCRTC, &crtc_req) < 0) { munmap(map, cd.size); close(fd); continue; }
        drm_fd = fd;
        drm_fb_id = fb.fb_id;
        drm_crtc_id = crtc;
        drm_conn_id = chosen_conn;
        drm_map = (unsigned char *)map;
        SW = (int)cd.width; SH = (int)cd.height;
        fb_bpp = 32; fb_line = (int)cd.pitch; fb_size = (int)cd.size;
        fbmem = drm_map;
        return 1;
    }
    return 0;
}

'''
s=s.replace(a, drm+a, 1)

a='''    fbfd = open("/dev/fb0", O_RDWR);'''
assert a in s
s=s.replace(a, '''    if (!getenv("AURORA_FBDEV") && try_drm_display()) {
        screen = (unsigned int *)malloc((size_t)SW * SH * 4);
        fprintf(stderr, "aurora-desktop: drm/kms %dx%d 32bpp pitch=%d (card fd %d)\\n", SW, SH, fb_line, drm_fd);
        return;
    }
    fbfd = open("/dev/fb0", O_RDWR);''', 1)

a = '''                d[(long)y * stride + x] = (unsigned short)((r << 11) | (g << 5) | b);
            }
    }
}

static void write_ppm(const char *path) {'''
assert a in s
s=s.replace(a, '''                d[(long)y * stride + x] = (unsigned short)((r << 11) | (g << 5) | b);
            }
    }
    if (drm_fd >= 0) {
        struct aether_drm_mode_fb_dirty_cmd df;
        memset(&df, 0, sizeof(df));
        df.fb_id = drm_fb_id;
        ioctl(drm_fd, AETHER_DRM_IOCTL_MODE_DIRTYFB, &df);
    }
}

static void write_ppm(const char *path) {''', 1)
open(p,'w').write(s)
print('drm patched')
