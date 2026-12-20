/* Minimal DRM/KMS userspace definitions (no libdrm dependency).
 * Only the ioctls needed for dumb-buffer modesetting: GETRESOURCES,
 * GETCONNECTOR, GETENCODER, CREATE_DUMB, MAP_DUMB, ADDFB, SETCRTC, DIRTYFB. */
#ifndef AETHER_DRM_MIN_H
#define AETHER_DRM_MIN_H
#include <stdint.h>
#include <sys/ioctl.h>

#define AETHER_DRM_IOCTL_BASE 'd'
#define AETHER_DRM_IOWR(nr, type) _IOWR(AETHER_DRM_IOCTL_BASE, nr, type)

struct aether_drm_mode_card_res {
    uint64_t fb_id_ptr, crtc_id_ptr, connector_id_ptr, encoder_id_ptr;
    uint32_t count_fbs, count_crtcs, count_connectors, count_encoders;
    uint32_t min_width, max_width, min_height, max_height;
};
struct aether_drm_mode_modeinfo {
    uint32_t clock;
    uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
    uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
    uint32_t vrefresh, flags, type;
    char name[32];
};
struct aether_drm_mode_get_connector {
    uint64_t encoders_ptr, modes_ptr, props_ptr, prop_values_ptr;
    uint32_t count_modes, count_props, count_encoders;
    uint32_t encoder_id, connector_id, connector_type, connector_type_id;
    uint32_t connection, mm_width, mm_height, subpixel, pad;
};
struct aether_drm_mode_get_encoder {
    uint32_t encoder_id, encoder_type, crtc_id, possible_crtcs, possible_clones;
};
struct aether_drm_mode_crtc {
    uint64_t set_connectors_ptr;
    uint32_t count_connectors, crtc_id, fb_id, x, y, gamma_size, mode_valid;
    struct aether_drm_mode_modeinfo mode;
};
struct aether_drm_mode_fb_cmd {
    uint32_t fb_id, width, height, pitch, bpp, depth, handle;
};
struct aether_drm_mode_create_dumb {
    uint32_t height, width, bpp, flags, handle, pitch;
    uint64_t size;
};
struct aether_drm_mode_map_dumb {
    uint32_t handle, pad;
    uint64_t offset;
};
struct aether_drm_mode_destroy_dumb { uint32_t handle; };
struct aether_drm_mode_fb_dirty_cmd {
    uint32_t fb_id, flags, color, num_clips;
    uint64_t clips_ptr;
};

#define AETHER_DRM_IOCTL_MODE_GETRESOURCES  AETHER_DRM_IOWR(0xA0, struct aether_drm_mode_card_res)
#define AETHER_DRM_IOCTL_MODE_GETCRTC       AETHER_DRM_IOWR(0xA1, struct aether_drm_mode_crtc)
#define AETHER_DRM_IOCTL_MODE_SETCRTC       AETHER_DRM_IOWR(0xA2, struct aether_drm_mode_crtc)
#define AETHER_DRM_IOCTL_MODE_GETENCODER    AETHER_DRM_IOWR(0xA6, struct aether_drm_mode_get_encoder)
#define AETHER_DRM_IOCTL_MODE_GETCONNECTOR  AETHER_DRM_IOWR(0xA7, struct aether_drm_mode_get_connector)
#define AETHER_DRM_IOCTL_MODE_ADDFB         AETHER_DRM_IOWR(0xAE, struct aether_drm_mode_fb_cmd)
#define AETHER_DRM_IOCTL_MODE_DIRTYFB       AETHER_DRM_IOWR(0xB1, struct aether_drm_mode_fb_dirty_cmd)
#define AETHER_DRM_IOCTL_MODE_CREATE_DUMB   AETHER_DRM_IOWR(0xB2, struct aether_drm_mode_create_dumb)
#define AETHER_DRM_IOCTL_MODE_MAP_DUMB      AETHER_DRM_IOWR(0xB3, struct aether_drm_mode_map_dumb)
#define AETHER_DRM_IOCTL_MODE_DESTROY_DUMB  AETHER_DRM_IOWR(0xB4, struct aether_drm_mode_destroy_dumb)

#define AETHER_DRM_MODE_CONNECTED 1
#define AETHER_DRM_MODE_TYPE_PREFERRED (1 << 3)
#endif
