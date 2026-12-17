#ifndef INSTA360_AIR_H
#define INSTA360_AIR_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "insta360_air_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Error Codes
 * ============================================================================ */

typedef enum {
    INSTA360_AIR_OK                 =  0,
    INSTA360_AIR_ERR_INVALID_ARG    = -1,
    INSTA360_AIR_ERR_NO_MEM         = -2,
    INSTA360_AIR_ERR_NOT_FOUND      = -3,
    INSTA360_AIR_ERR_ACCESS         = -4,
    INSTA360_AIR_ERR_IO             = -5,
    INSTA360_AIR_ERR_TIMEOUT        = -6,
    INSTA360_AIR_ERR_BUSY           = -7,
    INSTA360_AIR_ERR_PROTOCOL       = -8,
    INSTA360_AIR_ERR_NOT_SUPPORTED  = -9,
    INSTA360_AIR_ERR_DECODE         = -10
} insta360_air_error_t;

/** Convert error code to human-readable string */
const char *insta360_air_strerror(insta360_air_error_t err);

/* ============================================================================
 * Device Discovery & Modes
 * ============================================================================ */

typedef enum {
    INSTA360_AIR_USB_MODE_UVC    = 0, /**< Standard UVC Dual-Fisheye Camera (2E1A:1000) */
    INSTA360_AIR_USB_MODE_PHOTO  = 1, /**< Photo mode */
    INSTA360_AIR_USB_MODE_MSC    = 2, /**< Mass Storage Class (070A:4026) */
    INSTA360_AIR_USB_MODE_SIMPLE = 3  /**< Ambarella Simple Vendor Class (4255:1234) */
} insta360_air_usb_mode_t;

typedef struct {
    uint16_t                vid;
    uint16_t                pid;
    uint8_t                 bus_number;
    uint8_t                 device_address;
    insta360_air_usb_mode_t detected_mode;
    char                    manufacturer[64];
    char                    product[64];
    char                    serial_number[64];
} insta360_air_device_info_t;

/* ============================================================================
 * Video Formats & Frame Metadata
 * ============================================================================ */

typedef enum {
    INSTA360_AIR_CODEC_MJPEG = 1,
    INSTA360_AIR_CODEC_H264  = 2
} insta360_air_codec_t;

typedef enum {
    INSTA360_AIR_MODE_MJPEG_3008x1504_30FPS = 0, /**< Format 1, Frame 3 (Default high-res) */
    INSTA360_AIR_MODE_MJPEG_2176x1088_30FPS = 1, /**< Format 1, Frame 2 */
    INSTA360_AIR_MODE_MJPEG_1472x736_30FPS  = 2, /**< Format 1, Frame 1 (Low latency) */
    INSTA360_AIR_MODE_H264_2560x1280_30FPS  = 3, /**< Format 2, Frame 2 */
    INSTA360_AIR_MODE_H264_1920x960_30FPS   = 4  /**< Format 2, Frame 1 */
} insta360_air_stream_preset_t;

typedef struct {
    insta360_air_codec_t codec;
    uint8_t              format_index;
    uint8_t              frame_index;
    uint16_t             width;
    uint16_t             height;
    uint32_t             fps;
    uint32_t             frame_interval_100ns;
    uint32_t             max_frame_size;
} insta360_air_stream_config_t;

typedef struct {
    const uint8_t       *data;
    size_t               size;
    uint16_t             width;
    uint16_t             height;
    insta360_air_codec_t codec;
    uint32_t             sequence;
    uint32_t             pts;              /**< UVC Presentation Timestamp (144 MHz clock ticks) */
    uint32_t             scr_stc;          /**< UVC Source Clock Reference STC */
    uint16_t             scr_sof;          /**< USB SOF token counter */
    bool                 has_pts;
    bool                 has_scr;
    bool                 is_still_image;   /**< True if UVC_STREAM_STI flag was set */
    bool                 is_keyframe;      /**< True for MJPEG or H.264 IDR frame */
    bool                 corrupted;        /**< True if UVC_STREAM_ERR or framing mismatch */
} insta360_air_frame_t;

