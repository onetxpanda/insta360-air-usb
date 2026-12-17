#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <turbojpeg.h>
#include "insta360_air.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct {
    float    u_primary;
    float    v_primary;
    float    u_secondary;
    float    v_secondary;
    uint16_t weight_primary_q8; /**< 0..256 fixed-point weight for primary lens (256 = 100%) */
} stitch_lut_entry_t;

struct insta360_air_stitcher {
    uint16_t                     src_width;
    uint16_t                     src_height;
    uint16_t                     dst_width;
    uint16_t                     dst_height;
    insta360_air_stitch_params_t params;
    stitch_lut_entry_t          *lut;
};

void insta360_air_stitch_params_default(insta360_air_stitch_params_t *out_params) {
    if (!out_params) return;
    out_params->uv_offset_front_u =  0.000f;
    out_params->uv_offset_front_v = -0.006f;
    out_params->uv_offset_back_u  =  0.005f;
    out_params->uv_offset_back_v  = -0.005f;
    out_params->rot_front_deg     =  1.53f;
    out_params->rot_back_deg      = -1.41f;
    out_params->radius_front      =  0.441f;
    out_params->radius_back       =  0.483f;
    out_params->blend_angle_deg   =  4.0f;
    out_params->bilinear_filter   =  true;
}

/*
 * Map a 3D unit vector (px, py, pz) on the viewing sphere into the
 * normalized (u, v) texture coordinate [0..1] of either the Back (right)
 * or Front (left) fisheye lens of the Insta360 Air, following the calibrated
 * Stereoarts / hammmm / izmhr Ds2Er projection model.
 */
static void map_sphere_to_fisheye_uv(float px, float py, float pz,
                                     bool use_back_lens,
                                     const insta360_air_stitch_params_t *p,
                                     float *out_u, float *out_v) {
    /*
     * For the Back lens (hemisphere pz >= 0), optical axis is +Z.
     * For the Front lens (hemisphere pz < 0), optical axis is -Z (flip X and Z).
     */
    float lx = use_back_lens ? px : -px;
    float ly = py;
    float lz = use_back_lens ? pz : -pz;

    if (lz < -1.0f) lz = -1.0f;
    if (lz >  1.0f) lz =  1.0f;

    /* Equidistant fisheye radial projection: r in [0, 1] for 90 deg, >1 for >180 deg FOV */
    float r = 1.0f - (asinf(lz) / ((float)M_PI * 0.5f));
    float xy_norm = sqrtf(lx * lx + ly * ly);

    float st_x = 0.0f;
    float st_y = 0.0f;
    if (xy_norm > 1e-6f) {
        st_x = (ly / xy_norm) * r;
        st_y = (lx / xy_norm) * r;
    }

    if (use_back_lens) {
        st_x *= p->radius_back;
        st_y *= p->radius_back;

        float angle_rad = (90.0f + p->rot_back_deg) * ((float)M_PI / 180.0f);
        float c = cosf(angle_rad);
        float s = sinf(angle_rad);

        float rx = c * st_x + s * st_y;
        float ry = -s * st_x + c * st_y;

        float tx = rx + 0.5f;
        float ty = ry + 0.5f;

        /* Right half of dual-fisheye image + Y flip + calibrated UV offset */
        float u = (tx * 0.5f) + 0.5f + p->uv_offset_back_v;
        float v = (1.0f - ty) + p->uv_offset_back_u;
        *out_u = u;
        *out_v = v;
    } else {
        st_x *= p->radius_front;
        st_y *= p->radius_front;

        float angle_rad = (-90.0f + p->rot_front_deg) * ((float)M_PI / 180.0f);
        float c = cosf(angle_rad);
        float s = sinf(angle_rad);

        float rx = c * st_x + s * st_y;
        float ry = -s * st_x + c * st_y;

        float tx = rx + 0.5f;
        float ty = ry + 0.5f;

        /* Left half of dual-fisheye image + X mirror + calibrated UV offset */
        float u = ((1.0f - tx) * 0.5f) + p->uv_offset_front_v;
        float v = ty + p->uv_offset_front_u;
        *out_u = u;
        *out_v = v;
    }
}

static inline float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

