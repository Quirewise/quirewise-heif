/* Encode -> container -> decode round trips for AVIF (AV1 via QuirewiseAv1)
 * and HEIC (HEVC via quirewise-hevc), including registered distortion bounds
 * for lossy coding. */
#include "test_util.h"

#include "quirewise/heif/heif.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *pattern_rgb(uint32_t width, uint32_t height, int kind)
{
    size_t bytes = (size_t)width * height * 3u;
    uint8_t *rgb = (uint8_t *)malloc(bytes);
    if (!rgb) return NULL;
    test_rgb_pattern(rgb, width, height, kind);
    return rgb;
}

static void check_container_avif(const uint8_t *data, size_t size,
                                 uint32_t width, uint32_t height, int lossless)
{
    QwHeifFile file;
    const QwHeifItem *primary;
    QwHeifStatus status;
    CHECK(qwheif_probe(data, size) == 1, "avif container: probe");
    qwheif_file_init(&file);
    status = qwheif_parse(data, size, &file);
    CHECK(status == QWHEIF_OK, "avif container: parse %d", (int)status);
    if (status == QWHEIF_OK) {
        primary = qwheif_primary_item(&file);
        CHECK(file.major_brand == QWHEIF_BRAND_AVIF, "avif container: brand");
        CHECK(file.item_count == 1u, "avif container: item count");
        CHECK(primary && primary->type == QWHEIF_ITEM_AV01,
              "avif container: item type");
        CHECK(primary && primary->width == width && primary->height == height,
              "avif container: ispe");
        CHECK(primary && primary->has_ispe && primary->has_av1c &&
                  primary->has_pixi && primary->has_nclx,
              "avif container: properties");
        CHECK(primary && primary->codec_bit_depth == 8u,
              "avif container: config bit depth");
        CHECK(primary && primary->codec_chroma_format == (lossless ? 3u : 1u),
              "avif container: config chroma %u",
              primary ? (unsigned)primary->codec_chroma_format : 0u);
        CHECK(primary && primary->channel_count == 3u &&
                  primary->bits_per_channel[0] == 8u &&
                  primary->bits_per_channel[1] == 8u &&
                  primary->bits_per_channel[2] == 8u,
              "avif container: pixi");
        CHECK(primary && primary->extent_count == 1u, "avif container: extent");
        CHECK(primary && primary->transform_count == 0u,
              "avif container: no transforms");
    }
    qwheif_file_free(&file);
}

