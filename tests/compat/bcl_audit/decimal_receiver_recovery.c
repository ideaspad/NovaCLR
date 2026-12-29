/* Use DecimalReceiver and ReceiverBridge from decimal_receiver.py. Resolve
 * before loading any dependency. Each step exercises the original handles. */
#include "boolean_recovery.h"

enum { methods_per_route = 60, method_count = 2 * methods_per_route };
static uint64_t handles[method_count], image;
static unsigned stale;
static char **records;

static void start(const char *path) {
    context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    image = load_image(path);
    for (int k = 0; k < method_count; ++k) {
        if (handles[k]) {
            int32_t result = 12345678;
            CHECK(novaclr_invoke_i32(context, handles[k], inputs, 1, &result) == 2);
            CHECK(result == 12345678);
            ++stale;
        }
        handles[k] = resolve_entry(image, records[4*k]);
    }
}

static void test_route(int foreign, const char *reason) {
    const char *prefix = foreign ? "Foreign" : "Direct";
    printf("route=%s expected=%d\n", prefix, reason ? 5 : 0);
    for (int i = 0; i < methods_per_route; ++i) {
        int k = i + (foreign ? methods_per_route : 0);
        char **record = records + 4*k;
        CHECK(!strncmp(record[0], prefix, strlen(prefix)));
        const char *operation = record[0] + strlen(prefix);
        if (!strncmp(operation, "Equals", 6)) {
            exercise(handles[k], record, reason);
        } else {
            int32_t values[5];
            CHECK(!strncmp(operation, "CompareTo", 9));
            CHECK(strlen(record[3]) == 5 && strspn(record[3], "-01") == 5);
            for (int j = 0; j < 5; ++j) {
                char ch = record[3][j];
                values[j] = ch == '-' ? -1 : ch - '0';
            }
            exercise_values(handles[k], record, reason, values);
        }
        CHECK(resolve_entry(image, record[0]) == handles[k]);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 5 + 4 * method_count && novaclr_abi_version() == NOVACLR_ABI_V1);
    client_name = "DecimalReceiver.dll";
    records = argv + 5;
    const char *missing = "assembly: missing identity";
    const char *unbound = "unbound external method";
    const char *ambiguous = "assembly: ambiguous identity";
    for (int order = 0; order < 2; ++order) {
        start(argv[1]);
        test_route(0, unbound);
        test_route(1, unbound);
        (void)load_image(argv[2 + order]);
        test_route(0, order ? unbound : missing);
        (void)load_image(argv[3 - order]);
        test_route(0, NULL);
        test_route(1, unbound);
        (void)load_image(argv[4]);
        test_route(1, NULL);
        test_route(0, NULL);
        (void)load_image(argv[2 + order]);
        test_route(0, ambiguous);
        test_route(1, ambiguous);
        CHECK(novaclr_destroy(context) == 0);
    }
    start(argv[1]);
    (void)load_image(argv[4]);
    test_route(1, missing);
    (void)load_image(argv[3]);
    (void)load_image(argv[2]);
    test_route(1, NULL);
    test_route(0, NULL);
    (void)load_image(argv[4]);
    test_route(1, ambiguous);
    test_route(0, NULL);
    CHECK(novaclr_destroy(context) == 0);
    printf("PASS receiver accepted_calls=%u rejected_calls=%u stale_handles=%u\n", accepted, rejected, stale);
    return 0;
}
