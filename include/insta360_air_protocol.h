#ifndef INSTA360_AIR_PROTOCOL_H
#define INSTA360_AIR_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * USB Device Identification (Insta360 Air / Arashi Vision / Ambarella)
 * ============================================================================ */

/** Arashi Vision Co., Ltd. (Insta360) Vendor ID */
#define INSTA360_AIR_VID                0x2E1A
/** Insta360 Air normal UVC composite Product ID */
#define INSTA360_AIR_PID_UVC            0x1000

/** Ambarella Simple Vendor Class mode (firmware / raw file access) */
#define INSTA360_AMBARELLA_VID_SIMPLE   0x4255
#define INSTA360_AMBARELLA_PID_SIMPLE   0x1234

/** Ambarella Mass Storage Class (MSC) mode */
#define INSTA360_AMBARELLA_VID_MSC      0x070A
#define INSTA360_AMBARELLA_PID_MSC      0x4026

/* ============================================================================
 * USB Interfaces, Endpoints, and Topology (from USB Descriptor Dump)
 * ============================================================================ */

#define INSTA360_AIR_IFACE_VC           0x00  /**< Video Control Interface */
#define INSTA360_AIR_IFACE_VS           0x01  /**< Video Streaming Interface */

#define INSTA360_AIR_EP_VS_BULK_IN      0x81  /**< Video Streaming Bulk IN (512B max packet) */
#define INSTA360_AIR_EP_VC_INT_IN       0x83  /**< Video Control Interrupt IN (64B max packet) */

#define INSTA360_AIR_SIMPLE_EP_BULK_OUT 0x01  /**< Simple Class File Upload Bulk OUT */
#define INSTA360_AIR_SIMPLE_EP_BULK_IN  0x82  /**< Simple Class File Download Bulk IN */

/** UVC Topology Unit & Terminal IDs on Insta360 Air */
#define INSTA360_AIR_TERM_INPUT_CAMERA  0x01  /**< ITT_CAMERA (0x0201) */
#define INSTA360_AIR_UNIT_XU_2          0x02  /**< Extension Unit 2: {BFFF09E1-E40B-42C9-9582-90FE23C07388} */
#define INSTA360_AIR_UNIT_PROCESSING    0x03  /**< Processing Unit (Brightness, Contrast, Hue, Sat, Sharp, Gamma, WB, Backlight, PowerLine) */
#define INSTA360_AIR_TERM_OUTPUT_STREAM 0x04  /**< TT_STREAMING (0x0101) */
#define INSTA360_AIR_UNIT_XU_5          0x05  /**< Extension Unit 5: {B42153BD-35D6-45CA-B203-4E0149B301BC} */
#define INSTA360_AIR_UNIT_XU_6          0x06  /**< Extension Unit 6: {FAF1672D-B71B-4793-8C91-7B1C9B7F95F8} */

/** Device Clock Frequency advertised in VC Header Descriptor: 144 MHz */
#define INSTA360_AIR_CLOCK_FREQ_HZ      144000000U

/* ============================================================================
 * Standard UVC Class-Specific Request Codes & Selectors
 * ============================================================================ */

#define UVC_REQ_TYPE_CLASS_INTERFACE_SET 0x21  /**< Host-to-Device, Class, Interface */
#define UVC_REQ_TYPE_CLASS_INTERFACE_GET 0xA1  /**< Device-to-Host, Class, Interface */

#define UVC_RC_UNDEFINED                0x00
#define UVC_SET_CUR                     0x01
#define UVC_GET_CUR                     0x81
#define UVC_GET_MIN                     0x82
#define UVC_GET_MAX                     0x83
#define UVC_GET_RES                     0x84
#define UVC_GET_LEN                     0x85
#define UVC_GET_INFO                    0x86
#define UVC_GET_DEF                     0x87

