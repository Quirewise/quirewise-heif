/* AVIF codec path for quirewise-heif.
 *
 * Wraps the public Quirewise AV1 API (QuirewiseAv1 0.1.0) to
 *   - validate av1C configuration records and build them from encoded streams,
 *   - decode 'av01' item payloads to RGB24 or planar 8-bit YUV,
 *   - encode RGB24 pixels to an AV1 OBU stream suitable for an 'av01' item.
 * No AV1 algorithm or table lives here: every pixel operation is delegated to
 * qwav1_* entry points. */
#include "heif_internal.h"

#include <quirewise/av1/av1.h>

#include <stdlib.h>
#include <string.h>

static QwHeifStatus map_av1_status(int status)
{
    switch (status) {
    case QWAV1_OK:
        return QWHEIF_OK;
    case QWAV1_ERR_INVALID_ARGUMENT:
        return QWHEIF_ERR_INVALID_ARGUMENT;
    case QWAV1_ERR_OUT_OF_MEMORY:
        return QWHEIF_ERR_OUT_OF_MEMORY;
    case QWAV1_ERR_MALFORMED:
        return QWHEIF_ERR_MALFORMED;
    case QWAV1_ERR_TRUNCATED:
        return QWHEIF_ERR_TRUNCATED;
    case QWAV1_ERR_UNSUPPORTED_BIT_DEPTH:
        return QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH;
    case QWAV1_ERR_UNSUPPORTED_PROFILE:
    case QWAV1_ERR_UNSUPPORTED_FEATURE:
        return QWHEIF_ERR_UNSUPPORTED_CODEC;
    case QWAV1_ERR_LIMIT_EXCEEDED:
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    case QWAV1_ERR_BUFFER_TOO_SMALL:
        return QWHEIF_ERR_BUFFER_TOO_SMALL;
    default:
        return QWHEIF_ERR_INTERNAL;
    }
}

QwHeifStatus heif_av1_parse_config(const uint8_t *config, size_t size,
                                   uint8_t *out_bit_depth,
                                   uint8_t *out_chroma_format)
{
    uint8_t profile;
    uint8_t tier;
    uint8_t high_bitdepth;
    uint8_t twelve_bit;
    uint8_t monochrome;
    uint8_t subsampling_x;
    uint8_t subsampling_y;
    uint8_t chroma_sample_position;
    uint8_t delay_present;

    if (!config || !out_bit_depth || !out_chroma_format)
        return QWHEIF_ERR_INVALID_ARGUMENT;
    if (size < 4u) return QWHEIF_ERR_INVALID_PROPERTY;
    if ((config[0] >> 7) != 1u || (config[0] & 0x7Fu) != 1u)
        return QWHEIF_ERR_INVALID_PROPERTY;
    profile = (uint8_t)((config[1] >> 5) & 7u);
    tier = (uint8_t)((config[2] >> 7) & 1u);
    high_bitdepth = (uint8_t)((config[2] >> 6) & 1u);
    twelve_bit = (uint8_t)((config[2] >> 5) & 1u);
    monochrome = (uint8_t)((config[2] >> 4) & 1u);
    subsampling_x = (uint8_t)((config[2] >> 3) & 1u);
    subsampling_y = (uint8_t)((config[2] >> 2) & 1u);
    chroma_sample_position = (uint8_t)(config[2] & 3u);
    delay_present = (uint8_t)((config[3] >> 4) & 1u);

    if ((config[3] & 0xE0u) != 0u) return QWHEIF_ERR_INVALID_PROPERTY;
    if (!delay_present && (config[3] & 0x0Fu) != 0u)
        return QWHEIF_ERR_INVALID_PROPERTY;
    if (!high_bitdepth && twelve_bit != 0u) return QWHEIF_ERR_INVALID_PROPERTY;
    if (profile == 0u && (subsampling_x != 1u || subsampling_y != 1u))
        return QWHEIF_ERR_INVALID_PROPERTY;
    if (profile == 1u && (subsampling_x != 0u || subsampling_y != 0u))
        return QWHEIF_ERR_INVALID_PROPERTY;
    if (profile > 2u) return QWHEIF_ERR_INVALID_PROPERTY;
    if ((subsampling_x || subsampling_y) && chroma_sample_position == 3u)
        return QWHEIF_ERR_INVALID_PROPERTY;
    (void)tier;

    *out_bit_depth = high_bitdepth ? (twelve_bit ? 12u : 10u) : 8u;
    if (monochrome) {
        *out_chroma_format = 0u;
    } else if (subsampling_x && subsampling_y) {
        *out_chroma_format = 1u;
    } else if (subsampling_x && !subsampling_y) {
        *out_chroma_format = 2u;
    } else {
        *out_chroma_format = 3u;
    }
    return QWHEIF_OK;
}

