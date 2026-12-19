/* Shared helpers for quirewise-heif tests: fixture loading, synthetic pixel
 * patterns, PSNR and independent reference transforms. */
#include "test_util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_checks = 0;
int g_failures = 0;
const char *g_data_dir = ".";

void test_set_data_dir(const char *dir)
{
    if (dir && dir[0]) g_data_dir = dir;
}

static int make_path(const char *relative, char *out, size_t cap)
{
    int written = snprintf(out, cap, "%s/%s", g_data_dir, relative ? relative : "");
    return written > 0 && (size_t)written < cap;
}

int test_has_file(const char *relative)
{
    char path[1024];
    FILE *file;
    if (!make_path(relative, path, sizeof(path))) return 0;
    file = fopen(path, "rb");
    if (!file) return 0;
    fclose(file);
    return 1;
}

uint8_t *test_read_file(const char *relative, size_t *out_size)
{
    char path[1024];
    FILE *file;
    long length;
    uint8_t *data;

    if (out_size) *out_size = 0;
    if (!make_path(relative, path, sizeof(path))) return NULL;
    file = fopen(path, "rb");
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }
    length = ftell(file);
    if (length < 0) {
        fclose(file);
        return NULL;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    data = (uint8_t *)malloc((size_t)length ? (size_t)length : 1u);
    if (!data) {
        fclose(file);
        return NULL;
    }
    if (length > 0 && fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    if (out_size) *out_size = (size_t)length;
    return data;
}

uint32_t test_hash32(const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t hash = 2166136261u;
    size_t index;
    for (index = 0; index < size; ++index) {
        hash ^= bytes[index];
        hash *= 16777619u;
    }
    return hash;
}

static uint8_t clamp_byte(int value)
{
    if (value < 0) return 0;
    if (value > 255) return 255;
    return (uint8_t)value;
}

void test_rgb_pattern(uint8_t *rgb, uint32_t width, uint32_t height, int kind)
{
    uint32_t x;
    uint32_t y;
    for (y = 0; y < height; ++y) {
        for (x = 0; x < width; ++x) {
            uint8_t *p = rgb + ((size_t)y * width + x) * 3u;
            if (kind == 0) {
                /* smooth gradient */
                p[0] = clamp_byte((int)((x * 255u) / (width > 1u ? width - 1u : 1u)));
                p[1] = clamp_byte((int)((y * 255u) / (height > 1u ? height - 1u : 1u)));
                p[2] = clamp_byte((int)(((x + y) * 255u) /
                                        (width + height > 2u ? width + height - 2u : 1u)));
            } else if (kind == 1) {
                /* smooth colour ramp: red/cyan across, blue down */
                int rx = (int)((x * 255u) / (width > 1u ? width - 1u : 1u));
                int gy = (int)((y * 255u) / (height > 1u ? height - 1u : 1u));
                p[0] = clamp_byte(rx);
                p[1] = clamp_byte(255 - rx);
                p[2] = clamp_byte(gy);
            } else if (kind == 2) {
                /* checkerboard */
                int on = (((x / 4u) + (y / 4u)) & 1u) != 0u;
                p[0] = on ? 230 : 20;
                p[1] = on ? 40 : 210;
                p[2] = on ? 90 : 60;
            } else {
                /* deterministic pseudo-random texture */
                uint32_t state = (x * 73856093u) ^ (y * 19349663u) ^
                                 ((uint32_t)kind * 83492791u);
                state ^= state >> 13;
                state *= 1274126177u;
                state ^= state >> 16;
                p[0] = (uint8_t)(state & 0xFFu);
                p[1] = (uint8_t)((state >> 8) & 0xFFu);
                p[2] = (uint8_t)((state >> 16) & 0xFFu);
            }
        }
    }
}

double test_rgb_psnr(const uint8_t *a, const uint8_t *b, size_t byte_count,
                     int *out_max_diff)
{
    double sum = 0.0;
    int max_diff = 0;
    size_t index;
    for (index = 0; index < byte_count; ++index) {
        int diff = (int)a[index] - (int)b[index];
        if (diff < 0) diff = -diff;
        if (diff > max_diff) max_diff = diff;
        sum += (double)diff * (double)diff;
    }
    if (out_max_diff) *out_max_diff = max_diff;
    if (sum == 0.0) return 100.0;
    return 10.0 * log10(255.0 * 255.0 / (sum / (double)byte_count));
}

int test_rgb_equal(const uint8_t *a, const uint8_t *b, size_t byte_count)
{
    return memcmp(a, b, byte_count) == 0;
}

void test_rotate_rgb(const uint8_t *src, uint32_t w, uint32_t h, int angle,
                     uint8_t *dst)
{
    uint32_t x;
    uint32_t y;
    if (angle == 90) {
        /* dst is h wide and w high */
        for (y = 0; y < w; ++y) {
            for (x = 0; x < h; ++x) {
                uint32_t sx = w - 1u - y;
                uint32_t sy = x;
                memcpy(dst + ((size_t)y * h + x) * 3u,
                       src + ((size_t)sy * w + sx) * 3u, 3u);
            }
        }
    } else if (angle == 180) {
        for (y = 0; y < h; ++y) {
            for (x = 0; x < w; ++x) {
                uint32_t sx = w - 1u - x;
                uint32_t sy = h - 1u - y;
                memcpy(dst + ((size_t)y * w + x) * 3u,
                       src + ((size_t)sy * w + sx) * 3u, 3u);
            }
        }
    } else if (angle == 270) {
        /* dst is h wide and w high */
        for (y = 0; y < w; ++y) {
            for (x = 0; x < h; ++x) {
                uint32_t sx = y;
                uint32_t sy = h - 1u - x;
                memcpy(dst + ((size_t)y * h + x) * 3u,
                       src + ((size_t)sy * w + sx) * 3u, 3u);
            }
        }
    }
}

void test_mirror_rgb(const uint8_t *src, uint32_t w, uint32_t h, int axis,
                     uint8_t *dst)
{
    uint32_t x;
    uint32_t y;
    for (y = 0; y < h; ++y) {
        for (x = 0; x < w; ++x) {
            uint32_t sx = axis == 0 ? w - 1u - x : x;
            uint32_t sy = axis == 0 ? y : h - 1u - y;
            memcpy(dst + ((size_t)y * w + x) * 3u,
                   src + ((size_t)sy * w + sx) * 3u, 3u);
        }
    }
}

void test_crop_rgb(const uint8_t *src, uint32_t w, uint32_t h, uint32_t left,
                   uint32_t top, uint32_t cw, uint32_t ch, uint8_t *dst)
{
    uint32_t y;
    for (y = 0; y < ch; ++y) {
        memcpy(dst + (size_t)y * cw * 3u,
               src + ((size_t)(top + y) * w + left) * 3u, (size_t)cw * 3u);
    }
}
