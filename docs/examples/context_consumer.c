/* TASK-002 external smoke test. Only the four context symbols may be required. */
#include "novaclr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "context test failed at line %d: %s\n", __LINE__, #expr); \
        return 1; \
    } \
} while (0)

int main(void) {
    const uint64_t sentinel = UINT64_MAX;
    uint64_t first = 0, other = sentinel, second = 0;
    uint32_t needed = 0, again = 0;
    char empty = 'x', short_buffer = 'x';

    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_diagnostic(&empty, 1, &needed) == 0);
    CHECK(needed == 1 && empty == '\0');
    CHECK(novaclr_create(0, &other) == 1 && other == sentinel);
    CHECK(novaclr_diagnostic(NULL, 0, &needed) == 0 && needed > 1);
    CHECK(novaclr_diagnostic(&short_buffer, 1, &again) == 9);
    CHECK(again == needed && short_buffer == 'x');
    CHECK(novaclr_diagnostic(NULL, 0, &again) == 0 && again == needed);

    char *message = (char *)malloc(needed);
    CHECK(message != NULL);
    CHECK(novaclr_diagnostic(message, needed, &again) == 0);
    CHECK(again == needed && message[needed - 1] == '\0');
    CHECK(strlen(message) == needed - 1);
    free(message);

    CHECK(novaclr_create(NOVACLR_ABI_V1, NULL) == 2);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &first) == 0 && first != 0);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &other) == 8 && other == sentinel);
    CHECK(novaclr_destroy(first) == 0);
    CHECK(novaclr_destroy(first) == 2);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &second) == 0);
    CHECK(second != 0 && second != first);
    CHECK(novaclr_destroy(first) == 2);
    CHECK(novaclr_destroy(second) == 0);
    puts("TASK-002 context smoke OK");
    return 0;
}