/** Callback invoked when a complete video or still frame is reassembled */
typedef void (*insta360_air_frame_cb_t)(const insta360_air_frame_t *frame, void *user_data);

/* ============================================================================
 * Processing Unit (PU) Image Quality Controls
 * ============================================================================ */

typedef enum {
    INSTA360_AIR_CTRL_BACKLIGHT_COMPENSATION = UVC_PU_BACKLIGHT_COMPENSATION_CONTROL,
    INSTA360_AIR_CTRL_BRIGHTNESS             = UVC_PU_BRIGHTNESS_CONTROL,
    INSTA360_AIR_CTRL_CONTRAST               = UVC_PU_CONTRAST_CONTROL,
    INSTA360_AIR_CTRL_POWER_LINE_FREQUENCY   = UVC_PU_POWER_LINE_FREQUENCY_CONTROL,
    INSTA360_AIR_CTRL_HUE                    = UVC_PU_HUE_CONTROL,
    INSTA360_AIR_CTRL_SATURATION             = UVC_PU_SATURATION_CONTROL,
    INSTA360_AIR_CTRL_SHARPNESS              = UVC_PU_SHARPNESS_CONTROL,
    INSTA360_AIR_CTRL_GAMMA                  = UVC_PU_GAMMA_CONTROL,
    INSTA360_AIR_CTRL_WB_TEMPERATURE         = UVC_PU_WHITE_BALANCE_TEMPERATURE_CONTROL,
    INSTA360_AIR_CTRL_WB_TEMPERATURE_AUTO    = UVC_PU_WHITE_BALANCE_TEMPERATURE_AUTO_CONTROL
} insta360_air_pu_control_t;

typedef struct {
    int32_t current;
    int32_t min;
    int32_t max;
    int32_t step;
    int32_t default_val;
    uint8_t info_caps; /**< Bit 0: supports GET, Bit 1: supports SET */
} insta360_air_control_range_t;

/* ============================================================================
 * Transport Interface (Abstraction for libusb or Mock Device Testing)
 * ============================================================================ */

typedef struct insta360_air_transport insta360_air_transport_t;

struct insta360_air_transport {
    void *impl;

    /** Issue a USB control transfer (returns bytes transferred or negative insta360_air_error_t) */
    int (*control_transfer)(void *impl, uint8_t bmRequestType, uint8_t bRequest,
                            uint16_t wValue, uint16_t wIndex,
                            uint8_t *data, uint16_t wLength, uint32_t timeout_ms);

    /** Issue a synchronous USB bulk transfer */
    int (*bulk_transfer)(void *impl, uint8_t endpoint, uint8_t *data, int length,
                         int *transferred, uint32_t timeout_ms);

    /** Clear endpoint halt condition */
    int (*clear_halt)(void *impl, uint8_t endpoint);

    /** Close and release transport resources */
    void (*close)(void *impl);
};

/* ============================================================================
 * Core Driver Lifecycle & Discovery API
 * ============================================================================ */

typedef struct insta360_air_ctx insta360_air_ctx_t;
typedef struct insta360_air_dev insta360_air_dev_t;

/** Initialize driver context (initializes libusb context) */
insta360_air_error_t insta360_air_init(insta360_air_ctx_t **out_ctx);

/** Destroy driver context */
void insta360_air_exit(insta360_air_ctx_t *ctx);

/**
 * Enumerate connected Insta360 Air cameras across UVC, MSC, and Simple modes.
 * Returns number of devices found (up to max_devices) or negative error code.
 */
int insta360_air_list_devices(insta360_air_ctx_t *ctx,
                              insta360_air_device_info_t *out_list,
                              size_t max_devices);

/** Open the first available Insta360 Air device (or specific index) */
insta360_air_error_t insta360_air_open(insta360_air_ctx_t *ctx,
                                       int device_index,
                                       insta360_air_dev_t **out_dev);

