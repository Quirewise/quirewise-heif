/* Item property application for quirewise-heif.
 *
 * Mirrors the values of known properties associated with each item into the
 * item's parsed feature fields and records the order of transformative
 * properties (clap, irot, imir).  Property payloads stay in the input buffer;
 * nothing is copied here. */
#include "heif_internal.h"

#include <string.h>

static int prop_known_ignored(uint32_t type)
{
    /* Informational or indexing properties that do not change the decoded
     * image and are safe to ignore for the supported subset. */
    return type == QWHEIF_FOURCC('c', 'l', 'l', 'i') ||
           type == QWHEIF_FOURCC('m', 'd', 'c', 'v') ||
           type == QWHEIF_FOURCC('l', 's', 'e', 'l');
}

int heif_property_is_known(uint32_t type)
{
    switch (type) {
    case QWHEIF_PROP_ISPE:
    case QWHEIF_PROP_PIXI:
    case QWHEIF_PROP_COLR:
    case QWHEIF_PROP_AV1C:
    case QWHEIF_PROP_HVCC:
    case QWHEIF_PROP_IROT:
    case QWHEIF_PROP_IMIR:
    case QWHEIF_PROP_CLAP:
    case QWHEIF_PROP_AUXC:
    case QWHEIF_PROP_PASP:
        return 1;
    default:
        return prop_known_ignored(type);
    }
}

static int fullbox_zero(const uint8_t *data, size_t size)
{
    return size >= 4u && heif_u32be(data) == 0u;
}

static QwHeifStatus apply_ispe(const QwHeifProperty *prop, QwHeifItem *item)
{
    if (item->has_ispe) return QWHEIF_ERR_INVALID_PROPERTY;
    if (prop->size != 12u || !fullbox_zero(prop->data, prop->size))
        return QWHEIF_ERR_INVALID_PROPERTY;
    item->width = heif_u32be(prop->data + 4u);
    item->height = heif_u32be(prop->data + 8u);
    if (item->width == 0u || item->height == 0u)
        return QWHEIF_ERR_INVALID_PROPERTY;
    item->has_ispe = 1;
    return QWHEIF_OK;
}

static QwHeifStatus apply_pixi(const QwHeifProperty *prop, QwHeifItem *item)
{
    uint8_t count;
    uint8_t channel;
    if (item->has_pixi) return QWHEIF_ERR_INVALID_PROPERTY;
    if (prop->size < 5u || !fullbox_zero(prop->data, prop->size))
        return QWHEIF_ERR_INVALID_PROPERTY;
    count = prop->data[4];
    if (count == 0u || count > 4u || prop->size < (size_t)5u + count)
        return QWHEIF_ERR_INVALID_PROPERTY;
    for (channel = 0; channel < count; ++channel) {
        uint8_t bits = prop->data[5u + channel];
        if (bits == 0u || bits > 16u) return QWHEIF_ERR_INVALID_PROPERTY;
        item->bits_per_channel[channel] = bits;
    }
    item->channel_count = count;
    item->has_pixi = 1;
    return QWHEIF_OK;
}

static QwHeifStatus apply_colr(const QwHeifProperty *prop, QwHeifItem *item)
{
    const uint8_t *data = prop->data;
    if (!prop->data || prop->size < 4u) return QWHEIF_ERR_INVALID_PROPERTY;
    if (memcmp(data, "nclx", 4u) == 0) {
        if (item->has_nclx) return QWHEIF_ERR_INVALID_PROPERTY;
        if (prop->size < 11u) return QWHEIF_ERR_INVALID_PROPERTY;
        item->color_primaries = heif_u16be(data + 4u);
        item->transfer_characteristics = heif_u16be(data + 6u);
        item->matrix_coefficients = heif_u16be(data + 8u);
        item->full_range = (uint8_t)((data[10] & 0x80u) != 0u);
        if ((data[10] & 0x7Fu) != 0u) return QWHEIF_ERR_INVALID_PROPERTY;
        item->has_nclx = 1;
    } else if (memcmp(data, "prof", 4u) == 0 || memcmp(data, "rICC", 4u) == 0) {
        if (prop->size <= 4u) return QWHEIF_ERR_INVALID_PROPERTY;
        item->icc_profile = data + 4u;
        item->icc_size = prop->size - 4u;
        item->has_icc = 1;
    }
    /* Other colour_type values carry no information this release uses. */
    return QWHEIF_OK;
}

