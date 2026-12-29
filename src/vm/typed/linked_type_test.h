#ifndef NOVACLR_VM_TYPED_LINKED_TYPE_TEST_H
#define NOVACLR_VM_TYPED_LINKED_TYPE_TEST_H

#include "interp/execute.h"
#include "vm/typed/plan.h"

#include <array>
#include <memory>
#include <vector>

namespace novaclr::vm::typed {

// A callvirt on System.Type, resolved to the sealed RuntimeType receiver.
// The linked module outlives the graph. No object pointers cross the boundary.
class LinkedTypeTest final {
public:
    LinkedTypeTest(const Module& core, uint32_t declaration);
    const Method& target() const;
    const Image& image() const;
    size_t bytes() const;

    // CastHelpers.s_table belongs to a single typed invocation. Handles are
    // scoped to its Plan. Reusing this storage across loads is invalid.
    struct Cache {
        struct Entry {
            uint32_t version = 0;
            uint64_t source = 0;
            uint64_t target_and_result = 0;
        };
        std::array<Entry, 8> entries{};
    };
    struct Event {
        const Method* caller;
        const Instruction* site;
        const Method* callee;
        const char* kind;
    };
    using Trace = std::vector<Event>;
    [[nodiscard]] interp::Result execute(const Plan& plan, Cache& cache, uint32_t target_type,
                                         uint32_t source_type, const interp::Options& options,
                                         Trace* trace = nullptr) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
