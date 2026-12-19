/*
 * Internal declarations for quirewise-heif.  Not installed and not part of the
 * public ABI.  The library is split into:
 *   heif_util.c        big-endian helpers, box reader, growable buffer, bit reader
 *   heif_parse.c       container parsing (ftyp/meta/iloc/iinf/iref/iprp)
 *   heif_props.c       parsed item property application (ispe/pixi/colr/...)
 *   heif_codec_av1.c   AVIF path: av1C, OBU inspection, Quirewise AV1 calls
 *   heif_codec_hevc.c  HEIC path: hvcC, Annex-B assembly, Quirewise HEVC calls
 *   heif_transform.c   clap / irot / imir application to RGB and YUV images
 *   heif_write.c       container writer for AVIF and HEIC still images
 *   heif_api.c         exported API glue, verification, lookup and dispatch
 */
#ifndef QUIREWISE_HEIF_INTERNAL_H
#define QUIREWISE_HEIF_INTERNAL_H

#include "quirewise/heif/heif.h"

#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* Endian and box helpers (heif_util.c)                                */
/* ------------------------------------------------------------------ */

uint16_t heif_u16be(const uint8_t *p);
uint32_t heif_u32be(const uint8_t *p);
uint64_t heif_u64be(const uint8_t *p);
int32_t heif_i32be(const uint8_t *p);
uint32_t heif_fourcc(const char *text);
int heif_brand_is_known(uint32_t brand);

/* One parsed ISOBMFF box.  All offsets are absolute positions in the input
 * buffer; `payload` points at the payload after the box header (and after the
 * 16-byte user type for 'uuid' boxes). */
typedef struct HeifBox {
    uint32_t type;
    size_t start;
    size_t total_size;
    const uint8_t *payload;
    size_t payload_size;
    size_t next;
} HeifBox;

/* Read the box starting at `pos` within [0, end).  Supports 32-bit and 64-bit
 * sizes and size 0 (to end of range).  Returns:
 *   QWHEIF_OK          box valid
 *   QWHEIF_ERR_TRUNCATED  header/payload extends past `end`
 *   QWHEIF_ERR_MALFORMED  invalid size or trailing bytes shorter than a box */
QwHeifStatus heif_box_read(const uint8_t *base, size_t end, size_t pos,
                           HeifBox *out);

/* Growable byte buffer used for writing containers and assembling streams.
 * A zeroed structure is a valid empty buffer. */
typedef struct HeifBuf {
    uint8_t *data;
    size_t size;
    size_t cap;
} HeifBuf;

void heif_buf_init(HeifBuf *buf);
void heif_buf_clear(HeifBuf *buf);
int heif_buf_reserve(HeifBuf *buf, size_t extra);
int heif_buf_append(HeifBuf *buf, const void *data, size_t size);
int heif_buf_u8(HeifBuf *buf, uint8_t value);
int heif_buf_u16(HeifBuf *buf, uint16_t value);
int heif_buf_u32(HeifBuf *buf, uint32_t value);
int heif_buf_u64(HeifBuf *buf, uint64_t value);
int heif_buf_zeros(HeifBuf *buf, size_t count);
/* Reserve an 8-byte box header of `type`; returns the start offset or
 * SIZE_MAX on failure.  Patch the size with heif_buf_end_box(). */
size_t heif_buf_begin_box(HeifBuf *buf, uint32_t type);
int heif_buf_end_box(HeifBuf *buf, size_t start);
/* Reserve a FullBox header (8-byte box header + version/flags); returns the
 * start offset or SIZE_MAX. */
size_t heif_buf_begin_fullbox(HeifBuf *buf, uint32_t type, uint8_t version,
                              uint32_t flags);
/* Patch a 32-bit big-endian value at `offset`. */
int heif_buf_patch_u32(HeifBuf *buf, size_t offset, uint32_t value);

/* Read-only MSB-first bit reader with bounds checking. */
typedef struct HeifBitReader {
    const uint8_t *data;
    size_t size;
    size_t bitpos;
    int error;
} HeifBitReader;

void heif_br_init(HeifBitReader *br, const uint8_t *data, size_t size);
uint32_t heif_br_bits(HeifBitReader *br, unsigned count);
uint32_t heif_br_bit(HeifBitReader *br);

/* ------------------------------------------------------------------ */
/* Parsing (heif_parse.c / heif_props.c)                               */
/* ------------------------------------------------------------------ */

/* Parse the complete container into `file` (allocates the owned arrays).
 * The caller initialises `file` first. */
QwHeifStatus heif_parse_container(const uint8_t *data, size_t size,
                                  QwHeifFile *file);

/* Apply item property associations to each item's parsed feature fields.
 * Called by heif_parse_container() after 'iprp' has been read. */
QwHeifStatus heif_apply_properties(QwHeifFile *file);

