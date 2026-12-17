#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "insta360_air.h"

/* ============================================================================
 * Mock Insta360 Air USB Hardware Transport
 * Simulates the Arashi Vision Insta360 Air (VID 0x2E1A, PID 0x1000)
 * UVC VideoControl (Interface 0), VideoStreaming (Interface 1),
 * Processing Unit 3, Extension Unit 6, and Bulk IN Endpoint 0x81.
 * ============================================================================ */

typedef struct {
    /* Processing Unit 3 simulated registers */
    int16_t  brightness;
    uint16_t contrast;
    int16_t  hue;
    uint16_t saturation;
    uint16_t sharpness;
    uint16_t gamma;
    uint16_t wb_temp;
    uint8_t  wb_auto;
    uint16_t backlight;
    uint8_t  powerline;

    /* Extension Unit 6 simulated state */
    char     serial[32];
    char     mode_str[32];
    uint8_t  usb_mode;

    /* UVC VideoStreaming Probe/Commit state */
    uint8_t  vs_probe_buf[26];
    uint8_t  vs_commit_buf[26];
    bool     stream_committed;

    /* UVC Still Probe/Commit/Trigger state */
    uint8_t  vs_still_probe_buf[11];
    uint8_t  vs_still_commit_buf[11];
    bool     still_triggered;

    /* Synthetic MJPEG stream generator state */
    uint8_t *sample_jpeg;
    size_t   sample_jpeg_len;
    uint8_t  current_fid;
    uint32_t current_pts;
    uint32_t frames_emitted;
} mock_insta360_air_hw_t;

static void mock_hw_init(mock_insta360_air_hw_t *hw) {
    memset(hw, 0, sizeof(*hw));
    hw->brightness = 0;
    hw->contrast   = 32;
    hw->hue        = 0;
    hw->saturation = 64;
    hw->sharpness  = 50;
    hw->gamma      = 100;
    hw->wb_temp    = 4500;
    hw->wb_auto    = 1;
    hw->backlight  = 1;
    hw->powerline  = 2; /* 60Hz */

    snprintf(hw->serial, sizeof(hw->serial), "IAIR20170423XYZ");
    snprintf(hw->mode_str, sizeof(hw->mode_str), "uvc_dual_fisheye");
    hw->usb_mode = INSTA360_AIR_USB_MODE_UVC;
    hw->current_pts = 144000000U;
}

