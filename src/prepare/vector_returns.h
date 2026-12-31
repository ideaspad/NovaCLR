#ifndef NOVACLR_PREPARE_VECTOR_RETURNS_H
#define NOVACLR_PREPARE_VECTOR_RETURNS_H

#include "il/decode.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <algorithm>
#include <deque>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace novaclr::prepare::detail {

// Only immutable properties of successful allocations cross the method boundary.
// The caller still admits the original call, code, exceptional edges and roots.
// There are no assumptions about actual arguments, their aliases, or heap contents.
class VectorReturns {
    using Id = std::uint32_t;
    using Fact = ir::Fact;
    using Kind = ir::FactKind;
    using Code = il::Code;

    struct Frame {
        std::vector<Fact> locals;
        bool pending = false;
        // A suffix of the evaluation stack. Unmodelled operations discard
        // the entire suffix. Looking below it can only return Unknown.
        std::vector<Fact> stack;

        Fact peek() const { return stack.empty() ? Fact{} : stack.back(); }

        Fact pop() {
            const auto result = peek();
            if (!stack.empty()) stack.pop_back();
            return result;
        }

        void drop(std::size_t count) {
            stack.resize(count >= stack.size() ? 0 : stack.size() - count);
        }
    };

public:
    explicit VectorReturns(types::InstantiationTable& table) : table_(table) {}

    Fact query(const ir::ManagedBinding& binding, Id& work) {
        auto& table = table_;
        if (binding.service || !binding.symbol || binding.owner.kind != ir::Kind::Void ||
            binding.value.kind != ir::Kind::Ref || !binding.value.type ||
            binding.host_callback || binding.constrained_type || binding.constructor ||
            binding.delegate || binding.function || binding.vararg_start != UINT32_MAX ||
            binding.transfer != ir::CallTransfer::Normal || table.type(binding.value.type).element != 0x1d) {
            return {};
        }
        const auto id = binding.symbol;
        const auto& target = table.method(id);
        const auto def = target.definition;
        // The VM may project private framework storage into different physical
        // types. A plain user factory has no such substitution or service grant.
        if (table.scope().is_framework(def.image) || !def.token || !(target.flags & 0x10) ||
            (target.flags & 0x2440u) || target.vararg || target.result != binding.value.type) return {};
        charge(work, 1, def);
        const auto known = facts_.find(id);
        if (known != facts_.end()) return known->second;
        Fact result{};
        try {
            const auto& image = table.scope().image(def.image);
            const auto declaration = image.method(def.token);
            if (declaration.rva && !(declaration.impl_flags & 0x1027u)) {
                const auto body = image.body(def.token);
                if (!body.has_eh) result = evaluate(table, id, body.il, body.max_stack, work);
            }
        } catch (const Failure& failure) {
            // An optional fact cannot promote malformed code. The ordinary
            // verifier retains ownership of all declaration and IL diagnostics.
            if (failure.code != Error::Unsupported && failure.code != Error::BadImage &&
                failure.code != Error::ResolutionFailed) throw;
        }
        facts_.emplace(id, result);
        return result;
    }

private:
    types::InstantiationTable& table_;
    std::map<types::MethodId, Fact> facts_;

    static void charge(Id& work, std::uint64_t cost, types::Definition def, Id offset = unknown_offset) {
        if (cost > work) {
            throw Failure{Error::LimitExceeded, "Vector return analysis work limit exceeded",
                          unknown_offset, offset, def.token, 0, def.image};
        }
        work -= static_cast<Id>(cost);
    }

