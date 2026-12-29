#include "frame.h"

#include "base/sha256.h"
#include "interp/execute.h"

#include <algorithm>
#include <new>

namespace novaclr::aot::refs {

Frame::Frame(State& state, uint32_t token, const Value* args, uint32_t count, Frame* caller)
    : state_(state), token_(token), points_(generated().maps.at(token)),
      roots_(state.heap, sem::max_registers, token, generated().maps.find(token)->first) {
    if (!roots_.valid() || state.heap.frame_depth() > interp::depth_limit) {
        fail(7, "reference frame depth");
    }
    ++state_.report.entered;
    state_.report.max_depth = std::max(state_.report.max_depth,
                                       static_cast<uint32_t>(state.heap.frame_depth()));
    std::copy_n(args, count, regs.begin());
    // The first callee map protects every still-used argument before the
    // caller removes consumed stack slots. Calls can only return i32.
    publish(points_.front());
    if (caller) {
        caller->publish(caller->points_.at(caller->pc_));
    }
}

Frame::~Frame() {
    state_.roots -= registered_;
}

void Frame::fail(int32_t status, const char* reason) const {
    throw ir::Error{status, token_, state_.report.result.il_offset, reason};
}

void Frame::publish(const Point& point) {
    state_.roots -= registered_;
    registered_ = 0;
    for (uint32_t i = 0; i < regs.size(); ++i) {
        const auto mask = uint64_t{1} << i;
        const auto& value = regs[i];
        const bool interior = (point.interiors & mask) != 0;
        const auto owner = (point.owners & mask) || interior ? value.owner : 0;
        if (interior ? !roots_.set_byref(i, {owner, value.offset}) : !roots_.set(i, owner)) {
            fail(6, "invalid compiled root");
        }
        if (owner) {
            ++registered_;
        }
    }
    state_.roots += registered_;
}

void Frame::step() {
    const auto& point = points_.at(pc_++);
    auto& report = state_.report;
    auto& result = report.result;
    result.token = token_;
    result.il_offset = point.il_offset;
    if (result.steps >= state_.budget) {
        fail(7, "instruction budget exhausted");
    }
    ++result.steps;
    publish(point);
    if (state_.stress) {
        if (!state_.heap.collect()) {
            fail(6, "collection refused");
        }
        ++report.collections;
        if (state_.roots == 1 && registered_ == 1 && state_.heap.live_count() == 1) {
            if (point.interiors) {
                ++report.interior_only;
            } else if (state_.heap.frame_depth() == 1) {
                ++report.temporary_only;
            }
        }
    }
}

Value Frame::allocate(int32_t length) {
    if (length < 0) {
        fail(6, "System.OverflowException");
    }
    const auto count = static_cast<size_t>(length);
    if (count > state_.remaining) {
        fail(7, "invocation array budget");
    }
    const auto array = state_.heap.allocate_i32_array(count);
    if (!array) {
        fail(7, "array allocation limit");
    }
    ++state_.report.result.allocations;
    state_.remaining -= count;
    return {0, array};
}

Value Frame::convert(Value array) {
    sem::ReadOnlyI32Span span{};
    if (sem::as_span(state_.heap, array.owner, span) != sem::Access::Ok) {
        fail(6, "invalid array conversion");
    }
    ++state_.report.result.conversions;
    return {0, span.owner, span.length};
}

void Frame::store(uint32_t reg) {
    if (!regs[reg].owner) {
        fail(6, "System.NullReferenceException");
    }
    sem::ReadOnlyI32Span span{};
    gc::ByRef target{};
    if (sem::as_span(state_.heap, regs[reg].owner, span) != sem::Access::Ok) {
        fail(6, "invalid array");
    }
    const auto access = sem::get_item(state_.heap, span, regs[reg + 1].integer, target);
    if (access == sem::Access::IndexOutOfRange) {
        fail(6, "System.IndexOutOfRangeException");
    }
    if (access != sem::Access::Ok ||
        !state_.heap.write_i32(target.owner, target.offset, regs[reg + 2].integer)) {
        fail(6, "array store rejected");
    }
}

Value Frame::item(uint32_t reg) {
    ++state_.report.result.indexers;
    gc::ByRef target{};
    const auto access = sem::get_item(state_.heap, {regs[reg].owner, regs[reg].length},
                                      regs[reg + 1].integer, target);
    if (access == sem::Access::IndexOutOfRange) {
        fail(6, "System.IndexOutOfRangeException");
    }
    if (access != sem::Access::Ok) {
        fail(6, "invalid interior reference");
    }
    return {0, target.owner, 0, target.offset};
}

Value Frame::load(Value item) {
    int32_t value = 0;
    if (sem::load_i32(state_.heap, {item.owner, item.offset}, value) != sem::Access::Ok) {
        fail(6, "invalid interior read");
    }
    ++state_.report.result.indirect_loads;
    return {value};
}

Report execute(const bcl::net10::CoreLib& core, gc::Heap& heap, const metadata::Image& image,
               const Package& package, const std::vector<int32_t>& args,
               uint64_t budget, bool stress) {
    Report report{};
    auto& result = report.result;
    try {
        const auto& linked = generated();
        if (linked.pointer_bits != sizeof(void*) * 8 || package.pointer_bits != linked.pointer_bits) {
            throw ir::Error{5, package.entry, 0, "incompatible reference target"};
        }
        if (!core.active() || core.pointer_bits() != linked.pointer_bits ||
            core.digest() != linked.corelib_sha256 || package.corelib_sha256 != linked.corelib_sha256) {
            throw ir::Error{5, package.entry, 0, "incompatible reference CoreLib"};
        }
        if (package.protocol != 2 || package.protocol != linked.protocol ||
            package.sha256 != linked.sha256 || package.entry != linked.entry ||
            package.maps != linked.maps ||
            base::sha256(image.bytes.data(), image.bytes.size()) != linked.sha256) {
            throw ir::Error{5, package.entry, 0, "incompatible reference package"};
        }
        const auto plan = sem::compile(core, image, package.entry);
        if (analyze(plan, package.entry) != package.maps) {
            throw ir::Error{5, package.entry, 0, "incompatible root map"};
        }
        if (plan.at(package.entry).arguments.size() != args.size()) {
            throw ir::Error{2, package.entry, 0, "argument count"};
        }
        std::array<Value, sem::max_arguments> values{};
        for (size_t i = 0; i < args.size(); ++i) {
            values[i].integer = args[i];
        }
        State state{heap, report, budget};
        state.stress = stress;
        result.value = invoke_generated(state, values.data());
    } catch (const ir::Error& error) {
        result.status = error.status;
        result.token = error.token;
        result.il_offset = error.il_offset;
        result.reason = error.reason;
    } catch (const metadata::ParseError& error) {
        result.status = error.status;
        result.reason = error.reason;
    } catch (const std::bad_alloc&) {
        result.status = 7;
        result.reason = "allocation limit";
    }
    return report;
}

}  // namespace novaclr::aot::refs
