/* ISOBMFF writer for quirewise-heif.
 *
 * Writes single-image AVIF ('avif' brand, 'av01' item) and HEIC ('heic' brand,
 * 'hvc1' item) still containers:
 *
 *   ftyp
 *   meta
 *     hdlr (pict)
 *     pitm
 *     iloc
 *     iinf -> infe (version 2)
 *     iprp
 *       ipco: ispe, pixi, colr nclx, av1C/hvcC, optional clap, irot, imir
 *       ipma: descriptive properties first, then transformative properties in
 *             MIAF order (clap, irot, imir)
 *   mdat (coded item payload)
 *
 * Optional clean aperture, rotation and mirror are recorded as properties; the
 * supplied pixels are coded unchanged. */
#include "heif_internal.h"

#include <stdlib.h>
#include <string.h>

void heif_encoded_clear(HeifEncodedImage *image)
{
    if (!image) return;
    heif_buf_clear(&image->payload);
    heif_buf_clear(&image->config);
    memset(image, 0, sizeof(*image));
}

static QwHeifStatus normalize_encode_options(
    uint32_t width, uint32_t height, QwHeifContainerKind container,
    const QwHeifEncodeOptions *options, QwHeifEncodeOptions *out)
{
    int64_t left;
    int64_t top;

    if (options) {
        if (options->struct_size != 0u &&
            options->struct_size < (uint32_t)sizeof(QwHeifEncodeOptions)) {
            return QWHEIF_ERR_INVALID_ARGUMENT;
        }
        *out = *options;
    } else {
        qwheif_encode_options_init(out);
    }
    out->struct_size = (uint32_t)sizeof(QwHeifEncodeOptions);
    if (out->quality < 0) out->quality = container == QWHEIF_CONTAINER_HEIC ? 26 : 80;
    if (container == QWHEIF_CONTAINER_AVIF) {
        if (out->quality > 255) return QWHEIF_ERR_INVALID_ARGUMENT;
    } else if (container == QWHEIF_CONTAINER_HEIC) {
        if (out->quality > 51) return QWHEIF_ERR_INVALID_ARGUMENT;
    } else {
        return QWHEIF_ERR_INVALID_ARGUMENT;
    }
    if (out->rotation != 0 && out->rotation != 90 && out->rotation != 180 &&
        out->rotation != 270) {
        return QWHEIF_ERR_INVALID_ARGUMENT;
    }
    if (out->mirror < 0 || out->mirror > 2) return QWHEIF_ERR_INVALID_ARGUMENT;
    if (out->clap_enabled != 0 && out->clap_enabled != 1)
        return QWHEIF_ERR_INVALID_ARGUMENT;
    if (out->clap_enabled) {
        if (out->clap_width == 0u || out->clap_height == 0u ||
            out->clap_width > width || out->clap_height > height) {
            return QWHEIF_ERR_INVALID_ARGUMENT;
        }
        /* HEIC callers may pad an odd or sub-8 visible picture to the coded
         * geometry and select the original rectangle with clap. The writer's
         * RGB decode path can crop an odd centred aperture; the 4:2:0 YUV
         * path continues to enforce chroma alignment. AVIF's existing
         * even-difference contract stays unchanged. */
        if (container != QWHEIF_CONTAINER_HEIC &&
            (((width - out->clap_width) & 1u) != 0u ||
             ((height - out->clap_height) & 1u) != 0u)) {
            return QWHEIF_ERR_INVALID_ARGUMENT;
        }
        left = ((int64_t)width - (int64_t)out->clap_width) / 2 +
               (int64_t)out->clap_horizontal_offset;
        top = ((int64_t)height - (int64_t)out->clap_height) / 2 +
              (int64_t)out->clap_vertical_offset;
        if (left < 0 || top < 0 || left + (int64_t)out->clap_width > (int64_t)width ||
            top + (int64_t)out->clap_height > (int64_t)height) {
            return QWHEIF_ERR_INVALID_ARGUMENT;
        }
    } else if (out->clap_width != 0u || out->clap_height != 0u ||
               out->clap_horizontal_offset != 0 ||
               out->clap_vertical_offset != 0) {
        return QWHEIF_ERR_INVALID_ARGUMENT;
    }
    return QWHEIF_OK;
}