static void test_avif_lossless(uint32_t width, uint32_t height, int kind)
{
    uint8_t *rgb = pattern_rgb(width, height, kind);
    uint8_t *data = NULL;
    size_t size = 0;
    QwHeifEncodeOptions options;
    QwHeifDecodedImage image;
    QwHeifStatus status;
    char label[96];

    snprintf(label, sizeof(label), "avif lossless %ux%u kind %d", (unsigned)width,
             (unsigned)height, kind);
    if (!rgb) {
        CHECK(0, "%s: alloc", label);
        return;
    }
    qwheif_encode_options_init(&options);
    options.quality = 0;
    status = qwheif_encode_avif(rgb, (size_t)width * height * 3u, width, height,
                                &options, &data, &size);
    CHECK(status == QWHEIF_OK && data && size > 0u, "%s: encode status %d",
          label, (int)status);
    if (status != QWHEIF_OK || !data) {
        free(rgb);
        return;
    }
    check_container_avif(data, size, width, height, 1);

    /* Determinism and wrapper equivalence. */
    {
        uint8_t *data2 = NULL;
        size_t size2 = 0;
        QwHeifEncodeOptions default_options;
        uint8_t *data3 = NULL;
        size_t size3 = 0;
        qwheif_encode_options_init(&default_options);
        default_options.quality = 0;
        CHECK(qwheif_encode_avif(rgb, (size_t)width * height * 3u, width, height,
                                 &default_options, &data2, &size2) == QWHEIF_OK,
              "%s: encode again", label);
        CHECK(data2 && size2 == size && memcmp(data, data2, size) == 0,
              "%s: deterministic output", label);
        CHECK(qwheif_encode(rgb, (size_t)width * height * 3u, width, height,
                            QWHEIF_CONTAINER_AVIF, &default_options, &data3,
                            &size3) == QWHEIF_OK,
              "%s: generic encode", label);
        CHECK(data3 && size3 == size && memcmp(data, data3, size) == 0,
              "%s: generic equals wrapper", label);
        free(data2);
        free(data3);
    }

    /* RGB round trip must be bit-exact for lossless coding. */
    memset(&image, 0, sizeof(image));
    status = qwheif_decode_avif(data, size, NULL, &image);
    CHECK(status == QWHEIF_OK, "%s: decode status %d (%s)", label, (int)status,
          qwheif_status_string(status));
    if (status == QWHEIF_OK) {
        CHECK(image.width == width && image.height == height, "%s: dims", label);
        CHECK(image.format == QWHEIF_OUTPUT_RGB24, "%s: format", label);
        CHECK(image.matrix_coefficients == 0 && image.full_range == 1,
              "%s: identity metadata %d/%d", label, image.matrix_coefficients,
              image.full_range);
        CHECK(image.rotation == 0 && image.mirror == 0 && image.clap_applied == 0,
              "%s: no transforms", label);
        CHECK(image.rgb && test_rgb_equal(image.rgb, rgb,
                                          (size_t)width * height * 3u),
              "%s: RGB not bit-exact", label);
    }
    qwheif_image_free(&image);

    /* YUV round trip: identity 4:4:4 planes are G, B, R and must be exact. */
    {
        QwHeifDecodeOptions decode_options;
        qwheif_decode_options_init(&decode_options);
        decode_options.output_format = QWHEIF_OUTPUT_YUV8;
        memset(&image, 0, sizeof(image));
        status = qwheif_decode(data, size, &decode_options, &image);
        CHECK(status == QWHEIF_OK, "%s: yuv decode %d", label, (int)status);
        if (status == QWHEIF_OK && image.planes[0] && image.planes[1] &&
            image.planes[2]) {
            size_t count = (size_t)width * height;
            size_t index;
            int ok = image.subsampling_x == 0 && image.subsampling_y == 0 &&
                     image.plane_width[0] == width &&
                     image.plane_height[0] == height;
            for (index = 0; ok && index < count; ++index) {
                if (image.planes[0][index] != rgb[index * 3u + 1u] ||
                    image.planes[1][index] != rgb[index * 3u + 2u] ||
                    image.planes[2][index] != rgb[index * 3u + 0u]) {
                    ok = 0;
                }
            }
            CHECK(ok, "%s: YUV identity planes", label);
        }
        qwheif_image_free(&image);
    }

    printf("  avif lossless %ux%u kind %d: %zu bytes\n", (unsigned)width,
           (unsigned)height, kind, size);
    qwheif_free(data);
    free(rgb);
}

typedef struct LossyCase {
    uint32_t width;
    uint32_t height;
    int kind;
    int quality;
    double min_psnr;
    int max_error;
    const char *name;
} LossyCase;

static void test_avif_lossy(const LossyCase *lc)
{
    uint8_t *rgb = pattern_rgb(lc->width, lc->height, lc->kind);
    uint8_t *data = NULL;
    size_t size = 0;
    QwHeifEncodeOptions options;
    QwHeifDecodedImage image;
    QwHeifStatus status;
    double psnr = 0.0;
    int max_error = 0;

    if (!rgb) {
        CHECK(0, "avif lossy %s: alloc", lc->name);
        return;
    }
    qwheif_encode_options_init(&options);
    options.quality = lc->quality;
    status = qwheif_encode_avif(rgb, (size_t)lc->width * lc->height * 3u,
                                lc->width, lc->height, &options, &data, &size);
    CHECK(status == QWHEIF_OK && data && size > 0u, "avif lossy %s: encode %d",
          lc->name, (int)status);
    if (status != QWHEIF_OK || !data) {
        free(rgb);
        return;
    }
    check_container_avif(data, size, lc->width, lc->height, 0);
    {
        QwHeifFile file;
        const QwHeifItem *primary;
        qwheif_file_init(&file);
        if (qwheif_parse(data, size, &file) == QWHEIF_OK) {
            primary = qwheif_primary_item(&file);
            CHECK(primary && primary->has_nclx &&
                      primary->matrix_coefficients == 6u &&
                      primary->full_range == 1u,
                  "avif lossy %s: colr nclx 601 full", lc->name);
        }
        qwheif_file_free(&file);
    }
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, NULL, &image);
    CHECK(status == QWHEIF_OK, "avif lossy %s: decode %d", lc->name, (int)status);
    if (status == QWHEIF_OK && image.rgb) {
        CHECK(image.matrix_coefficients == 6 && image.full_range == 1,
              "avif lossy %s: matrix/full %d/%d", lc->name,
              image.matrix_coefficients, image.full_range);
        psnr = test_rgb_psnr(image.rgb, rgb,
                             (size_t)lc->width * lc->height * 3u, &max_error);
        CHECK(psnr >= lc->min_psnr, "avif lossy %s: PSNR %.2f < %.2f",
              lc->name, psnr, lc->min_psnr);
        CHECK(max_error <= lc->max_error, "avif lossy %s: max error %d > %d",
              lc->name, max_error, lc->max_error);
        printf("  avif lossy %-10s %ux%u q=%d: %zu bytes, PSNR %.2f dB, "
               "max %d\n",
               lc->name, (unsigned)lc->width, (unsigned)lc->height, lc->quality,
               size, psnr, max_error);
    }
    qwheif_image_free(&image);
    qwheif_free(data);
    free(rgb);
}

