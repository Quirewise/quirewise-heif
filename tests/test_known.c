/* Decode independent known AVIF and HEIC fixtures (Image / corpus) and
 * compare RGB24 and native YUV output byte-for-byte with the committed
 * reference files. */
#include "test_util.h"

#include "quirewise/heif/heif.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct KnownCase {
    const char *file;      /* relative to tests/data/known */
    int is_heic;
    uint32_t width;
    uint32_t height;
    int subsampling;       /* 1 = 4:2:0, 0 = 4:4:4 / GBR */
    int matrix;
    int full_range;
} KnownCase;

static const KnownCase kKnown[] = {
    { "avif_420_matrix6_32x24.avif", 0, 32, 24, 1, 6, 1 },
    { "avif_aom444_64x48.avif", 0, 64, 48, 0, 2, 0 },
    { "avif_cdef_fi_32x24.avif", 0, 32, 24, 0, 0, 1 },
    { "avif_lossless_32x24.avif", 0, 32, 24, 0, 0, 1 },
    { "avif_lr_64x64.avif", 0, 64, 64, 0, 0, 1 },
    { "avif_plain_32x24.avif", 0, 32, 24, 0, 0, 1 },
    { "avif_ramp_256x256.avif", 0, 256, 256, 0, 0, 1 },
    { "avif_rav1e420_64x48.avif", 0, 64, 48, 1, 2, 0 },
    { "avif_rav1e_128x96.avif", 0, 128, 96, 0, 2, 0 },
    { "avif_sgr_96x96.avif", 0, 96, 96, 0, 0, 1 },
    { "avif_svt_128x96.avif", 0, 128, 96, 1, 2, 0 },
    { "avif_svt_64x64.avif", 0, 64, 64, 1, 2, 0 },
    { "heic_intra_32x24.heic", 1, 32, 24, 1, 6, 0 },
    { "heic_rows_128x96.heic", 1, 128, 96, 1, 6, 0 },
};