QwHeifStatus heif_validate_encode_args(const uint8_t *rgb, size_t rgb_size,
                                       uint32_t width, uint32_t height,
                                       QwHeifContainerKind container,
                                       const QwHeifEncodeOptions *options,
                                       QwHeifEncodeOptions *normalized)
{
    size_t pixels;
    size_t needed;
    QwHeifStatus status;

    if (!rgb || !normalized) return QWHEIF_ERR_INVALID_ARGUMENT;
    if (width == 0u || height == 0u) return QWHEIF_ERR_INVALID_ARGUMENT;
    if (!heif_mul_size(width, height, &pixels) ||
        !heif_mul_size(pixels, 3u, &needed)) {
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    }
    if (rgb_size < needed) return QWHEIF_ERR_INVALID_ARGUMENT;
    if (container == QWHEIF_CONTAINER_AVIF) {
        if (width > 4096u || height > 4096u ||
            (uint64_t)width * (uint64_t)height > (4096u * 2304u)) {
            return QWHEIF_ERR_LIMIT_EXCEEDED;
        }
    } else if (container == QWHEIF_CONTAINER_HEIC) {
        if ((width & 1u) != 0u || (height & 1u) != 0u) {
            return QWHEIF_ERR_INVALID_ARGUMENT;
        }
    } else {
        return QWHEIF_ERR_INVALID_ARGUMENT;
    }
    status = normalize_encode_options(width, height, container, options,
                                      normalized);
    return status;
}

static int write_ftyp(HeifBuf *out, QwHeifContainerKind container)
{
    size_t start = heif_buf_begin_box(out, heif_fourcc("ftyp"));
    if (start == SIZE_MAX) return 0;
    if (container == QWHEIF_CONTAINER_AVIF) {
        if (!heif_buf_u32(out, QWHEIF_BRAND_AVIF) ||
            !heif_buf_u32(out, 0u) || !heif_buf_u32(out, QWHEIF_BRAND_AVIF) ||
            !heif_buf_u32(out, QWHEIF_BRAND_MIF1) ||
            !heif_buf_u32(out, QWHEIF_FOURCC('m', 'i', 'a', 'f'))) {
            return 0;
        }
    } else {
        if (!heif_buf_u32(out, QWHEIF_BRAND_HEIC) ||
            !heif_buf_u32(out, 0u) || !heif_buf_u32(out, QWHEIF_BRAND_MIF1) ||
            !heif_buf_u32(out, QWHEIF_BRAND_HEIC)) {
            return 0;
        }
    }
    return heif_buf_end_box(out, start);
}

static int write_hdlr(HeifBuf *meta)
{
    size_t start = heif_buf_begin_fullbox(meta, heif_fourcc("hdlr"), 0u, 0u);
    static const char name[] = "Quirewise";
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u32(meta, 0u) || !heif_buf_u32(meta, heif_fourcc("pict")) ||
        !heif_buf_zeros(meta, 12u) || !heif_buf_append(meta, name, sizeof(name))) {
        return 0;
    }
    return heif_buf_end_box(meta, start);
}

static int write_pitm(HeifBuf *meta)
{
    size_t start = heif_buf_begin_fullbox(meta, heif_fourcc("pitm"), 0u, 0u);
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u16(meta, 1u)) return 0;
    return heif_buf_end_box(meta, start);
}

static int write_iloc(HeifBuf *meta, uint32_t payload_size,
                      size_t *offset_field)
{
    size_t start = heif_buf_begin_fullbox(meta, heif_fourcc("iloc"), 0u, 0u);
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u8(meta, 0x44u) || /* offset_size=4, length_size=4 */
        !heif_buf_u8(meta, 0x00u) || /* base_offset_size=0, index_size=0 */
        !heif_buf_u16(meta, 1u) ||   /* item_count */
        !heif_buf_u16(meta, 1u) ||   /* item_ID = 1 */
        !heif_buf_u16(meta, 0u) ||   /* data_reference_index = 0 */
        !heif_buf_u16(meta, 1u)) {   /* extent_count = 1 */
        return 0;
    }
    *offset_field = meta->size;
    if (!heif_buf_u32(meta, 0u) || !heif_buf_u32(meta, payload_size)) return 0;
    return heif_buf_end_box(meta, start);
}

static int write_iinf(HeifBuf *meta, uint32_t item_type)
{
    size_t start = heif_buf_begin_fullbox(meta, heif_fourcc("iinf"), 0u, 0u);
    size_t infe;
    static const char name[] = "image";
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u16(meta, 1u)) return 0; /* entry_count */
    infe = heif_buf_begin_fullbox(meta, heif_fourcc("infe"), 2u, 0u);
    if (infe == SIZE_MAX) return 0;
    if (!heif_buf_u16(meta, 1u) ||      /* item_ID */
        !heif_buf_u16(meta, 0u) ||      /* item_protection_index */
        !heif_buf_u32(meta, item_type) ||
        !heif_buf_append(meta, name, sizeof(name))) {
        return 0;
    }
    if (!heif_buf_end_box(meta, infe)) return 0;
    return heif_buf_end_box(meta, start);
}

