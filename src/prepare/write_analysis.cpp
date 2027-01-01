#include "write_analysis.h"
#include "write_fields.h"

#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/matrix_views.h"
#include "bcl/net10/platform_sync_services.h"
#include "bcl/net10/service_catalog.h"
#include "types/assignability.h"

#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace novaclr::prepare::detail {
namespace {
using types::MethodId;
using types::TypeId;

using DefinitionKey = std::pair<std::uint32_t, std::uint32_t>;

DefinitionKey definition_key(const types::InstantiationTable& table, MethodId id) {
    const auto def = table.method(id).definition;
    return {def.image, def.token};
}

void locate(Failure& failure, types::Definition method, std::uint32_t offset = unknown_offset) {
    if (failure.image_index == unknown_offset) {
        failure.token = method.token;
        failure.image_index = method.image;
        failure.file_offset = unknown_offset;
    }
    if (failure.image_index == method.image && !failure.token) failure.token = method.token;
    if (failure.il_offset == unknown_offset) failure.il_offset = offset;
}

void charge(std::uint32_t& remaining) {
    if (!remaining) throw Failure{Error::LimitExceeded, "Write analysis work limit exceeded"};
    --remaining;
}

bool is_frame_handle(types::InstantiationTable& table, TypeId id) {
    const auto core = table.scope().core_library();
    if (!core) return false;
    const auto& type = table.type(id);
    if (type.element || !type.arguments.empty() || !type.definition.token ||
        type.definition.image != *core) {
        return false;
    }
    return id == table.core_type("RuntimeArgumentHandle") ||
           id == table.core_type("ArgIterator");
}

bool is_plain_unmanaged_pointer_param(types::InstantiationTable& table, types::LayoutTable& layouts,
                                      TypeId id) {
    const auto& param = table.type(id);
    if (param.element != 0x0f || param.arguments.size() != 1) return false;
    const auto inner_id = param.arguments.front();
    const auto& inner = table.type(inner_id);
    if (inner.open_definition || inner.element == 0x01 || inner.element == 0x0e ||
        inner.element == 0x0f || inner.element == 0x10 || inner.element == 0x16 ||
        inner.element == 0x1b || inner.element == 0x1c || inner.element == 0x1d ||
        types::is_byref_like(table, inner_id)) {
        return false;
    }
    const bool fixed_prim = inner.element >= 2 && inner.element <= 13;
    const bool closed_val = !inner.element && table.is_value_type(inner_id);
    if (!fixed_prim && !closed_val) return false;
    try {
        const auto& sk = layouts.stack(inner_id);
        return sk.layout.size_bytes() > 0 && sk.layout.reference_offsets().empty() &&
               !sk.layout.contains_functions() && sk.borrow_offsets.empty();
    } catch (const Failure& failure) {
        if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) throw;
        return false;
    }
}

bool ordinary(types::InstantiationTable& table, types::LayoutTable& layouts, MethodId caller,
              MethodId target, std::uint32_t offset, std::uint32_t& remaining) {
    if (bcl::net10::is_matrix_view_caller(table, caller) ||
        bcl::net10::is_matrix_view_caller(table, target)) {
        return false;
    }
    const auto& method = table.method(target);
    const auto& scope = table.scope();
    const auto info = scope.image(method.definition.image).method(method.definition.token);
    if (!info.rva || (info.flags & 0x2400u) || (info.impl_flags & 0x1027u) || method.vararg) return false;
    const auto& result_type = table.type(method.result);
    const auto result = result_type.element;
    if (result_type.open_definition || result == 0x16 || result == 0x0f || result == 0x1b ||
        (!result && is_frame_handle(table, method.result))) {
        return false;
    }
    if (result == 0x10) {
        if (result_type.arguments.size() != 1) return false;
        const auto inner_id = result_type.arguments.front();
        const auto& inner = table.type(inner_id);
        if (inner.open_definition || inner.element == 0x0f || inner.element == 0x10 ||
            inner.element == 0x16 || inner.element == 0x1b ||
            (!inner.element && is_frame_handle(table, inner_id))) {
            return false;
        }
    }
    bool has_ptr_param = false;
    for (const auto id : method.parameters) {
        const auto& param = table.type(id);
        if (param.element == 0x0f) {
            if (!(method.flags & 0x10u) || !is_plain_unmanaged_pointer_param(table, layouts, id)) {
                return false;
            }
            has_ptr_param = true;
            continue;
        }
        if (param.open_definition || param.element == 0x16 || param.element == 0x1b) {
            return false;
        }
        if (param.element == 0x10) {
            if (param.arguments.size() != 1) return false;
            const auto& inner = table.type(param.arguments.front());
            if (inner.open_definition || inner.element == 0x0f || inner.element == 0x10 ||
                inner.element == 0x16 || inner.element == 0x1b) {
                return false;
            }
        }
    }
    if (has_ptr_param && scope.image(method.definition.image).body(method.definition.token).has_eh) {
        return false;
    }
    return bcl::net10::classify_planned_service(scope, table.method(caller).definition, method.definition,
                                                offset, remaining) ==
           bcl::net10::Service::Managed;
}

