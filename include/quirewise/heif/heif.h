/*
 * Quirewise HEIF - standalone C11 HEIF/ISOBMFF container reader/writer with
 * AVIF (AV1) and HEIC (HEVC) image item entry points.
 *
 * The library parses and writes the subset of ISO/IEC 23008-12 (HEIF) and
 * ISO/IEC 14496-12 (ISOBMFF) needed for still image items with their primary
 * item, item properties, references and coded payloads.  AVIF items
 * ('av01' / AV1) are encoded and decoded through the public Quirewise AV1 API
 * (QuirewiseAv1) and HEIC items ('hvc1'/'hev1' / HEVC) through the public
 * Quirewise HEVC API (quirewise-hevc).  This library never depends on
 * Quirewise Image, PDF, the SDK, the CLI or any third-party codec.
 *
 * Scope of this release (0.1.0):
 *   - container: read/write ftyp, meta, hdlr, pitm, iloc, iinf/infe, iref,
 *     iprp/ipco/ipma, ispe, pixi, colr (nclx/prof/rICC), av1C, hvcC, irot,
 *     imir, clap, auxC, pasp, idat and mdat;
 *   - image items: primary item, additional image items (decode by item id),
 *     thumbnail ('thmb') and auxiliary ('auxl') references; alpha auxiliary
 *     items are recognised and preserved in the item table but alpha
 *     compositing is not implemented;
 *   - AVIF: 8-bit still images ('av01') in the subset supported by
 *     quirewise-av1 0.1.0 (single tile, intra key frame, 4:2:0 and 4:4:4);
 *   - HEIC: 8-bit 4:2:0 intra images ('hvc1'/'hev1') in the subset supported
 *     by quirewise-hevc 0.1.0 (single IDR slice per picture);
 *   - transforms: clap, irot and imir applied in item property association
 *     order (MIAF writers emit clean aperture, rotation, mirror);
 *   - output: RGB24 or planar 8-bit YUV (4:2:0 / 4:4:4).
 *
 * Unsupported container structures, item types, bit depths and codec subsets
 * are rejected with a documented status code; they are never silently
 * accepted.  See README.md and docs/CAPABILITY-MATRIX.md for the complete
 * capability matrix, evidence and extension list.
 *
 * Memory and error contract:
 *   - every buffer returned by this library is allocated by the library and
 *     must be released with the matching free function (qwheif_free() for
 *     byte buffers, qwheif_image_free() for decoded images, qwheif_file_free()
 *     for parsed files);
 *   - output parameters are cleared before work starts; on failure they are
 *     left empty and no allocation is retained;
 *   - a parsed QwHeifFile borrows the caller's input buffer: the input must
 *     stay valid and unchanged until qwheif_file_free() is called;
 *   - free functions accept NULL and structures that were zeroed or
 *     initialised by the matching *_init() function;
 *   - options and output structures carry a struct_size field; 0 selects the
 *     current size, a smaller non-zero value is rejected with
 *     QWHEIF_ERR_INVALID_ARGUMENT, a larger value is accepted for forward
 *     compatibility;
 *   - the library keeps no global mutable state; independent inputs may be
 *     processed concurrently.  A single parsed file or image must not be
 *     mutated concurrently.
 */
#ifndef QUIREWISE_HEIF_HEIF_H
#define QUIREWISE_HEIF_HEIF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Version and ABI                                                     */
/* ------------------------------------------------------------------ */

#define QWHEIF_VERSION_MAJOR 0
#define QWHEIF_VERSION_MINOR 1
#define QWHEIF_VERSION_PATCH 0
#define QWHEIF_VERSION_STRING "0.1.0"

/* Bumped whenever the layout of a public structure or an exported symbol
 * changes in a way that is not binary compatible. */
#define QWHEIF_ABI_VERSION 1u

#if defined(_WIN32) || defined(__CYGWIN__)
#  if defined(QWHEIF_STATIC)
#    define QWHEIF_API
#  elif defined(QWHEIF_BUILDING_DLL)
#    define QWHEIF_API __declspec(dllexport)
#  else
#    define QWHEIF_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) && __GNUC__ >= 4
#  define QWHEIF_API __attribute__((visibility("default")))
#else
#  define QWHEIF_API
#endif

