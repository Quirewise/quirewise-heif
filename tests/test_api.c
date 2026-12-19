/* API, ABI, option validation, memory/error contract and ownership tests. */
#include "test_util.h"

#include "quirewise/heif/heif.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void test_identity(void)
{
    int status;
    CHECK(strcmp(qwheif_version_string(), "0.1.0") == 0, "version string");
    CHECK(qwheif_version_number() == ((0u << 16) | (1u << 8) | 0u),
          "version number");
    CHECK(qwheif_abi_version() == 1u, "abi version");
    for (status = 0; status >= -16; --status) {
        const char *text = qwheif_status_string((QwHeifStatus)status);
        CHECK(text != NULL && text[0] != '\0', "status string %d", status);
    }
    CHECK(qwheif_status_string((QwHeifStatus)1234) != NULL,
          "unknown status string");
    CHECK(strcmp(qwheif_status_string(QWHEIF_OK), "ok") == 0, "ok string");
}

static void test_probe(void)
{
    size_t avif_size = 0;
    size_t heic_size = 0;
    uint8_t *avif = test_read_file("known/avif_plain_32x24.avif", &avif_size);
    uint8_t *heic = test_read_file("known/heic_intra_32x24.heic", &heic_size);
    size_t grid_size = 0;
    uint8_t *grid = test_read_file("synthetic/grid_primary.avif", &grid_size);
    size_t miss_size = 0;
    uint8_t *miss = test_read_file("negative/primary_missing.avif", &miss_size);
    size_t nopitm_size = 0;
    uint8_t *nopitm = test_read_file("negative/missing_pitm.avif", &nopitm_size);
    size_t garbage_size = 0;
    uint8_t *garbage = test_read_file("negative/garbage.bin", &garbage_size);
    size_t nometa_size = 0;
    uint8_t *nometa = test_read_file("negative/no_meta.avif", &nometa_size);
    uint8_t tiny[4] = { 'Q', 'U', 'I', 'R' };

    CHECK(qwheif_probe(NULL, 0) == 0, "probe NULL");
    CHECK(qwheif_probe(tiny, sizeof(tiny)) == 0, "probe tiny");
    CHECK(qwheif_probe(tiny, sizeof(tiny) - 1) == 0, "probe short");
    CHECK(qwheif_probe(avif, avif_size) == 1, "probe AVIF");
    CHECK(qwheif_probe(heic, heic_size) == 1, "probe HEIC");
    CHECK(qwheif_probe(grid, grid_size) == 1, "probe grid container");
    CHECK(qwheif_probe(miss, miss_size) == 1, "probe primary-missing container");
    CHECK(qwheif_probe(nopitm, nopitm_size) == 0, "probe no-pitm container");
    CHECK(qwheif_probe(garbage, garbage_size) == 0, "probe garbage");
    CHECK(qwheif_probe(nometa, nometa_size) == 0, "probe no-meta");
    free(avif);
    free(heic);
    free(grid);
    free(miss);
    free(nopitm);
    free(garbage);
    free(nometa);
}

