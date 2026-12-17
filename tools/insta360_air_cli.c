#include <getopt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "insta360_air.h"

static volatile sig_atomic_t g_stop_requested = 0;

static void handle_sigint(int sig) {
    (void)sig;
    g_stop_requested = 1;
}

static const char *usb_mode_name(insta360_air_usb_mode_t mode) {
    switch (mode) {
        case INSTA360_AIR_USB_MODE_UVC:    return "UVC (Dual-Fisheye Video)";
        case INSTA360_AIR_USB_MODE_PHOTO:  return "Photo";
        case INSTA360_AIR_USB_MODE_MSC:    return "MSC (Mass Storage)";
        case INSTA360_AIR_USB_MODE_SIMPLE: return "Simple (Ambarella Vendor)";
        default:                           return "Unknown";
    }
}

static void print_usage(const char *prog) {
    printf("Usage: %s <command> [options]\n\n", prog);
    printf("Portable user-space USB driver & CLI for the Insta360 Air 360 camera.\n\n");
    printf("Commands:\n");
    printf("  list                          Enumerate connected Insta360 Air USB devices\n");
    printf("  info   [-d idx]               Query device descriptors, UVC PU controls, and XU identity\n");
    printf("  ctrl   [-d idx] <name> [val]  Get or set a Processing Unit control:\n");
    printf("                                  brightness, contrast, hue, saturation, sharpness,\n");
    printf("                                  gamma, wb_temp, wb_auto, backlight, powerline\n");
    printf("  mode   [-d idx] <0..3>        Switch USB mode via XU 6 selector 17 (0=uvc, 1=photo, 2=msc, 3=simple)\n");
    printf("  stream [options]              Stream live video (raw, equirectangular --stitch, or steerable --virtual-view)\n");
    printf("  snap   [-d idx] -o <file.jpg> Capture a still frame (raw, --stitch, or --virtual-view)\n");
    printf("  stitch -i <in.jpg> -o <out.jpg> [-w width] [-h height] [--export-pgm <prefix>]\n");
    printf("                                Stitch a dual-fisheye JPEG image into equirectangular projection\n");
    printf("  view   -i <in.jpg> -o <out.jpg> [--yaw deg] [--pitch deg] [--roll deg] [--fov deg] [-w width] [-h height]\n");
    printf("                                Render a direct rectilinear virtual camera view from a dual-fisheye JPEG\n\n");
    printf("Stream / Snap / Virtual View Options:\n");
    printf("  -d, --device <index>          Device index (default: 0)\n");
    printf("  -p, --preset <name>           Stream preset:\n");
    printf("                                  mjpeg_3008 (3008x1504@30, default, highest spatial detail)\n");
    printf("                                  mjpeg_2176 (2176x1088@30)\n");
    printf("                                  mjpeg_1472 (1472x736@30)\n");
    printf("                                  h264_2560  (2560x1280@30)\n");
    printf("                                  h264_1920  (1920x960@30)\n");
    printf("  -n, --frames <count>          Stop after capturing N frames (0 = continuous)\n");
    printf("  -o, --output <path>           Write raw stream or snapshot to file (use '-' for stdout)\n");
    printf("  -s, --stitch                  Enable real-time Dual-Fisheye to Equirectangular stitching\n");
    printf("  -V, --virtual-view            Enable direct Dual-Fisheye to Rectilinear Virtual Pinhole Camera\n");
    printf("      --yaw <deg>               Virtual view horizontal pan angle (-180..180, default: 0)\n");
    printf("      --pitch <deg>             Virtual view vertical tilt angle (-90..90, default: 0)\n");
    printf("      --roll <deg>              Virtual view camera roll angle (-180..180, default: 0)\n");
    printf("      --fov <deg>               Virtual view horizontal FOV in degrees (10..160, default: 90)\n");
    printf("  -w, --width <px>              Virtual view output width (default: 1280)\n");
    printf("  -h, --height <px>             Virtual view output height (default: 720)\n");
    printf("  -v, --v4l2 <dev_path>         Output RGB24 frames to a V4L2 loopback device (e.g. /dev/video2)\n");
}

