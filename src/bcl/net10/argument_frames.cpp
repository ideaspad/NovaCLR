#include "argument_frames.h"

#include <algorithm>
#include <deque>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using ir::Op;
using M = ir::ManagedOp;
using ir::FactKind;
using ir::ManagedSite;
using State = std::vector<Id>;

// State is the lower bound on remaining arguments for each local. A zero
// bound still implies an active argument frame. Unknown implies neither.
constexpr Id unknown = UINT32_MAX;
constexpr Id ctor = 0x06000251;
constexpr Id next = 0x06000255;
constexpr Id end = 0x06000259;
constexpr Id count = 0x0600025a;
constexpr Id peek = 0x0600025b;

struct Step {
    Id local = unknown;
    Id source = unknown;
    Id operation = 0;
    ManagedSite* call = nullptr;
};

struct Flow {
    types::InstantiationTable& table;
    ir::CheckedMethod& method;
    types::TypeId iterator;
    Id initial;
    std::vector<Step> steps;
    std::vector<Id> blocks;
    std::vector<State> entries;
    std::deque<Id> work;
    Id budget = 1u << 20;

    ManagedSite* site(Id i) {
        const auto& ins = method.instructions[i];
        return ins.op == Op::Managed ? &method.sites.at(ins.y) : nullptr;
    }

    Id local(Id slot) const {
        const auto index = slot - method.argument_count;
        return index < method.locals.size() && method.locals[index].type == iterator &&
               method.locals[index].kind == ir::Kind::Value ? index : unknown;
    }

    // Every address of a tracked local must have a single immediate trusted
    // consumer. Reject the entire refinement on a possible alias, including
    // a byref that could survive into a different basic block.
    bool inspect(const ir::Block& block) {
        const auto limit = block.first + block.count;
        for (Id i = block.first; i < limit; ++i) {
            auto* item = site(i);
            if (!item) {
                continue;
            }
            if (item->op == M::Switch || item->op == M::Leave) {
                return false;
            }
            if (item->op == M::Copy && local(item->destination) != unknown) {
                auto& step = steps[i];
                step.local = local(item->destination);
                // Only a straight local-to-local value copy duplicates the
                // current position. A later advance affects the copy alone.
                const auto* previous = i > block.first ? site(i - 1) : nullptr;
                if (previous && previous->op == M::Copy && previous->destination == item->source) {
                    step.source = local(previous->source);
                }
                continue;
            }
            if (item->op != M::Address || local(item->source) == unknown) {
                continue;
            }
            const Id var = local(item->source);
            Id j = i + 1;
            if (j == limit || !site(j)) {
                return false;
            }
            const bool create = site(j)->op == M::Arglist;
            if (create && (site(j)->destination != item->destination + 1 || ++j == limit)) {
                return false;
            }
            auto* target = site(j);
            if (!target || target->op != M::Call || target->binding.service ||
                !target->binding.argument_frame || target->source != item->destination ||
                target->count != (create ? 2u : 1u) || target->input_facts.size() != target->count) {
                return false;
            }
            const auto& callee = table.method(target->binding.symbol);
            const auto token = callee.definition.token;
            if (callee.owner != iterator || callee.definition.image != table.scope().core_library() ||
                (create ? token != ctor :
                 token != next && token != count && token != peek && token != end)) {
                return false;
            }
            steps[j] = {var, unknown, token, target};
        }
        return true;
    }

    void transfer(State& state, const ir::Block& block, bool publish) const {
        for (Id i = block.first; i < block.first + block.count; ++i) {
            const auto& step = steps[i];
            if (step.local == unknown) {
                continue;
            }
            auto& bound = state[step.local];
            if (!step.call) {
                bound = step.source == unknown ? unknown : state[step.source];
            } else if (step.operation == ctor) {
                if (publish) {
                    step.call->input_facts[1] = {FactKind::ActiveArgumentHandle};
                }
                bound = initial;
            } else if (bound != unknown) {
                if (publish) {
                    step.call->input_facts[0] = {bound ? FactKind::NonEmptyIterator : FactKind::ActiveIterator};
                }
                if (step.operation == next && bound) {
                    --bound;
                }
            }
        }
    }

