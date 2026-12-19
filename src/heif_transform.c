/* Transformative properties for quirewise-heif: clean aperture (clap),
 * rotation (irot) and mirroring (imir), applied in item property association
 * order.  MIAF (and therefore AVIF) writers associate clap, irot, imir in that
 * order; the parser preserves whatever order the file uses.
 *
 * Both RGB24 and planar 8-bit YUV images are supported.  For 4:2:0 YUV the
 * operations require chroma-aligned geometry: clean aperture offsets/sizes
 * and 90/270 degree rotations need even luma dimensions; callers that need
 * exact odd-dimension transforms use the RGB24 output instead. */
#include "heif_internal.h"

#include <stdlib.h>
#include <string.h>

void heif_raw_free(HeifRawImage *image)
{
    int plane;
    if (!image) return;
    free(image->rgb);
    for (plane = 0; plane < 3; ++plane) free(image->planes[plane]);
    memset(image, 0, sizeof(*image));
}

static uint8_t *plane_alloc(uint32_t w, uint32_t h, size_t px)
{
    size_t count;
    size_t bytes;
    if (w == 0u || h == 0u) return NULL;
    if (!heif_mul_size(w, h, &count) || !heif_mul_size(count, px, &bytes))
        return NULL;
    return (uint8_t *)malloc(bytes ? bytes : 1u);
}

static uint8_t *plane_rotate(const uint8_t *src, uint32_t w, uint32_t h,
                             size_t px, int angle, uint32_t *out_w,
                             uint32_t *out_h)
{
    uint32_t ow;
    uint32_t oh;
    uint32_t x;
    uint32_t y;
    uint8_t *dst;

    if (angle != 90 && angle != 180 && angle != 270) return NULL;
    ow = angle == 180 ? w : h;
    oh = angle == 180 ? h : w;
    dst = plane_alloc(ow, oh, px);
    if (!dst) return NULL;
    for (y = 0; y < oh; ++y) {
        uint8_t *row = dst + (size_t)y * ow * px;
        for (x = 0; x < ow; ++x) {
            uint32_t sx;
            uint32_t sy;
            if (angle == 90) {
                /* old (x, y) -> new (y, W-1-x); new (x, y) <- old (W-1-y, x) */
                sx = w - 1u - y;
                sy = x;
            } else if (angle == 180) {
                sx = w - 1u - x;
                sy = h - 1u - y;
            } else {
                /* 270: new (x, y) <- old (y, H-1-x) */
                sx = y;
                sy = h - 1u - x;
            }
            memcpy(row + (size_t)x * px,
                   src + ((size_t)sy * w + sx) * px, px);
        }
    }
    *out_w = ow;
    *out_h = oh;
    return dst;
}

static uint8_t *plane_mirror(const uint8_t *src, uint32_t w, uint32_t h,
                             size_t px, int axis)
{
    uint8_t *dst = plane_alloc(w, h, px);
    uint32_t x;
    uint32_t y;
    if (!dst) return NULL;
    for (y = 0; y < h; ++y) {
        uint8_t *row = dst + (size_t)y * w * px;
        for (x = 0; x < w; ++x) {
            uint32_t sx = axis == 0 ? w - 1u - x : x;
            uint32_t sy = axis == 0 ? y : h - 1u - y;
            memcpy(row + (size_t)x * px,
                   src + ((size_t)sy * w + sx) * px, px);
        }
    }
    return dst;
}

static uint8_t *plane_crop(const uint8_t *src, uint32_t w, uint32_t h,
                           size_t px, uint32_t left, uint32_t top,
                           uint32_t cw, uint32_t ch)
{
    uint8_t *dst;
    uint32_t y;
    if (left > w || top > h || cw > w - left || ch > h - top) return NULL;
    dst = plane_alloc(cw, ch, px);
    if (!dst) return NULL;
    for (y = 0; y < ch; ++y) {
        memcpy(dst + (size_t)y * cw * px,
               src + ((size_t)(top + y) * w + left) * px, (size_t)cw * px);
    }
    return dst;
}

/* Compute the clap rectangle in luma pixels.  The RGB path accepts odd
 * apertures, including HEIC pictures padded around a smaller visible area.
 * Returns UNSUPPORTED_CODEC for a valid but non-integral clean aperture and
 * INVALID_PROPERTY when the rectangle is outside the image or its rationals
 * are degenerate. */
