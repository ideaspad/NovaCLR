#ifndef NOVACLR_PREPARE_PLAN_GRAPH_H
#define NOVACLR_PREPARE_PLAN_GRAPH_H

#include "prepare/call_plan.h"
#include "prepare/obligations.h"

#include "base/kernel.h"
#include "types/dispatch_map.h"
#include "types/relation_index.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace novaclr::prepare::detail {

using types::Definition;
using types::FieldId;
using types::MethodId;
using types::TypeId;
using Index = std::uint32_t;

[[noreturn]] inline void reject(Error code, const char* reason) {
    throw Failure{code, reason};
}

inline void consume(Index& remaining, const char* reason) {
    if (!remaining) {
        reject(Error::LimitExceeded, reason);
    }
    --remaining;
}

inline void consume_amount(Index& remaining, std::size_t amount, const char* reason) {
    if (amount > remaining) {
        reject(Error::LimitExceeded, reason);
    }
    remaining -= static_cast<Index>(amount);
}

// A formal belongs to the declaring method definition, in either its class
// (VAR) or method (MVAR) argument list. A concrete substitution contributes
// no edge. A permutation of formals alone cannot expand an instance.
using Formal = std::tuple<Index, Index, Index, Index>;

enum class RankChange : std::uint8_t { Unknown, Equal, Decreasing };

// Rank is always declared argument zero, excluding this. Do not pick a
// different slot based on a favorable value or an instantiated generic.
inline RankChange rank_change(const types::InstantiationTable& table,
                              const types::MethodInstance& source, const std::vector<ir::Fact>& incoming,
                              const types::MethodInstance& target, const std::vector<ir::Fact>& outgoing) {
    const auto rank = [&](const types::MethodInstance& method, const std::vector<ir::Fact>& facts) {
        const Index first = !(method.flags & 0x10);
        if (method.parameters.empty() || facts.size() != method.parameters.size() + first ||
            table.type(method.parameters.front()).element != 0x08) {
            return UINT32_MAX;
        }
        const auto& arg = facts[first];
        return arg.kind == ir::FactKind::I32 && arg.bits <= INT32_MAX ? arg.bits : UINT32_MAX;
    };
    const auto from = rank(source, incoming);
    const auto to = rank(target, outgoing);
    if (from == UINT32_MAX || to > from) return RankChange::Unknown;
    return to < from ? RankChange::Decreasing : RankChange::Equal;
}

class Substitutions {
public:
    Index remaining_work() const noexcept { return remaining_work_; }

    // A conservative restart discards prior facts, never prior charges.
    void limit_work(Index available) noexcept {
        if (available < remaining_work_) remaining_work_ = available;
    }

    void record(Definition source, const types::SymbolicCall& call,
                RankChange change = RankChange::Unknown) {
        arguments(source, call.definition, 0x13, call.owner_arguments, change);
        arguments(source, call.definition, 0x1e, call.method_arguments, change);
    }

private:
    using Step = std::tuple<Formal, bool, RankChange>;
    std::map<Formal, std::set<Step>> graph_;
    Index remaining_work_ = 1u << 20;

    void arguments(Definition source, Definition target, Index list,
                   const std::vector<metadata::TypeSignature>& values, RankChange change) {
        for (Index i = 0; i < values.size(); ++i) {
            visit(source, {target.image, target.token, list, i}, values[i], false, change);
        }
    }

    void visit(Definition source, Formal target, const metadata::TypeSignature& value,
               bool embedded, RankChange change) {
        consume(remaining_work_, "Generic substitution analysis limit exceeded");
        if (value.element == 0x13 || value.element == 0x1e) {
            const Formal from{source.image, source.token, value.element, value.index};
            if (graph_[from].emplace(target, embedded, change).second) {
                check_cycle(from, target, embedded, change);
            }
        }
        // The signature parser already limits nesting.
        for (const auto& child : value.children) {
            visit(source, target, child, true, change);
        }
    }

    static RankChange compose(RankChange left, RankChange right) {
        if (left == RankChange::Unknown || right == RankChange::Unknown) return RankChange::Unknown;
        return left == RankChange::Equal ? right : left;
    }