/** Open a device backed by a custom transport (for unit testing / hardware simulation) */
insta360_air_error_t insta360_air_open_with_transport(const insta360_air_transport_t *transport,
                                                      const insta360_air_device_info_t *info,
                                                      insta360_air_dev_t **out_dev);

/** Close an open Insta360 Air device */
void insta360_air_close(insta360_air_dev_t *dev);

/** Retrieve cached device info for an open handle */
insta360_air_error_t insta360_air_get_device_info(const insta360_air_dev_t *dev,
                                                  insta360_air_device_info_t *out_info);

/* ============================================================================
 * Control & Extension Unit API
 * ============================================================================ */

/** Populate stream configuration from a preset enum */
insta360_air_error_t insta360_air_get_preset_config(insta360_air_stream_preset_t preset,
                                                    insta360_air_stream_config_t *out_cfg);

/** Query Processing Unit control value and range (Brightness, Contrast, WB, etc.) */
insta360_air_error_t insta360_air_get_pu_control(insta360_air_dev_t *dev,
                                                 insta360_air_pu_control_t ctrl,
                                                 insta360_air_control_range_t *out_range);

/** Set Processing Unit control value */
insta360_air_error_t insta360_air_set_pu_control(insta360_air_dev_t *dev,
                                                 insta360_air_pu_control_t ctrl,
                                                 int32_t value);

/** Raw UVC Extension Unit (XU) query (UVC_GET_CUR, UVC_SET_CUR, UVC_GET_LEN, UVC_GET_INFO) */
insta360_air_error_t insta360_air_xu_query(insta360_air_dev_t *dev,
                                           uint8_t unit_id,
                                           uint8_t selector,
                                           uint8_t request_code,
                                           uint8_t *data,
                                           uint16_t length);

/** Query camera serial number via Insta360 Extension Unit (XU 6 selector 12) */
insta360_air_error_t insta360_air_xu_get_serial(insta360_air_dev_t *dev,
                                                char *out_serial,
                                                size_t max_len);

/** Query camera mode string via Insta360 Extension Unit (XU 6 selector 10) */
insta360_air_error_t insta360_air_xu_get_mode_string(insta360_air_dev_t *dev,
                                                     char *out_mode,
                                                     size_t max_len);

/** Switch camera USB mode via Insta360 Extension Unit (XU 6 selector 17) */
insta360_air_error_t insta360_air_xu_set_usb_mode(insta360_air_dev_t *dev,
                                                  insta360_air_usb_mode_t mode);

/** Negotiate UVC Probe/Commit control on VideoStreaming interface (Interface 1) */
insta360_air_error_t insta360_air_negotiate_stream(insta360_air_dev_t *dev,
                                                   const insta360_air_stream_config_t *cfg,
                                                   uvc_streaming_control_t *out_negotiated);

/** Trigger UVC Method 2 Still Image Capture during or before streaming */
insta360_air_error_t insta360_air_trigger_still_capture(insta360_air_dev_t *dev,
                                                        uint8_t still_size_index);

/* ============================================================================
 * Video Stream Demuxer & Capture Loop API
 * ============================================================================ */

typedef struct insta360_air_demuxer insta360_air_demuxer_t;

typedef struct {
    uint64_t packets_processed;
    uint64_t payload_bytes_received;
    uint64_t frames_completed;
    uint64_t frames_corrupted;
    uint64_t still_images_completed;
    uint64_t fid_toggles;
} insta360_air_stream_stats_t;

/** Create a standalone UVC Bulk stream payload demuxer */
insta360_air_error_t insta360_air_demuxer_create(const insta360_air_stream_config_t *cfg,
                                                 insta360_air_frame_cb_t callback,
                                                 void *user_data,
                                                 insta360_air_demuxer_t **out_demuxer);

/** Reset demuxer state */
void insta360_air_demuxer_reset(insta360_air_demuxer_t *demuxer);

/**
 * Feed raw USB bulk transfer bytes from EP 0x81 into the demuxer.
 * Automatically parses UVC headers across 512-byte max-packet boundaries
 * and emits complete MJPEG or H.264 frames via the registered callback.
 */
