/* HEIC codec path for quirewise-heif.
 *
 * Wraps the public Quirewise HEVC API (quirewise-hevc 0.1.0) to
 *   - validate hvcC configuration records and build them from Annex-B output,
 *   - assemble Annex-B streams from hvcC parameter sets plus length-prefixed
 *     item payload NAL units,
 *   - decode 'hvc1'/'hev1' item payloads to RGB24 or planar 8-bit 4:2:0 YUV,
 *   - encode 8-bit 4:2:0 intra frames from RGB24 pixels.
 * All HEVC syntax and reconstruction is delegated to qwhevc_* entry points. */
#include "heif_internal.h"

#include <quirewise/hevc/hevc.h>

#include <stdlib.h>
#include <string.h>

#define HEIF_HEVC_MAX_NALS 32u

typedef struct HevcNal {
    const uint8_t *data;
    size_t size;
} HevcNal;

static QwHeifStatus map_hevc_status(QwHevcStatus status)
{
    switch (status) {
    case QWHEVC_OK:
        return QWHEIF_OK;
    case QWHEVC_ERR_INVALID_ARGUMENT:
        return QWHEIF_ERR_INVALID_ARGUMENT;
    case QWHEVC_ERR_INVALID_DATA:
        return QWHEIF_ERR_MALFORMED;
    case QWHEVC_ERR_TRUNCATED:
        return QWHEIF_ERR_TRUNCATED;
    case QWHEVC_ERR_UNSUPPORTED:
        return QWHEIF_ERR_UNSUPPORTED_CODEC;
    case QWHEVC_ERR_RESOURCE:
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    default:
        return QWHEIF_ERR_INTERNAL;
    }
}

QwHeifStatus heif_hevc_parse_config(const uint8_t *config, size_t size,
                                    uint8_t *out_bit_depth,
                                    uint8_t *out_chroma_format,
                                    uint8_t *out_length_size)
{
    size_t pos;
    uint8_t array_count;
    uint8_t array;
    uint8_t luma_depth;
    uint8_t chroma_depth;
    uint8_t chroma;
    uint8_t length_size;

    if (!config || !out_bit_depth || !out_chroma_format || !out_length_size)
        return QWHEIF_ERR_INVALID_ARGUMENT;
    if (size < 23u || config[0] != 1u) return QWHEIF_ERR_INVALID_PROPERTY;
    length_size = (uint8_t)((config[21] & 3u) + 1u);
    if (length_size != 1u && length_size != 2u && length_size != 4u)
        return QWHEIF_ERR_INVALID_PROPERTY;
    chroma = (uint8_t)(config[16] & 3u);
    luma_depth = (uint8_t)(8u + (config[17] & 7u));
    chroma_depth = (uint8_t)(8u + (config[18] & 7u));
    if (luma_depth != chroma_depth) return QWHEIF_ERR_INVALID_PROPERTY;
    array_count = config[22];
    pos = 23u;
    for (array = 0; array < array_count; ++array) {
        uint16_t nal_count;
        uint16_t index;
        if (pos > size || size - pos < 3u) return QWHEIF_ERR_INVALID_PROPERTY;
        pos += 1u; /* array_completeness + reserved + NAL_unit_type */
        nal_count = heif_u16be(config + pos);
        pos += 2u;
        for (index = 0; index < nal_count; ++index) {
            uint16_t nal_size;
            if (pos > size || size - pos < 2u)
                return QWHEIF_ERR_INVALID_PROPERTY;
            nal_size = heif_u16be(config + pos);
            pos += 2u;
            if (nal_size == 0u || nal_size > size - pos)
                return QWHEIF_ERR_INVALID_PROPERTY;
            pos += nal_size;
        }
    }
    if (pos != size) return QWHEIF_ERR_INVALID_PROPERTY;
    *out_bit_depth = luma_depth;
    *out_chroma_format = chroma;
    *out_length_size = length_size;
    return QWHEIF_OK;
}

static int hevc_nal_type(const HevcNal *nal)
{
    return (int)((nal->data[0] >> 1) & 0x3Fu);
}

