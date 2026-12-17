#include <stdlib.h>
#include <string.h>
#include "internal.h"

#define STREAM_BULK_XFER_SIZE    32768
#define STREAM_BULK_TIMEOUT_MS   250U

struct insta360_air_demuxer {
    insta360_air_stream_config_t cfg;
    insta360_air_frame_cb_t      callback;
    void                        *user_data;

    uint8_t                     *frame_buf;
    size_t                       frame_cap;
    size_t                       frame_len;

    int                          current_fid;
    uint32_t                     sequence;
    uint32_t                     pts;
    uint32_t                     scr_stc;
    uint16_t                     scr_sof;
    bool                         has_pts;
    bool                         has_scr;
    bool                         is_still_image;
    bool                         corrupted;

    insta360_air_stream_stats_t  stats;
};

static bool detect_h264_keyframe(const uint8_t *data, size_t len) {
    /* Scan Annex-B start codes (00 00 01 or 00 00 00 01) for SPS (7) or IDR (5) */
    for (size_t i = 0; i + 4 < len; ++i) {
        if (data[i] == 0x00 && data[i + 1] == 0x00) {
            uint8_t nal_hdr = 0;
            if (data[i + 2] == 0x01) {
                nal_hdr = data[i + 3];
            } else if (data[i + 2] == 0x00 && data[i + 3] == 0x01 && i + 4 < len) {
                nal_hdr = data[i + 4];
            } else {
                continue;
            }
            uint8_t nal_type = nal_hdr & 0x1F;
            if (nal_type == 5 || nal_type == 7) {
                return true;
            }
        }
    }
    return false;
}

static bool validate_mjpeg_markers(const uint8_t *data, size_t len) {
    /* Verify JPEG SOI (FF D8) at start */
    if (len < 4) return false;
    if (data[0] != 0xFF || data[1] != 0xD8) return false;
    return true;
}

static void emit_current_frame(insta360_air_demuxer_t *d) {
    if (!d || d->frame_len == 0) return;

    bool is_keyframe = true;
    bool corrupted = d->corrupted;

    if (d->cfg.codec == INSTA360_AIR_CODEC_MJPEG) {
        if (!validate_mjpeg_markers(d->frame_buf, d->frame_len)) {
            corrupted = true;
        }
    } else if (d->cfg.codec == INSTA360_AIR_CODEC_H264) {
        is_keyframe = detect_h264_keyframe(d->frame_buf, d->frame_len);
    }

    insta360_air_frame_t frame = {
        .data           = d->frame_buf,
        .size           = d->frame_len,
        .width          = d->cfg.width,
        .height         = d->cfg.height,
        .codec          = d->cfg.codec,
        .sequence       = d->sequence++,
        .pts            = d->pts,
        .scr_stc        = d->scr_stc,
        .scr_sof        = d->scr_sof,
        .has_pts        = d->has_pts,
        .has_scr        = d->has_scr,
        .is_still_image = d->is_still_image,
        .is_keyframe    = is_keyframe,
        .corrupted      = corrupted
    };

    d->stats.frames_completed++;
    if (corrupted) {
        d->stats.frames_corrupted++;
    }
    if (d->is_still_image) {
        d->stats.still_images_completed++;
    }

    if (d->callback) {
        d->callback(&frame, d->user_data);
    }

    /* Reset per-frame accumulators */
    d->frame_len      = 0;
    d->has_pts        = false;
    d->has_scr        = false;
    d->is_still_image = false;
    d->corrupted      = false;
}

