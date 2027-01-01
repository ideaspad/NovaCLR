#ifndef NOVACLR_PREPARE_OBLIGATIONS_H
#define NOVACLR_PREPARE_OBLIGATIONS_H

#include "prepare/call_plan.h"
#include "types/relation_index.h"

#include <algorithm>
#include <map>
#include <set>
#include <string_view>
#include <tuple>
#include <vector>

namespace novaclr::prepare {

// A view over one verified plan, never an alternative route to execution.
// IDs belong to the plan's instantiation table. For services, declaration is
// the opaque site symbol (possibly a FieldId), not necessarily a MethodId.
enum class ObligationKind {
    Entry, Direct, Construction, Indirect, Virtual, Delegate, Service, Host,
    StaticField, TypeInitializer, ModuleInitializer, Activation
};

struct CallObligation {
    ObligationKind kind;
    types::MethodId caller;
    std::uint32_t il_offset;
    std::uint32_t declaration;
    types::MethodId target;
    types::TypeId owner;
    types::TypeId receiver = 0;
    std::uint32_t service = 0;
};

using ValidateService = void (*)(const types::InstantiationTable&, types::MethodId,
                                 const ir::ManagedSite&, const ir::CheckedMethod*);

namespace detail {

[[noreturn]] inline void unresolved(const types::InstantiationTable& table, types::MethodId caller,
                                    std::uint32_t offset, const char* reason) {
    const auto source = table.method(caller).definition;
    throw Failure{Error::Unsupported, reason, unknown_offset, offset, source.token, 0, source.image};
}

inline void charge_review(std::uint32_t& work) {
    if (!work) throw Failure{Error::LimitExceeded, "Call obligation analysis limit exceeded"};
    --work;
}

// Without an authenticated CoreLib a candidate cannot safely acquire
// either ordinary or thread-local storage. A same-named user declaration
// in a bound scope grants no thread-local behavior.
inline bool thread_static_from_rows(const types::InstantiationTable& table, types::FieldId id,
                                    const types::RelationIndex& index, std::uint32_t* work = nullptr) {
    const auto& scope = table.scope();
    const auto def = table.field(id).definition;
    const auto& image = scope.image(def.image);
    const auto& rows = image.tables();
    const auto field_key = ((def.token & 0x00ffffffu) << 5) | 1u;
    bool found = false;
    index.attributes.visit(field_key, [&](std::uint32_t token) {
        if (work) charge_review(*work);
        const auto coded = rows.column(token, 1);
        if ((coded & 7) != 2 && (coded & 7) != 3) {
            throw Failure{Error::BadImage, "Invalid custom attribute constructor"};
        }
        const bool direct = (coded & 7) == 2;
        const auto ctor = (direct ? 0x06000000u : 0x0a000000u) | (coded >> 3);
        std::uint32_t owner = 0;
        if (direct) {
            owner = image.method(ctor).owner;
        } else {
            const auto parent = rows.column(ctor, 0);
            if ((parent & 7) > 1) {
                throw Failure{Error::Unsupported, "Unverified field attribute owner"};
            }
            owner = ((parent & 7) ? 0x01000000u : 0x02000000u) | (parent >> 3);
        }
        if (rows.string(rows.column(owner, 1)) != "ThreadStaticAttribute" ||
            rows.string(rows.column(owner, 2)) != "System") {
            return;
        }
        const auto core = scope.core_library();
        if (!core) {
            throw Failure{Error::Unsupported, "Thread-local storage requires a framework scope"};
        }
        const auto attribute = scope.find_type(*core, "System", "ThreadStaticAttribute");
        if (!(scope.type(def.image, owner) == attribute)) {
            return;
        }
        const auto method = scope.method(def.image, ctor);
        const auto info = scope.image(method.image).method(method.token);
        const auto sig = info.signature;
        const auto data = rows.blob(rows.column(token, 2));
        if (found || method.image != *core || info.owner != attribute.token ||
            info.name != ".ctor" || (info.flags & 0x1817u) != 0x1806u ||
            sig.size != 3 || sig.data[0] != 0x20 || sig.data[1] || sig.data[2] != 1 ||
            data.size != 4 || data.data[0] != 1 || data.data[1] || data.data[2] || data.data[3]) {
            throw Failure{Error::BadImage, "Invalid ThreadStaticAttribute declaration"};
        }
        found = true;
    });
    return found;
}

inline bool is_thread_static_checked(const types::InstantiationTable& table, types::FieldId id,
                                     std::uint32_t& work) {
    const auto def = table.field(id).definition;
    const auto* rows = table.relations_if_present(def.image);
    if (!rows) {
        throw Failure{Error::Unsupported, "Missing static field evidence",
                      unknown_offset, unknown_offset, def.token, 0, def.image};
    }
    return thread_static_from_rows(table, id, *rows, &work);
}

inline bool is_valid_static_storage_type(const types::InstantiationTable& table,
                                         types::TypeId value, bool reference) {
    const auto& type = table.type(value);
    if (type.open_definition) return false;
    if (type.element == 0x1bu) return !reference;
    switch (type.element) {
    case 0x01: case 0x0f: case 0x10: case 0x16: case 0x1e:
        return false;
    default:
        break;
    }
    return reference != table.is_value_type(value);
}

// Rank every image in the sealed scope by its unique assembly identity so
// obligation validation and diagnostics stay independent of load order.
inline std::vector<std::uint32_t> canonical_image_ranks(const types::BindingScope& scope,
                                                        std::uint32_t& work) {
    const auto count = scope.image_count();
    std::vector<std::uint32_t> order(count);
    for (std::size_t i = 0; i < count; ++i) {
        charge_review(work);
        order[i] = static_cast<std::uint32_t>(i);
    }
    if (count <= 1) {
        return std::vector<std::uint32_t>(count, 0);
    }
    const auto key = [&](std::uint32_t id) {
        const auto& tables = scope.image(id).tables();
        constexpr std::uint32_t assembly = 0x20000001u;
        const auto blob = tables.blob(tables.column(assembly, 6));
        const std::string_view pub = blob.size
            ? std::string_view{reinterpret_cast<const char*>(blob.data), blob.size}
            : std::string_view{};
        return std::tuple<std::string_view, std::string_view, std::uint32_t, std::uint32_t,
                          std::uint32_t, std::uint32_t, std::uint32_t, std::string_view>{
            tables.string(tables.column(assembly, 7)),
            tables.string(tables.column(assembly, 8)),
            tables.column(assembly, 1),
            tables.column(assembly, 2),
            tables.column(assembly, 3),
            tables.column(assembly, 4),
            tables.column(assembly, 5) & 1u,
            pub
        };
    };
    std::sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
        charge_review(work);
        return key(a) < key(b);
    });
    std::vector<std::uint32_t> ranks(count);
    for (std::size_t rank = 0; rank < count; ++rank) {
        ranks[order[rank]] = static_cast<std::uint32_t>(rank);
    }
    return ranks;
}