static void test_parse_contract(void)
{
    size_t size = 0;
    uint8_t *data = test_read_file("known/avif_plain_32x24.avif", &size);
    QwHeifFile file;
    QwHeifStatus status;

    CHECK(data != NULL, "parse contract fixture");
    if (!data) return;

    CHECK(qwheif_parse(data, size, NULL) == QWHEIF_ERR_INVALID_ARGUMENT,
          "parse NULL file");
    CHECK(qwheif_parse(NULL, size, &file) == QWHEIF_ERR_INVALID_ARGUMENT,
          "parse NULL data");
    memset(&file, 0, sizeof(file));
    CHECK(qwheif_parse(data, 0, &file) == QWHEIF_ERR_INVALID_ARGUMENT,
          "parse empty input");
    CHECK(file.struct_size == 0u || file.struct_size == sizeof(file),
          "parse empty keeps file empty");

    /* Zeroed output structure is valid input. */
    memset(&file, 0, sizeof(file));
    status = qwheif_parse(data, size, &file);
    CHECK(status == QWHEIF_OK, "parse into zeroed file");
    CHECK(file.struct_size == sizeof(file), "parse sets struct_size");
    CHECK(qwheif_primary_item(&file) != NULL, "parsed primary");
    /* Re-parse over a parsed structure releases the old arrays. */
    status = qwheif_parse(data, size, &file);
    CHECK(status == QWHEIF_OK, "parse over parsed file");
    qwheif_file_free(&file);
    CHECK(file.items == NULL && file.struct_size == 0u, "file_free clears");

    /* Wrong struct_size is rejected. */
    memset(&file, 0, sizeof(file));
    file.struct_size = 8u;
    CHECK(qwheif_parse(data, size, &file) == QWHEIF_ERR_INVALID_ARGUMENT,
          "parse bad struct_size");

    /* NULL-safe free functions. */
    qwheif_file_free(NULL);
    memset(&file, 0, sizeof(file));
    qwheif_file_free(&file);
    qwheif_file_init(&file);
    CHECK(file.struct_size == sizeof(file), "file_init struct_size");
    qwheif_file_free(&file);
    qwheif_file_free(&file);
    qwheif_free(NULL);
    qwheif_image_free(NULL);
    {
        QwHeifDecodedImage empty_image;
        memset(&empty_image, 0, sizeof(empty_image));
        qwheif_image_free(&empty_image);
        qwheif_image_free(&empty_image);
    }

    /* Lookup/accessors on NULL handles. */
    CHECK(qwheif_primary_item(NULL) == NULL, "primary NULL");
    CHECK(qwheif_find_item(NULL, 1u) == NULL, "find NULL");
    CHECK(qwheif_reference_count(NULL) == 0u, "ref count NULL");
    CHECK(qwheif_reference_at(NULL, 0) == NULL, "ref at NULL");
    CHECK(qwheif_reference_target(NULL, NULL, 0) == 0u, "ref target NULL");
    CHECK(qwheif_thumbnail_item(NULL, 1u) == 0u, "thumbnail NULL");
    CHECK(qwheif_auxiliary_item(NULL, 1u) == 0u, "auxiliary NULL");
    {
        uint8_t *payload = (uint8_t *)1;
        size_t payload_size = 99;
        CHECK(qwheif_item_copy_payload(NULL, 1u, &payload, &payload_size) ==
                  QWHEIF_ERR_INVALID_ARGUMENT,
              "payload NULL file");
        CHECK(payload == NULL && payload_size == 0u, "payload outputs cleared");
    }
    {
        uint8_t *payload = (uint8_t *)1;
        size_t payload_size = 99;
        CHECK(qwheif_item_copy_payload(NULL, 1u, &payload, NULL) ==
                  QWHEIF_ERR_INVALID_ARGUMENT,
              "payload NULL size");
        CHECK(qwheif_item_copy_payload(NULL, 1u, NULL, &payload_size) ==
                  QWHEIF_ERR_INVALID_ARGUMENT,
              "payload NULL data");
    }
    free(data);
}

