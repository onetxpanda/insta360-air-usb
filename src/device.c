#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"

const char *insta360_air_strerror(insta360_air_error_t err) {
    switch (err) {
        case INSTA360_AIR_OK:                return "Success";
        case INSTA360_AIR_ERR_INVALID_ARG:   return "Invalid argument";
        case INSTA360_AIR_ERR_NO_MEM:        return "Out of memory";
        case INSTA360_AIR_ERR_NOT_FOUND:     return "Insta360 Air device not found";
        case INSTA360_AIR_ERR_ACCESS:        return "Access denied (check USB udev permissions)";
        case INSTA360_AIR_ERR_IO:            return "USB I/O transfer error";
        case INSTA360_AIR_ERR_TIMEOUT:       return "USB transfer timed out";
        case INSTA360_AIR_ERR_BUSY:          return "Device or resource busy";
        case INSTA360_AIR_ERR_PROTOCOL:      return "UVC / Insta360 protocol error";
        case INSTA360_AIR_ERR_NOT_SUPPORTED: return "Operation or format not supported";
        case INSTA360_AIR_ERR_DECODE:        return "Frame decode or encode error";
        default:                             return "Unknown error";
    }
}

static insta360_air_error_t map_libusb_error(int rc) {
    if (rc >= 0) return INSTA360_AIR_OK;
    switch (rc) {
        case LIBUSB_ERROR_INVALID_PARAM: return INSTA360_AIR_ERR_INVALID_ARG;
        case LIBUSB_ERROR_ACCESS:        return INSTA360_AIR_ERR_ACCESS;
        case LIBUSB_ERROR_NO_DEVICE:
        case LIBUSB_ERROR_NOT_FOUND:     return INSTA360_AIR_ERR_NOT_FOUND;
        case LIBUSB_ERROR_BUSY:          return INSTA360_AIR_ERR_BUSY;
        case LIBUSB_ERROR_TIMEOUT:       return INSTA360_AIR_ERR_TIMEOUT;
        case LIBUSB_ERROR_NO_MEM:        return INSTA360_AIR_ERR_NO_MEM;
        case LIBUSB_ERROR_NOT_SUPPORTED: return INSTA360_AIR_ERR_NOT_SUPPORTED;
        case LIBUSB_ERROR_PIPE:          return INSTA360_AIR_ERR_PROTOCOL;
        default:                         return INSTA360_AIR_ERR_IO;
    }
}

/* ============================================================================
 * libusb Transport Implementation
 * ============================================================================ */

typedef struct {
    libusb_device_handle *handle;
    bool                  claimed_vc;
    bool                  claimed_vs;
} libusb_transport_impl_t;

static int libusb_tp_control_transfer(void *impl_ptr, uint8_t bmRequestType, uint8_t bRequest,
                                      uint16_t wValue, uint16_t wIndex,
                                      uint8_t *data, uint16_t wLength, uint32_t timeout_ms) {
    libusb_transport_impl_t *tp = (libusb_transport_impl_t *)impl_ptr;
    if (!tp || !tp->handle) return INSTA360_AIR_ERR_INVALID_ARG;

    int rc = libusb_control_transfer(tp->handle, bmRequestType, bRequest,
                                     wValue, wIndex, data, wLength, timeout_ms);
    if (rc < 0) return (int)map_libusb_error(rc);
    return rc;
}

static int libusb_tp_bulk_transfer(void *impl_ptr, uint8_t endpoint, uint8_t *data, int length,
                                   int *transferred, uint32_t timeout_ms) {
    libusb_transport_impl_t *tp = (libusb_transport_impl_t *)impl_ptr;
    if (!tp || !tp->handle) return INSTA360_AIR_ERR_INVALID_ARG;

    int xfer = 0;
    int rc = libusb_bulk_transfer(tp->handle, endpoint, data, length, &xfer, timeout_ms);
    if (transferred) *transferred = xfer;
    if (rc < 0 && !(rc == LIBUSB_ERROR_TIMEOUT && xfer > 0)) {
        return (int)map_libusb_error(rc);
    }
    return INSTA360_AIR_OK;
}

static int libusb_tp_clear_halt(void *impl_ptr, uint8_t endpoint) {
    libusb_transport_impl_t *tp = (libusb_transport_impl_t *)impl_ptr;
    if (!tp || !tp->handle) return INSTA360_AIR_ERR_INVALID_ARG;
    int rc = libusb_clear_halt(tp->handle, endpoint);
    return (int)map_libusb_error(rc);
}

static void libusb_tp_close(void *impl_ptr) {
    libusb_transport_impl_t *tp = (libusb_transport_impl_t *)impl_ptr;
    if (!tp) return;
    if (tp->handle) {
        if (tp->claimed_vs) {
            libusb_release_interface(tp->handle, INSTA360_AIR_IFACE_VS);
        }
        if (tp->claimed_vc) {
            libusb_release_interface(tp->handle, INSTA360_AIR_IFACE_VC);
        }
        libusb_close(tp->handle);
    }
    free(tp);
}

