#include <novaclr/api.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#else
#include <pthread.h>
#endif

#if defined(__cplusplus)
#define CHECK_LAYOUT static_assert
#else
#define CHECK_LAYOUT _Static_assert
#endif

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

CHECK_LAYOUT(sizeof(NCR_Handle) == 8 && sizeof(NCR_Status) == 4, "value widths");
CHECK_LAYOUT(offsetof(NCR_Api, size) == 0 && offsetof(NCR_Api, major) == 4, "table header");
#if UINTPTR_MAX == UINT64_MAX
CHECK_LAYOUT(offsetof(NCR_Api, create) == 8, "create offset");
CHECK_LAYOUT(offsetof(NCR_Api, diagnostic) == 16, "diagnostic offset");
CHECK_LAYOUT(offsetof(NCR_Api, close) == 24, "close offset");
CHECK_LAYOUT(sizeof(NCR_Api) == 32, "R0 table size");
#endif

struct Attempt {
    const NCR_Api *api;
    NCR_Handle context;
    int checked;
};

#ifdef _WIN32
static unsigned __stdcall wrong_thread(void *argument) {
#else
static void *wrong_thread(void *argument) {
#endif
    struct Attempt *attempt = (struct Attempt *)argument;
    uint32_t needed = 0;
    attempt->checked =
        attempt->api->diagnostic(NULL, 0, &needed) == NCR_OK && needed == 1 &&
        attempt->api->close(attempt->context) == NCR_WRONG_STATE &&
        attempt->api->diagnostic(NULL, 0, &needed) == NCR_OK && needed > 1;
    return 0;
}

static int check_worker(const NCR_Api *api, NCR_Handle context) {
    struct Attempt attempt = {api, context, 0};
#ifdef _WIN32
    HANDLE thread = (HANDLE)_beginthreadex(NULL, 0, wrong_thread, &attempt, 0, NULL);
    if (!thread) {
        return 0;
    }
    DWORD result = WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    return result == WAIT_OBJECT_0 && attempt.checked;
#else
    pthread_t thread;
    return pthread_create(&thread, NULL, wrong_thread, &attempt) == 0 &&
           pthread_join(thread, NULL) == 0 && attempt.checked;
#endif
}

int main(void) {
    const uint32_t prefix = (uint32_t)(offsetof(NCR_Api, close) + sizeof(((NCR_Api *)0)->close));
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *api = &sentinel;
    NCR_Handle first = 0;
    NCR_Handle second = 0;
    uint8_t text[256];
    uint32_t needed = 0;

    REQUIRE(ncr_query(NCR_API_MAJOR + 1, prefix, &api) == NCR_VERSION_MISMATCH);
    REQUIRE(api == &sentinel);
    REQUIRE(ncr_query(NCR_API_MAJOR, UINT32_MAX, &api) == NCR_VERSION_MISMATCH);
    REQUIRE(api == &sentinel);
    REQUIRE(ncr_query(NCR_API_MAJOR, prefix, &api) == NCR_OK);
    REQUIRE(api != NULL && api->major == NCR_API_MAJOR && api->size >= prefix);
    REQUIRE(api->create(&first) == NCR_OK && first != 0);
    REQUIRE(check_worker(api, first));
    REQUIRE(api->diagnostic(NULL, 0, &needed) == NCR_OK && needed == 1);
    REQUIRE(api->create(&second) == NCR_WRONG_STATE && second == 0);
    REQUIRE(api->close(first) == NCR_OK);
    REQUIRE(api->diagnostic(NULL, 0, &needed) == NCR_OK);
    REQUIRE(needed > 1 && needed < sizeof(text));
    memset(text, 0x5a, sizeof(text));
    REQUIRE(api->diagnostic(text, needed - 1, &needed) == NCR_BUFFER_TOO_SMALL);
    REQUIRE(text[0] == 0x5a && text[needed - 2] == 0x5a);
    REQUIRE(api->diagnostic(text, needed, &needed) == NCR_OK);
    REQUIRE(text[needed - 1] == 0 && text[needed] == 0x5a);
    REQUIRE(api->create(&second) == NCR_OK && second != 0 && second != first);
    REQUIRE(api->close(first) == NCR_STALE_HANDLE);
    REQUIRE(api->close(second) == NCR_OK);
    REQUIRE(api->close(second) == NCR_STALE_HANDLE);
    puts("NovaCLR R0 external C11 lifecycle OK");
    return 0;
}