inline int compare_definition(types::Definition a, types::Definition b,
                              const std::vector<std::uint32_t>& ranks) {
    if (a == b) return 0;
    const bool has_a = a.token != 0, has_b = b.token != 0;
    if (has_a != has_b) return has_a < has_b ? -1 : 1;
    if (!has_a) return 0;
    const auto ra = ranks.at(a.image), rb = ranks.at(b.image);
    if (ra != rb) return ra < rb ? -1 : 1;
    return a.token < b.token ? -1 : 1;
}

inline int compare_types(const types::InstantiationTable& table,
                         const std::vector<std::uint32_t>& ranks,
                         types::TypeId a, types::TypeId b, std::uint32_t& work) {
    if (a == b) return 0;
    charge_review(work);
    if (!a || !b) return a < b ? -1 : 1;
    const auto& ta = table.type(a);
    const auto& tb = table.type(b);
    if (ta.element != tb.element) return ta.element < tb.element ? -1 : 1;
    if (ta.open_definition != tb.open_definition) return ta.open_definition < tb.open_definition ? -1 : 1;
    if (const int def = compare_definition(ta.definition, tb.definition, ranks)) return def;
    if (ta.arguments.size() != tb.arguments.size()) {
        return ta.arguments.size() < tb.arguments.size() ? -1 : 1;
    }
    for (std::size_t i = 0; i < ta.arguments.size(); ++i) {
        if (const int arg = compare_types(table, ranks, ta.arguments[i], tb.arguments[i], work)) {
            return arg;
        }
    }
    return 0;
}