/* Resource limits enforced while parsing containers.  Inputs that exceed a
 * limit are rejected with QWHEIF_ERR_LIMIT_EXCEEDED instead of being truncated
 * or silently accepted. */
#define QWHEIF_MAX_ITEMS 64u
#define QWHEIF_MAX_EXTENTS 8u
#define QWHEIF_MAX_PROPERTIES 64u
#define QWHEIF_MAX_ASSOCIATIONS 32u
#define QWHEIF_MAX_TRANSFORMS 4u
#define QWHEIF_MAX_REFERENCES 64u
#define QWHEIF_MAX_REFERENCE_TARGETS 128u
#define QWHEIF_MAX_BRANDS 16u

/* Default decode limits (overridable through QwHeifDecodeOptions). */
#define QWHEIF_DEFAULT_MAX_DIMENSION 8192u
#define QWHEIF_DEFAULT_MAX_PIXELS (64u * 1024u * 1024u)

/* FourCC helper.  The macros below are the identifiers used by the parser
 * and exposed to callers; values are big-endian packed characters. */
#define QWHEIF_FOURCC(a, b, c, d)                                             \
    (((uint32_t)(uint8_t)(a) << 24) | ((uint32_t)(uint8_t)(b) << 16) |        \
     ((uint32_t)(uint8_t)(c) << 8) | (uint32_t)(uint8_t)(d))

#define QWHEIF_BRAND_AVIF QWHEIF_FOURCC('a', 'v', 'i', 'f')
#define QWHEIF_BRAND_AVIS QWHEIF_FOURCC('a', 'v', 'i', 's')
#define QWHEIF_BRAND_HEIC QWHEIF_FOURCC('h', 'e', 'i', 'c')
#define QWHEIF_BRAND_HEIX QWHEIF_FOURCC('h', 'e', 'i', 'x')
#define QWHEIF_BRAND_HEVC QWHEIF_FOURCC('h', 'e', 'v', 'c')
#define QWHEIF_BRAND_HEVX QWHEIF_FOURCC('h', 'e', 'v', 'x')
#define QWHEIF_BRAND_MIF1 QWHEIF_FOURCC('m', 'i', 'f', '1')
#define QWHEIF_BRAND_MSF1 QWHEIF_FOURCC('m', 's', 'f', '1')

#define QWHEIF_ITEM_AV01 QWHEIF_FOURCC('a', 'v', '0', '1')
#define QWHEIF_ITEM_HVC1 QWHEIF_FOURCC('h', 'v', 'c', '1')
#define QWHEIF_ITEM_HEV1 QWHEIF_FOURCC('h', 'e', 'v', '1')
#define QWHEIF_ITEM_GRID QWHEIF_FOURCC('g', 'r', 'i', 'd')
#define QWHEIF_ITEM_IOVL QWHEIF_FOURCC('i', 'o', 'v', 'l')
#define QWHEIF_ITEM_IDEN QWHEIF_FOURCC('i', 'd', 'e', 'n')
#define QWHEIF_ITEM_EXIF QWHEIF_FOURCC('E', 'x', 'i', 'f')
#define QWHEIF_ITEM_MIME QWHEIF_FOURCC('m', 'i', 'm', 'e')

#define QWHEIF_REF_THMB QWHEIF_FOURCC('t', 'h', 'm', 'b')
#define QWHEIF_REF_AUXL QWHEIF_FOURCC('a', 'u', 'x', 'l')
#define QWHEIF_REF_DIMG QWHEIF_FOURCC('d', 'i', 'm', 'g')
#define QWHEIF_REF_CDSC QWHEIF_FOURCC('c', 'd', 's', 'c')

#define QWHEIF_PROP_ISPE QWHEIF_FOURCC('i', 's', 'p', 'e')
#define QWHEIF_PROP_PIXI QWHEIF_FOURCC('p', 'i', 'x', 'i')
#define QWHEIF_PROP_COLR QWHEIF_FOURCC('c', 'o', 'l', 'r')
#define QWHEIF_PROP_AV1C QWHEIF_FOURCC('a', 'v', '1', 'C')
#define QWHEIF_PROP_HVCC QWHEIF_FOURCC('h', 'v', 'c', 'C')
#define QWHEIF_PROP_IROT QWHEIF_FOURCC('i', 'r', 'o', 't')
#define QWHEIF_PROP_IMIR QWHEIF_FOURCC('i', 'm', 'i', 'r')
#define QWHEIF_PROP_CLAP QWHEIF_FOURCC('c', 'l', 'a', 'p')
#define QWHEIF_PROP_AUXC QWHEIF_FOURCC('a', 'u', 'x', 'C')
#define QWHEIF_PROP_PASP QWHEIF_FOURCC('p', 'a', 's', 'p')