std::optional<TypeId> skip_init_referent(types::InstantiationTable& table, types::LayoutTable& layouts,
                                         MethodId caller, MethodId target, std::uint32_t offset,
                                         std::uint32_t& remaining) {
    const auto& method = table.method(target);
    if (!(method.flags & 0x10u) || method.vararg || method.arguments.size() != 1 ||
        method.parameters.size() != 1 || table.type(method.result).element != 1) {
        return std::nullopt;
    }
    const auto& scope = table.scope();
    if (!bcl::net10::matches_skip_init(scope, method.definition) ||
        bcl::net10::classify_planned_service(scope, table.method(caller).definition, method.definition,
                                             offset, remaining) != bcl::net10::Service::SkipInit) {
        return std::nullopt;
    }
    const auto& param = table.type(method.parameters.front());
    const auto referent = method.arguments.front();
    if (param.element != 0x10 || param.arguments.size() != 1 || param.arguments.front() != referent) {
        return std::nullopt;
    }
    const auto& inner = table.type(referent);
    if (inner.open_definition || inner.element == 0x0f || inner.element == 0x10 ||
        inner.element == 0x16 || inner.element == 0x1b || types::is_byref_like(table, referent)) {
        return std::nullopt;
    }
    try {
        if (!layouts.storage(referent).size_bytes()) return std::nullopt;
    } catch (const Failure& failure) {
        if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) throw;
        return std::nullopt;
    }
    return referent;
}

std::optional<TypeId> simd_lane_get_referent(types::InstantiationTable& table, types::LayoutTable& layouts,
                                             MethodId caller, MethodId target, std::uint32_t offset,
                                             std::uint32_t& remaining) {
    charge(remaining);
    const auto& method = table.method(target);
    if (!(method.flags & 0x10u) || method.vararg || method.arguments.size() != 1 ||
        method.parameters.size() != 2 || method.result != method.arguments.front() ||
        table.type(method.parameters[1]).element != 0x08u) {
        return std::nullopt;
    }
    const auto elem = table.type(method.result).element;
    if (!((elem >= 0x04u && elem <= 0x0du) || elem == 0x18u || elem == 0x19u)) {
        return std::nullopt;
    }
    const auto& param0 = table.type(method.parameters[0]);
    if (param0.element != 0x10u || param0.arguments.size() != 1) return std::nullopt;
    const auto referent = param0.arguments.front();
    const auto& inner = table.type(referent);
    if (inner.open_definition || inner.element || !table.is_value_type(referent) ||
        types::is_byref_like(table, referent)) {
        return std::nullopt;
    }
    if (bcl::net10::classify_planned_service(table.scope(), table.method(caller).definition,
                                             method.definition, offset, remaining) !=
        bcl::net10::Service::SimdLaneGet) {
        return std::nullopt;
    }
    try {
        const auto& sk = layouts.stack(referent);
        if (!sk.layout.size_bytes() || !sk.layout.reference_offsets().empty() ||
            sk.layout.contains_functions() || !sk.borrow_offsets.empty()) {
            return std::nullopt;
        }
    } catch (const Failure& failure) {
        if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) throw;
        return std::nullopt;
    }
    return referent;
}

std::optional<TypeId> lifetime_dependent_out_referent(types::InstantiationTable& table, MethodId caller,
                                                      MethodId target, std::uint32_t& remaining) {
    charge(remaining);
    const auto& method = table.method(target);
    if (!(method.flags & 0x10u) || method.vararg || !method.arguments.empty() ||
        method.parameters.size() != 2 || table.type(method.result).element != 0x1cu ||
        table.type(method.parameters[0]).element != 0x18u) {
        return std::nullopt;
    }
    const auto& out_param = table.type(method.parameters[1]);
    if (out_param.element != 0x10u || out_param.arguments.size() != 1) return std::nullopt;
    const auto referent = out_param.arguments.front();
    if (table.type(referent).element != 0x1cu) return std::nullopt;
    if (bcl::net10::classify_lifetime_service_at(table.scope(), table.method(caller).definition,
                                                 method.definition) !=
        bcl::net10::LifetimeService::DependentGetTargetAndDependent) {
        return std::nullopt;
    }
    return referent;
}

il::WriteArgument argument(types::InstantiationTable& table, TypeId type) {
    const auto& signature = table.type(type);
    if (signature.element != 0x10) return {};
    if (signature.arguments.size() != 1) throw Failure{Error::BadImage, "Invalid managed reference"};
    const auto id = signature.arguments.front();
    return {id, table.type(id).element};
}

