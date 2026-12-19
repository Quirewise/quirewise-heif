/* Exported API for quirewise-heif: identity, probing, parsing, lookup,
 * decoding dispatch, encoding wrappers and memory/error helpers. */
#include "heif_internal.h"

#include <stdlib.h>
#include <string.h>

const char *qwheif_version_string(void)
{
    return QWHEIF_VERSION_STRING;
}

uint32_t qwheif_version_number(void)
{
    return ((uint32_t)QWHEIF_VERSION_MAJOR << 16) |
           ((uint32_t)QWHEIF_VERSION_MINOR << 8) | (uint32_t)QWHEIF_VERSION_PATCH;
}

uint32_t qwheif_abi_version(void)
{
    return QWHEIF_ABI_VERSION;
}

const char *qwheif_status_string(QwHeifStatus status)
{
    switch (status) {
    case QWHEIF_OK:
        return "ok";
    case QWHEIF_ERR_INVALID_ARGUMENT:
        return "invalid argument";
    case QWHEIF_ERR_OUT_OF_MEMORY:
        return "out of memory";
    case QWHEIF_ERR_MALFORMED:
        return "malformed container";
    case QWHEIF_ERR_TRUNCATED:
        return "truncated input";
    case QWHEIF_ERR_NO_PRIMARY:
        return "missing primary item";
    case QWHEIF_ERR_INVALID_REFERENCE:
        return "invalid item reference";
    case QWHEIF_ERR_MISSING_PROPERTY:
        return "missing required property";
    case QWHEIF_ERR_INVALID_PROPERTY:
        return "invalid property";
    case QWHEIF_ERR_UNSUPPORTED_ITEM:
        return "unsupported item";
    case QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH:
        return "unsupported bit depth";
    case QWHEIF_ERR_UNSUPPORTED_CODEC:
        return "unsupported codec subset";
    case QWHEIF_ERR_LIMIT_EXCEEDED:
        return "resource limit exceeded";
    case QWHEIF_ERR_BUFFER_TOO_SMALL:
        return "buffer too small";
    case QWHEIF_ERR_INTERNAL:
        return "internal error";
    default:
        return "unknown error";
    }
}

/* ------------------------------------------------------------------ */
/* Probe                                                               */
/* ------------------------------------------------------------------ */

static int probe_meta(const HeifBox *meta, int *out_idat)
{
    size_t pos;
    uint8_t version;
    int has_hdlr = 0;
    int has_pitm = 0;
    int has_iloc = 0;
    int has_iinf = 0;
    int has_iprp = 0;

    *out_idat = 0;
    if (!meta || meta->payload_size < 4u) return 0;
    version = meta->payload[0];
    if (version > 1u || (heif_u32be(meta->payload) & 0x00FFFFFFu) != 0u)
        return 0;
    pos = 4u;
    while (pos < meta->payload_size) {
        HeifBox child;
        if (heif_box_read(meta->payload, meta->payload_size, pos, &child) !=
            QWHEIF_OK) {
            return 0;
        }
        if (child.type == heif_fourcc("hdlr")) {
            if (child.payload_size < 12u || child.payload[0] != 0u ||
                heif_u32be(child.payload) != 0u ||
                heif_u32be(child.payload + 8u) != heif_fourcc("pict")) {
                return 0;
            }
            has_hdlr = 1;
        } else if (child.type == heif_fourcc("pitm")) {
            has_pitm = 1;
        } else if (child.type == heif_fourcc("iloc")) {
            has_iloc = 1;
        } else if (child.type == heif_fourcc("iinf")) {
            has_iinf = 1;
        } else if (child.type == heif_fourcc("iprp")) {
            has_iprp = 1;
        } else if (child.type == heif_fourcc("idat")) {
            *out_idat = 1;
        }
        pos = child.next;
    }
    return pos == meta->payload_size && has_hdlr && has_pitm && has_iloc &&
           has_iinf && has_iprp;
}