static void check_container_heic(const uint8_t *data, size_t size,
                                 uint32_t width, uint32_t height)
{
    QwHeifFile file;
    const QwHeifItem *primary;
    QwHeifStatus status;
    CHECK(qwheif_probe(data, size) == 1, "heic container: probe");
    qwheif_file_init(&file);
    status = qwheif_parse(data, size, &file);
    CHECK(status == QWHEIF_OK, "heic container: parse %d", (int)status);
    if (status == QWHEIF_OK) {
        primary = qwheif_primary_item(&file);
        CHECK(file.major_brand == QWHEIF_BRAND_HEIC, "heic container: brand");
        CHECK(file.item_count == 1u, "heic container: item count");
        CHECK(primary && primary->type == QWHEIF_ITEM_HVC1,
              "heic container: item type");
        CHECK(primary && primary->width == width && primary->height == height,
              "heic container: ispe");
        CHECK(primary && primary->has_ispe && primary->has_hvcc &&
                  primary->has_pixi && primary->has_nclx,
              "heic container: properties");
        CHECK(primary && primary->codec_bit_depth == 8u &&
                  primary->codec_chroma_format == 1u &&
                  primary->codec_length_size == 4u,
              "heic container: codec config");
        CHECK(primary && primary->has_nclx && primary->matrix_coefficients == 6u &&
                  primary->full_range == 0u &&
                  primary->color_primaries == 2u &&
                  primary->transfer_characteristics == 2u,
              "heic container: colr nclx");
        CHECK(primary && primary->extent_count == 1u, "heic container: extent");
        CHECK(primary && primary->transform_count == 0u,
              "heic container: no transforms");
    }
    qwheif_file_free(&file);
}

