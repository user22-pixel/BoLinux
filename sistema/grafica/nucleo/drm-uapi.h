/* BoLinux - núcleo: interface do DRM/KMS do kernel Linux.
 *
 * Definições mínimas da ABI pública do DRM (kernel UAPI) usadas pelas
 * bibliotecas gráficas do BoLinux. São apenas os tipos de dados da
 * interface - toda a lógica (enumeração de recursos, seleção de modo,
 * buffers, troca de página e restauração) é implementada pelo projeto.
 *
 * O DRM é o subsistema do kernel que fala com a GPU: detecta a placa,
 * carrega o driver, inicializa o controlador gráfico (KMS) e configura a
 * resolução do monitor. O espaço de usuário conversa com ele por ioctls em
 * /dev/dri/card0.
 *
 * Documentação: wiki/interface-grafica.md
 */
#ifndef BOLINUX_NUCLEO_DRM_UAPI_H
#define BOLINUX_NUCLEO_DRM_UAPI_H

#include <stddef.h>
#include <stdint.h>
#include <sys/ioctl.h>

#define DRM_IOCTL_BASE 'd'

#define DRM_IO(nr)        _IO(DRM_IOCTL_BASE, nr)
#define DRM_IOR(nr, tipo) _IOR(DRM_IOCTL_BASE, nr, tipo)
#define DRM_IOW(nr, tipo) _IOW(DRM_IOCTL_BASE, nr, tipo)
#define DRM_IOWR(nr, tipo) _IOWR(DRM_IOCTL_BASE, nr, tipo)

/* --- Informações básicas ------------------------------------------------- */

struct drm_version {
    int version_major;
    int version_minor;
    int version_patchlevel;
    size_t name_len;
    char *name;
    size_t date_len;
    char *date;
    size_t desc_len;
    char *desc;
};

struct drm_get_cap {
    uint64_t capability;
    uint64_t value;
};

/* Capacidades consultadas (drmGetCap). */
#define DRM_CAP_DUMB_BUFFER 0x1
#define DRM_CAP_VBLANK_HIGH_CRTC 0x2
#define DRM_CAP_DUMB_PREFER_SHADOW 0x4
#define DRM_CAP_ATOMIC 0x8

#define DRM_IOCTL_VERSION    DRM_IOWR(0x00, struct drm_version)
#define DRM_IOCTL_GET_CAP    DRM_IOWR(0x0C, struct drm_get_cap)
#define DRM_IOCTL_SET_MASTER DRM_IO(0x1E)
#define DRM_IOCTL_DROP_MASTER DRM_IO(0x1F)

/* --- Modos de vídeo (KMS) ------------------------------------------------ */

#define DRM_MODE_CONNECTED        1
#define DRM_MODE_TYPE_PREFERRED   (1 << 3)

struct drm_mode_modeinfo {
    uint32_t clock;
    uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
    uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
    uint32_t vrefresh;
    uint32_t flags;
    uint32_t type;
    char name[32];
};

struct drm_mode_card_res {
    uint64_t fb_id_ptr;
    uint64_t crtc_id_ptr;
    uint64_t connector_id_ptr;
    uint64_t encoder_id_ptr;
    uint32_t count_fbs;
    uint32_t count_crtcs;
    uint32_t count_connectors;
    uint32_t count_encoders;
    uint32_t min_width, max_width;
    uint32_t min_height, max_height;
};

struct drm_mode_get_connector {
    uint64_t encoders_ptr;
    uint64_t modes_ptr;
    uint64_t props_ptr;
    uint64_t prop_values_ptr;
    uint32_t count_modes;
    uint32_t count_props;
    uint32_t count_encoders;
    uint32_t encoder_id;
    uint32_t connector_id;
    uint32_t connector_type;
    uint32_t connector_type_id;
    uint32_t connection;
    uint32_t mm_width, mm_height;
    uint32_t subpixel;
    uint32_t pad;
};

