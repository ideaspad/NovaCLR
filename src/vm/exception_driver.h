#ifndef NOVACLR_VM_EXCEPTION_DRIVER_H
#define NOVACLR_VM_EXCEPTION_DRIVER_H

#include "base/kernel.h"
#include "gc/precise_heap.h"
#include "vm/exception_flow.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace novaclr::ir {
struct CheckedMethod;
}

namespace novaclr::types {
class InstantiationTable;
class LayoutTable;
}

namespace novaclr::vm {

class ManagedHeap;

struct ExceptionPlan {
    std::vector<ExceptionClause> clauses;
};

// Convert only verified regions. Catch operands are closed TypeIds.
ExceptionPlan make_exception_plan(const ir::CheckedMethod& method);

// The physical chain mirrors the execution driver's CallStack. The program
// leases each plan, the heap and the type scope through the whole invocation.
class ExceptionDriver {
public:
    ExceptionDriver(types::InstantiationTable& table, types::LayoutTable& layouts,
                    ManagedHeap& heap, std::uint32_t max_depth);
    ExceptionDriver(const ExceptionDriver&) = delete;
    ExceptionDriver& operator=(const ExceptionDriver&) = delete;

    // A synthetic filter frame has an empty plan. Record the call instruction
    // before pushing a callee. Pop normal returns via leave_frame, EH via popped.
    void enter(std::uint32_t frame_index, const ExceptionPlan& plan, bool initializer = false,
               std::uint32_t token = 0, std::uint32_t method = 0);
    void site(std::uint32_t il_offset);
    void leave_frame();
    gc::ObjectRef exception_object(std::string_view name);
    // After an implicit initializer escaped, before any stop or waiter
    // notification. The caller publishes the wrapper in the type failure slot.
    // A supplied pressure callback must report inner as a temporary root.
    gc::ObjectRef wrap_initializer(std::uint32_t owner, gc::ObjectRef inner,
                                   void (*collect)(void*) = nullptr, void* context = nullptr);

    ExceptionAction raise(gc::ObjectRef exception, std::uint32_t il_offset);
    ExceptionAction rethrow(std::uint32_t il_offset);
    ExceptionAction leave(std::uint32_t il_offset, std::uint32_t target);
    ExceptionAction end_filter(bool accepted);
    ExceptionAction end_cleanup();
    ExceptionAction popped();
    Failure unhandled() const;
    std::uint32_t unhandled_method() const noexcept { return unhandled_.method; }
    void abort() noexcept;

    template<class Visit>
    void visit_roots(Visit&& visit) const {
        flow_.visit_roots([&](std::uint64_t address) {
            const auto ref = resolve(address);
            visit(ref.address, ref.generation);
        });
        for (const auto& item : caught_) {
            visit(item.exception.address, item.exception.generation);
        }
    }

private:
    struct Caught {
        std::uint32_t frame;
        std::uint32_t start;
        std::uint32_t length;
        gc::ObjectRef exception;
        ExceptionOrigin origin;
    };
    static bool matches(void* context, std::uint32_t frame, std::uint32_t expected,
                        std::uint64_t root);
    gc::ObjectRef resolve(std::uint64_t root) const;
    ExceptionAction consume(ExceptionAction action);
    void trim_catches(std::uint32_t frame, std::uint32_t destination);
    types::InstantiationTable& table_;
    types::LayoutTable& layouts_;
    ManagedHeap& heap_;
    std::uint32_t max_depth_;
    ExceptionFlow flow_;
    std::vector<ExceptionFrame> frames_;
    std::vector<ExceptionOrigin> origins_;
    ExceptionOrigin unhandled_;
    std::vector<Caught> caught_;
    std::vector<std::uint32_t> initializers_;
};

}  // namespace novaclr::vm

#endif