static QwHeifStatus hevc_split_annexb(const uint8_t *data, size_t size,
                                      HevcNal *nals, size_t max_nals,
                                      size_t *out_count)
{
    size_t pos = 0;
    size_t count = 0;
    int found = 0;

    if (!data || !nals || !out_count) return QWHEIF_ERR_INVALID_ARGUMENT;
    while (pos + 3u <= size) {
        if (data[pos] == 0u && data[pos + 1u] == 0u) {
            if (data[pos + 2u] == 1u) {
                pos += 3u;
                found = 1;
                break;
            }
            if (data[pos + 2u] == 0u && pos + 4u <= size &&
                data[pos + 3u] == 1u) {
                pos += 4u;
                found = 1;
                break;
            }
        }
        ++pos;
    }
    if (!found) return QWHEIF_ERR_MALFORMED;
    while (pos < size) {
        size_t end = pos;
        size_t next = size;
        size_t nal_end;
        while (end + 2u < size) {
            if (data[end] == 0u && data[end + 1u] == 0u) {
                if (data[end + 2u] == 1u) {
                    next = end;
                    break;
                }
                if (end + 3u < size && data[end + 2u] == 0u &&
                    data[end + 3u] == 1u) {
                    next = end;
                    break;
                }
            }
            ++end;
        }
        nal_end = next;
        while (nal_end > pos && data[nal_end - 1u] == 0u) --nal_end;
        if (nal_end > pos) {
            if (count >= max_nals) return QWHEIF_ERR_LIMIT_EXCEEDED;
            nals[count].data = data + pos;
            nals[count].size = nal_end - pos;
            ++count;
        }
        if (next == size) break;
        if (next + 3u < size && data[next + 2u] == 0u &&
            data[next + 3u] == 1u) {
            pos = next + 4u;
        } else {
            pos = next + 3u;
        }
    }
    *out_count = count;
    return count != 0u ? QWHEIF_OK : QWHEIF_ERR_MALFORMED;
}

/* Remove emulation prevention bytes from an EBSP into a newly allocated
 * RBSP buffer. */
static uint8_t *hevc_ebsp_to_rbsp(const uint8_t *data, size_t size,
                                  size_t *out_size)
{
    uint8_t *rbsp;
    size_t pos;
    size_t out = 0;
    int zeros = 0;

    if (!data || !out_size) return NULL;
    rbsp = (uint8_t *)malloc(size ? size : 1u);
    if (!rbsp) return NULL;
    for (pos = 0; pos < size; ++pos) {
        uint8_t byte = data[pos];
        if (zeros >= 2 && byte == 3u) {
            zeros = 0;
            continue;
        }
        rbsp[out++] = byte;
        if (byte == 0u) {
            ++zeros;
        } else {
            zeros = 0;
        }
    }
    *out_size = out;
    return rbsp;
}

/* Extract the 12-byte PTL header fields from an SPS NAL unit:
 * byte1 (profile_space/tier/profile_idc) + 32-bit compatibility flags +
 * 48-bit constraint flags + 8-bit level_idc. */
static QwHeifStatus hevc_ptl_from_sps(const HevcNal *nal, uint8_t out[12])
{
    uint8_t *rbsp;
    size_t rbsp_size = 0;
    HeifBitReader br;
    uint8_t profile;
    uint32_t compat;
    uint32_t constraint_hi;
    uint32_t constraint_lo;
    uint8_t level;

    if (!nal || nal->size < 6u) return QWHEIF_ERR_INTERNAL;
    rbsp = hevc_ebsp_to_rbsp(nal->data + 2u, nal->size - 2u, &rbsp_size);
    if (!rbsp) return QWHEIF_ERR_OUT_OF_MEMORY;
    heif_br_init(&br, rbsp, rbsp_size);
    (void)heif_br_bits(&br, 4u); /* sps_video_parameter_set_id */
    (void)heif_br_bits(&br, 3u); /* sps_max_sub_layers_minus1 */
    (void)heif_br_bit(&br);      /* sps_temporal_id_nesting_flag */
    profile = (uint8_t)heif_br_bits(&br, 8u); /* space(2) tier(1) idc(5) */
    compat = heif_br_bits(&br, 32u);
    constraint_hi = heif_br_bits(&br, 32u);
    constraint_lo = heif_br_bits(&br, 16u);
    level = (uint8_t)heif_br_bits(&br, 8u);
    free(rbsp);
    if (br.error) return QWHEIF_ERR_INTERNAL;
    out[0] = profile;
    out[1] = (uint8_t)(compat >> 24);
    out[2] = (uint8_t)((compat >> 16) & 0xFFu);
    out[3] = (uint8_t)((compat >> 8) & 0xFFu);
    out[4] = (uint8_t)(compat & 0xFFu);
    out[5] = (uint8_t)(constraint_hi >> 24);
    out[6] = (uint8_t)((constraint_hi >> 16) & 0xFFu);
    out[7] = (uint8_t)((constraint_hi >> 8) & 0xFFu);
    out[8] = (uint8_t)(constraint_hi & 0xFFu);
    out[9] = (uint8_t)(constraint_lo >> 8);
    out[10] = (uint8_t)(constraint_lo & 0xFFu);
    out[11] = level;
    return QWHEIF_OK;
}