/* ============================================================================
 * Context & Discovery
 * ============================================================================ */

insta360_air_error_t insta360_air_init(insta360_air_ctx_t **out_ctx) {
    if (!out_ctx) return INSTA360_AIR_ERR_INVALID_ARG;

    insta360_air_ctx_t *ctx = (insta360_air_ctx_t *)calloc(1, sizeof(*ctx));
    if (!ctx) return INSTA360_AIR_ERR_NO_MEM;

    int rc = libusb_init(&ctx->usb_ctx);
    if (rc < 0) {
        free(ctx);
        return map_libusb_error(rc);
    }

    *out_ctx = ctx;
    return INSTA360_AIR_OK;
}

void insta360_air_exit(insta360_air_ctx_t *ctx) {
    if (!ctx) return;
    if (ctx->usb_ctx) {
        libusb_exit(ctx->usb_ctx);
    }
    free(ctx);
}

static bool match_insta360_air_vid_pid(uint16_t vid, uint16_t pid,
                                       insta360_air_usb_mode_t *out_mode) {
    if (vid == INSTA360_AIR_VID && pid == INSTA360_AIR_PID_UVC) {
        if (out_mode) *out_mode = INSTA360_AIR_USB_MODE_UVC;
        return true;
    }
    if (vid == INSTA360_AMBARELLA_VID_SIMPLE && pid == INSTA360_AMBARELLA_PID_SIMPLE) {
        if (out_mode) *out_mode = INSTA360_AIR_USB_MODE_SIMPLE;
        return true;
    }
    if (vid == INSTA360_AMBARELLA_VID_MSC && pid == INSTA360_AMBARELLA_PID_MSC) {
        if (out_mode) *out_mode = INSTA360_AIR_USB_MODE_MSC;
        return true;
    }
    return false;
}

static void populate_device_info(libusb_device *usb_dev,
                                 const struct libusb_device_descriptor *desc,
                                 insta360_air_usb_mode_t mode,
                                 insta360_air_device_info_t *info) {
    memset(info, 0, sizeof(*info));
    info->vid = desc->idVendor;
    info->pid = desc->idProduct;
    info->bus_number = libusb_get_bus_number(usb_dev);
    info->device_address = libusb_get_device_address(usb_dev);
    info->detected_mode = mode;

    /* Default fallback strings from USB descriptor specification */
    snprintf(info->manufacturer, sizeof(info->manufacturer), "Arashi Vision");
    snprintf(info->product, sizeof(info->product), "Insta360 Air");

    libusb_device_handle *h = NULL;
    if (libusb_open(usb_dev, &h) == 0 && h) {
        if (desc->iManufacturer) {
            libusb_get_string_descriptor_ascii(h, desc->iManufacturer,
                                               (unsigned char *)info->manufacturer,
                                               sizeof(info->manufacturer));
        }
        if (desc->iProduct) {
            libusb_get_string_descriptor_ascii(h, desc->iProduct,
                                               (unsigned char *)info->product,
                                               sizeof(info->product));
        }
        if (desc->iSerialNumber) {
            libusb_get_string_descriptor_ascii(h, desc->iSerialNumber,
                                               (unsigned char *)info->serial_number,
                                               sizeof(info->serial_number));
        }
        libusb_close(h);
    }
}

int insta360_air_list_devices(insta360_air_ctx_t *ctx,
                              insta360_air_device_info_t *out_list,
                              size_t max_devices) {
    if (!ctx || !ctx->usb_ctx) return INSTA360_AIR_ERR_INVALID_ARG;

    libusb_device **devs = NULL;
    ssize_t cnt = libusb_get_device_list(ctx->usb_ctx, &devs);
    if (cnt < 0) return (int)map_libusb_error((int)cnt);

    int found = 0;
    for (ssize_t i = 0; i < cnt; ++i) {
        struct libusb_device_descriptor desc;
        if (libusb_get_device_descriptor(devs[i], &desc) != 0) continue;

        insta360_air_usb_mode_t mode = INSTA360_AIR_USB_MODE_UVC;
        if (match_insta360_air_vid_pid(desc.idVendor, desc.idProduct, &mode)) {
            if (out_list && (size_t)found < max_devices) {
                populate_device_info(devs[i], &desc, mode, &out_list[found]);
            }
            found++;
        }
    }

    libusb_free_device_list(devs, 1);
    return found;
}

