#ifndef NOVACLR_BCL_NET10_WINDOWS_LOCALE_SITE_H
#define NOVACLR_BCL_NET10_WINDOWS_LOCALE_SITE_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <optional>
#include <vector>

namespace novaclr::bcl::net10 {

struct WindowsLanguageProof {
    std::vector<std::uint8_t> code;
    std::vector<types::TypeId> locals;
    types::MethodId span_constructor = 0;
    ir::ManagedBinding size;
    ir::ManagedBinding data;
    Bytes il() const { return {code.data(), static_cast<std::uint32_t>(code.size())}; }
};

std::optional<WindowsLanguageProof> prove_windows_languages(types::InstantiationTable& table,
                                                            types::MethodId caller);

// The public signature of the outermost helper contains no pointers.
// Private pointer-bearing edges can only be emitted by this projection.
bool windows_locale_wrapper(const types::InstantiationTable& table, types::MethodId caller);
ir::CheckedMethod verify_windows_locale_wrapper(types::InstantiationTable& table,
                                                types::MethodId caller, types::MethodId& next);
bool windows_locale_allocation(const types::InstantiationTable& table, types::MethodId caller,
                               std::uint32_t offset);
bool windows_locale_site(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::ManagedSite& site);

}  // namespace novaclr::bcl::net10

#endif