insta360_air_error_t insta360_air_demuxer_push(insta360_air_demuxer_t *demuxer,
                                               const uint8_t *usb_transfer_buf,
                                               size_t transfer_len);

/** Retrieve demuxer telemetry statistics */
void insta360_air_demuxer_get_stats(const insta360_air_demuxer_t *demuxer,
                                    insta360_air_stream_stats_t *out_stats);

/** Destroy demuxer */
void insta360_air_demuxer_destroy(insta360_air_demuxer_t *demuxer);

/** Start streaming video from the camera using background thread or polling loop */
insta360_air_error_t insta360_air_start_stream(insta360_air_dev_t *dev,
                                               const insta360_air_stream_config_t *cfg,
                                               insta360_air_frame_cb_t callback,
                                               void *user_data);

/** Stop active video stream */
insta360_air_error_t insta360_air_stop_stream(insta360_air_dev_t *dev);

/** Retrieve streaming statistics for an active or stopped device */
insta360_air_error_t insta360_air_get_stream_stats(const insta360_air_dev_t *dev,
                                                   insta360_air_stream_stats_t *out_stats);

/* ============================================================================
 * Dual-Fisheye to Equirectangular Stitcher & Decoder API
 * ============================================================================ */

typedef struct insta360_air_stitcher insta360_air_stitcher_t;

typedef struct {
    /** Normalized UV offsets for Front (left) and Back (right) fisheye lenses */
    float uv_offset_front_u; /**< Default:  0.000f */
    float uv_offset_front_v; /**< Default: -0.006f */
    float uv_offset_back_u;  /**< Default:  0.005f */
    float uv_offset_back_v;  /**< Default: -0.005f */

    /** Sensor roll rotation adjustments in degrees (Insta360 Air has ~4 deg sensor tilt) */
    float rot_front_deg;     /**< Default:  1.53f */
    float rot_back_deg;      /**< Default: -1.41f */

    /** Normalized fisheye circle radii in half-frame coordinates */
    float radius_front;      /**< Default:  0.441f */
    float radius_back;       /**< Default:  0.483f */

    /** Feather blend transition zone in degrees around seam (0 = hard seam, e.g. 5.0 = smooth blend) */
    float blend_angle_deg;   /**< Default:  4.0f */

    /** Enable bilinear pixel interpolation when sampling fisheye input */
    bool  bilinear_filter;   /**< Default:  true */
} insta360_air_stitch_params_t;

/** Populate default calibrated stitching parameters for the Insta360 Air */
void insta360_air_stitch_params_default(insta360_air_stitch_params_t *out_params);

/**
 * Create a fast LUT-based Dual-Fisheye to Equirectangular stitcher.
 * Precomputes the inverse spherical mapping tables for O(1) per-pixel execution.
 */
insta360_air_error_t insta360_air_stitcher_create(uint16_t src_width,
                                                  uint16_t src_height,
                                                  uint16_t dst_width,
                                                  uint16_t dst_height,
                                                  const insta360_air_stitch_params_t *params,
                                                  insta360_air_stitcher_t **out_stitcher);

/** Stitch an RGB24 dual-fisheye frame (src_width * src_height * 3) into an RGB24 equirectangular buffer */
insta360_air_error_t insta360_air_stitcher_process_rgb24(const insta360_air_stitcher_t *stitcher,
                                                         const uint8_t *src_rgb24,
                                                         uint8_t *dst_rgb24);

/** Export FFmpeg `remap` filter compatible PGM lookup tables (xmap.pgm and ymap.pgm) */
insta360_air_error_t insta360_air_stitcher_export_pgm_maps(const insta360_air_stitcher_t *stitcher,
                                                           const char *xmap_path,
                                                           const char *ymap_path);

/** Destroy stitcher instance */
void insta360_air_stitcher_destroy(insta360_air_stitcher_t *stitcher);

/* ============================================================================
 * Direct Dual-Fisheye to Steerable Virtual Pinhole Camera (Rectilinear View)
 * ============================================================================ */

typedef struct insta360_air_virtual_cam insta360_air_virtual_cam_t;