static QwHeifStatus hevc_build_hvcc(const HevcNal *nals, size_t count,
                                    HeifBuf *config)
{
    const HevcNal *vps = NULL;
    const HevcNal *sps = NULL;
    const HevcNal *pps = NULL;
    uint8_t ptl[12];
    uint8_t header[23];
    size_t index;
    QwHeifStatus status;

    for (index = 0; index < count; ++index) {
        if (nals[index].size < 2u) return QWHEIF_ERR_INTERNAL;
        switch (hevc_nal_type(&nals[index])) {
        case 32:
            if (!vps) vps = &nals[index];
            break;
        case 33:
            if (!sps) sps = &nals[index];
            break;
        case 34:
            if (!pps) pps = &nals[index];
            break;
        default:
            break;
        }
    }
    if (!sps) return QWHEIF_ERR_INTERNAL;
    status = hevc_ptl_from_sps(sps, ptl);
    if (status != QWHEIF_OK) return status;

    header[0] = 1u;
    header[1] = ptl[0];
    memcpy(header + 2, ptl + 1, 4u);
    memcpy(header + 6, ptl + 5, 6u);
    header[12] = ptl[11];
    header[13] = 0xF0u;
    header[14] = 0x00u;
    header[15] = 0xFCu;
    header[16] = 0xFDu; /* chroma_format = 1 (4:2:0) */
    header[17] = 0xF8u;
    header[18] = 0xF8u;
    header[19] = 0x00u;
    header[20] = 0x00u;
    header[21] = 0x0Fu; /* numTemporalLayers=1, nested=1, lengthSizeMinusOne=3 */
    header[22] = (uint8_t)((vps ? 1u : 0u) + 1u + 1u); /* VPS + SPS + PPS */
    if (!heif_buf_append(config, header, sizeof(header)))
        return QWHEIF_ERR_OUT_OF_MEMORY;

    for (index = 0; index < 3u; ++index) {
        const HevcNal *nal = index == 0u ? vps : (index == 1u ? sps : pps);
        uint8_t type = index == 0u ? 32u : (index == 1u ? 33u : 34u);
        if (!nal) continue;
        if (!heif_buf_u8(config, (uint8_t)(0x80u | type)) ||
            !heif_buf_u16(config, 1u) || !heif_buf_u16(config, (uint16_t)nal->size) ||
            !heif_buf_append(config, nal->data, nal->size)) {
            return QWHEIF_ERR_OUT_OF_MEMORY;
        }
    }
    return QWHEIF_OK;
}