    // Every growing cycle must descend in a well-founded domain. Preserve
    // all parallel edges, including weaker revisits. A non-growing loop may
    // reset the rank, so walk past returns to source until states stabilize.
    void check_cycle(Formal source, Formal target, bool grows, RankChange change) {
        std::vector<Step> pending{{target, grows, change}};
        std::set<Step> visited;
        while (!pending.empty()) {
            const auto item = pending.back();
            pending.pop_back();
            const auto& [slot, embedded, progress] = item;
            if (slot == source && embedded && progress != RankChange::Decreasing) {
                reject(Error::Unsupported, "Expanding recursion requires a guarded call");
            }
            if (!visited.insert(item).second) {
                continue;
            }
            const auto next = graph_.find(slot);
            if (next != graph_.end()) {
                for (const auto& [other, expands, rank] : next->second) {
                    consume(remaining_work_, "Generic cycle analysis limit exceeded");
                    pending.emplace_back(other, embedded || expands, compose(progress, rank));
                }
            }
        }
    }
};

// Lexical nesting and assembly identity alone never grant family access.
// The typed planner also has to prove ancestry and constrain the receiver.
inline void check_access(const types::BindingScope& scope, Definition caller, Definition owner,
                         Index flags, bool family = false) {
    const bool same_image = caller.image == owner.image;
    std::set<Index> enclosing;
    if (same_image) {
        for (auto current = caller; current.token; current.token = scope.enclosing(current)) {
            enclosing.insert(current.token);
        }
    }
    const Index access = flags & 7u;
    if (access != 6 && !(same_image && (access == 3 || access == 5)) &&
        !(access == 1 && enclosing.count(owner.token)) && !family) {
        reject(Error::Unsupported, "Member access not established");
    }
    const auto& tables = scope.image(owner.image).tables();
    while (owner.token) {
        const auto visibility = tables.column(owner.token, 0) & 7u;
        const auto parent = scope.enclosing(owner);
        const bool visible = visibility == 1 || visibility == 2 ||
            (same_image && (visibility == 0 || visibility == 5 || visibility == 7)) ||
            (visibility == 3 && enclosing.count(parent));
        if (!visible) {
            reject(Error::Unsupported, "Declaring type access not established");
        }
        owner.token = parent;
    }
}

// A relation key denotes a parameter of one method, never a caller stack
// slot. Re-establish equalities from exact values at this *one* call before
// the join, so different lengths can retain an equality but not its value.
// Also canonically rebase incoming order_key chains to callee-local 1..m so
// multi-caller joins agree across callers and drop on conflicting edges.
template<class Element, class ArrayBase>
void rebase_lengths(std::vector<ir::Fact>& facts, Element element, ArrayBase is_array_base) {
    for (auto& fact : facts) {
        fact.length_key = 0;
        if (fact.kind == ir::FactKind::NativeLength) fact = {};
    }
    if (facts.size() > 16) {
        for (auto& fact : facts) {
            fact.order_key = 0;
            if (fact.kind == ir::FactKind::NonNull) fact.bits = 0;
        }
        return;
    }
    const auto eligible_order = [&](const ir::Fact& fact, Index el, bool array_base) {
        if (!fact.order_key) return false;
        switch (fact.kind) {
        case ir::FactKind::NonNull:
            return (el == 0x0eu || el == 0x10u || el == 0x12u || el == 0x1cu || el == 0x1du) &&
                   (fact.bits != 0 || el == 0x1du || el == 0x0eu || array_base);
        case ir::FactKind::Array:
            return (el == 0x1du || array_base) && fact.bits <= INT32_MAX;
        case ir::FactKind::StringLiteral:
            return el == 0x0eu && fact.bits <= INT32_MAX;
        case ir::FactKind::I32:
        case ir::FactKind::I32AtLeast:
            return el == 0x08u || el == 0x09u;
        case ir::FactKind::BelowUnsigned:
            return (el == 0x08u || el == 0x09u) && fact.bits != 0;
        default:
            return false;
        }
    };
    Index keys[16]{};
    Index key_count = 0;
    Index eligible_slots = 0;
    bool keep[16]{};
    for (Index i = 0; i < facts.size(); ++i) {
        if (eligible_order(facts[i], element(i), is_array_base(i))) {
            keep[i] = true;
            ++eligible_slots;
            keys[key_count++] = facts[i].order_key;
        }
    }
    if (eligible_slots < 2) {
        for (auto& fact : facts) {
            fact.order_key = 0;
            if (fact.kind == ir::FactKind::NonNull) fact.bits = 0;
        }
    } else {
        std::sort(keys, keys + key_count);
        const auto end = std::unique(keys, keys + key_count);
        for (Index i = 0; i < facts.size(); ++i) {
            auto& fact = facts[i];
            if (!keep[i]) {
                fact.order_key = 0;
            } else {
                const auto pos = std::lower_bound(keys, end, fact.order_key);
                fact.order_key = static_cast<Index>((pos - keys) + 1);
            }
            if (fact.kind == ir::FactKind::NonNull && !fact.order_key) fact.bits = 0;
        }
    }
    for (Index i = 0; i < facts.size(); ++i) {
        auto& array = facts[i];
        if (array.kind != ir::FactKind::Array || array.bits > INT32_MAX || element(i) != 0x1d) continue;
        for (Index j = 0; j < facts.size(); ++j) {
            auto& count = facts[j];
            if (count.kind == ir::FactKind::I32 && !count.length_key && count.bits == array.bits &&
                element(j) == 0x08) {
                array.length_key = count.length_key = i + 1;
            }
        }
    }
}