/* Read one OBU header and payload.  Returns QWHEIF_OK or an error; `*pos` is
 * advanced past the OBU. */
static QwHeifStatus av1_next_obu(const uint8_t *data, size_t size, size_t *pos,
                                 uint8_t *out_type, const uint8_t **out_payload,
                                 size_t *out_payload_size, size_t *out_start)
{
    uint8_t header;
    uint8_t type;
    uint8_t extension;
    uint8_t has_size;
    size_t cursor;
    size_t payload_size = 0;
    size_t shift = 0;
    int terminated = 0;

    if (!data || !pos || *pos >= size) return QWHEIF_ERR_MALFORMED;
    if (out_start) *out_start = *pos;
    header = data[*pos];
    if ((header & 0x80u) != 0u || (header & 0x01u) != 0u)
        return QWHEIF_ERR_MALFORMED;
    type = (uint8_t)((header >> 3) & 0x0Fu);
    extension = (uint8_t)((header >> 2) & 1u);
    has_size = (uint8_t)((header >> 1) & 1u);
    cursor = *pos + 1u;
    if (extension) {
        if (cursor >= size) return QWHEIF_ERR_TRUNCATED;
        cursor += 1u;
    }
    if (has_size) {
        uint32_t value = 0;
        while (cursor < size && shift < 32u) {
            uint8_t byte = data[cursor++];
            value |= (uint32_t)(byte & 0x7Fu) << shift;
            shift += 7u;
            if ((byte & 0x80u) == 0u) {
                terminated = 1;
                break;
            }
        }
        if (cursor >= size && !terminated) return QWHEIF_ERR_TRUNCATED;
        if (!terminated) return QWHEIF_ERR_MALFORMED;
        payload_size = value;
    } else {
        payload_size = size - cursor;
    }
    if (payload_size > size - cursor) return QWHEIF_ERR_TRUNCATED;
    if (out_type) *out_type = type;
    if (out_payload) *out_payload = data + cursor;
    if (out_payload_size) *out_payload_size = payload_size;
    *pos = cursor + payload_size;
    return QWHEIF_OK;
}

