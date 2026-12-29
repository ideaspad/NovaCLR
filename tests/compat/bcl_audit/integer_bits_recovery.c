/* C11. Invoke through integer_bits_cases.py --recovery EXE.
 * The 25 caller descriptors contain the caller, MethodDef, IL offset
 * and five independently computed answers. */
#include "boolean_recovery.h"
#include <errno.h>

enum { fields = 8, first_wide = 5, int32_control = 21, count = 25 };

static int32_t read_value(const char *text) {
    char *end = NULL;
    errno = 0;
    long long value = strtoll(text, &end, 10);
    CHECK(errno == 0 && end != text && !*end && value >= INT32_MIN && value <= INT32_MAX);
    return (int32_t)value;
}

int main(int argc, char **argv) {
    static const char *names[count] = {
        "SByteRawLow",
        "ByteRawLow",
        "Int16RawLow",
        "UInt16RawLow",
        "UInt32RawLow",
        "Int64RawLow",
        "UInt64RawLow",
        "IntPtrRawLow",
        "UIntPtrRawLow",
        "Bits64RawLow",
        "BitsNativeRawLow",
        "IntPtrLeftRawLow",
        "IntPtrRightRawLow",
        "UIntPtrLeftRawLow",
        "UIntPtrRightRawLow",
        "NegativeRawLow",
        "PositiveRawLow",
        "EvenRawLow",
        "OddRawLow",
        "UnsignedEvenRawLow",
        "UnsignedOddRawLow",
        "Int32RawLow",
        "Bits32RawLow",
        "SignedPowerRawLow",
        "UnsignedPowerRawLow"
    };
    uint64_t handles[count] = {0};
    int32_t expected[count][5];
    client_name = "IntegerBits.dll";
    CHECK(argc == 4 + fields * count && novaclr_abi_version() == NOVACLR_ABI_V1);
    for (int i = 0; i < count; ++i) {
        char **info = argv + 4 + i * fields;
        CHECK(strcmp(names[i], info[0]) == 0);
        for (int j = 0; j < 5; ++j) expected[i][j] = read_value(info[3 + j]);
    }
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
                const char *reason = i < first_wide ? narrow[step] : i < int32_control ? typed[step] : NULL;
                /* All-Int32 IR resolves a supplied facade before selecting
                 * an intrinsic. Missing or ambiguous forwarders stop it. */
                if (i == int32_control && (step == 3 || (step == 1 && !order))) {
                    reason = "unresolved linked MemberRef";
                }
                exercise_values(handles[i], info, reason, expected[i]);
                CHECK(resolve_entry(image, info[0]) == handles[i]);
            }
        }
        CHECK(novaclr_destroy(context) == 0);
    }
    CHECK(accepted == 426 && rejected == 774);
    printf("PASS accepted=%u rejected=%u stale=%d\n", accepted, rejected, count);
    return 0;
}