static QwHeifStatus compute_clap_rect(const QwHeifItem *item, uint32_t w,
                                      uint32_t h, uint32_t *out_left,
                                      uint32_t *out_top, uint32_t *out_cw,
                                      uint32_t *out_ch)
{
    int64_t cw;
    int64_t ch;
    int64_t hoff;
    int64_t voff;
    int64_t left;
    int64_t top;

    if (!item->has_clap) return QWHEIF_ERR_INVALID_PROPERTY;
    if (item->clap_width_d == 0u || item->clap_height_d == 0u ||
        item->clap_horiz_offset_d == 0u || item->clap_vert_offset_d == 0u) {
        return QWHEIF_ERR_INVALID_PROPERTY;
    }
    if (item->clap_width_n % item->clap_width_d != 0u ||
        item->clap_height_n % item->clap_height_d != 0u) {
        return QWHEIF_ERR_UNSUPPORTED_CODEC;
    }
    cw = (int64_t)(item->clap_width_n / item->clap_width_d);
    ch = (int64_t)(item->clap_height_n / item->clap_height_d);
    if (item->clap_horiz_offset_n % (int64_t)item->clap_horiz_offset_d != 0 ||
        item->clap_vert_offset_n % (int64_t)item->clap_vert_offset_d != 0) {
        return QWHEIF_ERR_UNSUPPORTED_CODEC;
    }
    hoff = (int64_t)item->clap_horiz_offset_n /
           (int64_t)item->clap_horiz_offset_d;
    voff = (int64_t)item->clap_vert_offset_n /
           (int64_t)item->clap_vert_offset_d;
    if (cw <= 0 || ch <= 0 || cw > (int64_t)w || ch > (int64_t)h)
        return QWHEIF_ERR_INVALID_PROPERTY;
    left = ((int64_t)w - cw) / 2 + hoff;
    top = ((int64_t)h - ch) / 2 + voff;
    if (left < 0 || top < 0 || left + cw > (int64_t)w ||
        top + ch > (int64_t)h) {
        return QWHEIF_ERR_INVALID_PROPERTY;
    }
    *out_left = (uint32_t)left;
    *out_top = (uint32_t)top;
    *out_cw = (uint32_t)cw;
    *out_ch = (uint32_t)ch;
    return QWHEIF_OK;
}

static QwHeifStatus crop_rgb(HeifRawImage *img, const QwHeifItem *item)
{
    uint32_t left;
    uint32_t top;
    uint32_t cw;
    uint32_t ch;
    uint8_t *dst;
    QwHeifStatus status = compute_clap_rect(item, img->width, img->height,
                                            &left, &top, &cw, &ch);
    if (status != QWHEIF_OK) return status;
    dst = plane_crop(img->rgb, img->width, img->height, 3u, left, top, cw, ch);
    if (!dst) return QWHEIF_ERR_OUT_OF_MEMORY;
    free(img->rgb);
    img->rgb = dst;
    img->width = cw;
    img->height = ch;
    img->clap_applied = 1;
    return QWHEIF_OK;
}

static QwHeifStatus rotate_rgb(HeifRawImage *img, int angle)
{
    uint32_t ow = 0;
    uint32_t oh = 0;
    uint8_t *dst = plane_rotate(img->rgb, img->width, img->height, 3u, angle,
                                &ow, &oh);
    if (!dst) return QWHEIF_ERR_OUT_OF_MEMORY;
    free(img->rgb);
    img->rgb = dst;
    img->width = ow;
    img->height = oh;
    img->applied_rotation = (img->applied_rotation + angle) % 360;
    return QWHEIF_OK;
}

static QwHeifStatus mirror_rgb(HeifRawImage *img, int axis)
{
    uint8_t *dst = plane_mirror(img->rgb, img->width, img->height, 3u, axis);
    if (!dst) return QWHEIF_ERR_OUT_OF_MEMORY;
    free(img->rgb);
    img->rgb = dst;
    img->applied_mirror =
        axis == 0 ? QWHEIF_MIRROR_VERTICAL_AXIS : QWHEIF_MIRROR_HORIZONTAL_AXIS;
    return QWHEIF_OK;
}

static QwHeifStatus crop_yuv(HeifRawImage *img, const QwHeifItem *item)
{
    uint32_t left;
    uint32_t top;
    uint32_t cw;
    uint32_t ch;
    int subsampled = img->subsampling_x || img->subsampling_y;
    uint8_t *out[3] = { NULL, NULL, NULL };
    uint32_t plane;
    uint32_t new_w[3];
    uint32_t new_h[3];
    QwHeifStatus status = compute_clap_rect(item, img->width, img->height,
                                            &left, &top, &cw, &ch);
    if (status != QWHEIF_OK) return status;
    if (subsampled &&
        ((left & 1u) != 0u || (top & 1u) != 0u || (cw & 1u) != 0u ||
         (ch & 1u) != 0u)) {
        return QWHEIF_ERR_UNSUPPORTED_CODEC;
    }
    for (plane = 0; plane < 3u; ++plane) {
        uint32_t sx = plane == 0 ? 0u : (uint32_t)img->subsampling_x;
        uint32_t sy = plane == 0 ? 0u : (uint32_t)img->subsampling_y;
        uint32_t p_left = left >> sx;
        uint32_t p_top = top >> sy;
        uint32_t p_cw = cw >> sx;
        uint32_t p_ch = ch >> sy;
        out[plane] = plane_crop(img->planes[plane], img->plane_width[plane],
                                img->plane_height[plane], 1u, p_left, p_top,
                                p_cw, p_ch);
        if (!out[plane]) {
            for (plane = 0; plane < 3u; ++plane) free(out[plane]);
            return QWHEIF_ERR_OUT_OF_MEMORY;
        }
        new_w[plane] = p_cw;
        new_h[plane] = p_ch;
    }
    for (plane = 0; plane < 3u; ++plane) {
        free(img->planes[plane]);
        img->planes[plane] = out[plane];
        img->plane_width[plane] = new_w[plane];
        img->plane_height[plane] = new_h[plane];
        img->strides[plane] = new_w[plane];
    }
    img->width = cw;
    img->height = ch;
    img->clap_applied = 1;
    return QWHEIF_OK;
}

