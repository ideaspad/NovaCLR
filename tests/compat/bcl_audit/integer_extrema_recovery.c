/* C11. Invoke through integer_extrema_cases.py --recovery EXE.
 * The 49 caller descriptors contain the caller, MethodDef, IL offset
 * and five independently computed answers. */
#include "boolean_recovery.h"
#include <errno.h>

enum { fields = 8, count = 49 };

static int32_t read_value(const char *text) {
    char *end = NULL;
    errno = 0;
    long long value = strtoll(text, &end, 10);
    CHECK(errno == 0 && end != text && !*end && value >= INT32_MIN && value <= INT32_MAX);
    return (int32_t)value;
}

int main(int argc, char **argv) {
    static const char *owners[] = {
        "SByte", "Byte", "Int16", "UInt16", "UInt32", "Int64", "UInt64", "IntPtr", "UIntPtr"
    };
    static const char *ops[] = {"Max", "Min", "Sign"};
    uint64_t handles[count] = {0};
    int32_t expected[count][5];
    int wide[count];
    int index = 0;
    client_name = "IntegerExtrema.dll";
    CHECK(argc == 4 + fields * count && novaclr_abi_version() == NOVACLR_ABI_V1);
    for (int owner = 0; owner < 9; ++owner) {
        for (int math = 0; math < 2; ++math) {
            for (int op = 0; op < 3; ++op) {
                if (math && op == 2 && (owners[owner][0] == 'U' || owner == 1)) continue;
                CHECK(index < count);
                char **info = argv + 4 + index * fields;
                char name[48];
                int n = snprintf(name, sizeof(name), "%s%s%sBasicLow", math ? "Math" : "", owners[owner], ops[op]);
                CHECK(n > 0 && (size_t)n < sizeof(name) && strcmp(name, info[0]) == 0);
                for (int j = 0; j < 5; ++j) expected[index][j] = read_value(info[3 + j]);
                wide[index++] = owner >= 5;
            }
        }
    }
    CHECK(index == count);
    for (int order = 0; order < 2; ++order) {
        /* The narrow callers reach IR linking first. The wide callers
         * evaluate 64-bit operands and therefore enter typed planning. */
        const char *narrow[] = {"unsupported MemberRef call",
            order ? "unsupported MemberRef call" : "unresolved linked MemberRef",
            NULL, "unresolved linked MemberRef"};
        const char *typed[] = {"unbound external method",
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
                exercise_values(handles[i], info, wide[i] ? typed[step] : narrow[step], expected[i]);
                CHECK(resolve_entry(image, info[0]) == handles[i]);
            }
        }
        CHECK(novaclr_destroy(context) == 0);
    }
    CHECK(accepted == 588 && rejected == 1764);
    printf("PASS accepted=%u rejected=%u stale=%d\n", accepted, rejected, count);
    return 0;
}
