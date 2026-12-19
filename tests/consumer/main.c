/* Minimal downstream consumer of the installed quirewise-heif package.
 *
 * It includes only the public header, links only through the imported CMake
 * target, and exercises both codec paths:
 *   - decode a known AVIF and HEIC fixture when paths are given on argv;
 *   - encode and decode a self-generated RGB image through AVIF (lossless)
 *     and HEIC (QP 26).
 */
#include "quirewise/heif/heif.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef QWHEIF_CONSUMER_MODE
#define QWHEIF_CONSUMER_MODE "unknown"
#endif

#define WIDTH 32u
#define HEIGHT 24u

static uint8_t *read_file(const char *path, size_t *out_size)
{
    FILE *file;
    long length;
    uint8_t *data;
    *out_size = 0;
    if (!path) return NULL;
    file = fopen(path, "rb");
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }
    length = ftell(file);
    if (length <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    data = (uint8_t *)malloc((size_t)length);
    if (!data) {
        fclose(file);
        return NULL;
    }
    if (fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    *out_size = (size_t)length;
    return data;
}

static void make_pattern(uint8_t *rgb)
{
    uint32_t x;
    uint32_t y;
    for (y = 0; y < HEIGHT; ++y) {
        for (x = 0; x < WIDTH; ++x) {
            uint8_t *p = rgb + ((size_t)y * WIDTH + x) * 3u;
            p[0] = (uint8_t)((x * 255u) / (WIDTH - 1u));
            p[1] = (uint8_t)((y * 255u) / (HEIGHT - 1u));
            p[2] = (uint8_t)(((x + y) * 255u) / (WIDTH + HEIGHT - 2u));
        }
    }
}

static int decode_fixture(const char *path, const char *label)
{
    size_t size = 0;
    uint8_t *data;
    QwHeifDecodedImage image;
    QwHeifStatus status;

    if (!path) return 1; /* optional */
    data = read_file(path, &size);
    if (!data) {
        fprintf(stderr, "%s: cannot read %s\n", label, path);
        return 0;
    }
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(data, size, NULL, &image);
    if (status != QWHEIF_OK || !image.rgb || image.width == 0u ||
        image.height == 0u) {
        fprintf(stderr, "%s: decode failed: %s (%d)\n", label,
                qwheif_status_string(status), (int)status);
        qwheif_image_free(&image);
        free(data);
        return 0;
    }
    printf("  %s: %ux%u, %s, hash %08x\n", label, (unsigned)image.width,
           (unsigned)image.height,
           image.format == QWHEIF_OUTPUT_RGB24 ? "RGB24" : "YUV8",
           (unsigned)(image.rgb[0] << 24 | image.rgb[1] << 16 |
                      image.rgb[2] << 8 | image.rgb[(size_t)image.width *
                                                      image.height * 3u - 1u]));
    qwheif_image_free(&image);
    free(data);
    return 1;
}

int main(int argc, char **argv)
{
    uint8_t rgb[WIDTH * HEIGHT * 3u];
    uint8_t *encoded = NULL;
    size_t encoded_size = 0;
    QwHeifEncodeOptions options;
    QwHeifDecodedImage image;
    QwHeifStatus status;
    int ok = 1;

    printf("quirewise-heif consumer (%s): version %s, ABI %u\n",
           QWHEIF_CONSUMER_MODE, qwheif_version_string(),
           (unsigned)qwheif_abi_version());
    if (strcmp(qwheif_version_string(), QWHEIF_VERSION_STRING) != 0 ||
        qwheif_abi_version() != QWHEIF_ABI_VERSION) {
        fprintf(stderr, "version/ABI mismatch between header and library\n");
        return 1;
    }

    make_pattern(rgb);

    /* AVIF lossless: RGB must round trip bit-exactly. */
    qwheif_encode_options_init(&options);
    options.quality = 0;
    status = qwheif_encode_avif(rgb, sizeof(rgb), WIDTH, HEIGHT, &options,
                                &encoded, &encoded_size);
    if (status != QWHEIF_OK || !encoded) {
        fprintf(stderr, "AVIF encode failed: %s (%d)\n",
                qwheif_status_string(status), (int)status);
        return 1;
    }
    memset(&image, 0, sizeof(image));
    status = qwheif_decode_avif(encoded, encoded_size, NULL, &image);
    if (status != QWHEIF_OK || !image.rgb || image.width != WIDTH ||
        image.height != HEIGHT ||
        memcmp(image.rgb, rgb, sizeof(rgb)) != 0) {
        fprintf(stderr, "AVIF decode/roundtrip failed: %s (%d)\n",
                qwheif_status_string(status), (int)status);
        ok = 0;
    } else {
        printf("  AVIF lossless roundtrip: %zu bytes, RGB exact\n",
               encoded_size);
    }
    qwheif_image_free(&image);
    qwheif_free(encoded);
    encoded = NULL;

    /* HEIC QP 26: must decode to the expected size. */
    qwheif_encode_options_init(&options);
    options.quality = 26;
    status = qwheif_encode_heic(rgb, sizeof(rgb), WIDTH, HEIGHT, &options,
                                &encoded, &encoded_size);
    if (status != QWHEIF_OK || !encoded) {
        fprintf(stderr, "HEIC encode failed: %s (%d)\n",
                qwheif_status_string(status), (int)status);
        return 1;
    }
    memset(&image, 0, sizeof(image));
    status = qwheif_decode_heic(encoded, encoded_size, NULL, &image);
    if (status != QWHEIF_OK || !image.rgb || image.width != WIDTH ||
        image.height != HEIGHT) {
        fprintf(stderr, "HEIC decode failed: %s (%d)\n",
                qwheif_status_string(status), (int)status);
        ok = 0;
    } else {
        printf("  HEIC QP 26 roundtrip: %zu bytes, %ux%u decoded\n",
               encoded_size, (unsigned)image.width, (unsigned)image.height);
    }
    qwheif_image_free(&image);
    qwheif_free(encoded);

    if (argc > 1) ok = decode_fixture(argv[1], "AVIF fixture") && ok;
    if (argc > 2) ok = decode_fixture(argv[2], "HEIC fixture") && ok;

    if (!ok) {
        fprintf(stderr, "consumer FAILED\n");
        return 1;
    }
    printf("consumer ok (%s)\n", QWHEIF_CONSUMER_MODE);
    return 0;
}