struct Request {
    types::InstantiationTable& table;
    types::LayoutTable& layouts;
    MethodId method;
    std::uint32_t& remaining;
    const il::WriteSources& tracked;
    std::map<WriteKey, il::WriteSummary>& completed;
    std::set<WriteSite>& fixed;
    const std::set<DefinitionKey>& active;
    bool allow_lifetime = false;
    bool allow_platform_sync = false;
    WriteKey missing{};

    static TypeId resolve_type(void* context, std::uint32_t token) {
        auto& self = *static_cast<Request*>(context);
        charge(self.remaining);
        return self.table.bind_type(self.method, token);
    }

    static TypeId resolve_byref_view(void* context, std::uint32_t token, std::uint32_t offset,
                                     TypeId source_referent) {
        auto& self = *static_cast<Request*>(context);
        try {
            charge(self.remaining);
            const auto id = self.table.bind_method(self.method, token);
            return bcl::net10::matrix_readonly_view_target(
                self.table, self.layouts, id, source_referent);
        } catch (Failure& failure) {
            locate(failure, self.table.method(self.method).definition, offset);
            throw;
        }
    }

    static const il::WriteSummary* resolve_forward(void* context, std::uint32_t token, std::uint32_t offset,
                                                   bool virt, const il::WriteSources& observed) {
        auto& self = *static_cast<Request*>(context);
        try {
            charge(self.remaining);
            const auto id = self.table.bind_method(self.method, token);
            if (!virt && observed.size() == 1 && observed.front()) {
                if (self.allow_lifetime && self.allow_platform_sync) {
                    if (const auto referent =
                            bcl::net10::platform_sync_out_referent(self.table, id)) {
                        const WriteKey key{id, observed, true, true};
                        il::WriteSummary proc{};
                        proc.complete = true;
                        proc.reach_normal = true;
                        proc.returns_value = true;
                        proc.arguments.push_back({false, true, true, false, *referent, {}});
                        return &self.completed.try_emplace(key, std::move(proc)).first->second;
                    }
                }
                if (const auto referent =
                        skip_init_referent(self.table, self.layouts, self.method, id, offset, self.remaining)) {
                    const WriteKey key{id, observed, self.allow_lifetime, self.allow_platform_sync};
                    il::WriteSummary skip{};
                    skip.complete = true;
                    skip.reach_normal = true;
                    skip.returns_value = false;
                    skip.arguments.push_back({false, true, true, false, *referent, {}});
                    return &self.completed.try_emplace(key, std::move(skip)).first->second;
                }
            }
            if (!virt && observed.size() == 2 && observed[0] && !observed[1]) {
                if (const auto referent =
                        simd_lane_get_referent(self.table, self.layouts, self.method, id, offset, self.remaining)) {
                    const WriteKey key{id, observed, self.allow_lifetime, self.allow_platform_sync};
                    il::WriteSummary lane_get{};
                    lane_get.complete = true;
                    lane_get.reach_normal = true;
                    lane_get.returns_value = true;
                    lane_get.arguments = {{true, false, false, false, *referent, {}}, {}};
                    return &self.completed.try_emplace(key, std::move(lane_get)).first->second;
                }
            }
            if (self.allow_lifetime && !virt && observed.size() == 2 && !observed[0] && observed[1]) {
                if (const auto referent =
                        lifetime_dependent_out_referent(self.table, self.method, id, self.remaining)) {
                    const WriteKey key{id, observed, true, self.allow_platform_sync};
                    il::WriteSummary dep{};
                    dep.complete = true;
                    dep.reach_normal = true;
                    dep.returns_value = true;
                    dep.arguments = {{}, {false, true, true, false, *referent, {}}};
                    return &self.completed.try_emplace(key, std::move(dep)).first->second;
                }
            }
            if (!ordinary(self.table, self.layouts, self.method, id, offset, self.remaining)) return nullptr;
            if (virt) {
                if (!self.table.fixed_reference_method(id)) return nullptr;
                self.fixed.emplace(self.method, offset, id);
            }
            const WriteKey key{id, observed, self.allow_lifetime, self.allow_platform_sync};
            const auto known = self.completed.find(key);
            if (known != self.completed.end()) return &known->second;
            // Do not expand a generic cycle speculatively. An active
            // definition cannot supply evidence for a new instantiation.
            if (self.active.count(definition_key(self.table, id))) return nullptr;
            if (!std::get<0>(self.missing)) self.missing = key;
            return nullptr;
        } catch (Failure& failure) {
            locate(failure, self.table.method(self.method).definition, offset);
            throw;
        }
    }