static int mock_control_transfer(void *impl, uint8_t bmRequestType, uint8_t bRequest,
                                 uint16_t wValue, uint16_t wIndex,
                                 uint8_t *data, uint16_t wLength, uint32_t timeout_ms) {
    (void)timeout_ms;
    mock_insta360_air_hw_t *hw = (mock_insta360_air_hw_t *)impl;
    if (!hw || !data) return INSTA360_AIR_ERR_INVALID_ARG;

    uint8_t iface    = (uint8_t)(wIndex & 0xFF);
    uint8_t unit_id  = (uint8_t)((wIndex >> 8) & 0xFF);
    uint8_t selector = (uint8_t)((wValue >> 8) & 0xFF);

    /* VideoControl Interface (0x00) */
    if (iface == INSTA360_AIR_IFACE_VC) {
        /* Processing Unit (ID 0x03) */
        if (unit_id == INSTA360_AIR_UNIT_PROCESSING) {
            if (bRequest == UVC_GET_INFO && wLength >= 1) {
                data[0] = 0x03; /* Supports GET and SET */
                return 1;
            }
            if (selector == UVC_PU_BRIGHTNESS_CONTROL && wLength == 2) {
                if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR) {
                    hw->brightness = (int16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
                    return 2;
                }
                int16_t val = 0;
                if (bRequest == UVC_GET_CUR) val = hw->brightness;
                else if (bRequest == UVC_GET_MIN) val = -64;
                else if (bRequest == UVC_GET_MAX) val = 64;
                else if (bRequest == UVC_GET_RES) val = 1;
                else if (bRequest == UVC_GET_DEF) val = 0;
                else return INSTA360_AIR_ERR_PROTOCOL;
                data[0] = (uint8_t)(val & 0xFF);
                data[1] = (uint8_t)((val >> 8) & 0xFF);
                return 2;
            }
            if (selector == UVC_PU_CONTRAST_CONTROL && wLength == 2) {
                if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR) {
                    hw->contrast = (uint16_t)data[0] | ((uint16_t)data[1] << 8);
                    return 2;
                }
                uint16_t val = (bRequest == UVC_GET_CUR) ? hw->contrast :
                               (bRequest == UVC_GET_MIN) ? 0 :
                               (bRequest == UVC_GET_MAX) ? 100 :
                               (bRequest == UVC_GET_RES) ? 1 : 32;
                data[0] = (uint8_t)(val & 0xFF);
                data[1] = (uint8_t)((val >> 8) & 0xFF);
                return 2;
            }
            if (selector == UVC_PU_WHITE_BALANCE_TEMPERATURE_AUTO_CONTROL && wLength == 1) {
                if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR) {
                    hw->wb_auto = data[0];
                    return 1;
                }
                data[0] = (bRequest == UVC_GET_CUR) ? hw->wb_auto : 1;
                return 1;
            }
        }

        /* Insta360 Extension Unit 6 ({FAF1672D-B71B-4793-8C91-7B1C9B7F95F8}) */
        if (unit_id == INSTA360_AIR_UNIT_XU_6) {
            if (selector == INSTA360_XU6_SEL_SERIAL_NUMBER) {
                if (bRequest == UVC_GET_LEN && wLength == 2) {
                    data[0] = 0x20;
                    data[1] = 0x00;
                    return 2;
                }
                if (bRequest == UVC_GET_CUR && wLength >= 16) {
                    memset(data, 0, wLength);
                    memcpy(data, hw->serial, strlen(hw->serial));
                    return wLength;
                }
            }
            if (selector == INSTA360_XU6_SEL_MODE_STRING) {
                if (bRequest == UVC_GET_CUR) {
                    memset(data, 0, wLength);
                    memcpy(data, hw->mode_str, strlen(hw->mode_str));
                    return wLength;
                }
            }
            if (selector == INSTA360_XU6_SEL_USB_MODE_SWITCH) {
                if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR && wLength == 1) {
                    hw->usb_mode = data[0];
                    return 1;
                }
            }
        }
    }

    /* VideoStreaming Interface (0x01) */
    if (iface == INSTA360_AIR_IFACE_VS) {
        if (selector == UVC_VS_PROBE_CONTROL && wLength == 26) {
            if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR) {
                memcpy(hw->vs_probe_buf, data, 26);
                /* Populate simulated device max payload transfer size (32 KiB) */
                hw->vs_probe_buf[22] = 0x00;
                hw->vs_probe_buf[23] = 0x80;
                hw->vs_probe_buf[24] = 0x00;
                hw->vs_probe_buf[25] = 0x00;
                return 26;
            }
            if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_GET && bRequest == UVC_GET_CUR) {
                memcpy(data, hw->vs_probe_buf, 26);
                return 26;
            }
        }
        if (selector == UVC_VS_COMMIT_CONTROL && wLength == 26) {
            if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR) {
                memcpy(hw->vs_commit_buf, data, 26);
                hw->stream_committed = true;
                return 26;
            }
        }
        if (selector == UVC_VS_STILL_PROBE_CONTROL && wLength == 11) {
            if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR) {
                memcpy(hw->vs_still_probe_buf, data, 11);
                return 11;
            }
            if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_GET && bRequest == UVC_GET_CUR) {
                memcpy(data, hw->vs_still_probe_buf, 11);
                return 11;
            }
        }
        if (selector == UVC_VS_STILL_COMMIT_CONTROL && wLength == 11) {
            if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR) {
                memcpy(hw->vs_still_commit_buf, data, 11);
                return 11;
            }
        }
        if (selector == UVC_VS_STILL_IMAGE_TRIGGER_CONTROL && wLength == 1) {
            if (bmRequestType == UVC_REQ_TYPE_CLASS_INTERFACE_SET && bRequest == UVC_SET_CUR) {
                if (data[0] == UVC_STILL_TRIGGER_TRANSMIT) {
                    hw->still_triggered = true;
                }
                return 1;
            }
        }
    }

    return INSTA360_AIR_ERR_PROTOCOL;
}

