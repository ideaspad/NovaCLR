#include <novaclr/api.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#if defined(__cplusplus)
#define CHECK_LAYOUT static_assert
#else
#define CHECK_LAYOUT _Static_assert
#endif

/* Keep every call and check in Release builds. */
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

CHECK_LAYOUT(NCR_API_MAJOR == 1, "R0 major");
CHECK_LAYOUT(NCR_OK == 0 && NCR_VERSION_MISMATCH == 1 && NCR_BAD_ARGUMENT == 2, "core status");
CHECK_LAYOUT(NCR_STALE_HANDLE == 3 && NCR_WRONG_STATE == 4, "ownership status");
CHECK_LAYOUT(NCR_LIMIT_EXCEEDED == 7 && NCR_BUFFER_TOO_SMALL == 9 && NCR_INTERNAL_ERROR == 10,
               "failure status");

int main(void) {
    const NCR_Api *api = NULL;
    const NCR_Api placeholder = {0, 0, NULL, NULL, NULL};
    const NCR_Api *output = &placeholder;
    uint32_t length = 0;
    uint32_t needed = 0;
    uint8_t saved[256];
    uint8_t bytes[sizeof(saved)];
    uint8_t untouched[sizeof(bytes)];
    NCR_Handle handle = 0;
    NCR_Handle other = UINT64_MAX;

    CHECK(ncr_query(1, 0, &api) == NCR_OK && api != NULL);
    CHECK(api->major == 1 && api->size >= sizeof(*api));
    CHECK(ncr_query(1, sizeof(*api), &api) == NCR_OK);
    CHECK(api->create && api->diagnostic && api->close);
    CHECK(api->diagnostic(NULL, 0, &needed) == NCR_OK && needed == 1);
    memset(bytes, 0x5a, sizeof(bytes));
    memcpy(untouched, bytes, sizeof(bytes));
    CHECK(api->diagnostic(bytes, 1, &needed) == NCR_OK && bytes[0] == 0 && bytes[1] == 0x5a);
    CHECK(ncr_query(1, sizeof(*api), NULL) == NCR_BAD_ARGUMENT);
    CHECK(ncr_query(0, sizeof(*api), &output) == NCR_VERSION_MISMATCH && output == &placeholder);
    CHECK(ncr_query(1, api->size + 1, &output) == NCR_VERSION_MISMATCH && output == &placeholder);
    CHECK(ncr_query(1, UINT32_MAX, &output) == NCR_VERSION_MISMATCH && output == &placeholder);
    CHECK(ncr_query(1, (uint32_t)offsetof(NCR_Api, create), &output) == NCR_OK && output == api);
    CHECK(api->diagnostic(saved, sizeof(saved), &length) == NCR_OK);
    CHECK(length > 1 && length < sizeof(saved) && saved[length - 1] == 0);

    /* Invalid and undersized queries must not overwrite the original error. */
    memcpy(bytes, untouched, sizeof(bytes));
    needed = 37;
    CHECK(api->diagnostic(NULL, 1, &needed) == NCR_BAD_ARGUMENT && needed == 37);
    CHECK(api->diagnostic(bytes, sizeof(bytes), NULL) == NCR_BAD_ARGUMENT);
    CHECK(api->diagnostic((uint8_t*)&needed, sizeof(needed), &needed) == NCR_BAD_ARGUMENT);
    CHECK(api->diagnostic((uint8_t*)&needed + 1, 1, &needed) == NCR_BAD_ARGUMENT && needed == 37);
    CHECK(api->diagnostic(bytes, 0, &needed) == NCR_OK && needed == length);
    CHECK(api->diagnostic(bytes, length - 1, &needed) == NCR_BUFFER_TOO_SMALL);
    CHECK(needed == length && memcmp(bytes, untouched, sizeof(bytes)) == 0);
    CHECK(api->diagnostic(bytes, length, &needed) == NCR_OK && needed == length);
    CHECK(memcmp(saved, bytes, length) == 0 && bytes[length] == 0x5a);
    CHECK(api->diagnostic(bytes, sizeof(bytes), &needed) == NCR_OK && bytes[length] == 0x5a);

    CHECK(api->create(NULL) == NCR_BAD_ARGUMENT);
    CHECK(api->close(0) == NCR_BAD_ARGUMENT && api->close(UINT64_MAX) == NCR_BAD_ARGUMENT);
    CHECK(api->create(&handle) == NCR_OK && handle != 0);
    CHECK(api->diagnostic(NULL, 0, &needed) == NCR_OK && needed == 1);
    CHECK(api->create(&other) == NCR_WRONG_STATE && other == UINT64_MAX);
    CHECK(api->diagnostic(bytes, sizeof(bytes), &needed) == NCR_OK && needed > 1);
    CHECK(needed != length || memcmp(bytes, saved, length) != 0);
    CHECK(ncr_query(2, sizeof(*api), &output) == NCR_VERSION_MISMATCH && output == api);
    CHECK(ncr_query(1, sizeof(*api), &output) == NCR_OK && output == api);
    CHECK(api->close(handle) == NCR_OK);
    CHECK(api->diagnostic(bytes, sizeof(bytes), &needed) == NCR_OK);
    CHECK(needed == length && memcmp(bytes, saved, length) == 0);
    CHECK(api->close(handle) == NCR_STALE_HANDLE);
    for (unsigned int i = 0; i < 1024; ++i) {
        CHECK(api->create(&other) == NCR_OK && other != handle && other != 0);
        CHECK(api->diagnostic(NULL, 0, &needed) == NCR_OK && needed == 1);
        CHECK(api->close(handle) == NCR_STALE_HANDLE);
        CHECK(api->close(other) == NCR_OK);
        handle = other;
    }
    puts("R0 ABI, diagnostic and 1024 renewals OK");
    return 0;
}
