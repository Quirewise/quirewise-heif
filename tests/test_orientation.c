/* Transformative property tests: clap, irot and imir decoded from hand-built
 * containers (independent expected pixels) and written by the encode API
 * (round trip plus ignore_transforms). */
#include "test_util.h"

#include "quirewise/heif/heif.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct OrientCase {
    const char *name;
    const char *ext;
    int is_heic;
    const char *base_file;
    const char *base_rgb;
    const char *base_yuv;
    int yuv420;
    uint32_t width;
    uint32_t height;
    int rotation;
    int mirror; /* QwHeifMirror */
    int clap;
} OrientCase;

static const OrientCase kCases[] = {
    { "orient_avif_irot90", "avif", 0, "known/avif_plain_32x24.avif",
      "known/avif_plain_32x24.avif.rgb24", "known/avif_plain_32x24.yuv", 0,
      24, 32, 90, 0, 0 },
    { "orient_avif_irot180", "avif", 0, "known/avif_plain_32x24.avif",
      "known/avif_plain_32x24.avif.rgb24", "known/avif_plain_32x24.yuv", 0,
      32, 24, 180, 0, 0 },
    { "orient_avif_irot270", "avif", 0, "known/avif_plain_32x24.avif",
      "known/avif_plain_32x24.avif.rgb24", "known/avif_plain_32x24.yuv", 0,
      24, 32, 270, 0, 0 },
    { "orient_avif_imir0", "avif", 0, "known/avif_plain_32x24.avif",
      "known/avif_plain_32x24.avif.rgb24", "known/avif_plain_32x24.yuv", 0,
      32, 24, 0, 1, 0 },
    { "orient_avif_imir1", "avif", 0, "known/avif_plain_32x24.avif",
      "known/avif_plain_32x24.avif.rgb24", "known/avif_plain_32x24.yuv", 0,
      32, 24, 0, 2, 0 },
    { "orient_avif_clap_center", "avif", 0, "known/avif_plain_32x24.avif",
      "known/avif_plain_32x24.avif.rgb24", "known/avif_plain_32x24.yuv", 0,
      16, 12, 0, 0, 1 },
    { "orient_avif_clap_offset", "avif", 0, "known/avif_plain_32x24.avif",
      "known/avif_plain_32x24.avif.rgb24", "known/avif_plain_32x24.yuv", 0,
      16, 12, 0, 0, 1 },
    { "orient_avif_combo", "avif", 0, "known/avif_plain_32x24.avif",
      "known/avif_plain_32x24.avif.rgb24", "known/avif_plain_32x24.yuv", 0,
      12, 16, 90, 1, 1 },
    { "orient_heic_irot90", "heic", 1, "known/heic_intra_32x24.heic",
      "known/heic_intra_32x24.heic.rgb24", "known/heic_intra_32x24.yuv", 1,
      24, 32, 90, 0, 0 },
    { "orient_heic_irot180", "heic", 1, "known/heic_intra_32x24.heic",
      "known/heic_intra_32x24.heic.rgb24", "known/heic_intra_32x24.yuv", 1,
      32, 24, 180, 0, 0 },
    { "orient_heic_irot270", "heic", 1, "known/heic_intra_32x24.heic",
      "known/heic_intra_32x24.heic.rgb24", "known/heic_intra_32x24.yuv", 1,
      24, 32, 270, 0, 0 },
    { "orient_heic_imir0", "heic", 1, "known/heic_intra_32x24.heic",
      "known/heic_intra_32x24.heic.rgb24", "known/heic_intra_32x24.yuv", 1,
      32, 24, 0, 1, 0 },
    { "orient_heic_imir1", "heic", 1, "known/heic_intra_32x24.heic",
      "known/heic_intra_32x24.heic.rgb24", "known/heic_intra_32x24.yuv", 1,
      32, 24, 0, 2, 0 },
    { "orient_heic_clap_center", "heic", 1, "known/heic_intra_32x24.heic",
      "known/heic_intra_32x24.heic.rgb24", "known/heic_intra_32x24.yuv", 1,
      16, 12, 0, 0, 1 },
    { "orient_heic_combo", "heic", 1, "known/heic_intra_32x24.heic",
      "known/heic_intra_32x24.heic.rgb24", "known/heic_intra_32x24.yuv", 1,
      12, 16, 90, 2, 1 },
};