static QwHeifStatus apply_av1c(const QwHeifProperty *prop, QwHeifItem *item)
{
    uint8_t bit_depth = 0;
    uint8_t chroma = 0;
    QwHeifStatus status;
    if (item->has_av1c) return QWHEIF_ERR_INVALID_PROPERTY;
    status = heif_av1_parse_config(prop->data, prop->size, &bit_depth, &chroma);
    if (status != QWHEIF_OK) return status;
    item->codec_config = prop->data;
    item->codec_config_size = prop->size;
    item->codec_bit_depth = bit_depth;
    item->codec_chroma_format = chroma;
    item->has_av1c = 1;
    return QWHEIF_OK;
}

static QwHeifStatus apply_hvcc(const QwHeifProperty *prop, QwHeifItem *item)
{
    uint8_t bit_depth = 0;
    uint8_t chroma = 0;
    uint8_t length_size = 0;
    QwHeifStatus status;
    if (item->has_hvcc) return QWHEIF_ERR_INVALID_PROPERTY;
    status = heif_hevc_parse_config(prop->data, prop->size, &bit_depth, &chroma,
                                    &length_size);
    if (status != QWHEIF_OK) return status;
    item->codec_config = prop->data;
    item->codec_config_size = prop->size;
    item->codec_bit_depth = bit_depth;
    item->codec_chroma_format = chroma;
    item->codec_length_size = length_size;
    item->has_hvcc = 1;
    return QWHEIF_OK;
}

static QwHeifStatus add_transform(QwHeifItem *item, uint32_t type)
{
    if (item->transform_count >= QWHEIF_MAX_TRANSFORMS)
        return QWHEIF_ERR_LIMIT_EXCEEDED;
    item->transform_order[item->transform_count++] = type;
    return QWHEIF_OK;
}

static QwHeifStatus apply_irot(const QwHeifProperty *prop, QwHeifItem *item)
{
    if (item->has_irot) return QWHEIF_ERR_INVALID_PROPERTY;
    if (prop->size != 1u || (prop->data[0] & 0xFCu) != 0u)
        return QWHEIF_ERR_INVALID_PROPERTY;
    item->rotation = (uint8_t)(prop->data[0] & 3u);
    item->has_irot = 1;
    return add_transform(item, QWHEIF_PROP_IROT);
}

static QwHeifStatus apply_imir(const QwHeifProperty *prop, QwHeifItem *item)
{
    if (item->has_imir) return QWHEIF_ERR_INVALID_PROPERTY;
    if (prop->size != 1u || (prop->data[0] & 0xFEu) != 0u)
        return QWHEIF_ERR_INVALID_PROPERTY;
    item->mirror_axis = (uint8_t)(prop->data[0] & 1u);
    item->has_imir = 1;
    return add_transform(item, QWHEIF_PROP_IMIR);
}

