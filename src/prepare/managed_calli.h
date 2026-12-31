#ifndef NOVACLR_PREPARE_MANAGED_CALLI_H
#define NOVACLR_PREPARE_MANAGED_CALLI_H

#include "types/instantiation.h"

#include <map>
#include <optional>

namespace novaclr::prepare {

struct FunctionProducer {
    types::MethodId target = 0;
    types::TypeId signature = 0;
};

// A MethodId belongs to one sealed table. This check supplies no dispatch,
// visibility, initialization or execution rights.
void validate_managed_calli(types::InstantiationTable& table, types::MethodId caller,
                            std::uint32_t signature_token, types::MethodId target);

// Validate an unmodified static managed IL target and return its interned 0x1b signature TypeId.
types::TypeId validate_managed_function_target(types::InstantiationTable& table,
                                               types::MethodId target,
                                               std::uint32_t token);

// Validate a StandAloneSig calli token and return its interned 0x1b signature TypeId.
types::TypeId validate_managed_calli_signature(types::InstantiationTable& table,
                                               types::MethodId caller,
                                               std::uint32_t signature_token);

// True when method is a closed static non-generic native-int helper whose raw
// IL body has the exact `[Nop*, ldftn <non-generic>, Nop*, ret, Nop*]` shape.
bool is_function_producer_candidate(const types::InstantiationTable& table,
                                    types::MethodId method);

// Prove a closed static non-generic native-int helper whose entire body is
// `ldftn <non-generic target>; ret`, validating member visibility and all
// managed function-pointer target rules.
std::optional<FunctionProducer> proven_function_producer(types::InstantiationTable& table,
                                                         types::MethodId method);

// Pure-const publication-time validator for a promoted native-int function producer.
bool valid_function_producer(const types::InstantiationTable& table, types::MethodId method,
                             types::MethodId target, types::TypeId signature);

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