static int mock_bulk_transfer(void *impl, uint8_t endpoint, uint8_t *data, int length,
                              int *transferred, uint32_t timeout_ms) {
    (void)timeout_ms;
    mock_insta360_air_hw_t *hw = (mock_insta360_air_hw_t *)impl;
    if (!hw || endpoint != INSTA360_AIR_EP_VS_BULK_IN || !data || length < 16) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    if (!hw->stream_committed || !hw->sample_jpeg || hw->sample_jpeg_len == 0) {
        if (transferred) *transferred = 0;
        return INSTA360_AIR_ERR_TIMEOUT;
    }

    /* Emit a 12-byte UVC payload header + complete synthetic JPEG frame */
    size_t total_needed = 12 + hw->sample_jpeg_len;
    if ((size_t)length < total_needed) {
        return INSTA360_AIR_ERR_NO_MEM;
    }

    uint8_t bfh = UVC_STREAM_EOH | UVC_STREAM_EOF | UVC_STREAM_PTS | UVC_STREAM_SCR | (hw->current_fid & 1);
    if (hw->still_triggered) {
        bfh |= UVC_STREAM_STI;
        hw->still_triggered = false;
    }

    data[0] = 12; /* Header length */
    data[1] = bfh;
    /* PTS (4 bytes LE) */
    data[2] = (uint8_t)(hw->current_pts & 0xFF);
    data[3] = (uint8_t)((hw->current_pts >> 8) & 0xFF);
    data[4] = (uint8_t)((hw->current_pts >> 16) & 0xFF);
    data[5] = (uint8_t)((hw->current_pts >> 24) & 0xFF);
    /* SCR STC (4 bytes LE) + SOF (2 bytes LE) */
    data[6]  = data[2];
    data[7]  = data[3];
    data[8]  = data[4];
    data[9]  = data[5];
    data[10] = (uint8_t)(hw->frames_emitted & 0xFF);
    data[11] = (uint8_t)((hw->frames_emitted >> 8) & 0xFF);

    memcpy(data + 12, hw->sample_jpeg, hw->sample_jpeg_len);
    if (transferred) *transferred = (int)total_needed;

    hw->current_fid ^= 1;
    hw->current_pts += 4800000U; /* 144MHz / 30fps */
    hw->frames_emitted++;
    return INSTA360_AIR_OK;
}

static int mock_clear_halt(void *impl, uint8_t endpoint) {
    (void)impl;
    (void)endpoint;
    return INSTA360_AIR_OK;
}

/* ============================================================================
 * Unit Tests
 * ============================================================================ */

static void test_presets_and_wire_structs(void) {
    printf("[TEST] Verifying UVC wire struct sizes and stream presets...\n");
    assert(sizeof(uvc_streaming_control_t) == 26);
    assert(sizeof(uvc_still_control_t) == 11);
    assert(sizeof(insta360_simple_file_upload_t) == 137);
    assert(sizeof(insta360_simple_file_download_t) == 225);

    insta360_air_stream_config_t cfg;
    assert(insta360_air_get_preset_config(INSTA360_AIR_MODE_MJPEG_3008x1504_30FPS, &cfg) == INSTA360_AIR_OK);
    assert(cfg.codec == INSTA360_AIR_CODEC_MJPEG);
    assert(cfg.format_index == 1);
    assert(cfg.frame_index == 3);
    assert(cfg.width == 3008 && cfg.height == 1504);
    assert(cfg.frame_interval_100ns == 0x00051615U);

    assert(insta360_air_get_preset_config(INSTA360_AIR_MODE_H264_2560x1280_30FPS, &cfg) == INSTA360_AIR_OK);
    assert(cfg.codec == INSTA360_AIR_CODEC_H264);
    assert(cfg.format_index == 2);
    assert(cfg.frame_index == 2);
    assert(cfg.width == 2560 && cfg.height == 1280);
}