static void test_heic_lossy(const LossyCase *lc)
{
    uint8_t *rgb = pattern_rgb(lc->width, lc->height, lc->kind);
    uint8_t *data = NULL;
    size_t size = 0;
    QwHeifEncodeOptions options;
    QwHeifDecodedImage image;
    QwHeifStatus status;
    double psnr = 0.0;
    int max_error = 0;

    if (!rgb) {
        CHECK(0, "heic %s: alloc", lc->name);
        return;
    }
    qwheif_encode_options_init(&options);
    options.quality = lc->quality;
    status = qwheif_encode_heic(rgb, (size_t)lc->width * lc->height * 3u,
                                lc->width, lc->height, &options, &data, &size);
    CHECK(status == QWHEIF_OK && data && size > 0u, "heic %s: encode %d",
          lc->name, (int)status);
    if (status != QWHEIF_OK || !data) {
        free(rgb);
        return;
    }
    check_container_heic(data, size, lc->width, lc->height);
    {
        uint8_t *data2 = NULL;
        size_t size2 = 0;
        CHECK(qwheif_encode(rgb, (size_t)lc->width * lc->height * 3u, lc->width,
                            lc->height, QWHEIF_CONTAINER_HEIC, &options, &data2,
                            &size2) == QWHEIF_OK,
              "heic %s: generic encode", lc->name);
        CHECK(data2 && size2 == size && memcmp(data, data2, size) == 0,
              "heic %s: deterministic/generic equals wrapper", lc->name);
        free(data2);
    }
    memset(&image, 0, sizeof(image));
    status = qwheif_decode_heic(data, size, NULL, &image);
    CHECK(status == QWHEIF_OK, "heic %s: decode %d (%s)", lc->name, (int)status,
          qwheif_status_string(status));
    if (status == QWHEIF_OK && image.rgb) {
        CHECK(image.width == lc->width && image.height == lc->height,
              "heic %s: dims", lc->name);
        CHECK(image.matrix_coefficients == 6 && image.full_range == 0,
              "heic %s: metadata", lc->name);
        psnr = test_rgb_psnr(image.rgb, rgb,
                             (size_t)lc->width * lc->height * 3u, &max_error);
        CHECK(psnr >= lc->min_psnr, "heic %s: PSNR %.2f < %.2f", lc->name, psnr,
              lc->min_psnr);
        CHECK(max_error <= lc->max_error, "heic %s: max error %d > %d",
              lc->name, max_error, lc->max_error);
        printf("  heic qp=%-2d %-10s %ux%u: %zu bytes, PSNR %.2f dB, max %d\n",
               lc->quality, lc->name, (unsigned)lc->width, (unsigned)lc->height,
               size, psnr, max_error);
    }
    qwheif_image_free(&image);

    /* YUV output shape and metadata. */
    {
        QwHeifDecodeOptions decode_options;
        qwheif_decode_options_init(&decode_options);
        decode_options.output_format = QWHEIF_OUTPUT_YUV8;
        memset(&image, 0, sizeof(image));
        status = qwheif_decode(data, size, &decode_options, &image);
        CHECK(status == QWHEIF_OK, "heic %s: yuv decode %d", lc->name,
              (int)status);
        if (status == QWHEIF_OK) {
            CHECK(image.subsampling_x == 1 && image.subsampling_y == 1 &&
                      image.plane_width[0] == lc->width &&
                      image.plane_height[0] == lc->height &&
                      image.plane_width[1] == lc->width / 2u &&
                      image.plane_height[1] == lc->height / 2u &&
                      image.planes[0] && image.planes[1] && image.planes[2],
                  "heic %s: yuv layout", lc->name);
        }
        qwheif_image_free(&image);
    }
    qwheif_free(data);
    free(rgb);
}