template<class Element>
void rebase_lengths(std::vector<ir::Fact>& facts, Element element) {
    rebase_lengths(facts, element, [](Index) { return false; });
}

class PlanGraph {
public:
    PlanGraph(types::InstantiationTable& table, PlanLimits limits)
        : table_(table), scope_(table.scope()), left_(limits) {}

    // Keep the graph private until its planner has checked all late edges.
    // A failed proof discards this instance without exporting a partial plan.
    template<class Verify>
    void build(MethodId entry, Verify verify, ValidateService validate_service = nullptr,
               std::vector<ir::Fact> entry_inputs = {}) {
        plan_.entry = entry;
        // A zero-node budget fails before the method loop. Preserve the
        // closed root identity without fabricating an instruction offset.
        try {
            enqueue(entry, std::move(entry_inputs));
        } catch (Failure& failure) {
            annotate(failure, entry);
            throw;
        }
        // Revisit an instance only when an additional caller invalidates
        // a prior assumption. Replace its private result in discovery order.
        for (std::size_t i = 0; i < queue_.size(); ++i) {
            current_ = queue_[i];
            pending_.erase(current_);
            const auto& method = table_.method(current_);
            try {
                charge_review(remaining_work_);
                reset_writes();
                include_type(method.owner);
                auto checked = verify(method);
                validate_writes(checked);
                consume_amount(remaining_work_, checked.instructions.size(),
                               "Plan verification work limit exceeded");
                const auto [where, first] = positions_.emplace(current_, plan_.methods.size());
                if (first) {
                    consume_amount(left_.instructions, checked.instructions.size(),
                                   "Plan instruction limit exceeded");
                    plan_.methods.push_back({current_, method.owner, method.definition,
                                             std::move(checked)});
                } else {
                    const auto prior = plan_.methods[where->second].checked.instructions.size();
                    if (checked.instructions.size() > prior) {
                        consume_amount(left_.instructions, checked.instructions.size() - prior,
                                       "Plan instruction limit exceeded");
                    } else {
                        const auto freed = prior - checked.instructions.size();
                        left_.instructions = freed > UINT32_MAX - left_.instructions
                            ? UINT32_MAX
                            : left_.instructions + static_cast<Index>(freed);
                    }
                    plan_.methods[where->second].checked = std::move(checked);
                }
            } catch (Failure& failure) {
                annotate(failure, current_);
                throw;
            }
        }
        try {
            validate_obligations(table_, plan_, remaining_work_, validate_service);
        } catch (Failure& failure) {
            if (!failure.token) annotate(failure, entry);
            throw;
        }
    }

protected:
    types::InstantiationTable& table_;
    const types::BindingScope& scope_;
    PlanLimits left_;
    CallPlan plan_{};
    MethodId current_ = 0;
    std::vector<MethodId> queue_;
    std::map<MethodId, std::vector<ir::Fact>> inputs_;
    std::map<MethodId, Index> input_merges_;
    std::map<MethodId, std::size_t> positions_;
    std::set<MethodId> pending_;
    Index remaining_work_ = 1u << 24;
    std::map<TypeId, std::size_t> types_;
    std::set<std::pair<Index, Index>> missing_;
    std::set<TypeId> required_initializers_;
    std::set<FieldId> fields_;
    Substitutions substitutions_;

