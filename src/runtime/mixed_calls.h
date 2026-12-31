#ifndef NOVACLR_RUNTIME_MIXED_CALLS_H
#define NOVACLR_RUNTIME_MIXED_CALLS_H

#include "call_driver.h"
#include "aot/mixed_manifest.h"

namespace novaclr::runtime {

// Rebuild the verified direct-call plan in the receiving scope before
// selecting any linked entry. The trusted static linker supplies each
// symbol-to-address association. No serialized pointers are consumed.
// Selected IDs come from that scope, and must match the linked set exactly.
CallProgram compile_mixed(types::InstantiationTable& types, std::uint32_t entry,
                          vm::StaticState& state, const std::vector<std::uint32_t>& selected,
                          const aot::MixedPackage& package, bool managed = false);

// Catalog-only path: the plan and selected set have just been derived from
// the receiving scope, independently of the generated symbol list.
CallProgram compile_mixed_plan(const prepare::CallPlan& plan, const types::InstantiationTable& types,
                               vm::StaticState& state, const std::vector<std::uint32_t>& selected,
                               const aot::MixedPackage& package);

}  // namespace novaclr::runtime

#endif