static QwHeifStatus av1_build_config(const uint8_t *obu, size_t obu_size,
                                     const QwAv1StreamInfo *info,
                                     HeifBuf *config)
{
    size_t pos = 0;
    size_t seq_start = SIZE_MAX;
    size_t seq_end = 0;
    const uint8_t *seq_payload = NULL;
    size_t seq_payload_size = 0;
    uint8_t seq_profile;
    uint8_t seq_level;
    uint8_t seq_tier = 0;
    uint8_t reduced;
    uint8_t high_bitdepth;
    uint8_t twelve_bit;
    uint8_t subsampling_x;
    uint8_t subsampling_y;
    HeifBitReader br;
    uint8_t bytes[4];

    while (pos < obu_size) {
        uint8_t type = 0;
        const uint8_t *payload = NULL;
        size_t payload_size = 0;
        size_t start = 0;
        QwHeifStatus status =
            av1_next_obu(obu, obu_size, &pos, &type, &payload, &payload_size,
                         &start);
        if (status != QWHEIF_OK) return status;
        if (type == 1u) {
            if (seq_start != SIZE_MAX) return QWHEIF_ERR_MALFORMED;
            seq_start = start;
            seq_end = pos;
            seq_payload = payload;
            seq_payload_size = payload_size;
        }
    }
    if (seq_start == SIZE_MAX) return QWHEIF_ERR_MALFORMED;

    heif_br_init(&br, seq_payload, seq_payload_size);
    seq_profile = (uint8_t)heif_br_bits(&br, 3u);
    (void)heif_br_bit(&br); /* still_picture */
    reduced = (uint8_t)heif_br_bit(&br);
    if (!reduced) {
        /* The Quirewise AV1 encoder always emits a reduced still-picture
         * header.  A full header would need the complete operating-point
         * syntax to locate seq_level_idx; reject it instead of guessing. */
        return QWHEIF_ERR_UNSUPPORTED_CODEC;
    }
    seq_level = (uint8_t)heif_br_bits(&br, 5u);
    if (br.error) return QWHEIF_ERR_MALFORMED;
    if (seq_profile != (uint8_t)info->profile)
        return QWHEIF_ERR_INTERNAL;

    high_bitdepth = (uint8_t)(info->bit_depth > 8 ? 1 : 0);
    twelve_bit = (uint8_t)(info->bit_depth > 10 ? 1 : 0);
    subsampling_x = (uint8_t)(info->subsampling_x ? 1 : 0);
    subsampling_y = (uint8_t)(info->subsampling_y ? 1 : 0);
    bytes[0] = 0x81u;
    bytes[1] = (uint8_t)((seq_profile << 5) | (seq_level & 0x1Fu));
    bytes[2] = (uint8_t)((seq_tier << 7) | (high_bitdepth << 6) |
                         (twelve_bit << 5) | ((info->monochrome ? 1u : 0u) << 4) |
                         (subsampling_x << 3) | (subsampling_y << 2) |
                         0u /* chroma_sample_position: 0 for 4:2:0 and 4:4:4 */);
    bytes[3] = 0u; /* initial_presentation_delay absent, reserved zero */
    if (!heif_buf_append(config, bytes, sizeof(bytes)))
        return QWHEIF_ERR_OUT_OF_MEMORY;
    if (!heif_buf_append(config, obu + seq_start, seq_end - seq_start))
        return QWHEIF_ERR_OUT_OF_MEMORY;
    return QWHEIF_OK;
}

static QwHeifStatus av1_copy_rgb(uint8_t **out_rgb, const uint8_t *src,
                                 size_t size)
{
    uint8_t *copy = (uint8_t *)malloc(size ? size : 1u);
    if (!copy) return QWHEIF_ERR_OUT_OF_MEMORY;
    if (size != 0u) memcpy(copy, src, size);
    *out_rgb = copy;
    return QWHEIF_OK;
}

