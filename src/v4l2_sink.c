#include <stdlib.h>
#include <string.h>
#include "insta360_air.h"

#ifdef __linux__
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/videodev2.h>
#endif

struct insta360_air_v4l2_sink {
    int      fd;
    uint16_t width;
    uint16_t height;
};

insta360_air_error_t insta360_air_v4l2_sink_open(const char *device_path,
                                                 uint16_t width,
                                                 uint16_t height,
                                                 insta360_air_v4l2_sink_t **out_sink) {
    if (!device_path || width == 0 || height == 0 || !out_sink) {
        return INSTA360_AIR_ERR_INVALID_ARG;
    }

#ifdef __linux__
    int fd = open(device_path, O_RDWR);
    if (fd < 0) {
        return INSTA360_AIR_ERR_ACCESS;
    }

    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type                = V4L2_BUF_TYPE_VIDEO_OUTPUT;
    fmt.fmt.pix.width       = width;
    fmt.fmt.pix.height      = height;
    fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_RGB24;
    fmt.fmt.pix.sizeimage   = (uint32_t)width * (uint32_t)height * 3U;
    fmt.fmt.pix.field       = V4L2_FIELD_NONE;
    fmt.fmt.pix.colorspace  = V4L2_COLORSPACE_SRGB;

    if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
        close(fd);
        return INSTA360_AIR_ERR_IO;
    }

    insta360_air_v4l2_sink_t *sink = (insta360_air_v4l2_sink_t *)calloc(1, sizeof(*sink));
    if (!sink) {
        close(fd);
        return INSTA360_AIR_ERR_NO_MEM;
    }
    sink->fd     = fd;
    sink->width  = width;
    sink->height = height;
    *out_sink = sink;
    return INSTA360_AIR_OK;
#else
    (void)device_path;
    (void)width;
    (void)height;
    (void)out_sink;
    return INSTA360_AIR_ERR_NOT_SUPPORTED;
#endif
}

insta360_air_error_t insta360_air_v4l2_sink_write_rgb24(insta360_air_v4l2_sink_t *sink,
                                                        const uint8_t *rgb24_data,
                                                        size_t data_len) {
    if (!sink || !rgb24_data) return INSTA360_AIR_ERR_INVALID_ARG;

    size_t expected = (size_t)sink->width * (size_t)sink->height * 3U;
    if (data_len < expected) return INSTA360_AIR_ERR_INVALID_ARG;

#ifdef __linux__
    ssize_t written = write(sink->fd, rgb24_data, expected);
    if (written != (ssize_t)expected) {
        return INSTA360_AIR_ERR_IO;
    }
    return INSTA360_AIR_OK;
#else
    return INSTA360_AIR_ERR_NOT_SUPPORTED;
#endif
}

void insta360_air_v4l2_sink_close(insta360_air_v4l2_sink_t *sink) {
    if (!sink) return;
#ifdef __linux__
    if (sink->fd >= 0) {
        close(sink->fd);
    }
#endif
    free(sink);
}