/* 1 when the property type is understood (parsed or intentionally ignored),
 * 0 for an unknown property (essential unknown properties are rejected). */
int heif_property_is_known(uint32_t type);

/* Item payload resolution.  `heif_item_payload_copy` allocates and returns
 * the concatenation of all extents. */
QwHeifStatus heif_item_payload_copy(const QwHeifFile *file,
                                    const QwHeifItem *item, uint8_t **out_data,
                                    size_t *out_size);

/* ------------------------------------------------------------------ */
/* Decode intermediates                                                */
/* ------------------------------------------------------------------ */

/* Decoded image before container transforms.  Exactly one of `rgb` and
 * `planes` is populated: RGB24 or planar 8-bit YUV. */
typedef struct HeifRawImage {
    int is_rgb;
    uint32_t width;
    uint32_t height;
    int32_t bit_depth;
    int32_t subsampling_x;
    int32_t subsampling_y;
    int32_t full_range;
    int32_t matrix_coefficients;
    int32_t color_primaries;
    int32_t transfer_characteristics;
    uint8_t *rgb;
    uint8_t *planes[3];
    size_t strides[3];
    uint32_t plane_width[3];
    uint32_t plane_height[3];
    int32_t applied_rotation;
    int32_t applied_mirror; /* QwHeifMirror */
    int clap_applied;
} HeifRawImage;

void heif_raw_free(HeifRawImage *image);

/* Codec decode paths.  Each validates the required properties, decodes the
 * item payload through the dependency codec and fills `out` (no transforms).
 * `options` is already normalised by the caller. */
QwHeifStatus heif_av1_decode_item(const QwHeifFile *file,
                                  const QwHeifItem *item,
                                  const QwHeifDecodeOptions *options,
                                  HeifRawImage *out);
QwHeifStatus heif_hevc_decode_item(const QwHeifFile *file,
                                   const QwHeifItem *item,
                                   const QwHeifDecodeOptions *options,
                                   HeifRawImage *out);

/* Apply clap/irot/imir from `item` to `image` in association order. */
QwHeifStatus heif_transform_apply(const QwHeifItem *item, HeifRawImage *image);

/* ------------------------------------------------------------------ */
/* Encoding (heif_write.c and codec modules)                           */
/* ------------------------------------------------------------------ */

/* Codec output for one image item: coded payload (OBU stream or length-
 * prefixed NAL units), configuration record (av1C / hvcC payload) and the
 * colour metadata to write into 'colr' (nclx). */
typedef struct HeifEncodedImage {
    HeifBuf payload;
    HeifBuf config;
    uint8_t color_primaries;
    uint8_t transfer_characteristics;
    uint8_t matrix_coefficients;
    uint8_t full_range;
    int has_colr;
} HeifEncodedImage;

void heif_encoded_clear(HeifEncodedImage *image);

/* Encode RGB into AV1/HEVC codec payload + configuration. */
QwHeifStatus heif_av1_encode_rgb(const uint8_t *rgb, size_t rgb_size,
                                 uint32_t width, uint32_t height,
                                 int32_t quality, HeifEncodedImage *out);
QwHeifStatus heif_hevc_encode_rgb(const uint8_t *rgb, size_t rgb_size,
                                  uint32_t width, uint32_t height,
                                  int32_t quality, HeifEncodedImage *out);

/* Validate an av1C / hvcC property payload and report the bit depth and
 * chroma format (0 mono, 1 4:2:0, 2 4:2:2, 3 4:4:4).  hvcC additionally
 * reports the NAL length field size (1, 2 or 4). */
QwHeifStatus heif_av1_parse_config(const uint8_t *config, size_t size,
                                   uint8_t *out_bit_depth,
                                   uint8_t *out_chroma_format);
QwHeifStatus heif_hevc_parse_config(const uint8_t *config, size_t size,
                                    uint8_t *out_bit_depth,
                                    uint8_t *out_chroma_format,
                                    uint8_t *out_length_size);

/* Assemble the ISOBMFF container for the given codec output and options. */
QwHeifStatus heif_write_container(QwHeifContainerKind container,
                                  uint32_t width, uint32_t height,
                                  const QwHeifEncodeOptions *options,
                                  const HeifEncodedImage *image,
                                  uint8_t **out_data, size_t *out_size);

/* Shared encode-argument validation (dimensions, options, RGB buffer). */
QwHeifStatus heif_validate_encode_args(const uint8_t *rgb, size_t rgb_size,
                                       uint32_t width, uint32_t height,
                                       QwHeifContainerKind container,
                                       const QwHeifEncodeOptions *options,
                                       QwHeifEncodeOptions *normalized);

/* Checked size arithmetic. */
int heif_mul_size(size_t a, size_t b, size_t *out);

#endif /* QUIREWISE_HEIF_INTERNAL_H */