static void check_known_case(const KnownCase *kc)
{
    char rel[256];
    size_t file_size = 0;
    size_t rgb_size = 0;
    size_t yuv_size = 0;
    uint8_t *file;
    uint8_t *rgb_ref;
    uint8_t *yuv_ref;
    QwHeifFile parsed;
    const QwHeifItem *primary;
    QwHeifDecodedImage image;
    QwHeifDecodeOptions options;
    QwHeifStatus status;
    uint32_t expected_chroma = kc->subsampling ? 1u : 3u;

    snprintf(rel, sizeof(rel), "known/%s", kc->file);
    file = test_read_file(rel, &file_size);
    CHECK(file != NULL, "%s: read fixture", kc->file);
    if (!file) return;
    snprintf(rel, sizeof(rel), "known/%s.rgb24", kc->file);
    rgb_ref = test_read_file(rel, &rgb_size);
    CHECK(rgb_ref != NULL && rgb_size == (size_t)kc->width * kc->height * 3u,
          "%s: reference rgb size", kc->file);
    snprintf(rel, sizeof(rel), "known/%s", kc->file);
    {
        char *dot = strrchr(rel, '.');
        if (dot) strcpy(dot, ".yuv");
    }
    yuv_ref = test_read_file(rel, &yuv_size);
    CHECK(yuv_ref != NULL, "%s: reference yuv", kc->file);

    CHECK(qwheif_probe(file, file_size) == 1, "%s: probe", kc->file);

    qwheif_file_init(&parsed);
    status = qwheif_parse(file, file_size, &parsed);
    CHECK(status == QWHEIF_OK, "%s: parse status %d (%s)", kc->file, (int)status,
          qwheif_status_string(status));
    if (status == QWHEIF_OK) {
        CHECK(parsed.item_count == 1u, "%s: item_count %u", kc->file,
              (unsigned)parsed.item_count);
        CHECK(parsed.has_mdat == 1, "%s: has_mdat", kc->file);
        primary = qwheif_primary_item(&parsed);
        CHECK(primary != NULL, "%s: primary item", kc->file);
        if (primary) {
            CHECK(primary->type == (kc->is_heic ? QWHEIF_ITEM_HVC1
                                                : QWHEIF_ITEM_AV01),
                  "%s: item type", kc->file);
            CHECK(primary->width == kc->width && primary->height == kc->height,
                  "%s: ispe %ux%u", kc->file, (unsigned)primary->width,
                  (unsigned)primary->height);
            CHECK(primary->has_ispe && (kc->is_heic ? primary->has_hvcc
                                                    : primary->has_av1c),
                  "%s: config property", kc->file);
            CHECK(primary->codec_bit_depth == 8u, "%s: config bit depth %u",
                  kc->file, (unsigned)primary->codec_bit_depth);
            CHECK(primary->codec_chroma_format == expected_chroma,
                  "%s: config chroma %u", kc->file,
                  (unsigned)primary->codec_chroma_format);
            CHECK(primary->transform_count == 0u, "%s: no transforms", kc->file);
            {
                uint8_t *payload = NULL;
                size_t payload_size = 0;
                status = qwheif_item_copy_payload(&parsed, primary->id,
                                                  &payload, &payload_size);
                CHECK(status == QWHEIF_OK && payload != NULL && payload_size > 0u,
                      "%s: payload copy", kc->file);
                qwheif_free(payload);
            }
        }
    }
    qwheif_file_free(&parsed);

    /* Generic RGB24 decode. */
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(file, file_size, NULL, &image);
    CHECK(status == QWHEIF_OK, "%s: decode status %d (%s)", kc->file,
          (int)status, qwheif_status_string(status));
    if (status == QWHEIF_OK) {
        CHECK(image.format == QWHEIF_OUTPUT_RGB24, "%s: rgb format", kc->file);
        CHECK(image.width == kc->width && image.height == kc->height,
              "%s: decode dims", kc->file);
        CHECK(image.coded_width == kc->width &&
                  image.coded_height == kc->height,
              "%s: coded dims", kc->file);
        CHECK(image.bit_depth == 8, "%s: bit depth", kc->file);
        CHECK(image.matrix_coefficients == kc->matrix,
              "%s: matrix %d", kc->file, image.matrix_coefficients);
        CHECK(image.full_range == kc->full_range, "%s: full range %d", kc->file,
              image.full_range);
        CHECK(image.rotation == 0 && image.mirror == 0 && image.clap_applied == 0,
              "%s: no transforms applied", kc->file);
        CHECK(image.rgb != NULL && rgb_ref != NULL &&
                  test_rgb_equal(image.rgb, rgb_ref, rgb_size),
              "%s: RGB24 mismatch (hash %08x vs %08x)", kc->file,
              test_hash32(image.rgb, rgb_size), test_hash32(rgb_ref, rgb_size));
    }
    qwheif_image_free(&image);

    /* Explicit per-format entry point. */
    memset(&image, 0, sizeof(image));
    status = kc->is_heic
                 ? qwheif_decode_heic(file, file_size, NULL, &image)
                 : qwheif_decode_avif(file, file_size, NULL, &image);
    CHECK(status == QWHEIF_OK, "%s: explicit decode status %d", kc->file,
          (int)status);
    if (status == QWHEIF_OK && rgb_ref) {
        CHECK(image.rgb && test_rgb_equal(image.rgb, rgb_ref, rgb_size),
              "%s: explicit RGB24 mismatch", kc->file);
    }
    qwheif_image_free(&image);

    /* The other codec's explicit entry point must reject the container. */
    memset(&image, 0, sizeof(image));
    status = kc->is_heic
                 ? qwheif_decode_avif(file, file_size, NULL, &image)
                 : qwheif_decode_heic(file, file_size, NULL, &image);
    CHECK(status == QWHEIF_ERR_UNSUPPORTED_ITEM,
          "%s: wrong engine status %d", kc->file, (int)status);
    CHECK(image.rgb == NULL, "%s: wrong engine clears output", kc->file);
    qwheif_image_free(&image);

    /* YUV8 decode: compare the native planes against the ffmpeg reference. */
    qwheif_decode_options_init(&options);
    options.output_format = QWHEIF_OUTPUT_YUV8;
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(file, file_size, &options, &image);
    CHECK(status == QWHEIF_OK, "%s: yuv decode status %d", kc->file, (int)status);
    if (status == QWHEIF_OK) {
        CHECK(image.format == QWHEIF_OUTPUT_YUV8, "%s: yuv format", kc->file);
        CHECK(image.subsampling_x == kc->subsampling &&
                  image.subsampling_y == kc->subsampling,
              "%s: yuv subsampling %d/%d", kc->file, image.subsampling_x,
              image.subsampling_y);
        CHECK(image.matrix_coefficients == kc->matrix,
              "%s: yuv matrix %d", kc->file, image.matrix_coefficients);
        CHECK(image.rgb == NULL && image.planes[0] && image.planes[1] &&
                  image.planes[2],
              "%s: yuv planes", kc->file);
        if (kc->subsampling) {
            CHECK(image.plane_width[0] == kc->width &&
                      image.plane_height[0] == kc->height &&
                      image.plane_width[1] == kc->width / 2u &&
                      image.plane_height[1] == kc->height / 2u &&
                      image.plane_width[2] == kc->width / 2u &&
                      image.plane_height[2] == kc->height / 2u,
                  "%s: 4:2:0 plane sizes", kc->file);
        } else {
            CHECK(image.plane_width[0] == kc->width &&
                      image.plane_width[1] == kc->width &&
                      image.plane_width[2] == kc->width,
                  "%s: 4:4:4 plane sizes", kc->file);
        }
        {
            size_t pos = 0;
            int plane;
            size_t total = 0;
            for (plane = 0; plane < 3; ++plane)
                total += (size_t)image.plane_width[plane] *
                         image.plane_height[plane];
            CHECK(yuv_ref != NULL && total == yuv_size, "%s: yuv total %u/%u",
                  kc->file, (unsigned)total, (unsigned)yuv_size);
            if (yuv_ref && total == yuv_size) {
                for (plane = 0; plane < 3 && pos <= yuv_size; ++plane) {
                    size_t bytes = (size_t)image.plane_width[plane] *
                                   image.plane_height[plane];
                    CHECK(memcmp(image.planes[plane], yuv_ref + pos, bytes) == 0,
                          "%s: yuv plane %d mismatch", kc->file, plane);
                    pos += bytes;
                }
            }
        }
    }
    qwheif_image_free(&image);

    /* ignore_transforms yields the same pixels on fixtures without
     * transformative properties. */
    if (status == QWHEIF_OK) {
        qwheif_decode_options_init(&options);
        options.ignore_transforms = 1;
        memset(&image, 0, sizeof(image));
        status = qwheif_decode(file, file_size, &options, &image);
        CHECK(status == QWHEIF_OK && image.rgb && rgb_ref &&
                  test_rgb_equal(image.rgb, rgb_ref, rgb_size),
              "%s: ignore_transforms RGB", kc->file);
        qwheif_image_free(&image);
    }

    (void)expected_chroma;
    free(file);
    free(rgb_ref);
    free(yuv_ref);
}

