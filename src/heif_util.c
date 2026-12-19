/* Byte, box, buffer and bit-reader helpers for quirewise-heif. */
#include "heif_internal.h"

#include <stdlib.h>
#include <string.h>

uint16_t heif_u16be(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

uint32_t heif_u32be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

uint64_t heif_u64be(const uint8_t *p)
{
    return ((uint64_t)heif_u32be(p) << 32) | (uint64_t)heif_u32be(p + 4);
}

int32_t heif_i32be(const uint8_t *p)
{
    return (int32_t)heif_u32be(p);
}

uint32_t heif_fourcc(const char *text)
{
    return QWHEIF_FOURCC(text[0], text[1], text[2], text[3]);
}

int heif_mul_size(size_t a, size_t b, size_t *out)
{
    if (!out) return 0;
    if (a != 0 && b > SIZE_MAX / a) return 0;
    *out = a * b;
    return 1;
}

QwHeifStatus heif_box_read(const uint8_t *base, size_t end, size_t pos,
                           HeifBox *out)
{
    uint32_t size32;
    uint32_t type;
    uint64_t box_size;
    size_t header = 8;
    size_t remaining;

    if (!base || !out || pos > end) return QWHEIF_ERR_INVALID_ARGUMENT;
    remaining = end - pos;
    if (remaining == 0) return QWHEIF_ERR_MALFORMED;
    if (remaining < 8) return QWHEIF_ERR_TRUNCATED;
    size32 = heif_u32be(base + pos);
    type = heif_u32be(base + pos + 4);
    if (size32 == 1) {
        if (remaining < 16) return QWHEIF_ERR_TRUNCATED;
        box_size = heif_u64be(base + pos + 8);
        header = 16;
    } else if (size32 == 0) {
        box_size = (uint64_t)remaining;
    } else {
        box_size = (uint64_t)size32;
    }
    if (type == heif_fourcc("uuid")) {
        if (box_size < (uint64_t)header + 16u) return QWHEIF_ERR_MALFORMED;
        header += 16;
    }
    if (box_size < (uint64_t)header) return QWHEIF_ERR_MALFORMED;
    if (box_size > (uint64_t)remaining) return QWHEIF_ERR_TRUNCATED;
    if (box_size > (uint64_t)SIZE_MAX) return QWHEIF_ERR_MALFORMED;
    out->type = type;
    out->start = pos;
    out->total_size = (size_t)box_size;
    out->payload = base + pos + header;
    out->payload_size = (size_t)box_size - header;
    out->next = pos + (size_t)box_size;
    return QWHEIF_OK;
}

/* ------------------------------------------------------------------ */
/* Growable buffer                                                     */
/* ------------------------------------------------------------------ */

void heif_buf_init(HeifBuf *buf)
{
    if (!buf) return;
    buf->data = NULL;
    buf->size = 0;
    buf->cap = 0;
}

void heif_buf_clear(HeifBuf *buf)
{
    if (!buf) return;
    free(buf->data);
    buf->data = NULL;
    buf->size = 0;
    buf->cap = 0;
}

int heif_buf_reserve(HeifBuf *buf, size_t extra)
{
    size_t needed;
    size_t cap;
    uint8_t *grown;

    if (!buf) return 0;
    if (extra > SIZE_MAX - buf->size) return 0;
    needed = buf->size + extra;
    if (needed <= buf->cap) return 1;
    cap = buf->cap ? buf->cap : 64u;
    while (cap < needed) {
        if (cap > SIZE_MAX / 2u) {
            cap = needed;
            break;
        }
        cap *= 2u;
    }
    grown = (uint8_t *)realloc(buf->data, cap);
    if (!grown) return 0;
    buf->data = grown;
    buf->cap = cap;
    return 1;
}

int heif_buf_append(HeifBuf *buf, const void *data, size_t size)
{
    if (!buf || (size != 0 && !data)) return 0;
    if (!heif_buf_reserve(buf, size)) return 0;
    if (size != 0) memcpy(buf->data + buf->size, data, size);
    buf->size += size;
    return 1;
}

int heif_buf_u8(HeifBuf *buf, uint8_t value)
{
    return heif_buf_append(buf, &value, 1u);
}

int heif_buf_u16(HeifBuf *buf, uint16_t value)
{
    uint8_t bytes[2];
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)(value & 0xFFu);
    return heif_buf_append(buf, bytes, sizeof(bytes));
}