insta360_air_error_t insta360_air_demuxer_create(const insta360_air_stream_config_t *cfg,
                                                 insta360_air_frame_cb_t callback,
                                                 void *user_data,
                                                 insta360_air_demuxer_t **out_demuxer) {
    if (!cfg || !out_demuxer) return INSTA360_AIR_ERR_INVALID_ARG;

    insta360_air_demuxer_t *d = (insta360_air_demuxer_t *)calloc(1, sizeof(*d));
    if (!d) return INSTA360_AIR_ERR_NO_MEM;

    d->cfg = *cfg;
    d->callback = callback;
    d->user_data = user_data;
    d->current_fid = -1;

    d->frame_cap = cfg->max_frame_size ? cfg->max_frame_size : INSTA360_AIR_MAX_FRAME_BUFFER_SIZE;
    if (d->frame_cap < 65536) {
        d->frame_cap = 65536;
    }

    d->frame_buf = (uint8_t *)malloc(d->frame_cap);
    if (!d->frame_buf) {
        free(d);
        return INSTA360_AIR_ERR_NO_MEM;
    }

    *out_demuxer = d;
    return INSTA360_AIR_OK;
}

void insta360_air_demuxer_reset(insta360_air_demuxer_t *demuxer) {
    if (!demuxer) return;
    demuxer->frame_len      = 0;
    demuxer->current_fid    = -1;
    demuxer->sequence       = 0;
    demuxer->has_pts        = false;
    demuxer->has_scr        = false;
    demuxer->is_still_image = false;
    demuxer->corrupted      = false;
    memset(&demuxer->stats, 0, sizeof(demuxer->stats));
}

static bool is_valid_uvc_payload_header(const uint8_t *p, size_t avail) {
    if (avail < 2) return false;
    uint8_t hlen = p[0];
    uint8_t bfh  = p[1];

    /* UVC 1.0/1.1 header length is at least 2 and at most 12 bytes */
    if (hlen < 2 || hlen > 12 || hlen > avail) return false;

    /* Reserved bit 4 must be 0 in standard UVC 1.0 payload header */
    if ((bfh & UVC_STREAM_RES) != 0) return false;

    size_t expected_min = 2;
    if (bfh & UVC_STREAM_PTS) expected_min += 4;
    if (bfh & UVC_STREAM_SCR) expected_min += 6;

    if (hlen < expected_min) return false;
    return true;
}