    static Fact evaluate(types::InstantiationTable& table, types::MethodId method, Bytes bytes,
                         Id max_stack, Id& work) {
        const auto def = table.method(method).definition;
        charge(work, bytes.size, def);
        const auto code = il::decode(bytes);
        if (code.empty()) return {};
        const auto count = table.locals(method).size();
        charge(work, std::uint64_t{count} + code.size(), def);
        std::vector<bool> exposed(count);
        std::vector<bool> leader(code.size());
        const auto position = [&](Id target) -> Id {
            const auto next = std::lower_bound(code.begin(), code.end(), target,
                [](const auto& ins, Id offset) { return ins.il_offset < offset; });
            if (next == code.end() || next->il_offset != target) {
                throw Failure{Error::BadImage, "Invalid vector flow destination"};
            }
            return static_cast<Id>(next - code.begin());
        };
        for (const auto& ins : code) {
            if (!ins.prefixes.empty() || ins.code == Code::Jmp || ins.code == Code::Leave ||
                ins.code == Code::Endfinally || ins.code == Code::Endfilter) return {};
            if (ins.code == Code::Ldloca || ins.code == Code::Ldloc || ins.code == Code::Stloc) {
                if (ins.operand >= count) return {};
                if (ins.code == Code::Ldloca) exposed[ins.operand] = true;
            }
            if (ins.code >= Code::Br && ins.code < Code::Switch) leader[position(ins.operand)] = true;
            for (auto target : ins.targets) leader[position(target)] = true;
        }

        // Store incoming states only for block entries. At a join a fact
        // survives iff all incoming paths support it, including each back edge.
        // Fixed units keep the preparation decision independent of pointer
        // width and of the standard library's vector object representation.
        const std::uint64_t frame_cost = std::uint64_t{96} + (std::uint64_t{count} + max_stack) * 24u;
        std::map<Id, Frame> incoming;
        std::deque<Id> queue;
        const auto merge = [&](Id index, const Frame& state) {
            charge(work, frame_cost, def, code[index].il_offset);
            const auto [it, inserted] = incoming.try_emplace(index, state);
            auto& prior = it->second;
            bool changed = inserted;
            if (!inserted) {
                const auto apply = [&](Fact& old, Fact next) {
                    const auto joined = ir::meet_fact(old, next);
                    if (!(old == joined)) {
                        old = joined;
                        changed = true;
                    }
                };
                if (prior.stack.size() == state.stack.size()) {
                    for (std::size_t i = 0; i < prior.stack.size(); ++i) apply(prior.stack[i], state.stack[i]);
                } else if (!prior.stack.empty()) {
                    prior.stack.clear();
                    changed = true;
                }
                for (std::size_t i = 0; i < count; ++i) apply(prior.locals[i], state.locals[i]);
            }
            if (changed && !prior.pending) {
                queue.push_back(index);
                prior.pending = true;
            }
        };
        charge(work, frame_cost, def);
        merge(0, Frame{std::vector<Fact>(count), false, {}});
        std::optional<Fact> returned;
        while (!queue.empty()) {
            const auto start = queue.front();
            queue.pop_front();
            charge(work, frame_cost, def, code[start].il_offset);
            auto& entry = incoming.at(start);
            entry.pending = false;
            auto state = entry;
            for (auto pc = start; ; ++pc) {
                if (pc >= code.size()) return {};
                if (pc != start && leader[pc]) {
                    merge(pc, state);
                    break;
                }
                const auto& ins = code[pc];
                charge(work, 1, def, ins.il_offset);
                const auto op = ins.code;
                if (op == Code::Ret) {
                    returned = returned ? ir::meet_fact(*returned, state.peek()) : state.peek();
                    break;
                }
                if (op == Code::Throw || op == Code::Rethrow) break;
                if (op == Code::Br) {
                    merge(position(ins.operand), state);
                    break;
                }
                const auto n = ins.operand;
                if (op >= Code::Brfalse && op <= Code::BltUn) {
                    state.drop(op == Code::Brfalse || op == Code::Brtrue ? 1u : 2u);
                    merge(position(n), state);
                } else if (op == Code::Switch) {
                    state.pop();
                    for (auto target : ins.targets) merge(position(target), state);
                } else if (op == Code::Ldnull) {
                    state.stack.push_back({Kind::Null});
                } else if (op == Code::LdcI4) {
                    state.stack.push_back({Kind::I32, n});
                } else if (op == Code::Newarr) {
                    const auto length = state.pop();
                    const auto element = table.bind_type(method, n);
                    state.stack.push_back(length.kind == Kind::I32 && length.bits <= INT32_MAX
                        ? Fact{Kind::Array, length.bits, element}
                        : Fact{Kind::NonNull, 0, element});
                } else if (op == Code::Ldloc) {
                    state.stack.push_back(state.locals[n]);
                } else if (op == Code::Stloc) {
                    const auto value = state.pop();
                    // A small integer local may narrow on storage. Never
                    // carry a numeric length through such a conversion.
                    if (!exposed[n]) state.locals[n] = value.kind == Kind::I32 ? Fact{} : value;
                } else if (op == Code::Dup) {
                    state.stack.push_back(state.peek());
                } else if (op == Code::Pop) {
                    state.pop();
                } else if (op == Code::Ldarg || op == Code::Ldstr || op == Code::Ldsfld) {
                    state.stack.push_back({});
                } else if ((op >= Code::StelemI && op <= Code::StelemRef) || op == Code::Stelem) {
                    state.drop(3);
                } else if (op == Code::Newobj) {
                    const auto& ctor = table.method(table.bind_method(method, n));
                    if (ctor.vararg || (ctor.flags & 0x10)) return {};
                    charge(work, ctor.parameters.size(), def, ins.il_offset);
                    state.drop(ctor.parameters.size());
                    state.stack.push_back({});
                } else if (op != Code::Nop) {
                    state.stack.clear();
                }
                if (state.stack.size() > max_stack) return {};
            }
        }
        return returned && returned->element_type ? *returned : Fact{};
    }
};

}  // namespace novaclr::prepare::detail

#endif
