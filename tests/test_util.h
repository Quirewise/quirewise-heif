/* Shared mini test harness for quirewise-heif tests. */
#ifndef QUIREWISE_HEIF_TEST_UTIL_H
#define QUIREWISE_HEIF_TEST_UTIL_H

#include <stddef.h>
#include <stdint.h>

extern int g_checks;
extern int g_failures;
extern const char *g_data_dir;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                        \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
        }                                                                      \
    } while (0)

void test_set_data_dir(const char *dir);
uint8_t *test_read_file(const char *relative, size_t *out_size);
int test_has_file(const char *relative);
uint32_t test_hash32(const void *data, size_t size);
void test_rgb_pattern(uint8_t *rgb, uint32_t width, uint32_t height, int kind);
double test_rgb_psnr(const uint8_t *a, const uint8_t *b, size_t byte_count,
                     int *out_max_diff);
int test_rgb_equal(const uint8_t *a, const uint8_t *b, size_t byte_count);
void test_rotate_rgb(const uint8_t *src, uint32_t w, uint32_t h, int angle,
                     uint8_t *dst);
void test_mirror_rgb(const uint8_t *src, uint32_t w, uint32_t h, int axis,
                     uint8_t *dst);
void test_crop_rgb(const uint8_t *src, uint32_t w, uint32_t h, uint32_t left,
                   uint32_t top, uint32_t cw, uint32_t ch, uint8_t *dst);

#endif /* QUIREWISE_HEIF_TEST_UTIL_H */