/* VideoStreaming Interface Control Selectors */
#define UVC_VS_CONTROL_UNDEFINED        0x00
#define UVC_VS_PROBE_CONTROL            0x01
#define UVC_VS_COMMIT_CONTROL           0x02
#define UVC_VS_STILL_PROBE_CONTROL      0x03
#define UVC_VS_STILL_COMMIT_CONTROL     0x04
#define UVC_VS_STILL_IMAGE_TRIGGER_CONTROL 0x05
#define UVC_VS_STREAM_ERROR_CODE_CONTROL   0x06
#define UVC_VS_GENERATE_KEY_FRAME_CONTROL  0x07

/* Still Image Trigger Control Values (Method 2) */
#define UVC_STILL_TRIGGER_NORMAL              0x00
#define UVC_STILL_TRIGGER_TRANSMIT            0x01
#define UVC_STILL_TRIGGER_TRANSMIT_BULK       0x02
#define UVC_STILL_TRIGGER_ABORT               0x03

/* Processing Unit (PU ID = 0x03) Control Selectors */
#define UVC_PU_BACKLIGHT_COMPENSATION_CONTROL       0x01
#define UVC_PU_BRIGHTNESS_CONTROL                   0x02
#define UVC_PU_CONTRAST_CONTROL                     0x03
#define UVC_PU_GAIN_CONTROL                         0x04
#define UVC_PU_POWER_LINE_FREQUENCY_CONTROL         0x05
#define UVC_PU_HUE_CONTROL                          0x06
#define UVC_PU_SATURATION_CONTROL                   0x07
#define UVC_PU_SHARPNESS_CONTROL                    0x08
#define UVC_PU_GAMMA_CONTROL                        0x09
#define UVC_PU_WHITE_BALANCE_TEMPERATURE_CONTROL    0x0A
#define UVC_PU_WHITE_BALANCE_TEMPERATURE_AUTO_CONTROL 0x0B

/* ============================================================================
 * Insta360 Vendor Extension Unit (XU 6) Selectors
 * GUID: {FAF1672D-B71B-4793-8C91-7B1C9B7F95F8}
 * ============================================================================ */

#define INSTA360_XU6_SEL_COMPOSITE_STATE 0x01
#define INSTA360_XU6_SEL_PRESET          0x02
#define INSTA360_XU6_SEL_CONFIG_BLOB_A   0x03
#define INSTA360_XU6_SEL_CONFIG_BLOB_B   0x04
#define INSTA360_XU6_SEL_MODE_STRING     0x0A
#define INSTA360_XU6_SEL_STATUS          0x0B
#define INSTA360_XU6_SEL_SERIAL_NUMBER   0x0C
#define INSTA360_XU6_SEL_IDENTIFIER      0x0D
#define INSTA360_XU6_SEL_TONE_CURVE      0x10
#define INSTA360_XU6_SEL_USB_MODE_SWITCH 0x11  /**< 0=uvc, 1=photo, 2=msc, 3=simple */

/* ============================================================================
 * UVC Payload Header Bitfields (USB Video Class 1.0/1.1 Specification)
 * ============================================================================ */

#define UVC_STREAM_EOH                  (1U << 7) /**< End of Header */
#define UVC_STREAM_ERR                  (1U << 6) /**< Error bit in frame */
#define UVC_STREAM_STI                  (1U << 5) /**< Still Image bit */
#define UVC_STREAM_RES                  (1U << 4) /**< Reserved */
#define UVC_STREAM_SCR                  (1U << 3) /**< Source Clock Reference present (6 bytes) */
#define UVC_STREAM_PTS                  (1U << 2) /**< Presentation Time Stamp present (4 bytes) */
#define UVC_STREAM_EOF                  (1U << 1) /**< End of Frame */
#define UVC_STREAM_FID                  (1U << 0) /**< Frame ID (toggles 0/1 on frame boundary) */

/* ============================================================================
 * Insta360 Air Supported Formats & Frame Descriptors
 * ============================================================================ */

#define INSTA360_AIR_FMT_INDEX_MJPEG    0x01
#define INSTA360_AIR_FMT_INDEX_H264     0x02

