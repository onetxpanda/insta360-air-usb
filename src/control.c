#include <string.h>
#include "internal.h"

#define UVC_CONTROL_TIMEOUT_MS 2000U

/* ============================================================================
 * Stream Preset Configurations
 * ============================================================================ */

insta360_air_error_t insta360_air_get_preset_config(insta360_air_stream_preset_t preset,
                                                    insta360_air_stream_config_t *out_cfg) {
    if (!out_cfg) return INSTA360_AIR_ERR_INVALID_ARG;
    memset(out_cfg, 0, sizeof(*out_cfg));

    out_cfg->fps = 30;
    out_cfg->frame_interval_100ns = INSTA360_AIR_FRAME_INTERVAL_30FPS;
    out_cfg->max_frame_size = INSTA360_AIR_MAX_FRAME_BUFFER_SIZE;

    switch (preset) {
        case INSTA360_AIR_MODE_MJPEG_3008x1504_30FPS:
            out_cfg->codec        = INSTA360_AIR_CODEC_MJPEG;
            out_cfg->format_index = INSTA360_AIR_FMT_INDEX_MJPEG;
            out_cfg->frame_index  = INSTA360_AIR_MJPEG_FRAME_3008x1504;
            out_cfg->width        = 3008;
            out_cfg->height       = 1504;
            break;

        case INSTA360_AIR_MODE_MJPEG_2176x1088_30FPS:
            out_cfg->codec        = INSTA360_AIR_CODEC_MJPEG;
            out_cfg->format_index = INSTA360_AIR_FMT_INDEX_MJPEG;
            out_cfg->frame_index  = INSTA360_AIR_MJPEG_FRAME_2176x1088;
            out_cfg->width        = 2176;
            out_cfg->height       = 1088;
            break;

        case INSTA360_AIR_MODE_MJPEG_1472x736_30FPS:
            out_cfg->codec        = INSTA360_AIR_CODEC_MJPEG;
            out_cfg->format_index = INSTA360_AIR_FMT_INDEX_MJPEG;
            out_cfg->frame_index  = INSTA360_AIR_MJPEG_FRAME_1472x736;
            out_cfg->width        = 1472;
            out_cfg->height       = 736;
            break;

        case INSTA360_AIR_MODE_H264_2560x1280_30FPS:
            out_cfg->codec        = INSTA360_AIR_CODEC_H264;
            out_cfg->format_index = INSTA360_AIR_FMT_INDEX_H264;
            out_cfg->frame_index  = INSTA360_AIR_H264_FRAME_2560x1280;
            out_cfg->width        = 2560;
            out_cfg->height       = 1280;
            break;

        case INSTA360_AIR_MODE_H264_1920x960_30FPS:
            out_cfg->codec        = INSTA360_AIR_CODEC_H264;
            out_cfg->format_index = INSTA360_AIR_FMT_INDEX_H264;
            out_cfg->frame_index  = INSTA360_AIR_H264_FRAME_1920x960;
            out_cfg->width        = 1920;
            out_cfg->height       = 960;
            break;

        default:
            return INSTA360_AIR_ERR_INVALID_ARG;
    }

    return INSTA360_AIR_OK;
}

/* ============================================================================
 * Processing Unit (PU ID = 0x03) Controls
 * ============================================================================ */

static uint16_t pu_control_data_size(insta360_air_pu_control_t ctrl) {
    switch (ctrl) {
        case INSTA360_AIR_CTRL_POWER_LINE_FREQUENCY:
        case INSTA360_AIR_CTRL_WB_TEMPERATURE_AUTO:
            return 1;
        default:
            return 2;
    }
}

static bool pu_control_is_signed(insta360_air_pu_control_t ctrl) {
    switch (ctrl) {
        case INSTA360_AIR_CTRL_BRIGHTNESS:
        case INSTA360_AIR_CTRL_HUE:
            return true;
        default:
            return false;
    }
}

static int32_t decode_pu_val(const uint8_t *buf, uint16_t len, bool is_signed) {
    if (len == 1) {
        return is_signed ? (int32_t)(int8_t)buf[0] : (int32_t)buf[0];
    }
    uint16_t raw = uvc_get_le16(buf);
    return is_signed ? (int32_t)(int16_t)raw : (int32_t)raw;
}

