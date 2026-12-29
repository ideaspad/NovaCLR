#ifndef NOVACLR_DHE_ANALYZE_H
#define NOVACLR_DHE_ANALYZE_H

#include "vm/routing/session.h"

#include <cstdint>
#include <vector>

namespace novaclr::dhe {

enum class Dependency { Stable, Direct, Inline, Devirtualized, Folded, Unknown };

struct Edge {
    uint32_t caller;
    uint32_t target;
    Dependency kind;
    uint32_t il_offset;
};

// Input and output in MethodDef row order. Tokens belong to this baseline only.
std::vector<vm::routing::Decision> invalidate(const std::vector<bool>& changed,
                                             const std::vector<Edge>& dependencies);

class Analyzer {
public:
    // The trusted baseline owner supplies the allowlist in original tokens.
    // Inputs borrow immutable loader outputs. No method is invoked here.
    static vm::routing::Plan analyze(const aot::Package& package,
                                     const metadata::Image& baseline,
                                     const metadata::Image& candidate,
                                     const std::vector<uint32_t>& patchable,
                                     const std::vector<Edge>& verified_dependencies = {});
};

}  // namespace novaclr::dhe

#endif