struct drm_mode_get_encoder {
    uint32_t encoder_id;
    uint32_t encoder_type;
    uint32_t crtc_id;
    uint32_t possible_crtcs;
    uint32_t possible_clones;
};

struct drm_mode_crtc {
    uint64_t set_connectors_ptr;
    uint32_t count_connectors;
    uint32_t crtc_id;
    uint32_t fb_id;
    uint32_t x, y;
    uint32_t gamma_size;
    uint32_t mode_valid;
    struct drm_mode_modeinfo mode;
};

struct drm_mode_create_dumb {
    uint32_t height;
    uint32_t width;
    uint32_t bpp;
    uint32_t flags;
    uint32_t handle;
    uint32_t pitch;
    uint64_t size;
};

struct drm_mode_map_dumb {
    uint32_t handle;
    uint32_t pad;
    uint64_t offset;
};

struct drm_mode_destroy_dumb {
    uint32_t handle;
    uint32_t pad;
};

/* Retângulo de dano para o DRM_IOCTL_MODE_DIRTYFB. */
struct drm_clip_rect {
    uint16_t x1, y1, x2, y2;
};

struct drm_mode_fb_cmd {
    uint32_t fb_id;
    uint32_t width, height;
    uint32_t pitch;
    uint32_t bpp;
    uint32_t depth;
    uint32_t handle;
};

struct drm_mode_fb_dirty_cmd {
    uint32_t fb_id;
    uint32_t flags;
    uint32_t color;
    uint32_t num_clips;
    uint64_t clips_ptr;
};

struct drm_mode_crtc_page_flip {
    uint32_t crtc_id;
    uint32_t fb_id;
    uint32_t flags;
    uint32_t reserved;
    uint64_t user_data;
};

#define DRM_MODE_PAGE_FLIP_EVENT 0x01

#define DRM_IOCTL_MODE_GETRESOURCES DRM_IOWR(0xA0, struct drm_mode_card_res)
#define DRM_IOCTL_MODE_GETCRTC      DRM_IOWR(0xA1, struct drm_mode_crtc)
#define DRM_IOCTL_MODE_SETCRTC      DRM_IOWR(0xA2, struct drm_mode_crtc)
#define DRM_IOCTL_MODE_GETENCODER   DRM_IOWR(0xA6, struct drm_mode_get_encoder)
#define DRM_IOCTL_MODE_GETCONNECTOR DRM_IOWR(0xA7, struct drm_mode_get_connector)
#define DRM_IOCTL_MODE_ADDFB        DRM_IOWR(0xAE, struct drm_mode_fb_cmd)
#define DRM_IOCTL_MODE_RMFB        DRM_IOWR(0xAF, uint32_t)
#define DRM_IOCTL_MODE_PAGE_FLIP    DRM_IOWR(0xB0, struct drm_mode_crtc_page_flip)
#define DRM_IOCTL_MODE_DIRTYFB      DRM_IOWR(0xB1, struct drm_mode_fb_dirty_cmd)
#define DRM_IOCTL_MODE_CREATE_DUMB  DRM_IOWR(0xB2, struct drm_mode_create_dumb)
#define DRM_IOCTL_MODE_MAP_DUMB     DRM_IOWR(0xB3, struct drm_mode_map_dumb)
#define DRM_IOCTL_MODE_DESTROY_DUMB DRM_IOWR(0xB4, struct drm_mode_destroy_dumb)

/* --- Eventos (fim da troca de página) ------------------------------------ */

struct drm_event {
    uint32_t type;
    uint32_t length;
};

#define DRM_EVENT_FLIP_COMPLETE 2

struct drm_event_vblank {
    struct drm_event base;
    uint64_t user_data;
    uint32_t tv_sec;
    uint32_t tv_usec;
    uint32_t sequence;
    uint32_t crtc_id;
};

#endif /* BOLINUX_NUCLEO_DRM_UAPI_H */