inline int compare_methods(const types::InstantiationTable& table,
                           const std::vector<std::uint32_t>& ranks,
                           types::MethodId entry, types::MethodId a, types::MethodId b,
                           std::uint32_t& work) {
    if (a == b) return 0;
    charge_review(work);
    const bool entry_a = a == entry, entry_b = b == entry;
    if (entry_a != entry_b) return entry_a ? -1 : 1;
    if (!a || !b) return a < b ? -1 : 1;
    const auto& ma = table.method(a);
    const auto& mb = table.method(b);
    if (const int def = compare_definition(ma.definition, mb.definition, ranks)) return def;
    if (const int owner = compare_types(table, ranks, ma.owner, mb.owner, work)) return owner;
    if (ma.arguments.size() != mb.arguments.size()) {
        return ma.arguments.size() < mb.arguments.size() ? -1 : 1;
    }
    for (std::size_t i = 0; i < ma.arguments.size(); ++i) {
        if (const int arg = compare_types(table, ranks, ma.arguments[i], mb.arguments[i], work)) {
            return arg;
        }
    }
    return 0;
}

inline int compare_fields(const types::InstantiationTable& table,
                          const std::vector<std::uint32_t>& ranks,
                          types::FieldId a, types::FieldId b, std::uint32_t& work) {
    if (a == b) return 0;
    charge_review(work);
    if (!a || !b) return a < b ? -1 : 1;
    const auto& fa = table.field(a);
    const auto& fb = table.field(b);
    if (const int def = compare_definition(fa.definition, fb.definition, ranks)) return def;
    return compare_types(table, ranks, fa.owner, fb.owner, work);
}