static int write_ispe(HeifBuf *ipco, uint32_t width, uint32_t height)
{
    size_t start = heif_buf_begin_fullbox(ipco, heif_fourcc("ispe"), 0u, 0u);
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u32(ipco, width) || !heif_buf_u32(ipco, height)) return 0;
    return heif_buf_end_box(ipco, start);
}

static int write_pixi(HeifBuf *ipco)
{
    size_t start = heif_buf_begin_fullbox(ipco, heif_fourcc("pixi"), 0u, 0u);
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u8(ipco, 3u) || !heif_buf_u8(ipco, 8u) ||
        !heif_buf_u8(ipco, 8u) || !heif_buf_u8(ipco, 8u)) {
        return 0;
    }
    return heif_buf_end_box(ipco, start);
}

static int write_colr(HeifBuf *ipco, const HeifEncodedImage *image)
{
    size_t start = heif_buf_begin_box(ipco, heif_fourcc("colr"));
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_append(ipco, "nclx", 4u) ||
        !heif_buf_u16(ipco, image->color_primaries) ||
        !heif_buf_u16(ipco, image->transfer_characteristics) ||
        !heif_buf_u16(ipco, image->matrix_coefficients) ||
        !heif_buf_u8(ipco, image->full_range ? 0x80u : 0x00u)) {
        return 0;
    }
    return heif_buf_end_box(ipco, start);
}

static int write_clap(HeifBuf *ipco, const QwHeifEncodeOptions *options)
{
    size_t start = heif_buf_begin_box(ipco, QWHEIF_PROP_CLAP);
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u32(ipco, options->clap_width) || !heif_buf_u32(ipco, 1u) ||
        !heif_buf_u32(ipco, options->clap_height) || !heif_buf_u32(ipco, 1u) ||
        !heif_buf_u32(ipco, (uint32_t)options->clap_horizontal_offset) ||
        !heif_buf_u32(ipco, 1u) ||
        !heif_buf_u32(ipco, (uint32_t)options->clap_vertical_offset) ||
        !heif_buf_u32(ipco, 1u)) {
        return 0;
    }
    return heif_buf_end_box(ipco, start);
}

static int write_irot(HeifBuf *ipco, int32_t rotation)
{
    size_t start = heif_buf_begin_box(ipco, QWHEIF_PROP_IROT);
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u8(ipco, (uint8_t)(rotation / 90))) return 0;
    return heif_buf_end_box(ipco, start);
}

static int write_imir(HeifBuf *ipco, int32_t mirror)
{
    size_t start = heif_buf_begin_box(ipco, QWHEIF_PROP_IMIR);
    if (start == SIZE_MAX) return 0;
    if (!heif_buf_u8(ipco, (uint8_t)(mirror - 1))) return 0;
    return heif_buf_end_box(ipco, start);
}

static int write_iprp(HeifBuf *meta, const HeifEncodedImage *image,
                      uint32_t width, uint32_t height, uint32_t codec_type,
                      const QwHeifEncodeOptions *options)
{
    size_t iprp = heif_buf_begin_box(meta, heif_fourcc("iprp"));
    size_t ipco;
    size_t ipma;
    uint8_t assoc[8];
    uint8_t assoc_count = 0;
    uint8_t index = 0;

    if (iprp == SIZE_MAX) return 0;
    ipco = heif_buf_begin_box(meta, heif_fourcc("ipco"));
    if (ipco == SIZE_MAX) return 0;
    if (!write_ispe(meta, width, height)) return 0;
    ++index;
    assoc[assoc_count++] = (uint8_t)(0x80u | index); /* ispe essential */
    if (!write_pixi(meta)) return 0;
    ++index;
    assoc[assoc_count++] = index; /* pixi */
    if (image->has_colr) {
        if (!write_colr(meta, image)) return 0;
        ++index;
        assoc[assoc_count++] = (uint8_t)(0x80u | index); /* colr essential */
    }
    {
        size_t start = heif_buf_begin_box(meta, codec_type);
        if (start == SIZE_MAX) return 0;
        if (!heif_buf_append(meta, image->config.data, image->config.size))
            return 0;
        if (!heif_buf_end_box(meta, start)) return 0;
        ++index;
        assoc[assoc_count++] = (uint8_t)(0x80u | index); /* av1C/hvcC */
    }
    if (options->clap_enabled) {
        if (!write_clap(meta, options)) return 0;
        ++index;
        assoc[assoc_count++] = (uint8_t)(0x80u | index);
    }
    if (options->rotation != 0) {
        if (!write_irot(meta, options->rotation)) return 0;
        ++index;
        assoc[assoc_count++] = (uint8_t)(0x80u | index);
    }
    if (options->mirror != 0) {
        if (!write_imir(meta, options->mirror)) return 0;
        ++index;
        assoc[assoc_count++] = (uint8_t)(0x80u | index);
    }
    if (!heif_buf_end_box(meta, ipco)) return 0;

    ipma = heif_buf_begin_fullbox(meta, heif_fourcc("ipma"), 0u, 0u);
    if (ipma == SIZE_MAX) return 0;
    if (!heif_buf_u32(meta, 1u) || !heif_buf_u16(meta, 1u) ||
        !heif_buf_u8(meta, assoc_count) ||
        !heif_buf_append(meta, assoc, assoc_count)) {
        return 0;
    }
    if (!heif_buf_end_box(meta, ipma)) return 0;
    return heif_buf_end_box(meta, iprp);
}

