/* Direct-call example for quirewise-heif.
 *
 * Builds a synthetic 32x24 RGB image, encodes it as an AVIF (lossless) and as
 * a HEIC (QP 26), parses the containers back, decodes them and verifies the
 * round trip.  Optionally writes the two containers to paths given on the
 * command line:
 *
 *   quirewise_heif_example [out.avif] [out.heic]
 */
#include "quirewise/heif/heif.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 32u
#define HEIGHT 24u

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

static double rgb_psnr(const uint8_t *a, const uint8_t *b, size_t count)
{
    double sum = 0.0;
    size_t index;
    for (index = 0; index < count; ++index) {
        double diff = (double)a[index] - (double)b[index];
        sum += diff * diff;
    }
    if (sum == 0.0) return 100.0;
    return 10.0 * log10(255.0 * 255.0 / (sum / (double)count));
}

static int write_file(const char *path, const uint8_t *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    if (!file) return 0;
    if (fwrite(data, 1, size, file) != size) {
        fclose(file);
        return 0;
    }
    fclose(file);
    return 1;
}

static int roundtrip(QwHeifContainerKind kind, const char *label,
                     const uint8_t *rgb, int32_t quality, const char *path)
{
    QwHeifEncodeOptions options;
    uint8_t *container = NULL;
    size_t container_size = 0;
    QwHeifDecodedImage image;
    QwHeifStatus status;
    size_t rgb_size = (size_t)WIDTH * HEIGHT * 3u;
    double psnr;
    int exact;

    qwheif_encode_options_init(&options);
    options.quality = quality;
    status = qwheif_encode(rgb, rgb_size, WIDTH, HEIGHT, kind, &options,
                           &container, &container_size);
    if (status != QWHEIF_OK) {
        fprintf(stderr, "%s: encode failed: %s (%d)\n", label,
                qwheif_status_string(status), (int)status);
        return 0;
    }
    memset(&image, 0, sizeof(image));
    status = qwheif_decode(container, container_size, NULL, &image);
    if (status != QWHEIF_OK || !image.rgb || image.width != WIDTH ||
        image.height != HEIGHT) {
        fprintf(stderr, "%s: decode failed: %s (%d)\n", label,
                qwheif_status_string(status), (int)status);
        qwheif_image_free(&image);
        qwheif_free(container);
        return 0;
    }
    psnr = rgb_psnr(image.rgb, rgb, rgb_size);
    exact = memcmp(image.rgb, rgb, rgb_size) == 0;
    printf("%s: %zu bytes, decoded %ux%u, RGB PSNR %.2f dB, exact=%s\n", label,
           container_size, (unsigned)image.width, (unsigned)image.height, psnr,
           exact ? "yes" : "no");
    qwheif_image_free(&image);
    if (path && !write_file(path, container, container_size)) {
        fprintf(stderr, "%s: cannot write %s\n", label, path);
        qwheif_free(container);
        return 0;
    }
    qwheif_free(container);
    return 1;
}

int main(int argc, char **argv)
{
    uint8_t rgb[WIDTH * HEIGHT * 3u];
    const char *avif_path = argc > 1 ? argv[1] : NULL;
    const char *heic_path = argc > 2 ? argv[2] : NULL;

    make_pattern(rgb);
    printf("quirewise-heif %s (ABI %u)\n", qwheif_version_string(),
           (unsigned)qwheif_abi_version());
    if (!roundtrip(QWHEIF_CONTAINER_AVIF, "AVIF qindex=0 (lossless)", rgb, 0,
                   avif_path)) {
        return 1;
    }
    if (!roundtrip(QWHEIF_CONTAINER_HEIC, "HEIC QP=26", rgb, 26, heic_path)) {
        return 1;
    }
    return 0;
}
