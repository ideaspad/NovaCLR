#ifndef NOVACLR_PREPARE_VIRTUAL_WRITER_H
#define NOVACLR_PREPARE_VIRTUAL_WRITER_H

#include "obligations.h"
#include "types/assignability.h"
#include "types/dispatch_map.h"
#include "types/interface_write_target.h"
#include "write_analysis.h"

#include <algorithm>
#include <map>

namespace novaclr::prepare::detail {

// Temporary conditions on this unpublished plan only. Never use the first
// discovered receiver as the target set. The final dispatch map covers
// allocations found after the caller and any subsequent loss of precision.
class VirtualWriters {
    using Index = std::uint32_t;
    using Method = types::MethodId;
    std::map<Method, std::map<Index, Method>> pending_;

    static bool declaration(const types::InstantiationTable& table,
                            const ir::ManagedBinding& binding, Index& remaining) {
        if (!binding.symbol || binding.owner.kind != ir::Kind::Ref || !binding.owner.type ||
            binding.service || binding.delegate || binding.host_callback || binding.constrained_type ||
            binding.constructor || binding.function || binding.argument_frame ||
            binding.returns_typed_reference || binding.vararg_start != UINT32_MAX ||
            binding.transfer != ir::CallTransfer::Normal) return false;
        const auto& method = table.method(binding.symbol);
        if (binding.owner.type != method.owner ||
            types::writer_slot(table, binding.symbol) == types::WriterSlot::None ||
            method.parameters.size() != binding.parameters.size()) return false;
        bool address = false;
        for (Index i = 0; i < method.parameters.size(); ++i) {
            charge_review(remaining);
            const auto& formal = table.type(method.parameters[i]);
            const auto actual = binding.parameters[i];
            if (formal.element != 0x10 && actual.kind != ir::Kind::ByRef) continue;
            if (formal.element != 0x10 || formal.arguments.size() != 1 ||
                actual.kind != ir::Kind::ByRef || actual.readonly_byref ||
                actual.type != formal.arguments[0]) return false;
            address = true;
        }
        return address;
    }

    static bool covered(const CallPlan& plan, types::InstantiationTable& table,
                        types::LayoutTable& layouts, WriteAnalysis& writes,
                        Method caller, const ir::ManagedSite& site, Index& remaining) {
        const auto& binding = site.binding;
        const auto offset = site.il_offset;
        if (site.op != ir::ManagedOp::CallVirt || !declaration(table, binding, remaining) ||
            site.count != binding.parameters.size() + 1) return false;
        const auto& targets = plan.dispatch.targets();
        auto it = targets.lower_bound({caller, offset, binding.symbol, 0});
        bool found = false;
        for (; it != targets.end(); ++it) {
            const auto& [source, at, slot, receiver] = it->first;
            if (source != caller || at != offset || slot != binding.symbol) break;
            charge_review(remaining);
            const auto target = it->second;
            if (!types::exact_virtual_write_target(table, slot, receiver, target)) return false;
            const auto proof = writes.query(table, layouts, caller, target.method, offset, remaining,
                                            WriteTarget::DispatchMember, plan.lifetime_enabled);
            if (!proof || !proof->complete || !proof->reach_normal ||
                proof->returns_value != (binding.value.kind != ir::Kind::Void) ||
                proof->arguments.size() != site.count) return false;
            // There is an implicit receiver at zero even when a boxed value
            // supplies a managed pointer to its payload. It is never an out.
            for (Index i = 1; i < site.count; ++i) {
                charge_review(remaining);
                const auto actual = binding.parameters[i - 1];
                if (actual.kind == ir::Kind::ByRef &&
                    (proof->arguments[i].referent != actual.type || !proof->permits(i))) return false;
            }
            found = true;
        }
        return found;
    }

public:
    void restart(Method caller) { pending_.erase(caller); }

    bool require(const types::InstantiationTable& table, Method caller, const ir::ManagedBinding& binding,
                 Index offset, bool signatures, Index& remaining) {
        charge_review(remaining);
        if (!declaration(table, binding, remaining)) return false;
        // The structural pass never creates a dependency on an inactive body.
        if (signatures) return true;
        const auto item = pending_[caller].emplace(offset, binding.symbol);
        return item.first->second == binding.symbol;
    }