    void annotate(Failure& failure, MethodId id) const {
        const auto source = table_.method(id).definition;
        if (!failure.token) failure.token = source.token;
        if (failure.image_index == unknown_offset) failure.image_index = source.image;
    }

    // Summary reads live in this single build only. The verifier may ask
    // about the same location in both its declaration and executable passes.
    // A declaration-only read must never enqueue the target's body.
    struct Writer {
        MethodId target;
        std::set<Index> arguments;
    };
    std::map<MethodId, std::map<Index, Writer>> writers_;
    std::map<MethodId, std::set<MethodId>> readers_;

    void record_write(Index offset, MethodId target, Index argument = unknown_offset) {
        charge_review(remaining_work_);
        const auto [where, first] = writers_[current_].try_emplace(offset, Writer{target, {}});
        if (!first && where->second.target != target) {
            unresolved(table_, current_, offset, "Conflicting writer targets");
        }
        if (argument != unknown_offset) where->second.arguments.insert(argument);
        readers_[target].insert(current_);
    }

    // Existing dataflow already sends weaker *inputs* to callees. Effects
    // are consumed in the other direction. Iterate rather than recursing on
    // the native stack, and do not charge published capacity on revisits.
    void invalidate_dependents(MethodId target) {
        if (!readers_.count(target)) return;
        std::set<MethodId> seen{target};
        std::vector<MethodId> work{target};
        while (!work.empty()) {
            const auto next = readers_.find(work.back());
            work.pop_back();
            if (next == readers_.end()) continue;
            for (const auto caller : next->second) {
                charge_review(remaining_work_);
                if (pending_.insert(caller).second) queue_.push_back(caller);
                if (seen.insert(caller).second) work.push_back(caller);
            }
        }
    }

    void reset_writes() {
        const auto prior = writers_.find(current_);
        if (prior == writers_.end()) return;
        for (const auto& [offset, writer] : prior->second) {
            charge_review(remaining_work_);
            readers_[writer.target].erase(current_);
        }
        writers_.erase(prior);
    }

    bool fixed_instance_call(const ir::ManagedBinding& binding) const {
        if (!binding.symbol || binding.owner.kind != ir::Kind::Ref || binding.service ||
            binding.host_callback || binding.delegate || binding.constrained_type ||
            binding.constructor || binding.function || binding.argument_frame ||
            binding.returns_typed_reference || binding.vararg_start != UINT32_MAX ||
            binding.transfer != ir::CallTransfer::Normal) {
            return false;
        }
        return table_.fixed_reference_method(binding.symbol);
    }

    // Only a direct value-type constructor can consume a write proof for
    // its implicit receiver. This checks identity, not definite assignment.
    bool fixed_value_constructor(const ir::ManagedBinding& binding) const {
        if (!binding.symbol || !binding.constructor || binding.owner.kind != ir::Kind::Value ||
            binding.owner.readonly_byref || binding.value.kind != ir::Kind::Void ||
            binding.service || binding.host_callback || binding.delegate || binding.constrained_type ||
            binding.function || binding.argument_frame || binding.returns_typed_reference ||
            binding.vararg_start != UINT32_MAX || binding.transfer != ir::CallTransfer::Normal) {
            return false;
        }
        const auto& target = table_.method(binding.symbol);
        if ((target.flags & 0x3c50u) != 0x1800u || target.vararg || !target.arguments.empty() ||
            target.owner != binding.owner.type || target.parameters.size() != binding.parameters.size() ||
            table_.type(target.result).element != 0x01 || !table_.is_value_type(target.owner)) {
            return false;
        }
        const auto method = target.definition;
        return scope_.image(method.image).method(method.token).name == ".ctor";
    }

