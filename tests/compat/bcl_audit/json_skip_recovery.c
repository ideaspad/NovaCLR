/* Invoke the original handles before and after registering JSON or its
 * dependencies. json_iteration.py and json_boolean.py supply actual sites and answers.
 * Build as a C11 client with docs/contracts and the current novaclr.lib. */
#include "boolean_recovery.h"

int main(int argc, char **argv) {
    const int boolean_case = argc == 17 && strcmp(argv[16], "--boolean") == 0;
    const int single = argc == 16 || boolean_case;
    CHECK((single || argc == 21) && novaclr_abi_version() == NOVACLR_ABI_V1);
    client_name = "JsonIterationProbe.dll";
    if (single) client_type = boolean_case ? "JsonBooleanCases" : "JsonSegmentCases";
    char **first = argv + 7, **second = single ? NULL : argv + 11;
    char **answers = argv + (single ? 11 : 15);
    int32_t expected[5];
    for (int i = 0; i < 5; ++i) {
        char *end;
        long value = strtol(answers[i], &end, 10);
        CHECK(*answers[i] && !*end && (boolean_case || value >= 0) && value > INT32_MIN && value < INT32_MAX);
        expected[i] = (int32_t)value;
    }
    for (int order = 0; order < 2; ++order) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t app = load_image(argv[1]);
        uint64_t primary = resolve_entry(app, first[0]);
        uint64_t secondary = second ? resolve_entry(app, second[0]) : 0;
        /* The final image is System.Text.Json in one run and System.Memory
         * in the other. The latter fails earlier, at the reader constructor. */
        int last = order ? 4 : 6;
        for (int pass = 0; pass < 6; ++pass) {
            if (pass == 2) {
                for (int i = 2; i <= 6; ++i) {
                    if (i != last) (void)load_image(argv[i]);
                }
            }
            if (pass == 4) (void)load_image(argv[last]);
            int ctor = order && pass >= 2 && pass < 4;
            const char *reason = pass >= 4 ? NULL :
                ctor ? "assembly: missing identity" : "unbound external method";
            char *site[] = {first[0], first[1], first[2 + ctor]};
            exercise_values(primary, site, reason, expected);
            if (second) {
                char *other[] = {second[0], second[1], second[2 + ctor], argv[20]};
                exercise(secondary, other, reason);
            }
        }
        CHECK(novaclr_destroy(context) == 0);
    }
    CHECK(accepted == (single ? 24u : 48u) && rejected == 2 * accepted);
    printf("PASS JSON %s recovery accepted=%u rejected=%u\n",
           boolean_case ? "boolean" : "skip", accepted, rejected);
    return 0;
}
