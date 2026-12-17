#ifndef INSTA360_AIR_INTERNAL_H
#define INSTA360_AIR_INTERNAL_H

#include <pthread.h>
#include <stdatomic.h>
#include <libusb-1.0/libusb.h>
#include "insta360_air.h"

struct insta360_air_ctx {
    libusb_context *usb_ctx;
};

struct insta360_air_dev {
    insta360_air_ctx_t        *ctx;
    insta360_air_device_info_t info;
    insta360_air_transport_t   transport;
    bool                       owns_transport;

    /* Active streaming state */
    insta360_air_demuxer_t    *demuxer;
    insta360_air_stream_config_t stream_cfg;
    pthread_t                  stream_thread;
    atomic_bool                streaming;
    bool                       thread_joined;
    insta360_air_stream_stats_t last_stats;
};

/* Endianness conversion helpers for UVC wire buffers */
static inline uint16_t uvc_get_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t uvc_get_le32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline void uvc_set_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static inline void uvc_set_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

#endif /* INSTA360_AIR_INTERNAL_H */