static bool parse_pu_control_name(const char *name, insta360_air_pu_control_t *out_ctrl) {
    if (strcmp(name, "brightness") == 0) { *out_ctrl = INSTA360_AIR_CTRL_BRIGHTNESS; return true; }
    if (strcmp(name, "contrast") == 0)   { *out_ctrl = INSTA360_AIR_CTRL_CONTRAST; return true; }
    if (strcmp(name, "hue") == 0)        { *out_ctrl = INSTA360_AIR_CTRL_HUE; return true; }
    if (strcmp(name, "saturation") == 0) { *out_ctrl = INSTA360_AIR_CTRL_SATURATION; return true; }
    if (strcmp(name, "sharpness") == 0)  { *out_ctrl = INSTA360_AIR_CTRL_SHARPNESS; return true; }
    if (strcmp(name, "gamma") == 0)      { *out_ctrl = INSTA360_AIR_CTRL_GAMMA; return true; }
    if (strcmp(name, "wb_temp") == 0)    { *out_ctrl = INSTA360_AIR_CTRL_WB_TEMPERATURE; return true; }
    if (strcmp(name, "wb_auto") == 0)    { *out_ctrl = INSTA360_AIR_CTRL_WB_TEMPERATURE_AUTO; return true; }
    if (strcmp(name, "backlight") == 0)  { *out_ctrl = INSTA360_AIR_CTRL_BACKLIGHT_COMPENSATION; return true; }
    if (strcmp(name, "powerline") == 0)  { *out_ctrl = INSTA360_AIR_CTRL_POWER_LINE_FREQUENCY; return true; }
    return false;
}

static bool parse_preset_name(const char *name, insta360_air_stream_preset_t *out_preset) {
    if (strcmp(name, "mjpeg_3008") == 0) { *out_preset = INSTA360_AIR_MODE_MJPEG_3008x1504_30FPS; return true; }
    if (strcmp(name, "mjpeg_2176") == 0) { *out_preset = INSTA360_AIR_MODE_MJPEG_2176x1088_30FPS; return true; }
    if (strcmp(name, "mjpeg_1472") == 0) { *out_preset = INSTA360_AIR_MODE_MJPEG_1472x736_30FPS; return true; }
    if (strcmp(name, "h264_2560") == 0)  { *out_preset = INSTA360_AIR_MODE_H264_2560x1280_30FPS; return true; }
    if (strcmp(name, "h264_1920") == 0)  { *out_preset = INSTA360_AIR_MODE_H264_1920x960_30FPS; return true; }
    return false;
}

static int cmd_list(void) {
    insta360_air_ctx_t *ctx = NULL;
    insta360_air_error_t err = insta360_air_init(&ctx);
    if (err != INSTA360_AIR_OK) {
        fprintf(stderr, "Failed to initialize USB context: %s\n", insta360_air_strerror(err));
        return 1;
    }

    insta360_air_device_info_t list[16];
    int count = insta360_air_list_devices(ctx, list, 16);
    if (count < 0) {
        fprintf(stderr, "Error enumerating devices: %s\n", insta360_air_strerror((insta360_air_error_t)count));
        insta360_air_exit(ctx);
        return 1;
    }

    if (count == 0) {
        printf("No Insta360 Air USB devices detected.\n");
    } else {
        printf("Found %d Insta360 Air device(s):\n", count);
        for (int i = 0; i < count && i < 16; ++i) {
            printf("  [%d] Bus %03u Addr %03u | ID %04x:%04x | %s %s | Mode: %s\n",
                   i,
                   list[i].bus_number,
                   list[i].device_address,
                   list[i].vid,
                   list[i].pid,
                   list[i].manufacturer,
                   list[i].product,
                   usb_mode_name(list[i].detected_mode));
        }
    }

    insta360_air_exit(ctx);
    return 0;
}