/* ------------------------------------------------------------------ */
/* Status codes                                                        */
/* ------------------------------------------------------------------ */

/* Every function that returns QwHeifStatus or int status uses these values.
 * Zero is success and every error is negative. */
typedef enum QwHeifStatus {
    QWHEIF_OK = 0,
    /* A caller-supplied pointer, size, option value or struct size is
     * invalid. */
    QWHEIF_ERR_INVALID_ARGUMENT = -1,
    /* Allocation failed. */
    QWHEIF_ERR_OUT_OF_MEMORY = -2,
    /* Box structure, syntax, property value or item location is malformed. */
    QWHEIF_ERR_MALFORMED = -3,
    /* The input ends before a declared box, item payload or syntax element. */
    QWHEIF_ERR_TRUNCATED = -4,
    /* The file has no primary item, or the primary item id does not resolve
     * to a declared item. */
    QWHEIF_ERR_NO_PRIMARY = -5,
    /* An item reference ('iref', 'thmb', 'auxl', 'dimg', 'cdsc', ...) or an
     * item property association points to an item or property that does not
     * exist, or uses an external data reference. */
    QWHEIF_ERR_INVALID_REFERENCE = -6,
    /* A required item property (ispe, av1C, hvcC) is not associated. */
    QWHEIF_ERR_MISSING_PROPERTY = -7,
    /* A known property payload is invalid, contradicts a required property or
     * describes a crop outside the image. */
    QWHEIF_ERR_INVALID_PROPERTY = -8,
    /* The item type or a related item is outside the supported subset (grid,
     * overlay, derived image, auxiliary alpha item, protected item, external
     * data, item construction method 2, ...). */
    QWHEIF_ERR_UNSUPPORTED_ITEM = -9,
    /* The coded stream uses a bit depth other than 8. */
    QWHEIF_ERR_UNSUPPORTED_BIT_DEPTH = -10,
    /* The coded stream is well formed but uses a codec subset the dependency
     * codec rejects (multi-tile, inter frame, 4:4:4 HEVC, P slice,
     * non-integral clean aperture, ...). */
    QWHEIF_ERR_UNSUPPORTED_CODEC = -11,
    /* A container or codec resource limit was exceeded. */
    QWHEIF_ERR_LIMIT_EXCEEDED = -12,
    /* A caller-provided buffer is too small. */
    QWHEIF_ERR_BUFFER_TOO_SMALL = -13,
    /* An internal invariant failed; this indicates a library defect. */
    QWHEIF_ERR_INTERNAL = -14
} QwHeifStatus;

/* Human-readable name for a status code; never returns NULL. */
QWHEIF_API const char *qwheif_status_string(QwHeifStatus status);

/* Version/ABI queries.  qwheif_version_string() returns "0.1.0". */
QWHEIF_API const char *qwheif_version_string(void);
/* (major << 16) | (minor << 8) | patch */
QWHEIF_API uint32_t qwheif_version_number(void);
QWHEIF_API uint32_t qwheif_abi_version(void);

/* ------------------------------------------------------------------ */
/* Container model                                                     */
/* ------------------------------------------------------------------ */

/* One item extent as stored in 'iloc'.  The location is relative to the
 * item's construction base: the file start for construction method 0, the
 * 'idat' payload for method 1.  Construction method 2 is not supported. */
typedef struct QwHeifExtent {
    uint64_t offset;
    uint64_t length;
} QwHeifExtent;

/* One item described by 'iinf'/'infe' and located by 'iloc'.  All pointers
 * refer into the input buffer borrowed by QwHeifFile.
 *
 * Descriptive properties describe the reconstructed (coded) image before
 * transformative properties are applied.  `transform_order` lists the
 * associated transformative properties (QWHEIF_PROP_CLAP / IROT / IMIR) in
 * item property association order; `rotation`, `mirror_axis` and the `clap_*`
 * fields carry the corresponding parsed values. */