QwHeifStatus heif_hevc_encode_rgb(const uint8_t *rgb, size_t rgb_size,
                                  uint32_t width, uint32_t height,
                                  int32_t quality, HeifEncodedImage *out)
{
    QwHevcRgbView view;
    QwHevcEncodeOptions options;
    uint8_t *annexb = NULL;
    size_t annexb_size = 0;
    HevcNal nals[HEIF_HEVC_MAX_NALS];
    size_t count = 0;
    size_t index;
    QwHeifStatus status;
    QwHevcStatus st;

    if (!rgb || !out) return QWHEIF_ERR_INVALID_ARGUMENT;
    memset(&view, 0, sizeof(view));
    view.width = width;
    view.height = height;
    view.pixels = rgb;
    view.stride = (size_t)width * 3u;
    if (rgb_size < view.stride * (size_t)height) return QWHEIF_ERR_INVALID_ARGUMENT;
    qwhevc_encode_options_init(&options);
    if (quality >= 0) {
        if (quality < QWHEVC_QP_MIN || quality > QWHEVC_QP_MAX)
            return QWHEIF_ERR_INVALID_ARGUMENT;
        options.qp = quality;
    }
    st = qwhevc_encode_rgb24(&view, &options, &annexb, &annexb_size);
    if (st != QWHEVC_OK) return map_hevc_status(st);
    status = hevc_split_annexb(annexb, annexb_size, nals, HEIF_HEVC_MAX_NALS,
                               &count);
    if (status != QWHEIF_OK) {
        qwhevc_free(annexb);
        return status;
    }
    status = hevc_build_hvcc(nals, count, &out->config);
    if (status == QWHEIF_OK) {
        for (index = 0; index < count; ++index) {
            int type = hevc_nal_type(&nals[index]);
            if (type == 32 || type == 33 || type == 34) continue;
            if (nals[index].size > 0xFFFFFFFFu ||
                !heif_buf_u32(&out->payload, (uint32_t)nals[index].size) ||
                !heif_buf_append(&out->payload, nals[index].data,
                                 nals[index].size)) {
                status = QWHEIF_ERR_OUT_OF_MEMORY;
                break;
            }
        }
    }
    qwhevc_free(annexb);
    if (status != QWHEIF_OK) return status;
    if (out->payload.size == 0u) return QWHEIF_ERR_INTERNAL;
    out->color_primaries = 2u;            /* unspecified */
    out->transfer_characteristics = 2u;   /* unspecified */
    out->matrix_coefficients = 6u;        /* BT.601 / SMPTE 170M */
    out->full_range = 0u;                 /* limited range */
    out->has_colr = 1;
    return QWHEIF_OK;
}

static QwHeifStatus hevc_build_annexb(const QwHeifItem *item,
                                      const uint8_t *payload,
                                      size_t payload_size, HeifBuf *out)
{
    const uint8_t *config = item->codec_config;
    size_t size = item->codec_config_size;
    uint8_t array_count;
    size_t pos;
    size_t pass;
    size_t sps_count = 0;
    size_t pps_count = 0;
    static const uint8_t start_code[4] = { 0, 0, 0, 1 };

    if (!config || size < 23u) return QWHEIF_ERR_INVALID_PROPERTY;
    array_count = config[22];
    for (pass = 0; pass < 2u; ++pass) {
        uint8_t array;
        size_t cursor = 23u;
        for (array = 0; array < array_count; ++array) {
            uint8_t type;
            uint16_t nal_count;
            uint16_t nal_index;
            if (cursor > size || size - cursor < 3u)
                return QWHEIF_ERR_INVALID_PROPERTY;
            type = (uint8_t)(config[cursor] & 0x3Fu);
            nal_count = heif_u16be(config + cursor + 1u);
            cursor += 3u;
            for (nal_index = 0; nal_index < nal_count; ++nal_index) {
                uint16_t nal_size;
                int parameter_set;
                if (cursor > size || size - cursor < 2u)
                    return QWHEIF_ERR_INVALID_PROPERTY;
                nal_size = heif_u16be(config + cursor);
                cursor += 2u;
                if (nal_size == 0u || nal_size > size - cursor)
                    return QWHEIF_ERR_INVALID_PROPERTY;
                parameter_set = (type == 32u || type == 33u || type == 34u);
                if (pass == 0u && parameter_set) {
                    if (type == 33u) ++sps_count;
                    if (type == 34u) ++pps_count;
                    if (!heif_buf_append(out, start_code, 4u) ||
                        !heif_buf_append(out, config + cursor, nal_size)) {
                        return QWHEIF_ERR_OUT_OF_MEMORY;
                    }
                } else if (pass == 1u && !parameter_set) {
                    if (!heif_buf_append(out, start_code, 4u) ||
                        !heif_buf_append(out, config + cursor, nal_size)) {
                        return QWHEIF_ERR_OUT_OF_MEMORY;
                    }
                }
                cursor += nal_size;
            }
        }
    }
    if (sps_count == 0u || pps_count == 0u) return QWHEIF_ERR_INVALID_PROPERTY;

    pos = 0;
    while (pos < payload_size) {
        uint32_t nal_size = 0;
        int shift;
        if (payload_size - pos < item->codec_length_size)
            return QWHEIF_ERR_TRUNCATED;
        for (shift = 0; shift < item->codec_length_size; ++shift) {
            nal_size = (nal_size << 8) | payload[pos + (size_t)shift];
        }
        pos += item->codec_length_size;
        if (nal_size == 0u) return QWHEIF_ERR_MALFORMED;
        if ((size_t)nal_size > payload_size - pos)
            return QWHEIF_ERR_TRUNCATED;
        if (!heif_buf_append(out, start_code, 4u) ||
            !heif_buf_append(out, payload + pos, nal_size)) {
            return QWHEIF_ERR_OUT_OF_MEMORY;
        }
        pos += nal_size;
    }
    return QWHEIF_OK;
}

