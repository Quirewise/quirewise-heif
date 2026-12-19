/* Container parsing tests: brands, primary item, references, properties,
 * item-construction variants, multi-item/thumbnail/auxiliary/derived items
 * and decode-by-item dispatch. */
#include "test_util.h"

#include "quirewise/heif/heif.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *read_ok(const char *rel, size_t *size)
{
    uint8_t *data = test_read_file(rel, size);
    CHECK(data != NULL, "read %s", rel);
    return data;
}

static void expect_decode_rgb(const uint8_t *data, size_t size, uint32_t width,
                              uint32_t height, const char *rgb_rel,
                              const char *label)
{
    size_t ref_size = 0;
    uint8_t *ref;
    QwHeifDecodedImage image;
    QwHeifStatus status;
    ref = test_read_file(rgb_rel, &ref_size);
    CHECK(ref != NULL, "%s: reference rgb", label);
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, NULL, &image);
    CHECK(status == QWHEIF_OK, "%s: decode status %d (%s)", label, (int)status,
          qwheif_status_string(status));
    if (status == QWHEIF_OK) {
        CHECK(image.width == width && image.height == height,
              "%s: dims %ux%u", label, (unsigned)image.width,
              (unsigned)image.height);
        CHECK(ref && image.rgb && ref_size == (size_t)width * height * 3u &&
                  test_rgb_equal(image.rgb, ref, ref_size),
              "%s: RGB24 mismatch", label);
    }
    qwheif_image_free(&image);
    free(ref);
}

static void test_known_structure(void)
{
    static const struct {
        const char *rel;
        uint32_t major;
        int is_heic;
        uint32_t width, height;
        uint32_t chroma;
    } cases[] = {
        { "known/avif_plain_32x24.avif", QWHEIF_BRAND_AVIF, 0, 32, 24, 3 },
        { "known/avif_420_matrix6_32x24.avif", QWHEIF_BRAND_AVIF, 0, 32, 24, 1 },
        { "known/heic_intra_32x24.heic", QWHEIF_BRAND_HEIC, 1, 32, 24, 1 },
        { "known/heic_rows_128x96.heic", QWHEIF_BRAND_HEIC, 1, 128, 96, 1 },
    };
    size_t index;
    for (index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        size_t size = 0;
        uint8_t *data = read_ok(cases[index].rel, &size);
        QwHeifFile file;
        const QwHeifItem *primary;
        QwHeifStatus status;
        uint8_t *payload = NULL;
        size_t payload_size = 0;
        if (!data) continue;
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "%s: parse %d", cases[index].rel, (int)status);
        if (status == QWHEIF_OK) {
            CHECK(file.major_brand == cases[index].major, "%s: major brand",
                  cases[index].rel);
            CHECK(file.handler_type == QWHEIF_FOURCC('p', 'i', 'c', 't'),
                  "%s: pict handler", cases[index].rel);
            CHECK(file.has_primary && file.primary_id == 1u, "%s: primary id",
                  cases[index].rel);
            CHECK(file.reference_count == 0u, "%s: no references",
                  cases[index].rel);
            CHECK(qwheif_reference_count(&file) == 0u, "%s: ref count",
                  cases[index].rel);
            CHECK(qwheif_reference_at(&file, 0) == NULL, "%s: ref at 0",
                  cases[index].rel);
            CHECK(qwheif_thumbnail_item(&file, 1u) == 0u, "%s: no thumbnail",
                  cases[index].rel);
            CHECK(qwheif_auxiliary_item(&file, 1u) == 0u, "%s: no auxiliary",
                  cases[index].rel);
            primary = qwheif_primary_item(&file);
            CHECK(primary != NULL, "%s: primary", cases[index].rel);
            if (primary) {
                CHECK(primary->type == (cases[index].is_heic
                                            ? QWHEIF_ITEM_HVC1
                                            : QWHEIF_ITEM_AV01),
                      "%s: primary type", cases[index].rel);
                CHECK(primary->width == cases[index].width &&
                          primary->height == cases[index].height,
                      "%s: ispe", cases[index].rel);
                CHECK(primary->codec_chroma_format == cases[index].chroma,
                      "%s: chroma format %u", cases[index].rel,
                      (unsigned)primary->codec_chroma_format);
                CHECK(primary->construction_method == 0u, "%s: method 0",
                      cases[index].rel);
                CHECK(primary->extent_count == 1u, "%s: one extent",
                      cases[index].rel);
                CHECK(primary->hidden == 0u, "%s: not hidden", cases[index].rel);
                status = qwheif_item_copy_payload(&file, primary->id, &payload,
                                                  &payload_size);
                CHECK(status == QWHEIF_OK && payload_size > 0u,
                      "%s: payload copy", cases[index].rel);
                qwheif_free(payload);
                payload = NULL;
                CHECK(qwheif_item_copy_payload(&file, 999u, &payload,
                                               &payload_size) ==
                          QWHEIF_ERR_INVALID_ARGUMENT,
                      "%s: unknown item payload", cases[index].rel);
            }
            CHECK(qwheif_find_item(&file, 999u) == NULL, "%s: find unknown",
                  cases[index].rel);
        }
        qwheif_file_free(&file);
        /* Re-parsing an already parsed structure must release the previous
         * arrays without leaking or failing. */
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "%s: reparse", cases[index].rel);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "%s: parse over parsed", cases[index].rel);
        qwheif_file_free(&file);
        free(data);
    }
}