typedef struct QwHeifItem {
    uint32_t id;                    /* item_ID */
    uint32_t type;                  /* item_type fourcc, 0 when undeclared */
    uint32_t flags;                 /* infe full-box flags (bit 0 = hidden) */
    const char *name;               /* item_name (NUL-terminated in input) */
    uint8_t construction_method;    /* 0 = file, 1 = idat */
    uint64_t base_offset;           /* iloc base_offset (file/idat relative) */
    uint8_t hidden;                 /* 1 when infe flags bit 0 is set */
    uint8_t has_ispe;
    uint8_t has_pixi;
    uint8_t has_nclx;
    uint8_t has_icc;
    uint8_t has_av1c;
    uint8_t has_hvcc;
    uint8_t has_irot;
    uint8_t has_imir;
    uint8_t has_clap;
    uint8_t has_auxc;
    uint8_t has_pasp;
    uint8_t rotation;               /* irot: 0..3, units of 90 degrees CCW */
    uint8_t mirror_axis;            /* imir: 0 = vertical axis (left-right),
                                       1 = horizontal axis (top-bottom) */
    uint8_t full_range;             /* colr nclx full_range_flag */
    uint8_t channel_count;          /* pixi num_channels (0 when absent) */
    uint8_t bits_per_channel[4];    /* pixi bits_per_channel */
    uint8_t codec_bit_depth;        /* 8/10/12 parsed from av1C/hvcC, 0 if unknown */
    uint8_t codec_chroma_format;    /* 0 mono, 1 4:2:0, 2 4:2:2, 3 4:4:4,
                                       0xFF unknown */
    uint8_t codec_length_size;      /* hvcC lengthSizeMinusOne + 1 (1/2/4) */
    uint8_t transform_count;        /* entries used in transform_order */
    uint32_t transform_order[QWHEIF_MAX_TRANSFORMS]; /* property fourccs */
    uint32_t width;                 /* ispe width (coded, pre-transform) */
    uint32_t height;                /* ispe height (coded, pre-transform) */
    uint32_t color_primaries;       /* colr nclx (2 = unspecified) */
    uint32_t transfer_characteristics;
    uint32_t matrix_coefficients;
    uint32_t clap_width_n;
    uint32_t clap_width_d;
    uint32_t clap_height_n;
    uint32_t clap_height_d;
    int32_t clap_horiz_offset_n;
    uint32_t clap_horiz_offset_d;
    int32_t clap_vert_offset_n;
    uint32_t clap_vert_offset_d;
    uint32_t pixel_aspect_h;        /* pasp hSpacing */
    uint32_t pixel_aspect_v;        /* pasp vSpacing */
    const uint8_t *icc_profile;     /* colr 'prof'/'rICC' payload after type */
    size_t icc_size;
    const char *aux_type;           /* auxC aux_type string */
    const uint8_t *codec_config;    /* raw av1C or hvcC box payload */
    size_t codec_config_size;
    uint32_t extent_count;
    QwHeifExtent extents[QWHEIF_MAX_EXTENTS];
    uint32_t association_count;
    uint16_t associations[QWHEIF_MAX_ASSOCIATIONS]; /* 0-based property indices */
    uint8_t essential[QWHEIF_MAX_ASSOCIATIONS];     /* ipma essential bit */
} QwHeifItem;

/* One raw property in 'ipco'.  `data` points into the input buffer.  Parsed
 * values of the associated properties are mirrored into QwHeifItem. */
typedef struct QwHeifProperty {
    uint32_t type;
    const uint8_t *data;
    size_t size;
} QwHeifProperty;

/* One item reference from 'iref'.  Targets are stored in the file's
 * reference_targets array: QwHeifReference.target_offset is the index of the
 * first target, target_count the number of targets. */
typedef struct QwHeifReference {
    uint32_t type;          /* reference type fourcc: 'thmb', 'auxl', 'dimg'... */
    uint32_t from_id;       /* source item id */
    uint32_t target_offset;
    uint32_t target_count;
} QwHeifReference;

/* Parsed container.  Initialize with qwheif_file_init() or zero it before
 * calling qwheif_parse(); release with qwheif_file_free().  The structure
 * borrows the input buffer passed to qwheif_parse(). */
