#include "novaclr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "diagnostic test failed at line %d: %s\n", __LINE__, #expr); \
        goto cleanup; \
    } \
} while (0)

int main(void) {
    int result = EXIT_FAILURE;
    uint32_t needed = 0, again = 0;
    uint64_t handle = UINT64_MAX;
    char empty = 'x';
    char *original = NULL, *buffer = NULL;

    /* H01: the initial thread has no failure, even after a short query. */
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_diagnostic(NULL, 0, &needed) == 0 && needed == 1);
    CHECK(novaclr_diagnostic(&empty, 0, &again) == 9 && again == 1 && empty == 'x');
    CHECK(novaclr_diagnostic(&empty, 1, &again) == 0 && again == 1 && empty == '\0');

    /* H02: capture the original bytes before making any invalid queries. */
    CHECK(novaclr_create(0, &handle) == 1 && handle == UINT64_MAX);
    CHECK(novaclr_diagnostic(NULL, 0, &needed) == 0 && needed > 1);
    original = malloc(needed);
    buffer = malloc(needed);
    CHECK(original != NULL && buffer != NULL);
    memset(original, 'x', needed);
    CHECK(novaclr_diagnostic(original, needed, &again) == 0 && again == needed);
    CHECK(original[needed - 1] == '\0' && strlen(original) == needed - 1);

    memset(buffer, 'x', needed);
    again = 0;
    CHECK(novaclr_diagnostic(buffer, needed - 1, &again) == 9 && again == needed);
    for (uint32_t i = 0; i < needed; ++i) {
        CHECK(buffer[i] == 'x');
    }
    again = 0;
    CHECK(novaclr_diagnostic(NULL, needed, &again) == 2 && again == 0);
    CHECK(novaclr_diagnostic(buffer, needed, NULL) == 2);
    for (uint32_t i = 0; i < needed; ++i) {
        CHECK(buffer[i] == 'x');
    }
    CHECK(novaclr_diagnostic(buffer, needed, &again) == 0 && again == needed);
    CHECK(memcmp(original, buffer, needed) == 0);

    /* Successful calls preserve the last failure. A new failure replaces it. */
    CHECK(novaclr_create(NOVACLR_ABI_V1, &handle) == 0);
    CHECK(novaclr_destroy(handle) == 0);
    memset(buffer, 'x', needed);
    CHECK(novaclr_diagnostic(buffer, needed, &again) == 0 && again == needed);
    CHECK(memcmp(original, buffer, needed) == 0);
    CHECK(novaclr_create(0, NULL) == 2);
    CHECK(novaclr_diagnostic(NULL, 0, &again) == 0 && again > 1);
    if (again == needed) {
        CHECK(novaclr_diagnostic(buffer, needed, &again) == 0 && again == needed);
        CHECK(memcmp(original, buffer, needed) != 0);
    }

    puts("TASK-002 H01 H02 diagnostic OK");
    result = EXIT_SUCCESS;
cleanup:
    free(buffer);
    free(original);
    return result;
}