    void finish(const CallPlan& plan, types::InstantiationTable& table, types::LayoutTable& layouts,
                WriteAnalysis& writes, Index& remaining) {
        if (pending_.empty()) return;
        for (const auto& method : plan.methods) {
            charge_review(remaining);
            const auto where = pending_.find(method.id);
            if (where == pending_.end()) continue;
            auto& sites = where->second;
            for (const auto& ins : method.checked.instructions) {
                charge_review(remaining);
                const auto entry = sites.find(ins.il_offset);
                if (entry == sites.end()) continue;
                if (ins.op != ir::Op::Managed || ins.y >= method.checked.sites.size()) {
                    unresolved(table, method.id, ins.il_offset, "Lost virtual writer instruction");
                }
                const auto& site = method.checked.sites[ins.y];
                if (site.il_offset != ins.il_offset || site.binding.symbol != entry->second ||
                    !covered(plan, table, layouts, writes, method.id, site, remaining)) {
                    unresolved(table, method.id, ins.il_offset, "Unproven virtual output assignment");
                }
                sites.erase(entry);
            }
            if (sites.empty()) pending_.erase(where);
        }
        if (!pending_.empty()) {
            const auto& first = *pending_.begin();
            unresolved(table, first.first, first.second.begin()->first, "Missing virtual writer site");
        }
    }
};

// Closed-target read-only receiver verification for constrained. callvirt sites
// consuming a controlled-mutability managed pointer (readonly. ldelema, initonly
// ldflda, etc.). Value constraints resolve uniquely (Box copies defensively;
// BorrowValue requires WriteSummary::is_readonly(0) via DispatchMember). Reference
// constraints require every closed target to Dereference or Unbox the slot.
class ConstrainedReadonly {
    using Index = std::uint32_t;
    using Method = types::MethodId;

    struct Pending {
        Method symbol = 0;
        types::TypeId constraint = 0;
    };

    std::map<Method, std::map<Index, Pending>> pending_;

    static bool valid_binding(types::InstantiationTable& table,
                              const ir::ManagedBinding& binding) {
        if (!binding.symbol || !binding.constrained_type ||
            binding.owner.kind == ir::Kind::Void || binding.service ||
            binding.constructor || binding.delegate || binding.function ||
            binding.host_callback || binding.argument_frame ||
            binding.returns_typed_reference || binding.writes_last_argument ||
            binding.writes_receiver || binding.vararg_start != UINT32_MAX ||
            binding.transfer != ir::CallTransfer::Normal) {
            return false;
        }
        const auto& slot = table.method(binding.symbol);
        const auto constraint = binding.constrained_type;
        const auto& ctype = table.type(constraint);
        if ((slot.flags & 0x50u) != 0x40u ||
            slot.parameters.size() != binding.parameters.size() ||
            ctype.open_definition ||
            !types::constrained_receiver(table, constraint, slot.owner)) {
            return false;
        }
        if (!table.is_value_type(constraint)) {
            const bool closed_ref = ctype.element == 0x0eu || ctype.element == 0x1cu ||
                                    ctype.element == 0x1du ||
                                    (!ctype.element && ctype.definition.token != 0u);
            if (!closed_ref) return false;
        }
        return true;
    }

    static bool check_value_target(types::InstantiationTable& table,
                                   types::LayoutTable& layouts,
                                   WriteAnalysis& writes,
                                   Method caller,
                                   const ir::ManagedBinding& binding,
                                   Index offset,
                                   const types::DispatchTarget& target,
                                   bool allow_lifetime,
                                   Index& remaining) {
        charge_review(remaining);
        const auto constraint = binding.constrained_type;
        if (target.receiver == types::ReceiverAction::Box) {
            return !types::is_byref_like(table, constraint);
        }
        if (target.receiver != types::ReceiverAction::BorrowValue) {
            return false;
        }
        const auto& resolved = table.method(target.method);
        if (resolved.owner != constraint || (resolved.flags & 0x10u)) {
            return false;
        }
        try {
            const auto* summary = writes.query(table, layouts, caller, target.method,
                                               offset, remaining,
                                               WriteTarget::DispatchMember, allow_lifetime);
            return summary && summary->is_readonly(0) &&
                   summary->arguments.size() == binding.parameters.size() + 1 &&
                   summary->arguments[0].referent == constraint &&
                   summary->returns_value == (binding.value.kind != ir::Kind::Void);
        } catch (const Failure& failure) {
            if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) {
                throw;
            }
            return false;
        }
    }

