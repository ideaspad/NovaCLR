#ifndef NOVACLR_VM_DISPATCH_DISPATCH_H
#define NOVACLR_VM_DISPATCH_DISPATCH_H

#include "bcl/net10/corelib.h"
#include "gc/heap.h"
#include "ir/program.h"

#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::vm::dispatch {

enum class Kind { Direct, Virtual, Interface, Delegate, Box };

struct Result {
    int32_t status = 0;
    int32_t value = 0;
    uint32_t implementation = 0;
    uint32_t target = 0;
    uint32_t target_entries = 0;
    uint32_t boxes = 0;
    uint32_t payload_bytes = 0;  // Successful GC payload requests, excluding frame and heap bookkeeping.
};

// An internal dispatch service for stateless, single-module forwarding methods.
// Receiver identities are TypeDef tokens from this image, not managed objects.
// The activated CoreLib and immutable image must outlive the site.
class Site {
public:
    // setup is a static single-cast delegate factory or an i32 boxing method.
    // All validation precedes publication. Throws ir::Error on invalid bindings.
    static Site bind(const bcl::net10::CoreLib& core, const metadata::Image& image,
                     Kind kind, uint32_t site_token, uint32_t setup = 0,
                     const std::vector<uint32_t>& receiver_types = {});

    // Zero receiver for direct, pre-bound delegate and box/unbox sites only.
    Result invoke(gc::Heap& heap, uint32_t receiver_type, int32_t operand,
                  bool collect_while_boxed = false) const;

private:
    explicit Site(Kind kind) : kind_(kind) {}
    struct Target {
        uint32_t implementation;
        uint32_t scalar;
        ir::Program program;
    };
    Kind kind_;
    std::map<uint32_t, Target> targets_;
    const bcl::net10::TypeLayout* boxed_ = nullptr;
};

}  // namespace novaclr::vm::dispatch

#endif