static void test_multi_item(void)
{
    size_t size = 0;
    uint8_t *data = read_ok("synthetic/multi_avif.avif", &size);
    uint8_t *plain = NULL;
    uint8_t *aom = NULL;
    size_t plain_size = 0;
    size_t aom_size = 0;
    uint8_t *intra = NULL;
    uint8_t *rows = NULL;
    size_t intra_size = 0;
    size_t rows_size = 0;

    plain = test_read_file("known/avif_plain_32x24.avif.rgb24", &plain_size);
    aom = test_read_file("known/avif_aom444_64x48.avif.rgb24", &aom_size);
    if (data) {
        QwHeifFile file;
        const QwHeifItem *item;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        int saw_thmb = 0;
        int saw_auxl = 0;
        int saw_cdsc = 0;
        size_t index;

        CHECK(qwheif_probe(data, size) == 1, "multi avif: probe");
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "multi avif: parse %d", (int)status);
        if (status == QWHEIF_OK) {
            CHECK(file.item_count == 4u, "multi avif: item_count %u",
                  (unsigned)file.item_count);
            CHECK(file.primary_id == 1u, "multi avif: primary id");
            CHECK(qwheif_thumbnail_item(&file, 1u) == 2u,
                  "multi avif: thumbnail of primary");
            CHECK(qwheif_auxiliary_item(&file, 1u) == 3u,
                  "multi avif: auxiliary of primary");
            CHECK(qwheif_thumbnail_item(&file, 2u) == 0u,
                  "multi avif: no thumbnail of thumbnail");
            CHECK(file.reference_count == 3u, "multi avif: 3 references");
            for (index = 0; index < qwheif_reference_count(&file); ++index) {
                const QwHeifReference *ref = qwheif_reference_at(&file, index);
                CHECK(ref != NULL, "multi avif: ref %u", (unsigned)index);
                if (!ref) continue;
                if (ref->type == QWHEIF_REF_THMB && ref->from_id == 2u &&
                    ref->target_count == 1u &&
                    qwheif_reference_target(&file, ref, 0) == 1u) {
                    saw_thmb = 1;
                }
                if (ref->type == QWHEIF_REF_AUXL && ref->from_id == 3u &&
                    ref->target_count == 1u &&
                    qwheif_reference_target(&file, ref, 0) == 1u) {
                    saw_auxl = 1;
                }
                if (ref->type == QWHEIF_REF_CDSC && ref->from_id == 4u &&
                    ref->target_count == 1u &&
                    qwheif_reference_target(&file, ref, 0) == 1u) {
                    saw_cdsc = 1;
                }
            }
            CHECK(saw_thmb && saw_auxl && saw_cdsc,
                  "multi avif: reference types thmb/auxl/cdsc");
            CHECK(qwheif_reference_target(&file, qwheif_reference_at(&file, 0),
                                          99u) == 0u,
                  "multi avif: bad target index");

            item = qwheif_find_item(&file, 2u);
            CHECK(item && item->type == QWHEIF_ITEM_AV01 && item->width == 64u &&
                      item->height == 48u,
                  "multi avif: thumbnail item");
            item = qwheif_find_item(&file, 3u);
            CHECK(item && item->has_auxc && item->aux_type &&
                      strstr(item->aux_type, "auxiliary:alpha") != NULL,
                  "multi avif: auxiliary item auxC");
            item = qwheif_find_item(&file, 4u);
            CHECK(item && item->type == QWHEIF_ITEM_EXIF &&
                      item->extent_count == 0u,
                  "multi avif: Exif item");

            /* Primary decode ignores the auxiliary item (no compositing). */
            memset(&image, 0, sizeof(image));
            status = qwheif_decode(data, size, NULL, &image);
            CHECK(status == QWHEIF_OK && image.width == 32u &&
                      image.height == 24u && image.rgb && plain &&
                      test_rgb_equal(image.rgb, plain, plain_size),
                  "multi avif: primary RGB");
            qwheif_image_free(&image);

            /* Thumbnail/non-primary decode by item id. */
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 2u, NULL, &image);
            CHECK(status == QWHEIF_OK && image.width == 64u &&
                      image.height == 48u && image.rgb && aom &&
                      test_rgb_equal(image.rgb, aom, aom_size),
                  "multi avif: thumbnail RGB");
            qwheif_image_free(&image);

            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 3u, NULL, &image);
            CHECK(status == QWHEIF_OK && image.rgb && plain &&
                      test_rgb_equal(image.rgb, plain, plain_size),
                  "multi avif: auxiliary item RGB");
            qwheif_image_free(&image);

            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 4u, NULL, &image);
            CHECK(status == QWHEIF_ERR_UNSUPPORTED_ITEM,
                  "multi avif: Exif decode status %d", (int)status);
            CHECK(image.rgb == NULL && image.planes[0] == NULL,
                  "multi avif: Exif decode clears output");
            qwheif_image_free(&image);
        }
        qwheif_file_free(&file);
    }
    free(data);

    /* HEIC multi-item container. */
    data = read_ok("synthetic/multi_heic.heic", &size);
    intra = test_read_file("known/heic_intra_32x24.heic.rgb24", &intra_size);
    rows = test_read_file("known/heic_rows_128x96.heic.rgb24", &rows_size);
    if (data) {
        QwHeifFile file;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        CHECK(qwheif_probe(data, size) == 1, "multi heic: probe");
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "multi heic: parse %d", (int)status);
        if (status == QWHEIF_OK) {
            CHECK(file.item_count == 4u, "multi heic: item_count");
            CHECK(qwheif_thumbnail_item(&file, 1u) == 2u,
                  "multi heic: thumbnail");
            CHECK(qwheif_auxiliary_item(&file, 1u) == 3u,
                  "multi heic: auxiliary");
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 1u, NULL, &image);
            CHECK(status == QWHEIF_OK && image.width == 32u &&
                      image.height == 24u && image.rgb && intra &&
                      test_rgb_equal(image.rgb, intra, intra_size),
                  "multi heic: primary RGB");
            qwheif_image_free(&image);
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 2u, NULL, &image);
            CHECK(status == QWHEIF_OK && image.width == 128u &&
                      image.height == 96u && image.rgb && rows &&
                      test_rgb_equal(image.rgb, rows, rows_size),
                  "multi heic: thumbnail RGB");
            qwheif_image_free(&image);
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 4u, NULL, &image);
            CHECK(status == QWHEIF_ERR_UNSUPPORTED_ITEM,
                  "multi heic: Exif decode %d", (int)status);
            qwheif_image_free(&image);
        }
        qwheif_file_free(&file);
    }
    free(data);
    free(plain);
    free(aom);
    free(intra);
    free(rows);
}