template<class Visit>
void collect_obligations_ordered(const types::InstantiationTable& table, const CallPlan& plan,
                                 const std::vector<std::uint32_t>& ranks, Visit visit,
                                 std::uint32_t& work, ValidateService validate_service) {
    using Kind = ObligationKind;
    using Op = ir::ManagedOp;
    using Index = std::uint32_t;
    const auto owner = [&](types::MethodId method) { return table.method(method).owner; };
    const auto emit = [&](CallObligation item) {
        charge_review(work);
        visit(item);
    };
    emit({Kind::Entry, plan.entry, unknown_offset, plan.entry, plan.entry, owner(plan.entry)});

    // A module precedes its dependent types. BeforeFieldInit allows only
    // the method-only path to leave an initializer unprepared.
    std::set<types::TypeId> triggers;
    for (const auto& field : plan.fields) {
        charge_review(work);
        triggers.insert(field.owner);
    }
    std::vector<std::size_t> initializers;
    for (std::size_t i = 0; i < plan.types.size(); ++i) {
        charge_review(work);
        const auto& type = plan.types[i];
        if (type.initializer && (!type.before_field_init || type.explicit_run || triggers.count(type.id))) {
            initializers.push_back(i);
        }
    }
    if (initializers.size() > 1) {
        std::stable_sort(initializers.begin(), initializers.end(), [&](std::size_t a, std::size_t b) {
            const auto& ta = plan.types[a];
            const auto& tb = plan.types[b];
            const bool mod_a = ta.module == 0, mod_b = tb.module == 0;
            if (mod_a != mod_b) return mod_a;
            if (const int cmp = compare_types(table, ranks, ta.id, tb.id, work)) return cmp < 0;
            return compare_methods(table, ranks, plan.entry, ta.initializer, tb.initializer, work) < 0;
        });
    }
    for (const auto idx : initializers) {
        const auto& type = plan.types[idx];
        emit({type.module ? Kind::TypeInitializer : Kind::ModuleInitializer,
              plan.entry, unknown_offset, type.initializer, type.initializer, type.id});
    }

    // Visit callers in stable canonical order: entry first, then by canonical
    // method identity, call site IL offset, declaration, and target.
    std::vector<std::size_t> method_order(plan.methods.size());
    for (std::size_t i = 0; i < plan.methods.size(); ++i) {
        charge_review(work);
        method_order[i] = i;
    }
    if (method_order.size() > 1) {
        std::stable_sort(method_order.begin(), method_order.end(), [&](std::size_t a, std::size_t b) {
            return compare_methods(table, ranks, plan.entry, plan.methods[a].id, plan.methods[b].id, work) < 0;
        });
    }
    for (const auto method_index : method_order) {
        const auto& method = plan.methods[method_index];
        const auto caller = method.id;
        const auto& checked = method.checked;
        if (validate_service && table.scope().core_library().has_value()) {
            try {
                bcl::net10::validate_restricted_method(table, caller, method.definition, checked);
            } catch (Failure& error) {
                if (!error.token) {
                    error.token = method.definition.token;
                    error.image_index = method.definition.image;
                }
                throw;
            }
        }
        bool sorted_il = true;
        for (std::size_t i = 1; i < checked.instructions.size(); ++i) {
            if (checked.instructions[i].il_offset < checked.instructions[i - 1].il_offset) {
                sorted_il = false;
                break;
            }
        }
        std::vector<std::size_t> ins_order;
        if (!sorted_il) {
            ins_order.resize(checked.instructions.size());
            for (std::size_t i = 0; i < checked.instructions.size(); ++i) {
                charge_review(work);
                ins_order[i] = i;
            }
            std::stable_sort(ins_order.begin(), ins_order.end(), [&](std::size_t a, std::size_t b) {
                charge_review(work);
                return checked.instructions[a].il_offset < checked.instructions[b].il_offset;
            });
        }
        const auto total_ins = checked.instructions.size();
        for (std::size_t pos_i = 0; pos_i < total_ins; ++pos_i) {
            const auto& ins = checked.instructions[sorted_il ? pos_i : ins_order[pos_i]];
            const auto offset = ins.il_offset;
            try {
                charge_review(work);
                if (ins.op == ir::Op::Call) {
                    if (!ins.y) unresolved(table, caller, offset, "Missing fixed call target");
                    emit({Kind::Direct, caller, offset, ins.y, ins.y, owner(ins.y)});
                    continue;
                }
                if (ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic) {
                    if (!ins.y) unresolved(table, caller, offset, "Missing fixed static field");
                    emit({Kind::StaticField, caller, offset, ins.y, 0, table.field(ins.y).owner});
                    continue;
                }
                if (ins.op != ir::Op::Managed) continue;
                if (ins.y >= checked.sites.size() || checked.sites[ins.y].il_offset != offset) {
                    unresolved(table, caller, offset, "Inconsistent managed call location");
                }
                const auto& site = checked.sites[ins.y];
                const auto& binding = site.binding;
                const auto symbol = binding.symbol;
                if (binding.service) {
                    if (validate_service) validate_service(table, caller, site, &checked);
                    emit({Kind::Service, caller, offset, symbol, 0, binding.owner.type, 0, binding.service});
                    if (binding.service == static_cast<Index>(bcl::net10::Service::ActivateGeneric)) {
                        const auto* factory = plan.dispatch.factory(caller);
                        if (!factory) unresolved(table, caller, offset, "Unproven activation site");
                        std::vector<bcl::net10::GenericFactory::Activation> targets;
                        targets.reserve(factory->targets.size());
                        for (const auto& target : factory->targets) {
                            if (factory->site_matches_constructor(table, offset, target.constructor)) {
                                targets.push_back(target);
                            }
                        }
                        if (targets.empty()) {
                            unresolved(table, caller, offset, "Missing generic activation constructor");
                        }
                        if (targets.size() > 1) {
                            std::stable_sort(targets.begin(), targets.end(),
                                [&](const auto& a, const auto& b) {
                                    if (const int cmp = compare_methods(table, ranks, plan.entry,
                                                                        a.constructor, b.constructor, work)) {
                                        return cmp < 0;
                                    }
                                    return compare_types(table, ranks, a.argument, b.argument, work) < 0;
                                });
                        }
                        for (const auto& target : targets) {
                            emit({Kind::Activation, caller, offset, symbol, target.constructor,
                                  owner(target.constructor), target.argument});
                        }
                    }
                } else if (binding.host_callback) {
                    if (!plan.host_entry || site.op != Op::Call || !plan.callback.token || !symbol ||
                        table.method(symbol).definition != plan.callback) {
                        unresolved(table, caller, offset, "Wrong callback declaration");
                    }
                    emit({Kind::Host, caller, offset, symbol, 0, owner(symbol)});
                } else if (site.op == Op::LoadStatic || site.op == Op::StoreStatic ||
                           site.op == Op::StaticAddress) {
                    if (!symbol) unresolved(table, caller, offset, "Missing static field declaration");
                    emit({Kind::StaticField, caller, offset, symbol, 0, table.field(symbol).owner});
                } else if (site.op == Op::InvokeDelegate) {
                    const auto type = binding.owner.type;
                    const auto& known = plan.dispatch.delegate_targets();
                    const auto group = known.find(type);
                    if (group != known.end()) {
                        std::vector<types::MethodId> targets(group->second.begin(), group->second.end());
                        if (targets.size() > 1) {
                            std::stable_sort(targets.begin(), targets.end(),
                                [&](types::MethodId a, types::MethodId b) {
                                    return compare_methods(table, ranks, plan.entry, a, b, work) < 0;
                                });
                        }
                        for (const auto target : targets) {
                            if (!target) unresolved(table, caller, offset, "Missing delegate target");
                            emit({Kind::Delegate, caller, offset, symbol, target, owner(target), type});
                        }
                    }
                } else if (site.op == Op::CallVirt && symbol && (table.method(symbol).flags & 0x40)) {
                    // Selection, including the null-only case and absence of
                    // candidates, belongs to DispatchClosure::finish().
                    const auto& targets = plan.dispatch.targets();
                    std::vector<std::pair<types::MethodId, types::TypeId>> ordered;
                    auto pos = targets.lower_bound({caller, offset, symbol, 0});
                    for (; pos != targets.end(); ++pos) {
                        const auto& [source, at, declaration, receiver] = pos->first;
                        if (source != caller || at != offset || declaration != symbol) break;
                        charge_review(work);
                        ordered.emplace_back(pos->second.method, receiver);
                    }
                    if (ordered.size() > 1) {
                        std::stable_sort(ordered.begin(), ordered.end(), [&](const auto& a, const auto& b) {
                            if (const int cmp = compare_methods(table, ranks, plan.entry, a.first, b.first, work)) {
                                return cmp < 0;
                            }
                            return compare_types(table, ranks, a.second, b.second, work) < 0;
                        });
                    }
                    for (const auto& [target, receiver] : ordered) {
                        if (!target) unresolved(table, caller, offset, "Missing virtual target");
                        emit({Kind::Virtual, caller, offset, symbol, target, owner(target), receiver});
                    }
                } else if (site.op == Op::CallIndirect &&
                           binding.owner.kind == ir::Kind::Function &&
                           binding.owner.type != 0 && !symbol) {
                    const auto sig = binding.owner.type;
                    const auto& known = plan.dispatch.function_targets();
                    const auto group = known.find(sig);
                    if (group != known.end()) {
                        std::vector<types::MethodId> targets(group->second.begin(), group->second.end());
                        if (targets.size() > 1) {
                            std::stable_sort(targets.begin(), targets.end(),
                                [&](types::MethodId a, types::MethodId b) {
                                    return compare_methods(table, ranks, plan.entry, a, b, work) < 0;
                                });
                        }
                        for (const auto target : targets) {
                            if (!target) unresolved(table, caller, offset, "Missing function target");
                            emit({Kind::Indirect, caller, offset, sig, target, owner(target), sig});
                        }
                    }
                } else if (site.op == Op::Call || site.op == Op::NewObject ||
                           site.op == Op::CallIndirect || site.op == Op::CallVirt) {
                    if (!symbol) unresolved(table, caller, offset, "Missing fixed call declaration");
                    const auto kind = site.op == Op::NewObject ? Kind::Construction :
                                      site.op == Op::CallIndirect ? Kind::Indirect : Kind::Direct;
                    emit({kind, caller, offset, symbol, symbol, owner(symbol)});
                }
            } catch (Failure& error) {
                if (!error.token) {
                    error.token = method.definition.token;
                    error.image_index = method.definition.image;
                }
                if (error.il_offset == unknown_offset && error.token == method.definition.token &&
                    error.image_index == method.definition.image) {
                    error.il_offset = offset;
                }
                throw;
            }
        }
    }
}

}  // namespace detail