int qwheif_probe(const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    HeifBox ftyp;
    size_t pos;
    size_t offset;
    int known = 0;
    int has_meta = 0;
    int has_mdat = 0;
    int has_idat = 0;

    if (!bytes || size < 16u) return 0;
    if (heif_box_read(bytes, size, 0, &ftyp) != QWHEIF_OK) return 0;
    if (ftyp.type != heif_fourcc("ftyp") || ftyp.payload_size < 8u ||
        ((ftyp.payload_size - 8u) % 4u) != 0u) {
        return 0;
    }
    if (heif_brand_is_known(heif_u32be(ftyp.payload))) known = 1;
    for (offset = 8u; offset + 4u <= ftyp.payload_size; offset += 4u) {
        if (heif_brand_is_known(heif_u32be(ftyp.payload + offset))) known = 1;
    }
    if (!known) return 0;
    pos = ftyp.next;
    while (pos < size) {
        HeifBox box;
        if (heif_box_read(bytes, size, pos, &box) != QWHEIF_OK) return 0;
        if (box.type == heif_fourcc("ftyp")) return 0;
        if (box.type == heif_fourcc("meta")) {
            if (has_meta) return 0;
            if (!probe_meta(&box, &has_idat)) return 0;
            has_meta = 1;
        } else if (box.type == heif_fourcc("mdat")) {
            if (box.payload_size != 0u) has_mdat = 1;
        }
        pos = box.next;
    }
    if (pos != size) return 0;
    return has_meta && (has_mdat || has_idat);
}

/* ------------------------------------------------------------------ */
/* File lifecycle and lookup                                           */
/* ------------------------------------------------------------------ */

static void file_release(QwHeifFile *file)
{
    if (!file) return;
    free(file->items);
    free(file->properties);
    free(file->references);
    free(file->reference_targets);
    memset(file, 0, sizeof(*file));
}

void qwheif_file_init(QwHeifFile *file)
{
    if (!file) return;
    memset(file, 0, sizeof(*file));
    file->struct_size = (uint32_t)sizeof(*file);
}

void qwheif_file_free(QwHeifFile *file)
{
    file_release(file);
}

QwHeifStatus qwheif_parse(const void *data, size_t size, QwHeifFile *out_file)
{
    QwHeifStatus status;
    if (!out_file) return QWHEIF_ERR_INVALID_ARGUMENT;
    if (out_file->struct_size == 0u) {
        memset(out_file, 0, sizeof(*out_file));
    } else if (out_file->struct_size != (uint32_t)sizeof(*out_file)) {
        return QWHEIF_ERR_INVALID_ARGUMENT;
    } else {
        file_release(out_file);
    }
    out_file->struct_size = (uint32_t)sizeof(*out_file);
    if (!data || size == 0u) return QWHEIF_ERR_INVALID_ARGUMENT;
    out_file->items = (QwHeifItem *)calloc(QWHEIF_MAX_ITEMS, sizeof(QwHeifItem));
    out_file->properties =
        (QwHeifProperty *)calloc(QWHEIF_MAX_PROPERTIES, sizeof(QwHeifProperty));
    out_file->references =
        (QwHeifReference *)calloc(QWHEIF_MAX_REFERENCES, sizeof(QwHeifReference));
    out_file->reference_targets =
        (uint32_t *)calloc(QWHEIF_MAX_REFERENCE_TARGETS, sizeof(uint32_t));
    if (!out_file->items || !out_file->properties || !out_file->references ||
        !out_file->reference_targets) {
        file_release(out_file);
        out_file->struct_size = (uint32_t)sizeof(*out_file);
        return QWHEIF_ERR_OUT_OF_MEMORY;
    }
    status = heif_parse_container((const uint8_t *)data, size, out_file);
    if (status != QWHEIF_OK) {
        file_release(out_file);
        out_file->struct_size = (uint32_t)sizeof(*out_file);
    }
    return status;
}

const QwHeifItem *qwheif_find_item(const QwHeifFile *file, uint32_t id)
{
    uint32_t index;
    if (!file || !file->items) return NULL;
    for (index = 0; index < file->item_count; ++index) {
        if (file->items[index].id == id) return &file->items[index];
    }
    return NULL;
}

const QwHeifItem *qwheif_primary_item(const QwHeifFile *file)
{
    if (!file || !file->has_primary) return NULL;
    return qwheif_find_item(file, file->primary_id);
}

size_t qwheif_reference_count(const QwHeifFile *file)
{
    return file && file->references ? (size_t)file->reference_count : 0u;
}

