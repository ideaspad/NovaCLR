#if defined(__cplusplus) || defined(_ITERATOR_DEBUG_LEVEL)
#error The C11 consumer must not inherit the C++ STL definition
#endif
#include <novaclr/api.h>

int check_c(const NCR_Api* expected) {
    const NCR_Api* actual = 0;
    return ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &actual) == NCR_OK && actual == expected;
}
