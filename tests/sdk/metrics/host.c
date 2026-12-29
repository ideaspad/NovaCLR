/* BM-601. Force all seven public symbols into the VM variant at link time. */
#ifdef WITH_VM
#include "novaclr.h"
#endif

int main(void) {
#ifdef WITH_VM
    uint64_t context = 0;
    if (novaclr_abi_version() != NOVACLR_ABI_V1 ||
        novaclr_create(NOVACLR_ABI_V1, &context) != 0 || context == 0) {
        return 1;
    }
    return novaclr_destroy(context) != 0;
#else
    return 0;
#endif
}
