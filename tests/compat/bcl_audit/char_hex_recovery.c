#include "boolean_recovery.h"

enum { group = 24, total = group*2 };
int main(int argc, char **argv) {
    CHECK(argc == 5 + 4 * total && novaclr_abi_version() == NOVACLR_ABI_V1);
    client_name = "CharClient.dll";
    char **records = argv + 5;
    uint64_t methods[total] = {0};
    const char *unbound = "unsupported MemberRef call";
    const char *missing = "unresolved linked MemberRef";
    unsigned stale = 0;
    for (int order = 0; order < 2; ++order) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t image = load_image(argv[1]);
        for (int i = 0; i < total; ++i) {
            if (methods[i]) {
                int32_t sentinel = 1234567;
                CHECK(novaclr_invoke_i32(context, methods[i], inputs, 1, &sentinel) == 2 && sentinel == 1234567);
                ++stale;
            }
            methods[i] = resolve_entry(image, records[4*i]);
        }
        for (int stage = 0; stage < 4; ++stage) {
            if (stage == 1) (void)load_image(argv[2+order]);
            if (stage == 2) (void)load_image(argv[3-order]);
            if (stage == 3) (void)load_image(argv[4]);
            for (int i = 0; i < total; ++i) {
                const char *expected = i < group ? (stage >= 2 ? NULL : stage == 1 && !order ? missing : unbound)
                                                  : stage == 3 ? NULL : unbound;
                exercise(methods[i], records + 4*i, expected);
                CHECK(resolve_entry(image, records[4*i]) == methods[i]);
            }
        }
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    printf("PASS accepted=%u rejected=%u stale=%u\n", accepted, rejected, stale);
    return 0;
}