insta360_air_error_t insta360_air_stitcher_create(uint16_t src_width,
                                                  uint16_t src_height,
                                                  uint16_t dst_width,
                                                  uint16_t dst_height,
                                                  const insta360_air_stitch_params_t *params,
                                                  insta360_air_stitcher_t **out_stitcher) {
    if (src_width == 0 || src_height == 0 || dst_width == 0 || dst_height == 0 || !out_stitcher) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    insta360_air_stitcher_t *st = (insta360_air_stitcher_t *)calloc(1, sizeof(*st));
    if (!st) return INSTA360_AIR_ERR_NO_MEM;

    st->src_width  = src_width;
    st->src_height = src_height;
    st->dst_width  = dst_width;
    st->dst_height = dst_height;

    if (params) {
        st->params = *params;
    } else {
        insta360_air_stitch_params_default(&st->params);
    }

    size_t num_pixels = (size_t)dst_width * (size_t)dst_height;
    st->lut = (stitch_lut_entry_t *)malloc(num_pixels * sizeof(stitch_lut_entry_t));
    if (!st->lut) {
        free(st);
        return INSTA360_AIR_ERR_NO_MEM;
    }

    float max_x = (float)(src_width - 1);
    float max_y = (float)(src_height - 1);
    float blend_sin = sinf(st->params.blend_angle_deg * ((float)M_PI / 180.0f));

    for (uint16_t y = 0; y < dst_height; ++y) {
        /* Latitude phi in [0, PI] from top pole to bottom pole */
        float v_norm = ((float)y + 0.5f) / (float)dst_height;
        float phi = v_norm * (float)M_PI;
        float cos_phi = cosf(phi);
        float sin_phi = sinf(phi);

        for (uint16_t x = 0; x < dst_width; ++x) {
            /* Longitude lambda in [-PI, PI] */
            float u_norm = ((float)x + 0.5f) / (float)dst_width;
            float lon = (1.0f - u_norm * 2.0f) * (float)M_PI;

            /* 3D unit sphere vector */
            float px = sin_phi * cosf(lon);
            float py = cos_phi;
            float pz = sin_phi * sinf(lon);

            bool primary_is_back = (pz >= 0.0f);
            float u1 = 0.0f, v1 = 0.0f;
            float u2 = 0.0f, v2 = 0.0f;

            map_sphere_to_fisheye_uv(px, py, pz, primary_is_back, &st->params, &u1, &v1);

            uint16_t w_q8 = 256;
            if (blend_sin > 1e-4f && fabsf(pz) < blend_sin) {
                map_sphere_to_fisheye_uv(px, py, pz, !primary_is_back, &st->params, &u2, &v2);
                /* Smooth blend weight from 0.5 at seam (pz=0) to 1.0 at |pz| == blend_sin */
                float t = 0.5f + 0.5f * (fabsf(pz) / blend_sin);
                t = clampf(t, 0.5f, 1.0f);
                w_q8 = (uint16_t)(t * 256.0f + 0.5f);
            } else {
                u2 = u1;
                v2 = v1;
            }

            stitch_lut_entry_t *entry = &st->lut[(size_t)y * dst_width + x];
            entry->u_primary         = clampf(u1, 0.0f, 1.0f) * max_x;
            entry->v_primary         = clampf(v1, 0.0f, 1.0f) * max_y;
            entry->u_secondary       = clampf(u2, 0.0f, 1.0f) * max_x;
            entry->v_secondary       = clampf(v2, 0.0f, 1.0f) * max_y;
            entry->weight_primary_q8 = w_q8;
        }
    }

    *out_stitcher = st;
    return INSTA360_AIR_OK;
}