typedef struct QwHeifFile {
    uint32_t struct_size;
    const uint8_t *data;            /* borrowed input */
    size_t data_size;
    uint32_t major_brand;           /* ftyp major_brand */
    uint32_t minor_version;         /* ftyp minor_version */
    uint32_t brand_count;           /* compatible brands after major_brand */
    uint32_t brands[QWHEIF_MAX_BRANDS];
    uint32_t handler_type;          /* hdlr handler_type ('pict') */
    uint32_t primary_id;            /* pitm item_ID */
    int has_primary;                /* 1 when pitm was present */
    int has_mdat;
    int has_idat;
    const uint8_t *idat;            /* borrowed 'idat' payload, NULL if absent */
    size_t idat_size;
    uint32_t item_count;
    QwHeifItem *items;              /* owned array of item_count entries */
    uint32_t property_count;
    QwHeifProperty *properties;     /* owned array of property_count entries */
    uint32_t reference_count;
    QwHeifReference *references;    /* owned array of reference_count entries */
    uint32_t reference_target_count;
    uint32_t *reference_targets;    /* owned flattened target ids */
} QwHeifFile;

/* Detect whether the buffer is an HEIF-family container (ftyp brand in the
 * AVIF/HEIC/HEIF/MIAF family, a top-level 'meta' box with hdlr 'pict' and the
 * mandatory item boxes, and either 'mdat' or 'idat' data).  Returns 1 when
 * recognised, 0 otherwise.  It is a structural container probe: unsupported
 * items, properties or codec subsets are still recognised here and rejected
 * later by qwheif_parse()/qwheif_decode(). */
QWHEIF_API int qwheif_probe(const void *data, size_t size);

/* Initialise an empty file structure.  Equivalent to zeroing it and setting
 * struct_size to sizeof(QwHeifFile). */
QWHEIF_API void qwheif_file_init(QwHeifFile *file);

/* Release the arrays owned by a parsed file and zero the structure.  Safe on
 * NULL and on an initialised or zeroed structure.  The input buffer is not
 * freed. */
QWHEIF_API void qwheif_file_free(QwHeifFile *file);

/* Parse and validate a complete HEIF/ISOBMFF container.
 *
 * On success returns QWHEIF_OK and fills *out_file.  On failure returns the
 * first error and leaves *out_file empty (any previous content is released).
 * `data` must remain valid until qwheif_file_free() is called.
 *
 * Rejection paths and their status codes:
 *   - not an ISOBMFF file, wrong brands, corrupt box sizes or syntax, missing
 *     required boxes, duplicate mandatory boxes      -> MALFORMED
 *   - a box or item payload extends past the input   -> TRUNCATED
 *   - missing 'pitm', or the primary item id is unknown/undeclared
 *                                                     -> NO_PRIMARY
 *   - 'iref' or 'ipma' refers to an unknown item/property, or an item uses a
 *     non-zero data_reference_index                -> INVALID_REFERENCE
 *   - protected item, item construction method 2, unknown essential property,
 *     external data reference                      -> UNSUPPORTED_ITEM
 *   - item/extent/property/brand counts above the compiled limits
 *                                                     -> LIMIT_EXCEEDED
 */
QWHEIF_API QwHeifStatus qwheif_parse(const void *data, size_t size,
                                     QwHeifFile *out_file);

/* Return the primary item, or NULL when the file has none. */
QWHEIF_API const QwHeifItem *qwheif_primary_item(const QwHeifFile *file);

/* Look up an item by id; returns NULL when the id is not declared. */
QWHEIF_API const QwHeifItem *qwheif_find_item(const QwHeifFile *file,
                                              uint32_t id);

/* Item reference access.  qwheif_reference_count() returns the number of
 * reference boxes; qwheif_reference_at() returns one or NULL;
 * qwheif_reference_target() returns the target item id or 0 on a bad index. */
QWHEIF_API size_t qwheif_reference_count(const QwHeifFile *file);
QWHEIF_API const QwHeifReference *qwheif_reference_at(const QwHeifFile *file,
                                                      size_t index);
QWHEIF_API uint32_t qwheif_reference_target(const QwHeifFile *file,
                                            const QwHeifReference *reference,
                                            size_t index);

/* Convenience lookup of 'thmb' (thumbnail) and 'auxl' (auxiliary) references:
 * returns the item id of a thumbnail of `item_id` or of an auxiliary item for
 * `item_id`, or 0 when no such reference exists.  Item ids in real files
 * start at 1. */
