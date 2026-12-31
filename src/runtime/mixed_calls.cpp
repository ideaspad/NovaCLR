#include "mixed_calls.h"

#include "interp/slot_machine.h"
#include "prepare/call_plan.h"
#include "prepare/managed_plan.h"

#include <algorithm>
#include <cstring>
#include <exception>
#include <map>
#include <set>

namespace novaclr::runtime {
namespace {

using Index = std::uint32_t;

struct Meter {
    interp::Execution& execution;
    const interp::SlotCode& code;
    const std::vector<Index>& pcs;
    Index& frame_pc;
    const std::uint64_t* slots;
    Index expected_pc;
    interp::SlotInstruction instruction{};
    Index last = unknown_offset;
    bool exhausted = false;
    bool invalid = false;
    std::exception_ptr error{};
};

bool charge(void* context, Index index, Index offset) noexcept {
    auto& meter = *static_cast<Meter*>(context);
    if (meter.invalid || meter.exhausted || meter.error || index >= meter.pcs.size() ||
        meter.pcs[index] != meter.expected_pc ||
        meter.code.il_offsets[meter.pcs[index]] != offset) {
        meter.invalid = true;
        return false;
    }
    auto& execution = meter.execution;
    execution.il_offset = offset;
    meter.last = index;
    meter.frame_pc = meter.pcs[index];
    if (!execution.remaining) {
        meter.exhausted = true;
        return false;
    }
    const auto pc = meter.pcs[index];
    try {
        // Observe branch inputs before the body executes the charged IL.
        // No successor can be charged past a transfer until the VM resumes it.
        meter.instruction = interp::decode(meter.code, pc);
        meter.expected_pc = interp::branch_successor(meter.instruction, meter.slots);
        if (execution.safepoint) {
            execution.safepoint(execution.safepoint_context, execution.method, pc, offset);
        }
    } catch (...) {
        // Never unwind through a generated noexcept body.
        meter.error = std::current_exception();
        return false;
    }
    --execution.remaining;
    ++execution.executed;
    if (execution.trace) {
        execution.trace(execution.user, pc, offset);
    }
    if (execution.method_trace) {
        execution.method_trace(execution.user, execution.method, pc, offset);
    }
    return true;
}

aot::Stop transfer(ir::Op op) {
    switch (op) {
        case ir::Op::Call: return aot::Stop::Call;
        case ir::Op::LoadStatic: return aot::Stop::LoadStatic;
        case ir::Op::StoreStatic: return aot::Stop::StoreStatic;
        case ir::Op::Ret: return aot::Stop::Ret;
        case ir::Op::RetVoid: return aot::Stop::RetVoid;
        case ir::Op::Managed: return aot::Stop::Managed;
        default: throw Failure{Error::InternalError, "invalid compiled transfer"};
    }
}

class LinkedBody final : public CompiledBody {
public:
    LinkedBody(aot::MixedEntry entry, std::size_t count) : entry_(entry) {
        pcs_.reserve(count);
    }

    void bind(const interp::SlotCode& code) {
        for (Index pc = 0; pc < code.il_offsets.size(); ++pc) {
            if (code.il_offsets[pc] != unknown_offset) {
                pcs_.push_back(pc);
            }
        }
    }

    std::uint64_t retained_bytes() const noexcept override {
        return sizeof(*this) + pcs_.capacity() * sizeof(Index);
    }

