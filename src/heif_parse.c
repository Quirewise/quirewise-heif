/* HEIF/ISOBMFF container parser for quirewise-heif.
 *
 * Parses ftyp, meta, hdlr, pitm, iloc, iinf/infe, iref, iprp/ipco/ipma and
 * idat, validates item references and item locations, and leaves parsed
 * property features to heif_props.c.  The parser never copies the input: all
 * item names, property payloads and payload extents borrow the caller's
 * buffer. */
#include "heif_internal.h"

#include <stdlib.h>
#include <string.h>

#define HEIF_META_CHILDREN_MAX 64u

int heif_brand_is_known(uint32_t brand)
{
    switch (brand) {
    case QWHEIF_BRAND_AVIF:
    case QWHEIF_BRAND_AVIS:
    case QWHEIF_BRAND_HEIC:
    case QWHEIF_BRAND_HEIX:
    case QWHEIF_BRAND_HEVC:
    case QWHEIF_BRAND_HEVX:
    case QWHEIF_BRAND_MIF1:
    case QWHEIF_BRAND_MSF1:
        return 1;
    default:
        break;
    }
    return brand == QWHEIF_FOURCC('h', 'e', 'i', 'm') ||
           brand == QWHEIF_FOURCC('h', 'e', 'i', 's') ||
           brand == QWHEIF_FOURCC('h', 'e', 'v', 'm') ||
           brand == QWHEIF_FOURCC('h', 'e', 'v', 's') ||
           brand == QWHEIF_FOURCC('h', 'e', 'i', 'f');
}

static QwHeifItem *parse_find_item(QwHeifFile *file, uint32_t id)
{
    uint32_t index;
    for (index = 0; index < file->item_count; ++index) {
        if (file->items[index].id == id) return &file->items[index];
    }
    return NULL;
}

static QwHeifItem *parse_add_item(QwHeifFile *file, uint32_t id)
{
    QwHeifItem *item = parse_find_item(file, id);
    if (item) return item;
    if (file->item_count >= QWHEIF_MAX_ITEMS) return NULL;
    item = &file->items[file->item_count++];
    memset(item, 0, sizeof(*item));
    item->id = id;
    item->codec_chroma_format = 0xFFu;
    return item;
}