static int cmd_info(int dev_index) {
    insta360_air_ctx_t *ctx = NULL;
    insta360_air_error_t err = insta360_air_init(&ctx);
    if (err != INSTA360_AIR_OK) return 1;

    insta360_air_dev_t *dev = NULL;
    err = insta360_air_open(ctx, dev_index, &dev);
    if (err != INSTA360_AIR_OK) {
        fprintf(stderr, "Failed to open device %d: %s\n", dev_index, insta360_air_strerror(err));
        insta360_air_exit(ctx);
        return 1;
    }

    insta360_air_device_info_t info;
    insta360_air_get_device_info(dev, &info);
    printf("=== Insta360 Air Device Info ===\n");
    printf("VID:PID        : %04x:%04x\n", info.vid, info.pid);
    printf("Bus / Address  : %03u / %03u\n", info.bus_number, info.device_address);
    printf("Manufacturer   : %s\n", info.manufacturer);
    printf("Product        : %s\n", info.product);
    printf("USB Mode       : %s\n", usb_mode_name(info.detected_mode));

    char xu_serial[64] = {0};
    if (insta360_air_xu_get_serial(dev, xu_serial, sizeof(xu_serial)) == INSTA360_AIR_OK && xu_serial[0]) {
        printf("XU Serial      : %s\n", xu_serial);
    }

    char xu_mode[64] = {0};
    if (insta360_air_xu_get_mode_string(dev, xu_mode, sizeof(xu_mode)) == INSTA360_AIR_OK && xu_mode[0]) {
        printf("XU Mode String : %s\n", xu_mode);
    }

    printf("\n=== UVC Processing Unit (PU 3) Controls ===\n");
    struct {
        const char *label;
        insta360_air_pu_control_t ctrl;
    } controls[] = {
        {"Brightness",       INSTA360_AIR_CTRL_BRIGHTNESS},
        {"Contrast",         INSTA360_AIR_CTRL_CONTRAST},
        {"Hue",              INSTA360_AIR_CTRL_HUE},
        {"Saturation",       INSTA360_AIR_CTRL_SATURATION},
        {"Sharpness",        INSTA360_AIR_CTRL_SHARPNESS},
        {"Gamma",            INSTA360_AIR_CTRL_GAMMA},
        {"WB Temperature",   INSTA360_AIR_CTRL_WB_TEMPERATURE},
        {"WB Auto",          INSTA360_AIR_CTRL_WB_TEMPERATURE_AUTO},
        {"Backlight Comp",   INSTA360_AIR_CTRL_BACKLIGHT_COMPENSATION},
        {"Power Line Freq",  INSTA360_AIR_CTRL_POWER_LINE_FREQUENCY}
    };

    for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) {
        insta360_air_control_range_t range;
        if (insta360_air_get_pu_control(dev, controls[i].ctrl, &range) == INSTA360_AIR_OK) {
            printf("  %-16s : cur=%d (min=%d, max=%d, step=%d, def=%d)\n",
                   controls[i].label, range.current, range.min, range.max, range.step, range.default_val);
        }
    }

    insta360_air_close(dev);
    insta360_air_exit(ctx);
    return 0;
}

typedef struct {
    FILE                        *out_fp;
    bool                         stitch_enabled;
    bool                         vcam_enabled;
    insta360_air_stitcher_t     *stitcher;
    insta360_air_virtual_cam_t  *vcam;
    uint16_t                     out_width;
    uint16_t                     out_height;
    insta360_air_v4l2_sink_t    *v4l2_sink;
    uint8_t                     *rgb_raw;
    uint8_t                     *rgb_processed;
    uint32_t                     max_frames;
    uint32_t                     captured_frames;
    bool                         snap_mode;
    const char                  *snap_path;
} stream_app_ctx_t;

static void on_video_frame(const insta360_air_frame_t *frame, void *user_data) {
    stream_app_ctx_t *app = (stream_app_ctx_t *)user_data;
    if (!app || g_stop_requested) return;

    if (frame->corrupted) {
        fprintf(stderr, "[warn] Skipping corrupted frame seq=%u\n", frame->sequence);
        return;
    }

    if ((app->stitch_enabled || app->vcam_enabled || app->v4l2_sink || app->snap_mode) &&
        frame->codec == INSTA360_AIR_CODEC_MJPEG) {
        if (insta360_air_decode_mjpeg_rgb24(frame->data, frame->size,
                                            app->rgb_raw, frame->width, frame->height) == INSTA360_AIR_OK) {
            const uint8_t *active_rgb = app->rgb_raw;
            uint16_t active_w = frame->width;
            uint16_t active_h = frame->height;

            if (app->vcam_enabled && app->vcam) {
                insta360_air_virtual_cam_process_rgb24(app->vcam, app->rgb_raw, app->rgb_processed);
                active_rgb = app->rgb_processed;
                active_w   = app->out_width;
                active_h   = app->out_height;
            } else if (app->stitch_enabled && app->stitcher) {
                insta360_air_stitcher_process_rgb24(app->stitcher, app->rgb_raw, app->rgb_processed);
                active_rgb = app->rgb_processed;
            }

            if (app->v4l2_sink) {
                size_t rgb_bytes = (size_t)active_w * (size_t)active_h * 3U;
                insta360_air_v4l2_sink_write_rgb24(app->v4l2_sink, active_rgb, rgb_bytes);
            }

            if (app->snap_mode && app->snap_path) {
                insta360_air_encode_jpeg_file(app->snap_path, active_rgb, active_w, active_h, 92);
            }
        }
    }

    if (!app->snap_mode && app->out_fp) {
        fwrite(frame->data, 1, frame->size, app->out_fp);
        fflush(app->out_fp);
    }

    app->captured_frames++;
    if (app->max_frames > 0 && app->captured_frames >= app->max_frames) {
        g_stop_requested = 1;
    }
}