    // On the taken edge of a signed GetRemainingCount() > 0 test the
    // receiver is nonempty, even if the loop head itself admits zero.
    Id positive_guard(const ir::Block& block) const {
        const auto last = block.first + block.count - 1;
        const auto& branch = method.instructions[last];
        Id compare = last;
        if (branch.op == Op::Brtrue && block.count >= 4) {
            // Roslyn may spill the comparison to a Boolean local. Require
            // the store and reload to be adjacent and carry that exact slot.
            compare = last - 1;
            Id result = branch.x;
            const auto& load = method.instructions[compare];
            if (block.count >= 6 && (load.op == Op::ConvU1 || load.op == Op::Move)) {
                const auto& store = method.instructions[compare - 1];
                if (store.op != Op::Move || load.x != branch.x || load.y != store.x ||
                    store.x < method.argument_count ||
                    store.x - method.argument_count >= method.locals.size()) {
                    return unknown;
                }
                result = store.y;
                compare -= 2;
            }
            const auto& test = method.instructions[compare];
            if (test.op != Op::Cgt || test.x != result) {
                return unknown;
            }
        } else if (branch.op != Op::Bgt || block.count < 3) {
            return unknown;
        }
        const auto& test = method.instructions[compare];
        const auto& result = steps[compare - 2];
        const auto& zero = method.instructions[compare - 1];
        return result.operation == count && result.call->destination == (compare == last ? test.x : test.y) &&
               zero.op == Op::ConstI32 && zero.y == 0 && zero.x == (compare == last ? test.y : test.z) ?
               result.local : unknown;
    }

    bool merge(Id pc, const State& state) {
        if (pc >= blocks.size() || blocks[pc] == unknown || state.size() > budget) {
            return false;
        }
        budget -= static_cast<Id>(state.size());
        const auto block = blocks[pc];
        auto& old = entries[block];
        if (old.empty()) {
            old = state;
        } else {
            bool changed = false;
            for (std::size_t n = 0; n < old.size(); ++n) {
                if (old[n] != unknown && (state[n] == unknown || state[n] < old[n])) {
                    old[n] = state[n];
                    changed = true;
                }
            }
            if (!changed) {
                return true;
            }
        }
        work.push_back(block);
        return true;
    }

    bool analyze() {
        for (Id i = 0; i < method.blocks.size(); ++i) {
            const auto& block = method.blocks[i];
            if (!block.count || !inspect(block)) {
                return false;
            }
            blocks[block.first] = i;
        }
        if (!merge(0, State(method.locals.size(), unknown))) {
            return false;
        }
        while (!work.empty()) {
            const auto index = work.front();
            work.pop_front();
            const auto& block = method.blocks[index];
            if (block.count > budget) {
                return false;
            }
            budget -= block.count;
            auto state = entries[index];
            transfer(state, block, false);
            const auto last = block.first + block.count - 1;
            const auto& tail = method.instructions[last];
            const auto* managed = site(last);
            if (tail.op == Op::Ret || tail.op == Op::RetVoid ||
                (managed && (managed->op == M::Return || managed->op == M::Throw))) {
                continue;
            }
            if (tail.op != Op::Br && !merge(last + 1, state)) {
                return false;
            }
            if ((tail.op >= Op::Br && tail.op <= Op::BltUn) ||
                (tail.op >= Op::Bge64 && tail.op <= Op::Blt64) || ir::floating_branch(tail.op)) {
                const auto guard = positive_guard(block);
                if (guard != unknown && !state[guard]) {
                    state[guard] = 1;
                }
                if (!merge(tail.z, state)) {
                    return false;
                }
            }
        }
        return true;
    }
};

}  // namespace

void prove_argument_frames(types::InstantiationTable& table, types::MethodId current,
                           ir::CheckedMethod& checked, std::uint32_t min_optional) {
    // A newly discovered caller can lower the bound. Replaying an existing
    // checked graph must not retain a certificate from its first visit.
    for (auto& site : checked.sites) {
        if (site.binding.argument_frame) {
            for (auto& input : site.input_facts) {
                if (input.kind == FactKind::ActiveArgumentHandle || input.kind == FactKind::ActiveIterator ||
                    input.kind == FactKind::NonEmptyIterator) {
                    input = {};
                }
            }
        }
    }
    if (!table.method(current).vararg || !checked.regions.empty() || checked.locals.empty() ||
        checked.instructions.empty() || checked.instructions.size() > 65536 ||
        checked.locals.size() > 1024 || checked.blocks.size() > 16384 || min_optional == unknown) {
        return;
    }
    const auto iterator = table.core_type("ArgIterator");
    if (std::none_of(checked.locals.begin(), checked.locals.end(),
                     [&](auto value) { return value.type == iterator; })) {
        return;
    }
    Flow flow{table, checked, iterator, min_optional, std::vector<Step>(checked.instructions.size()),
              std::vector<Id>(checked.instructions.size(), unknown),
              std::vector<State>(checked.blocks.size()), {}};
    if (flow.analyze()) {
        // Publish only after convergence. No prior iteration may authorize
        // an unreachable edge after a later join weakens its assumptions.
        for (std::size_t i = 0; i < checked.blocks.size(); ++i) {
            if (!flow.entries[i].empty()) {
                flow.transfer(flow.entries[i], checked.blocks[i], true);
            }
        }
    }
}

}  // namespace novaclr::bcl::net10