static void test_defaults_and_edges(void)
{
    uint8_t rgb[32 * 24 * 3];
    uint8_t *data_default = NULL;
    size_t size_default = 0;
    uint8_t *data_explicit = NULL;
    size_t size_explicit = 0;
    QwHeifEncodeOptions options;

    test_rgb_pattern(rgb, 32, 24, 0);
    /* NULL options select AVIF default quality 80 and HEIC default QP 26. */
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, NULL, &data_default,
                             &size_default) == QWHEIF_OK,
          "avif default options encode");
    qwheif_encode_options_init(&options);
    options.quality = 80;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &data_explicit,
                             &size_explicit) == QWHEIF_OK,
          "avif explicit 80 encode");
    CHECK(data_default && data_explicit && size_default == size_explicit &&
              memcmp(data_default, data_explicit, size_default) == 0,
          "avif default is qindex 80");
    qwheif_free(data_default);
    qwheif_free(data_explicit);

    data_default = NULL;
    size_default = 0;
    data_explicit = NULL;
    size_explicit = 0;
    options.quality = 26;
    CHECK(qwheif_encode_heic(rgb, sizeof(rgb), 32, 24, &options, &data_explicit,
                             &size_explicit) == QWHEIF_OK,
          "heic explicit 26 encode");
    options.quality = -1;
    CHECK(qwheif_encode_heic(rgb, sizeof(rgb), 32, 24, &options, &data_default,
                             &size_default) == QWHEIF_OK,
          "heic default options encode");
    CHECK(data_default && data_explicit && size_default == size_explicit &&
              memcmp(data_default, data_explicit, size_default) == 0,
          "heic default is QP 26");
    qwheif_free(data_default);
    qwheif_free(data_explicit);

    /* Zeroed option structure means quality 0 (lossless AVIF, QP 0 HEIC). */
    {
        uint8_t *data_zero = NULL;
        size_t size_zero = 0;
        uint8_t *data_q0 = NULL;
        size_t size_q0 = 0;
        QwHeifEncodeOptions zero;
        memset(&zero, 0, sizeof(zero));
        qwheif_encode_options_init(&options);
        options.quality = 0;
        CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &zero, &data_zero,
                                 &size_zero) == QWHEIF_OK,
              "avif zeroed options encode");
        CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &data_q0,
                                 &size_q0) == QWHEIF_OK,
              "avif q0 encode");
        CHECK(data_zero && data_q0 && size_zero == size_q0 &&
                  memcmp(data_zero, data_q0, size_zero) == 0,
              "avif zeroed options = lossless q0");
        qwheif_free(data_zero);
        qwheif_free(data_q0);
    }

    /* HEIC quality 0 is QP 0, still lossy: the decoded RGB must not be
     * bit-exact for a non-trivial pattern. */
    {
        uint8_t *data = NULL;
        size_t size = 0;
        QwHeifDecodedImage image;
        QwHeifStatus status;
        qwheif_encode_options_init(&options);
        options.quality = 0;
        status = qwheif_encode_heic(rgb, sizeof(rgb), 32, 24, &options, &data,
                                    &size);
        CHECK(status == QWHEIF_OK, "heic qp0 encode %d", (int)status);
        if (status == QWHEIF_OK) {
            memset(&image, 0, sizeof(image));
            status = qwheif_decode(data, size, NULL, &image);
            CHECK(status == QWHEIF_OK, "heic qp0 decode %d", (int)status);
            if (status == QWHEIF_OK) {
                CHECK(!test_rgb_equal(image.rgb, rgb, sizeof(rgb)),
                      "heic qp0 is lossy (not bit-exact)");
            }
            qwheif_image_free(&image);
        }
        qwheif_free(data);
    }

    /* Quality boundaries. */
    {
        uint8_t *data = NULL;
        size_t size = 0;
        qwheif_encode_options_init(&options);
        options.quality = 255;
        CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &data,
                                 &size) == QWHEIF_OK,
              "avif qindex 255 encodes");
        qwheif_free(data);
        data = NULL;
        size = 0;
        options.quality = 51;
        CHECK(qwheif_encode_heic(rgb, sizeof(rgb), 32, 24, &options, &data,
                                 &size) == QWHEIF_OK,
              "heic qp 51 encodes");
        qwheif_free(data);
    }
}

void test_group_roundtrip(void)
{
    static const LossyCase avif_cases[] = {
        { 32, 24, 0, 80, 30.0, 64, "gradient" },
        { 32, 24, 1, 80, 30.0, 64, "ramp" },
        { 32, 24, 2, 80, 30.0, 48, "checker" },
        { 17, 13, 0, 80, 26.0, 64, "odd-gradient" },
        { 64, 48, 0, 160, 24.0, 96, "lowq" },
    };
    static const LossyCase heic_cases[] = {
        { 32, 24, 0, 10, 34.0, 32, "gradient" },
        { 32, 24, 0, 26, 30.0, 48, "gradient" },
        { 64, 48, 1, 26, 30.0, 48, "ramp" },
        { 72, 40, 2, 26, 30.0, 48, "checker" },
        { 130, 66, 0, 26, 30.0, 48, "wide" },
        { 8, 8, 0, 26, 22.0, 64, "tiny" },
        { 16, 16, 3, 26, 12.0, 190, "texture" },
        { 32, 24, 0, 40, 24.0, 64, "lowq" },
    };
    size_t index;

    test_avif_lossless(16, 16, 3);
    test_avif_lossless(32, 24, 0);
    test_avif_lossless(17, 13, 3);
    test_avif_lossless(64, 48, 1);
    test_avif_lossless(128, 96, 2);
    test_avif_lossless(32, 24, 2);

    for (index = 0; index < sizeof(avif_cases) / sizeof(avif_cases[0]); ++index)
        test_avif_lossy(&avif_cases[index]);

    for (index = 0; index < sizeof(heic_cases) / sizeof(heic_cases[0]); ++index)
        test_heic_lossy(&heic_cases[index]);

    test_defaults_and_edges();
}
