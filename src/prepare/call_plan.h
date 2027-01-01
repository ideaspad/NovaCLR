#ifndef NOVACLR_PREPARE_CALL_PLAN_H
#define NOVACLR_PREPARE_CALL_PLAN_H

#include "ir/checked.h"
#include "prepare/dispatch_plan.h"
#include "types/instantiation.h"

#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::prepare {

struct PlannedType {
    types::TypeId id, module;
    types::MethodId initializer;
    bool before_field_init;
    bool explicit_run = false;
};

struct PlannedField {
    types::FieldId id;
    types::TypeId owner;
    bool reference = false;
    bool immutable_null = false;
    bool thread_static = false;
};

struct PlannedMethod {
    types::MethodId id;
    types::TypeId owner;
    types::Definition definition;
    ir::CheckedMethod checked;
    std::uint32_t borrowed_calls = 0;
};

struct PlanLimits {
    std::uint32_t methods = 4096;
    std::uint32_t edges = 65536;
    std::uint32_t instructions = 1048576;
};

struct TypeTokenBinding {
    types::TypeId represented;
    types::TypeId handle;
};

// Only the normal metadata binder can supply the closed field. Keep the
// caller's original token separate from the declaration in the target image.
class FieldReference {
public:
    FieldReference(types::InstantiationTable& table, types::MethodId caller, std::uint32_t token)
        : table_(&table), caller_(caller), token_(token), field_(table.bind_field(caller, token)) {}

    types::FieldId id() const noexcept { return field_; }

    bool matches(const types::InstantiationTable& table, types::MethodId caller,
                 std::uint32_t token, types::FieldId field) const noexcept {
        return table_ == &table && caller_ == caller && token_ == token && field_ == field;
    }

    // Keep the verified result independent of the published root map.
    // The same token can occur with different permissions in one body.
    void record_address(const ir::ManagedSite& site) noexcept {
        offset_ = site.il_offset;
        kind_ = site.binding.value.kind;
        address_ = site.result;
    }

    bool matches_address(const ir::ManagedSite& site) const noexcept {
        return offset_ == site.il_offset && kind_ == site.binding.value.kind && address_ == site.result;
    }

    // Closed underlying scalar kind captured when binding an enum field.
    void record_enum(ir::Kind kind) noexcept { enum_kind_ = kind; }
    ir::Kind enum_kind() const noexcept { return enum_kind_; }

private:
    const types::InstantiationTable* table_;
    types::MethodId caller_;
    std::uint32_t token_;
    types::FieldId field_;
    std::uint32_t offset_ = UINT32_MAX;
    ir::Kind kind_ = ir::Kind::Void;
    ir::Kind enum_kind_ = ir::Kind::Void;
    ir::ValueType address_{};
};

// A signature-only call can consume a return summary only when the same
// closed, ordinary IL target survives in the executable graph.
class BorrowCall {
public:
    BorrowCall(types::InstantiationTable& table, types::MethodId caller, std::uint32_t token,
               std::uint32_t offset, std::uint32_t source, const ir::ManagedBinding& binding)
        : table_(&table), caller_(caller), token_(token), offset_(offset), source_(source), binding_(binding) {
        if (table.bind_method(caller, token) != binding.symbol) {
            throw Failure{Error::Unsupported, "Direct borrow target differs from declaration", unknown_offset, offset};
        }
    }

    const ir::ManagedBinding& binding() const noexcept { return binding_; }

    bool matches(const types::InstantiationTable& table, types::MethodId caller,
                 std::uint32_t token, const ir::ManagedSite& site) const noexcept {
        return table_ == &table && caller_ == caller && token_ == token && offset_ == site.il_offset &&
               source_ == site.source && binding_ == site.binding;
    }

private:
    const types::InstantiationTable* table_;
    types::MethodId caller_;
    std::uint32_t token_, offset_, source_;
    ir::ManagedBinding binding_;
};

// IDs remain relative to one live InstantiationTable. Vector positions
// describe discovery order, never identity. Modules precede member types.
struct CallPlan {
    types::MethodId entry;
    std::vector<PlannedType> types;
    std::vector<PlannedField> fields;
    std::vector<PlannedMethod> methods;
    // Outstanding nominal dependencies. No grants for layouts or members.
    std::vector<types::MissingBase> missing_bases;
    DispatchPlan dispatch;
    // Only materialized type tokens. Whole-chain projections carry no grant.
    std::map<std::pair<types::MethodId, std::uint32_t>, TypeTokenBinding> type_tokens;
    // Identity check only. A managed plan may not be applied to a second
    // instance directory, even if the numeric method IDs happen to match.
    const types::InstantiationTable* instances = nullptr;
    bool host_entry = false;
    bool lifetime_enabled = false;
    bool tracing_enabled = false;
    bool resources_enabled = false;
    bool platform_sync_enabled = false;
    bool resource_key_experiment = false;
    bool com_absent_experiment = false;
    types::Definition callback{};
    // Transient evidence for executable value-type field sites. Rebuilt
    // during preparation, never imported from a static package.
    std::map<std::pair<types::MethodId, std::uint32_t>, FieldReference> field_references;
    std::map<types::MethodId, std::map<std::uint32_t, BorrowCall>> borrow_calls;
};

// Recheck all explicitly nullable managed addresses before publication.
// Borrow ownership, access rights and GC obligations remain independent.
void validate_null_borrows(const types::InstantiationTable& table,
                           const CallPlan& plan, std::uint32_t& remaining);

// Both ends of a replacing call must have this exact scalar IL shape.
// The planner and the completed edge check share the metadata policy.
bool ordinary_transfer_method(const types::InstantiationTable& table,
                              const types::MethodInstance& method);

// The caller resolves the entry in a sealed target-compatible directory.
// This operation verifies the finite direct-call region. Failure can leave
// interned descriptors but never runnable code, storage or initializer state.
CallPlan plan_calls(types::InstantiationTable& types, types::MethodId entry,
                    PlanLimits limits = {});

}  // namespace novaclr::prepare

#endif