/* corpus mapped corpus entries: identical bytes to the Image fixtures, received
 * at the target paths registered by corpus. */
static void check_corpus_entries(void)
{
    static const struct {
        const char *corpus;
        const char *known;
        uint32_t width;
        uint32_t height;
    } cases[] = {
        { "ci/image/avif_plain_32x24.avif", "known/avif_plain_32x24.avif", 32, 24 },
        { "ci/image/heic_intra_32x24.heic", "known/heic_intra_32x24.heic", 32, 24 },
    };
    size_t index;
    for (index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        size_t corpus_size = 0;
        size_t known_size = 0;
        size_t rgb_size = 0;
        uint8_t *corpus = test_read_file(cases[index].corpus, &corpus_size);
        uint8_t *known_file = test_read_file(cases[index].known, &known_size);
        char rgb_rel[128];
        uint8_t *rgb;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        CHECK(corpus != NULL, "corpus %s readable", cases[index].corpus);
        CHECK(known_file != NULL && corpus_size == known_size &&
                  memcmp(corpus, known_file, corpus_size) == 0,
              "corpus %s matches Image fixture bytes", cases[index].corpus);
        snprintf(rgb_rel, sizeof(rgb_rel), "%s.rgb24", cases[index].known);
        rgb = test_read_file(rgb_rel, &rgb_size);
        memset(&image, 0, sizeof(image));
        status = qwheif_decode(corpus, corpus_size, NULL, &image);
        CHECK(status == QWHEIF_OK, "corpus %s decode %d",
              cases[index].corpus, (int)status);
        if (status == QWHEIF_OK) {
            CHECK(image.width == cases[index].width &&
                      image.height == cases[index].height,
                  "corpus %s dims", cases[index].corpus);
            CHECK(rgb && image.rgb && test_rgb_equal(image.rgb, rgb, rgb_size),
                  "corpus %s RGB", cases[index].corpus);
        }
        qwheif_image_free(&image);
        free(corpus);
        free(known_file);
        free(rgb);
    }
}

void test_group_known(void)
{
    size_t index;
    for (index = 0; index < sizeof(kKnown) / sizeof(kKnown[0]); ++index)
        check_known_case(&kKnown[index]);
    check_corpus_entries();
}