const QwHeifReference *qwheif_reference_at(const QwHeifFile *file, size_t index)
{
    if (!file || !file->references || index >= (size_t)file->reference_count)
        return NULL;
    return &file->references[index];
}

uint32_t qwheif_reference_target(const QwHeifFile *file,
                                 const QwHeifReference *reference, size_t index)
{
    if (!file || !file->reference_targets || !reference ||
        index >= (size_t)reference->target_count) {
        return 0u;
    }
    if (reference->target_offset > file->reference_target_count ||
        index >= (size_t)(file->reference_target_count - reference->target_offset)) {
        return 0u;
    }
    return file->reference_targets[reference->target_offset + index];
}

static uint32_t find_reverse_reference(const QwHeifFile *file, uint32_t type,
                                       uint32_t target_id)
{
    uint32_t index;
    if (!file || !file->references || target_id == 0u) return 0u;
    for (index = 0; index < file->reference_count; ++index) {
        const QwHeifReference *ref = &file->references[index];
        uint32_t target;
        if (ref->type != type) continue;
        for (target = 0; target < ref->target_count; ++target) {
            if (file->reference_targets[ref->target_offset + target] ==
                target_id) {
                return ref->from_id;
            }
        }
    }
    return 0u;
}

uint32_t qwheif_thumbnail_item(const QwHeifFile *file, uint32_t item_id)
{
    return find_reverse_reference(file, QWHEIF_REF_THMB, item_id);
}

uint32_t qwheif_auxiliary_item(const QwHeifFile *file, uint32_t item_id)
{
    return find_reverse_reference(file, QWHEIF_REF_AUXL, item_id);
}

QwHeifStatus qwheif_item_copy_payload(const QwHeifFile *file, uint32_t item_id,
                                      uint8_t **out_data, size_t *out_size)
{
    const QwHeifItem *item;
    if (!out_data || !out_size) {
        if (out_data) *out_data = NULL;
        if (out_size) *out_size = 0;
        return QWHEIF_ERR_INVALID_ARGUMENT;
    }
    *out_data = NULL;
    *out_size = 0;
    if (!file) return QWHEIF_ERR_INVALID_ARGUMENT;
    item = qwheif_find_item(file, item_id);
    if (!item) return QWHEIF_ERR_INVALID_ARGUMENT;
    return heif_item_payload_copy(file, item, out_data, out_size);
}

void qwheif_free(void *buffer)
{
    free(buffer);
}

/* ------------------------------------------------------------------ */
/* Decode                                                              */
/* ------------------------------------------------------------------ */

void qwheif_decode_options_init(QwHeifDecodeOptions *options)
{
    if (!options) return;
    memset(options, 0, sizeof(*options));
    options->struct_size = (uint32_t)sizeof(*options);
    options->output_format = QWHEIF_OUTPUT_RGB24;
    options->ignore_transforms = 0;
}

static QwHeifStatus normalize_decode_options(const QwHeifDecodeOptions *input,
                                             QwHeifDecodeOptions *out)
{
    if (!out) return QWHEIF_ERR_INVALID_ARGUMENT;
    if (!input) {
        qwheif_decode_options_init(out);
    } else {
        if (input->struct_size != 0u &&
            input->struct_size < (uint32_t)sizeof(QwHeifDecodeOptions)) {
            return QWHEIF_ERR_INVALID_ARGUMENT;
        }
        *out = *input;
        out->struct_size = (uint32_t)sizeof(QwHeifDecodeOptions);
    }
    if (out->max_width == 0u) out->max_width = QWHEIF_DEFAULT_MAX_DIMENSION;
    if (out->max_height == 0u) out->max_height = QWHEIF_DEFAULT_MAX_DIMENSION;
    if (out->max_pixels == 0u) out->max_pixels = QWHEIF_DEFAULT_MAX_PIXELS;
    if (out->output_format != QWHEIF_OUTPUT_RGB24 &&
        out->output_format != QWHEIF_OUTPUT_YUV8) {
        return QWHEIF_ERR_INVALID_ARGUMENT;
    }
    if (out->ignore_transforms != 0 && out->ignore_transforms != 1)
        return QWHEIF_ERR_INVALID_ARGUMENT;
    return QWHEIF_OK;
}