static insta360_air_error_t parse_single_uvc_payload(insta360_air_demuxer_t *d,
                                                     const uint8_t *pkt,
                                                     size_t pkt_len) {
    if (pkt_len == 0) return INSTA360_AIR_OK;

    /* If packet doesn't start with a valid UVC header (e.g. raw continuation chunk),
     * append directly if a frame is already in progress */
    if (!is_valid_uvc_payload_header(pkt, pkt_len)) {
        if (d->frame_len > 0 && d->frame_len + pkt_len <= d->frame_cap) {
            memcpy(d->frame_buf + d->frame_len, pkt, pkt_len);
            d->frame_len += pkt_len;
            d->stats.payload_bytes_received += pkt_len;
            return INSTA360_AIR_OK;
        }
        return INSTA360_AIR_ERR_PROTOCOL;
    }

    uint8_t hlen = pkt[0];
    uint8_t bfh  = pkt[1];
    d->stats.packets_processed++;

    int fid = (bfh & UVC_STREAM_FID) ? 1 : 0;
    if (d->current_fid != -1 && fid != d->current_fid) {
        d->stats.fid_toggles++;
        /* Frame ID toggled without an explicit EOF on previous frame -> flush it */
        if (d->frame_len > 0) {
            emit_current_frame(d);
        }
    }
    d->current_fid = fid;

    /* Extract optional PTS and SCR timestamps */
    size_t offset = 2;
    if ((bfh & UVC_STREAM_PTS) && offset + 4 <= hlen) {
        if (!d->has_pts) {
            d->pts = uvc_get_le32(&pkt[offset]);
            d->has_pts = true;
        }
        offset += 4;
    }
    if ((bfh & UVC_STREAM_SCR) && offset + 6 <= hlen) {
        if (!d->has_scr) {
            d->scr_stc = uvc_get_le32(&pkt[offset]);
            d->scr_sof = uvc_get_le16(&pkt[offset + 4]);
            d->has_scr = true;
        }
        offset += 6;
    }

    if (bfh & UVC_STREAM_STI) {
        d->is_still_image = true;
    }
    if (bfh & UVC_STREAM_ERR) {
        d->corrupted = true;
    }

    const uint8_t *payload = pkt + hlen;
    size_t payload_len = pkt_len - hlen;

    if (payload_len > 0) {
        if (d->frame_len + payload_len <= d->frame_cap) {
            memcpy(d->frame_buf + d->frame_len, payload, payload_len);
            d->frame_len += payload_len;
            d->stats.payload_bytes_received += payload_len;
        } else {
            /* Buffer overflow protection: mark corrupted and clamp */
            d->corrupted = true;
        }
    }

    if (bfh & UVC_STREAM_EOF) {
        if (d->frame_len > 0) {
            emit_current_frame(d);
        }
    }

    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_demuxer_push(insta360_air_demuxer_t *demuxer,
                                               const uint8_t *usb_transfer_buf,
                                               size_t transfer_len) {
    if (!demuxer || (!usb_transfer_buf && transfer_len > 0)) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }
    if (transfer_len == 0) return INSTA360_AIR_OK;

    /*
     * UVC over USB 2.0 Bulk (EP 0x81, wMaxPacketSize = 512):
     * Devices either:
     *   Mode A: Prepend one UVC payload header per USB bulk transfer (common in Ambarella UVC bulk), OR
     *   Mode B: Prepend a UVC payload header at every 512-byte max-packet boundary.
     * We detect whether 512-byte boundary slicing is active or single-payload transfer mode is active.
     */
    if (transfer_len > 512 && is_valid_uvc_payload_header(usb_transfer_buf, transfer_len)) {
        uint8_t first_bfh = usb_transfer_buf[1];
        uint8_t first_fid = first_bfh & UVC_STREAM_FID;
        /* Check if offset 512 also contains a matching UVC header with EOH set and no mid-JPEG collision */
        bool looks_like_512_sliced = false;
        if (is_valid_uvc_payload_header(usb_transfer_buf + 512, transfer_len - 512)) {
            uint8_t second_hlen = usb_transfer_buf[512];
            uint8_t second_bfh  = usb_transfer_buf[513];
            if ((second_hlen == 2 || second_hlen == 12) &&
                (second_bfh & UVC_STREAM_EOH) &&
                ((second_bfh & UVC_STREAM_FID) == first_fid)) {
                looks_like_512_sliced = true;
            }
        }

        if (looks_like_512_sliced) {
            size_t pos = 0;
            while (pos < transfer_len) {
                size_t chunk = (transfer_len - pos > 512) ? 512 : (transfer_len - pos);
                insta360_air_error_t err = parse_single_uvc_payload(demuxer, usb_transfer_buf + pos, chunk);
                if (err != INSTA360_AIR_OK) return err;
                pos += chunk;
            }
            return INSTA360_AIR_OK;
        }
    }

    return parse_single_uvc_payload(demuxer, usb_transfer_buf, transfer_len);
}

void insta360_air_demuxer_get_stats(const insta360_air_demuxer_t *demuxer,
                                    insta360_air_stream_stats_t *out_stats) {
    if (!demuxer || !out_stats) return;
    *out_stats = demuxer->stats;
}

void insta360_air_demuxer_destroy(insta360_air_demuxer_t *demuxer) {
    if (!demuxer) return;
    free(demuxer->frame_buf);
    free(demuxer);
}

/* ============================================================================
 * Device Streaming Worker Thread
 * ============================================================================ */