QWHEIF_API uint32_t qwheif_thumbnail_item(const QwHeifFile *file,
                                          uint32_t item_id);
QWHEIF_API uint32_t qwheif_auxiliary_item(const QwHeifFile *file,
                                          uint32_t item_id);

/* Copy an item's coded payload into a newly allocated buffer.  Multiple
 * extents are concatenated in order.  On success returns QWHEIF_OK and the
 * caller releases *out_data with qwheif_free().  On failure *out_data is
 * NULL and *out_size is 0.  Errors: unknown item or missing extents ->
 * MALFORMED, extent outside the container data -> MALFORMED, item uses
 * construction method 2 (rejected at parse) or has no payload ->
 * MALFORMED/UNSUPPORTED_ITEM as documented above. */
QWHEIF_API QwHeifStatus qwheif_item_copy_payload(const QwHeifFile *file,
                                                 uint32_t item_id,
                                                 uint8_t **out_data,
                                                 size_t *out_size);

/* Release a buffer returned by qwheif_item_copy_payload() or by an encode
 * entry point.  Safe on NULL. */
QWHEIF_API void qwheif_free(void *buffer);

/* ------------------------------------------------------------------ */
/* Decoding                                                            */
/* ------------------------------------------------------------------ */

typedef enum QwHeifOutputFormat {
    QWHEIF_OUTPUT_RGB24 = 0, /* tightly packed R,G,B bytes, stride = width*3 */
    QWHEIF_OUTPUT_YUV8 = 1   /* planar 8-bit YUV / GBR planes */
} QwHeifOutputFormat;

/* Container selection for encoding. */
typedef enum QwHeifContainerKind {
    QWHEIF_CONTAINER_AVIF = 0, /* ftyp avif, primary item type 'av01' */
    QWHEIF_CONTAINER_HEIC = 1  /* ftyp heic, primary item type 'hvc1' */
} QwHeifContainerKind;

/* Mirror orientation used by encode options and decoded image metadata. */
typedef enum QwHeifMirror {
    QWHEIF_MIRROR_NONE = 0,
    QWHEIF_MIRROR_VERTICAL_AXIS = 1,   /* imir axis 0: left-right mirror */
    QWHEIF_MIRROR_HORIZONTAL_AXIS = 2  /* imir axis 1: top-bottom mirror */
} QwHeifMirror;

/* Decode options.  Initialize with qwheif_decode_options_init() or pass NULL
 * for defaults.  A zeroed structure is also valid and selects defaults. */
typedef struct QwHeifDecodeOptions {
    uint32_t struct_size;
    /* Maximum accepted coded/display dimension and pixel count; 0 selects
     * QWHEIF_DEFAULT_MAX_DIMENSION / QWHEIF_DEFAULT_MAX_PIXELS. */
    uint32_t max_width;
    uint32_t max_height;
    uint32_t max_pixels;
    int32_t output_format;      /* QwHeifOutputFormat; 0 = RGB24 */
    /* 0 (default) applies clap/irot/imir to the reconstructed image; 1
     * returns the coded pixels as stored in the container. */
    int32_t ignore_transforms;
    uint32_t reserved[4];
} QwHeifDecodeOptions;

/* Decoded image.  libowned buffers are released with qwheif_image_free().
 * The colour metadata describes the coded stream: for AVIF it comes from the
 * AV1 sequence header; for HEIC from the container 'colr' property when
 * present and otherwise defaults to limited-range BT.601 (matrix 6), which is
 * the fixed conversion used by quirewise-hevc 0.1.0. */