static QwHeifStatus apply_clap(const QwHeifProperty *prop, QwHeifItem *item)
{
    const uint8_t *data = prop->data;
    if (item->has_clap) return QWHEIF_ERR_INVALID_PROPERTY;
    if (prop->size != 32u) return QWHEIF_ERR_INVALID_PROPERTY;
    item->clap_width_n = heif_u32be(data + 0u);
    item->clap_width_d = heif_u32be(data + 4u);
    item->clap_height_n = heif_u32be(data + 8u);
    item->clap_height_d = heif_u32be(data + 12u);
    item->clap_horiz_offset_n = heif_i32be(data + 16u);
    item->clap_horiz_offset_d = heif_u32be(data + 20u);
    item->clap_vert_offset_n = heif_i32be(data + 24u);
    item->clap_vert_offset_d = heif_u32be(data + 28u);
    if (item->clap_width_d == 0u || item->clap_height_d == 0u ||
        item->clap_horiz_offset_d == 0u || item->clap_vert_offset_d == 0u ||
        item->clap_width_n == 0u || item->clap_height_n == 0u) {
        return QWHEIF_ERR_INVALID_PROPERTY;
    }
    item->has_clap = 1;
    return add_transform(item, QWHEIF_PROP_CLAP);
}

static QwHeifStatus apply_auxc(const QwHeifProperty *prop, QwHeifItem *item)
{
    if (item->has_auxc) return QWHEIF_ERR_INVALID_PROPERTY;
    if (prop->size < 5u || !fullbox_zero(prop->data, prop->size))
        return QWHEIF_ERR_INVALID_PROPERTY;
    if (prop->data[4] == 0u) return QWHEIF_ERR_INVALID_PROPERTY;
    if (memchr(prop->data + 4u, 0, prop->size - 4u) == NULL)
        return QWHEIF_ERR_INVALID_PROPERTY;
    item->aux_type = (const char *)(prop->data + 4u);
    item->has_auxc = 1;
    return QWHEIF_OK;
}

static QwHeifStatus apply_pasp(const QwHeifProperty *prop, QwHeifItem *item)
{
    if (item->has_pasp) return QWHEIF_ERR_INVALID_PROPERTY;
    if (prop->size != 8u) return QWHEIF_ERR_INVALID_PROPERTY;
    item->pixel_aspect_h = heif_u32be(prop->data);
    item->pixel_aspect_v = heif_u32be(prop->data + 4u);
    if (item->pixel_aspect_h == 0u || item->pixel_aspect_v == 0u)
        return QWHEIF_ERR_INVALID_PROPERTY;
    item->has_pasp = 1;
    return QWHEIF_OK;
}

QwHeifStatus heif_apply_properties(QwHeifFile *file)
{
    uint32_t item_index;
    for (item_index = 0; item_index < file->item_count; ++item_index) {
        QwHeifItem *item = &file->items[item_index];
        uint32_t index;
        for (index = 0; index < item->association_count; ++index) {
            uint16_t property_index = item->associations[index];
            const QwHeifProperty *prop;
            QwHeifStatus status;
            if (property_index >= file->property_count)
                return QWHEIF_ERR_INVALID_REFERENCE;
            prop = &file->properties[property_index];
            switch (prop->type) {
            case QWHEIF_PROP_ISPE:
                status = apply_ispe(prop, item);
                break;
            case QWHEIF_PROP_PIXI:
                status = apply_pixi(prop, item);
                break;
            case QWHEIF_PROP_COLR:
                status = apply_colr(prop, item);
                break;
            case QWHEIF_PROP_AV1C:
                status = apply_av1c(prop, item);
                break;
            case QWHEIF_PROP_HVCC:
                status = apply_hvcc(prop, item);
                break;
            case QWHEIF_PROP_IROT:
                status = apply_irot(prop, item);
                break;
            case QWHEIF_PROP_IMIR:
                status = apply_imir(prop, item);
                break;
            case QWHEIF_PROP_CLAP:
                status = apply_clap(prop, item);
                break;
            case QWHEIF_PROP_AUXC:
                status = apply_auxc(prop, item);
                break;
            case QWHEIF_PROP_PASP:
                status = apply_pasp(prop, item);
                break;
            default:
                if (!heif_property_is_known(prop->type) && item->essential[index])
                    return QWHEIF_ERR_UNSUPPORTED_ITEM;
                status = QWHEIF_OK;
                break;
            }
            if (status != QWHEIF_OK) return status;
        }
    }
    return QWHEIF_OK;
}