void qwheif_image_free(QwHeifDecodedImage *image)
{
    int plane;
    if (!image) return;
    free(image->rgb);
    for (plane = 0; plane < 3; ++plane) free(image->planes[plane]);
    memset(image, 0, sizeof(*image));
}

QwHeifStatus qwheif_decode_item(const QwHeifFile *file, uint32_t item_id,
                                const QwHeifDecodeOptions *options,
                                QwHeifDecodedImage *out_image)
{
    QwHeifDecodeOptions normalized;
    const QwHeifItem *item;
    HeifRawImage raw;
    QwHeifStatus status;
    int plane;

    if (!out_image) return QWHEIF_ERR_INVALID_ARGUMENT;
    memset(out_image, 0, sizeof(*out_image));
    out_image->struct_size = (uint32_t)sizeof(*out_image);
    if (!file) return QWHEIF_ERR_INVALID_ARGUMENT;
    status = normalize_decode_options(options, &normalized);
    if (status != QWHEIF_OK) return status;
    item = qwheif_find_item(file, item_id);
    if (!item) return QWHEIF_ERR_INVALID_ARGUMENT;

    memset(&raw, 0, sizeof(raw));
    if (item->type == QWHEIF_ITEM_AV01) {
        status = heif_av1_decode_item(file, item, &normalized, &raw);
    } else if (item->type == QWHEIF_ITEM_HVC1 ||
               item->type == QWHEIF_ITEM_HEV1) {
        status = heif_hevc_decode_item(file, item, &normalized, &raw);
    } else {
        status = QWHEIF_ERR_UNSUPPORTED_ITEM;
    }
    if (status != QWHEIF_OK) return status;

    if (!normalized.ignore_transforms && item->transform_count != 0u) {
        status = heif_transform_apply(item, &raw);
        if (status != QWHEIF_OK) {
            heif_raw_free(&raw);
            return status;
        }
    }

    out_image->width = raw.width;
    out_image->height = raw.height;
    out_image->coded_width = item->width;
    out_image->coded_height = item->height;
    out_image->format = raw.is_rgb ? (int32_t)QWHEIF_OUTPUT_RGB24
                                   : (int32_t)QWHEIF_OUTPUT_YUV8;
    out_image->bit_depth = raw.bit_depth;
    out_image->subsampling_x = raw.is_rgb ? 0 : raw.subsampling_x;
    out_image->subsampling_y = raw.is_rgb ? 0 : raw.subsampling_y;
    out_image->full_range = raw.full_range;
    out_image->matrix_coefficients = raw.matrix_coefficients;
    out_image->color_primaries = raw.color_primaries;
    out_image->transfer_characteristics = raw.transfer_characteristics;
    out_image->rotation = raw.applied_rotation;
    out_image->mirror = raw.applied_mirror;
    out_image->clap_applied = raw.clap_applied;
    if (raw.is_rgb) {
        out_image->rgb = raw.rgb;
        raw.rgb = NULL;
    } else {
        for (plane = 0; plane < 3; ++plane) {
            out_image->planes[plane] = raw.planes[plane];
            raw.planes[plane] = NULL;
            out_image->strides[plane] = raw.strides[plane];
            out_image->plane_width[plane] = raw.plane_width[plane];
            out_image->plane_height[plane] = raw.plane_height[plane];
        }
    }
    heif_raw_free(&raw);
    return QWHEIF_OK;
}

enum {
    HEIF_DECODE_GENERIC = 0,
    HEIF_DECODE_AVIF = 1,
    HEIF_DECODE_HEIC = 2
};