static int cmd_stitch_file(int argc, char **argv) {
    const char *in_path = NULL;
    const char *out_path = NULL;
    const char *pgm_prefix = NULL;
    uint16_t dst_w = 0, dst_h = 0;

    static struct option long_opts[] = {
        {"input",      required_argument, 0, 'i'},
        {"output",     required_argument, 0, 'o'},
        {"width",      required_argument, 0, 'w'},
        {"height",     required_argument, 0, 'h'},
        {"export-pgm", required_argument, 0, 'm'},
        {0, 0, 0, 0}
    };

    int opt;
    optind = 2;
    while ((opt = getopt_long(argc, argv, "i:o:w:h:m:", long_opts, NULL)) != -1) {
        switch (opt) {
            case 'i': in_path = optarg; break;
            case 'o': out_path = optarg; break;
            case 'w': dst_w = (uint16_t)atoi(optarg); break;
            case 'h': dst_h = (uint16_t)atoi(optarg); break;
            case 'm': pgm_prefix = optarg; break;
            default:  return 1;
        }
    }

    if (pgm_prefix && !in_path) {
        uint16_t sw = dst_w ? dst_w : 3008;
        uint16_t sh = dst_h ? dst_h : 1504;
        insta360_air_stitcher_t *st = NULL;
        if (insta360_air_stitcher_create(sw, sh, sw, sh, NULL, &st) != INSTA360_AIR_OK) return 1;
        char xmap[256], ymap[256];
        snprintf(xmap, sizeof(xmap), "%s_xmap.pgm", pgm_prefix);
        snprintf(ymap, sizeof(ymap), "%s_ymap.pgm", pgm_prefix);
        insta360_air_error_t err = insta360_air_stitcher_export_pgm_maps(st, xmap, ymap);
        insta360_air_stitcher_destroy(st);
        if (err != INSTA360_AIR_OK) {
            fprintf(stderr, "Failed to export PGM maps: %s\n", insta360_air_strerror(err));
            return 1;
        }
        printf("Exported FFmpeg remap lookup tables: %s, %s\n", xmap, ymap);
        return 0;
    }

    if (!in_path || !out_path) {
        fprintf(stderr, "stitch requires -i <input.jpg> and -o <output.jpg>\n");
        return 1;
    }

    FILE *fp = fopen(in_path, "rb");
    if (!fp) {
        fprintf(stderr, "Cannot open input file: %s\n", in_path);
        return 1;
    }
    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsize <= 0) {
        fclose(fp);
        return 1;
    }

    uint8_t *jpeg_buf = (uint8_t *)malloc((size_t)fsize);
    if (!jpeg_buf || fread(jpeg_buf, 1, (size_t)fsize, fp) != (size_t)fsize) {
        fclose(fp);
        free(jpeg_buf);
        return 1;
    }
    fclose(fp);

    uint16_t w = dst_w ? dst_w : 3008;
    uint16_t h = dst_h ? dst_h : 1504;

    uint8_t *src_rgb = (uint8_t *)malloc((size_t)w * h * 3);
    uint8_t *dst_rgb = (uint8_t *)malloc((size_t)w * h * 3);
    if (!src_rgb || !dst_rgb) {
        free(jpeg_buf);
        free(src_rgb);
        free(dst_rgb);
        return 1;
    }

    insta360_air_error_t err = insta360_air_decode_mjpeg_rgb24(jpeg_buf, (size_t)fsize, src_rgb, w, h);
    free(jpeg_buf);
    if (err != INSTA360_AIR_OK) {
        fprintf(stderr, "Failed to decode input JPEG (%ux%u expected): %s\n",
                w, h, insta360_air_strerror(err));
        free(src_rgb);
        free(dst_rgb);
        return 1;
    }

    insta360_air_stitcher_t *st = NULL;
    err = insta360_air_stitcher_create(w, h, w, h, NULL, &st);
    if (err == INSTA360_AIR_OK) {
        err = insta360_air_stitcher_process_rgb24(st, src_rgb, dst_rgb);
        if (err == INSTA360_AIR_OK) {
            err = insta360_air_encode_jpeg_file(out_path, dst_rgb, w, h, 92);
        }
        insta360_air_stitcher_destroy(st);
    }

    free(src_rgb);
    free(dst_rgb);

    if (err != INSTA360_AIR_OK) {
        fprintf(stderr, "Stitch failed: %s\n", insta360_air_strerror(err));
        return 1;
    }

    printf("Stitched %ux%u equirectangular image saved to %s\n", w, h, out_path);
    return 0;
}