/* MJPEG Frame Indices (Format Index 1) */
#define INSTA360_AIR_MJPEG_FRAME_1472x736   0x01
#define INSTA360_AIR_MJPEG_FRAME_2176x1088  0x02
#define INSTA360_AIR_MJPEG_FRAME_3008x1504  0x03

/* H.264 Frame Indices (Format Index 2) */
#define INSTA360_AIR_H264_FRAME_1920x960    0x01
#define INSTA360_AIR_H264_FRAME_2560x1280   0x02

/* Still Image Size Pattern Indices */
#define INSTA360_AIR_STILL_SIZE_3008x1504   0x01
#define INSTA360_AIR_STILL_SIZE_1920x1080   0x02
#define INSTA360_AIR_STILL_SIZE_1280x720    0x03
#define INSTA360_AIR_STILL_SIZE_640x480     0x04

/** 30.00 FPS frame interval in 100ns units (333,333 * 100ns = 33.3333ms) */
#define INSTA360_AIR_FRAME_INTERVAL_30FPS   0x00051615U

/** Default Max Video Frame Buffer Size reported by descriptors (1 MiB) */
#define INSTA360_AIR_MAX_FRAME_BUFFER_SIZE  0x00100000U

/* ============================================================================
 * Wire Structures (Packed Little-Endian on Wire)
 * ============================================================================ */

#pragma pack(push, 1)

/**
 * UVC 1.0 Video Probe and Commit Control Structure (26 bytes)
 */
typedef struct {
    uint16_t bmHint;                   /**< Bitfield indicating fields to keep fixed */
    uint8_t  bFormatIndex;             /**< Video format index (1=MJPEG, 2=H264) */
    uint8_t  bFrameIndex;              /**< Video frame index */
    uint32_t dwFrameInterval;          /**< Frame interval in 100ns units (0x00051615 = 30fps) */
    uint16_t wKeyFrameRate;            /**< Keyframe rate in key-frame per video-frame units */
    uint16_t wPFrameRate;              /**< PFrame rate in PFrame/key-frame units */
    uint16_t wCompQuality;             /**< Compression quality control (1..10000) */
    uint16_t wCompWindowSize;          /**< Window size for average bit rate control */
    uint16_t wDelay;                   /**< Internal video streaming interface latency in ms */
    uint32_t dwMaxVideoFrameSize;      /**< Maximum video frame or codec-specific segment size in bytes */
    uint32_t dwMaxPayloadTransferSize; /**< Max bytes device can transmit/receive in a single payload transfer */
} uvc_streaming_control_t;

/**
 * UVC Still Probe and Commit Control Structure (11 bytes)
 */
typedef struct {
    uint8_t  bFormatIndex;             /**< Video format index */
    uint8_t  bFrameIndex;              /**< Still image size pattern index (1..4) */
    uint8_t  bCompressionIndex;        /**< Compression pattern index (1) */
    uint32_t dwMaxVideoFrameSize;      /**< Maximum still image size in bytes */
    uint32_t dwMaxPayloadTransferSize; /**< Maximum payload transfer size */
} uvc_still_control_t;

/**
 * Ambarella Simple Vendor Class CS 4 File Upload Arm Structure (137 bytes)
 */
typedef struct {
    uint32_t total_size;
    uint32_t written_size;
    uint8_t  state;                    /**< 1 = arm upload, 2 = completed, 0x70 = size err, 0x71 = write err */
    char     path[128];                /**< Absolute target path on camera (e.g. "A:\\probe.txt") */
} insta360_simple_file_upload_t;

/**
 * Ambarella Simple Vendor Class CS 5 File Download Arm Structure (225 bytes)
 */
typedef struct {
    uint8_t  reserved[8];
    uint8_t  state;                    /**< 1 = arm read, 0x70 = state err, 0x71 = open err, 0x72 = path len err */
    char     path[216];                /**< Absolute source path on camera (e.g. "A:\\factory.log") */
} insta360_simple_file_download_t;

#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif /* INSTA360_AIR_PROTOCOL_H */