static QwHeifStatus decode_primary(const void *data, size_t size,
                                   const QwHeifDecodeOptions *options,
                                   QwHeifDecodedImage *out_image, int kind)
{
    QwHeifFile file;
    const QwHeifItem *primary;
    QwHeifStatus status;

    if (!out_image) return QWHEIF_ERR_INVALID_ARGUMENT;
    memset(out_image, 0, sizeof(*out_image));
    out_image->struct_size = (uint32_t)sizeof(*out_image);
    if (!data || size == 0u) return QWHEIF_ERR_INVALID_ARGUMENT;
    qwheif_file_init(&file);
    status = qwheif_parse(data, size, &file);
    if (status != QWHEIF_OK) return status;
    primary = qwheif_primary_item(&file);
    if (!primary) {
        status = QWHEIF_ERR_NO_PRIMARY;
    } else if ((kind == HEIF_DECODE_AVIF &&
                primary->type != QWHEIF_ITEM_AV01) ||
               (kind == HEIF_DECODE_HEIC &&
                primary->type != QWHEIF_ITEM_HVC1 &&
                primary->type != QWHEIF_ITEM_HEV1)) {
        status = QWHEIF_ERR_UNSUPPORTED_ITEM;
    } else {
        status = qwheif_decode_item(&file, primary->id, options, out_image);
    }
    qwheif_file_free(&file);
    return status;
}

QwHeifStatus qwheif_decode(const void *data, size_t size,
                           const QwHeifDecodeOptions *options,
                           QwHeifDecodedImage *out_image)
{
    return decode_primary(data, size, options, out_image, HEIF_DECODE_GENERIC);
}

QwHeifStatus qwheif_decode_avif(const void *data, size_t size,
                                const QwHeifDecodeOptions *options,
                                QwHeifDecodedImage *out_image)
{
    return decode_primary(data, size, options, out_image, HEIF_DECODE_AVIF);
}

QwHeifStatus qwheif_decode_heic(const void *data, size_t size,
                                const QwHeifDecodeOptions *options,
                                QwHeifDecodedImage *out_image)
{
    return decode_primary(data, size, options, out_image, HEIF_DECODE_HEIC);
}

/* ------------------------------------------------------------------ */
/* Encode                                                              */
/* ------------------------------------------------------------------ */

void qwheif_encode_options_init(QwHeifEncodeOptions *options)
{
    if (!options) return;
    memset(options, 0, sizeof(*options));
    options->struct_size = (uint32_t)sizeof(*options);
    options->quality = -1;
    options->rotation = 0;
    options->mirror = QWHEIF_MIRROR_NONE;
    options->clap_enabled = 0;
}

QwHeifStatus qwheif_encode(const uint8_t *rgb, size_t rgb_size, uint32_t width,
                           uint32_t height, QwHeifContainerKind container,
                           const QwHeifEncodeOptions *options,
                           uint8_t **out_data, size_t *out_size)
{
    QwHeifEncodeOptions normalized;
    HeifEncodedImage encoded;
    QwHeifStatus status;

    if (!out_data || !out_size) {
        if (out_data) *out_data = NULL;
        if (out_size) *out_size = 0;
        return QWHEIF_ERR_INVALID_ARGUMENT;
    }
    *out_data = NULL;
    *out_size = 0;
    if (!rgb) return QWHEIF_ERR_INVALID_ARGUMENT;
    status = heif_validate_encode_args(rgb, rgb_size, width, height, container,
                                       options, &normalized);
    if (status != QWHEIF_OK) return status;
    memset(&encoded, 0, sizeof(encoded));
    if (container == QWHEIF_CONTAINER_AVIF) {
        status = heif_av1_encode_rgb(rgb, rgb_size, width, height,
                                     normalized.quality, &encoded);
    } else {
        status = heif_hevc_encode_rgb(rgb, rgb_size, width, height,
                                      normalized.quality, &encoded);
    }
    if (status == QWHEIF_OK) {
        status = heif_write_container(container, width, height, &normalized,
                                      &encoded, out_data, out_size);
    }
    heif_encoded_clear(&encoded);
    return status;
}

QwHeifStatus qwheif_encode_avif(const uint8_t *rgb, size_t rgb_size,
                                uint32_t width, uint32_t height,
                                const QwHeifEncodeOptions *options,
                                uint8_t **out_data, size_t *out_size)
{
    return qwheif_encode(rgb, rgb_size, width, height,
                         QWHEIF_CONTAINER_AVIF, options, out_data, out_size);
}

QwHeifStatus qwheif_encode_heic(const uint8_t *rgb, size_t rgb_size,
                                uint32_t width, uint32_t height,
                                const QwHeifEncodeOptions *options,
                                uint8_t **out_data, size_t *out_size)
{
    return qwheif_encode(rgb, rgb_size, width, height,
                         QWHEIF_CONTAINER_HEIC, options, out_data, out_size);
}