static void test_derived_and_variants(void)
{
    size_t size = 0;
    uint8_t *data;
    size_t plain_size = 0;
    size_t aom_size = 0;
    uint8_t *plain = test_read_file("known/avif_plain_32x24.avif.rgb24", &plain_size);
    uint8_t *aom = test_read_file("known/avif_aom444_64x48.avif.rgb24", &aom_size);

    /* grid primary: parseable, not decodable as a primary image, but the
     * referenced tiles remain decodable by item id. */
    data = read_ok("synthetic/grid_primary.avif", &size);
    if (data) {
        QwHeifFile file;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        const QwHeifItem *primary;
        CHECK(qwheif_probe(data, size) == 1, "grid: probe");
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "grid: parse %d", (int)status);
        if (status == QWHEIF_OK) {
            primary = qwheif_primary_item(&file);
            CHECK(primary && primary->type == QWHEIF_ITEM_GRID &&
                      primary->width == 96u && primary->height == 72u,
                  "grid: primary metadata");
            CHECK(file.reference_count == 1u &&
                      file.references[0].type == QWHEIF_REF_DIMG &&
                      file.references[0].from_id == 1u &&
                      file.references[0].target_count == 2u,
                  "grid: dimg reference");
            memset(&image, 0, sizeof(image));
            status = qwheif_decode(data, size, NULL, &image);
            CHECK(status == QWHEIF_ERR_UNSUPPORTED_ITEM,
                  "grid: primary decode %d", (int)status);
            CHECK(image.rgb == NULL, "grid: decode clears output");
            qwheif_image_free(&image);
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_avif(data, size, NULL, &image);
            CHECK(status == QWHEIF_ERR_UNSUPPORTED_ITEM,
                  "grid: avif entry %d", (int)status);
            qwheif_image_free(&image);
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 2u, NULL, &image);
            CHECK(status == QWHEIF_OK && image.rgb && plain &&
                      test_rgb_equal(image.rgb, plain, plain_size),
                  "grid: tile 0 decode");
            qwheif_image_free(&image);
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 3u, NULL, &image);
            CHECK(status == QWHEIF_OK && image.rgb && aom &&
                      test_rgb_equal(image.rgb, aom, aom_size),
                  "grid: tile 1 decode");
            qwheif_image_free(&image);
        }
        qwheif_file_free(&file);
        free(data);
    }

    /* overlay primary */
    data = read_ok("synthetic/iovl_primary.avif", &size);
    if (data) {
        QwHeifFile file;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "iovl: parse %d", (int)status);
        if (status == QWHEIF_OK) {
            CHECK(qwheif_primary_item(&file) &&
                      qwheif_primary_item(&file)->type == QWHEIF_ITEM_IOVL,
                  "iovl: primary type");
            memset(&image, 0, sizeof(image));
            status = qwheif_decode(data, size, NULL, &image);
            CHECK(status == QWHEIF_ERR_UNSUPPORTED_ITEM,
                  "iovl: decode %d", (int)status);
            qwheif_image_free(&image);
        }
        qwheif_file_free(&file);
        free(data);
    }

    /* Variant container syntax: pitm v1, infe v3, iinf v1, iloc v2 with
     * 32-bit ids and base_offset, iref v1, ipma v1 flags 1. */
    data = read_ok("synthetic/variant_v1v3.avif", &size);
    if (data) {
        QwHeifFile file;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        const QwHeifItem *primary;
        CHECK(qwheif_probe(data, size) == 1, "variant: probe");
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "variant: parse %d", (int)status);
        if (status == QWHEIF_OK) {
            CHECK(file.item_count == 2u, "variant: item_count");
            primary = qwheif_primary_item(&file);
            CHECK(primary && primary->id == 1u && primary->type == QWHEIF_ITEM_AV01,
                  "variant: primary");
            CHECK(primary && primary->base_offset > 0u &&
                      primary->extent_count == 1u &&
                      primary->extents[0].offset == 0u,
                  "variant: base_offset iloc");
            CHECK(qwheif_thumbnail_item(&file, 1u) == 2u,
                  "variant: iref v1 thumbnail");
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 1u, NULL, &image);
            CHECK(status == QWHEIF_OK && image.rgb && plain &&
                      test_rgb_equal(image.rgb, plain, plain_size),
                  "variant: primary RGB");
            qwheif_image_free(&image);
            memset(&image, 0, sizeof(image));
            status = qwheif_decode_item(&file, 2u, NULL, &image);
            CHECK(status == QWHEIF_OK && image.rgb && aom &&
                      test_rgb_equal(image.rgb, aom, aom_size),
                  "variant: thumbnail RGB");
            qwheif_image_free(&image);
        }
        qwheif_file_free(&file);
        free(data);
    }

    /* Payload stored in idat with construction method 1. */
    data = read_ok("synthetic/idat_avif.avif", &size);
    if (data) {
        QwHeifFile file;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        const QwHeifItem *primary;
        uint8_t *payload = NULL;
        size_t payload_size = 0;
        size_t plain_file_size = 0;
        uint8_t *plain_file =
            test_read_file("known/avif_plain_32x24.avif", &plain_file_size);
        QwHeifFile known_file;
        uint8_t *known_payload = NULL;
        size_t known_payload_size = 0;
        CHECK(qwheif_probe(data, size) == 1, "idat: probe");
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "idat: parse %d", (int)status);
        if (status == QWHEIF_OK) {
            CHECK(file.has_idat == 1 && file.has_mdat == 0, "idat: containers");
            primary = qwheif_primary_item(&file);
            CHECK(primary && primary->construction_method == 1u,
                  "idat: construction method");
            status = qwheif_item_copy_payload(&file, 1u, &payload, &payload_size);
            CHECK(status == QWHEIF_OK && payload != NULL, "idat: payload copy");
            /* The payload must equal the OBU stream inside the known fixture. */
            qwheif_file_init(&known_file);
            if (plain_file &&
                qwheif_parse(plain_file, plain_file_size, &known_file) ==
                    QWHEIF_OK) {
                status = qwheif_item_copy_payload(&known_file, 1u,
                                                  &known_payload,
                                                  &known_payload_size);
                CHECK(status == QWHEIF_OK && known_payload &&
                          payload_size == known_payload_size &&
                          memcmp(payload, known_payload, payload_size) == 0,
                      "idat: payload equals known fixture payload");
            }
            qwheif_file_free(&known_file);
            qwheif_free(payload);
            qwheif_free(known_payload);
            free(plain_file);
            memset(&image, 0, sizeof(image));
            status = qwheif_decode(data, size, NULL, &image);
            CHECK(status == QWHEIF_OK && image.rgb && plain &&
                      test_rgb_equal(image.rgb, plain, plain_size),
                  "idat: decoded RGB");
            qwheif_image_free(&image);
        }
        qwheif_file_free(&file);
        free(data);
    }

    /* Non-essential unknown property is ignored. */
    data = read_ok("synthetic/unknown_nonessential.avif", &size);
    if (data) {
        QwHeifFile file;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "unknown non-essential: parse %d", (int)status);
        if (status == QWHEIF_OK) {
            CHECK(file.property_count == 5u, "unknown non-essential: props %u",
                  (unsigned)file.property_count);
            CHECK(file.properties[4].type == QWHEIF_FOURCC('a', 'b', 'c', 'd'),
                  "unknown non-essential: property type");
            memset(&image, 0, sizeof(image));
            status = qwheif_decode(data, size, NULL, &image);
            CHECK(status == QWHEIF_OK && image.rgb && plain &&
                      test_rgb_equal(image.rgb, plain, plain_size),
                  "unknown non-essential: decoded RGB");
            qwheif_image_free(&image);
        }
        qwheif_file_free(&file);
        free(data);
    }

    /* Payload split across two contiguous extents is joined in order. */
    data = read_ok("synthetic/multi_extent_avif.avif", &size);
    if (data) {
        QwHeifFile file;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        const QwHeifItem *primary;
        uint8_t *payload = NULL;
        size_t payload_size = 0;
        uint8_t *plain_file = NULL;
        size_t plain_file_size = 0;
        QwHeifFile known_file;
        uint8_t *known_payload = NULL;
        size_t known_payload_size = 0;
        qwheif_file_init(&known_file);
        qwheif_file_init(&file);
        status = qwheif_parse(data, size, &file);
        CHECK(status == QWHEIF_OK, "multi extent: parse %d", (int)status);
        if (status == QWHEIF_OK) {
            primary = qwheif_primary_item(&file);
            CHECK(primary && primary->extent_count == 2u,
                  "multi extent: two extents");
            CHECK(primary && primary->extents[1].offset ==
                                 primary->extents[0].offset +
                                     primary->extents[0].length,
                  "multi extent: contiguous ranges");
            status = qwheif_item_copy_payload(&file, 1u, &payload,
                                              &payload_size);
            CHECK(status == QWHEIF_OK && payload != NULL,
                  "multi extent: payload copy");
            plain_file = test_read_file("known/avif_plain_32x24.avif",
                                        &plain_file_size);
            if (plain_file &&
                qwheif_parse(plain_file, plain_file_size, &known_file) ==
                    QWHEIF_OK) {
                status = qwheif_item_copy_payload(&known_file, 1u,
                                                  &known_payload,
                                                  &known_payload_size);
                CHECK(status == QWHEIF_OK && known_payload &&
                          payload_size == known_payload_size &&
                          memcmp(payload, known_payload, payload_size) == 0,
                      "multi extent: joined payload equals known payload");
            }
            qwheif_free(payload);
            qwheif_free(known_payload);
            free(plain_file);
            memset(&image, 0, sizeof(image));
            status = qwheif_decode(data, size, NULL, &image);
            CHECK(status == QWHEIF_OK && image.rgb && plain &&
                      test_rgb_equal(image.rgb, plain, plain_size),
                  "multi extent: decoded RGB");
            qwheif_image_free(&image);
        }
        qwheif_file_free(&known_file);
        qwheif_file_free(&file);
        free(data);
    }

    /* Transform property order is preserved from ipma association order. */
    data = read_ok("synthetic/orient_avif_combo.avif", &size);
    if (data) {
        QwHeifFile file;
        const QwHeifItem *primary;
        qwheif_file_init(&file);
        if (qwheif_parse(data, size, &file) == QWHEIF_OK) {
            primary = qwheif_primary_item(&file);
            CHECK(primary && primary->transform_count == 3u,
                  "orient combo: transform count");
            if (primary) {
                CHECK(primary->transform_order[0] == QWHEIF_PROP_CLAP &&
                          primary->transform_order[1] == QWHEIF_PROP_IROT &&
                          primary->transform_order[2] == QWHEIF_PROP_IMIR,
                      "orient combo: transform order");
                CHECK(primary->has_clap && primary->clap_width_n == 16u &&
                          primary->clap_height_n == 12u &&
                          primary->clap_horiz_offset_n == 4 &&
                          primary->clap_vert_offset_n == -2,
                      "orient combo: clap fields");
                CHECK(primary->has_irot && primary->rotation == 1u &&
                          primary->has_imir && primary->mirror_axis == 0u,
                      "orient combo: irot/imir fields");
                CHECK(primary->width == 32u && primary->height == 24u,
                      "orient combo: ispe stays coded size");
            }
        }
        qwheif_file_free(&file);
        free(data);
    }
    data = read_ok("synthetic/orient_heic_combo.heic", &size);
    if (data) {
        QwHeifFile file;
        const QwHeifItem *primary;
        qwheif_file_init(&file);
        if (qwheif_parse(data, size, &file) == QWHEIF_OK) {
            primary = qwheif_primary_item(&file);
            CHECK(primary && primary->transform_count == 3u &&
                      primary->transform_order[0] == QWHEIF_PROP_CLAP &&
                      primary->transform_order[1] == QWHEIF_PROP_IROT &&
                      primary->transform_order[2] == QWHEIF_PROP_IMIR &&
                      primary->rotation == 1u && primary->mirror_axis == 1u,
                  "orient heic combo: properties");
        }
        qwheif_file_free(&file);
        free(data);
    }

    free(plain);
    free(aom);
}

/* Packed 5-byte pixi (1 channel, 8 bits) must be accepted; the fixture is
 * from Image's libaom AVIF and declares num_channels = 1. */
static void test_pixi_tolerance(void)
{
    size_t size = 0;
    uint8_t *data = read_ok("known/avif_420_matrix6_32x24.avif", &size);
    if (!data) return;
    {
        QwHeifFile file;
        const QwHeifItem *primary;
        qwheif_file_init(&file);
        if (qwheif_parse(data, size, &file) == QWHEIF_OK) {
            primary = qwheif_primary_item(&file);
            CHECK(primary && primary->has_pixi && primary->channel_count == 1u &&
                      primary->bits_per_channel[0] == 8u,
                  "pixi 1-channel fixture parsed");
        }
        qwheif_file_free(&file);
    }
    expect_decode_rgb(data, size, 32, 24,
                      "known/avif_420_matrix6_32x24.avif.rgb24",
                      "pixi 1-channel decode");
    free(data);
}

void test_group_container(void)
{
    test_known_structure();
    test_multi_item();
    test_derived_and_variants();
    test_pixi_tolerance();
}