static QwHeifStatus hevc_copy_frame_to_yuv(const QwHevcFrame *frame,
                                           HeifRawImage *out)
{
    uint32_t cw = (frame->width + 1u) / 2u;
    uint32_t ch = (frame->height + 1u) / 2u;
    uint32_t row;
    uint8_t *y;
    uint8_t *cb;
    uint8_t *cr;
    size_t y_bytes;
    size_t c_bytes;

    if (!heif_mul_size(frame->width, frame->height, &y_bytes) ||
        !heif_mul_size(cw, ch, &c_bytes)) {
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    }
    y = (uint8_t *)malloc(y_bytes ? y_bytes : 1u);
    cb = (uint8_t *)malloc(c_bytes ? c_bytes : 1u);
    cr = (uint8_t *)malloc(c_bytes ? c_bytes : 1u);
    if (!y || !cb || !cr) {
        free(y);
        free(cb);
        free(cr);
        return QWHEIF_ERR_OUT_OF_MEMORY;
    }
    for (row = 0; row < frame->height; ++row)
        memcpy(y + (size_t)row * frame->width,
               frame->y + (size_t)row * frame->y_stride, frame->width);
    for (row = 0; row < ch; ++row) {
        memcpy(cb + (size_t)row * cw, frame->cb + (size_t)row * frame->cb_stride,
               cw);
        memcpy(cr + (size_t)row * cw, frame->cr + (size_t)row * frame->cr_stride,
               cw);
    }
    out->planes[0] = y;
    out->planes[1] = cb;
    out->planes[2] = cr;
    out->plane_width[0] = frame->width;
    out->plane_height[0] = frame->height;
    out->plane_width[1] = out->plane_width[2] = cw;
    out->plane_height[1] = out->plane_height[2] = ch;
    out->strides[0] = frame->width;
    out->strides[1] = out->strides[2] = cw;
    out->is_rgb = 0;
    return QWHEIF_OK;
}

