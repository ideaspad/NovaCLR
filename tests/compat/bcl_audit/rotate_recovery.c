/* C11. Link against novaclr.lib, pass the executable as --recovery to
 * rotate_cases.py. Every record carries five values from the .NET oracle. */
#include "boolean_recovery.h"
#include <errno.h>

enum { fields = 8, fixed_count = 16, extended_count = 20 };

static int32_t parse_value(const char *text) {
    char *end = NULL;
    errno = 0;
    long long value = strtoll(text, &end, 10);
    CHECK(errno == 0 && end != text && !*end && value >= INT32_MIN && value <= INT32_MAX);
    return (int32_t)value;
}

int main(int argc, char **argv) {
    const char *owners[] = {"SByte", "Byte", "Int16", "UInt16", "UInt32", "Int64", "UInt64",
                            "Bits", "NativeBits", "Bits32"};
    uint64_t handles[extended_count] = {0};
    int32_t values[extended_count][5];
    const int total = argc == 4 + fields * extended_count ? extended_count : fixed_count;
    client_name = "RotateClient.dll";
    CHECK(argc == 4 + fields * total && novaclr_abi_version() == NOVACLR_ABI_V1);
    for (int i = 0; i < total; ++i) {
        char **info = argv + 4 + i * fields;
        char expected[48];
        int n = snprintf(expected, sizeof(expected), "%sRotate%sRawLow",
                         owners[i / 2], i % 2 ? "Right" : "Left");
        CHECK(n > 0 && (size_t)n < sizeof(expected) && strcmp(info[0], expected) == 0);
        for (int j = 0; j < 5; ++j) values[i][j] = parse_value(info[3 + j]);
    }

    for (int order = 0; order < 2; ++order) {
        const char *reasons[] = {
            "unbound external method",
            order ? "unbound external method" : "assembly: missing identity",
            NULL, "assembly: ambiguous identity"
        };
        context = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t image = load_image(argv[1]), first = 0;
        for (int i = 0; i < total; ++i) {
            uint64_t current = resolve_entry(image, argv[4 + i * fields]);
            if (order) {
                int32_t result = 123;
                CHECK(novaclr_invoke_i32(context, handles[i], inputs, 1, &result) == 2 && result == 123);
            }
            handles[i] = current;
        }
        for (int step = 0; step < 4; ++step) {
            if (step == 1) first = load_image(argv[2 + order]);
            if (step == 2) (void)load_image(argv[3 - order]);
            if (step == 3) CHECK(load_image(argv[2 + order]) != first);
            for (int i = 0; i < total; ++i) {
                char **info = argv + 4 + i * fields;
                /* The last pair is the unchanged control in each corpus. */
                exercise_values(handles[i], info, i < total - 2 ? reasons[step] : NULL, values[i]);
                CHECK(resolve_entry(image, info[0]) == handles[i]);
            }
        }
        CHECK(novaclr_destroy(context) == 0);
    }
    CHECK(accepted == (total == fixed_count ? 264u : 312u));
    CHECK(rejected == (total == fixed_count ? 504u : 648u));
    printf("PASS accepted=%u rejected=%u stale=%d\n", accepted, rejected, total);
    return 0;
}