static void check_orientation_case(const OrientCase *oc)
{
    char rel[160];
    size_t size = 0;
    size_t rgb_size = 0;
    size_t yuv_size = 0;
    size_t base_rgb_size = 0;
    size_t base_yuv_size = 0;
    uint8_t *data;
    uint8_t *rgb_ref;
    uint8_t *yuv_ref;
    uint8_t *base_rgb;
    uint8_t *base_yuv;
    QwHeifFile file;
    const QwHeifItem *primary;
    QwHeifDecodedImage image;
    QwHeifDecodeOptions options;
    QwHeifStatus status;
    int expected_transforms = (oc->clap ? 1 : 0) + (oc->rotation ? 1 : 0) +
                              (oc->mirror ? 1 : 0);

    snprintf(rel, sizeof(rel), "synthetic/%s.%s", oc->name, oc->ext);
    data = test_read_file(rel, &size);
    CHECK(data != NULL, "%s: fixture", oc->name);
    snprintf(rel, sizeof(rel), "synthetic/%s.rgb24", oc->name);
    rgb_ref = test_read_file(rel, &rgb_size);
    snprintf(rel, sizeof(rel), "synthetic/%s.yuv", oc->name);
    yuv_ref = test_read_file(rel, &yuv_size);
    base_rgb = test_read_file(oc->base_rgb, &base_rgb_size);
    base_yuv = test_read_file(oc->base_yuv, &base_yuv_size);
    CHECK(rgb_ref && yuv_ref && base_rgb && base_yuv, "%s: references",
          oc->name);
    if (!data || !rgb_ref || !yuv_ref || !base_rgb || !base_yuv) {
        free(data);
        free(rgb_ref);
        free(yuv_ref);
        free(base_rgb);
        free(base_yuv);
        return;
    }

    CHECK(qwheif_probe(data, size) == 1, "%s: probe", oc->name);
    qwheif_file_init(&file);
    status = qwheif_parse(data, size, &file);
    CHECK(status == QWHEIF_OK, "%s: parse %d", oc->name, (int)status);
    if (status == QWHEIF_OK) {
        primary = qwheif_primary_item(&file);
        CHECK(primary && primary->width == 32u && primary->height == 24u,
              "%s: ispe coded dims", oc->name);
        CHECK(primary && primary->transform_count == (uint8_t)expected_transforms,
              "%s: transform count %u", oc->name,
              primary ? (unsigned)primary->transform_count : 0u);
        if (primary && expected_transforms) {
            uint8_t expected_order[3];
            int count = 0;
            int index;
            if (oc->clap) expected_order[count++] = 0;
            if (oc->rotation) expected_order[count++] = 1;
            if (oc->mirror) expected_order[count++] = 2;
            for (index = 0; index < count; ++index) {
                uint32_t type = expected_order[index] == 0
                                    ? QWHEIF_PROP_CLAP
                                    : (expected_order[index] == 1
                                           ? QWHEIF_PROP_IROT
                                           : QWHEIF_PROP_IMIR);
                CHECK(primary->transform_order[index] == type,
                      "%s: transform order[%d]", oc->name, index);
            }
        }
    }
    qwheif_file_free(&file);

    /* Default decode applies transforms. */
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, NULL, &image);
    CHECK(status == QWHEIF_OK, "%s: decode %d (%s)", oc->name, (int)status,
          qwheif_status_string(status));
    if (status == QWHEIF_OK) {
        CHECK(image.width == oc->width && image.height == oc->height,
              "%s: output dims %ux%u", oc->name, (unsigned)image.width,
              (unsigned)image.height);
        CHECK(image.coded_width == 32u && image.coded_height == 24u,
              "%s: coded dims", oc->name);
        CHECK(image.rotation == oc->rotation, "%s: rotation %d", oc->name,
              image.rotation);
        CHECK(image.mirror == oc->mirror, "%s: mirror %d", oc->name,
              image.mirror);
        CHECK(image.clap_applied == oc->clap, "%s: clap applied", oc->name);
        CHECK(image.rgb && rgb_size == (size_t)oc->width * oc->height * 3u &&
                  test_rgb_equal(image.rgb, rgb_ref, rgb_size),
              "%s: RGB mismatch (hash %08x vs %08x)", oc->name,
              test_hash32(image.rgb, rgb_size), test_hash32(rgb_ref, rgb_size));
    }
    qwheif_image_free(&image);

    /* ignore_transforms returns the coded pixels. */
    qwheif_decode_options_init(&options);
    options.ignore_transforms = 1;
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, &options, &image);
    CHECK(status == QWHEIF_OK, "%s: ignore decode %d", oc->name, (int)status);
    if (status == QWHEIF_OK) {
        CHECK(image.width == 32u && image.height == 24u,
              "%s: ignore dims", oc->name);
        CHECK(image.rotation == 0 && image.mirror == 0 &&
                  image.clap_applied == 0,
              "%s: ignore metadata", oc->name);
        CHECK(image.rgb &&
                  test_rgb_equal(image.rgb, base_rgb, base_rgb_size),
              "%s: ignore RGB equals base", oc->name);
    }
    qwheif_image_free(&image);

    /* YUV output with transforms (validates plane-level rotation/mirror/crop
     * for both 4:4:4 GBR and 4:2:0 HEVC). */
    qwheif_decode_options_init(&options);
    options.output_format = QWHEIF_OUTPUT_YUV8;
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, &options, &image);
    CHECK(status == QWHEIF_OK, "%s: yuv decode %d (%s)", oc->name, (int)status,
          qwheif_status_string(status));
    if (status == QWHEIF_OK) {
        size_t total = (size_t)image.plane_width[0] * image.plane_height[0] +
                       (size_t)image.plane_width[1] * image.plane_height[1] +
                       (size_t)image.plane_width[2] * image.plane_height[2];
        CHECK(image.subsampling_x == (oc->yuv420 ? 1 : 0) &&
                  image.subsampling_y == (oc->yuv420 ? 1 : 0),
              "%s: yuv subsampling", oc->name);
        CHECK(total == yuv_size, "%s: yuv size %u/%u", oc->name,
              (unsigned)total, (unsigned)yuv_size);
        if (total == yuv_size) {
            size_t pos = 0;
            int plane;
            int ok = 1;
            for (plane = 0; plane < 3; ++plane) {
                size_t bytes = (size_t)image.plane_width[plane] *
                               image.plane_height[plane];
                if (!image.planes[plane] ||
                    memcmp(image.planes[plane], yuv_ref + pos, bytes) != 0) {
                    ok = 0;
                }
                pos += bytes;
            }
            CHECK(ok, "%s: YUV mismatch", oc->name);
        }
    }
    qwheif_image_free(&image);

    /* YUV without transforms equals the base YUV reference. */
    qwheif_decode_options_init(&options);
    options.output_format = QWHEIF_OUTPUT_YUV8;
    options.ignore_transforms = 1;
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, &options, &image);
    CHECK(status == QWHEIF_OK, "%s: yuv ignore decode %d", oc->name,
          (int)status);
    if (status == QWHEIF_OK) {
        size_t total = 0;
        size_t pos = 0;
        int plane;
        int ok = 1;
        for (plane = 0; plane < 3; ++plane)
            total += (size_t)image.plane_width[plane] *
                     image.plane_height[plane];
        CHECK(total == base_yuv_size, "%s: ignore yuv size", oc->name);
        if (total == base_yuv_size) {
            for (plane = 0; plane < 3; ++plane) {
                size_t bytes = (size_t)image.plane_width[plane] *
                               image.plane_height[plane];
                if (!image.planes[plane] ||
                    memcmp(image.planes[plane], base_yuv + pos, bytes) != 0) {
                    ok = 0;
                }
                pos += bytes;
            }
            CHECK(ok, "%s: ignore YUV equals base", oc->name);
        }
    }
    qwheif_image_free(&image);

    free(data);
    free(rgb_ref);
    free(yuv_ref);
    free(base_rgb);
    free(base_yuv);
}

