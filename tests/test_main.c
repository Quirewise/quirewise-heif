/* Entry point and group dispatcher for the quirewise-heif test suite.
 *
 * Usage: quirewise_heif_tests <group> [data-dir]
 * Groups: api, container, known, roundtrip, orientation, negative
 */
#include "test_util.h"

#include <stdio.h>
#include <string.h>

void test_group_api(void);
void test_group_container(void);
void test_group_known(void);
void test_group_roundtrip(void);
void test_group_orientation(void);
void test_group_negative(void);

typedef struct TestGroup {
    const char *name;
    void (*run)(void);
} TestGroup;

int main(int argc, char **argv)
{
    static const TestGroup groups[] = {
        { "api", test_group_api },
        { "container", test_group_container },
        { "known", test_group_known },
        { "roundtrip", test_group_roundtrip },
        { "orientation", test_group_orientation },
        { "negative", test_group_negative },
    };
    size_t index;
    const TestGroup *selected = NULL;

    if (argc < 2) {
        fprintf(stderr, "usage: %s <group> [data-dir]\n", argv[0]);
        return 2;
    }
    for (index = 0; index < sizeof(groups) / sizeof(groups[0]); ++index) {
        if (strcmp(groups[index].name, argv[1]) == 0) {
            selected = &groups[index];
            break;
        }
    }
    if (!selected) {
        fprintf(stderr, "unknown test group: %s\n", argv[1]);
        return 2;
    }
    if (argc >= 3) {
        test_set_data_dir(argv[2]);
    } else {
        test_set_data_dir("tests/data");
    }
    selected->run();
    printf("%s: %d checks, %d failures\n", selected->name, g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