QwHeifStatus heif_av1_decode_item(const QwHeifFile *file,
                                  const QwHeifItem *item,
                                  const QwHeifDecodeOptions *options,
                                  HeifRawImage *out)
{
    uint8_t *payload = NULL;
    size_t payload_size = 0;
    QwAv1StreamInfo info;
    QwHeifStatus status;
    int rc;
    uint8_t config_chroma;
    uint8_t stream_chroma;

    if (!file || !item || !options || !out) return QWHEIF_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!item->has_ispe) return QWHEIF_ERR_MISSING_PROPERTY;
    if (!item->has_av1c) return QWHEIF_ERR_MISSING_PROPERTY;
    if (item->has_pixi) {
        uint8_t channel;
        for (channel = 0; channel < item->channel_count; ++channel) {
            if (item->bits_per_channel[channel] != 8u)
                return QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH;
        }
    }
    if (item->codec_bit_depth != 0u && item->codec_bit_depth != 8u)
        return QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH;
    if (item->width > options->max_width || item->height > options->max_height)
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    if ((uint64_t)item->width * (uint64_t)item->height > options->max_pixels)
        return QWHEIF_ERR_LIMIT_EXCEEDED;

    status = heif_item_payload_copy(file, item, &payload, &payload_size);
    if (status != QWHEIF_OK) return status;

    memset(&info, 0, sizeof(info));
    rc = qwav1_parse(payload, payload_size, &info);
    if (rc != QWAV1_OK) {
        status = map_av1_status(rc);
        goto fail;
    }
    if (info.bit_depth != 8) {
        status = QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH;
        goto fail;
    }
    if (info.profile != 0 && info.profile != 1) {
        status = QWHEIF_ERR_UNSUPPORTED_CODEC;
        goto fail;
    }
    if (info.width != (int32_t)item->width || info.height != (int32_t)item->height) {
        status = QWHEIF_ERR_INVALID_PROPERTY;
        goto fail;
    }
    stream_chroma = info.monochrome
                        ? 0u
                        : (info.subsampling_x && info.subsampling_y
                               ? 1u
                               : (info.subsampling_x ? 2u : 3u));
    config_chroma = item->codec_chroma_format;
    if (config_chroma != 0xFFu && config_chroma != stream_chroma) {
        status = QWHEIF_ERR_INVALID_PROPERTY;
        goto fail;
    }
    if (item->codec_bit_depth != 0u && item->codec_bit_depth != (uint8_t)info.bit_depth) {
        status = QWHEIF_ERR_INVALID_PROPERTY;
        goto fail;
    }

    out->width = (uint32_t)info.width;
    out->height = (uint32_t)info.height;
    out->bit_depth = 8;
    out->subsampling_x = info.subsampling_x;
    out->subsampling_y = info.subsampling_y;
    out->full_range = info.full_range;
    out->matrix_coefficients = info.matrix_coefficients;
    out->color_primaries = info.color_primaries;
    out->transfer_characteristics = info.transfer_characteristics;

    if (options->output_format == QWHEIF_OUTPUT_YUV8) {
        QwAv1Image image;
        int32_t plane;
        uint32_t plane_w[3];
        uint32_t plane_h[3];
        uint32_t row;
        memset(&image, 0, sizeof(image));
        rc = qwav1_decode(payload, payload_size, &image);
        if (rc != QWAV1_OK) {
            status = map_av1_status(rc);
            goto fail;
        }
        if (image.bit_depth != 8 || image.width != (int32_t)out->width ||
            image.height != (int32_t)out->height) {
            qwav1_image_free(&image);
            status = QWHEIF_ERR_INTERNAL;
            goto fail;
        }
        plane_w[0] = (uint32_t)image.width;
        plane_h[0] = (uint32_t)image.height;
        plane_w[1] = plane_w[2] =
            (uint32_t)(((int32_t)image.width + (1 << image.subsampling_x) - 1) >>
                       image.subsampling_x);
        plane_h[1] = plane_h[2] =
            (uint32_t)(((int32_t)image.height + (1 << image.subsampling_y) - 1) >>
                       image.subsampling_y);
        for (plane = 0; plane < 3; ++plane) {
            size_t bytes;
            uint8_t *buffer;
            if (!heif_mul_size(plane_w[plane], plane_h[plane], &bytes)) {
                qwav1_image_free(&image);
                status = QWHEIF_ERR_LIMIT_EXCEEDED;
                goto fail;
            }
            buffer = (uint8_t *)malloc(bytes ? bytes : 1u);
            if (!buffer) {
                qwav1_image_free(&image);
                status = QWHEIF_ERR_OUT_OF_MEMORY;
                goto fail;
            }
            for (row = 0; row < plane_h[plane]; ++row) {
                const uint16_t *src =
                    image.planes[plane] +
                    (size_t)row * (size_t)image.strides[plane];
                uint8_t *dst = buffer + (size_t)row * plane_w[plane];
                uint32_t column;
                for (column = 0; column < plane_w[plane]; ++column)
                    dst[column] = (uint8_t)src[column];
            }
            out->planes[plane] = buffer;
            out->plane_width[plane] = plane_w[plane];
            out->plane_height[plane] = plane_h[plane];
            out->strides[plane] = plane_w[plane];
        }
        out->is_rgb = 0;
        qwav1_image_free(&image);
    } else {
        uint8_t *rgb = NULL;
        int32_t rgb_w = 0;
        int32_t rgb_h = 0;
        size_t rgb_size;
        rc = qwav1_decode_rgb8(payload, payload_size, &rgb, &rgb_w, &rgb_h);
        if (rc != QWAV1_OK) {
            status = map_av1_status(rc);
            goto fail;
        }
        if (rgb_w != (int32_t)out->width || rgb_h != (int32_t)out->height) {
            qwav1_buffer_free(rgb);
            status = QWHEIF_ERR_INTERNAL;
            goto fail;
        }
        if (!heif_mul_size(out->width, out->height, &rgb_size) ||
            rgb_size > SIZE_MAX / 3u) {
            qwav1_buffer_free(rgb);
            status = QWHEIF_ERR_LIMIT_EXCEEDED;
            goto fail;
        }
        rgb_size *= 3u;
        status = av1_copy_rgb(&out->rgb, rgb, rgb_size);
        qwav1_buffer_free(rgb);
        if (status != QWHEIF_OK) goto fail;
        out->is_rgb = 1;
    }
    free(payload);
    return QWHEIF_OK;

