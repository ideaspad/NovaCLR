#ifndef NOVACLR_BCL_NET10_WINDOWS_LOCALE_SERVICE_H
#define NOVACLR_BCL_NET10_WINDOWS_LOCALE_SERVICE_H

#include <cstdint>
#include <string>

namespace novaclr::vm {
class ManagedHeap;
class ManagedValues;
}

namespace novaclr::bcl::net10 {

// Runtime-only operations for sites certified by windows_locale_site.
// The factory reads into owned storage before any allocation can trigger GC.
std::uint32_t windows_locale_name(vm::ManagedValues& values, vm::ManagedHeap& heap,
                                  std::uint32_t first);
std::uint32_t windows_locale_int(vm::ManagedValues& values, vm::ManagedHeap& heap,
                                 std::uint32_t first);
std::u16string windows_locale_string(vm::ManagedValues& values, std::uint32_t first);
bool windows_preferred_languages(vm::ManagedValues& values, std::uint32_t first, bool sizing);

}  // namespace novaclr::bcl::net10

#endif