    void validate_writes(const ir::CheckedMethod& checked) {
        const auto observed = writers_.find(current_);
        if (observed == writers_.end()) return;
        std::set<Index> verified_offsets;
        for (const auto& ins : checked.instructions) {
            charge_review(remaining_work_);
            const auto proof = observed->second.find(ins.il_offset);
            if (proof == observed->second.end()) continue;
            if (!verified_offsets.insert(ins.il_offset).second) {
                unresolved(table_, current_, ins.il_offset, "Duplicate writer call location");
            }
            if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) {
                unresolved(table_, current_, ins.il_offset, "Writer lost its direct call");
            }
            const auto& site = checked.sites[ins.y];
            const auto& binding = site.binding;
            const auto& target = table_.method(proof->second.target);
            const bool fixed_virtual = site.op == ir::ManagedOp::CallVirt && fixed_instance_call(binding);
            if ((site.op != ir::ManagedOp::Call && !fixed_virtual) || binding.symbol != proof->second.target ||
                site.il_offset != ins.il_offset || binding.service || binding.host_callback ||
                binding.delegate || binding.constrained_type ||
                binding.transfer != ir::CallTransfer::Normal || binding.vararg_start != UINT32_MAX) {
                unresolved(table_, current_, ins.il_offset, "Writer target changed");
            }
            const Index receiver = binding.owner.kind != ir::Kind::Void;
            for (const auto index : proof->second.arguments) {
                charge_review(remaining_work_);
                if (receiver && index == 0 && site.op == ir::ManagedOp::Call &&
                    site.count == target.parameters.size() + 1 &&
                    !(target.flags & 0x10) &&
                    (fixed_value_constructor(binding) ||
                     (!binding.constructor && !binding.owner.readonly_byref &&
                      !binding.readonly_receiver && binding.owner.type == target.owner &&
                      table_.is_value_type(target.owner) &&
                      (binding.owner.kind == ir::Kind::Value ||
                       binding.owner.kind == ir::Kind::I32 ||
                       binding.owner.kind == ir::Kind::I64 ||
                       binding.owner.kind == ir::Kind::NativeInt ||
                       binding.owner.kind == ir::Kind::F32 ||
                       binding.owner.kind == ir::Kind::F64)))) {
                    continue;
                }
                if (index < receiver || index >= site.count ||
                    receiver != !(target.flags & 0x10) ||
                    index - receiver >= binding.parameters.size() ||
                    index - receiver >= target.parameters.size()) {
                    unresolved(table_, current_, ins.il_offset, "Writer parameter changed");
                }
                const auto& formal = table_.type(target.parameters[index - receiver]);
                const auto actual = binding.parameters[index - receiver];
                if (formal.element != 0x10 || formal.arguments.size() != 1 ||
                    actual.kind != ir::Kind::ByRef || actual.readonly_byref ||
                    actual.type != formal.arguments[0]) {
                    unresolved(table_, current_, ins.il_offset, "Writer lost its mutable referent");
                }
            }
        }
        if (verified_offsets.size() != observed->second.size()) {
            unresolved(table_, current_, unknown_offset, "Writer lost its verified call site");
        }
    }

    bool thread_static(FieldId id) {
        const auto& rows = table_.relations(table_.field(id).definition.image);
        return thread_static_from_rows(table_, id, rows);
    }

    void enqueue(MethodId id, std::vector<ir::Fact> inputs = {}) {
        charge_review(remaining_work_);
        if (!inputs.empty()) {
            const auto& target = table_.method(id);
            const Index receiver = !(target.flags & 0x10);
            consume_amount(remaining_work_, inputs.size(), "Call input analysis limit exceeded");
            const auto core = table_.scope().core_library();
            const auto array_def = core ? table_.scope().find_type(*core, "System", "Array")
                                        : types::Definition{};
            const auto is_array_base = [&](TypeId t) {
                if (!array_def.token || !t) return false;
                const auto& info = table_.type(t);
                return !info.element && info.definition == array_def;
            };
            rebase_lengths(inputs, [&](Index index) -> Index {
                if (inputs.size() != target.parameters.size() + receiver) return 0;
                if (index < receiver) {
                    if (table_.is_value_type(target.owner)) return 0x10u;
                    const auto el = table_.type(target.owner).element;
                    return el ? el : 0x12u;
                }
                const auto t = target.parameters[index - receiver];
                const auto el = table_.type(t).element;
                return el ? el : (table_.is_value_type(t) ? 0x11u : 0x12u);
            }, [&](Index index) -> bool {
                if (inputs.size() != target.parameters.size() + receiver) return false;
                if (index < receiver) {
                    return !table_.is_value_type(target.owner) && is_array_base(target.owner);
                }
                return is_array_base(target.parameters[index - receiver]);
            });
        }
        auto [position, first] = inputs_.try_emplace(id, std::move(inputs));
        if (first) {
            consume(left_.methods, "Plan method limit exceeded");
        } else {
            // Empty denotes an unrestricted entry. Facts from unrelated
            // caller edges never get combined into a stronger assumption.
            auto& previous = position->second;
            if (previous.empty()) {
                return;
            }
            if (inputs.empty()) {
                previous.clear();
            } else {
                if (previous.size() != inputs.size()) {
                    reject(Error::InternalError, "Conflicting call fact arity");
                }
                const auto before = previous;
                if (!ir::meet_facts(previous, inputs)) {
                    return;
                }
                auto& merges = input_merges_[id];
                if (merges < UINT32_MAX) {
                    ++merges;
                }
                if (merges > 16u) {
                    for (std::size_t i = 0; i < previous.size(); ++i) {
                        previous[i] = ir::widen_fact(before[i], previous[i]);
                    }
                }
            }
            invalidate_dependents(id);
        }
        if (pending_.insert(id).second) {
            queue_.push_back(id);
        }
    }

    void add_type(TypeId id) {
        charge_review(remaining_work_);
        const auto owner = table_.type(id).definition;
        const auto& image = scope_.image(owner.image);
        if (image.is_reference_assembly()) {
            reject(Error::Unsupported, "Reference assembly has no executable definitions");
        }
        // The integer-only path requires no base storage or virtual slots.
        // Validate every available link and retain unresolved external ends.
        const auto base = scope_.validate_static_bases(owner);
        if (base && missing_.emplace(base->image, base->type_ref).second) {
            plan_.missing_bases.push_back(*base);
        }
        const auto module = table_.module_type(owner.image);
        if (module != id) {
            include_type(module);
        }
        const auto flags = image.tables().column(owner.token, 0);
        types_.emplace(id, plan_.types.size());
        plan_.types.push_back({id, module == id ? 0 : module, table_.initializer(id),
                               module != id && (flags & 0x100000u) != 0});
    }

    void record_initializer_edge(TypeId id, MethodId initializer, Index member_token) {
        if (!current_) return;
        const auto& source = table_.method(current_);
        const auto& owner_args = table_.type(id).arguments;
        if (owner_args.empty() ||
            (source.arguments.empty() && table_.type(source.owner).arguments.empty())) {
            return;
        }
        const auto init_def = table_.method(initializer).definition;
        if (!member_token) {
            if (id != source.owner || current_ == initializer) return;
            types::SymbolicCall call{init_def, {}, {}};
            call.owner_arguments.reserve(owner_args.size());
            for (Index i = 0; i < owner_args.size(); ++i) {
                metadata::TypeSignature var;
                var.element = 0x13;
                var.index = i;
                call.owner_arguments.push_back(std::move(var));
            }
            substitutions_.record(source.definition, call, RankChange::Unknown);
            return;
        }
        const auto& rows = scope_.image(source.definition.image).tables();
        if ((member_token >> 24) == 0x0au) {
            const auto parent = rows.column(member_token, 0);
            if ((parent & 7u) == 4u) {
                const auto spec = 0x1b000000u | (parent >> 3);
                const auto sig = metadata::parse_signature(
                    rows.blob(rows.column(spec, 0)), metadata::SignatureKind::TypeSpec);
                if (sig.return_type.element == 0x15 &&
                    sig.return_type.children.size() == owner_args.size()) {
                    substitutions_.record(source.definition,
                                          {init_def, sig.return_type.children, {}}, RankChange::Unknown);
                }
                return;
            }
        }
        if (id == source.owner && current_ != initializer) {
            record_initializer_edge(id, initializer, 0);
        }
    }

    void include_type(TypeId id, bool field_access = false, Index member_token = 0) {
        if (!types_.count(id)) {
            add_type(id);
        }
        const auto& type = plan_.types[types_.at(id)];
        // The declaration must agree across plans. Only the field trigger
        // adds the body of a BeforeFieldInit initializer to this region.
        if (type.initializer && (!type.before_field_init || field_access)) {
            record_initializer_edge(id, type.initializer, member_token);
            if (required_initializers_.insert(id).second) {
                consume(left_.edges, "Plan initializer edge limit exceeded");
                enqueue(type.initializer);
            }
        }
    }

    // A generic virtual slot preserves method arguments. Class arguments
    // follow the proved permutation of their declaration's formal slots,
    // even when the current closed arguments happen to compare equal.
    void register_virtual(const VirtualEdge& edge, Index token) {
        const auto& target = table_.method(edge.target.method);
        const auto& declaration = table_.method(edge.declaration);
        if (target.arguments.empty() && declaration.arguments.empty()) return;
        const auto& source = table_.method(edge.caller);
        if (types::is_szarray_helper_dispatch(table_, edge.declaration, edge.target.method)) {
            const auto& decl_args = table_.type(declaration.owner).arguments;
            if (!token || !declaration.arguments.empty() || target.arguments.size() != 1 ||
                !table_.type(target.owner).arguments.empty() || decl_args != target.arguments) {
                unresolved(table_, edge.caller, edge.il_offset, "Unproven virtual argument mapping");
            }
            if (source.arguments.empty() && table_.type(source.owner).arguments.empty()) return;
            auto substitution = table_.symbolic_call(source.definition, token);
            if (substitution.definition != declaration.definition ||
                substitution.owner_arguments.size() != 1 ||
                !substitution.method_arguments.empty()) {
                unresolved(table_, edge.caller, edge.il_offset, "Inconsistent virtual method arguments");
            }
            substitution.method_arguments = std::move(substitution.owner_arguments);
            substitution.owner_arguments.clear();
            substitution.definition = target.definition;
            substitutions_.record(source.definition, substitution);
            return;
        }
        if (!token || target.arguments != declaration.arguments) {
            unresolved(table_, edge.caller, edge.il_offset, "Unproven virtual argument mapping");
        }
        const auto arity = table_.type(declaration.owner).arguments.size();
        const auto target_arity = table_.type(target.owner).arguments.size();
        std::vector<Index> positions;
        if (arity || target_arity) {
            auto map = types::virtual_owner_map(table_, edge.declaration, edge.target.method, remaining_work_);
            if (!map || map->size() != target_arity || arity != target_arity) {
                unresolved(table_, edge.caller, edge.il_offset, "Unproven virtual owner substitution");
            }
            positions = std::move(*map);
        }
        if (source.arguments.empty() && table_.type(source.owner).arguments.empty()) return;
        auto substitution = table_.symbolic_call(source.definition, token);
        if (substitution.definition != declaration.definition || substitution.owner_arguments.size() != arity ||
            substitution.method_arguments.size() != target.arguments.size()) {
            unresolved(table_, edge.caller, edge.il_offset, "Inconsistent virtual method arguments");
        }
        if (!positions.empty()) {
            std::vector<metadata::TypeSignature> reordered;
            std::vector<bool> used(arity);
            reordered.reserve(positions.size());
            for (const auto position : positions) {
                charge_review(remaining_work_);
                if (position >= arity || used[position]) {
                    unresolved(table_, edge.caller, edge.il_offset, "Invalid virtual argument position");
                }
                used[position] = true;
                reordered.push_back(std::move(substitution.owner_arguments[position]));
            }
            substitution.owner_arguments = std::move(reordered);
        }
        substitution.definition = target.definition;
        substitutions_.record(source.definition, substitution);
    }

    void add_call(MethodId id, Index token, const std::vector<ir::Fact>& inputs = {},
                  MethodId origin = 0) {
        const auto& source = table_.method(origin ? origin : current_);
        const auto& target = table_.method(id);
        if (!source.arguments.empty() || !table_.type(source.owner).arguments.empty()) {
            const auto symbolic = table_.symbolic_call(source.definition, token);
            if (symbolic.definition != target.definition) {
                reject(Error::InternalError, "Inconsistent symbolic method target");
            }
            const auto change = origin ? RankChange::Unknown
                : rank_change(table_, source, inputs_.at(current_), target, inputs);
            substitutions_.record(source.definition, symbolic, change);
        }
        enqueue(id, inputs);
    }
};

}  // namespace novaclr::prepare::detail

#endif
