// Check the command-line definition before the STL supplies its defaults.
#ifdef EXPECT_EXPORTED_FLAGS
#if defined(_DEBUG) != defined(_ITERATOR_DEBUG_LEVEL)
#error Only Debug C++ must receive _ITERATOR_DEBUG_LEVEL from NovaCLR::novaclr
#endif
#endif
#include <vector>
#include <novaclr/api.h>

#if !defined(_M_X64) || !defined(_DLL)
#error This test expects the Windows x64 dynamic CRT
#endif
#ifdef EXPECT_EXPORTED_FLAGS
static_assert(_ITERATOR_DEBUG_LEVEL == 0, "unexpected STL configuration");
#endif

extern "C" int check_c(const NCR_Api* expected);

int main() {
    const NCR_Api* api = nullptr;
    if (ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &api) != NCR_OK || !api || !check_c(api)) {
        return 1;
    }
    std::vector<NCR_Handle> handles(1);
    if (api->create(handles.data()) != NCR_OK || !handles.front()) {
        return 2;
    }
    return api->close(handles.front()) == NCR_OK ? 0 : 3;
}