static int parse_read_uint(const uint8_t *data, size_t size, size_t *pos,
                           unsigned width, uint64_t *out)
{
    uint64_t value = 0;
    unsigned index;
    if (!data || !pos || !out || width > 8u) return 0;
    if (*pos > size || size - *pos < width) return 0;
    for (index = 0; index < width; ++index) {
        value = (value << 8) | (uint64_t)data[*pos + index];
    }
    *pos += width;
    *out = value;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Box parsers                                                         */
/* ------------------------------------------------------------------ */

static QwHeifStatus parse_ftyp(const HeifBox *box, QwHeifFile *file)
{
    size_t count;
    size_t index;
    int known = 0;
    if (!box || box->payload_size < 8u ||
        ((box->payload_size - 8u) % 4u) != 0u) {
        return QWHEIF_ERR_MALFORMED;
    }
    count = (box->payload_size - 8u) / 4u;
    if (count > QWHEIF_MAX_BRANDS) return QWHEIF_ERR_LIMIT_EXCEEDED;
    file->major_brand = heif_u32be(box->payload);
    file->minor_version = heif_u32be(box->payload + 4u);
    if (heif_brand_is_known(file->major_brand)) known = 1;
    file->brand_count = (uint32_t)count;
    for (index = 0; index < count; ++index) {
        uint32_t brand = heif_u32be(box->payload + 8u + index * 4u);
        file->brands[index] = brand;
        if (heif_brand_is_known(brand)) known = 1;
    }
    return known ? QWHEIF_OK : QWHEIF_ERR_MALFORMED;
}

static QwHeifStatus parse_hdlr(const HeifBox *box, QwHeifFile *file)
{
    if (!box || box->payload_size < 12u) return QWHEIF_ERR_MALFORMED;
    if (box->payload[0] != 0u || heif_u32be(box->payload) != 0u)
        return QWHEIF_ERR_MALFORMED;
    file->handler_type = heif_u32be(box->payload + 8u);
    if (file->handler_type != heif_fourcc("pict"))
        return QWHEIF_ERR_MALFORMED;
    return QWHEIF_OK;
}

static QwHeifStatus parse_pitm(const HeifBox *box, QwHeifFile *file)
{
    uint8_t version;
    if (!box || box->payload_size < 4u) return QWHEIF_ERR_MALFORMED;
    version = box->payload[0];
    if ((heif_u32be(box->payload) & 0x00FFFFFFu) != 0u || version > 1u)
        return QWHEIF_ERR_MALFORMED;
    if (version == 0u) {
        if (box->payload_size < 6u) return QWHEIF_ERR_MALFORMED;
        file->primary_id = heif_u16be(box->payload + 4u);
    } else {
        if (box->payload_size < 8u) return QWHEIF_ERR_MALFORMED;
        file->primary_id = heif_u32be(box->payload + 4u);
    }
    file->has_primary = 1;
    return QWHEIF_OK;
}

static QwHeifStatus parse_infe(const HeifBox *box, QwHeifFile *file)
{
    uint8_t version;
    uint32_t id;
    uint16_t protection;
    uint32_t type;
    size_t name_offset;
    const uint8_t *name;
    QwHeifItem *item;

    if (!box || box->payload_size < 4u) return QWHEIF_ERR_MALFORMED;
    version = box->payload[0];
    if (version == 2u) {
        if (box->payload_size < 12u) return QWHEIF_ERR_MALFORMED;
        id = heif_u16be(box->payload + 4u);
        protection = heif_u16be(box->payload + 6u);
        type = heif_u32be(box->payload + 8u);
        name_offset = 12u;
    } else if (version == 3u) {
        if (box->payload_size < 14u) return QWHEIF_ERR_MALFORMED;
        id = heif_u32be(box->payload + 4u);
        protection = heif_u16be(box->payload + 8u);
        type = heif_u32be(box->payload + 10u);
        name_offset = 14u;
    } else {
        return QWHEIF_ERR_MALFORMED;
    }
    if (protection != 0u) return QWHEIF_ERR_UNSUPPORTED_ITEM;
    name = box->payload + name_offset;
    if (memchr(name, 0, box->payload_size - name_offset) == NULL)
        return QWHEIF_ERR_MALFORMED;
    item = parse_add_item(file, id);
    if (!item) return QWHEIF_ERR_LIMIT_EXCEEDED;
    if (item->type != 0u) return QWHEIF_ERR_MALFORMED;
    item->type = type;
    item->flags = ((uint32_t)box->payload[1] << 16) |
                  ((uint32_t)box->payload[2] << 8) | box->payload[3];
    item->hidden = (uint8_t)(item->flags & 1u);
    item->name = (const char *)name;
    return QWHEIF_OK;
}

static QwHeifStatus parse_iinf(const HeifBox *box, QwHeifFile *file)
{
    uint8_t version;
    uint32_t entry_count;
    uint32_t seen = 0;
    size_t pos;

    if (!box || box->payload_size < 6u) return QWHEIF_ERR_MALFORMED;
    version = box->payload[0];
    if ((heif_u32be(box->payload) & 0x00FFFFFFu) != 0u || version > 1u)
        return QWHEIF_ERR_MALFORMED;
    if (version == 0u) {
        entry_count = heif_u16be(box->payload + 4u);
        pos = 6u;
    } else {
        if (box->payload_size < 8u) return QWHEIF_ERR_MALFORMED;
        entry_count = heif_u32be(box->payload + 4u);
        pos = 8u;
    }
    if (entry_count == 0u || entry_count > QWHEIF_MAX_ITEMS)
        return entry_count == 0u ? QWHEIF_ERR_MALFORMED
                                 : QWHEIF_ERR_LIMIT_EXCEEDED;
    while (pos < box->payload_size) {
        HeifBox entry;
        QwHeifStatus status;
        if (box->payload_size - pos < 8u) return QWHEIF_ERR_TRUNCATED;
        status = heif_box_read(box->payload, box->payload_size, pos, &entry);
        if (status != QWHEIF_OK) return status;
        if (entry.type != heif_fourcc("infe")) return QWHEIF_ERR_MALFORMED;
        status = parse_infe(&entry, file);
        if (status != QWHEIF_OK) return status;
        pos = entry.next;
        ++seen;
    }
    if (pos != box->payload_size || seen != entry_count)
        return QWHEIF_ERR_MALFORMED;
    return QWHEIF_OK;
}

static QwHeifStatus parse_iloc(const HeifBox *box, QwHeifFile *file)
{
    const uint8_t *data;
    size_t size;
    size_t pos;
    uint8_t version;
    uint8_t offset_size;
    uint8_t length_size;
    uint8_t base_offset_size;
    uint8_t index_size;
    uint32_t item_count;
    uint32_t index;
    uint8_t seen[QWHEIF_MAX_ITEMS];

    if (!box || box->payload_size < 8u) return QWHEIF_ERR_MALFORMED;
    data = box->payload;
    size = box->payload_size;
    version = data[0];
    if ((heif_u32be(data) & 0x00FFFFFFu) != 0u || version > 2u)
        return QWHEIF_ERR_MALFORMED;
    offset_size = (uint8_t)(data[4] >> 4);
    length_size = (uint8_t)(data[4] & 0x0Fu);
    base_offset_size = (uint8_t)(data[5] >> 4);
    index_size = (uint8_t)(data[5] & 0x0Fu);
    if ((offset_size != 0u && offset_size != 4u && offset_size != 8u) ||
        (length_size != 0u && length_size != 4u && length_size != 8u) ||
        (base_offset_size != 0u && base_offset_size != 4u &&
         base_offset_size != 8u) ||
        (version == 0u && index_size != 0u) ||
        (index_size != 0u && index_size != 4u && index_size != 8u)) {
        return QWHEIF_ERR_MALFORMED;
    }
    pos = 6u;
    if (version == 2u) {
        if (size - pos < 4u) return QWHEIF_ERR_MALFORMED;
        item_count = heif_u32be(data + pos);
        pos += 4u;
    } else {
        if (size - pos < 2u) return QWHEIF_ERR_MALFORMED;
        item_count = heif_u16be(data + pos);
        pos += 2u;
    }
    if (item_count == 0u || item_count > QWHEIF_MAX_ITEMS)
        return item_count == 0u ? QWHEIF_ERR_MALFORMED
                                : QWHEIF_ERR_LIMIT_EXCEEDED;
    memset(seen, 0, sizeof(seen));
    for (index = 0; index < item_count; ++index) {
        uint64_t raw_id = 0;
        uint64_t base_offset = 0;
        uint64_t construction_method = 0;
        uint64_t data_reference = 0;
        uint64_t extent_count = 0;
        uint64_t extent;
        QwHeifItem *item;
        size_t item_slot;

        if (!parse_read_uint(data, size, &pos, version == 2u ? 4u : 2u,
                             &raw_id)) {
            return QWHEIF_ERR_TRUNCATED;
        }
        if (version >= 1u) {
            if (!parse_read_uint(data, size, &pos, 2u, &construction_method))
                return QWHEIF_ERR_TRUNCATED;
            if ((construction_method & 0xFFF0u) != 0u)
                return QWHEIF_ERR_MALFORMED;
            if ((construction_method & 0x000Fu) > 2u)
                return QWHEIF_ERR_MALFORMED;
            if ((construction_method & 0x000Fu) == 2u)
                return QWHEIF_ERR_UNSUPPORTED_ITEM;
        }
        if (!parse_read_uint(data, size, &pos, 2u, &data_reference))
            return QWHEIF_ERR_TRUNCATED;
        if (data_reference != 0u) return QWHEIF_ERR_INVALID_REFERENCE;
        if (!parse_read_uint(data, size, &pos, base_offset_size, &base_offset))
            return QWHEIF_ERR_TRUNCATED;
        if (!parse_read_uint(data, size, &pos, 2u, &extent_count))
            return QWHEIF_ERR_TRUNCATED;
        if (extent_count > QWHEIF_MAX_EXTENTS) return QWHEIF_ERR_LIMIT_EXCEEDED;
        item = parse_add_item(file, (uint32_t)raw_id);
        if (!item) return QWHEIF_ERR_LIMIT_EXCEEDED;
        item_slot = (size_t)(item - file->items);
        if (seen[item_slot]) return QWHEIF_ERR_MALFORMED;
        seen[item_slot] = 1u;
        item->construction_method = (uint8_t)(construction_method & 0x0Fu);
        item->base_offset = base_offset;
        for (extent = 0; extent < extent_count; ++extent) {
            uint64_t extent_index = 0;
            uint64_t offset = 0;
            uint64_t length = 0;
            if (version >= 1u && index_size != 0u &&
                !parse_read_uint(data, size, &pos, index_size, &extent_index)) {
                return QWHEIF_ERR_TRUNCATED;
            }
            (void)extent_index;
            if (!parse_read_uint(data, size, &pos, offset_size, &offset) ||
                !parse_read_uint(data, size, &pos, length_size, &length)) {
                return QWHEIF_ERR_TRUNCATED;
            }
            item->extents[extent].offset = offset;
            item->extents[extent].length = length;
        }
        item->extent_count = (uint32_t)extent_count;
    }
    if (pos != size) return QWHEIF_ERR_MALFORMED;
    return QWHEIF_OK;
}

static QwHeifStatus parse_iref(const HeifBox *box, QwHeifFile *file)
{
    const uint8_t *data;
    size_t size;
    size_t pos;
    uint8_t version;

    if (!box || box->payload_size < 4u) return QWHEIF_ERR_MALFORMED;
    data = box->payload;
    size = box->payload_size;
    version = data[0];
    if (version > 1u || (heif_u32be(data) & 0x00FFFFFFu) != 0u)
        return QWHEIF_ERR_MALFORMED;
    pos = 4u;
    while (pos < size) {
        HeifBox reference;
        QwHeifStatus status;
        size_t cursor = 0;
        uint64_t from_id = 0;
        uint64_t count = 0;
        uint64_t index;
        uint32_t target_offset;
        QwHeifReference *out;

        if (size - pos < 8u) return QWHEIF_ERR_TRUNCATED;
        status = heif_box_read(data, size, pos, &reference);
        if (status != QWHEIF_OK) return status;
        if (!parse_read_uint(reference.payload, reference.payload_size, &cursor,
                             version == 0u ? 2u : 4u, &from_id) ||
            !parse_read_uint(reference.payload, reference.payload_size, &cursor,
                             2u, &count)) {
            return QWHEIF_ERR_MALFORMED;
        }
        if (count > QWHEIF_MAX_REFERENCE_TARGETS) return QWHEIF_ERR_LIMIT_EXCEEDED;
        if (file->reference_count >= QWHEIF_MAX_REFERENCES)
            return QWHEIF_ERR_LIMIT_EXCEEDED;
        if (count > QWHEIF_MAX_REFERENCE_TARGETS - file->reference_target_count)
            return QWHEIF_ERR_LIMIT_EXCEEDED;
        target_offset = file->reference_target_count;
        out = &file->references[file->reference_count++];
        out->type = reference.type;
        out->from_id = (uint32_t)from_id;
        out->target_offset = target_offset;
        out->target_count = (uint32_t)count;
        for (index = 0; index < count; ++index) {
            uint64_t to_id = 0;
            if (!parse_read_uint(reference.payload, reference.payload_size,
                                 &cursor, version == 0u ? 2u : 4u, &to_id)) {
                return QWHEIF_ERR_MALFORMED;
            }
            file->reference_targets[file->reference_target_count++] =
                (uint32_t)to_id;
        }
        if (cursor != reference.payload_size) return QWHEIF_ERR_MALFORMED;
        pos = reference.next;
    }
    if (pos != size) return QWHEIF_ERR_MALFORMED;
    return QWHEIF_OK;
}

static QwHeifStatus parse_ipco(const HeifBox *box, QwHeifFile *file)
{
    size_t pos = 0;
    while (pos < box->payload_size) {
        HeifBox property;
        QwHeifStatus status;
        QwHeifProperty *out;
        if (box->payload_size - pos < 8u) return QWHEIF_ERR_TRUNCATED;
        status = heif_box_read(box->payload, box->payload_size, pos, &property);
        if (status != QWHEIF_OK) return status;
        if (file->property_count >= QWHEIF_MAX_PROPERTIES)
            return QWHEIF_ERR_LIMIT_EXCEEDED;
        out = &file->properties[file->property_count++];
        out->type = property.type;
        out->data = property.payload;
        out->size = property.payload_size;
        pos = property.next;
    }
    return pos == box->payload_size ? QWHEIF_OK : QWHEIF_ERR_MALFORMED;
}

static QwHeifStatus parse_ipma(const HeifBox *box, QwHeifFile *file)
{
    const uint8_t *data;
    size_t size;
    uint8_t version;
    uint32_t flags;
    uint32_t entry_count;
    uint32_t entry;
    size_t pos;
    QwHeifItem *item;

    if (!box || box->payload_size < 8u) return QWHEIF_ERR_MALFORMED;
    data = box->payload;
    size = box->payload_size;
    version = data[0];
    flags = heif_u32be(data) & 0x00FFFFFFu;
    if (version > 1u || (flags & ~1u) != 0u) return QWHEIF_ERR_MALFORMED;
    entry_count = heif_u32be(data + 4u);
    if (entry_count == 0u || entry_count > QWHEIF_MAX_ITEMS)
        return entry_count == 0u ? QWHEIF_ERR_MALFORMED
                                 : QWHEIF_ERR_LIMIT_EXCEEDED;
    pos = 8u;
    for (entry = 0; entry < entry_count; ++entry) {
        uint64_t raw_id = 0;
        uint64_t association_count = 0;
        uint64_t association;
        if (!parse_read_uint(data, size, &pos, version == 0u ? 2u : 4u,
                             &raw_id)) {
            return QWHEIF_ERR_TRUNCATED;
        }
        item = parse_find_item(file, (uint32_t)raw_id);
        if (!item) return QWHEIF_ERR_INVALID_REFERENCE;
        if (!parse_read_uint(data, size, &pos, 1u, &association_count))
            return QWHEIF_ERR_TRUNCATED;
        if (item->association_count + association_count > QWHEIF_MAX_ASSOCIATIONS)
            return QWHEIF_ERR_LIMIT_EXCEEDED;
        for (association = 0; association < association_count; ++association) {
            uint64_t value = 0;
            uint32_t index;
            uint8_t essential;
            uint8_t width = (flags & 1u) ? 2u : 1u;
            if (!parse_read_uint(data, size, &pos, width, &value))
                return QWHEIF_ERR_TRUNCATED;
            if (width == 2u) {
                essential = (uint8_t)((value >> 15) & 1u);
                index = (uint32_t)(value & 0x7FFFu);
            } else {
                essential = (uint8_t)((value >> 7) & 1u);
                index = (uint32_t)(value & 0x7Fu);
            }
            if (index == 0u) {
                if (essential) return QWHEIF_ERR_INVALID_REFERENCE;
                continue;
            }
            if (index > file->property_count)
                return QWHEIF_ERR_INVALID_REFERENCE;
            item->associations[item->association_count] =
                (uint16_t)(index - 1u);
            item->essential[item->association_count] = essential;
            ++item->association_count;
        }
    }
    if (pos != size) return QWHEIF_ERR_MALFORMED;
    return QWHEIF_OK;
}

static QwHeifStatus parse_iprp(const HeifBox *box, QwHeifFile *file)
{
    size_t pos = 0;
    int has_ipco = 0;
    int has_ipma = 0;

    while (pos < box->payload_size) {
        HeifBox child;
        QwHeifStatus status;
        if (box->payload_size - pos < 8u) return QWHEIF_ERR_TRUNCATED;
        status = heif_box_read(box->payload, box->payload_size, pos, &child);
        if (status != QWHEIF_OK) return status;
        if (child.type == heif_fourcc("ipco")) {
            if (has_ipco) return QWHEIF_ERR_MALFORMED;
            status = parse_ipco(&child, file);
            if (status != QWHEIF_OK) return status;
            has_ipco = 1;
        }
        pos = child.next;
    }
    pos = 0;
    while (pos < box->payload_size) {
        HeifBox child;
        QwHeifStatus status;
        status = heif_box_read(box->payload, box->payload_size, pos, &child);
        if (status != QWHEIF_OK) return status;
        if (child.type == heif_fourcc("ipma")) {
            status = parse_ipma(&child, file);
            if (status != QWHEIF_OK) return status;
            has_ipma = 1;
        }
        pos = child.next;
    }
    if (!has_ipco || !has_ipma) return QWHEIF_ERR_MALFORMED;
    return QWHEIF_OK;
}

static QwHeifStatus validate_locations(QwHeifFile *file)
{
    uint32_t index;
    for (index = 0; index < file->item_count; ++index) {
        QwHeifItem *item = &file->items[index];
        size_t base_size;
        uint32_t extent;
        if (item->extent_count == 0u) continue;
        if (item->construction_method == 0u) {
            base_size = file->data_size;
        } else if (item->construction_method == 1u) {
            if (!file->has_idat || !file->idat) return QWHEIF_ERR_MALFORMED;
            base_size = file->idat_size;
        } else {
            return QWHEIF_ERR_UNSUPPORTED_ITEM;
        }
        for (extent = 0; extent < item->extent_count; ++extent) {
            uint64_t offset = item->extents[extent].offset;
            uint64_t length = item->extents[extent].length;
            uint64_t absolute;
            if (offset > UINT64_MAX - item->base_offset)
                return QWHEIF_ERR_MALFORMED;
            absolute = item->base_offset + offset;
            if (absolute > (uint64_t)base_size ||
                length > (uint64_t)base_size - absolute) {
                return QWHEIF_ERR_MALFORMED;
            }
        }
    }
    return QWHEIF_OK;
}

static QwHeifStatus validate_references(QwHeifFile *file)
{
    uint32_t index;
    for (index = 0; index < file->reference_count; ++index) {
        const QwHeifReference *ref = &file->references[index];
        uint32_t target;
        if (!parse_find_item(file, ref->from_id))
            return QWHEIF_ERR_INVALID_REFERENCE;
        for (target = 0; target < ref->target_count; ++target) {
            uint32_t to_id = file->reference_targets[ref->target_offset + target];
            if (!parse_find_item(file, to_id))
                return QWHEIF_ERR_INVALID_REFERENCE;
        }
    }
    return QWHEIF_OK;
}

static QwHeifStatus parse_meta(const HeifBox *box, QwHeifFile *file)
{
    HeifBox children[HEIF_META_CHILDREN_MAX];
    size_t child_count = 0;
    size_t pos;
    size_t index;
    int has_hdlr = 0;
    int has_pitm = 0;
    int has_iloc = 0;
    int has_iinf = 0;
    int has_iprp = 0;
    int has_idat = 0;
    QwHeifStatus status;

    if (!box || box->payload_size < 4u) return QWHEIF_ERR_MALFORMED;
    if (box->payload[0] > 1u ||
        (heif_u32be(box->payload) & 0x00FFFFFFu) != 0u) {
        return QWHEIF_ERR_MALFORMED;
    }
    pos = 4u;
    while (pos < box->payload_size) {
        HeifBox child;
        if (box->payload_size - pos < 8u) return QWHEIF_ERR_TRUNCATED;
        status = heif_box_read(box->payload, box->payload_size, pos, &child);
        if (status != QWHEIF_OK) return status;
        if (child.type == heif_fourcc("hdlr") ||
            child.type == heif_fourcc("pitm") ||
            child.type == heif_fourcc("iloc") ||
            child.type == heif_fourcc("iinf") ||
            child.type == heif_fourcc("iref") ||
            child.type == heif_fourcc("iprp") ||
            child.type == heif_fourcc("idat")) {
            if (child_count >= HEIF_META_CHILDREN_MAX)
                return QWHEIF_ERR_LIMIT_EXCEEDED;
            children[child_count++] = child;
        }
        pos = child.next;
    }
    if (pos != box->payload_size) return QWHEIF_ERR_MALFORMED;

    /* Pass 1: inspect the single-instance boxes. */
    for (index = 0; index < child_count; ++index) {
        const HeifBox *child = &children[index];
        if (child->type == heif_fourcc("hdlr")) {
            if (has_hdlr) return QWHEIF_ERR_MALFORMED;
            status = parse_hdlr(child, file);
            if (status != QWHEIF_OK) return status;
            has_hdlr = 1;
        } else if (child->type == heif_fourcc("pitm")) {
            if (has_pitm) return QWHEIF_ERR_MALFORMED;
            status = parse_pitm(child, file);
            if (status != QWHEIF_OK) return status;
            has_pitm = 1;
        } else if (child->type == heif_fourcc("idat")) {
            if (has_idat) return QWHEIF_ERR_MALFORMED;
            file->idat = child->payload;
            file->idat_size = child->payload_size;
            file->has_idat = 1;
            has_idat = 1;
        }
    }
    /* Item declarations must be read before locations and associations. */
    for (index = 0; index < child_count; ++index) {
        const HeifBox *child = &children[index];
        if (child->type == heif_fourcc("iinf")) {
            if (has_iinf) return QWHEIF_ERR_MALFORMED;
            status = parse_iinf(child, file);
            if (status != QWHEIF_OK) return status;
            has_iinf = 1;
        }
    }
    for (index = 0; index < child_count; ++index) {
        const HeifBox *child = &children[index];
        if (child->type == heif_fourcc("iloc")) {
            if (has_iloc) return QWHEIF_ERR_MALFORMED;
            status = parse_iloc(child, file);
            if (status != QWHEIF_OK) return status;
            has_iloc = 1;
        }
    }
    /* References and properties. */
    for (index = 0; index < child_count; ++index) {
        const HeifBox *child = &children[index];
        if (child->type == heif_fourcc("iref")) {
            status = parse_iref(child, file);
            if (status != QWHEIF_OK) return status;
        } else if (child->type == heif_fourcc("iprp")) {
            if (has_iprp) return QWHEIF_ERR_MALFORMED;
            status = parse_iprp(child, file);
            if (status != QWHEIF_OK) return status;
            has_iprp = 1;
        }
    }
    if (!has_hdlr || !has_iinf || !has_iloc || !has_iprp)
        return QWHEIF_ERR_MALFORMED;
    if (!has_pitm) return QWHEIF_ERR_NO_PRIMARY;

    status = validate_locations(file);
    if (status != QWHEIF_OK) return status;
    status = validate_references(file);
    if (status != QWHEIF_OK) return status;
    for (index = 0; index < file->item_count; ++index) {
        if (file->items[index].type == 0u) return QWHEIF_ERR_MALFORMED;
    }
    if (!parse_find_item(file, file->primary_id)) return QWHEIF_ERR_NO_PRIMARY;
    return heif_apply_properties(file);
}

QwHeifStatus heif_parse_container(const uint8_t *data, size_t size,
                                  QwHeifFile *file)
{
    HeifBox ftyp;
    HeifBox meta_box;
    size_t pos;
    int has_meta = 0;
    QwHeifStatus status;

    if (!data || size < 8u || !file) return QWHEIF_ERR_INVALID_ARGUMENT;
    file->data = data;
    file->data_size = size;

    status = heif_box_read(data, size, 0, &ftyp);
    if (status != QWHEIF_OK) return status;
    if (ftyp.type != heif_fourcc("ftyp")) return QWHEIF_ERR_MALFORMED;
    status = parse_ftyp(&ftyp, file);
    if (status != QWHEIF_OK) return status;
    pos = ftyp.next;

    /* Validate the complete top-level box structure first so that truncated
     * files report TRUNCATED even when an earlier 'meta' box has extents that
     * point into the missing tail. */
    while (pos < size) {
        HeifBox box;
        if (size - pos < 8u) return QWHEIF_ERR_TRUNCATED;
        status = heif_box_read(data, size, pos, &box);
        if (status != QWHEIF_OK) return status;
        if (box.type == heif_fourcc("ftyp")) return QWHEIF_ERR_MALFORMED;
        if (box.type == heif_fourcc("meta")) {
            if (has_meta) return QWHEIF_ERR_MALFORMED;
            meta_box = box;
            has_meta = 1;
        } else if (box.type == heif_fourcc("mdat")) {
            if (box.payload_size != 0u) file->has_mdat = 1;
        }
        pos = box.next;
    }
    if (pos != size) return QWHEIF_ERR_MALFORMED;
    if (!has_meta) return QWHEIF_ERR_MALFORMED;
    status = parse_meta(&meta_box, file);
    if (status != QWHEIF_OK) return status;
    if (!file->has_mdat && !file->has_idat) return QWHEIF_ERR_MALFORMED;
    return QWHEIF_OK;
}

/* ------------------------------------------------------------------ */
/* Item payload resolution                                             */
/* ------------------------------------------------------------------ */

QwHeifStatus heif_item_payload_copy(const QwHeifFile *file,
                                    const QwHeifItem *item, uint8_t **out_data,
                                    size_t *out_size)
{
    const uint8_t *base;
    size_t base_size;
    size_t total = 0;
    size_t offset = 0;
    uint8_t *buffer;
    uint32_t extent;

    if (!file || !item || !out_data || !out_size)
        return QWHEIF_ERR_INVALID_ARGUMENT;
    *out_data = NULL;
    *out_size = 0;
    if (item->extent_count == 0u || item->extent_count > QWHEIF_MAX_EXTENTS)
        return QWHEIF_ERR_MALFORMED;
    if (item->construction_method == 0u) {
        base = file->data;
        base_size = file->data_size;
    } else if (item->construction_method == 1u) {
        if (!file->has_idat || !file->idat) return QWHEIF_ERR_MALFORMED;
        base = file->idat;
        base_size = file->idat_size;
    } else {
        return QWHEIF_ERR_UNSUPPORTED_ITEM;
    }
    if (!base) return QWHEIF_ERR_MALFORMED;

    for (extent = 0; extent < item->extent_count; ++extent) {
        uint64_t absolute;
        uint64_t length = item->extents[extent].length;
        if (item->extents[extent].offset > UINT64_MAX - item->base_offset)
            return QWHEIF_ERR_MALFORMED;
        absolute = item->base_offset + item->extents[extent].offset;
        if (absolute > (uint64_t)base_size ||
            length > (uint64_t)base_size - absolute) {
            return QWHEIF_ERR_MALFORMED;
        }
        if (length > (uint64_t)(SIZE_MAX - total))
            return QWHEIF_ERR_LIMIT_EXCEEDED;
        total += (size_t)length;
    }
    if (total == 0u) return QWHEIF_ERR_MALFORMED;
    buffer = (uint8_t *)malloc(total);
    if (!buffer) return QWHEIF_ERR_OUT_OF_MEMORY;
    for (extent = 0; extent < item->extent_count; ++extent) {
        uint64_t absolute = item->base_offset + item->extents[extent].offset;
        size_t length = (size_t)item->extents[extent].length;
        if (length != 0u) {
            memcpy(buffer + offset, base + (size_t)absolute, length);
            offset += length;
        }
    }
    *out_data = buffer;
    *out_size = total;
    return QWHEIF_OK;
}