static inline void sample_rgb24_bilinear(const uint8_t *src,
                                         uint16_t width,
                                         uint16_t height,
                                         float fx,
                                         float fy,
                                         uint8_t out_rgb[3]) {
    int x0 = (int)fx;
    int y0 = (int)fy;
    int x1 = (x0 + 1 < (int)width)  ? (x0 + 1) : x0;
    int y1 = (y0 + 1 < (int)height) ? (y0 + 1) : y0;

    int wx = (int)((fx - (float)x0) * 256.0f);
    int wy = (int)((fy - (float)y0) * 256.0f);
    int iwx = 256 - wx;
    int iwy = 256 - wy;

    const uint8_t *p00 = src + ((size_t)y0 * width + (size_t)x0) * 3;
    const uint8_t *p10 = src + ((size_t)y0 * width + (size_t)x1) * 3;
    const uint8_t *p01 = src + ((size_t)y1 * width + (size_t)x0) * 3;
    const uint8_t *p11 = src + ((size_t)y1 * width + (size_t)x1) * 3;

    int w00 = iwx * iwy;
    int w10 = wx  * iwy;
    int w01 = iwx * wy;
    int w11 = wx  * wy;

    out_rgb[0] = (uint8_t)((p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11 + 32768) >> 16);
    out_rgb[1] = (uint8_t)((p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11 + 32768) >> 16);
    out_rgb[2] = (uint8_t)((p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11 + 32768) >> 16);
}

static inline void sample_rgb24_nearest(const uint8_t *src,
                                        uint16_t width,
                                        float fx,
                                        float fy,
                                        uint8_t out_rgb[3]) {
    int x = (int)(fx + 0.5f);
    int y = (int)(fy + 0.5f);
    const uint8_t *p = src + ((size_t)y * width + (size_t)x) * 3;
    out_rgb[0] = p[0];
    out_rgb[1] = p[1];
    out_rgb[2] = p[2];
}