insta360_air_error_t insta360_air_open_with_transport(const insta360_air_transport_t *transport,
                                                      const insta360_air_device_info_t *info,
                                                      insta360_air_dev_t **out_dev) {
    if (!transport || !transport->control_transfer || !transport->bulk_transfer || !out_dev) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    insta360_air_dev_t *dev = (insta360_air_dev_t *)calloc(1, sizeof(*dev));
    if (!dev) return INSTA360_AIR_ERR_NO_MEM;

    dev->transport = *transport;
    dev->owns_transport = false;
    atomic_init(&dev->streaming, false);
    dev->thread_joined = true;

    if (info) {
        dev->info = *info;
    } else {
        dev->info.vid = INSTA360_AIR_VID;
        dev->info.pid = INSTA360_AIR_PID_UVC;
        dev->info.detected_mode = INSTA360_AIR_USB_MODE_UVC;
        snprintf(dev->info.manufacturer, sizeof(dev->info.manufacturer), "Arashi Vision");
        snprintf(dev->info.product, sizeof(dev->info.product), "Insta360 Air");
    }

    *out_dev = dev;
    return INSTA360_AIR_OK;
}

insta360_air_error_t insta360_air_open(insta360_air_ctx_t *ctx,
                                       int device_index,
                                       insta360_air_dev_t **out_dev) {
    if (!ctx || !ctx->usb_ctx || device_index < 0 || !out_dev) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

    libusb_device **devs = NULL;
    ssize_t cnt = libusb_get_device_list(ctx->usb_ctx, &devs);
    if (cnt < 0) return map_libusb_error((int)cnt);

    libusb_device *target = NULL;
    struct libusb_device_descriptor target_desc;
    insta360_air_usb_mode_t target_mode = INSTA360_AIR_USB_MODE_UVC;
    int match_idx = 0;

    for (ssize_t i = 0; i < cnt; ++i) {
        struct libusb_device_descriptor desc;
        if (libusb_get_device_descriptor(devs[i], &desc) != 0) continue;

        insta360_air_usb_mode_t mode = INSTA360_AIR_USB_MODE_UVC;
        if (match_insta360_air_vid_pid(desc.idVendor, desc.idProduct, &mode)) {
            if (match_idx == device_index) {
                target = devs[i];
                target_desc = desc;
                target_mode = mode;
                break;
            }
            match_idx++;
        }
    }

    if (!target) {
        libusb_free_device_list(devs, 1);
        return INSTA360_AIR_ERR_NOT_FOUND;
    }

    libusb_device_handle *handle = NULL;
    int rc = libusb_open(target, &handle);
    if (rc < 0) {
        libusb_free_device_list(devs, 1);
        return map_libusb_error(rc);
    }

    insta360_air_device_info_t info;
    populate_device_info(target, &target_desc, target_mode, &info);
    libusb_free_device_list(devs, 1);

    /* Enable automatic kernel driver detachment (e.g. uvcvideo on Linux) */
    libusb_set_auto_detach_kernel_driver(handle, 1);

    libusb_transport_impl_t *tp_impl = (libusb_transport_impl_t *)calloc(1, sizeof(*tp_impl));
    if (!tp_impl) {
        libusb_close(handle);
        return INSTA360_AIR_ERR_NO_MEM;
    }
    tp_impl->handle = handle;

    rc = libusb_claim_interface(handle, INSTA360_AIR_IFACE_VC);
    if (rc < 0) {
        free(tp_impl);
        libusb_close(handle);
        return map_libusb_error(rc);
    }
    tp_impl->claimed_vc = true;

    if (target_mode == INSTA360_AIR_USB_MODE_UVC) {
        rc = libusb_claim_interface(handle, INSTA360_AIR_IFACE_VS);
        if (rc < 0) {
            libusb_release_interface(handle, INSTA360_AIR_IFACE_VC);
            free(tp_impl);
            libusb_close(handle);
            return map_libusb_error(rc);
        }
        tp_impl->claimed_vs = true;
    }

    insta360_air_transport_t transport = {
        .impl             = tp_impl,
        .control_transfer = libusb_tp_control_transfer,
        .bulk_transfer    = libusb_tp_bulk_transfer,
        .clear_halt       = libusb_tp_clear_halt,
        .close            = libusb_tp_close
    };

    insta360_air_dev_t *dev = NULL;
    insta360_air_error_t err = insta360_air_open_with_transport(&transport, &info, &dev);
    if (err != INSTA360_AIR_OK) {
        libusb_tp_close(tp_impl);
        return err;
    }

    dev->ctx = ctx;
    dev->owns_transport = true;
    *out_dev = dev;
    return INSTA360_AIR_OK;
}

void insta360_air_close(insta360_air_dev_t *dev) {
    if (!dev) return;
    insta360_air_stop_stream(dev);
    if (dev->transport.close) {
        dev->transport.close(dev->transport.impl);
    }
    free(dev);
}

insta360_air_error_t insta360_air_get_device_info(const insta360_air_dev_t *dev,
                                                  insta360_air_device_info_t *out_info) {
    if (!dev || !out_info) return INSTA360_AIR_ERR_INVALID_ARG;
    *out_info = dev->info;
    return INSTA360_AIR_OK;
}