typedef struct {
    float yaw_deg;    /**< Horizontal pan angle in degrees (-180..180, 0 = front/back seam or optical axis) */
    float pitch_deg;  /**< Vertical tilt angle in degrees (-90..90, positive = look up) */
    float roll_deg;   /**< Camera roll angle in degrees (-180..180) */
    float hfov_deg;   /**< Horizontal Field of View in degrees (e.g. 90.0f; clamped to 10..160) */
} insta360_air_virtual_view_t;

/** Populate default virtual pinhole camera view parameters (yaw=0, pitch=0, roll=0, hfov=90 deg) */
void insta360_air_virtual_view_default(insta360_air_virtual_view_t *out_view);

/**
 * Create a direct Dual-Fisheye to Rectilinear (Pinhole) virtual camera renderer.
 * Projects rays from the virtual viewport directly into the dual-fisheye source image
 * in a single LUT pass without an intermediate equirectangular stage.
 */
insta360_air_error_t insta360_air_virtual_cam_create(uint16_t src_width,
                                                     uint16_t src_height,
                                                     uint16_t dst_width,
                                                     uint16_t dst_height,
                                                     const insta360_air_stitch_params_t *lens_params,
                                                     const insta360_air_virtual_view_t *initial_view,
                                                     insta360_air_virtual_cam_t **out_vcam);

/**
 * Update the virtual camera's yaw, pitch, roll, or horizontal FOV and recompute its LUT.
 * Safe to call between frames for real-time interactive pan/tilt/zoom.
 */
insta360_air_error_t insta360_air_virtual_cam_set_view(insta360_air_virtual_cam_t *vcam,
                                                       const insta360_air_virtual_view_t *view);

/** Retrieve current virtual view orientation and FOV */
insta360_air_error_t insta360_air_virtual_cam_get_view(const insta360_air_virtual_cam_t *vcam,
                                                       insta360_air_virtual_view_t *out_view);

/** Render an RGB24 dual-fisheye frame (src_width * src_height * 3) into the virtual camera RGB24 viewport */
insta360_air_error_t insta360_air_virtual_cam_process_rgb24(const insta360_air_virtual_cam_t *vcam,
                                                            const uint8_t *src_rgb24,
                                                            uint8_t *dst_rgb24);

/** Destroy virtual camera renderer instance */
void insta360_air_virtual_cam_destroy(insta360_air_virtual_cam_t *vcam);

/** Decode an MJPEG frame into an RGB24 buffer using libturbojpeg */
insta360_air_error_t insta360_air_decode_mjpeg_rgb24(const uint8_t *jpeg_data,
                                                     size_t jpeg_size,
                                                     uint8_t *out_rgb24,
                                                     uint16_t expected_width,
                                                     uint16_t expected_height);

/** Encode an RGB24 buffer into a JPEG file */
insta360_air_error_t insta360_air_encode_jpeg_file(const char *path,
                                                   const uint8_t *rgb24,
                                                   uint16_t width,
                                                   uint16_t height,
                                                   int quality);

/* ============================================================================
 * V4L2 Loopback Output Sink API (Linux / Portable Stub)
 * ============================================================================ */

typedef struct insta360_air_v4l2_sink insta360_air_v4l2_sink_t;

/** Open a V4L2 loopback output device (e.g. "/dev/video0") configured for RGB24 or YUYV frames */
insta360_air_error_t insta360_air_v4l2_sink_open(const char *device_path,
                                                 uint16_t width,
                                                 uint16_t height,
                                                 insta360_air_v4l2_sink_t **out_sink);

/** Write an RGB24 frame to the V4L2 loopback sink */
insta360_air_error_t insta360_air_v4l2_sink_write_rgb24(insta360_air_v4l2_sink_t *sink,
                                                        const uint8_t *rgb24_data,
                                                        size_t data_len);

/** Close V4L2 loopback sink */
void insta360_air_v4l2_sink_close(insta360_air_v4l2_sink_t *sink);

#ifdef __cplusplus
}
#endif

#endif /* INSTA360_AIR_H */
