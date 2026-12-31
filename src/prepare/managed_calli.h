#ifndef NOVACLR_PREPARE_MANAGED_CALLI_H
#define NOVACLR_PREPARE_MANAGED_CALLI_H

#include "types/instantiation.h"

#include <map>

namespace novaclr::prepare {

// A MethodId belongs to one sealed table. This check supplies no dispatch,
// visibility, initialization or execution rights.
void validate_managed_calli(types::InstantiationTable& table, types::MethodId caller,
                            std::uint32_t signature_token, types::MethodId target);

struct FunctionSites {
    // When functions is nonempty, a nonzero entry denotes an exact managed
    // method in place of the zero type at that position in locals.
    std::vector<types::TypeId> locals;
    std::vector<types::MethodId> functions;

    types::MethodId target(types::InstantiationTable& table, types::MethodId caller,
                           std::uint32_t signature_token, std::uint32_t il_offset);

private:
    friend FunctionSites managed_function_sites(types::InstantiationTable&, types::MethodId);
    void scan(types::InstantiationTable&, types::MethodId,
              const std::map<std::uint32_t, types::IndirectSignature>&);
    const types::InstantiationTable* table_ = nullptr;
    types::MethodId caller_ = 0;
    std::map<std::uint32_t, std::pair<std::uint32_t, types::MethodId>> calls_;
};

// The plan's verifier must independently check the actual stack operands,
// including Kind::Function and the exact MethodId at the indirect call site.
FunctionSites managed_function_sites(types::InstantiationTable& table, types::MethodId caller);

}  // namespace novaclr::prepare

#endif