    il::WriteSummary solve() {
        charge(remaining);
        const auto& target = table.method(method);
        const auto body = table.scope().image(target.definition.image).body(target.definition.token);
        il::WriteInput input;
        input.has_eh = !body.clauses.empty();
        for (const auto& clause : body.clauses) {
            charge(remaining);
            auto selector = clause.class_token_or_filter_offset;
            if (!clause.flags) selector = table.bind_type(method, selector);
            input.regions.push_back({clause.flags, clause.try_offset, clause.try_length,
                                     clause.handler_offset, clause.handler_length, selector});
        }
        WriteFields fields{table, layouts, method, remaining};
        fields.attach(input);
        input.il = body.il;
        input.local_count = table.write_local_count(method);
        input.max_stack = body.max_stack;
        input.returns_value = table.type(target.result).element != 1;
        input.context = this;
        input.resolve_type = resolve_type;
        input.resolve_forward = resolve_forward;
        input.resolve_byref_view = resolve_byref_view;
        if (!(target.flags & 0x10)) input.arguments.push_back(argument(table, table.this_type(target.owner)));
        for (const auto id : target.parameters) {
            charge(remaining);
            input.arguments.push_back(argument(table, id));
        }
        if (!tracked.empty()) {
            if (tracked.size() != input.arguments.size()) return {};
            for (std::size_t i = 0; i < tracked.size(); ++i) {
                if (!tracked[i]) input.arguments[i] = {};
                else if (!input.arguments[i].referent) return {};
            }
        }
        auto summary = il::summarize_writes(input, remaining);
        if (summary.complete) {
            const std::size_t base = (target.flags & 0x10u) ? 0u : 1u;
            for (std::size_t i = 0; i < target.parameters.size(); ++i) {
                const auto& param = table.type(target.parameters[i]);
                if (param.element == 0x0f && param.arguments.size() == 1 &&
                    base + i < summary.arguments.size()) {
                    // Unmanaged pointer parameters are never satisfied by an
                    // uninitialized local or treated as read-only; retain the
                    // conservative referent so sibling out-parameters can prove.
                    il::WriteEffect conservative{};
                    conservative.read_before_write = true;
                    conservative.must_write_normal = false;
                    conservative.may_write = true;
                    conservative.may_escape = true;
                    conservative.referent = param.arguments.front();
                    summary.arguments[base + i] = conservative;
                }
            }
        }
        return summary;
    }
};
}  // namespace

const il::WriteSummary* WriteAnalysis::query(types::InstantiationTable& table, types::LayoutTable& layouts, MethodId caller,
                                             MethodId target, std::uint32_t offset, std::uint32_t& remaining,
                                             WriteTarget mode, bool allow_lifetime, bool allow_platform_sync) {
    try {
        charge(remaining);
        if (allow_lifetime && allow_platform_sync) {
            if (const auto referent = bcl::net10::platform_sync_out_referent(table, target)) {
                const WriteKey root{target, {}, true, true};
                il::WriteSummary proc{};
                proc.complete = true;
                proc.reach_normal = true;
                proc.returns_value = true;
                proc.arguments.push_back({false, true, true, false, *referent, {}});
                return &completed_.try_emplace(root, std::move(proc)).first->second;
            }
        }
        if (!ordinary(table, layouts, caller, target, offset, remaining)) return nullptr;
    } catch (Failure& failure) {
        locate(failure, table.method(caller).definition, offset);
        throw;
    }
    if (mode == WriteTarget::Fixed && (table.method(target).flags & 0x40)) {
        fixed_.emplace(caller, offset, target);
    }
    const WriteKey root{target, {}, allow_lifetime, allow_lifetime && allow_platform_sync};
    const auto found = completed_.find(root);
    if (found != completed_.end()) return &found->second;

    // Visiting an active dependency provides no evidence. Retry a parent
    // only after its newly discovered dependency has a completed result.
    std::vector<WriteKey> pending{root};
    std::set<DefinitionKey> active{definition_key(table, target)};
    while (!pending.empty()) {
        const auto& key = pending.back();
        const auto method = std::get<0>(key);
        Request request{table, layouts, method, remaining, std::get<1>(key), completed_, fixed_, active,
                        std::get<2>(key), std::get<3>(key), {}};
        il::WriteSummary result;
        try {
            result = request.solve();
        } catch (Failure& failure) {
            locate(failure, table.method(method).definition);
            throw;
        }
        if (std::get<0>(request.missing)) {
            pending.push_back(request.missing);
            active.insert(definition_key(table, std::get<0>(request.missing)));
        } else {
            completed_.emplace(key, std::move(result));
            active.erase(definition_key(table, method));
            pending.pop_back();
        }
    }
    return &completed_.at(root);
}

}  // namespace novaclr::prepare::detail