fail:
    free(payload);
    heif_raw_free(out);
    return status;
}

QwHeifStatus heif_av1_encode_rgb(const uint8_t *rgb, size_t rgb_size,
                                 uint32_t width, uint32_t height,
                                 int32_t quality, HeifEncodedImage *out)
{
    QwAv1EncodeOptions options = QWAV1_ENCODE_OPTIONS_INIT;
    QwAv1StreamInfo info;
    uint8_t *obu = NULL;
    size_t obu_size = 0;
    QwHeifStatus status;
    int rc;

    if (!rgb || !out) return QWHEIF_ERR_INVALID_ARGUMENT;
    if (quality >= 0) options.qindex = quality;
    rc = qwav1_encode_rgb8(rgb, rgb_size, (int32_t)width, (int32_t)height,
                           &options, &obu, &obu_size);
    if (rc != QWAV1_OK) return map_av1_status(rc);
    if (!obu || obu_size == 0u) {
        qwav1_buffer_free(obu);
        return QWHEIF_ERR_INTERNAL;
    }
    memset(&info, 0, sizeof(info));
    rc = qwav1_parse(obu, obu_size, &info);
    if (rc != QWAV1_OK) {
        qwav1_buffer_free(obu);
        return map_av1_status(rc);
    }
    if (info.bit_depth != 8 || info.width != (int32_t)width ||
        info.height != (int32_t)height) {
        qwav1_buffer_free(obu);
        return QWHEIF_ERR_INTERNAL;
    }
    status = av1_build_config(obu, obu_size, &info, &out->config);
    if (status != QWHEIF_OK) {
        qwav1_buffer_free(obu);
        return status;
    }
    if (!heif_buf_append(&out->payload, obu, obu_size)) {
        qwav1_buffer_free(obu);
        return QWHEIF_ERR_OUT_OF_MEMORY;
    }
    qwav1_buffer_free(obu);
    out->color_primaries = (uint8_t)(info.color_primaries & 0xFF);
    out->transfer_characteristics =
        (uint8_t)(info.transfer_characteristics & 0xFF);
    out->matrix_coefficients = (uint8_t)(info.matrix_coefficients & 0xFF);
    out->full_range = (uint8_t)(info.full_range ? 1 : 0);
    out->has_colr = 1;
    return QWHEIF_OK;
}