static int cmd_view_file(int argc, char **argv) {
    const char *in_path = NULL;
    const char *out_path = NULL;
    uint16_t src_w = 3008, src_h = 1504;
    uint16_t dst_w = 1280, dst_h = 720;
    insta360_air_virtual_view_t view;
    insta360_air_virtual_view_default(&view);

    static struct option long_opts[] = {
        {"input",      required_argument, 0, 'i'},
        {"output",     required_argument, 0, 'o'},
        {"width",      required_argument, 0, 'w'},
        {"height",     required_argument, 0, 'h'},
        {"src-width",  required_argument, 0, 'W'},
        {"src-height", required_argument, 0, 'H'},
        {"yaw",        required_argument, 0, 'y'},
        {"pitch",      required_argument, 0, 'P'},
        {"roll",       required_argument, 0, 'r'},
        {"fov",        required_argument, 0, 'f'},
        {0, 0, 0, 0}
    };

    int opt;
    optind = 2;
    while ((opt = getopt_long(argc, argv, "i:o:w:h:W:H:y:P:r:f:", long_opts, NULL)) != -1) {
        switch (opt) {
            case 'i': in_path = optarg; break;
            case 'o': out_path = optarg; break;
            case 'w': dst_w = (uint16_t)atoi(optarg); break;
            case 'h': dst_h = (uint16_t)atoi(optarg); break;
            case 'W': src_w = (uint16_t)atoi(optarg); break;
            case 'H': src_h = (uint16_t)atoi(optarg); break;
            case 'y': view.yaw_deg   = (float)atof(optarg); break;
            case 'P': view.pitch_deg = (float)atof(optarg); break;
            case 'r': view.roll_deg  = (float)atof(optarg); break;
            case 'f': view.hfov_deg  = (float)atof(optarg); break;
            default:  return 1;
        }
    }

    if (!in_path || !out_path) {
        fprintf(stderr, "view requires -i <input.jpg> and -o <output.jpg>\n");
        return 1;
    }

    FILE *fp = fopen(in_path, "rb");
    if (!fp) {
        fprintf(stderr, "Cannot open input file: %s\n", in_path);
        return 1;
    }
    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsize <= 0) {
        fclose(fp);
        return 1;
    }

    uint8_t *jpeg_buf = (uint8_t *)malloc((size_t)fsize);
    if (!jpeg_buf || fread(jpeg_buf, 1, (size_t)fsize, fp) != (size_t)fsize) {
        fclose(fp);
        free(jpeg_buf);
        return 1;
    }
    fclose(fp);

    uint8_t *src_rgb = (uint8_t *)malloc((size_t)src_w * src_h * 3);
    uint8_t *dst_rgb = (uint8_t *)malloc((size_t)dst_w * dst_h * 3);
    if (!src_rgb || !dst_rgb) {
        free(jpeg_buf);
        free(src_rgb);
        free(dst_rgb);
        return 1;
    }

    insta360_air_error_t err = insta360_air_decode_mjpeg_rgb24(jpeg_buf, (size_t)fsize, src_rgb, src_w, src_h);
    free(jpeg_buf);
    if (err != INSTA360_AIR_OK) {
        fprintf(stderr, "Failed to decode input JPEG (%ux%u expected): %s\n",
                src_w, src_h, insta360_air_strerror(err));
        free(src_rgb);
        free(dst_rgb);
        return 1;
    }

    insta360_air_virtual_cam_t *vcam = NULL;
    err = insta360_air_virtual_cam_create(src_w, src_h, dst_w, dst_h, NULL, &view, &vcam);
    if (err == INSTA360_AIR_OK) {
        err = insta360_air_virtual_cam_process_rgb24(vcam, src_rgb, dst_rgb);
        if (err == INSTA360_AIR_OK) {
            err = insta360_air_encode_jpeg_file(out_path, dst_rgb, dst_w, dst_h, 92);
        }
        insta360_air_virtual_cam_destroy(vcam);
    }

    free(src_rgb);
    free(dst_rgb);

    if (err != INSTA360_AIR_OK) {
        fprintf(stderr, "Virtual view rendering failed: %s\n", insta360_air_strerror(err));
        return 1;
    }

    printf("Rendered %ux%u virtual view (yaw=%.1f, pitch=%.1f, roll=%.1f, hfov=%.1f) to %s\n",
           dst_w, dst_h, view.yaw_deg, view.pitch_deg, view.roll_deg, view.hfov_deg, out_path);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    const char *cmd = argv[1];
    if (strcmp(cmd, "--help") == 0 || strcmp(cmd, "-h") == 0 || strcmp(cmd, "help") == 0) {
        print_usage(argv[0]);
        return 0;
    }

    if (strcmp(cmd, "list") == 0) {
        return cmd_list();
    }

    if (strcmp(cmd, "stitch") == 0) {
        return cmd_stitch_file(argc, argv);
    }

    if (strcmp(cmd, "view") == 0) {
        return cmd_view_file(argc, argv);
    }

    int dev_index = 0;
    const char *output_path = NULL;
    const char *v4l2_path = NULL;
    insta360_air_stream_preset_t preset = INSTA360_AIR_MODE_MJPEG_3008x1504_30FPS;
    uint32_t max_frames = 0;
    bool stitch_enabled = false;
    bool vcam_enabled = false;
    uint16_t vcam_w = 1280;
    uint16_t vcam_h = 720;
    insta360_air_virtual_view_t vcam_view;
    insta360_air_virtual_view_default(&vcam_view);

    enum {
        OPT_YAW = 1000,
        OPT_PITCH,
        OPT_ROLL,
        OPT_FOV
    };

    static struct option long_opts[] = {
        {"device",       required_argument, 0, 'd'},
        {"preset",       required_argument, 0, 'p'},
        {"frames",       required_argument, 0, 'n'},
        {"output",       required_argument, 0, 'o'},
        {"stitch",       no_argument,       0, 's'},
        {"virtual-view", no_argument,       0, 'V'},
        {"yaw",          required_argument, 0, OPT_YAW},
        {"pitch",        required_argument, 0, OPT_PITCH},
        {"roll",         required_argument, 0, OPT_ROLL},
        {"fov",          required_argument, 0, OPT_FOV},
        {"width",        required_argument, 0, 'w'},
        {"height",       required_argument, 0, 'h'},
        {"v4l2",         required_argument, 0, 'v'},
        {0, 0, 0, 0}
    };

    int opt;
    optind = 2;
    while ((opt = getopt_long(argc, argv, "d:p:n:o:sVw:h:v:", long_opts, NULL)) != -1) {
        switch (opt) {
            case 'd': dev_index = atoi(optarg); break;
            case 'p':
                if (!parse_preset_name(optarg, &preset)) {
                    fprintf(stderr, "Unknown stream preset: %s\n", optarg);
                    return 1;
                }
                break;
            case 'n': max_frames = (uint32_t)atoi(optarg); break;
            case 'o': output_path = optarg; break;
            case 's': stitch_enabled = true; break;
            case 'V': vcam_enabled = true; break;
            case OPT_YAW:   vcam_view.yaw_deg   = (float)atof(optarg); vcam_enabled = true; break;
            case OPT_PITCH: vcam_view.pitch_deg = (float)atof(optarg); vcam_enabled = true; break;
            case OPT_ROLL:  vcam_view.roll_deg  = (float)atof(optarg); vcam_enabled = true; break;
            case OPT_FOV:   vcam_view.hfov_deg  = (float)atof(optarg); vcam_enabled = true; break;
            case 'w': vcam_w = (uint16_t)atoi(optarg); break;
            case 'h': vcam_h = (uint16_t)atoi(optarg); break;
            case 'v': v4l2_path = optarg; break;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }

    if (strcmp(cmd, "info") == 0) {
        return cmd_info(dev_index);
    }

    if (strcmp(cmd, "ctrl") == 0) {
        if (optind >= argc) {
            fprintf(stderr, "ctrl requires <control_name> [new_value]\n");
            return 1;
        }
        const char *ctrl_name = argv[optind++];
        insta360_air_pu_control_t ctrl;
        if (!parse_pu_control_name(ctrl_name, &ctrl)) {
            fprintf(stderr, "Unknown control name: %s\n", ctrl_name);
            return 1;
        }

        insta360_air_ctx_t *ctx = NULL;
        if (insta360_air_init(&ctx) != INSTA360_AIR_OK) return 1;
        insta360_air_dev_t *dev = NULL;
        insta360_air_error_t err = insta360_air_open(ctx, dev_index, &dev);
        if (err != INSTA360_AIR_OK) {
            fprintf(stderr, "Failed to open device: %s\n", insta360_air_strerror(err));
            insta360_air_exit(ctx);
            return 1;
        }

        if (optind < argc) {
            int32_t val = atoi(argv[optind]);
            err = insta360_air_set_pu_control(dev, ctrl, val);
            if (err != INSTA360_AIR_OK) {
                fprintf(stderr, "Failed to set %s=%d: %s\n", ctrl_name, val, insta360_air_strerror(err));
            } else {
                printf("Set %s = %d\n", ctrl_name, val);
            }
        } else {
            insta360_air_control_range_t range;
            err = insta360_air_get_pu_control(dev, ctrl, &range);
            if (err != INSTA360_AIR_OK) {
                fprintf(stderr, "Failed to get %s: %s\n", ctrl_name, insta360_air_strerror(err));
            } else {
                printf("%s: current=%d (min=%d, max=%d, step=%d, default=%d)\n",
                       ctrl_name, range.current, range.min, range.max, range.step, range.default_val);
            }
        }

        insta360_air_close(dev);
        insta360_air_exit(ctx);
        return (err == INSTA360_AIR_OK) ? 0 : 1;
    }

    if (strcmp(cmd, "mode") == 0) {
        if (optind >= argc) {
            fprintf(stderr, "mode requires integer mode 0..3 (0=uvc, 1=photo, 2=msc, 3=simple)\n");
            return 1;
        }
        int new_mode = atoi(argv[optind]);
        insta360_air_ctx_t *ctx = NULL;
        if (insta360_air_init(&ctx) != INSTA360_AIR_OK) return 1;
        insta360_air_dev_t *dev = NULL;
        insta360_air_error_t err = insta360_air_open(ctx, dev_index, &dev);
        if (err != INSTA360_AIR_OK) {
            fprintf(stderr, "Failed to open device: %s\n", insta360_air_strerror(err));
            insta360_air_exit(ctx);
            return 1;
        }
        err = insta360_air_xu_set_usb_mode(dev, (insta360_air_usb_mode_t)new_mode);
        if (err != INSTA360_AIR_OK) {
            fprintf(stderr, "Failed to switch USB mode: %s\n", insta360_air_strerror(err));
        } else {
            printf("Switched USB mode to %d (%s)\n", new_mode, usb_mode_name((insta360_air_usb_mode_t)new_mode));
        }
        insta360_air_close(dev);
        insta360_air_exit(ctx);
        return (err == INSTA360_AIR_OK) ? 0 : 1;
    }

    if (strcmp(cmd, "stream") == 0 || strcmp(cmd, "snap") == 0) {
        bool is_snap = (strcmp(cmd, "snap") == 0);
        if (is_snap) {
            max_frames = 1;
            if (!output_path) output_path = "snapshot.jpg";
        }

        insta360_air_stream_config_t cfg;
        insta360_air_get_preset_config(preset, &cfg);

        insta360_air_ctx_t *ctx = NULL;
        if (insta360_air_init(&ctx) != INSTA360_AIR_OK) return 1;
        insta360_air_dev_t *dev = NULL;
        insta360_air_error_t err = insta360_air_open(ctx, dev_index, &dev);
        if (err != INSTA360_AIR_OK) {
            fprintf(stderr, "Failed to open device: %s\n", insta360_air_strerror(err));
            insta360_air_exit(ctx);
            return 1;
        }

        stream_app_ctx_t app;
        memset(&app, 0, sizeof(app));
        app.stitch_enabled = stitch_enabled;
        app.vcam_enabled   = vcam_enabled;
        app.out_width      = vcam_enabled ? vcam_w : cfg.width;
        app.out_height     = vcam_enabled ? vcam_h : cfg.height;
        app.max_frames     = max_frames;
        app.snap_mode      = is_snap;
        app.snap_path      = output_path;

        if (!is_snap && output_path) {
            app.out_fp = (strcmp(output_path, "-") == 0) ? stdout : fopen(output_path, "wb");
            if (!app.out_fp) {
                fprintf(stderr, "Failed to open output file: %s\n", output_path);
                insta360_air_close(dev);
                insta360_air_exit(ctx);
                return 1;
            }
        }

        if (stitch_enabled || vcam_enabled || v4l2_path || is_snap) {
            app.rgb_raw = (uint8_t *)malloc((size_t)cfg.width * cfg.height * 3);
            if (vcam_enabled) {
                app.rgb_processed = (uint8_t *)malloc((size_t)app.out_width * app.out_height * 3);
                insta360_air_virtual_cam_create(cfg.width, cfg.height,
                                                app.out_width, app.out_height,
                                                NULL, &vcam_view, &app.vcam);
            } else if (stitch_enabled) {
                app.rgb_processed = (uint8_t *)malloc((size_t)cfg.width * cfg.height * 3);
                insta360_air_stitcher_create(cfg.width, cfg.height, cfg.width, cfg.height, NULL, &app.stitcher);
            }
        }

        if (v4l2_path) {
            err = insta360_air_v4l2_sink_open(v4l2_path, app.out_width, app.out_height, &app.v4l2_sink);
            if (err != INSTA360_AIR_OK) {
                fprintf(stderr, "Failed to open V4L2 sink %s: %s\n", v4l2_path, insta360_air_strerror(err));
            }
        }

        signal(SIGINT, handle_sigint);
        err = insta360_air_start_stream(dev, &cfg, on_video_frame, &app);
        if (err != INSTA360_AIR_OK) {
            fprintf(stderr, "Failed to start stream: %s\n", insta360_air_strerror(err));
        } else {
            if (is_snap) {
                insta360_air_trigger_still_capture(dev, INSTA360_AIR_STILL_SIZE_3008x1504);
            }
            while (!g_stop_requested) {
                usleep(50000);
            }
            insta360_air_stop_stream(dev);
        }

        insta360_air_stream_stats_t stats;
        insta360_air_get_stream_stats(dev, &stats);
        fprintf(stderr, "Stream finished: %lu frames (%lu bytes, %lu packets, %lu corrupted)\n",
                (unsigned long)stats.frames_completed,
                (unsigned long)stats.payload_bytes_received,
                (unsigned long)stats.packets_processed,
                (unsigned long)stats.frames_corrupted);

        if (app.v4l2_sink) insta360_air_v4l2_sink_close(app.v4l2_sink);
        if (app.vcam)      insta360_air_virtual_cam_destroy(app.vcam);
        if (app.stitcher)  insta360_air_stitcher_destroy(app.stitcher);
        free(app.rgb_raw);
        free(app.rgb_processed);
        if (app.out_fp && app.out_fp != stdout) fclose(app.out_fp);

        insta360_air_close(dev);
        insta360_air_exit(ctx);
        return (err == INSTA360_AIR_OK) ? 0 : 1;
    }

    fprintf(stderr, "Unknown command: %s\n", cmd);
    print_usage(argv[0]);
    return 1;
}