QwHeifStatus heif_hevc_decode_item(const QwHeifFile *file,
                                   const QwHeifItem *item,
                                   const QwHeifDecodeOptions *options,
                                   HeifRawImage *out)
{
    uint8_t *payload = NULL;
    size_t payload_size = 0;
    HeifBuf annexb;
    QwHeifStatus status;
    QwHevcStreamInfo info;
    QwHevcStatus st;
    int rgb_output;

    if (!file || !item || !options || !out) return QWHEIF_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!item->has_ispe) return QWHEIF_ERR_MISSING_PROPERTY;
    if (!item->has_hvcc) return QWHEIF_ERR_MISSING_PROPERTY;
    if (item->has_pixi) {
        uint8_t channel;
        for (channel = 0; channel < item->channel_count; ++channel) {
            if (item->bits_per_channel[channel] != 8u)
                return QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH;
        }
    }
    if (item->codec_bit_depth != 0u && item->codec_bit_depth != 8u)
        return QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH;
    if (item->codec_chroma_format != 1u) return QWHEIF_ERR_UNSUPPORTED_CODEC;
    if (item->width > options->max_width || item->height > options->max_height)
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    if ((uint64_t)item->width * (uint64_t)item->height > options->max_pixels)
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    rgb_output = options->output_format != QWHEIF_OUTPUT_YUV8;
    if (rgb_output && item->has_nclx &&
        (item->matrix_coefficients != 2u && item->matrix_coefficients != 5u &&
         item->matrix_coefficients != 6u)) {
        return QWHEIF_ERR_UNSUPPORTED_CODEC;
    }
    if (rgb_output && item->has_nclx && item->full_range != 0u)
        return QWHEIF_ERR_UNSUPPORTED_CODEC;

    status = heif_item_payload_copy(file, item, &payload, &payload_size);
    if (status != QWHEIF_OK) return status;

    heif_buf_init(&annexb);
    status = hevc_build_annexb(item, payload, payload_size, &annexb);
    if (status != QWHEIF_OK) goto fail;

    qwhevc_stream_info_init(&info);
    st = qwhevc_parse_stream(annexb.data, annexb.size, &info);
    if (st != QWHEVC_OK) {
        if (st == QWHEVC_ERR_UNSUPPORTED) {
            if (info.bit_depth_luma != 0u && info.bit_depth_luma != 8u)
                status = QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH;
            else
                status = QWHEIF_ERR_UNSUPPORTED_CODEC;
        } else {
            status = map_hevc_status(st);
        }
        goto fail;
    }
    if (info.bit_depth_luma != 8u || info.bit_depth_chroma != 8u) {
        status = QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH;
        goto fail;
    }
    if (info.chroma_format != QWHEVC_CHROMA_420) {
        status = QWHEIF_ERR_UNSUPPORTED_CODEC;
        goto fail;
    }
    if (info.width != item->width || info.height != item->height) {
        status = QWHEIF_ERR_INVALID_PROPERTY;
        goto fail;
    }
    if (!info.decode_supported) {
        status = QWHEIF_ERR_UNSUPPORTED_CODEC;
        goto fail;
    }

    out->width = info.width;
    out->height = info.height;
    out->bit_depth = 8;
    out->subsampling_x = 1;
    out->subsampling_y = 1;
    if (item->has_nclx) {
        out->full_range = item->full_range;
        out->matrix_coefficients = (int32_t)item->matrix_coefficients;
        out->color_primaries = (int32_t)item->color_primaries;
        out->transfer_characteristics = (int32_t)item->transfer_characteristics;
    } else {
        out->full_range = 0;
        out->matrix_coefficients = 6;
        out->color_primaries = 2;
        out->transfer_characteristics = 2;
    }

    if (rgb_output) {
        QwHevcRgbImage rgb;
        uint8_t *copy;
        size_t bytes;
        size_t row;
        memset(&rgb, 0, sizeof(rgb));
        st = qwhevc_decode_rgb24(annexb.data, annexb.size, NULL, &rgb);
        if (st != QWHEVC_OK) {
            status = map_hevc_status(st);
            qwhevc_rgb_image_free(&rgb);
            goto fail;
        }
        if (rgb.width != item->width || rgb.height != item->height) {
            qwhevc_rgb_image_free(&rgb);
            status = QWHEIF_ERR_INTERNAL;
            goto fail;
        }
        if (!heif_mul_size(out->width, out->height, &bytes) ||
            bytes > SIZE_MAX / 3u) {
            qwhevc_rgb_image_free(&rgb);
            status = QWHEIF_ERR_LIMIT_EXCEEDED;
            goto fail;
        }
        bytes *= 3u;
        copy = (uint8_t *)malloc(bytes ? bytes : 1u);
        if (!copy) {
            qwhevc_rgb_image_free(&rgb);
            status = QWHEIF_ERR_OUT_OF_MEMORY;
            goto fail;
        }
        for (row = 0; row < out->height; ++row) {
            memcpy(copy + row * (size_t)out->width * 3u,
                   rgb.pixels + row * (size_t)rgb.stride,
                   (size_t)out->width * 3u);
        }
        qwhevc_rgb_image_free(&rgb);
        out->rgb = copy;
        out->is_rgb = 1;
    } else {
        QwHevcFrame frame;
        memset(&frame, 0, sizeof(frame));
        st = qwhevc_decode(annexb.data, annexb.size, NULL, &frame);
        if (st != QWHEVC_OK) {
            status = map_hevc_status(st);
            qwhevc_frame_free(&frame);
            goto fail;
        }
        status = hevc_copy_frame_to_yuv(&frame, out);
        qwhevc_frame_free(&frame);
        if (status != QWHEIF_OK) goto fail;
    }
    heif_buf_clear(&annexb);
    free(payload);
    return QWHEIF_OK;

fail:
    heif_buf_clear(&annexb);
    free(payload);
    heif_raw_free(out);
    return status;
}