QwHeifStatus heif_write_container(QwHeifContainerKind container,
                                  uint32_t width, uint32_t height,
                                  const QwHeifEncodeOptions *options,
                                  const HeifEncodedImage *image,
                                  uint8_t **out_data, size_t *out_size)
{
    HeifBuf out;
    HeifBuf meta;
    size_t ftyp_size;
    size_t meta_start;
    size_t iloc_offset_field = 0;
    size_t mdat_payload_offset;
    uint32_t codec_type;
    uint32_t item_type;

    if (!options || !image || !out_data || !out_size)
        return QWHEIF_ERR_INVALID_ARGUMENT;
    *out_data = NULL;
    *out_size = 0;
    if (image->payload.size == 0u || image->config.size == 0u)
        return QWHEIF_ERR_INTERNAL;
    if (image->payload.size > UINT32_MAX - 8u ||
        image->config.size > UINT32_MAX - 8u) {
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    }
    codec_type = container == QWHEIF_CONTAINER_AVIF
                     ? QWHEIF_PROP_AV1C
                     : QWHEIF_PROP_HVCC;
    item_type = container == QWHEIF_CONTAINER_AVIF ? QWHEIF_ITEM_AV01
                                                   : QWHEIF_ITEM_HVC1;

    heif_buf_init(&out);
    heif_buf_init(&meta);
    if (!write_ftyp(&out, container)) goto fail;
    ftyp_size = out.size;
    if (!heif_buf_zeros(&meta, 4u)) goto fail; /* meta FullBox version/flags */
    if (!write_hdlr(&meta) || !write_pitm(&meta)) goto fail;
    if (!write_iloc(&meta, (uint32_t)image->payload.size, &iloc_offset_field))
        goto fail;
    if (!write_iinf(&meta, item_type)) goto fail;
    if (!write_iprp(&meta, image, width, height, codec_type, options)) goto fail;
    meta_start = ftyp_size;
    /* meta box header (8) + meta payload; mdat header (8) follows. */
    if (meta.size > UINT32_MAX - 8u) goto fail;
    mdat_payload_offset = meta_start + 8u + meta.size + 8u;
    if (mdat_payload_offset > UINT32_MAX) {
        heif_buf_clear(&out);
        heif_buf_clear(&meta);
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    }
    if (!heif_buf_patch_u32(&meta, iloc_offset_field,
                            (uint32_t)mdat_payload_offset)) {
        goto fail;
    }
    if (!heif_buf_u32(&out, (uint32_t)(8u + meta.size)) ||
        !heif_buf_u32(&out, heif_fourcc("meta")) ||
        !heif_buf_append(&out, meta.data, meta.size)) {
        goto fail;
    }
    if (!heif_buf_u32(&out, (uint32_t)(8u + image->payload.size)) ||
        !heif_buf_u32(&out, heif_fourcc("mdat")) ||
        !heif_buf_append(&out, image->payload.data, image->payload.size)) {
        goto fail;
    }
    heif_buf_clear(&meta);
    *out_data = out.data;
    *out_size = out.size;
    return QWHEIF_OK;

fail:
    heif_buf_clear(&out);
    heif_buf_clear(&meta);
    return QWHEIF_ERR_OUT_OF_MEMORY;
}