// Compilation must recheck the immutable declaration, never infer storage
// from a mutable plan bit or create a missing index on demand.
inline bool is_thread_static(const types::InstantiationTable& table, types::FieldId id) {
    const auto def = table.field(id).definition;
    const auto* rows = table.relations_if_present(def.image);
    if (!rows) {
        throw Failure{Error::Unsupported, "Missing static field evidence",
                      unknown_offset, unknown_offset, def.token, 0, def.image};
    }
    return detail::thread_static_from_rows(table, id, *rows);
}

// Emit exactly the fixed obligations of the selected graph. A reference to a
// function alone is not an invocation. Verification of unreachable encodings
// and signatures remains the responsibility of the front end.
template<class Visit>
void collect_obligations(const types::InstantiationTable& table, const CallPlan& plan,
                         Visit visit, std::uint32_t& work,
                         ValidateService validate_service = nullptr) {
    if (plan.instances && plan.instances != &table) {
        throw Failure{Error::Unsupported, "Wrong obligation directory"};
    }
    const auto ranks = detail::canonical_image_ranks(table.scope(), work);
    detail::collect_obligations_ordered(table, plan, ranks, std::move(visit), work, validate_service);
}

inline void validate_obligations(const types::InstantiationTable& table, const CallPlan& plan,
                                 std::uint32_t& work, ValidateService validate_service = nullptr) {
    if (plan.instances && plan.instances != &table) {
        throw Failure{Error::Unsupported, "Wrong obligation directory"};
    }
    const auto ranks = detail::canonical_image_ranks(table.scope(), work);
    std::set<types::MethodId> ready;
    std::set<types::TypeId> owners;
    std::set<types::FieldId> storage;
    for (const auto& type : plan.types) {
        detail::charge_review(work);
        if (!table.valid_initializer(type.id, type.module, type.initializer, type.before_field_init) ||
            (type.module && !owners.count(type.module)) || !owners.insert(type.id).second) {
            detail::unresolved(table, plan.entry, unknown_offset, "Inconsistent initialization order");
        }
    }
    std::vector<std::size_t> field_order(plan.fields.size());
    for (std::size_t i = 0; i < plan.fields.size(); ++i) {
        detail::charge_review(work);
        field_order[i] = i;
    }
    if (field_order.size() > 1) {
        std::stable_sort(field_order.begin(), field_order.end(), [&](std::size_t a, std::size_t b) {
            return detail::compare_fields(table, ranks, plan.fields[a].id, plan.fields[b].id, work) < 0;
        });
    }
    for (const auto index : field_order) {
        const auto& field = plan.fields[index];
        detail::charge_review(work);
        const auto& member = table.field(field.id);
        if (!owners.count(field.owner) || member.owner != field.owner || (member.flags & 0x3150u) != 0x10u ||
            field.thread_static != detail::is_thread_static_checked(table, field.id, work) ||
            !detail::is_valid_static_storage_type(table, member.value, field.reference) ||
            (field.immutable_null && (!field.reference || field.thread_static)) ||
            !storage.insert(field.id).second) {
            detail::unresolved(table, plan.entry, unknown_offset, "Inconsistent field identity");
        }
    }
    std::vector<std::size_t> method_order(plan.methods.size());
    for (std::size_t i = 0; i < plan.methods.size(); ++i) {
        detail::charge_review(work);
        method_order[i] = i;
    }
    if (method_order.size() > 1) {
        std::stable_sort(method_order.begin(), method_order.end(), [&](std::size_t a, std::size_t b) {
            return detail::compare_methods(table, ranks, plan.entry,
                                           plan.methods[a].id, plan.methods[b].id, work) < 0;
        });
    }
    for (const auto index : method_order) {
        const auto& item = plan.methods[index];
        detail::charge_review(work);
        const auto& instance = table.method(item.id);
        if (item.owner != instance.owner || item.definition != instance.definition ||
            !owners.count(item.owner) || item.checked.instructions.empty() ||
            !ready.insert(item.id).second) {
            detail::unresolved(table, item.id, unknown_offset, "Inconsistent method identity");
        }
    }
    if (!validate_service && table.scope().core_library().has_value()) {
        validate_service = plan.lifetime_enabled
            ? +[](const types::InstantiationTable& t, types::MethodId caller,
                  const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
                  if ((site.binding.service & 0x80000000u) != 0) return;
                  bcl::net10::validate_restricted_site(t, caller, site, checked);
              }
            : +[](const types::InstantiationTable& t, types::MethodId caller,
                  const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
                  bcl::net10::validate_restricted_site(t, caller, site, checked);
              };
    }
    detail::collect_obligations_ordered(table, plan, ranks, [&](const CallObligation& item) {
        if (item.kind == ObligationKind::StaticField && !storage.count(item.declaration)) {
            detail::unresolved(table, item.caller, item.il_offset, "Fixed field lacks storage");
        }
        if (item.target && (!ready.count(item.target) || table.method(item.target).owner != item.owner)) {
            detail::unresolved(table, item.caller, item.il_offset, "Fixed target lacks a verified body");
        }
    }, work, validate_service);
}

}  // namespace novaclr::prepare

#endif
