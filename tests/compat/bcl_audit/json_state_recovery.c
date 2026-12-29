/* Exercise failed binds and retries on the same method handles. The client
 * and the expected values are generated separately by json_state.py. */
#include "boolean_recovery.h"

int main(int argc, char **argv) {
    CHECK(argc == 19 && novaclr_abi_version() == NOVACLR_ABI_V1);
    client_name = "JsonStateProbe.dll";
    char **initial = argv + 7, **trailing = initial + 4, **multiple = trailing + 4;
    int32_t flags[5];
    CHECK(strlen(multiple[3]) == 5 && strspn(multiple[3], "02") == 5);
    for (int i = 0; i < 5; ++i) flags[i] = multiple[3][i] - '0';
    for (int order = 0; order < 2; ++order) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t caller = load_image(argv[1]);
        for (int i = 4; i <= 6; ++i) (void)load_image(argv[i]);
        (void)load_image(argv[2 + order]);
        uint64_t get = resolve_entry(caller, initial[0]);
        uint64_t set = resolve_entry(caller, trailing[0]);
        uint64_t second = resolve_entry(caller, multiple[0]);
        for (int pass = 0; pass < 4; ++pass) {
            if (pass == 2) (void)load_image(argv[3 - order]);
            const char *reason = pass < 2 ? "assembly: missing identity" : NULL;
            exercise_values(get, initial, reason, inputs);
            exercise(set, trailing, reason);
            exercise_values(second, multiple, reason, flags);
        }
        CHECK(novaclr_destroy(context) == 0);
    }
    CHECK(accepted == 72 && rejected == 72);
    printf("PASS JSON recovery accepted=%u rejected=%u\n", accepted, rejected);
    return 0;
}