static void test_pu_and_xu_controls(void) {
    printf("[TEST] Verifying UVC Processing Unit (PU 3) and Insta360 Extension Unit (XU 6) controls...\n");
    mock_insta360_air_hw_t hw;
    mock_hw_init(&hw);

    insta360_air_transport_t tp = {
        .impl             = &hw,
        .control_transfer = mock_control_transfer,
        .bulk_transfer    = mock_bulk_transfer,
        .clear_halt       = mock_clear_halt,
        .close            = NULL
    };

    insta360_air_dev_t *dev = NULL;
    assert(insta360_air_open_with_transport(&tp, NULL, &dev) == INSTA360_AIR_OK);

    /* Test signed 16-bit Brightness control */
    insta360_air_control_range_t range;
    assert(insta360_air_get_pu_control(dev, INSTA360_AIR_CTRL_BRIGHTNESS, &range) == INSTA360_AIR_OK);
    assert(range.current == 0);
    assert(range.min == -64 && range.max == 64 && range.step == 1);

    assert(insta360_air_set_pu_control(dev, INSTA360_AIR_CTRL_BRIGHTNESS, -25) == INSTA360_AIR_OK);
    assert(insta360_air_get_pu_control(dev, INSTA360_AIR_CTRL_BRIGHTNESS, &range) == INSTA360_AIR_OK);
    assert(range.current == -25);

    /* Test unsigned 16-bit Contrast control */
    assert(insta360_air_set_pu_control(dev, INSTA360_AIR_CTRL_CONTRAST, 75) == INSTA360_AIR_OK);
    assert(insta360_air_get_pu_control(dev, INSTA360_AIR_CTRL_CONTRAST, &range) == INSTA360_AIR_OK);
    assert(range.current == 75);

    /* Test 1-byte WB Auto control */
    assert(insta360_air_set_pu_control(dev, INSTA360_AIR_CTRL_WB_TEMPERATURE_AUTO, 0) == INSTA360_AIR_OK);
    assert(hw.wb_auto == 0);

    /* Test Extension Unit 6 serial & mode string queries */
    char serial[64] = {0};
    assert(insta360_air_xu_get_serial(dev, serial, sizeof(serial)) == INSTA360_AIR_OK);
    assert(strcmp(serial, "IAIR20170423XYZ") == 0);

    char mode_str[64] = {0};
    assert(insta360_air_xu_get_mode_string(dev, mode_str, sizeof(mode_str)) == INSTA360_AIR_OK);
    assert(strcmp(mode_str, "uvc_dual_fisheye") == 0);

    /* Test Extension Unit 6 USB mode switch & bounds guard */
    assert(insta360_air_xu_set_usb_mode(dev, INSTA360_AIR_USB_MODE_SIMPLE) == INSTA360_AIR_OK);
    assert(hw.usb_mode == INSTA360_AIR_USB_MODE_SIMPLE);
    assert(insta360_air_xu_set_usb_mode(dev, (insta360_air_usb_mode_t)5) == INSTA360_AIR_ERR_INVALID_ARG);

    insta360_air_close(dev);
}

typedef struct {
    int                  count;
    int                  still_count;
    uint32_t             last_pts;
    size_t               last_size;
    bool                 last_keyframe;
    bool                 last_corrupted;
} demux_test_capture_t;

static void on_test_demux_frame(const insta360_air_frame_t *frame, void *user_data) {
    demux_test_capture_t *cap = (demux_test_capture_t *)user_data;
    cap->count++;
    if (frame->is_still_image) cap->still_count++;
    cap->last_pts       = frame->pts;
    cap->last_size      = frame->size;
    cap->last_keyframe  = frame->is_keyframe;
    cap->last_corrupted = frame->corrupted;
}

