#include "dispatch_plan.h"

#include "base/kernel.h"
#include "bcl/net10/platform_sync_services.h"
#include "bcl/net10/resource_services.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "types/assignability.h"

#include <array>

namespace novaclr::prepare {
namespace {

using types::MethodId;
using types::TypeId;

bool sealed_reference(types::InstantiationTable& table, TypeId type) {
    if (!type) return false;
    const auto def = table.type(type).definition;
    if (!def.token) return false;
    const auto flags = table.scope().image(def.image).tables().column(def.token, 0);
    return (flags & 0x1a0) == 0x100 && !table.is_value_type(type);
}

bool is_reference_type(const types::InstantiationTable& table, TypeId id) {
    if (!id) return false;
    const auto& type = table.type(id);
    if (type.open_definition) return false;
    switch (type.element) {
    case 0x0e: case 0x1c: case 0x1d: return true;
    case 0x00: return !table.is_value_type(id);
    default: return false;
    }
}

void collect_value_ref_bounds(types::InstantiationTable& table, TypeId id,
                              std::vector<TypeId>& bounds, std::set<TypeId>& visited, unsigned depth) {
    if (!id || depth >= 64 || !visited.insert(id).second) return;
    const auto& type = table.type(id);
    if (type.element || type.open_definition || !table.is_value_type(id)) return;
    const auto core = table.scope().core_library();
    if (core && table.base_type(id) == table.core_type("Enum")) return;
    for (const auto field_id : table.instance_fields(id)) {
        const auto value = table.field(field_id).value;
        if (is_reference_type(table, value)) {
            bounds.push_back(value);
        } else if (table.is_value_type(value)) {
            collect_value_ref_bounds(table, value, bounds, visited, depth + 1);
        }
    }
}

bool has_reference_fields(types::InstantiationTable& table, TypeId id) {
    if (!id) return false;
    const auto& type = table.type(id);
    if (type.element == 0x0e) return false;
    if (type.element == 0x1d) {
        if (type.arguments.size() != 1) return true;
        const auto elem = type.arguments.front();
        if (is_reference_type(table, elem)) return true;
        std::vector<TypeId> bounds;
        std::set<TypeId> visited;
        collect_value_ref_bounds(table, elem, bounds, visited, 0);
        return !bounds.empty();
    }
    if (type.element || type.open_definition) return false;
    std::set<TypeId> seen;
    for (auto current = id; current && seen.size() < 64; current = table.base_type(current)) {
        if (!seen.insert(current).second) return true;
        for (const auto field_id : table.instance_fields(current)) {
            const auto value = table.field(field_id).value;
            if (is_reference_type(table, value)) return true;
            if (table.is_value_type(value)) {
                std::vector<TypeId> bounds;
                std::set<TypeId> visited;
                collect_value_ref_bounds(table, value, bounds, visited, 0);
                if (!bounds.empty()) return true;
            }
        }
    }
    return false;
}

TypeId exact_receiver(types::InstantiationTable& table, const std::vector<ir::Fact>& inputs) {
    if (inputs.empty()) {
        return 0;
    }
    const auto& first = inputs.front();
    if ((first.kind == ir::FactKind::Type || first.kind == ir::FactKind::MaybeType) &&
        table.scope().core_library()) {
        return table.core_type("RuntimeType");
    }
    if (first.kind == ir::FactKind::StringLiteral || first.kind == ir::FactKind::NonEmptyString) {
        return table.primitive(0x0e);
    }
    if (first.element_type && (first.kind == ir::FactKind::Array || first.kind == ir::FactKind::MaybeArray ||
                               first.kind == ir::FactKind::NonNull)) {
        return table.szarray(first.element_type);
    }
    return first.kind == ir::FactKind::Fresh || first.kind == ir::FactKind::NonNull ||
           first.kind == ir::FactKind::MaybeReference
        ? first.object_type : 0;
}

TypeId construction(types::InstantiationTable& table, MethodId method, const il::Decoded& value) {
    using il::Code;
    if (value.code == Code::Newarr) return table.szarray(table.bind_type(method, value.operand));
    if (value.code == Code::Ldstr) return table.primitive(0x0e);
    if (value.code != Code::Newobj) return 0;
    const auto owner = table.method(table.bind_method(method, value.operand)).owner;
    return table.is_value_type(owner) ? 0 : owner;
}

// Every non-null return must have the same exact type. A branch to ret
// could bypass the preceding producer, so such a join remains unknown.
// Ordinary call validation, including cold instructions, is still required.
constexpr std::size_t source_limit = 128;

TypeId returned_type(types::InstantiationTable& table, MethodId method, const std::vector<il::Decoded>& code) {
    using il::Code;
    std::array<bool, source_limit> targets{};
    for (const auto& ins : code) {
        if (!ins.prefixes.empty() || ins.code == Code::Jmp || ins.code == Code::Leave) return 0;
        if (ins.code >= Code::Br && ins.code <= Code::BltUn) {
            if (ins.operand >= targets.size()) return 0;
            targets[ins.operand] = true;
        }
        for (const auto target : ins.targets) {
            if (target >= targets.size()) return 0;
            targets[target] = true;
        }
    }
    TypeId exact = 0;
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i].code != Code::Ret) continue;
        if (!i || targets[code[i].il_offset]) return 0;
        if (code[i - 1].code == Code::Ldnull) continue;
        const auto type = construction(table, method, code[i - 1]);
        if (!type || (exact && exact != type)) return 0;
        exact = type;
    }
    return exact;
}