/* Independent reference transform for the encode-side round trip. */
static uint8_t *encode_expected(const uint8_t *src, uint32_t w, uint32_t h,
                                int clap, uint32_t cw, uint32_t ch, int32_t hoff,
                                int32_t voff, int rotation, int mirror,
                                uint32_t *out_w, uint32_t *out_h)
{
    uint8_t *current = (uint8_t *)malloc((size_t)w * h * 3u);
    uint32_t cur_w = w;
    uint32_t cur_h = h;
    if (!current) return NULL;
    memcpy(current, src, (size_t)w * h * 3u);
    if (clap) {
        uint32_t left = (w - cw) / 2u + (uint32_t)hoff;
        uint32_t top = (h - ch) / 2u + (uint32_t)voff;
        uint8_t *next = (uint8_t *)malloc((size_t)cw * ch * 3u);
        if (!next) {
            free(current);
            return NULL;
        }
        test_crop_rgb(current, cur_w, cur_h, left, top, cw, ch, next);
        free(current);
        current = next;
        cur_w = cw;
        cur_h = ch;
    }
    if (rotation) {
        uint32_t nw = rotation == 180 ? cur_w : cur_h;
        uint32_t nh = rotation == 180 ? cur_h : cur_w;
        uint8_t *next = (uint8_t *)malloc((size_t)nw * nh * 3u);
        if (!next) {
            free(current);
            return NULL;
        }
        test_rotate_rgb(current, cur_w, cur_h, rotation, next);
        free(current);
        current = next;
        cur_w = nw;
        cur_h = nh;
    }
    if (mirror) {
        uint8_t *next = (uint8_t *)malloc((size_t)cur_w * cur_h * 3u);
        if (!next) {
            free(current);
            return NULL;
        }
        test_mirror_rgb(current, cur_w, cur_h, mirror - 1, next);
        free(current);
        current = next;
    }
    *out_w = cur_w;
    *out_h = cur_h;
    return current;
}