    interp::SlotInstruction resume(const interp::SlotCode& code, std::uint64_t* slots,
        Index& pc, interp::Execution& execution) const override {
        const auto start = std::lower_bound(pcs_.begin(), pcs_.end(), pc);
        if (start == pcs_.end() || *start != pc ||
            execution.executed > UINT64_MAX - execution.remaining) {
            throw Failure{Error::InternalError, "invalid compiled continuation"};
        }
        Meter meter{execution, code, pcs_, pc, slots, pc};
        const auto action = entry_(slots, code.slot_count, static_cast<Index>(start - pcs_.begin()),
                                   &meter, charge);
        if (meter.error) {
            pc = pcs_[meter.last];
            try {
                std::rethrow_exception(meter.error);
            } catch (Failure& failure) {
                failure.il_offset = execution.il_offset;
                failure.steps = execution.executed;
                throw;
            }
        }
        if (meter.invalid || meter.last == unknown_offset || meter.last != action.index ||
            execution.il_offset != action.il_offset ||
            meter.exhausted != (action.stop == aot::Stop::Budget)) {
            throw Failure{Error::InternalError, "invalid compiled instruction accounting"};
        }
        pc = pcs_[meter.last];
        if (meter.exhausted) {
            throw Failure{Error::LimitExceeded, "execution step limit exceeded", unknown_offset,
                          execution.il_offset, 0, execution.executed};
        }
        // Never use unchecked symbols or slot indices from a generated action.
        // The driver continues at the encoded successor, even for wide slots.
        const auto instruction = meter.instruction;
        if (action.stop != transfer(instruction.op) || action.x != instruction.x ||
            action.y != instruction.y || action.z != instruction.z) {
            throw Failure{Error::InternalError, "compiled transfer differs from verified plan"};
        }
        return instruction;
    }

private:
    aot::MixedEntry entry_;
    std::vector<Index> pcs_;
};

using Symbols = std::map<Index, aot::MixedEntry>;

Symbols verify_package(const prepare::CallPlan& plan, const types::InstantiationTable& types,
                       const std::vector<Index>& selected, const aot::MixedPackage& package) {
    if (!aot::runtime_target() || package.target != aot::runtime_target() || package.protocol != 3) {
        throw Failure{Error::Unsupported, "mixed package target or protocol mismatch"};
    }
    const auto proof = aot::describe_mixed(plan, types);
    if (proof.words != package.proof.words || proof.images.size() != package.proof.images.size()) {
        throw Failure{Error::BadImage, "mixed package dependency or IR mismatch"};
    }
    for (std::size_t i = 0; i < proof.images.size(); ++i) {
        const auto actual = proof.images[i];
        const auto source = package.proof.images[i];
        if (!source.data || actual.size != source.size ||
            std::memcmp(actual.data, source.data, actual.size) != 0) {
            throw Failure{Error::BadImage, "mixed package input image mismatch"};
        }
    }

    if (selected.empty() || selected.size() != package.symbols.size()) {
        throw Failure{Error::ResolutionFailed, "mixed package incomplete"};
    }
    std::map<Index, Index> tokens;
    for (const auto& row : plan.methods) {
        tokens.emplace(row.id, row.definition.token);
    }
    std::set<Index> required(selected.begin(), selected.end());
    Symbols symbols;
    for (const auto& symbol : package.symbols) {
        const auto found = tokens.find(symbol.method);
        if (found == tokens.end() || found->second != symbol.token ||
            !required.erase(symbol.method) || !symbol.entry) {
            throw Failure{Error::ResolutionFailed, "unbound mixed method", unknown_offset,
                          unknown_offset, symbol.token};
        }
        symbols.emplace(symbol.method, symbol.entry);
    }
    return symbols;
}

}  // namespace

class MixedBuilder {
public:
    static CallProgram build(const prepare::CallPlan& plan, vm::StaticState& state,
                             const Symbols& symbols) {
        // Allocate adapter storage before the driver registers static
        // declarations. A valid encoding has exactly one PC per instruction.
        std::map<Index, std::shared_ptr<LinkedBody>> bodies;
        for (const auto& method : plan.methods) {
            const auto found = symbols.find(method.id);
            if (found != symbols.end()) {
                bodies.emplace(method.id, std::make_shared<LinkedBody>(
                    found->second, method.checked.instructions.size()));
            }
        }
        auto program = compile_calls(plan, state);
        for (auto& method : program.methods_) {
            const auto found = bodies.find(method.id);
            if (found != bodies.end()) {
                found->second->bind(method.code);
                method.compiled = found->second;
                program.has_compiled_ = true;
            }
        }
        return program;
    }
};

CallProgram compile_mixed(types::InstantiationTable& types, Index entry, vm::StaticState& state,
                          const std::vector<Index>& selected, const aot::MixedPackage& package,
                          bool managed) {
    const auto plan = managed ? prepare::plan_managed(types, entry) : prepare::plan_calls(types, entry);
    return compile_mixed_plan(plan, types, state, selected, package);
}

CallProgram compile_mixed_plan(const prepare::CallPlan& plan, const types::InstantiationTable& types,
                               vm::StaticState& state, const std::vector<Index>& selected,
                               const aot::MixedPackage& package) {
    const auto symbols = verify_package(plan, types, selected, package);
    return MixedBuilder::build(plan, state, symbols);
}

}  // namespace novaclr::runtime