// A unique initializer may instead store it into its own initonly field.
// Reentrant initialization can still observe null. This is a type constraint
// only, never permission to skip initialization, a call, or a null check.
TypeId produced_type(types::InstantiationTable& table, MethodId method, types::FieldId field) {
    using il::Code;
    if (!method) return 0;
    const auto& target = table.method(method);
    const auto def = target.definition;
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || (info.flags & 0x2440u) || (field && !(info.flags & 0x10)) || (info.impl_flags & 0x1027u) ||
        bcl::net10::classify_service(table.scope(), def) != bcl::net10::Service::Managed) {
        return 0;
    }
    const auto body = image.body(def.token);
    if (body.has_eh || body.il.size > source_limit) return 0;
    const auto code = il::decode(body.il);
    if (!field) return returned_type(table, method, code);
    if (code.size() < 3 || code.back().code != Code::Ret) return 0;
    const auto origin = code.size() - 3;
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (!code[i].prefixes.empty()) return 0;
        if (i >= origin) continue;
        switch (code[i].code) {
        case Code::Ldarg: case Code::Ldnull: case Code::Ldstr: case Code::Nop:
        case Code::LdcI4: case Code::LdcI8: case Code::LdcR4: case Code::LdcR8:
            break;
        default: return 0;
        }
    }
    if (code[origin + 1].code != Code::Stsfld || table.bind_field(method, code[origin + 1].operand) != field) {
        return 0;
    }
    return construction(table, method, code[origin]);
}

// Follow only copies inside a single checked block. A branch, a write through
// an address, or another call between producer and use loses this evidence.
TypeId receiver_source(types::InstantiationTable& table, const ir::CheckedMethod& checked,
                       std::size_t begin, std::size_t pc, std::uint32_t slot) {
    using ir::ManagedOp;
    for (unsigned left = 8; left && pc > begin; --left) {
        const auto& ins = checked.instructions[--pc];
        if (ins.op == ir::Op::Move) {
            if (ins.x == slot) slot = ins.y;
            continue;
        }
        if (ins.op == ir::Op::ConstI32 && ins.x != slot) continue;
        if (ins.op != ir::Op::Managed) return 0;
        const auto& site = checked.sites.at(ins.y);
        if (site.op == ManagedOp::Null && site.destination != slot) continue;
        if (site.op == ManagedOp::Copy) {
            if (site.destination == slot) slot = site.source;
            continue;
        }
        const auto& binding = site.binding;
        if (site.destination != slot || site.result.kind != ir::Kind::Ref || !binding.symbol ||
            binding.service || binding.host_callback) return 0;
        if ((site.op == ManagedOp::Call || site.op == ManagedOp::CallVirt) &&
            (binding.owner.kind == ir::Kind::Void || binding.owner.kind == ir::Kind::Ref) &&
            !binding.constrained_type && !binding.constructor) {
            return produced_type(table, binding.symbol, 0);
        }
        if (site.op == ManagedOp::LoadStatic) {
            const auto& field = table.field(binding.symbol);
            if ((field.flags & 0x30) == 0x30) {
                return produced_type(table, table.initializer(field.owner), binding.symbol);
            }
        }
        return 0;
    }
    return 0;
}

// If the same basic block unconditionally overwrote this exact static field
// before reading it, with no intervening call or indirect store, this load
// cannot observe a value left behind by an earlier invocation.
bool overwritten_static(const ir::CheckedMethod& checked, std::size_t begin, std::size_t pc,
                        types::FieldId field) {
    if (!field) return false;
    for (std::size_t i = pc; i > begin;) {
        const auto& ins = checked.instructions[--i];
        if (ins.op != ir::Op::Managed) continue;
        const auto& site = checked.sites.at(ins.y);
        if (site.op == ir::ManagedOp::StoreStatic && site.binding.symbol == field) {
            return true;
        }
        if (site.op == ir::ManagedOp::Call || site.op == ir::ManagedOp::CallVirt ||
            site.op == ir::ManagedOp::InvokeDelegate || site.op == ir::ManagedOp::StoreIndirect) {
            return false;
        }
    }
    return false;
}