static void test_uvc_demuxer_multi_packet_and_512_sliced(void) {
    printf("[TEST] Verifying UVC Bulk payload demuxer (FID toggling, EOF, PTS/SCR, 512B max-packet slicing, H.264 IDR)...\n");

    insta360_air_stream_config_t cfg;
    insta360_air_get_preset_config(INSTA360_AIR_MODE_MJPEG_1472x736_30FPS, &cfg);

    demux_test_capture_t cap;
    memset(&cap, 0, sizeof(cap));

    insta360_air_demuxer_t *demux = NULL;
    assert(insta360_air_demuxer_create(&cfg, on_test_demux_frame, &cap, &demux) == INSTA360_AIR_OK);

    /* 1. Multi-packet MJPEG frame split across two 512-byte sliced USB bulk packets */
    uint8_t bulk_buf[700];
    memset(bulk_buf, 0xAA, sizeof(bulk_buf));

    /* First 512-byte slice: 12-byte UVC header (FID=0, PTS=0x11223344) + JPEG SOI FF D8 ... */
    bulk_buf[0] = 12;
    bulk_buf[1] = UVC_STREAM_EOH | UVC_STREAM_PTS | UVC_STREAM_SCR | 0; /* FID = 0 */
    bulk_buf[2] = 0x44; bulk_buf[3] = 0x33; bulk_buf[4] = 0x22; bulk_buf[5] = 0x11;
    bulk_buf[6] = 0x01; bulk_buf[7] = 0x02; bulk_buf[8] = 0x03; bulk_buf[9] = 0x04;
    bulk_buf[10] = 0x10; bulk_buf[11] = 0x00;
    bulk_buf[12] = 0xFF; bulk_buf[13] = 0xD8; /* JPEG SOI */

    /* Second slice at offset 512: 2-byte UVC header (FID=0, EOF=1) + remaining payload */
    bulk_buf[512] = 2;
    bulk_buf[513] = UVC_STREAM_EOH | UVC_STREAM_EOF | 0; /* FID = 0, EOF = 1 */
    bulk_buf[698] = 0xFF; bulk_buf[699] = 0xD9; /* JPEG EOI */

    assert(insta360_air_demuxer_push(demux, bulk_buf, sizeof(bulk_buf)) == INSTA360_AIR_OK);
    assert(cap.count == 1);
    assert(cap.last_pts == 0x11223344U);
    assert(cap.last_size == (512 - 12) + (700 - 512 - 2));
    assert(!cap.last_corrupted);

    /* 2. Test FID toggle flush when previous frame missed EOF */
    uint8_t pkt_no_eof[64] = {2, UVC_STREAM_EOH | 1, 0xFF, 0xD8, 0x00, 0x00}; /* FID = 1, no EOF */
    assert(insta360_air_demuxer_push(demux, pkt_no_eof, sizeof(pkt_no_eof)) == INSTA360_AIR_OK);
    assert(cap.count == 1); /* Still waiting for EOF or FID toggle */

    uint8_t pkt_next_fid[64] = {2, UVC_STREAM_EOH | UVC_STREAM_EOF | 0, 0xFF, 0xD8, 0xFF, 0xD9}; /* FID = 0 */
    assert(insta360_air_demuxer_push(demux, pkt_next_fid, sizeof(pkt_next_fid)) == INSTA360_AIR_OK);
    assert(cap.count == 3); /* Flushed FID=1 frame AND completed FID=0 frame */

    insta360_air_demuxer_destroy(demux);

    /* 3. Test H.264 keyframe detection (Annex-B SPS + IDR NAL) */
    insta360_air_get_preset_config(INSTA360_AIR_MODE_H264_2560x1280_30FPS, &cfg);
    memset(&cap, 0, sizeof(cap));
    assert(insta360_air_demuxer_create(&cfg, on_test_demux_frame, &cap, &demux) == INSTA360_AIR_OK);

    uint8_t h264_idr_pkt[] = {
        2, UVC_STREAM_EOH | UVC_STREAM_EOF | 0,
        0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x1F, /* SPS (NAL type 7) */
        0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x21  /* IDR (NAL type 5) */
    };
    assert(insta360_air_demuxer_push(demux, h264_idr_pkt, sizeof(h264_idr_pkt)) == INSTA360_AIR_OK);
    assert(cap.count == 1);
    assert(cap.last_keyframe == true);

    uint8_t h264_pframe_pkt[] = {
        2, UVC_STREAM_EOH | UVC_STREAM_EOF | 1,
        0x00, 0x00, 0x00, 0x01, 0x41, 0x9A, 0x22, 0x11  /* Non-IDR slice (NAL type 1) */
    };
    assert(insta360_air_demuxer_push(demux, h264_pframe_pkt, sizeof(h264_pframe_pkt)) == INSTA360_AIR_OK);
    assert(cap.count == 2);
    assert(cap.last_keyframe == false);

    insta360_air_demuxer_destroy(demux);
}