insta360_air_error_t insta360_air_stitcher_process_rgb24(const insta360_air_stitcher_t *stitcher,
                                                         const uint8_t *src_rgb24,
                                                         uint8_t *dst_rgb24) {
    if (!stitcher || !stitcher->lut || !src_rgb24 || !dst_rgb24) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    size_t total = (size_t)stitcher->dst_width * (size_t)stitcher->dst_height;
    bool bilinear = stitcher->params.bilinear_filter;
    uint16_t sw = stitcher->src_width;
    uint16_t sh = stitcher->src_height;

    for (size_t i = 0; i < total; ++i) {
        const stitch_lut_entry_t *e = &stitcher->lut[i];
        uint8_t c1[3];

        if (bilinear) {
            sample_rgb24_bilinear(src_rgb24, sw, sh, e->u_primary, e->v_primary, c1);
        } else {
            sample_rgb24_nearest(src_rgb24, sw, e->u_primary, e->v_primary, c1);
        }

        uint8_t *dst = dst_rgb24 + i * 3;
        if (e->weight_primary_q8 >= 256) {
            dst[0] = c1[0];
            dst[1] = c1[1];
            dst[2] = c1[2];
        } else {
            uint8_t c2[3];
            if (bilinear) {
                sample_rgb24_bilinear(src_rgb24, sw, sh, e->u_secondary, e->v_secondary, c2);
            } else {
                sample_rgb24_nearest(src_rgb24, sw, e->u_secondary, e->v_secondary, c2);
            }
            uint16_t w1 = e->weight_primary_q8;
            uint16_t w2 = 256 - w1;
            dst[0] = (uint8_t)((c1[0] * w1 + c2[0] * w2 + 128) >> 8);
            dst[1] = (uint8_t)((c1[1] * w1 + c2[1] * w2 + 128) >> 8);
            dst[2] = (uint8_t)((c1[2] * w1 + c2[2] * w2 + 128) >> 8);
        }
    }

    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_stitcher_export_pgm_maps(const insta360_air_stitcher_t *stitcher,
                                                           const char *xmap_path,
                                                           const char *ymap_path) {
    if (!stitcher || !stitcher->lut || !xmap_path || !ymap_path) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    FILE *fx = fopen(xmap_path, "wb");
    if (!fx) return INSTA360_AIR_ERR_IO;

    FILE *fy = fopen(ymap_path, "wb");
    if (!fy) {
        fclose(fx);
        return INSTA360_AIR_ERR_IO;
    }

    /* FFmpeg `remap` filter expects 16-bit binary PGM (P5 with maxval 65535) or ASCII P2 */
    fprintf(fx, "P2\n# Insta360 Air Equirectangular X-Map\n%u %u\n65535\n",
            stitcher->dst_width, stitcher->dst_height);
    fprintf(fy, "P2\n# Insta360 Air Equirectangular Y-Map\n%u %u\n65535\n",
            stitcher->dst_width, stitcher->dst_height);

    for (uint16_t y = 0; y < stitcher->dst_height; ++y) {
        for (uint16_t x = 0; x < stitcher->dst_width; ++x) {
            const stitch_lut_entry_t *e = &stitcher->lut[(size_t)y * stitcher->dst_width + x];
            int ix = (int)(e->u_primary + 0.5f);
            int iy = (int)(e->v_primary + 0.5f);
            fprintf(fx, "%d ", ix);
            fprintf(fy, "%d ", iy);
        }
        fprintf(fx, "\n");
        fprintf(fy, "\n");
    }

    fclose(fx);
    fclose(fy);
    return INSTA360_AIR_OK;
}

void insta360_air_stitcher_destroy(insta360_air_stitcher_t *stitcher) {
    if (!stitcher) return;
    free(stitcher->lut);
    free(stitcher);
}

/* ============================================================================
 * Direct Dual-Fisheye to Steerable Virtual Pinhole Camera (Rectilinear View)
 * ============================================================================ */

struct insta360_air_virtual_cam {
    uint16_t                     src_width;
    uint16_t                     src_height;
    uint16_t                     dst_width;
    uint16_t                     dst_height;
    insta360_air_stitch_params_t lens_params;
    insta360_air_virtual_view_t  view;
    stitch_lut_entry_t          *lut;
};

void insta360_air_virtual_view_default(insta360_air_virtual_view_t *out_view) {
    if (!out_view) return;
    out_view->yaw_deg   =  0.0f;
    out_view->pitch_deg =  0.0f;
    out_view->roll_deg  =  0.0f;
    out_view->hfov_deg  = 90.0f;
}

static void populate_lut_entry_from_ray(float px, float py, float pz,
                                        float max_x, float max_y,
                                        float blend_sin,
                                        const insta360_air_stitch_params_t *params,
                                        stitch_lut_entry_t *entry) {
    bool primary_is_back = (pz >= 0.0f);
    float u1 = 0.0f, v1 = 0.0f;
    float u2 = 0.0f, v2 = 0.0f;

    map_sphere_to_fisheye_uv(px, py, pz, primary_is_back, params, &u1, &v1);

    uint16_t w_q8 = 256;
    if (blend_sin > 1e-4f && fabsf(pz) < blend_sin) {
        map_sphere_to_fisheye_uv(px, py, pz, !primary_is_back, params, &u2, &v2);
        float t = 0.5f + 0.5f * (fabsf(pz) / blend_sin);
        t = clampf(t, 0.5f, 1.0f);
        w_q8 = (uint16_t)(t * 256.0f + 0.5f);
    } else {
        u2 = u1;
        v2 = v1;
    }

    entry->u_primary         = clampf(u1, 0.0f, 1.0f) * max_x;
    entry->v_primary         = clampf(v1, 0.0f, 1.0f) * max_y;
    entry->u_secondary       = clampf(u2, 0.0f, 1.0f) * max_x;
    entry->v_secondary       = clampf(v2, 0.0f, 1.0f) * max_y;
    entry->weight_primary_q8 = w_q8;
}

insta360_air_error_t insta360_air_virtual_cam_set_view(insta360_air_virtual_cam_t *vcam,
                                                       const insta360_air_virtual_view_t *view) {
    if (!vcam || !vcam->lut || !view) return INSTA360_AIR_ERR_INVALID_ARG;

    vcam->view = *view;
    float hfov = clampf(view->hfov_deg, 10.0f, 160.0f);
    vcam->view.hfov_deg = hfov;

    float deg2rad = (float)M_PI / 180.0f;
    float yaw   = view->yaw_deg   * deg2rad;
    float pitch = view->pitch_deg * deg2rad;
    float roll  = view->roll_deg  * deg2rad;

    /*
     * Coordinate system matches the equirectangular sphere:
     *   +Y = Up, -Y = Down
     *   When yaw=0, pitch=0: optical forward axis points along +Z (center of Back fisheye lens),
     *   yaw=180 points along -Z (center of Front fisheye lens),
     *   yaw=+90 points along +X (right seam).
     */
    float cy = cosf(yaw),   sy = sinf(yaw);
    float cp = cosf(pitch), sp = sinf(pitch);
    float cr = cosf(roll),  sr = sinf(roll);

    /* Forward basis vector F (pitch then yaw around Y) */
    float fx = sy * cp;
    float fy = sp;
    float fz = cy * cp;

    /* Unrolled Right basis vector R0 and Up basis vector U0 */
    float r0x = cy;
    float r0y = 0.0f;
    float r0z = -sy;

    float u0x = -sy * sp;
    float u0y = cp;
    float u0z = -cy * sp;

    /* Apply camera roll around Forward axis F */
    float rx = cr * r0x + sr * u0x;
    float ry = cr * r0y + sr * u0y;
    float rz = cr * r0z + sr * u0z;

    float ux = -sr * r0x + cr * u0x;
    float uy = -sr * r0y + cr * u0y;
    float uz = -sr * r0z + cr * u0z;

    /* Pinhole focal length in normalized sensor half-width units */
    float tan_half_hfov = tanf(0.5f * hfov * deg2rad);
    float aspect = (float)vcam->dst_height / (float)vcam->dst_width;
    float tan_half_vfov = tan_half_hfov * aspect;

    float max_x = (float)(vcam->src_width - 1);
    float max_y = (float)(vcam->src_height - 1);
    float blend_sin = sinf(vcam->lens_params.blend_angle_deg * deg2rad);

    for (uint16_t y = 0; y < vcam->dst_height; ++y) {
        /* Normalized screen Y in [+1 (top) .. -1 (bottom)] */
        float ndc_y = (1.0f - 2.0f * (((float)y + 0.5f) / (float)vcam->dst_height)) * tan_half_vfov;

        for (uint16_t x = 0; x < vcam->dst_width; ++x) {
            /* Normalized screen X in [-1 (left) .. +1 (right)] */
            float ndc_x = (2.0f * (((float)x + 0.5f) / (float)vcam->dst_width) - 1.0f) * tan_half_hfov;

            /* 3D ray in world sphere coordinates: D = normalize(F + ndc_x * R + ndc_y * U) */
            float dx = fx + ndc_x * rx + ndc_y * ux;
            float dy = fy + ndc_x * ry + ndc_y * uy;
            float dz = fz + ndc_x * rz + ndc_y * uz;

            float inv_len = 1.0f / sqrtf(dx * dx + dy * dy + dz * dz);
            dx *= inv_len;
            dy *= inv_len;
            dz *= inv_len;

            stitch_lut_entry_t *entry = &vcam->lut[(size_t)y * vcam->dst_width + x];
            populate_lut_entry_from_ray(dx, dy, dz, max_x, max_y, blend_sin, &vcam->lens_params, entry);
        }
    }

    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_virtual_cam_create(uint16_t src_width,
                                                     uint16_t src_height,
                                                     uint16_t dst_width,
                                                     uint16_t dst_height,
                                                     const insta360_air_stitch_params_t *lens_params,
                                                     const insta360_air_virtual_view_t *initial_view,
                                                     insta360_air_virtual_cam_t **out_vcam) {
    if (src_width == 0 || src_height == 0 || dst_width == 0 || dst_height == 0 || !out_vcam) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    insta360_air_virtual_cam_t *vcam = (insta360_air_virtual_cam_t *)calloc(1, sizeof(*vcam));
    if (!vcam) return INSTA360_AIR_ERR_NO_MEM;

    vcam->src_width  = src_width;
    vcam->src_height = src_height;
    vcam->dst_width  = dst_width;
    vcam->dst_height = dst_height;

    if (lens_params) {
        vcam->lens_params = *lens_params;
    } else {
        insta360_air_stitch_params_default(&vcam->lens_params);
    }

    size_t num_pixels = (size_t)dst_width * (size_t)dst_height;
    vcam->lut = (stitch_lut_entry_t *)malloc(num_pixels * sizeof(stitch_lut_entry_t));
    if (!vcam->lut) {
        free(vcam);
        return INSTA360_AIR_ERR_NO_MEM;
    }

    insta360_air_virtual_view_t view;
    if (initial_view) {
        view = *initial_view;
    } else {
        insta360_air_virtual_view_default(&view);
    }

    insta360_air_error_t err = insta360_air_virtual_cam_set_view(vcam, &view);
    if (err != INSTA360_AIR_OK) {
        free(vcam->lut);
        free(vcam);
        return err;
    }

    *out_vcam = vcam;
    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_virtual_cam_get_view(const insta360_air_virtual_cam_t *vcam,
                                                       insta360_air_virtual_view_t *out_view) {
    if (!vcam || !out_view) return INSTA360_AIR_ERR_INVALID_ARG;
    *out_view = vcam->view;
    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_virtual_cam_process_rgb24(const insta360_air_virtual_cam_t *vcam,
                                                            const uint8_t *src_rgb24,
                                                            uint8_t *dst_rgb24) {
    if (!vcam || !vcam->lut || !src_rgb24 || !dst_rgb24) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    /* Reuse identical bilinear + feather-blended LUT evaluation loop */
    insta360_air_stitcher_t proxy = {
        .src_width  = vcam->src_width,
        .src_height = vcam->src_height,
        .dst_width  = vcam->dst_width,
        .dst_height = vcam->dst_height,
        .params     = vcam->lens_params,
        .lut        = vcam->lut
    };
    return insta360_air_stitcher_process_rgb24(&proxy, src_rgb24, dst_rgb24);
}

void insta360_air_virtual_cam_destroy(insta360_air_virtual_cam_t *vcam) {
    if (!vcam) return;
    free(vcam->lut);
    free(vcam);
}

/* ============================================================================
 * MJPEG Decode & JPEG Encode Helpers (libturbojpeg)
 * ============================================================================ */

insta360_air_error_t insta360_air_decode_mjpeg_rgb24(const uint8_t *jpeg_data,
                                                     size_t jpeg_size,
                                                     uint8_t *out_rgb24,
                                                     uint16_t expected_width,
                                                     uint16_t expected_height) {
    if (!jpeg_data || jpeg_size == 0 || !out_rgb24 || expected_width == 0 || expected_height == 0) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    tjhandle tj = tjInitDecompress();
    if (!tj) return INSTA360_AIR_ERR_DECODE;

    int width = 0, height = 0, subsamp = 0, colorspace = 0;
    if (tjDecompressHeader3(tj, jpeg_data, (unsigned long)jpeg_size,
                            &width, &height, &subsamp, &colorspace) != 0) {
        tjDestroy(tj);
        return INSTA360_AIR_ERR_DECODE;
    }

    if (width != (int)expected_width || height != (int)expected_height) {
        tjDestroy(tj);
        return INSTA360_AIR_ERR_DECODE;
    }

    int rc = tjDecompress2(tj, jpeg_data, (unsigned long)jpeg_size,
                           out_rgb24, width, 0 /* pitch */, height,
                           TJPF_RGB, TJFLAG_FASTDCT);
    tjDestroy(tj);
    return (rc == 0) ? INSTA360_AIR_OK : INSTA360_AIR_ERR_DECODE;
}

insta360_air_error_t insta360_air_encode_jpeg_file(const char *path,
                                                   const uint8_t *rgb24,
                                                   uint16_t width,
                                                   uint16_t height,
                                                   int quality) {
    if (!path || !rgb24 || width == 0 || height == 0) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }
    if (quality < 1 || quality > 100) quality = 90;

    tjhandle tj = tjInitCompress();
    if (!tj) return INSTA360_AIR_ERR_DECODE;

    unsigned char *jpeg_buf = NULL;
    unsigned long jpeg_size = 0;
    int rc = tjCompress2(tj, rgb24, width, 0, height, TJPF_RGB,
                         &jpeg_buf, &jpeg_size, TJSAMP_420, quality, TJFLAG_FASTDCT);
    tjDestroy(tj);
    if (rc != 0 || !jpeg_buf) {
        return INSTA360_AIR_ERR_DECODE;
    }

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        tjFree(jpeg_buf);
        return INSTA360_AIR_ERR_IO;
    }

    size_t written = fwrite(jpeg_buf, 1, jpeg_size, fp);
    fclose(fp);
    tjFree(jpeg_buf);

    return (written == jpeg_size) ? INSTA360_AIR_OK : INSTA360_AIR_ERR_IO;
}