static void test_decode_options(void)
{
    size_t size = 0;
    uint8_t *data = test_read_file("known/avif_plain_32x24.avif", &size);
    QwHeifDecodedImage image;
    QwHeifDecodeOptions options;
    QwHeifStatus status;

    typedef struct ExtDecodeOptions {
        QwHeifDecodeOptions base;
        uint32_t extra[4];
    } ExtDecodeOptions;
    ExtDecodeOptions ext;

    CHECK(data != NULL, "decode options fixture");
    if (!data) return;

    /* NULL options -> defaults. */
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, NULL, &image);
    CHECK(status == QWHEIF_OK && image.width == 32u && image.height == 24u,
          "decode NULL options");
    qwheif_image_free(&image);

    /* Zeroed options -> defaults. */
    memset(&options, 0, sizeof(options));
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, &options, &image);
    CHECK(status == QWHEIF_OK && image.width == 32u && image.rgb != NULL,
          "decode zeroed options");
    qwheif_image_free(&image);

    /* Too-small struct_size is rejected. */
    memset(&options, 0, sizeof(options));
    options.struct_size = 8u;
    memset(&image, 0, sizeof(image));
    CHECK(qwheif_decode(data, size, &options, &image) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "decode small struct_size");
    CHECK(image.rgb == NULL && image.width == 0u, "decode small clears");
    qwheif_image_free(&image);

    /* Larger struct_size is accepted for forward compatibility. */
    memset(&ext, 0, sizeof(ext));
    qwheif_decode_options_init(&ext.base);
    ext.base.struct_size = (uint32_t)sizeof(ext);
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, &ext.base, &image);
    CHECK(status == QWHEIF_OK && image.width == 32u && image.rgb != NULL,
          "decode extended struct_size");
    qwheif_image_free(&image);

    /* Invalid option values. */
    qwheif_decode_options_init(&options);
    options.output_format = 5;
    memset(&image, 0, sizeof(image));
    CHECK(qwheif_decode(data, size, &options, &image) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "decode bad output_format");
    qwheif_image_free(&image);
    qwheif_decode_options_init(&options);
    options.ignore_transforms = 2;
    memset(&image, 0, sizeof(image));
    CHECK(qwheif_decode(data, size, &options, &image) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "decode bad ignore_transforms");
    qwheif_image_free(&image);

    /* Decode limits. */
    qwheif_decode_options_init(&options);
    options.max_width = 16u;
    memset(&image, 0, sizeof(image));
    CHECK(qwheif_decode(data, size, &options, &image) ==
              QWHEIF_ERR_LIMIT_EXCEEDED,
          "decode max_width limit");
    CHECK(image.rgb == NULL, "limit clears output");
    qwheif_image_free(&image);
    qwheif_decode_options_init(&options);
    options.max_pixels = 10u;
    memset(&image, 0, sizeof(image));
    CHECK(qwheif_decode(data, size, &options, &image) ==
              QWHEIF_ERR_LIMIT_EXCEEDED,
          "decode max_pixels limit");
    qwheif_image_free(&image);

    /* Argument validation. */
    memset(&image, 0, sizeof(image));
    CHECK(qwheif_decode(NULL, 0, NULL, &image) == QWHEIF_ERR_INVALID_ARGUMENT,
          "decode NULL data");
    CHECK(qwheif_decode(data, size, NULL, NULL) == QWHEIF_ERR_INVALID_ARGUMENT,
          "decode NULL out");
    CHECK(qwheif_decode_item(NULL, 1u, NULL, &image) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "decode_item NULL file");
    {
        QwHeifFile file;
        qwheif_file_init(&file);
        CHECK(qwheif_decode_item(&file, 1u, NULL, NULL) ==
                  QWHEIF_ERR_INVALID_ARGUMENT,
              "decode_item NULL out");
        CHECK(qwheif_decode_item(&file, 1u, NULL, &image) ==
                  QWHEIF_ERR_INVALID_ARGUMENT,
              "decode_item unparsed file");
        qwheif_file_free(&file);
    }
    /* Repeated free is safe because free zeroes the structure. */
    qwheif_image_free(&image);
    qwheif_image_free(&image);

    free(data);
}

