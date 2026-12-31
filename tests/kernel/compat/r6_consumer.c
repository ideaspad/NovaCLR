#include <novaclr/api.h>

#include <stddef.h>

#ifdef __cplusplus
#define CHECK_LAYOUT static_assert
#else
#define CHECK_LAYOUT _Static_assert
#endif

CHECK_LAYOUT(offsetof(NCR_ApiR6, base) == 0, "R3 prefix");
CHECK_LAYOUT(offsetof(NCR_ApiR6, seal_static) == sizeof(NCR_ApiR3), "R6 tail");
CHECK_LAYOUT(sizeof(NCR_ApiR6) == 8 + 10 * sizeof(void *), "table length");

#ifdef __wasm32__
/* Compile and inspect actual target layout, without linking a VM. */
uint32_t layout(uint32_t index) {
    const uint32_t sizes[] = {sizeof(NCR_Api), sizeof(NCR_ApiR1), sizeof(NCR_ApiR3),
                              sizeof(NCR_ApiR6), sizeof(NCR_Bytes), sizeof(NCR_FailureInfo)};
    return index < 6 ? sizes[index] : 0;
}
#elif defined(_WIN64) && defined(_M_X64)
#include <stdio.h>
#include <string.h>

CHECK_LAYOUT(sizeof(NCR_ApiR6) == 88, "Win64 R6 size");

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return 1; } } while (0)

static int reject(const NCR_ApiR6 *api, NCR_Handle context, uint32_t package_id, NCR_Status expected) {
    NCR_FailureInfo info;
    uint32_t needed = 0;
    CHECK(api->seal_static(context, package_id) == expected);
    CHECK(api->base.base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(needed == sizeof(info) && info.status == expected && info.stage == NCR_STAGE_SEAL);
    CHECK(info.context == context && info.steps == 0 && info.effects == 0);
    return 0;
}

int main(int argc, char **argv) {
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *table = &sentinel;
    CHECK(argc == 2);
    NCR_Status status = ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &table);
    if (strcmp(argv[1], "R6") != 0) {
        CHECK(status == NCR_VERSION_MISMATCH && table == &sentinel);
        const uint32_t size = strcmp(argv[1], "R3") == 0 ? sizeof(NCR_ApiR3) :
                              strcmp(argv[1], "R0") == 0 ? sizeof(NCR_Api) : sizeof(NCR_ApiR1);
        CHECK(ncr_query(NCR_API_MAJOR, size + 1, &table) == NCR_VERSION_MISMATCH && table == &sentinel);
        CHECK(ncr_query(NCR_API_MAJOR, size, &table) == NCR_OK && table && table->size == size);
        CHECK(table->major == NCR_API_MAJOR);
        puts("R6 request rejected without reading the missing tail");
        return 0;
    }

    CHECK(status == NCR_OK && table && table->size >= sizeof(NCR_ApiR6) && table->major == NCR_API_MAJOR);
    const NCR_Api *extra = &sentinel;
    CHECK(table->size < UINT32_MAX && ncr_query(NCR_API_MAJOR, table->size + 1, &extra) == NCR_VERSION_MISMATCH);
    CHECK(extra == &sentinel);
    const NCR_ApiR6 *api = (const NCR_ApiR6 *)table;
    const NCR_ApiR1 *r1 = &api->base.base;
    CHECK(api->seal_static && api->base.load_framework && r1->failure_info);
    NCR_Handle context = 0;
    CHECK(table->create(&context) == NCR_OK && context);
    CHECK(!reject(api, context, 0, NCR_BAD_ARGUMENT));
    CHECK(!reject(api, context, UINT32_MAX, NCR_WRONG_STATE));

    /* The driver pins this input to the reference suite's KernelCases.dll.
     * Link only the default SDK, with no generated package object. */
    FILE *file = NULL;
    uint8_t bytes[4608];
    CHECK(fopen_s(&file, "KernelCases.dll", "rb") == 0 && file);
    CHECK(fread(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    NCR_Bytes input = {bytes, sizeof(bytes)};
    NCR_Handle image = 0;
    CHECK(r1->load(context, input, &image) == NCR_OK && image);
    memset(bytes, 0, sizeof(bytes));
    CHECK(!reject(api, context, 0, NCR_BAD_ARGUMENT));
    CHECK(!reject(api, context, UINT32_MAX, NCR_UNSUPPORTED));
    CHECK(r1->seal(context) == NCR_OK);
    CHECK(!reject(api, context, UINT32_MAX, NCR_WRONG_STATE));
    CHECK(table->close(context) == NCR_OK);
    CHECK(!reject(api, context, UINT32_MAX, NCR_STALE_HANDLE));
    puts("R6 negotiated, no-package rejection preserved ordinary seal");
    return 0;
}
#else
#error Unverified target
#endif