static QwHeifStatus rotate_yuv(HeifRawImage *img, int angle)
{
    int subsampled = img->subsampling_x || img->subsampling_y;
    uint8_t *out[3] = { NULL, NULL, NULL };
    uint32_t new_w[3];
    uint32_t new_h[3];
    uint32_t plane;
    if (angle == 180) {
        /* 180 degrees keeps every plane's subsampling alignment. */
    } else if (subsampled && ((img->width & 1u) != 0u ||
                              (img->height & 1u) != 0u)) {
        return QWHEIF_ERR_UNSUPPORTED_CODEC;
    }
    for (plane = 0; plane < 3u; ++plane) {
        out[plane] = plane_rotate(img->planes[plane], img->plane_width[plane],
                                  img->plane_height[plane], 1u, angle,
                                  &new_w[plane], &new_h[plane]);
        if (!out[plane]) {
            for (plane = 0; plane < 3u; ++plane) free(out[plane]);
            return QWHEIF_ERR_OUT_OF_MEMORY;
        }
    }
    for (plane = 0; plane < 3u; ++plane) {
        free(img->planes[plane]);
        img->planes[plane] = out[plane];
        img->plane_width[plane] = new_w[plane];
        img->plane_height[plane] = new_h[plane];
        img->strides[plane] = new_w[plane];
    }
    img->width = new_w[0];
    img->height = new_h[0];
    img->applied_rotation = (img->applied_rotation + angle) % 360;
    return QWHEIF_OK;
}

static QwHeifStatus mirror_yuv(HeifRawImage *img, int axis)
{
    uint8_t *out[3] = { NULL, NULL, NULL };
    uint32_t plane;
    for (plane = 0; plane < 3u; ++plane) {
        out[plane] = plane_mirror(img->planes[plane], img->plane_width[plane],
                                  img->plane_height[plane], 1u, axis);
        if (!out[plane]) {
            for (plane = 0; plane < 3u; ++plane) free(out[plane]);
            return QWHEIF_ERR_OUT_OF_MEMORY;
        }
    }
    for (plane = 0; plane < 3u; ++plane) {
        free(img->planes[plane]);
        img->planes[plane] = out[plane];
        img->strides[plane] = img->plane_width[plane];
    }
    img->applied_mirror =
        axis == 0 ? QWHEIF_MIRROR_VERTICAL_AXIS : QWHEIF_MIRROR_HORIZONTAL_AXIS;
    return QWHEIF_OK;
}

QwHeifStatus heif_transform_apply(const QwHeifItem *item, HeifRawImage *image)
{
    uint8_t index;
    if (!item || !image) return QWHEIF_ERR_INVALID_ARGUMENT;
    image->applied_rotation = 0;
    image->applied_mirror = QWHEIF_MIRROR_NONE;
    image->clap_applied = 0;
    for (index = 0; index < item->transform_count; ++index) {
        uint32_t op = item->transform_order[index];
        QwHeifStatus status;
        if (op == QWHEIF_PROP_CLAP) {
            status = image->is_rgb ? crop_rgb(image, item) : crop_yuv(image, item);
        } else if (op == QWHEIF_PROP_IROT) {
            int angle = (int)item->rotation * 90;
            if (angle == 0) continue;
            if (angle != 90 && angle != 180 && angle != 270)
                return QWHEIF_ERR_INVALID_PROPERTY;
            status = image->is_rgb ? rotate_rgb(image, angle)
                                   : rotate_yuv(image, angle);
        } else if (op == QWHEIF_PROP_IMIR) {
            int axis = (int)(item->mirror_axis & 1u);
            status = image->is_rgb ? mirror_rgb(image, axis)
                                   : mirror_yuv(image, axis);
        } else {
            return QWHEIF_ERR_INTERNAL;
        }
        if (status != QWHEIF_OK) return status;
    }
    return QWHEIF_OK;
}