// Preparation can revisit a method with less precise entry assumptions.
// Never strengthen a previously published candidate from only one caller.
bool weaken(std::vector<ir::Fact>& previous, const std::vector<ir::Fact>& inputs) {
    if (previous.empty()) {
        return false;
    }
    if (inputs.empty()) {
        previous.clear();
        return true;
    }
    if (previous.size() != inputs.size()) {
        throw Failure{Error::InternalError, "Conflicting virtual fact arity"};
    }
    return ir::meet_facts(previous, inputs);
}

TypeId allocation(types::InstantiationTable& table, const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    switch (site.op) {
    case ir::ManagedOp::Call:
        if (binding.argument_frame && binding.service &&
            site.result == ir::ValueType{ir::Kind::Value, table.core_type("RuntimeTypeHandle")}) {
            return table.core_type("RuntimeType");
        }
        if (binding.service == static_cast<std::uint32_t>(bcl::net10::Service::AllocateNewArray) &&
            binding.parameters.size() == 4 && binding.parameters[3].kind == ir::Kind::ByRef) {
            return binding.parameters[3].type;
        }
        if (bcl::net10::is_resource_service_tag(binding.service)) {
            return bcl::net10::resource_service_allocation_type(table, binding.service);
        }
        return binding.service == static_cast<std::uint32_t>(bcl::net10::Service::GetAssemblyIfExists) ||
               binding.service == static_cast<std::uint32_t>(bcl::net10::Service::ResolveRuntimeType)
            ? binding.value.type : 0;
    case ir::ManagedOp::RefAnyType:
    case ir::ManagedOp::TypeToken:
        return table.core_type("RuntimeType");
    case ir::ManagedOp::NewObject:
    case ir::ManagedOp::NewDelegate:
        return binding.owner.kind == ir::Kind::Ref ? binding.owner.type : 0;
    case ir::ManagedOp::Box:
        // A nonempty Nullable<T> materializes T, never Nullable<T>.
        return table.is_value_type(binding.symbol) ? site.result.type : 0;
    case ir::ManagedOp::NewArray:
        return binding.owner.type;
    case ir::ManagedOp::LoadString:
        // Interning produces a concrete managed reference without newobj.
        return binding.value.type;
    case ir::ManagedOp::LoadStatic:
    case ir::ManagedOp::StaticAddress:
        // A sealed field type is exact whenever the value is non-null. A
        // declaration of interface or base type cannot establish identity.
        if (binding.value.kind == ir::Kind::Ref && sealed_reference(table, binding.value.type)) {
            return binding.value.type;
        }
        return 0;
    default:
        return 0;
    }
}

}  // namespace

types::DispatchTarget DispatchPlan::select(MethodId caller, std::uint32_t il_offset,
                                           MethodId declaration, TypeId receiver) const {
    const auto it = targets_.find({caller, il_offset, declaration, receiver});
    if (it == targets_.end()) {
        const auto source = callers_.find(caller);
        Failure failure{Error::Unsupported, "Unprepared virtual receiver", unknown_offset, il_offset};
        if (source != callers_.end()) {
            failure.token = source->second.token;
            failure.image_index = source->second.image;
        }
        throw failure;
    }
    return it->second;
}

void DispatchPlan::include_delegate(TypeId owner, MethodId target) {
    if (!owner || !target) {
        throw Failure{Error::InternalError, "Missing delegate edge identity"};
    }
    delegate_targets_[owner].insert(target);
}

bool DispatchPlan::has_delegate(TypeId owner, MethodId target) const noexcept {
    const auto group = delegate_targets_.find(owner);
    return group != delegate_targets_.end() && group->second.count(target);
}

bool DispatchPlan::supports_delegates(const types::DelegateTargets& known) const noexcept {
    for (const auto owner : delegate_invocations_) {
        const auto history = known.find(owner);
        if (history == known.end()) {
            continue;
        }
        const auto prepared = delegate_targets_.find(owner);
        for (const auto target : history->second) {
            if (prepared == delegate_targets_.end() || !prepared->second.count(target)) {
                return false;
            }
        }
    }
    return true;
}

void DispatchPlan::include_function(TypeId signature, MethodId target) {
    if (!signature || !target) {
        throw Failure{Error::InternalError, "Missing function target edge identity"};
    }
    function_targets_[signature].insert(target);
}

void DispatchPlan::invoke_function(TypeId signature) {
    if (!signature) {
        throw Failure{Error::InternalError, "Missing indirect call signature identity"};
    }
    function_invocations_.insert(signature);
}

bool DispatchPlan::has_function(TypeId signature, MethodId target) const noexcept {
    const auto group = function_targets_.find(signature);
    return group != function_targets_.end() && group->second.count(target);
}

bool DispatchPlan::supports_functions(const types::DelegateTargets& known) const noexcept {
    for (const auto signature : function_invocations_) {
        const auto history = known.find(signature);
        if (history == known.end()) {
            continue;
        }
        const auto prepared = function_targets_.find(signature);
        for (const auto target : history->second) {
            if (prepared == function_targets_.end() || !prepared->second.count(target)) {
                return false;
            }
        }
    }
    return true;
}

