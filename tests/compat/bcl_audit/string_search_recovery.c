/* Resolve once per context. Registration must refresh both the single and
 * overlapping batch invocation paths without changing the method handle. */
#include "boolean_recovery.h"

#include <errno.h>

static int32_t number(const char *text) {
    char *end = NULL;
    errno = 0;
    const long value = strtol(text, &end, 10);
    CHECK(errno == 0 && end != text && *end == 0 && value >= INT32_MIN && value <= INT32_MAX);
    return (int32_t)value;
}

int main(int argc, char **argv) {
    CHECK((argc == 9 || argc == 13 || argc == 14) && novaclr_abi_version() == NOVACLR_ABI_V1);
    /* A non-String caller can supply its binder's diagnostic after the five values. */
    const char *unbound = argc == 14 ? argv[13] : "unbound string signature";
    client_name = argv[4];
    char **info = argv + 5;
    int32_t expected[5] = {0};
    if (argc >= 13)
        for (int i = 0; i < 5; ++i) expected[i] = number(info[3 + i]);

    uint64_t previous = 0;
    for (int reverse = 0; reverse < 2; ++reverse) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        const uint64_t image = load_image(argv[1]);
        const uint64_t method = resolve_entry(image, info[0]);
        if (previous) {
            int32_t sentinel = 123;
            CHECK(novaclr_invoke_i32(context, previous, inputs, 1, &sentinel) == 2 && sentinel == 123);
        }
        uint64_t first = 0;
        const char *reasons[] = {unbound,
            reverse ? unbound : "assembly: missing identity",
            NULL, "assembly: ambiguous identity"};
        for (int stage = 0; stage < 4; ++stage) {
            if (stage == 1) first = load_image(argv[2 + reverse]);
            if (stage == 2) (void)load_image(argv[3 - reverse]);
            if (stage == 3) CHECK(load_image(argv[2 + reverse]) != first);
            if (argc == 9) exercise(method, info, reasons[stage]);
            else exercise_values(method, info, reasons[stage], expected);
            CHECK(resolve_entry(image, info[0]) == method);
        }
        previous = method;
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    CHECK(accepted == 12 && rejected == 36);
    printf("PASS accepted=%u rejected=%u stale=1\n", accepted, rejected);
    return 0;
}
