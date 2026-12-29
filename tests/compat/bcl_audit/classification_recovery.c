/* classification_cases.py supplies a caller and four dependencies, then 80
 * Direct and 80 Foreign records in the format used by boolean_recovery.h. */
#include "boolean_recovery.h"

enum { group_size = 80, total = 2 * group_size };
static uint64_t image, methods[total];
static char **records;
static unsigned stale;

static void start(const char *caller) {
    context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    image = load_image(caller);
    for (int i = 0; i < total; ++i) {
        const char *name = records[4*i];
        CHECK(i < group_size ? !strncmp(name, "Direct_", 7) : !strncmp(name, "Foreign_", 8));
        if (methods[i]) {
            int32_t result = 12345678;
            CHECK(novaclr_invoke_i32(context, methods[i], inputs, 1, &result) == 2 && result == 12345678);
            ++stale;
        }
        methods[i] = resolve_entry(image, name);
    }
}

static void check_group(const char *stage, int foreign, const char *reason) {
    printf("stage=%s route=%s expected=%d\n", stage, foreign ? "foreign" : "direct", reason ? 5 : 0);
    for (int k = 0; k < group_size; ++k) {
        int i = k + (foreign ? group_size : 0);
        exercise(methods[i], records + 4*i, reason);
        CHECK(resolve_entry(image, records[4*i]) == methods[i]);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 6 + 4 * total && novaclr_abi_version() == NOVACLR_ABI_V1);
    client_name = "PredicateClient.dll";
    records = argv + 6;
    const char *unbound = "unbound external method";
    const char *missing = "assembly: missing identity";
    const char *ambiguous = "assembly: ambiguous identity";
    for (int order = 0; order < 2; ++order) {
        start(argv[1]);
        check_group("absent", 0, unbound);
        check_group("absent", 1, unbound);
        (void)load_image(argv[2 + order]);
        check_group(order ? "core-only" : "facade-only", 0, order ? unbound : missing);
        (void)load_image(argv[3 - order]);
        check_group("both", 0, NULL);
        check_group("no-bridge", 1, unbound);
        (void)load_image(argv[4]);
        check_group("loaded", 1, NULL);
        check_group("loaded", 0, NULL);
        (void)load_image(argv[2 + order]);
        check_group("duplicate", 0, ambiguous);
        check_group("duplicate", 1, ambiguous);
        CHECK(novaclr_destroy(context) == 0);
    }
    start(argv[1]);
    (void)load_image(argv[2]);
    (void)load_image(argv[3]);
    (void)load_image(argv[5]);
    check_group("mismatch", 1, "missing managed method signature");
    check_group("mismatch", 0, NULL);
    (void)load_image(argv[4]);
    check_group("duplicate-bridge", 1, ambiguous);
    check_group("duplicate-bridge", 0, NULL);
    CHECK(novaclr_destroy(context) == 0);

    start(argv[1]);
    (void)load_image(argv[4]);
    check_group("bridge-only", 1, missing);
    (void)load_image(argv[3]);
    (void)load_image(argv[2]);
    check_group("fresh", 1, NULL);
    check_group("fresh", 0, NULL);
    CHECK(novaclr_destroy(context) == 0);
    printf("PASS predicates accepted_calls=%u rejected_calls=%u stale_handles=%u\n", accepted, rejected, stale);
    return 0;
}
