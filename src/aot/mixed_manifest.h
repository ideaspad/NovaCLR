#ifndef NOVACLR_AOT_MIXED_MANIFEST_H
#define NOVACLR_AOT_MIXED_MANIFEST_H

#include "mixed.h"
#include "base/kernel.h"

#include <cstdint>
#include <vector>

namespace novaclr::types {
class InstantiationTable;
}

namespace novaclr::prepare {
struct CallPlan;
}

namespace novaclr::aot {

inline constexpr std::uint32_t win_x64 = 1;
inline constexpr std::uint32_t wasm32 = 2;

// Cross-emission takes an explicit target. Admission always uses the target
// of this runtime build, never a value supplied by the linked provider.
inline constexpr std::uint32_t runtime_target() noexcept {
#if defined(__EMSCRIPTEN__) && defined(__wasm32__)
    return wasm32;
#elif defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(_M_ARM64EC)
    return win_x64;
#else
    return 0;
#endif
}

// Exact proof for the sealed plan. User image views borrow either the
// sealed input or immutable bytes compiled into the linked test package.
// IDs are witnessed local ordinals. Different numbering requires rebuilding.
struct MixedProof {
    std::vector<Bytes> images;
    std::vector<std::uint32_t> words;
};

struct MixedSymbol {
    std::uint32_t method;
    std::uint32_t token;
    MixedEntry entry;
};

struct MixedPackage {
    std::uint32_t target;    // 1 = Windows x64, 2 = Emscripten Wasm32 scalar.
    std::uint32_t protocol;  // 3 = VM-owned slots, roots and EH continuations.
    MixedProof proof;
    std::vector<MixedSymbol> symbols;
};

// Used by both offline emission and runtime admission. No function addresses,
// interpreter representation, active VM, or static storage are needed.
MixedProof describe_mixed(const prepare::CallPlan& plan, const types::InstantiationTable& types,
                          std::uint32_t target = runtime_target());

}  // namespace novaclr::aot

#endif
