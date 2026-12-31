#include <novaclr/api.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

_Static_assert(offsetof(NCR_ApiR1, base) == 0, "embedded R0 prefix");
_Static_assert(offsetof(NCR_ApiR1, load) == sizeof(NCR_Api), "append-only extension");
_Static_assert(sizeof(NCR_ApiR1) == 72, "Windows x64 R1 table");

/* Use the same object with both archives. Never access a missing table tail. */
int main(int argc, char **argv) {
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *api = &sentinel;
    const uint32_t required =
        (uint32_t)(offsetof(NCR_ApiR1, failure_info) + sizeof(((NCR_ApiR1 *)0)->failure_info));
    if (argc != 2) {
        return 1;
    }
    if (strcmp(argv[1], "R1") == 0) {
        const NCR_Api *partial = NULL;
        if (ncr_query(NCR_API_MAJOR, sizeof(NCR_Api) + 1, &partial) != NCR_OK) {
            return 2;
        }
        if (ncr_query(NCR_API_MAJOR, required, &api) != NCR_OK || !api ||
            api != partial || api->major != NCR_API_MAJOR || api->size < required) {
            return 2;
        }
        const NCR_ApiR1 *ext = (const NCR_ApiR1 *)api;
        if (!ext->load || !ext->seal || !ext->resolve || !ext->invoke_i32 || !ext->failure_info) {
            return 3;
        }
        puts("R1 consumer negotiated the complete extension");
        return 0;
    }
    if (strcmp(argv[1], "R0") != 0 ||
        ncr_query(NCR_API_MAJOR, required, &api) != NCR_VERSION_MISMATCH || api != &sentinel) {
        return 4;
    }
    if (ncr_query(NCR_API_MAJOR, sizeof(NCR_Api), &api) != NCR_OK || !api ||
        api->size != sizeof(NCR_Api) || api->major != NCR_API_MAJOR) {
        return 5;
    }
    puts("R1 consumer refused the short R0 table without accessing its tail");
    return 0;
}