    static bool covered(const CallPlan& plan, types::InstantiationTable& table,
                        types::LayoutTable& layouts, WriteAnalysis& writes,
                        Method caller, const ir::ManagedSite& site, Index& remaining) {
        const auto& binding = site.binding;
        const auto offset = site.il_offset;
        if (site.op != ir::ManagedOp::CallVirt || !binding.readonly_receiver ||
            !valid_binding(table, binding) || site.count != binding.parameters.size() + 1) {
            return false;
        }
        // Non-receiver ByRef roots must never weaken readonly_byref.
        for (const auto& root : site.roots) {
            charge_review(remaining);
            if (root.slot <= site.source || root.slot >= site.source + site.count) continue;
            const auto param_index = root.slot - site.source - 1;
            const auto formal = binding.parameters[param_index];
            if (root.value.kind == ir::Kind::ByRef && root.value.readonly_byref &&
                (formal.kind != ir::Kind::ByRef || !formal.readonly_byref)) {
                return false;
            }
        }
        const auto constraint = binding.constrained_type;
        const bool is_value = table.is_value_type(constraint);
        const auto& targets = plan.dispatch.targets();
        auto it = targets.lower_bound({caller, offset, binding.symbol, 0});
        Index matched = 0;
        for (; it != targets.end(); ++it) {
            const auto& [source, at, slot, actual] = it->first;
            if (source != caller || at != offset || slot != binding.symbol) break;
            charge_review(remaining);
            const auto target = it->second;
            ++matched;
            if (is_value) {
                if (matched > 1 || actual != constraint) return false;
                types::DispatchTarget expected{};
                try {
                    const auto limit = (std::min)(remaining, Index{65536});
                    expected = types::resolve_virtual(table, slot, constraint, constraint, limit);
                } catch (const Failure& failure) {
                    if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) {
                        throw;
                    }
                    return false;
                }
                if (target.method != expected.method || target.receiver != expected.receiver ||
                    !check_value_target(table, layouts, writes, caller, binding, offset,
                                        target, plan.lifetime_enabled, remaining)) {
                    return false;
                }
            } else {
                if (target.receiver != types::ReceiverAction::Dereference &&
                    target.receiver != types::ReceiverAction::Unbox) {
                    return false;
                }
            }
        }
        return is_value ? matched == 1 : matched >= 1;
    }

public:
    void restart(Method caller) { pending_.erase(caller); }

    bool require(types::InstantiationTable& table, types::LayoutTable& layouts,
                 WriteAnalysis& writes, Method caller, const ir::ManagedBinding& binding,
                 Index offset, bool signatures, bool allow_lifetime, Index& remaining) {
        charge_review(remaining);
        if (!valid_binding(table, binding)) return false;
        const auto constraint = binding.constrained_type;
        if (table.is_value_type(constraint)) {
            types::DispatchTarget resolved{};
            try {
                const auto limit = (std::min)(remaining, Index{65536});
                resolved = types::resolve_virtual(table, binding.symbol,
                                                  constraint, constraint, limit);
            } catch (const Failure& failure) {
                if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) {
                    throw;
                }
                return false;
            }
            if (!check_value_target(table, layouts, writes, caller, binding, offset,
                                    resolved, allow_lifetime, remaining)) {
                return false;
            }
        }
        // Always prove on the signature pass so cold branches never bypass
        // read-only checks, while enrolling only executable sites for finish().
        if (signatures) return true;
        const auto item = pending_[caller].emplace(offset, Pending{binding.symbol, constraint});
        return item.first->second.symbol == binding.symbol &&
               item.first->second.constraint == constraint;
    }

    void finish(const CallPlan& plan, types::InstantiationTable& table, types::LayoutTable& layouts,
                WriteAnalysis& writes, Index& remaining) {
        for (const auto& method : plan.methods) {
            const auto where = pending_.find(method.id);
            if (where == pending_.end()) {
                for (const auto& site : method.checked.sites) {
                    if (site.op == ir::ManagedOp::CallVirt && site.binding.constrained_type &&
                        site.binding.readonly_receiver) {
                        unresolved(table, method.id, site.il_offset,
                                   "Unenrolled constrained read-only receiver site");
                    }
                }
                continue;
            }
            charge_review(remaining);
            auto& sites = where->second;
            for (const auto& site : method.checked.sites) {
                if (site.op == ir::ManagedOp::CallVirt && site.binding.constrained_type &&
                    site.binding.readonly_receiver && !sites.count(site.il_offset)) {
                    unresolved(table, method.id, site.il_offset,
                               "Unenrolled constrained read-only receiver site");
                }
            }
            for (const auto& ins : method.checked.instructions) {
                charge_review(remaining);
                const auto entry = sites.find(ins.il_offset);
                if (entry == sites.end()) continue;
                if (ins.op != ir::Op::Managed || ins.y >= method.checked.sites.size()) {
                    unresolved(table, method.id, ins.il_offset, "Lost constrained read-only call");
                }
                const auto& site = method.checked.sites[ins.y];
                if (site.il_offset != ins.il_offset ||
                    site.binding.symbol != entry->second.symbol ||
                    site.binding.constrained_type != entry->second.constraint ||
                    !covered(plan, table, layouts, writes, method.id, site, remaining)) {
                    unresolved(table, method.id, ins.il_offset,
                               "Unproven constrained read-only receiver");
                }
                sites.erase(entry);
            }
            if (sites.empty()) pending_.erase(where);
        }
        if (!pending_.empty()) {
            const auto& first = *pending_.begin();
            unresolved(table, first.first, first.second.begin()->first,
                       "Missing constrained read-only site");
        }
    }
};

}  // namespace novaclr::prepare::detail

#endif