static void *stream_worker_thread(void *arg) {
    insta360_air_dev_t *dev = (insta360_air_dev_t *)arg;
    uint8_t *xfer_buf = (uint8_t *)malloc(STREAM_BULK_XFER_SIZE);
    if (!xfer_buf) {
        atomic_store(&dev->streaming, false);
        return NULL;
    }

    while (atomic_load(&dev->streaming)) {
        int transferred = 0;
        int rc = dev->transport.bulk_transfer(dev->transport.impl,
                                              INSTA360_AIR_EP_VS_BULK_IN,
                                              xfer_buf,
                                              STREAM_BULK_XFER_SIZE,
                                              &transferred,
                                              STREAM_BULK_TIMEOUT_MS);
        if (transferred > 0) {
            insta360_air_demuxer_push(dev->demuxer, xfer_buf, (size_t)transferred);
            insta360_air_demuxer_get_stats(dev->demuxer, &dev->last_stats);
        }

        if (rc < 0 && rc != INSTA360_AIR_ERR_TIMEOUT) {
            if (rc == INSTA360_AIR_ERR_PROTOCOL && dev->transport.clear_halt) {
                dev->transport.clear_halt(dev->transport.impl, INSTA360_AIR_EP_VS_BULK_IN);
                continue;
            }
            /* Fatal disconnect or I/O error */
            break;
        }
    }

    free(xfer_buf);
    atomic_store(&dev->streaming, false);
    return NULL;
}

insta360_air_error_t insta360_air_start_stream(insta360_air_dev_t *dev,
                                               const insta360_air_stream_config_t *cfg,
                                               insta360_air_frame_cb_t callback,
                                               void *user_data) {
    if (!dev || !cfg || !callback) return INSTA360_AIR_ERR_INVALID_ARG;
    if (atomic_load(&dev->streaming)) return INSTA360_AIR_ERR_BUSY;

    /* 1. Negotiate UVC Probe & Commit on Interface 1 */
    uvc_streaming_control_t negotiated;
    insta360_air_error_t err = insta360_air_negotiate_stream(dev, cfg, &negotiated);
    if (err != INSTA360_AIR_OK) return err;

    /* Clear any stale halt on Bulk IN endpoint 0x81 */
    if (dev->transport.clear_halt) {
        dev->transport.clear_halt(dev->transport.impl, INSTA360_AIR_EP_VS_BULK_IN);
    }

    /* 2. Create demuxer */
    dev->stream_cfg = *cfg;
    if (negotiated.dwMaxVideoFrameSize > dev->stream_cfg.max_frame_size) {
        dev->stream_cfg.max_frame_size = negotiated.dwMaxVideoFrameSize;
    }

    if (dev->demuxer) {
        insta360_air_demuxer_destroy(dev->demuxer);
        dev->demuxer = NULL;
    }

    err = insta360_air_demuxer_create(&dev->stream_cfg, callback, user_data, &dev->demuxer);
    if (err != INSTA360_AIR_OK) return err;

    memset(&dev->last_stats, 0, sizeof(dev->last_stats));
    atomic_store(&dev->streaming, true);
    dev->thread_joined = false;

    if (pthread_create(&dev->stream_thread, NULL, stream_worker_thread, dev) != 0) {
        atomic_store(&dev->streaming, false);
        dev->thread_joined = true;
        insta360_air_demuxer_destroy(dev->demuxer);
        dev->demuxer = NULL;
        return INSTA360_AIR_ERR_IO;
    }

    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_stop_stream(insta360_air_dev_t *dev) {
    if (!dev) return INSTA360_AIR_ERR_INVALID_ARG;

    atomic_store(&dev->streaming, false);
    if (!dev->thread_joined) {
        pthread_join(dev->stream_thread, NULL);
        dev->thread_joined = true;
    }

    if (dev->demuxer) {
        insta360_air_demuxer_get_stats(dev->demuxer, &dev->last_stats);
        insta360_air_demuxer_destroy(dev->demuxer);
        dev->demuxer = NULL;
    }

    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_get_stream_stats(const insta360_air_dev_t *dev,
                                                   insta360_air_stream_stats_t *out_stats) {
    if (!dev || !out_stats) return INSTA360_AIR_ERR_INVALID_ARG;
    if (dev->demuxer) {
        insta360_air_demuxer_get_stats(dev->demuxer, out_stats);
    } else {
        *out_stats = dev->last_stats;
    }
    return INSTA360_AIR_OK;
}