static void test_stitcher_and_mjpeg_pipeline(void) {
    printf("[TEST] Verifying Dual-Fisheye to Equirectangular stitcher, JPEG codec, and live stream loop...\n");

    const uint16_t W = 320;
    const uint16_t H = 160;
    uint8_t *synthetic_dual_fisheye = (uint8_t *)malloc((size_t)W * H * 3);
    uint8_t *decoded_rgb            = (uint8_t *)malloc((size_t)W * H * 3);
    uint8_t *equirect_rgb           = (uint8_t *)malloc((size_t)W * H * 3);
    assert(synthetic_dual_fisheye && decoded_rgb && equirect_rgb);

    /* Paint distinct color patterns on left fisheye (Front: Red/Green) and right fisheye (Back: Blue/Cyan) */
    for (uint16_t y = 0; y < H; ++y) {
        for (uint16_t x = 0; x < W; ++x) {
            uint8_t *p = synthetic_dual_fisheye + ((size_t)y * W + x) * 3;
            if (x < W / 2) {
                p[0] = 220;
                p[1] = (uint8_t)((y * 255) / H);
                p[2] = 30;
            } else {
                p[0] = 30;
                p[1] = (uint8_t)((y * 255) / H);
                p[2] = 230;
            }
        }
    }

    const char *tmp_jpeg = "/tmp/insta360_air_test_fisheye.jpg";
    assert(insta360_air_encode_jpeg_file(tmp_jpeg, synthetic_dual_fisheye, W, H, 95) == INSTA360_AIR_OK);

    FILE *fp = fopen(tmp_jpeg, "rb");
    assert(fp != NULL);
    fseek(fp, 0, SEEK_END);
    long jpeg_len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    assert(jpeg_len > 100);
    uint8_t *jpeg_bytes = (uint8_t *)malloc((size_t)jpeg_len);
    assert(fread(jpeg_bytes, 1, (size_t)jpeg_len, fp) == (size_t)jpeg_len);
    fclose(fp);

    /* Decode back to RGB24 */
    assert(insta360_air_decode_mjpeg_rgb24(jpeg_bytes, (size_t)jpeg_len, decoded_rgb, W, H) == INSTA360_AIR_OK);

    /* Run Dual-Fisheye to Equirectangular Stitcher */
    insta360_air_stitcher_t *stitcher = NULL;
    assert(insta360_air_stitcher_create(W, H, W, H, NULL, &stitcher) == INSTA360_AIR_OK);
    assert(insta360_air_stitcher_process_rgb24(stitcher, decoded_rgb, equirect_rgb) == INSTA360_AIR_OK);

    /* Verify both front and back hemispheres mapped non-black pixels into the equirectangular projection */
    const uint8_t *left_hemi_px  = equirect_rgb + ((size_t)(H / 2) * W + (W / 4)) * 3;
    const uint8_t *right_hemi_px = equirect_rgb + ((size_t)(H / 2) * W + (3 * W / 4)) * 3;
    assert(left_hemi_px[2] > 150);  /* Back lens (blue dominant) */
    assert(right_hemi_px[0] > 150); /* Front lens (red dominant) */

    /* Verify PGM export */
    assert(insta360_air_stitcher_export_pgm_maps(stitcher,
                                                 "/tmp/insta360_test_x.pgm",
                                                 "/tmp/insta360_test_y.pgm") == INSTA360_AIR_OK);
    insta360_air_stitcher_destroy(stitcher);

    /* Verify Direct Dual-Fisheye to Steerable Virtual Pinhole Camera (yaw=0 -> Back lens, yaw=180 -> Front lens) */
    const uint16_t VW = 200;
    const uint16_t VH = 120;
    uint8_t *vcam_rgb = (uint8_t *)malloc((size_t)VW * VH * 3);
    assert(vcam_rgb != NULL);

    insta360_air_virtual_view_t view;
    insta360_air_virtual_view_default(&view);
    view.yaw_deg  = 0.0f;
    view.hfov_deg = 90.0f;

    insta360_air_virtual_cam_t *vcam = NULL;
    assert(insta360_air_virtual_cam_create(W, H, VW, VH, NULL, &view, &vcam) == INSTA360_AIR_OK);
    assert(insta360_air_virtual_cam_process_rgb24(vcam, decoded_rgb, vcam_rgb) == INSTA360_AIR_OK);

    /* At yaw=0 (looking along +Z into Back fisheye lens), center pixel should be Blue-dominant */
    const uint8_t *center_back_px = vcam_rgb + ((size_t)(VH / 2) * VW + (VW / 2)) * 3;
    assert(center_back_px[2] > 150 && center_back_px[0] < 80);

    /* Steer virtual camera 180 degrees to face Front fisheye lens (-Z) */
    view.yaw_deg = 180.0f;
    assert(insta360_air_virtual_cam_set_view(vcam, &view) == INSTA360_AIR_OK);
    assert(insta360_air_virtual_cam_process_rgb24(vcam, decoded_rgb, vcam_rgb) == INSTA360_AIR_OK);

    /* At yaw=180 (looking along -Z into Front fisheye lens), center pixel should be Red-dominant */
    const uint8_t *center_front_px = vcam_rgb + ((size_t)(VH / 2) * VW + (VW / 2)) * 3;
    assert(center_front_px[0] > 150 && center_front_px[2] < 80);

    insta360_air_virtual_cam_destroy(vcam);
    free(vcam_rgb);

    /* Test end-to-end streaming thread + still image capture with mock hardware */
    mock_insta360_air_hw_t hw;
    mock_hw_init(&hw);
    hw.sample_jpeg     = jpeg_bytes;
    hw.sample_jpeg_len = (size_t)jpeg_len;

    insta360_air_transport_t tp = {
        .impl             = &hw,
        .control_transfer = mock_control_transfer,
        .bulk_transfer    = mock_bulk_transfer,
        .clear_halt       = mock_clear_halt,
        .close            = NULL
    };

    insta360_air_dev_t *dev = NULL;
    assert(insta360_air_open_with_transport(&tp, NULL, &dev) == INSTA360_AIR_OK);

    insta360_air_stream_config_t stream_cfg = {
        .codec                = INSTA360_AIR_CODEC_MJPEG,
        .format_index         = INSTA360_AIR_FMT_INDEX_MJPEG,
        .frame_index          = INSTA360_AIR_MJPEG_FRAME_1472x736,
        .width                = W,
        .height               = H,
        .fps                  = 30,
        .frame_interval_100ns = INSTA360_AIR_FRAME_INTERVAL_30FPS,
        .max_frame_size       = 262144
    };

    demux_test_capture_t stream_cap;
    memset(&stream_cap, 0, sizeof(stream_cap));

    assert(insta360_air_start_stream(dev, &stream_cfg, on_test_demux_frame, &stream_cap) == INSTA360_AIR_OK);
    assert(insta360_air_trigger_still_capture(dev, INSTA360_AIR_STILL_SIZE_3008x1504) == INSTA360_AIR_OK);

    /* Wait until at least 5 frames (including the triggered still frame) are received */
    for (int i = 0; i < 100 && stream_cap.count < 5; ++i) {
        usleep(5000);
    }

    assert(insta360_air_stop_stream(dev) == INSTA360_AIR_OK);
    assert(stream_cap.count >= 5);
    assert(stream_cap.still_count >= 1);

    insta360_air_stream_stats_t stats;
    assert(insta360_air_get_stream_stats(dev, &stats) == INSTA360_AIR_OK);
    assert(stats.frames_completed >= 5);
    assert(stats.frames_corrupted == 0);
    assert(stats.still_images_completed >= 1);

    insta360_air_close(dev);
    free(jpeg_bytes);
    free(synthetic_dual_fisheye);
    free(decoded_rgb);
    free(equirect_rgb);
    unlink(tmp_jpeg);
    unlink("/tmp/insta360_test_x.pgm");
    unlink("/tmp/insta360_test_y.pgm");
}

int main(void) {
    printf("=== Running Insta360 Air Portable USB Driver Test Suite ===\n");
    test_presets_and_wire_structs();
    test_pu_and_xu_controls();
    test_uvc_demuxer_multi_packet_and_512_sliced();
    test_stitcher_and_mjpeg_pipeline();
    printf("=== ALL TESTS PASSED ===\n");
    return 0;
}