typedef struct QwHeifDecodedImage {
    uint32_t struct_size;
    uint32_t width;             /* output width after transforms */
    uint32_t height;            /* output height after transforms */
    uint32_t coded_width;       /* ispe width before transforms */
    uint32_t coded_height;      /* ispe height before transforms */
    int32_t format;             /* QwHeifOutputFormat */
    int32_t bit_depth;          /* 8 */
    int32_t subsampling_x;      /* YUV8 only: 1 = 4:2:0, 0 = 4:4:4 */
    int32_t subsampling_y;
    int32_t full_range;         /* 0 = limited, 1 = full */
    int32_t matrix_coefficients;/* AV1 matrix_coefficients / 6 = BT.601 */
    int32_t color_primaries;
    int32_t transfer_characteristics;
    int32_t rotation;           /* applied rotation: 0, 90, 180 or 270 */
    int32_t mirror;             /* applied QwHeifMirror; 0 = none */
    int32_t clap_applied;       /* 1 when a clean aperture was applied */
    uint8_t *rgb;               /* RGB24 buffer, owned (NULL for YUV8) */
    uint8_t *planes[3];         /* YUV8 plane buffers, owned (NULL for RGB24) */
    size_t strides[3];          /* bytes between rows of each plane */
    uint32_t plane_width[3];
    uint32_t plane_height[3];
} QwHeifDecodedImage;

/* Fill a decode options structure with defaults. */
QWHEIF_API void qwheif_decode_options_init(QwHeifDecodeOptions *options);

/* Release the buffers owned by a decoded image and zero the structure.  Safe
 * on NULL and on a zeroed structure. */
QWHEIF_API void qwheif_image_free(QwHeifDecodedImage *image);

/* Decode one image item of a parsed file (primary or non-primary, e.g. a
 * thumbnail) into *out_image.
 *
 * Item type dispatch:
 *   'av01'            -> quirewise-av1 decode path (AVIF)
 *   'hvc1' / 'hev1'   -> quirewise-hevc decode path (HEIC)
 *   derived/other     -> QWHEIF_ERR_UNSUPPORTED_ITEM
 *
 * Additional checks:
 *   - item must have 'ispe' and the matching codec configuration property
 *     ('av1C' for AV1, 'hvcC' for HEVC)                -> MISSING_PROPERTY
 *   - ispe dimensions must match the decoded bitstream -> INVALID_PROPERTY
 *   - pixi bits other than 8, or codec bit depth > 8   -> UNSUPPORTED_BIT_DEPTH
 *   - codec subset rejected by the dependency codec    -> UNSUPPORTED_CODEC
 *   - output size limits / codec limits                -> LIMIT_EXCEEDED
 *   - truncated/corrupt item payload or bitstream      -> TRUNCATED/MALFORMED
 *
 * For YUV8 output the planes are arranged as follows:
 *   - AV1 non-identity streams: plane 0 = Y, plane 1 = Cb, plane 2 = Cr, with
 *     (subsampling_x, subsampling_y) = (1,1) 4:2:0 or (0,0) 4:4:4;
 *   - AV1 identity streams (matrix_coefficients == 0): 4:4:4 planes are
 *     G, B, R in that order (matching AV1's identity mapping);
 *   - HEVC: plane 0 = Y, plane 1 = Cb, plane 2 = Cr, 4:2:0.
 * Plane rows are tightly packed (strides[p] = plane_width[p]). */
QWHEIF_API QwHeifStatus qwheif_decode_item(const QwHeifFile *file,
                                           uint32_t item_id,
                                           const QwHeifDecodeOptions *options,
                                           QwHeifDecodedImage *out_image);

/* Parse the container and decode its primary image item.  The primary item
 * type selects the codec path ('av01' or 'hvc1'/'hev1'); other item types
 * return QWHEIF_ERR_UNSUPPORTED_ITEM. */
QWHEIF_API QwHeifStatus qwheif_decode(const void *data, size_t size,
                                      const QwHeifDecodeOptions *options,
                                      QwHeifDecodedImage *out_image);

/* Explicit AVIF/HEIC entry points: parse the container and decode the primary
 * item, requiring it to be an AV1 ('av01') or HEVC ('hvc1'/'hev1') item
 * respectively.  A container whose primary item belongs to the other codec is
 * rejected with QWHEIF_ERR_UNSUPPORTED_ITEM, so callers can select the engine
 * from the container and never mix codec paths. */
QWHEIF_API QwHeifStatus qwheif_decode_avif(const void *data, size_t size,
                                           const QwHeifDecodeOptions *options,
                                           QwHeifDecodedImage *out_image);
QWHEIF_API QwHeifStatus qwheif_decode_heic(const void *data, size_t size,
                                           const QwHeifDecodeOptions *options,
                                           QwHeifDecodedImage *out_image);

/* ------------------------------------------------------------------ */
/* Encoding                                                            */
/* ------------------------------------------------------------------ */

