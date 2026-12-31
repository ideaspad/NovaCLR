#include "exception_driver.h"

#include "base/kernel.h"
#include "ir/checked.h"
#include "types/assignability.h"
#include "vm/managed_heap.h"

#include <limits>

namespace novaclr::vm {
namespace {

// Nested EH is independent of managed recursion. Keep an explicit bound even
// for many nested throws in one method. Type queries may use native storage.
constexpr std::uint32_t extra_records = 16;

std::uint32_t record_limit(std::uint32_t max_depth) {
    if (!max_depth || max_depth > (UINT32_MAX - extra_records) / 4) {
        throw Failure{Error::LimitExceeded, "invalid exception driver depth"};
    }
    return max_depth + extra_records;
}

bool contains(std::uint32_t offset, std::uint32_t length, std::uint32_t position) {
    return position >= offset && position - offset < length;
}

}  // namespace

ExceptionPlan make_exception_plan(const ir::CheckedMethod& method) {
    ExceptionPlan plan;
    if (method.regions.size() > UINT32_MAX) {
        throw Failure{Error::LimitExceeded, "exception region count exceeds plan limit"};
    }
    plan.clauses.reserve(method.regions.size());
    for (const auto& region : method.regions) {
        const auto kind = static_cast<ClauseKind>(region.flags);
        if ((kind != ClauseKind::Catch && kind != ClauseKind::Finally &&
             kind != ClauseKind::Fault && kind != ClauseKind::Filter) ||
            (kind == ClauseKind::Catch && !region.type_or_filter) ||
            ((kind == ClauseKind::Finally || kind == ClauseKind::Fault) && region.type_or_filter) ||
            (kind == ClauseKind::Filter && region.type_or_filter >= region.handler_offset) ||
            !region.try_length || !region.handler_length ||
            region.try_length > UINT32_MAX - region.try_offset ||
            region.handler_length > UINT32_MAX - region.handler_offset) {
            throw Failure{Error::InternalError, "invalid verified exception clause"};
        }
        plan.clauses.push_back({kind, region.try_offset, region.try_length,
                                region.handler_offset, region.handler_length, region.type_or_filter});
    }
    return plan;
}

ExceptionDriver::ExceptionDriver(types::InstantiationTable& table, types::LayoutTable& layouts,
                                 ManagedHeap& heap, std::uint32_t max_depth)
    : table_(table), layouts_(layouts), heap_(heap), max_depth_(max_depth),
      flow_(record_limit(max_depth), max_depth * 4 + extra_records, matches, this) {
    if (&heap.instances() != &table || &heap.layouts() != &layouts) {
        throw Failure{Error::InternalError, "mismatched exception heap scope"};
    }
    frames_.reserve(max_depth);
    origins_.reserve(max_depth);
    initializers_.reserve(max_depth);
    caught_.reserve(record_limit(max_depth));
}

void ExceptionDriver::enter(std::uint32_t frame_index, const ExceptionPlan& plan, bool initializer,
                            std::uint32_t token, std::uint32_t method) {
    if (frame_index != frames_.size() || plan.clauses.size() > UINT32_MAX) {
        throw Failure{Error::InternalError, "exception frame does not match execution stack"};
    }
    if (frame_index == max_depth_) {
        throw Failure{Error::LimitExceeded, "exception frame limit reached"};
    }
    if (initializer) {
        initializers_.push_back(frame_index);
    }
    origins_.push_back({token, method, unknown_offset});
    frames_.push_back({frame_index, unknown_offset, plan.clauses.data(),
                       static_cast<std::uint32_t>(plan.clauses.size())});
}

void ExceptionDriver::site(std::uint32_t il_offset) {
    if (frames_.empty() || il_offset == unknown_offset) {
        throw Failure{Error::InternalError, "missing exception instruction position"};
    }
    frames_.back().il_offset = il_offset;
}

gc::ObjectRef ExceptionDriver::resolve(std::uint64_t root) const {
    if (!root || root > std::numeric_limits<std::uintptr_t>::max()) {
        throw Failure{Error::InternalError, "invalid active exception reference"};
    }
    return heap_.heap().checked_ref(static_cast<std::uintptr_t>(root));
}

bool ExceptionDriver::matches(void* context, std::uint32_t, std::uint32_t expected,
                              std::uint64_t root) {
    auto& self = *static_cast<ExceptionDriver*>(context);
    const auto actual = self.heap_.type_id(self.resolve(root));
    return types::compatible(self.table_, actual, expected);
}

void ExceptionDriver::trim_catches(std::uint32_t frame, std::uint32_t destination) {
    while (!caught_.empty() && caught_.back().frame == frame &&
           !contains(caught_.back().start, caught_.back().length, destination)) {
        caught_.pop_back();
    }
}

ExceptionAction ExceptionDriver::consume(ExceptionAction action) {
    if (action.step == ExceptionStep::Unhandled) {
        unhandled_ = action.origin;
        return action;
    }
    unhandled_ = {};
    if (action.step == ExceptionStep::Filter) {
        if (action.frame_index >= frames_.size()) {
            throw Failure{Error::InternalError, "exception filter selected an inactive frame"};
        }
        return action;
    }
    if (frames_.empty() || frames_.back().frame_index != action.frame_index) {
        throw Failure{Error::InternalError, "exception transition selected an inactive frame"};
    }
    trim_catches(action.frame_index, action.il_offset);
    if (action.step == ExceptionStep::Catch) {
        const auto& frame = frames_.back();
        for (std::uint32_t i = 0; i < frame.clause_count; ++i) {
            const auto& clause = frame.clauses[i];
            if ((clause.kind == ClauseKind::Catch || clause.kind == ClauseKind::Filter) &&
                clause.handler_offset == action.il_offset) {
                if (caught_.size() == record_limit(max_depth_)) {
                    throw Failure{Error::LimitExceeded, "active catch limit reached"};
                }
                caught_.push_back({action.frame_index, clause.handler_offset, clause.handler_length,
                                   resolve(action.root), action.origin});
                return action;
            }
        }
        throw Failure{Error::InternalError, "missing selected exception handler"};
    }
    return action;
}

void ExceptionDriver::leave_frame() {
    if (frames_.empty()) {
        throw Failure{Error::InternalError, "exception frame underflow"};
    }
    trim_catches(frames_.back().frame_index, unknown_offset);
    if (!initializers_.empty() && initializers_.back() == frames_.back().frame_index) {
        initializers_.pop_back();
    }
    origins_.pop_back();
    frames_.pop_back();
}

ExceptionAction ExceptionDriver::raise(gc::ObjectRef exception, std::uint32_t il_offset) {
    site(il_offset);
    if (!exception.address) {
        exception = exception_object("NullReferenceException");
    }
    if (!types::compatible(table_, heap_.type_id(exception), table_.core_type("Exception"))) {
        throw Failure{Error::Unsupported, "throw of non-Exception object", unknown_offset, il_offset};
    }
    auto origin = origins_.back();
    origin.il_offset = il_offset;
    const auto boundary = initializers_.empty() ? 0 : initializers_.back();
    return consume(flow_.raise(exception.address, frames_.data(),
                               static_cast<std::uint32_t>(frames_.size()), boundary, origin));
}

ExceptionAction ExceptionDriver::rethrow(std::uint32_t il_offset) {
    site(il_offset);
    for (auto i = caught_.rbegin(); i != caught_.rend(); ++i) {
        if (i->frame == frames_.back().frame_index && contains(i->start, i->length, il_offset)) {
            const auto boundary = initializers_.empty() ? 0 : initializers_.back();
            return consume(flow_.raise(i->exception.address, frames_.data(),
                                       static_cast<std::uint32_t>(frames_.size()), boundary, i->origin));
        }
    }
    throw Failure{Error::InternalError, "rethrow without active catch", unknown_offset, il_offset};
}

ExceptionAction ExceptionDriver::leave(std::uint32_t il_offset, std::uint32_t target) {
    site(il_offset);
    return consume(flow_.leave(frames_.back(), target));
}

ExceptionAction ExceptionDriver::end_filter(bool accepted) {
    return consume(flow_.end_filter(accepted));
}

ExceptionAction ExceptionDriver::end_cleanup() {
    return consume(flow_.end_cleanup());
}

ExceptionAction ExceptionDriver::popped() {
    if (frames_.empty()) {
        throw Failure{Error::InternalError, "exception frame underflow"};
    }
    const auto action = flow_.popped();
    leave_frame();
    return consume(action);
}

Failure ExceptionDriver::unhandled() const {
    if (unhandled_.il_offset == unknown_offset) {
        throw Failure{Error::InternalError, "no unhandled exception site"};
    }
    return {Error::ManagedException, "unhandled managed exception", unknown_offset,
            unhandled_.il_offset, unhandled_.token};
}

void ExceptionDriver::abort() noexcept {
    unhandled_ = {};
    origins_.clear();
    flow_.abort();
    initializers_.clear();
    caught_.clear();
    frames_.clear();
}

}  // namespace novaclr::vm