typedef struct EncodeOrientCase {
    const char *name;
    int rotation;
    int mirror;
    int clap;
    uint32_t clap_width;
    uint32_t clap_height;
    int32_t clap_h;
    int32_t clap_v;
} EncodeOrientCase;

static const EncodeOrientCase kEncodeCases[] = {
    { "irot90", 90, 0, 0, 0, 0, 0, 0 },
    { "irot180", 180, 0, 0, 0, 0, 0, 0 },
    { "irot270", 270, 0, 0, 0, 0, 0, 0 },
    { "imir0", 0, 1, 0, 0, 0, 0, 0 },
    { "imir1", 0, 2, 0, 0, 0, 0, 0 },
    { "clap_center", 0, 0, 1, 16, 12, 0, 0 },
    { "clap_offset", 0, 0, 1, 16, 12, 4, -2 },
    { "combo", 90, 1, 1, 16, 12, 4, -2 },
    { "combo2", 270, 2, 1, 16, 12, -4, 2 },
};

static void test_encode_orientation(int is_heic)
{
    const uint32_t width = 32;
    const uint32_t height = 24;
    uint8_t *rgb = (uint8_t *)malloc((size_t)width * height * 3u);
    size_t index;
    uint8_t *base_data = NULL;
    size_t base_size = 0;
    QwHeifEncodeOptions base_options;
    QwHeifDecodedImage base_image;
    QwHeifStatus status;
    const char *kind = is_heic ? "heic" : "avif";

    if (!rgb) {
        CHECK(0, "encode orientation: alloc");
        return;
    }
    test_rgb_pattern(rgb, width, height, 0);
    qwheif_encode_options_init(&base_options);
    base_options.quality = is_heic ? 10 : 0;
    status = is_heic
                 ? qwheif_encode_heic(rgb, (size_t)width * height * 3u, width,
                                      height, &base_options, &base_data,
                                      &base_size)
                 : qwheif_encode_avif(rgb, (size_t)width * height * 3u, width,
                                      height, &base_options, &base_data,
                                      &base_size);
    CHECK(status == QWHEIF_OK && base_data, "%s encode orientation: base %d",
          kind, (int)status);
    if (status != QWHEIF_OK || !base_data) {
        free(rgb);
        return;
    }
    memset(&base_image, 0, sizeof(base_image));
    status = qwheif_decode(base_data, base_size, NULL, &base_image);
    CHECK(status == QWHEIF_OK && base_image.rgb,
          "%s encode orientation: base decode %d", kind, (int)status);

    for (index = 0;
         index < sizeof(kEncodeCases) / sizeof(kEncodeCases[0]); ++index) {
        const EncodeOrientCase *ec = &kEncodeCases[index];
        QwHeifEncodeOptions options;
        uint8_t *data = NULL;
        size_t size = 0;
        QwHeifDecodedImage image;
        QwHeifDecodeOptions decode_options;
        uint8_t *expected;
        uint32_t exp_w = 0;
        uint32_t exp_h = 0;
        char label[128];

        snprintf(label, sizeof(label), "%s encode %s", kind, ec->name);
        qwheif_encode_options_init(&options);
        options.quality = is_heic ? 10 : 0;
        options.rotation = ec->rotation;
        options.mirror = ec->mirror;
        options.clap_enabled = ec->clap;
        options.clap_width = ec->clap_width;
        options.clap_height = ec->clap_height;
        options.clap_horizontal_offset = ec->clap_h;
        options.clap_vertical_offset = ec->clap_v;
        status = is_heic
                     ? qwheif_encode_heic(rgb, (size_t)width * height * 3u,
                                          width, height, &options, &data, &size)
                     : qwheif_encode_avif(rgb, (size_t)width * height * 3u,
                                          width, height, &options, &data, &size);
        CHECK(status == QWHEIF_OK && data, "%s: encode %d", label, (int)status);
        if (status != QWHEIF_OK || !data) {
            qwheif_free(data);
            continue;
        }

        /* Container properties record the transforms in MIAF order. */
        {
            QwHeifFile file;
            const QwHeifItem *primary;
            int expected_count = (ec->clap ? 1 : 0) + (ec->rotation ? 1 : 0) +
                                 (ec->mirror ? 1 : 0);
            qwheif_file_init(&file);
            if (qwheif_parse(data, size, &file) == QWHEIF_OK) {
                primary = qwheif_primary_item(&file);
                CHECK(primary && primary->transform_count == expected_count,
                      "%s: transform count", label);
                if (primary && expected_count) {
                    int pos = 0;
                    if (ec->clap) {
                        CHECK(primary->transform_order[pos] == QWHEIF_PROP_CLAP &&
                                  primary->has_clap &&
                                  primary->clap_width_n == ec->clap_width &&
                                  primary->clap_height_n == ec->clap_height &&
                                  primary->clap_horiz_offset_n == ec->clap_h &&
                                  primary->clap_vert_offset_n == ec->clap_v,
                              "%s: clap property", label);
                        ++pos;
                    }
                    if (ec->rotation) {
                        CHECK(primary->transform_order[pos] == QWHEIF_PROP_IROT &&
                                  primary->has_irot &&
                                  primary->rotation ==
                                      (uint8_t)(ec->rotation / 90),
                              "%s: irot property", label);
                        ++pos;
                    }
                    if (ec->mirror) {
                        CHECK(primary->transform_order[pos] == QWHEIF_PROP_IMIR &&
                                  primary->has_imir &&
                                  primary->mirror_axis ==
                                      (uint8_t)(ec->mirror - 1),
                              "%s: imir property", label);
                        ++pos;
                    }
                }
            } else {
                CHECK(0, "%s: reparse failed", label);
            }
            qwheif_file_free(&file);
        }

        expected = encode_expected(rgb, width, height, ec->clap,
                                   ec->clap_width, ec->clap_height, ec->clap_h,
                                   ec->clap_v, ec->rotation, ec->mirror, &exp_w,
                                   &exp_h);
        CHECK(expected != NULL, "%s: expected alloc", label);

        /* Default decode applies the recorded transforms; because the coded
         * payload is identical to the base encode (same pixels and quality,
         * deterministic codec), the result must equal the transformed decoded
         * base exactly. */
        memset(&image, 0, sizeof(image));
        status = qwheif_decode(data, size, NULL, &image);
        CHECK(status == QWHEIF_OK, "%s: decode %d", label, (int)status);
        if (status == QWHEIF_OK && expected && base_image.rgb) {
            CHECK(image.width == exp_w && image.height == exp_h,
                  "%s: dims %ux%u vs %ux%u", label, (unsigned)image.width,
                  (unsigned)image.height, (unsigned)exp_w, (unsigned)exp_h);
            CHECK(image.rotation == (ec->rotation % 360),
                  "%s: metadata rotation %d", label, image.rotation);
            CHECK(image.mirror == ec->mirror, "%s: metadata mirror %d", label,
                  image.mirror);
            CHECK(image.clap_applied == ec->clap, "%s: metadata clap", label);
            /* For AVIF lossless the transformed input equals transformed
             * decode; for HEIC lossy compare against transformed base decode. */
            {
                uint8_t *src = is_heic ? base_image.rgb : rgb;
                uint8_t *exp2 = encode_expected(src, width, height, ec->clap,
                                                ec->clap_width, ec->clap_height,
                                                ec->clap_h, ec->clap_v,
                                                ec->rotation, ec->mirror, &exp_w,
                                                &exp_h);
                CHECK(exp2 && image.rgb &&
                          test_rgb_equal(image.rgb, exp2,
                                         (size_t)exp_w * exp_h * 3u),
                      "%s: transformed RGB mismatch", label);
                free(exp2);
            }
        }
        qwheif_image_free(&image);

        /* ignore_transforms yields the coded (base) pixels exactly. */
        qwheif_decode_options_init(&decode_options);
        decode_options.ignore_transforms = 1;
        memset(&image, 0, sizeof(image));
        status = qwheif_decode(data, size, &decode_options, &image);
        CHECK(status == QWHEIF_OK, "%s: ignore decode %d", label, (int)status);
        if (status == QWHEIF_OK && base_image.rgb) {
            CHECK(image.width == width && image.height == height,
                  "%s: ignore dims", label);
            CHECK(image.rgb &&
                      test_rgb_equal(image.rgb, base_image.rgb,
                                     (size_t)width * height * 3u),
                  "%s: ignore RGB equals base decode", label);
        }
        qwheif_image_free(&image);

        free(expected);
        qwheif_free(data);
    }

    qwheif_image_free(&base_image);
    qwheif_free(base_data);
    free(rgb);
}

void test_group_orientation(void)
{
    size_t index;
    for (index = 0; index < sizeof(kCases) / sizeof(kCases[0]); ++index)
        check_orientation_case(&kCases[index]);
    test_encode_orientation(0);
    test_encode_orientation(1);
}
