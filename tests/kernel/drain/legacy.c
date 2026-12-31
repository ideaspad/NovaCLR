/* Compile once with an installed R6 header, then link the same object to
 * each installed library. Never access the R7 tail from this consumer. */
#include <novaclr/api.h>

#include <stdio.h>

int main(void) {
    const NCR_Api* table = NULL;
    NCR_Handle context = 0;
    if (ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &table) != NCR_OK ||
        !table || table->size < sizeof(NCR_ApiR6) ||
        table->create(&context) != NCR_OK || !context ||
        ((const NCR_ApiR6*)table)->seal_static(context, 0) != NCR_BAD_ARGUMENT ||
        table->close(context) != NCR_OK) {
        return 1;
    }
    puts("R6 C11 prefix create, invalid package and synchronous close passed");
    return 0;
}