static insta360_air_error_t uvc_vc_query(insta360_air_dev_t *dev,
                                         uint8_t unit_id,
                                         uint8_t selector,
                                         uint8_t request_code,
                                         uint8_t *data,
                                         uint16_t length) {
    if (!dev || !data) return INSTA360_AIR_ERR_INVALID_ARG;

    uint8_t req_type = (request_code == UVC_SET_CUR)
                           ? UVC_REQ_TYPE_CLASS_INTERFACE_SET
                           : UVC_REQ_TYPE_CLASS_INTERFACE_GET;
    uint16_t wValue = (uint16_t)((uint16_t)selector << 8);
    uint16_t wIndex = (uint16_t)(((uint16_t)unit_id << 8) | INSTA360_AIR_IFACE_VC);

    int rc = dev->transport.control_transfer(dev->transport.impl,
                                             req_type,
                                             request_code,
                                             wValue,
                                             wIndex,
                                             data,
                                             length,
                                             UVC_CONTROL_TIMEOUT_MS);
    if (rc < 0) return (insta360_air_error_t)rc;
    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_get_pu_control(insta360_air_dev_t *dev,
                                                 insta360_air_pu_control_t ctrl,
                                                 insta360_air_control_range_t *out_range) {
    if (!dev || !out_range) return INSTA360_AIR_ERR_INVALID_ARG;
    memset(out_range, 0, sizeof(*out_range));

    uint16_t len = pu_control_data_size(ctrl);
    bool is_signed = pu_control_is_signed(ctrl);
    uint8_t buf[4] = {0};

    /* Query INFO capabilities (1 byte) */
    if (uvc_vc_query(dev, INSTA360_AIR_UNIT_PROCESSING, (uint8_t)ctrl, UVC_GET_INFO, buf, 1) == INSTA360_AIR_OK) {
        out_range->info_caps = buf[0];
    }

    /* Query CURRENT value (required) */
    memset(buf, 0, sizeof(buf));
    insta360_air_error_t err = uvc_vc_query(dev, INSTA360_AIR_UNIT_PROCESSING, (uint8_t)ctrl, UVC_GET_CUR, buf, len);
    if (err != INSTA360_AIR_OK) return err;
    out_range->current = decode_pu_val(buf, len, is_signed);

    /* Query MIN, MAX, RES, DEF (best-effort for 1-byte boolean controls, standard for 2-byte) */
    memset(buf, 0, sizeof(buf));
    if (uvc_vc_query(dev, INSTA360_AIR_UNIT_PROCESSING, (uint8_t)ctrl, UVC_GET_MIN, buf, len) == INSTA360_AIR_OK) {
        out_range->min = decode_pu_val(buf, len, is_signed);
    }

    memset(buf, 0, sizeof(buf));
    if (uvc_vc_query(dev, INSTA360_AIR_UNIT_PROCESSING, (uint8_t)ctrl, UVC_GET_MAX, buf, len) == INSTA360_AIR_OK) {
        out_range->max = decode_pu_val(buf, len, is_signed);
    } else if (len == 1) {
        out_range->max = 1;
    }

    memset(buf, 0, sizeof(buf));
    if (uvc_vc_query(dev, INSTA360_AIR_UNIT_PROCESSING, (uint8_t)ctrl, UVC_GET_RES, buf, len) == INSTA360_AIR_OK) {
        out_range->step = decode_pu_val(buf, len, false);
    } else {
        out_range->step = 1;
    }

    memset(buf, 0, sizeof(buf));
    if (uvc_vc_query(dev, INSTA360_AIR_UNIT_PROCESSING, (uint8_t)ctrl, UVC_GET_DEF, buf, len) == INSTA360_AIR_OK) {
        out_range->default_val = decode_pu_val(buf, len, is_signed);
    }

    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_set_pu_control(insta360_air_dev_t *dev,
                                                 insta360_air_pu_control_t ctrl,
                                                 int32_t value) {
    if (!dev) return INSTA360_AIR_ERR_INVALID_ARG;

    uint16_t len = pu_control_data_size(ctrl);
    uint8_t buf[2] = {0};

    if (len == 1) {
        buf[0] = (uint8_t)(value & 0xFF);
    } else {
        uvc_set_le16(buf, (uint16_t)(value & 0xFFFF));
    }

    return uvc_vc_query(dev, INSTA360_AIR_UNIT_PROCESSING, (uint8_t)ctrl, UVC_SET_CUR, buf, len);
}

/* ============================================================================
 * Insta360 Vendor Extension Unit (XU) Queries
 * ============================================================================ */

insta360_air_error_t insta360_air_xu_query(insta360_air_dev_t *dev,
                                           uint8_t unit_id,
                                           uint8_t selector,
                                           uint8_t request_code,
                                           uint8_t *data,
                                           uint16_t length) {
    if (!dev || !data || length == 0) return INSTA360_AIR_ERR_INVALID_ARG;
    return uvc_vc_query(dev, unit_id, selector, request_code, data, length);
}

insta360_air_error_t insta360_air_xu_get_serial(insta360_air_dev_t *dev,
                                                char *out_serial,
                                                size_t max_len) {
    if (!dev || !out_serial || max_len < 2) return INSTA360_AIR_ERR_INVALID_ARG;

    uint8_t len_buf[2] = {0};
    uint16_t query_len = 0x20;
    if (insta360_air_xu_query(dev, INSTA360_AIR_UNIT_XU_6, INSTA360_XU6_SEL_SERIAL_NUMBER,
                              UVC_GET_LEN, len_buf, 2) == INSTA360_AIR_OK) {
        uint16_t reported = uvc_get_le16(len_buf);
        if (reported > 0 && reported <= 256) {
            query_len = reported;
        }
    }

    uint8_t raw[256] = {0};
    insta360_air_error_t err = insta360_air_xu_query(dev, INSTA360_AIR_UNIT_XU_6,
                                                     INSTA360_XU6_SEL_SERIAL_NUMBER,
                                                     UVC_GET_CUR, raw, query_len);
    if (err != INSTA360_AIR_OK) return err;

    size_t copy_len = (query_len < max_len - 1) ? query_len : (max_len - 1);
    memcpy(out_serial, raw, copy_len);
    out_serial[copy_len] = '\0';
    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_xu_get_mode_string(insta360_air_dev_t *dev,
                                                     char *out_mode,
                                                     size_t max_len) {
    if (!dev || !out_mode || max_len < 2) return INSTA360_AIR_ERR_INVALID_ARG;

    uint8_t raw[130] = {0};
    insta360_air_error_t err = insta360_air_xu_query(dev, INSTA360_AIR_UNIT_XU_6,
                                                     INSTA360_XU6_SEL_MODE_STRING,
                                                     UVC_GET_CUR, raw, 0x81);
    if (err != INSTA360_AIR_OK) return err;

    size_t copy_len = (0x81 < max_len - 1) ? 0x81 : (max_len - 1);
    memcpy(out_mode, raw, copy_len);
    out_mode[copy_len] = '\0';
    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_xu_set_usb_mode(insta360_air_dev_t *dev,
                                                  insta360_air_usb_mode_t mode) {
    if (!dev) return INSTA360_AIR_ERR_INVALID_ARG;
    /* Guard against out-of-bounds index > 3 in firmware table */
    if ((int)mode < 0 || (int)mode > 3) return INSTA360_AIR_ERR_INVALID_ARG;

    uint8_t mode_byte = (uint8_t)mode;
    return insta360_air_xu_query(dev, INSTA360_AIR_UNIT_XU_6,
                                 INSTA360_XU6_SEL_USB_MODE_SWITCH,
                                 UVC_SET_CUR, &mode_byte, 1);
}

/* ============================================================================
 * UVC VideoStreaming Probe & Commit Negotiation (26-Byte UVC 1.0 Structure)
 * ============================================================================ */

static void pack_streaming_control(const uvc_streaming_control_t *ctrl, uint8_t buf[26]) {
    memset(buf, 0, 26);
    uvc_set_le16(&buf[0],  ctrl->bmHint);
    buf[2] = ctrl->bFormatIndex;
    buf[3] = ctrl->bFrameIndex;
    uvc_set_le32(&buf[4],  ctrl->dwFrameInterval);
    uvc_set_le16(&buf[8],  ctrl->wKeyFrameRate);
    uvc_set_le16(&buf[10], ctrl->wPFrameRate);
    uvc_set_le16(&buf[12], ctrl->wCompQuality);
    uvc_set_le16(&buf[14], ctrl->wCompWindowSize);
    uvc_set_le16(&buf[16], ctrl->wDelay);
    uvc_set_le32(&buf[18], ctrl->dwMaxVideoFrameSize);
    uvc_set_le32(&buf[22], ctrl->dwMaxPayloadTransferSize);
}

static void unpack_streaming_control(const uint8_t buf[26], uvc_streaming_control_t *ctrl) {
    ctrl->bmHint                   = uvc_get_le16(&buf[0]);
    ctrl->bFormatIndex             = buf[2];
    ctrl->bFrameIndex              = buf[3];
    ctrl->dwFrameInterval          = uvc_get_le32(&buf[4]);
    ctrl->wKeyFrameRate            = uvc_get_le16(&buf[8]);
    ctrl->wPFrameRate              = uvc_get_le16(&buf[10]);
    ctrl->wCompQuality             = uvc_get_le16(&buf[12]);
    ctrl->wCompWindowSize          = uvc_get_le16(&buf[14]);
    ctrl->wDelay                   = uvc_get_le16(&buf[16]);
    ctrl->dwMaxVideoFrameSize      = uvc_get_le32(&buf[18]);
    ctrl->dwMaxPayloadTransferSize = uvc_get_le32(&buf[22]);
}

insta360_air_error_t insta360_air_negotiate_stream(insta360_air_dev_t *dev,
                                                   const insta360_air_stream_config_t *cfg,
                                                   uvc_streaming_control_t *out_negotiated) {
    if (!dev || !cfg) return INSTA360_AIR_ERR_INVALID_ARG;

    uvc_streaming_control_t probe;
    memset(&probe, 0, sizeof(probe));
    probe.bmHint              = 0x0001; /* dwFrameInterval fixed */
    probe.bFormatIndex        = cfg->format_index;
    probe.bFrameIndex         = cfg->frame_index;
    probe.dwFrameInterval     = cfg->frame_interval_100ns ? cfg->frame_interval_100ns : INSTA360_AIR_FRAME_INTERVAL_30FPS;
    probe.dwMaxVideoFrameSize = cfg->max_frame_size ? cfg->max_frame_size : INSTA360_AIR_MAX_FRAME_BUFFER_SIZE;

    uint8_t wire[26];
    pack_streaming_control(&probe, wire);

    /* 1. SET_CUR on VS_PROBE_CONTROL */
    int rc = dev->transport.control_transfer(dev->transport.impl,
                                             UVC_REQ_TYPE_CLASS_INTERFACE_SET,
                                             UVC_SET_CUR,
                                             (uint16_t)(UVC_VS_PROBE_CONTROL << 8),
                                             INSTA360_AIR_IFACE_VS,
                                             wire, sizeof(wire),
                                             UVC_CONTROL_TIMEOUT_MS);
    if (rc < 0) return (insta360_air_error_t)rc;

    /* 2. GET_CUR on VS_PROBE_CONTROL to read device-populated transfer size & frame bounds */
    uint8_t resp[26] = {0};
    rc = dev->transport.control_transfer(dev->transport.impl,
                                         UVC_REQ_TYPE_CLASS_INTERFACE_GET,
                                         UVC_GET_CUR,
                                         (uint16_t)(UVC_VS_PROBE_CONTROL << 8),
                                         INSTA360_AIR_IFACE_VS,
                                         resp, sizeof(resp),
                                         UVC_CONTROL_TIMEOUT_MS);
    if (rc >= 26) {
        unpack_streaming_control(resp, &probe);
        /* Ensure the requested format/frame indices are preserved before commit */
        probe.bFormatIndex = cfg->format_index;
        probe.bFrameIndex  = cfg->frame_index;
        if (probe.dwFrameInterval == 0) {
            probe.dwFrameInterval = cfg->frame_interval_100ns ? cfg->frame_interval_100ns : INSTA360_AIR_FRAME_INTERVAL_30FPS;
        }
        if (probe.dwMaxVideoFrameSize == 0) {
            probe.dwMaxVideoFrameSize = cfg->max_frame_size ? cfg->max_frame_size : INSTA360_AIR_MAX_FRAME_BUFFER_SIZE;
        }
    }

    /* 3. SET_CUR on VS_COMMIT_CONTROL */
    pack_streaming_control(&probe, wire);
    rc = dev->transport.control_transfer(dev->transport.impl,
                                         UVC_REQ_TYPE_CLASS_INTERFACE_SET,
                                         UVC_SET_CUR,
                                         (uint16_t)(UVC_VS_COMMIT_CONTROL << 8),
                                         INSTA360_AIR_IFACE_VS,
                                         wire, sizeof(wire),
                                         UVC_CONTROL_TIMEOUT_MS);
    if (rc < 0) return (insta360_air_error_t)rc;

    if (out_negotiated) {
        *out_negotiated = probe;
    }
    return INSTA360_AIR_OK;
}

/* ============================================================================
 * UVC Method 2 Still Image Capture Trigger
 * ============================================================================ */

insta360_air_error_t insta360_air_trigger_still_capture(insta360_air_dev_t *dev,
                                                        uint8_t still_size_index) {
    if (!dev || still_size_index < 1 || still_size_index > 4) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    uint8_t wire[11] = {0};
    wire[0] = INSTA360_AIR_FMT_INDEX_MJPEG;
    wire[1] = still_size_index;
    wire[2] = 0x01; /* Compression pattern index 1 */
    uvc_set_le32(&wire[3], INSTA360_AIR_MAX_FRAME_BUFFER_SIZE);
    uvc_set_le32(&wire[7], 0x00008000U);

    /* 1. SET_CUR on VS_STILL_PROBE_CONTROL */
    int rc = dev->transport.control_transfer(dev->transport.impl,
                                             UVC_REQ_TYPE_CLASS_INTERFACE_SET,
                                             UVC_SET_CUR,
                                             (uint16_t)(UVC_VS_STILL_PROBE_CONTROL << 8),
                                             INSTA360_AIR_IFACE_VS,
                                             wire, sizeof(wire),
                                             UVC_CONTROL_TIMEOUT_MS);
    if (rc < 0) return (insta360_air_error_t)rc;

    /* 2. Best-effort GET_CUR on VS_STILL_PROBE_CONTROL */
    uint8_t resp[11] = {0};
    rc = dev->transport.control_transfer(dev->transport.impl,
                                         UVC_REQ_TYPE_CLASS_INTERFACE_GET,
                                         UVC_GET_CUR,
                                         (uint16_t)(UVC_VS_STILL_PROBE_CONTROL << 8),
                                         INSTA360_AIR_IFACE_VS,
                                         resp, sizeof(resp),
                                         UVC_CONTROL_TIMEOUT_MS);
    if (rc == 11) {
        memcpy(wire, resp, sizeof(wire));
        wire[0] = INSTA360_AIR_FMT_INDEX_MJPEG;
        wire[1] = still_size_index;
    }

    /* 3. SET_CUR on VS_STILL_COMMIT_CONTROL */
    rc = dev->transport.control_transfer(dev->transport.impl,
                                         UVC_REQ_TYPE_CLASS_INTERFACE_SET,
                                         UVC_SET_CUR,
                                         (uint16_t)(UVC_VS_STILL_COMMIT_CONTROL << 8),
                                         INSTA360_AIR_IFACE_VS,
                                         wire, sizeof(wire),
                                         UVC_CONTROL_TIMEOUT_MS);
    if (rc < 0) return (insta360_air_error_t)rc;

    /* 4. SET_CUR on VS_STILL_IMAGE_TRIGGER_CONTROL */
    uint8_t trigger = UVC_STILL_TRIGGER_TRANSMIT;
    rc = dev->transport.control_transfer(dev->transport.impl,
                                         UVC_REQ_TYPE_CLASS_INTERFACE_SET,
                                         UVC_SET_CUR,
                                         (uint16_t)(UVC_VS_STILL_IMAGE_TRIGGER_CONTROL << 8),
                                         INSTA360_AIR_IFACE_VS,
                                         &trigger, 1,
                                         UVC_CONTROL_TIMEOUT_MS);
    if (rc < 0) return (insta360_air_error_t)rc;

    return INSTA360_AIR_OK;
}