/* Encode options.  Initialize with qwheif_encode_options_init() or pass NULL
 * for defaults (quality default, no transforms).  A zeroed structure is valid
 * and means: quality 0 (lossless AVIF / QP 0 HEIC), rotation 0, no mirror and
 * no clean aperture.
 *
 * Transform options are written into the container as irot/imir/clap
 * properties; the supplied RGB pixels are coded as-is.  A decoder that
 * applies transforms (the default) reproduces the transformed image. */
typedef struct QwHeifEncodeOptions {
    uint32_t struct_size;
    /* AVIF: AV1 qindex 0..255 (0 = lossless); HEIC: HEVC QP 0..51.
     * A negative value selects the default (AVIF 80 / HEIC 26). */
    int32_t quality;
    /* irot: 0, 90, 180 or 270 degrees counter-clockwise. */
    int32_t rotation;
    /* imir: QwHeifMirror value (0 = none, 1 = vertical axis, 2 = horizontal
     * axis). */
    int32_t mirror;
    /* Clean aperture: 0 = none, 1 = write 'clap'.  The aperture is given in
     * whole pixels relative to the image, with offsets relative to the image
     * centre.  AVIF requires (width - clap_width) and
     * (height - clap_height) to be even.  HEIC also accepts odd visible
     * apertures over an even, at least 8x8 coded picture, so callers can pad
     * an odd or small picture and restore its exact RGB24 visible area.  The
     * centred crop uses integer division; planar 4:2:0 YUV output still
     * requires chroma-aligned (even) crop geometry. */
    int32_t clap_enabled;
    uint32_t clap_width;
    uint32_t clap_height;
    int32_t clap_horizontal_offset;
    int32_t clap_vertical_offset;
    uint32_t reserved[4];
} QwHeifEncodeOptions;

/* Fill an encode options structure with defaults (quality default, no
 * transforms). */
QWHEIF_API void qwheif_encode_options_init(QwHeifEncodeOptions *options);

/* Encode tightly packed 8-bit RGB24 pixels as a still image container.
 *
 * `container` selects the format:
 *   QWHEIF_CONTAINER_AVIF -> 'avif' container with an 'av01' primary item.
 *       quality = AV1 qindex; 0 is lossless (4:4:4 identity, bit-exact RGB
 *       round trip); 1..255 is lossy 4:2:0 full-range BT.601 (QuirewiseAv1 default).
 *   QWHEIF_CONTAINER_HEIC -> 'heic' container with an 'hvc1' primary item.
     *       quality = HEVC QP (0..51); only 8-bit 4:2:0 lossy is available in
     *       quirewise-hevc 0.1.0.  The supplied coded RGB width and height must
     *       be even and at least 8; to preserve an odd or smaller visible area,
     *       pad the pixels and select that area with clap.  Lossless HEIC is
     *       not available (setting quality 0 selects QP 0, which is still
     *       lossy, not a lossless mode).
 *
 * On success returns QWHEIF_OK and stores a library-allocated container in
 * *out_data / *out_size; release with qwheif_free().  On failure *out_data is
 * NULL and *out_size is 0.  Errors include INVALID_ARGUMENT (bad pointers,
 * dimensions, quality, rotation, mirror, clap), LIMIT_EXCEEDED (dimensions
 * over the codec limits) and UNSUPPORTED_CODEC (dependency codec rejects the
 * subset). */
QWHEIF_API QwHeifStatus qwheif_encode(const uint8_t *rgb, size_t rgb_size,
                                      uint32_t width, uint32_t height,
                                      QwHeifContainerKind container,
                                      const QwHeifEncodeOptions *options,
                                      uint8_t **out_data, size_t *out_size);

/* Convenience wrappers with the container kind fixed. */
QWHEIF_API QwHeifStatus qwheif_encode_avif(const uint8_t *rgb, size_t rgb_size,
                                           uint32_t width, uint32_t height,
                                           const QwHeifEncodeOptions *options,
                                           uint8_t **out_data,
                                           size_t *out_size);
QWHEIF_API QwHeifStatus qwheif_encode_heic(const uint8_t *rgb, size_t rgb_size,
                                           uint32_t width, uint32_t height,
                                           const QwHeifEncodeOptions *options,
                                           uint8_t **out_data,
                                           size_t *out_size);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_HEIF_HEIF_H */
