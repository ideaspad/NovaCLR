/* C11, linked against novaclr.lib. Run via magnitude_cases.py --recovery EXE.
 * Each input record contains the caller, MethodDef, IL offset and five
 * independent .NET answers. */
#include "boolean_recovery.h"
#include <errno.h>

enum { fields = 8, count = 10 };

static int32_t read_value(const char *text) {
    char *end = NULL;
    errno = 0;
    long long value = strtoll(text, &end, 10);
    CHECK(errno == 0 && end != text && !*end && value >= INT32_MIN && value <= INT32_MAX);
    return (int32_t)value;
}

int main(int argc, char **argv) {
    const char *owners[] = {"SByte", "Int16", "Int32", "Int64", "IntPtr"};
    uint64_t handles[count] = {0};
    int32_t expected[count][5];
    client_name = "MagnitudeClient.dll";
    CHECK(argc == 4 + fields * count && novaclr_abi_version() == NOVACLR_ABI_V1);
    for (int i = 0; i < count; ++i) {
        char **info = argv + 4 + i * fields;
        char name[48];
        int n = snprintf(name, sizeof(name), "%s%sMagnitudeTieLow", owners[i / 2], i % 2 ? "Min" : "Max");
        CHECK(n > 0 && (size_t)n < sizeof(name) && strcmp(name, info[0]) == 0);
        for (int j = 0; j < 5; ++j) expected[i][j] = read_value(info[3 + j]);
    }

    for (int order = 0; order < 2; ++order) {
        /* The narrower callers reach IR linking before typed plan creation.
         * The Int64 conversion requires a typed plan from the start. */
        const char *scalar[] = {"unsupported MemberRef call",
            order ? "unsupported MemberRef call" : "unresolved linked MemberRef",
            NULL, "unresolved linked MemberRef"};
        const char *wide[] = {"unbound external method",
            order ? "unbound external method" : "assembly: missing identity",
            NULL, "assembly: ambiguous identity"};
        context = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t image = load_image(argv[1]), first = 0;
        for (int i = 0; i < count; ++i) {
            uint64_t method = resolve_entry(image, argv[4 + i * fields]);
            if (order) {
                int32_t value = 123;
                CHECK(novaclr_invoke_i32(context, handles[i], inputs, 1, &value) == 2 && value == 123);
            }
            handles[i] = method;
        }
        for (int step = 0; step < 4; ++step) {
            if (step == 1) first = load_image(argv[2 + order]);
            if (step == 2) (void)load_image(argv[3 - order]);
            if (step == 3) CHECK(load_image(argv[2 + order]) != first);
            for (int i = 0; i < count; ++i) {
                char **info = argv + 4 + i * fields;
                const char *reason = i < 6 ? scalar[step] : i < 8 ? wide[step] : NULL;
                exercise_values(handles[i], info, reason, expected[i]);
                CHECK(resolve_entry(image, info[0]) == handles[i]);
            }
        }
        CHECK(novaclr_destroy(context) == 0);
    }
    CHECK(accepted == 192 && rejected == 288);
    printf("PASS accepted=%u rejected=%u stale=%d\n", accepted, rejected, count);
    return 0;
}