bool DispatchPlan::supports_receivers(types::InstantiationTable& table,
                                      const std::set<types::TypeId>& known) const {
    if (open_sites_.empty() || external_bounds_.empty() || known.empty()) {
        return true;
    }
    const TypeId initializer_exception = table.scope().core_library()
        ? table.core_type("TypeInitializationException") : 0;
    for (const auto receiver : known) {
        if (!receiver || observed_known_.count(receiver)) {
            continue;
        }
        bool enters = false;
        for (const auto bound : external_bounds_) {
            if (types::can_cast(table, receiver, bound)) {
                enters = true;
                break;
            }
        }
        if (!enters) {
            continue;
        }
        // A newly observed TypeInitializationException can carry an arbitrary
        // inner exception whose indirect field reads were not yet flushed.
        if (pending_initializer_exception_ && initializer_exception && receiver == initializer_exception) {
            return false;
        }
        for (const auto& site : open_sites_) {
            if (site.constraint && !types::constrained_receiver(table, receiver, site.constraint)) {
                continue;
            }
            if (!site.constraint && site.bound && !types::can_cast(table, receiver, site.bound)) {
                continue;
            }
            const auto owner = table.method(site.declaration).owner;
            if (!(site.constraint ? types::constrained_receiver(table, receiver, owner)
                                  : types::can_cast(table, receiver, owner))) {
                continue;
            }
            if (!targets_.count({site.caller, site.il_offset, site.declaration, receiver})) {
                return false;
            }
        }
    }
    return true;
}

bool DispatchPlan::bind_factory(types::InstantiationTable& table, MethodId caller,
                                const std::vector<ir::Fact>& inputs) {
    const auto proof = bcl::net10::prove_factory(table, caller, inputs);
    if (!proof.caller) return false;
    auto& slot = factories_[caller];
    if (!slot.caller) {
        slot = proof;
        return true;
    }
    if (slot.caller != caller || slot.prototype != proof.prototype ||
        slot.definition != proof.definition || slot.reverse != proof.reverse ||
        slot.sort_helper != proof.sort_helper) {
        throw Failure{Error::Unsupported, "Ambiguous generic activation"};
    }
    bool added = false;
    for (const auto& candidate : proof.targets) {
        bool exists = false;
        for (const auto& item : slot.targets) {
            if (item.argument == candidate.argument) {
                if (item.interface_type != candidate.interface_type ||
                    item.constructor != candidate.constructor) {
                    throw Failure{Error::Unsupported, "Ambiguous generic activation"};
                }
                exists = true;
                break;
            }
        }
        if (!exists) {
            slot.targets.push_back(candidate);
            added = true;
        }
    }
    return added;
}

std::uint64_t DispatchPlan::retained_bytes() const noexcept {
    // Conservative tree-node estimate including links, balance, alignment,
    // allocator bookkeeping and one sentinel per map. Excludes inline storage.
    constexpr std::uint64_t overhead = 96;
    std::uint64_t factories = (factories_.size() + 1ull) *
        (sizeof(decltype(factories_)::value_type) + overhead);
    for (const auto& entry : factories_) {
        factories += entry.second.targets.capacity() * sizeof(bcl::net10::GenericFactory::Activation);
    }
    auto delegates = (delegate_invocations_.size() + 1ull) * (sizeof(TypeId) + overhead) +
                     (delegate_targets_.size() + 1ull) * (sizeof(types::DelegateTargets::value_type) + overhead);
    for (const auto& entry : delegate_targets_) {
        delegates += (entry.second.size() + 1ull) * (sizeof(MethodId) + overhead);
    }
    auto functions = (function_invocations_.size() + 1ull) * (sizeof(TypeId) + overhead) +
                     (function_targets_.size() + 1ull) * (sizeof(types::DelegateTargets::value_type) + overhead);
    for (const auto& entry : function_targets_) {
        functions += (entry.second.size() + 1ull) * (sizeof(MethodId) + overhead);
    }
    const auto open = (external_bounds_.size() + 1ull) * (sizeof(TypeId) + overhead) +
                      (observed_known_.size() + 1ull) * (sizeof(TypeId) + overhead) +
                      open_sites_.capacity() * sizeof(OpenSite);
    return factories + delegates + functions + open +
           (targets_.size() + 1ull) * (sizeof(decltype(targets_)::value_type) + overhead) +
           (callers_.size() + 1ull) * (sizeof(decltype(callers_)::value_type) + overhead);
}

