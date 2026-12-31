#include <novaclr/api.h>

#include <stddef.h>

#ifdef __cplusplus
#define CHECK_LAYOUT static_assert
#else
#define CHECK_LAYOUT _Static_assert
#endif

CHECK_LAYOUT(offsetof(NCR_ApiR8, base) == 0, "R7 prefix");
CHECK_LAYOUT(offsetof(NCR_ApiR8, resolve_values) == sizeof(NCR_ApiR7), "R8 tail");
CHECK_LAYOUT(sizeof(NCR_ApiR8) == 8 + 17 * sizeof(void *), "R8 table length");
CHECK_LAYOUT(sizeof(NCR_Value) == 16 && offsetof(NCR_Value, bits) == 8, "value wire layout");
CHECK_LAYOUT(sizeof(NCR_Callback) == (sizeof(void *) == 8 ? 32 : 24), "callback layout");

#ifdef __wasm32__
uint32_t layout(uint32_t index) {
    const uint32_t sizes[] = {sizeof(NCR_Api), sizeof(NCR_ApiR1), sizeof(NCR_ApiR3),
                              sizeof(NCR_ApiR6), sizeof(NCR_ApiR7), sizeof(NCR_ApiR8),
                              sizeof(NCR_Value), sizeof(NCR_Callback)};
    return index < 8 ? sizes[index] : 0;
}
#elif defined(_WIN64) && defined(_M_X64)
#include <stdio.h>
#include <string.h>

CHECK_LAYOUT(sizeof(NCR_ApiR8) == 144, "Win64 R8 size");

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "r8_consumer.c:%d: %s\n", __LINE__, #test); return 1; } } while (0)

int main(int argc, char **argv) {
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *table = &sentinel;
    CHECK(argc == 2);
    const NCR_Status status = ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &table);
    if (strcmp(argv[1], "R8") != 0 && strcmp(argv[1], "R9") != 0) {
        CHECK(status == NCR_VERSION_MISMATCH && table == &sentinel);
        const uint32_t size = strcmp(argv[1], "R6") == 0 ? sizeof(NCR_ApiR6) :
                              strcmp(argv[1], "R3") == 0 ? sizeof(NCR_ApiR3) :
                              strcmp(argv[1], "R0") == 0 ? sizeof(NCR_Api) : sizeof(NCR_ApiR1);
        CHECK(ncr_query(NCR_API_MAJOR, size, &table) == NCR_OK && table && table->size >= size);
        CHECK(table->major == NCR_API_MAJOR);
        puts("R8 request rejected by older table without reading missing tail");
        return 0;
    }

    CHECK(status == NCR_OK && table && table->size >= sizeof(NCR_ApiR8) && table->major == NCR_API_MAJOR);
    if (strcmp(argv[1], "R8") == 0) {
        CHECK(table->size == sizeof(NCR_ApiR8));
    }
    const NCR_Api *extra = &sentinel;
    CHECK(table->size < UINT32_MAX && ncr_query(NCR_API_MAJOR, table->size + 1, &extra) == NCR_VERSION_MISMATCH);
    CHECK(extra == &sentinel);
    const NCR_ApiR8 *api = (const NCR_ApiR8 *)table;
    const NCR_ApiR1 *r1 = &api->base.base.base.base;
    CHECK(api->resolve_values && api->invoke_values && api->release_ref);
    NCR_Handle context = 0;
    CHECK(table->create(&context) == NCR_OK && context);
    CHECK(api->release_ref(context, 0) == NCR_WRONG_STATE);
    CHECK(r1->seal(context) == NCR_WRONG_STATE);
    CHECK(table->close(context) == NCR_OK);
    CHECK(api->release_ref(context, 1) == NCR_STALE_HANDLE);
    puts("R8 consumer relinked cleanly and preserved prefix semantics");
    return 0;
}
#else
#error Unverified target
#endif
