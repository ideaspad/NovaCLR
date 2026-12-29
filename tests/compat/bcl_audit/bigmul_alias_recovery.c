/* Build as C11 with the public contract and novaclr.lib. Invoke via
 * bigmul_cases.py --phase aliases --recovery EXE. Each record contains the
 * caller name, MethodDef, IL offset and five independent .NET results. */
#include "boolean_recovery.h"
#include <errno.h>

enum { count = 9, fields = 8 };

static int32_t parse_value(const char *text) {
    char *end = NULL;
    errno = 0;
    long long value = strtoll(text, &end, 10);
    CHECK(errno == 0 && end != text && !*end && value >= INT32_MIN && value <= INT32_MAX);
    return (int32_t)value;
}

int main(int argc, char **argv) {
    const char *names[count] = {
        "IntLow", "IntHigh", "IntSquareHigh", "AliasLow", "AliasHigh", "UIntSquareHigh",
        "Signed", "MaxLo", "SignedOut"
    };
    uint64_t handles[count] = {0};
    int32_t values[count][5];
    client_name = "BigMulClient.dll";
    CHECK(argc == 4 + fields * count && novaclr_abi_version() == NOVACLR_ABI_V1);
    for (int i = 0; i < count; ++i) {
        char **info = argv + 4 + i * fields;
        CHECK(strcmp(names[i], info[0]) == 0);
        for (int j = 0; j < 5; ++j) values[i][j] = parse_value(info[3 + j]);
    }

    for (int order = 0; order < 2; ++order) {
        const char *reasons[] = {
            "unsupported MemberRef call",
            order ? "unsupported MemberRef call" : "unresolved linked MemberRef",
            NULL, "unresolved linked MemberRef"
        };
        context = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t image = load_image(argv[1]), first = 0;
        for (int i = 0; i < count; ++i) {
            uint64_t current = resolve_entry(image, names[i]);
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
            for (int i = 0; i < count; ++i) {
                /* The signed 64-bit out overload retains its native binding. */
                const char *reason = i == count - 1 ? NULL : reasons[step];
                exercise_values(handles[i], argv + 4 + i * fields, reason, values[i]);
                CHECK(resolve_entry(image, names[i]) == handles[i]);
            }
        }
        CHECK(novaclr_destroy(context) == 0);
    }
    CHECK(accepted == 144 && rejected == 288);
    printf("PASS accepted=%u rejected=%u stale=%d\n", accepted, rejected, count);
    return 0;
}