static void test_encode_validation(void)
{
    uint8_t rgb[4097 * 3];
    uint8_t *out = (uint8_t *)1;
    size_t out_size = 99;
    QwHeifEncodeOptions options;
    QwHeifStatus status;

    memset(rgb, 0x40, sizeof(rgb));
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, NULL, NULL, &out_size) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "encode NULL out_data");
    CHECK(out_size == 0u, "encode clears out_size");
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, NULL, &out, NULL) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "encode NULL out_size");
    CHECK(out == NULL, "encode clears out_data");
    CHECK(qwheif_encode_avif(NULL, 0, 32, 24, NULL, &out, &out_size) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "encode NULL rgb");
    CHECK(out == NULL && out_size == 0u, "encode NULL rgb clears outputs");
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 0, 24, NULL, &out, &out_size) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "encode zero width");
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 0, NULL, &out, &out_size) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "encode zero height");
    CHECK(qwheif_encode_avif(rgb, 10, 32, 24, NULL, &out, &out_size) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "encode short rgb buffer");
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 4097, 1, NULL, &out, &out_size) ==
              QWHEIF_ERR_LIMIT_EXCEEDED,
          "encode AVIF width limit");
    CHECK(out == NULL && out_size == 0u, "encode limit clears outputs");
    CHECK(qwheif_encode_heic(rgb, sizeof(rgb), 31, 24, NULL, &out, &out_size) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "encode HEIC odd width");
    CHECK(qwheif_encode_heic(rgb, sizeof(rgb), 6, 8, NULL, &out, &out_size) ==
              QWHEIF_ERR_INVALID_ARGUMENT,
          "encode HEIC too small");
    CHECK(qwheif_encode(rgb, sizeof(rgb), 32, 24, (QwHeifContainerKind)7, NULL,
                        &out, &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode bad container kind");

    qwheif_encode_options_init(&options);
    options.quality = 256;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode AVIF quality 256");
    qwheif_encode_options_init(&options);
    options.quality = 52;
    CHECK(qwheif_encode_heic(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode HEIC QP 52");
    qwheif_encode_options_init(&options);
    options.rotation = 45;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode rotation 45");
    qwheif_encode_options_init(&options);
    options.rotation = 360;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode rotation 360");
    qwheif_encode_options_init(&options);
    options.mirror = 3;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode mirror 3");
    qwheif_encode_options_init(&options);
    options.clap_enabled = 2;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode clap_enabled 2");
    qwheif_encode_options_init(&options);
    options.clap_enabled = 1;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode clap zero size");
    qwheif_encode_options_init(&options);
    options.clap_enabled = 1;
    options.clap_width = 15;
    options.clap_height = 12;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode clap odd difference");
    qwheif_encode_options_init(&options);
    options.clap_enabled = 1;
    options.clap_width = 16;
    options.clap_height = 12;
    options.clap_horizontal_offset = 10;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode clap outside image");
    qwheif_encode_options_init(&options);
    options.clap_enabled = 0;
    options.clap_width = 16;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode clap fields without enable");
    qwheif_encode_options_init(&options);
    options.clap_enabled = 0;
    options.clap_height = 12;
    CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &options, &out,
                             &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
          "encode clap height without enable");

    /* Too-small option struct_size. */
    {
        QwHeifEncodeOptions bad;
        qwheif_encode_options_init(&bad);
        bad.struct_size = 8u;
        CHECK(qwheif_encode_avif(rgb, sizeof(rgb), 32, 24, &bad, &out,
                                 &out_size) == QWHEIF_ERR_INVALID_ARGUMENT,
              "encode small struct_size");
    }

    /* Larger struct_size is accepted and matches the base options. */
    {
        typedef struct ExtEncodeOptions {
            QwHeifEncodeOptions base;
            uint32_t extra[4];
        } ExtEncodeOptions;
        ExtEncodeOptions ext;
        QwHeifEncodeOptions base;
        uint8_t *data_a = NULL;
        uint8_t *data_b = NULL;
        size_t size_a = 0;
        size_t size_b = 0;
        memset(&ext, 0, sizeof(ext));
        qwheif_encode_options_init(&ext.base);
        ext.base.struct_size = (uint32_t)sizeof(ext);
        ext.base.quality = 90;
        ext.extra[0] = 0xDEADBEEFu;
        qwheif_encode_options_init(&base);
        base.quality = 90;
        status = qwheif_encode_avif(rgb, 32u * 24u * 3u, 32, 24, &ext.base,
                                    &data_a, &size_a);
        CHECK(status == QWHEIF_OK && data_a != NULL, "encode extended struct");
        status = qwheif_encode_avif(rgb, 32u * 24u * 3u, 32, 24, &base,
                                    &data_b, &size_b);
        CHECK(status == QWHEIF_OK && data_b != NULL &&
                  size_a == size_b && memcmp(data_a, data_b, size_a) == 0,
              "encode extended struct equals base");
        qwheif_free(data_a);
        qwheif_free(data_b);
    }

    (void)status;
}

static void test_heic_padded_clap(void)
{
    uint8_t rgb[8u * 8u * 3u];
    QwHeifEncodeOptions options;
    uint8_t *data = NULL;
    size_t size = 0;
    QwHeifDecodedImage image;
    QwHeifStatus status;
    size_t i;

    for (i = 0u; i < sizeof(rgb); ++i) rgb[i] = 96u;
    qwheif_encode_options_init(&options);
    options.quality = 26;
    options.clap_enabled = 1;
    options.clap_width = 5u;
    options.clap_height = 3u;
    status = qwheif_encode_heic(rgb, sizeof(rgb), 8u, 8u, &options, &data,
                                &size);
    CHECK(status == QWHEIF_OK && data != NULL && size > 0u,
          "heic odd clean aperture encodes");
    if (status == QWHEIF_OK && data != NULL) {
        memset(&image, 0, sizeof(image));
        status = qwheif_decode_heic(data, size, NULL, &image);
        CHECK(status == QWHEIF_OK && image.rgb != NULL &&
                  image.width == 5u && image.height == 3u &&
                  image.clap_applied == 1,
              "heic odd clean aperture decodes to its visible size");
        if (status == QWHEIF_OK && image.rgb != NULL) {
            int within_bound = 1;
            for (i = 0u; i < 5u * 3u * 3u; ++i) {
                if (abs((int)image.rgb[i] - 96) > 64) within_bound = 0;
            }
            CHECK(within_bound, "heic odd clean aperture pixels survive QP26");
        }
        qwheif_image_free(&image);
    }
    qwheif_free(data);
}

void test_group_api(void)
{
    test_identity();
    test_probe();
    test_parse_contract();
    test_decode_options();
    test_encode_validation();
    test_heic_padded_clap();
}