int heif_buf_u32(HeifBuf *buf, uint32_t value)
{
    uint8_t bytes[4];
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)((value >> 16) & 0xFFu);
    bytes[2] = (uint8_t)((value >> 8) & 0xFFu);
    bytes[3] = (uint8_t)(value & 0xFFu);
    return heif_buf_append(buf, bytes, sizeof(bytes));
}

int heif_buf_u64(HeifBuf *buf, uint64_t value)
{
    return heif_buf_u32(buf, (uint32_t)(value >> 32)) &&
           heif_buf_u32(buf, (uint32_t)(value & 0xFFFFFFFFu));
}

int heif_buf_zeros(HeifBuf *buf, size_t count)
{
    static const uint8_t zeros[16] = { 0 };
    size_t remaining = count;
    if (!heif_buf_reserve(buf, count)) return 0;
    while (remaining != 0) {
        size_t chunk = remaining < sizeof(zeros) ? remaining : sizeof(zeros);
        memcpy(buf->data + buf->size, zeros, chunk);
        buf->size += chunk;
        remaining -= chunk;
    }
    return 1;
}

size_t heif_buf_begin_box(HeifBuf *buf, uint32_t type)
{
    size_t start;
    if (!buf) return SIZE_MAX;
    start = buf->size;
    if (!heif_buf_u32(buf, 0u) || !heif_buf_u32(buf, type)) return SIZE_MAX;
    return start;
}

int heif_buf_end_box(HeifBuf *buf, size_t start)
{
    size_t total;
    if (!buf || !buf->data || start > buf->size || buf->size - start < 8u ||
        buf->size - start > 0xFFFFFFFFu) {
        return 0;
    }
    total = buf->size - start;
    buf->data[start + 0] = (uint8_t)(total >> 24);
    buf->data[start + 1] = (uint8_t)((total >> 16) & 0xFFu);
    buf->data[start + 2] = (uint8_t)((total >> 8) & 0xFFu);
    buf->data[start + 3] = (uint8_t)(total & 0xFFu);
    return 1;
}

size_t heif_buf_begin_fullbox(HeifBuf *buf, uint32_t type, uint8_t version,
                              uint32_t flags)
{
    size_t start = heif_buf_begin_box(buf, type);
    if (start == SIZE_MAX) return SIZE_MAX;
    if (!heif_buf_u8(buf, version) ||
        !heif_buf_u8(buf, (uint8_t)((flags >> 16) & 0xFFu)) ||
        !heif_buf_u8(buf, (uint8_t)((flags >> 8) & 0xFFu)) ||
        !heif_buf_u8(buf, (uint8_t)(flags & 0xFFu))) {
        return SIZE_MAX;
    }
    return start;
}

int heif_buf_patch_u32(HeifBuf *buf, size_t offset, uint32_t value)
{
    if (!buf || !buf->data || offset > buf->size || buf->size - offset < 4u)
        return 0;
    buf->data[offset + 0] = (uint8_t)(value >> 24);
    buf->data[offset + 1] = (uint8_t)((value >> 16) & 0xFFu);
    buf->data[offset + 2] = (uint8_t)((value >> 8) & 0xFFu);
    buf->data[offset + 3] = (uint8_t)(value & 0xFFu);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Bit reader                                                          */
/* ------------------------------------------------------------------ */

void heif_br_init(HeifBitReader *br, const uint8_t *data, size_t size)
{
    if (!br) return;
    br->data = data;
    br->size = data ? size : 0u;
    br->bitpos = 0;
    br->error = data ? 0 : 1;
}

uint32_t heif_br_bits(HeifBitReader *br, unsigned count)
{
    uint32_t value = 0;
    unsigned i;
    if (!br || count > 32u) {
        if (br) br->error = 1;
        return 0;
    }
    if (count > br->size * 8u || br->bitpos > br->size * 8u - count) {
        br->error = 1;
        return 0;
    }
    for (i = 0; i < count; ++i) {
        size_t index = br->bitpos >> 3;
        unsigned shift = 7u - (unsigned)(br->bitpos & 7u);
        value = (value << 1) | (uint32_t)((br->data[index] >> shift) & 1u);
        ++br->bitpos;
    }
    return value;
}

uint32_t heif_br_bit(HeifBitReader *br)
{
    return heif_br_bits(br, 1u);
}