std::vector<VirtualEdge> DispatchClosure::observe(types::InstantiationTable& table, MethodId caller,
                                                  const ir::CheckedMethod& checked, DispatchPlan& plan,
                                                  void* context, CallToken token) {
    std::vector<VirtualEdge> result;
    const auto notify = [&](const Site& site, TypeId receiver, types::DispatchTarget target, bool added) {
        const auto charge = site.inputs.size() + 1;
        if (charge > remaining_facts_) {
            throw Failure{Error::LimitExceeded, "Virtual edge fact limit exceeded",
                          unknown_offset, site.il_offset, site.source.token, 0, site.source.image};
        }
        remaining_facts_ -= charge;
        // ldvirtftn captures a method today and invokes it later. Neither the
        // future arguments nor the receiver's mutable fields are known then.
        auto inputs = site.function_load ? std::vector<ir::Fact>{} : site.inputs;
        if (!inputs.empty() && (target.receiver != types::ReceiverAction::Object ||
                                inputs.front().kind == ir::FactKind::Null)) {
            // A box, byref or dereference changes the physical meaning of this.
            inputs.front() = {};
        }
        result.push_back({site.caller, site.il_offset, site.declaration, receiver, target,
                          std::move(inputs), added, site.delegate_owner, site.token});
    };
    const auto match = [&](Site& site, TypeId receiver) {
        try {
            if (!remaining_pairs_) {
                throw Failure{Error::LimitExceeded, "Virtual candidate limit exceeded"};
            }
            --remaining_pairs_;
            if (site.exact && receiver != site.exact) {
                return;
            }
            if (site.constraint && !types::constrained_receiver(table, receiver, site.constraint)) {
                return;
            }
            // A candidate allocated in a different method can implement the
            // same interface without being assignable to this stack value.
            if (!site.constraint && site.bound && !types::can_cast(table, receiver, site.bound)) {
                return;
            }
            const auto owner = table.method(site.declaration).owner;
            if (!(site.constraint ? types::constrained_receiver(table, receiver, owner)
                                  : types::can_cast(table, receiver, owner))) {
                return;
            }
            const auto target = types::resolve_virtual(table, site.declaration, receiver, site.constraint);
            if (site.function_load) {
                if (target.receiver != types::ReceiverAction::Object || table.is_value_type(receiver)) {
                    throw Failure{Error::Unsupported, "Virtual delegate requires a reference receiver"};
                }
                if (types::is_szarray_helper_dispatch(table, site.declaration, target.method)) {
                    throw Failure{Error::Unsupported, "Virtual delegate cannot bind an array helper slot"};
                }
            }
            const DispatchPlan::Key key{site.caller, site.il_offset, site.declaration, receiver};
            if (!plan.targets_.emplace(key, target).second) {
                throw Failure{Error::InternalError, "Duplicate virtual call candidate"};
            }
            site.matched = true;
            if (site.delegate_owner) {
                plan.include_delegate(site.delegate_owner, target.method);
            }
            notify(site, receiver, target, true);
        } catch (Failure& failure) {
            failure.il_offset = site.il_offset;
            failure.token = site.source.token;
            failure.image_index = site.source.image;
            throw;
        }
    };

    const auto caller_source = table.method(caller).definition;
    const auto introduce = [&](TypeId receiver) {
        if (receiver && receivers_.insert(receiver).second) {
            for (auto& site : sites_) {
                if (!site.direct) {
                    match(site, receiver);
                }
            }
        }
    };
    const auto admit_bound = [&](TypeId bound, std::uint32_t offset) {
        if (!bound || !external_bounds_.insert(bound).second) return;
        if (!known_ || known_->empty()) return;
        for (const auto candidate : *known_) {
            if (!candidate || receivers_.count(candidate)) continue;
            if (!remaining_pairs_) {
                throw Failure{Error::LimitExceeded, "Virtual candidate limit exceeded",
                              unknown_offset, offset, caller_source.token, 0, caller_source.image};
            }
            --remaining_pairs_;
            if (types::can_cast(table, candidate, bound)) {
                introduce(candidate);
            }
        }
    };
    const auto activate_external = [&](TypeId bound, std::uint32_t offset) {
        if (!external_active_) {
            external_active_ = true;
            const auto pending = std::move(indirect_bounds_);
            indirect_bounds_.clear();
            for (const auto item : pending) {
                admit_bound(item, offset);
            }
        }
        admit_bound(bound, offset);
    };
    const auto note_indirect = [&](TypeId bound, std::uint32_t offset) {
        if (!bound) return;
        if (external_active_) {
            admit_bound(bound, offset);
        } else {
            indirect_bounds_.insert(bound);
        }
    };
    const auto record_value_indirect = [&](ir::ValueType value, std::uint32_t offset) {
        if (value.kind == ir::Kind::Ref) {
            note_indirect(value.type, offset);
        } else if (value.kind == ir::Kind::Value) {
            std::vector<TypeId> bounds;
            std::set<TypeId> visited;
            collect_value_ref_bounds(table, value.type, bounds, visited, 0);
            for (const auto bound : bounds) {
                note_indirect(bound, offset);
            }
        } else if (value.kind == ir::Kind::ByRef) {
            if (is_reference_type(table, value.type)) {
                note_indirect(value.type, offset);
            } else if (table.is_value_type(value.type)) {
                std::vector<TypeId> bounds;
                std::set<TypeId> visited;
                collect_value_ref_bounds(table, value.type, bounds, visited, 0);
                for (const auto bound : bounds) {
                    note_indirect(bound, offset);
                }
            }
        }
    };
    if (entry_ && caller == entry_ && !entry_observed_) {
        entry_observed_ = true;
        const auto& entry_method = table.method(caller);
        const auto consider_param = [&](TypeId type) {
            if (is_reference_type(table, type)) {
                if (sealed_reference(table, type)) {
                    introduce(type);
                    if (has_reference_fields(table, type)) {
                        activate_external(type, unknown_offset);
                    }
                } else if (table.type(type).element == 0x1d && !has_reference_fields(table, type)) {
                    admit_bound(type, unknown_offset);
                } else {
                    activate_external(type, unknown_offset);
                }
            } else if (table.is_value_type(type)) {
                std::vector<TypeId> bounds;
                std::set<TypeId> visited;
                collect_value_ref_bounds(table, type, bounds, visited, 0);
                for (const auto bound : bounds) {
                    activate_external(bound, unknown_offset);
                }
            }
        };
        if (!(entry_method.flags & 0x10)) {
            consider_param(entry_method.owner);
        }
        for (const auto param : entry_method.parameters) {
            consider_param(param);
        }
    }
    if (!checked.regions.empty() && table.scope().core_library()) {
        const auto tie = table.core_type("TypeInitializationException");
        for (const auto& region : checked.regions) {
            if (region.flags == 1 ||
                (region.flags == 0 && region.type_or_filter &&
                 types::can_cast(table, tie, region.type_or_filter))) {
                if (known_ && known_->count(tie)) {
                    activate_external(tie, unknown_offset);
                } else {
                    pending_initializer_exception_ = true;
                    admit_bound(tie, unknown_offset);
                }
                break;
            }
        }
    }
    std::vector<std::size_t> site_pc(checked.sites.size(), checked.instructions.size());
    for (std::size_t i = 0; i < checked.instructions.size(); ++i) {
        const auto& ins = checked.instructions[i];
        if (ins.op == ir::Op::Managed && ins.y < site_pc.size() && site_pc[ins.y] == checked.instructions.size()) {
            site_pc[ins.y] = i;
        }
    }
    const auto block_begin = [&](std::size_t instruction) -> std::size_t {
        for (const auto& item : checked.blocks) {
            if (instruction >= item.first && instruction < item.first + item.count) {
                return item.first;
            }
        }
        return checked.instructions.size();
    };
    for (std::size_t index = 0; index < checked.sites.size(); ++index) {
        const auto& op = checked.sites[index];
        if (op.binding.service == static_cast<std::uint32_t>(bcl::net10::Service::ActivateGeneric)) {
            const auto* factory = plan.factory(caller);
            if (!factory) throw Failure{Error::Unsupported, "Missing activation proof"};
            for (const auto& item : factory->targets) {
                if (factory->site_matches_constructor(table, op.il_offset, item.constructor)) {
                    introduce(table.method(item.constructor).owner);
                }
            }
        }
        introduce(allocation(table, op));
        if (op.op == ir::ManagedOp::Call && bcl::net10::is_resource_service_tag(op.binding.service)) {
            for (const auto ex_t : bcl::net10::resource_service_exception_types(table, op.binding.service)) {
                introduce(ex_t);
            }
        }
        if (op.op == ir::ManagedOp::Call && bcl::net10::is_platform_sync_service_tag(op.binding.service)) {
            for (const auto ex_t : bcl::net10::platform_sync_service_exception_types(table, op.binding.service)) {
                introduce(ex_t);
            }
        }
        if (op.op == ir::ManagedOp::LoadStatic || op.op == ir::ManagedOp::StaticAddress) {
            const auto at = site_pc[index];
            const auto start = at < checked.instructions.size() ? block_begin(at) : checked.instructions.size();
            const bool local_overwrite = start < at && overwritten_static(checked, start, at, op.binding.symbol);
            const auto& binding = op.binding;
            if (!local_overwrite && binding.value.kind == ir::Kind::Ref) {
                if (sealed_reference(table, binding.value.type)) {
                    if (has_reference_fields(table, binding.value.type)) {
                        activate_external(binding.value.type, op.il_offset);
                    }
                } else {
                    TypeId exact_static = 0;
                    if (op.op == ir::ManagedOp::LoadStatic && binding.symbol) {
                        const auto& field = table.field(binding.symbol);
                        if ((field.flags & 0x30) == 0x30) {
                            try {
                                exact_static = produced_type(table, table.initializer(field.owner), binding.symbol);
                            } catch (const Failure& failure) {
                                if (failure.code != Error::BadImage && failure.code != Error::ResolutionFailed &&
                                    failure.code != Error::Unsupported) throw;
                            }
                        }
                    }
                    if (exact_static) {
                        if (has_reference_fields(table, exact_static)) {
                            activate_external(exact_static, op.il_offset);
                        }
                    } else if (table.type(binding.value.type).element == 0x1d &&
                               !has_reference_fields(table, binding.value.type)) {
                        admit_bound(binding.value.type, op.il_offset);
                    } else {
                        activate_external(binding.value.type, op.il_offset);
                    }
                }
            } else if (!local_overwrite && binding.value.kind == ir::Kind::Value) {
                std::vector<TypeId> bounds;
                std::set<TypeId> visited;
                collect_value_ref_bounds(table, binding.value.type, bounds, visited, 0);
                for (const auto bound : bounds) {
                    activate_external(bound, op.il_offset);
                }
            }
        } else if (op.op == ir::ManagedOp::LoadField || op.op == ir::ManagedOp::FieldAddress ||
                   op.op == ir::ManagedOp::LoadElement || op.op == ir::ManagedOp::ElementAddress) {
            record_value_indirect(op.binding.value, op.il_offset);
        } else if (op.op == ir::ManagedOp::LoadIndirect) {
            record_value_indirect(op.result, op.il_offset);
        } else if ((op.op == ir::ManagedOp::Call || op.op == ir::ManagedOp::CallVirt) && op.binding.service) {
            record_value_indirect(op.result, op.il_offset);
        }
        if (op.op == ir::ManagedOp::InvokeDelegate) {
            plan.delegate_invocations_.insert(op.binding.owner.type);
            const auto group = plan.delegate_targets_.find(op.binding.owner.type);
            if (group != plan.delegate_targets_.end()) {
                for (const auto target_id : group->second) {
                    const auto& target_method = table.method(target_id);
                    if (!(target_method.flags & 0x10)) {
                        note_indirect(target_method.owner, op.il_offset);
                    }
                }
            }
        }
        if (op.op == ir::ManagedOp::NewDelegate && index &&
            checked.sites[index - 1].op == ir::ManagedOp::LoadFunction) {
            plan.include_delegate(op.binding.owner.type, op.binding.function);
        }
        const bool function_load = op.op == ir::ManagedOp::LoadVirtualFunction;
        if (op.op == ir::ManagedOp::CallVirt &&
            bcl::net10::factory_service(static_cast<bcl::net10::Service>(op.binding.service))) {
            continue;
        }
        if (!function_load && op.op != ir::ManagedOp::CallVirt) {
            continue;
        }
        const auto declaration = op.binding.symbol;
        const auto source = table.method(caller).definition;
        TypeId delegate_owner = 0;
        if (function_load) {
            if (index + 1 == checked.sites.size() ||
                checked.sites[index + 1].op != ir::ManagedOp::NewDelegate ||
                checked.sites[index + 1].binding.function != declaration) {
                throw Failure{Error::BadImage, "Missing virtual delegate constructor",
                              unknown_offset, op.il_offset, source.token, 0, source.image};
            }
            delegate_owner = checked.sites[index + 1].binding.owner.type;
        }
        if (function_load && (op.binding.constrained_type ||
                              (table.method(declaration).flags & 0x50) != 0x40)) {
            throw Failure{Error::Unsupported, "Expected an instance virtual function load",
                          unknown_offset, op.il_offset, source.token, 0, source.image};
        }
        if (!(table.method(declaration).flags & 0x40)) {
            continue;
        }
        const auto arity = function_load ? 1u : table.method(declaration).parameters.size() + 1;
        if (!op.input_facts.empty() && op.input_facts.size() != arity) {
            throw Failure{Error::InternalError, "Virtual input fact count mismatch",
                          unknown_offset, op.il_offset, source.token, 0, source.image};
        }
        // A proven null may be held in a typed local. The call still runs
        // after evaluating its arguments. If the fact weakens on replay,
        // the site is enrolled below like any other potentially live edge.
        if (!op.binding.constrained_type && !op.input_facts.empty() &&
            op.input_facts.front().kind == ir::FactKind::Null) {
            continue;
        }
        TypeId exact = 0;
        if (op.binding.constrained_type) {
            // A constrained reference carries the address of a mutable
            // slot. Only the sealed class of its non-null contents is fixed.
            // The VM must dereference the slot on every invocation.
            if (sealed_reference(table, op.binding.constrained_type)) {
                exact = op.binding.constrained_type;
                introduce(exact);
            }
        } else {
            exact = exact_receiver(table, op.input_facts);
            if (exact && op.input_facts.front().kind == ir::FactKind::MaybeReference) {
                introduce(exact);
            }
            // A sealed reference can outlive the invocation that allocated
            // it. A checked cast or a load can prove its type in a new plan.
            // Only a real receiver slot supplies this bound. An unrelated
            // type test does not imply a new allocation.
            if (!exact && sealed_reference(table, op.binding.receiver_type)) {
                exact = op.binding.receiver_type;
                introduce(exact);
            }
            if (!exact && !function_load) {
                const auto at = site_pc[index];
                const auto start = at < checked.instructions.size() ? block_begin(at) : checked.instructions.size();
                if (start < at) {
                    try {
                        exact = receiver_source(table, checked, start, at, op.source);
                    } catch (const Failure& failure) {
                        // The producer still has to pass ordinary verification
                        // at its own location. Do not report a speculative
                        // inspection failure as an error of the consuming call.
                        if (failure.code != Error::BadImage && failure.code != Error::ResolutionFailed &&
                            failure.code != Error::Unsupported) throw;
                    }
                }
            }
        }
        // A later allocation may complete this site while another method is
        // current. The original symbolic token belongs to this caller only.
        const auto symbolic = token ? token(context, op.il_offset) : 0u;
        const auto insertion = seen_.emplace(Location{caller, op.il_offset}, sites_.size());
        if (!insertion.second) {
            auto& site = sites_.at(insertion.first->second);
            if (site.declaration != declaration || site.token != symbolic ||
                site.constraint != op.binding.constrained_type ||
                site.function_load != function_load || site.delegate_owner != delegate_owner) {
                throw Failure{Error::InternalError, "Virtual declaration changed during preparation",
                              unknown_offset, op.il_offset, source.token, 0, source.image};
            }
            const bool lost_type = site.exact && site.exact != exact;
            if (lost_type) site.exact = 0;
            if (weaken(site.inputs, op.input_facts) && !function_load) {
                const DispatchPlan::Key first{caller, op.il_offset, declaration, 0};
                for (auto it = plan.targets_.lower_bound(first); it != plan.targets_.end(); ++it) {
                    const auto& [owner, offset, slot, actual] = it->first;
                    if (owner != caller || offset != op.il_offset || slot != declaration) {
                        break;
                    }
                    notify(site, actual, it->second, false);
                }
            }
            const bool wider_stack = site.bound && site.bound != op.binding.receiver_type;
            if (!site.constraint && (wider_stack || lost_type)) {
                // A newly reachable branch may widen the stack join. Keep
                // previous edges and only reconsider excluded receiver types.
                const auto wider = op.binding.receiver_type;
                if (wider_stack) {
                    site.bound = wider && types::can_cast(table, site.bound, wider) ? wider : 0;
                }
                for (const auto actual : receivers_) {
                    if (!plan.targets_.count({caller, op.il_offset, declaration, actual})) {
                        match(site, actual);
                    }
                }
            }
            continue;
        }
        plan.callers_.emplace(caller, source);
        const auto constraint = op.binding.constrained_type;
        sites_.push_back({caller, op.il_offset, declaration, constraint, op.binding.receiver_type, exact, symbolic,
                          source, op.input_facts, constraint && table.is_value_type(constraint),
                          function_load, delegate_owner, false});
        auto& site = sites_.back();
        // A constrained value supplies its own receiver, even if it is never
        // allocated on the heap. Do not consider unrelated boxed instances.
        if (site.direct) {
            match(site, site.constraint);
            if (!site.matched) {
                throw Failure{Error::BadImage, "Invalid constrained virtual receiver",
                              unknown_offset, site.il_offset, source.token, 0, source.image};
            }
            // The implicit box becomes a possible receiver of further
            // interface calls made by the default method on its own this.
            if (result.back().target.receiver == types::ReceiverAction::Box) {
                introduce(site.constraint);
            }
            continue;
        }
        for (const auto candidate : receivers_) {
            match(site, candidate);
        }
    }
    return result;
}

void DispatchClosure::finish() const {
    for (const auto& site : sites_) {
        if (!site.matched) {
            throw Failure{Error::Unsupported, "Virtual call has no verified receiver",
                          unknown_offset, site.il_offset, site.source.token, 0, site.source.image};
        }
    }
}

void DispatchClosure::finish(DispatchPlan& plan) const {
    finish();
    plan.external_bounds_.clear();
    plan.open_sites_.clear();
    plan.observed_known_.clear();
    plan.pending_initializer_exception_ = false;
    if (external_bounds_.empty()) {
        return;
    }
    for (const auto& site : sites_) {
        if (!site.direct && !site.exact) {
            plan.open_sites_.push_back({site.caller, site.il_offset, site.declaration,
                                        site.constraint, site.bound});
        }
    }
    if (plan.open_sites_.empty()) {
        return;
    }
    plan.external_bounds_ = external_bounds_;
    plan.pending_initializer_exception_ = pending_initializer_exception_ && !indirect_bounds_.empty();
    if (known_) {
        plan.observed_known_ = *known_;
    }
}

}  // namespace novaclr::prepare
