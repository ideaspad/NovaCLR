/* decimal_compare.py supplies both operator names, their actual MethodDef
 * and call site, and the oracle's five Boolean results as a string. */
#include "boolean_recovery.h"

int main(int argc, char **argv) {
    CHECK(argc == 12 && novaclr_abi_version() == NOVACLR_ABI_V1);
    client_name = "DecimalCompare.dll";
    uint64_t retired = 0;
    for (int order = 0; order < 2; ++order) {
        context = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t image = load_image(argv[1]), methods[2] = {0};
        if (retired) {
            int32_t value = 123;
            CHECK(novaclr_invoke_i32(context, retired, inputs, 1, &value) == 2 && value == 123);
        }
        for (int k = 0; k < 2; ++k) {
            methods[k] = resolve_entry(image, argv[4+4*k]);
        }
        for (int step = 0; step < 4; ++step) {
            if (step) (void)load_image(argv[step == 2 ? 3 - order : 2 + order]);
            const char *reasons[] = {"unbound external method",
                                     order ? "unbound external method" : "assembly: missing identity",
                                     NULL, "assembly: ambiguous identity"};
            for (int k = 0; k < 2; ++k) {
                exercise(methods[k], argv + 4 + 4*k, reasons[step]);
                CHECK(resolve_entry(image, argv[4+4*k]) == methods[k]);
            }
        }
        retired = methods[0];
        CHECK(novaclr_destroy(context) == 0);
    }
    printf("PASS recovery accepted_calls=%u rejected_calls=%u stale_handle=1\n", accepted, rejected);
    return 0;
}
