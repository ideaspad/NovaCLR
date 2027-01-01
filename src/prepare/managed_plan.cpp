#include "managed_plan.h"

#include "bcl/net10/alignment_projection.h"
#include "bcl/net10/arg_iterator.h"
#include "bcl/net10/argument_frames.h"
#include "bcl/net10/array_identity.h"
#include "bcl/net10/array_type_query.h"
#include "bcl/net10/storage_views.h"
#include "bcl/net10/zero_window.h"
#include "bcl/net10/atomic_view.h"
#include "bcl/net10/assembly_query.h"
#include "bcl/net10/bit_cast.h"
#include "bcl/net10/bitconverter_write.h"
#include "bcl/net10/class_constructor.h"
#include "bcl/net10/field_span.h"
#include "bcl/net10/clone_view.h"
#include "bcl/net10/configuration_facts.h"
#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/fail_fast.h"
#include "bcl/net10/inline_element.h"
#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/matrix_views.h"
#include "bcl/net10/platform_sync_services.h"
#include "bcl/net10/resource_services.h"
#include "bcl/net10/tracing_services.h"
#include "bcl/net10/object_hash.h"
#include "bcl/net10/pinned_move.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/simd_views.h"
#include "bcl/net10/span_address_ops.h"
#include "bcl/net10/span_return.h"
#include "bcl/net10/stack_span.h"
#include "bcl/net10/resource_reader.h"
#include "bcl/net10/windows_locale_site.h"
#include "bcl/net10/string_borrow.h"
#include "bcl/net10/string_constructor.h"
#include "bcl/net10/readonly_bytes.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/type_queries.h"
#include "field_facts.h"
#include "vector_returns.h"
#include "enumeration_proof.h"
#include "managed_calli.h"
#include "types/delegate_target.h"
#include "il/verify.h"
#include "metadata/string_literal.h"
#include "plan_graph.h"
#include "write_fields.h"
#include "borrow_constructor.h"
#include "write_analysis.h"
#include "virtual_writer.h"
#include "prepare/local_alloc.h"
#include "prepare/pinned_string.h"
#include "prepare/stack_struct_view.h"
#include "prepare/runtime_type.h"
#include "types/assignability.h"
#include "types/stack_reference.h"
#include "types/layout_table.h"
#include "types/readonly_field.h"
#include "types/static_dispatch.h"

namespace novaclr::prepare {

ir::Kind simple_element_kind(std::uint8_t element) noexcept {
    using ir::Kind;
    switch (element) {
    case 0x02: case 0x03: case 0x04: case 0x05:
    case 0x06: case 0x07: case 0x08: case 0x09: return Kind::I32;
    case 0x0a: case 0x0b: return Kind::I64;
    case 0x0c: return Kind::F32;
    case 0x0d: return Kind::F64;
    case 0x18: case 0x19: return Kind::NativeInt;
    case 0x0e: case 0x1c: case 0x1d: return Kind::Ref;
    default: return Kind::Void;
    }
}

namespace {
using namespace detail;
using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ValueType;

// The IL offset describes the outer instruction. A metadata row and its file
// offset in a different image must stay together across a forwarding edge.
void locate_call(Failure& failure, types::Definition caller, Index offset) {
    if (failure.image_index == unknown_offset || failure.image_index == caller.image ||
        !failure.token || failure.file_offset == unknown_offset) {
        if (failure.image_index != caller.image) failure.file_offset = unknown_offset;
        failure.token = caller.token;
        failure.image_index = caller.image;
    }
    failure.il_offset = offset;
}

// Inspect the raw declaration as well as its closed type. A same-named
// method in a different module, a marshaler or another convention must
// never inherit a callback grant. No module search or native resolution.
bool callback_import(const types::InstantiationTable& table, MethodId id) {
    const auto& method = table.method(id);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (scope.is_framework(def.image) || !method.arguments.empty() ||
        !table.type(method.owner).arguments.empty() || method.parameters.size() != 1 ||
        table.type(method.result).element != 8 || method.result != method.parameters.front()) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    const auto sig = info.signature;
    const auto& rows = image.tables();
    if (info.flags != 0x2096 || info.impl_flags != 0x80 || info.rva ||
        (rows.column(info.owner, 0) & 7) != 1 || sig.size != 4 || sig.data[0] ||
        sig.data[1] != 1 || sig.data[2] != 8 || sig.data[3] != 8) {
        return false;
    }
    const auto first = rows.column(def.token, 5);
    const auto last = (def.token & 0xffffffu) == rows.rows(6)
        ? rows.rows(8) + 1 : rows.column(def.token + 1, 5);
    for (auto i = first; i < last; ++i) {
        if (rows.column(0x08000000u | i, 0)) {
            return false; // No in/out, default or marshaling attributes.
        }
    }
    const auto forwarded = ((def.token & 0xffffffu) << 1) | 1;
    bool found = false;
    for (Index i = 1; i <= rows.rows(28); ++i) {
        const auto row = 0x1c000000u | i;
        if (rows.column(row, 1) != forwarded) {
            continue;
        }
        const auto module = 0x1a000000u | rows.column(row, 3);
        if (found || rows.column(row, 0) != 0x201 ||
            rows.string(rows.column(row, 2)) != "invoke_i32" ||
            rows.string(rows.column(module, 0)) != "NCR_HOST") {
            return false;
        }
        found = true;
    }
    return found;
}

bool allows_lifetime_hierarchy(const types::BindingScope& scope, types::InstantiationTable& table,
                               types::TypeId type, bool allow_tracing = false) {
    const auto object_type = table.core_type("Object");
    for (unsigned depth = 0; depth < 64u && type; ++depth) {
        if (type == object_type) {
            return true;
        }
        const auto def = table.type(type).definition;
        if (!def.token) {
            return false;
        }
        if (scope.is_framework(def.image)) {
            const auto boundary = bcl::net10::classify_lifetime_boundary(scope, def);
            const bool allowed = boundary == bcl::net10::LifetimeBoundary::RuntimeLifetime ||
                (allow_tracing && boundary == bcl::net10::LifetimeBoundary::PlatformEventTracing);
            if (!allowed) {
                return false;
            }
        }
        type = table.base_type(type);
    }
    return false;
}

void validate_site_allow_lifetime(const types::InstantiationTable& table, types::MethodId caller,
                                  const ir::ManagedSite& site,
                                  const ir::CheckedMethod* checked = nullptr) {
    if ((site.binding.service & bcl::net10::lifetime_service_flag) != 0) {
        return;  // Checked with exact LifetimeSiteOptions / TracingService rules below.
    }
    bcl::net10::validate_restricted_site(table, caller, site, checked);
}

class ManagedPlanner : public PlanGraph {
public:
    ManagedPlanner(types::InstantiationTable& table, PlanLimits limits, const types::DelegateTargets& known,
                   const std::set<types::TypeId>& receivers, MethodId entry,
                   bool allow_lifetime = false, LifetimePlanOptions lifetime_options = {},
                   bool allow_tracing = false, const types::DelegateTargets& known_functions = {},
                   bool allow_resources = false, bool allow_platform_sync = false)
        : PlanGraph(table, limits), layouts_(table),
          field_facts_(table, 8u, allow_lifetime && allow_platform_sync),
          delegates_(known),
          functions_known_(known_functions),
          allow_lifetime_(allow_lifetime),
          allow_tracing_(allow_lifetime && allow_tracing),
          allow_resources_(allow_lifetime && allow_resources),
          allow_platform_sync_(allow_lifetime && allow_platform_sync),
          lifetime_options_{allow_lifetime && lifetime_options.resource_key_experiment,
                            allow_lifetime && lifetime_options.com_absent_experiment},
          virtuals_(&receivers, entry) {}

    static CallPlan plan(types::InstantiationTable& table, PlanLimits limits, const types::DelegateTargets& known,
                         const std::set<types::TypeId>& receivers, MethodId entry,
                         bool host = false, Definition callback = {},
                         bool allow_lifetime = false, LifetimePlanOptions lifetime_options = {},
                         bool allow_tracing = false,
                         const types::DelegateTargets& known_functions = {},
                         bool allow_resources = false, bool allow_platform_sync = false) {
        // The provisional plan owns publication capacity only while alive.
        // A second pass gets the same capacity but spends the balance of the
        // first pass's analysis budgets. No caller facts survive the retry.
        Index work;
        Index substitutions;
        FieldFacts::Budget fields;
        DispatchClosure::Budget dispatch;
        {
            ManagedPlanner first(table, limits, known, receivers, entry,
                                 allow_lifetime, lifetime_options, allow_tracing, known_functions,
                                 allow_resources, allow_platform_sync);
            if (first.attempt(entry, host, callback)) return std::move(first.plan_);
            work = first.remaining_work_;
            substitutions = first.substitutions_.remaining_work();
            fields = first.field_facts_.remaining();
            dispatch = first.virtuals_.remaining();
        }
        ManagedPlanner retry(table, limits, known, receivers, entry,
                             allow_lifetime, lifetime_options, allow_tracing, known_functions,
                             allow_resources, allow_platform_sync);
        retry.remaining_work_ = work;
        retry.substitutions_.limit_work(substitutions);
        retry.field_facts_.restrict_budget(fields);
        retry.virtuals_.restrict_budget(dispatch);
        retry.enumeration_.disable();
        if (!retry.attempt(entry, host, callback)) {
            throw Failure{Error::InternalError, "Inactive field proof requested a second pass"};
        }
        return std::move(retry.plan_);
    }

private:
    [[nodiscard]] bool attempt(MethodId entry, bool host, Definition callback) {
        plan_.host_entry = host;
        plan_.callback = callback;
        plan_.lifetime_enabled = allow_lifetime_;
        plan_.tracing_enabled = allow_tracing_;
        plan_.resources_enabled = allow_resources_;
        plan_.platform_sync_enabled = allow_platform_sync_;
        plan_.resource_key_experiment = allow_lifetime_ && lifetime_options_.resource_key_experiment;
        plan_.com_absent_experiment = allow_lifetime_ && lifetime_options_.com_absent_experiment;
        // Validate the authenticated core before any managed effect, including
        // construction. The actual .ctor body still enters the common verifier.
        const bcl::CoreBootstrap core(table_);
        exception_type_ = core.type(bcl::CoreType::Exception);
        argument_handle_ = table_.core_type("RuntimeArgumentHandle");
        argument_iterator_ = table_.core_type("ArgIterator");
        std::vector<ir::Fact> entry_inputs;
        if (allow_lifetime_) {
            const auto& entry_method = table_.method(entry);
            if (!(entry_method.flags & 0x10u) && !table_.is_value_type(entry_method.owner)) {
                entry_inputs.resize(entry_method.parameters.size() + 1);
                entry_inputs[0] = ir::Fact{ir::FactKind::NonNull};
            }
        }
        build(entry, [this](const types::MethodInstance& method) {
            return verify(method);
        }, allow_lifetime_ ? validate_site_allow_lifetime : bcl::net10::validate_restricted_site,
            std::move(entry_inputs));
        if (allow_lifetime_) {
            for (const auto& method : plan_.methods) {
                for (const auto& site : method.checked.sites) {
                    if (bcl::net10::is_platform_sync_service_tag(site.binding.service)) {
                        if (!allow_platform_sync_ ||
                            !bcl::net10::valid_platform_sync_service_site(table_, method.id, site)) {
                            const auto def = table_.method(method.id).definition;
                            throw Failure{Error::Unsupported, "Unproven platform/sync service consumer",
                                          unknown_offset, site.il_offset, def.token, 0, def.image};
                        }
                    } else if (bcl::net10::is_resource_service_tag(site.binding.service)) {
                        if (!allow_resources_ || !bcl::net10::valid_resource_service_site(table_, method.id, site)) {
                            const auto def = table_.method(method.id).definition;
                            throw Failure{Error::Unsupported, "Unproven resource service consumer",
                                          unknown_offset, site.il_offset, def.token, 0, def.image};
                        }
                    } else if (bcl::net10::is_tracing_service_tag(site.binding.service)) {
                        if (!allow_tracing_ || !bcl::net10::valid_tracing_service_site(table_, method.id, site)) {
                            const auto def = table_.method(method.id).definition;
                            throw Failure{Error::Unsupported, "Unproven tracing service consumer",
                                          unknown_offset, site.il_offset, def.token, 0, def.image};
                        }
                    } else if ((site.binding.service & bcl::net10::lifetime_service_flag) != 0 &&
                               !bcl::net10::valid_lifetime_service_site(table_, method.id, site, lifetime_options_)) {
                        const auto def = table_.method(method.id).definition;
                        throw Failure{Error::Unsupported, "Unproven lifetime service consumer",
                                      unknown_offset, site.il_offset, def.token, 0, def.image};
                    }
                }
            }
        }
        if (!waiting_returns_.empty()) {
            const auto& [caller, request] = *waiting_returns_.begin();
            unresolved(table_, caller, request.second, "Unresolved direct borrow return");
        }
        for (const auto& [caller, calls] : plan_.borrow_calls) {
            charge_review(remaining_work_);
            plan_.methods[positions_.at(caller)].borrowed_calls = static_cast<Index>(calls.size());
        }
        virtuals_.finish(plan_.dispatch);
        for (const auto& [caller, entries] : virtual_borrow_returns_) {
            const auto pos = positions_.find(caller);
            if (pos == positions_.end()) continue;
            const auto& code = plan_.methods[pos->second].checked.instructions;
            for (const auto& site : entries) {
                charge_review(remaining_work_);
                if (!(table_.method(site.declaration).flags & 0x0040u)) {
                    const auto def = table_.method(caller).definition;
                    throw Failure{Error::Unsupported, "Incompatible virtual borrow declaration",
                                  unknown_offset, site.offset, def.token, 0, def.image};
                }
                const auto inst = std::lower_bound(code.begin(), code.end(), site.offset,
                    [](const ir::Instruction& ins, Index target) { return ins.il_offset < target; });
                if (inst == code.end() || inst->il_offset != site.offset) continue;
                const bool ro_result = is_readonly_byref_like(site.result);
                for (const auto& [key, target] : plan_.dispatch.targets()) {
                    charge_review(remaining_work_);
                    const auto& [k_caller, k_offset, k_decl, k_receiver] = key;
                    (void)k_receiver;
                    if (k_caller != caller || k_offset != site.offset ||
                        k_decl != site.declaration) {
                        continue;
                    }
                    const auto found = returns_.find(target.method);
                    if (found == returns_.end()) {
                        const auto def = table_.method(caller).definition;
                        throw Failure{Error::Unsupported, "Unproven virtual borrow return target",
                                      unknown_offset, site.offset, def.token, 0, def.image};
                    }
                    const auto& p = found->second;
                    const bool valid = !p.arguments && !p.values && !p.embedded && !p.indirect &&
                        !p.null_location && !p.null_aliases && !p.empty_value &&
                        (p.objects || p.heap_object) &&
                        (!p.readonly || (ro_result && p.readonly_owner == site.result));
                    if (!valid) {
                        const auto def = table_.method(caller).definition;
                        throw Failure{Error::Unsupported, "Virtual borrow return violates lifetime bounds",
                                      unknown_offset, site.offset, def.token, 0, def.image};
                    }
                }
            }
        }
        virtual_writers_.finish(plan_, table_, layouts_, writes_, remaining_work_);
        constrained_readonly_.finish(plan_, table_, layouts_, writes_, remaining_work_);
        if (!enumeration_.validate(plan_)) return false;
        std::vector<bcl::net10::StringMethod> methods;
        for (const auto& method : plan_.methods) methods.push_back({method.id, &method.checked});
        bcl::net10::validate_string_construction(table_, methods);
        validate_null_borrows(table_, plan_, remaining_work_);
        // A definite assignment proof on a virtual slot is valid only if
        // every admitted receiver enters that very body, including those
        // discovered after the caller was first verified.
        for (const auto& [key, target] : plan_.dispatch.targets()) {
            const auto& [caller, offset, declaration, receiver] = key;
            if (writes_.requires_same_body(caller, offset, declaration) && target.method != declaration) {
                const auto def = table_.method(caller).definition;
                throw Failure{Error::Unsupported, "Virtual writer proof changed target",
                              unknown_offset, offset, def.token, 0, def.image};
            }
        }
        validate_forbid_raw_bytes();
        plan_.instances = &table_;
        if (callback.token) {
            bool used = false;
            for (const auto& method : plan_.methods) {
                for (const auto& site : method.checked.sites) {
                    used |= site.binding.host_callback;
                }
            }
            if (!used) {
                reject(Error::Unsupported, "Callback grant does not match the verified call graph");
            }
        }
        return true;
    }

private:
    MethodId approved_callback_ = 0; // At most one import in this invocation's sealed scope.
    types::LayoutTable layouts_;
    FieldFacts field_facts_;
    VectorReturns vector_returns_{table_};
    WriteAnalysis writes_;
    EnumerationProof enumeration_;
    const types::DelegateTargets& delegates_;
    std::set<TypeId> admitted_delegates_;
    const types::DelegateTargets& functions_known_;
    std::set<TypeId> admitted_functions_;
    // Capturing an address is not a call. Keep the lexical method and token
    // for generic substitution checks when an Invoke edge is later found.
    using Capture = std::tuple<MethodId, MethodId, Index>;
    std::map<TypeId, std::set<Capture>> pending_captures_;
    std::map<TypeId, std::vector<VirtualEdge>> pending_virtuals_;
    bcl::net10::StorageViews views_;
    RuntimeTypeView runtime_type_;
    PinnedStringView pinned_string_;
    StackStructView stack_struct_view_;
    bcl::net10::InlineProjection inline_;
    std::optional<bcl::net10::PinnedMoveProof> pinned_;
    std::optional<bcl::net10::CloneView> clone_;
    std::optional<bcl::net10::WindowsLanguageProof> language_;
    std::optional<bcl::net10::LifetimeWrapperProof> lifetime_wrapper_;
    std::optional<bcl::net10::TracingWrapperProof> tracing_wrapper_;
    std::optional<bcl::net10::ResourceWrapperProof> resource_wrapper_;
    std::optional<bcl::net10::PlatformSyncWrapperProof> platform_sync_wrapper_;
    bcl::net10::ArgIteratorProof iterator_;
    bool allow_lifetime_ = false;
    bool allow_tracing_ = false;
    bool allow_resources_ = false;
    bool allow_platform_sync_ = false;
    bcl::net10::LifetimeSiteOptions lifetime_options_{};
    TypeId argument_handle_ = 0;
    TypeId argument_iterator_ = 0;
    std::map<MethodId, Index> optional_floor_;
    TypeId exception_type_ = 0;
    DispatchClosure virtuals_;
    struct VirtualBorrowReturn {
        Index offset = 0;
        MethodId declaration = 0;
        TypeId result = 0;
    };
    VirtualWriters virtual_writers_;
    ConstrainedReadonly constrained_readonly_;
    std::map<MethodId, std::vector<VirtualBorrowReturn>> virtual_borrow_returns_;
    std::map<TypeId, il::ReturnOrigins> virtual_borrow_summaries_;
    std::map<Index, Index> borrow_call_tokens_;
    // Key the factory by the actual newobj declaration. Different string
    // constructors may appear together in the same verified caller.
    std::map<MethodId, MethodId> string_factories_;
    MethodId string_factory_ = 0; // Only the span factory owns span_reference_.
    MethodId string_allocator_ = 0;
    MethodId span_reference_ = 0;
    MethodId terminal_marshaller_ = 0;
    std::map<MethodId, TypeId> stack_span_elements_;
    bcl::net10::StackWindow stack_window_;
    LocalAllocPlan local_alloc_;
    bcl::net10::RvaSpanPlan rva_spans_;
    std::optional<bcl::net10::ResourceIndex> resource_index_;
    MethodId resource_read_ = 0;
    bool class_wrapper_ = false;
    FunctionSites functions_;
    struct Declaration {
        Index token;
        TypeId receiver;
    };
    std::map<Index, std::pair<MethodId, const il::WriteSummary*>> writer_candidates_;
    std::map<Index, std::set<TypeId>> forbid_candidates_;
    std::set<TypeId> forbid_raw_bytes_;
    std::map<Index, Declaration> calls_;
    bool bit_cast_ = false;
    std::map<MethodId, FunctionProducer> function_producers_;
    std::set<std::pair<MethodId, Index>> charged_edges_;

    // Return provenance is checked before value folding, so it must be
    // stable across weaker inputs. Only completed proofs can wake readers.
    std::map<MethodId, il::ReturnOrigins> returns_;
    std::map<MethodId, std::pair<MethodId, Index>> waiting_returns_;
    std::map<MethodId, std::set<MethodId>> return_readers_;

    static std::optional<il::ReturnOrigins> span_return_origins(const types::InstantiationTable& table,
                                                                MethodId id, bcl::net10::SpanReturnKind kind) {
        using bcl::net10::SpanReturnKind;
        const auto result = table.method(id).result;
        switch (kind) {
        case SpanReturnKind::FromArgument:
            return il::ReturnOrigins{1};
        case SpanReturnKind::FromReadonlyArgument: {
            il::ReturnOrigins origins;
            origins.arguments = 1;
            origins.readonly = true;
            origins.readonly_owner = result;
            return origins;
        }
        case SpanReturnKind::FromObject: {
            il::ReturnOrigins origins;
            origins.objects = 1;
            origins.empty_value = true;
            return origins;
        }
        case SpanReturnKind::FromReadonlyObject: {
            il::ReturnOrigins origins;
            origins.objects = 1;
            origins.empty_value = true;
            origins.readonly = true;
            origins.readonly_owner = result;
            return origins;
        }
        case SpanReturnKind::FromEmbedded: {
            il::ReturnOrigins origins;
            origins.embedded = 1;
            origins.readonly = true;
            origins.readonly_owner = result;
            return origins;
        }
        case SpanReturnKind::FromInstance: {
            il::ReturnOrigins origins;
            origins.indirect = 1;
            if (bcl::net10::read_only_span(table, result)) {
                origins.readonly = true;
                origins.readonly_owner = result;
            }
            return origins;
        }
        default:
            return std::nullopt;
        }
    }

    bool is_readonly_byref_like(TypeId id, unsigned depth = 8u) {
        if (!id || !depth) return false;
        if (bcl::net10::read_only_span(table_, id)) return true;
        if (!table_.is_value_type(id) || !types::is_byref_like(table_, id)) return false;
        const auto& stack = layouts_.stack(id);
        if (stack.borrow_offsets.empty()) return false;
        bool saw_borrow = false;
        for (const auto fid : table_.instance_fields(id)) {
            const auto ftype = table_.field(fid).value;
            const auto& info = table_.type(ftype);
            if (info.element == 0x10u) return false;
            if (!info.element && table_.is_value_type(ftype) && types::is_byref_like(table_, ftype) &&
                !layouts_.stack(ftype).borrow_offsets.empty()) {
                if (!is_readonly_byref_like(ftype, depth - 1u)) return false;
                saw_borrow = true;
            }
        }
        return saw_borrow;
    }

    bool is_byref_like_ctor(MethodId id) {
        if (!id) return false;
        const auto& target = table_.method(id);
        if ((target.flags & 0x10u) || (target.flags & 0x1800u) != 0x1800u || target.vararg ||
            table_.type(target.result).element != 0x01u || !table_.is_value_type(target.owner) ||
            !types::is_byref_like(table_, target.owner)) {
            return false;
        }
        const auto info = scope_.image(target.definition.image).method(target.definition.token);
        if (!info.rva || info.name != ".ctor") return false;
        const bool frame = target.owner == argument_handle_ || target.owner == argument_iterator_;
        return frame || !layouts_.stack(target.owner).borrow_offsets.empty();
    }

    static const il::ReturnOrigins* lookup_return(void* context, const ManagedBinding& call,
                                                 const il::Decoded& ins, Index source) {
        auto& self = *static_cast<ManagedPlanner*>(context);
        const auto& target = self.table_.method(call.symbol);
        const bool is_static = (target.flags & 0x10u) != 0;
        if (ins.code == il::Code::Callvirt) {
            const bool virtual_ref = !call.constructor && !is_static &&
                (target.flags & 0x0040u) != 0 && !(target.flags & 0x2010u) &&
                call.owner.kind == Kind::Ref && call.owner.type != 0 &&
                !call.owner.readonly_byref && !call.readonly_receiver &&
                !self.table_.is_value_type(target.owner) &&
                types::can_cast(self.table_, call.owner.type, target.owner) &&
                !target.vararg && target.parameters.size() == call.parameters.size() &&
                call.value.kind == Kind::Value && call.value.type == target.result &&
                types::is_byref_like(self.table_, target.result) &&
                !self.layouts_.stack(target.result).borrow_offsets.empty() &&
                std::all_of(call.parameters.begin(), call.parameters.end(), [](ValueType p) {
                    return p.kind == Kind::I32 || p.kind == Kind::I64 ||
                           p.kind == Kind::NativeInt || p.kind == Kind::F32 ||
                           p.kind == Kind::F64 || p.kind == Kind::Ref;
                });
            if (!virtual_ref) {
                reject(Error::Unsupported, "Incompatible virtual borrow declaration");
            }
            self.virtual_borrow_returns_[self.current_].push_back(
                {ins.il_offset, call.symbol, target.result});
            const bool ro = self.is_readonly_byref_like(target.result);
            auto& summary = self.virtual_borrow_summaries_[target.result];
            summary = {};
            summary.heap_object = true;
            summary.readonly = ro;
            summary.readonly_owner = ro ? target.result : 0;
            return &summary;
        }
        const bool static_call = !call.constructor && is_static && call.owner.kind == Kind::Void &&
            !call.readonly_receiver;
        const bool ref_instance = !call.constructor && !is_static && !(target.flags & 0x2410u) &&
            call.owner.kind == Kind::Ref && call.owner.type != 0 &&
            !call.owner.readonly_byref && !call.readonly_receiver &&
            !self.table_.is_value_type(target.owner) &&
            types::can_cast(self.table_, call.owner.type, target.owner);
        const bool value_instance = !call.constructor && !is_static && !(target.flags & 0x2450u) &&
            call.owner.kind == Kind::Value && call.owner.type != 0 &&
            !call.owner.readonly_byref && call.owner.type == target.owner &&
            self.table_.is_value_type(target.owner) &&
            (call.value.kind == Kind::Value || call.value.kind == Kind::ByRef);
        const bool value_ctor = call.constructor && !is_static && !(target.flags & 0x2450u) &&
            call.owner.kind == Kind::Value && call.owner.type != 0 &&
            !call.owner.readonly_byref && call.owner.type == target.owner &&
            call.value == call.owner && self.table_.is_value_type(target.owner) &&
            self.table_.type(target.result).element == 0x01u;
        if (!(static_call || ref_instance || value_instance || value_ctor) || target.vararg ||
            target.parameters.size() != call.parameters.size()) {
            reject(Error::Unsupported, "Incompatible direct borrow declaration");
        }
        if (call.value.kind == Kind::ByRef) {
            if (target.read_only_index != call.value.readonly_byref) {
                reject(Error::Unsupported, "Incompatible direct borrow declaration");
            }
        } else if (call.value.kind == Kind::Value) {
            const auto value_type = value_ctor ? target.owner : target.result;
            const bool frame = value_type == self.argument_handle_ ||
                               value_type == self.argument_iterator_;
            if (!types::is_byref_like(self.table_, value_type) ||
                (!frame && self.layouts_.stack(value_type).borrow_offsets.empty())) {
                reject(Error::Unsupported, "Incompatible direct borrow declaration");
            }
        } else {
            reject(Error::Unsupported, "Incompatible direct borrow declaration");
        }
        const auto found = self.returns_.find(call.symbol);
        if (found == self.returns_.end()) return nullptr;
        auto& calls = self.plan_.borrow_calls[self.current_];
        calls.try_emplace(ins.il_offset, self.table_, self.current_, ins.operand, ins.il_offset, source, call);
        self.borrow_call_tokens_[ins.il_offset] = ins.operand;
        return &found->second;
    }

    void finish_return(const il::BorrowReview& review) {
        charge_review(remaining_work_);
        if (const auto prior = waiting_returns_.find(current_); prior != waiting_returns_.end()) {
            return_readers_[prior->second.first].erase(current_);
            waiting_returns_.erase(prior);
        }
        if (review.missing) {
            if (returns_.count(current_)) reject(Error::Unsupported, "Lost direct borrow proof");
            waiting_returns_.emplace(current_, std::make_pair(review.missing, review.offset));
            return_readers_[review.missing].insert(current_);
            const bool need_ctor_reverify = positions_.count(review.missing) &&
                !returns_.count(review.missing) && is_byref_like_ctor(review.missing);
            if (review.missing != current_ && !pending_.count(review.missing) &&
                (!positions_.count(review.missing) || need_ctor_reverify)) {
                try {
                    if (review.token && !positions_.count(review.missing)) {
                        add_call(review.missing, review.token);
                    } else if (need_ctor_reverify) {
                        if (pending_.insert(review.missing).second) {
                            queue_.push_back(review.missing);
                        }
                    } else {
                        enqueue(review.missing);
                    }
                } catch (Failure& failure) {
                    locate_call(failure, table_.method(current_).definition, review.offset);
                    throw;
                }
            }
            return;
        }
        const auto [proof, first] = returns_.emplace(current_, review.origins);
        if (!first && !(proof->second == review.origins)) {
            reject(Error::Unsupported, "Direct borrow proof changed after verification");
        }
        const auto found = return_readers_.find(current_);
        if (found == return_readers_.end()) return;
        for (const auto caller : found->second) {
            charge_review(remaining_work_);
            if (pending_.insert(caller).second) queue_.push_back(caller);
        }
    }

    ValueType describe(TypeId id, bool executable = true) {
        const auto& type = table_.type(id);
        const auto simple = simple_element_kind(type.element);
        if (simple != Kind::Void) return {simple, id};
        switch (type.element) {
        case 0x01: return {};
        case 0x16: return {Kind::TypedRef, id};
        case 0x1b: return {Kind::Function, id};
        case 0x10:
            if (type.arguments.size() != 1 || table_.type(type.arguments[0]).element == 1) {
                reject(Error::BadImage, "Invalid managed reference type");
            }
            return {Kind::ByRef, type.arguments.front()};
        case 0x0f:
            if (type.arguments.size() != 1) {
                reject(Error::BadImage, "Invalid pointer type");
            }
            if (!executable) {
                return {Kind::NativeInt, id};
            }
            reject(Error::Unsupported, "Unrepresented managed value type");
        case 0:
            if (!table_.is_value_type(id)) {
                return {Kind::Ref, id};
            }
            if (table_.base_type(id) == table_.core_type("Enum")) {
                layouts_.storage(id);
                const auto field = table_.instance_fields(id).at(0);
                const auto underlying = describe(table_.field(field).value);
                return {underlying.kind, id};
            }
            // Pure signature checking propagates exact nominal types.
            // A physical slot, field, array or active call needs a layout.
            if (executable) {
                layouts_.stack(id);
            }
            return {Kind::Value, id};
        default:
            reject(Error::Unsupported, "Unrepresented managed value type");
        }
    }

    static bool compatible(void* context, ValueType actual, ValueType expected) {
        if (actual.kind != expected.kind) {
            return false;
        }
        if (actual.kind == Kind::ByRef) {
            return actual.type && actual.type == expected.type &&
                   (!actual.readonly_byref || expected.readonly_byref);
        }
        if (actual.kind == Kind::Ref) {
            return actual.type == 0 || (expected.type != 0 &&
                types::can_cast(static_cast<ManagedPlanner*>(context)->table_,
                                actual.type, expected.type));
        }
        if (actual.kind == Kind::Function) {
            return actual.type != 0 && actual.type == expected.type;
        }
        // Constants and intermediate numeric results can have no nominal
        // TypeId. Precision is still part of the checked stack kind.
        if (actual.kind == Kind::F32 || actual.kind == Kind::F64) {
            return !actual.type || !expected.type || actual.type == expected.type;
        }
        return actual.type == expected.type || actual.kind == Kind::I32 ||
               actual.kind == Kind::I64 || actual.kind == Kind::NativeInt;
    }

    void regions(il::ManagedInput& input, const metadata::MethodBody& body) {
        for (const auto& clause : body.clauses) {
            auto selector = clause.class_token_or_filter_offset;
            if (clause.flags == 0) {
                selector = table_.bind_type(current_, selector);
                types::validate_constraints(table_, selector);
                if (describe(selector).kind != Kind::Ref) {
                    reject(Error::BadImage, "Catch handler requires a reference type");
                }
            }
            input.regions.push_back({clause.flags, clause.try_offset, clause.try_length,
                                     clause.handler_offset, clause.handler_length, selector});
        }
    }

    void prepare_object_allocation(TypeId type) {
        if (!allow_lifetime_) {
            layouts_.object_data(type);
            return;
        }
        const auto info = layouts_.finalizable_object_data(type);
        if (info.finalizer && !allows_lifetime_hierarchy(scope_, table_, type, allow_tracing_)) {
            reject(Error::Unsupported, "Finalizable framework hierarchy requires additional runtime boundary");
        }
    }

    ir::CheckedMethod verify(const types::MethodInstance& method) {
        virtual_writers_.restart(current_);
        constrained_readonly_.restart(current_);
        virtual_borrow_returns_.erase(current_);
        rva_spans_ = {};
        pinned_string_ = {};
        stack_struct_view_ = {};
        lifetime_wrapper_.reset();
        tracing_wrapper_.reset();
        resource_wrapper_.reset();
        platform_sync_wrapper_.reset();
        bcl::net10::validate_feature_probe(table_, current_);
        types::validate_method_constraints(table_, current_);
        const auto& image = scope_.image(method.definition.image);
        const auto info = image.method(method.definition.token);
        if ((info.flags & 0x2400u) || (info.impl_flags & 0x1027u) || !info.rva) {
            reject(Error::Unsupported, "Managed call requires an ordinary IL body");
        }
        const auto body = image.body(info.token);
        bit_cast_ = bcl::net10::bit_cast_body(table_, current_);
        if (bit_cast_) {
            bcl::net10::require_bit_cast_layout(table_, layouts_, current_);
        }
        class_wrapper_ = bcl::net10::is_class_constructor_wrapper(table_, current_);
        if (bcl::net10::windows_locale_wrapper(table_, current_)) {
            if (current_ == plan_.entry) {
                reject(Error::Unsupported, "Locale helper requires a certified caller");
            }
            MethodId next{};
            auto checked = bcl::net10::verify_windows_locale_wrapper(table_, current_, next);
            for (const auto& site : checked.sites) {
                if (site.op == ManagedOp::Call && charged_edges_.emplace(current_, site.il_offset).second) {
                    consume(left_.edges, "Locale wrapper edge limit exceeded");
                }
            }
            if (next) {
                enqueue(next);
            }
            return checked;
        }
        if (bcl::net10::terminal_wrapper(table_, current_)) {
            if (current_ == plan_.entry) {
                reject(Error::Unsupported, "Terminal wrapper is not a managed entry");
            }
            MethodId next{};
            auto checked = bcl::net10::verify_terminal_wrapper(table_, current_, next);
            if (!next && current_ != terminal_marshaller_) {
                reject(Error::Unsupported, "Terminal marshaller requires the verified bridge");
            }
            if (charged_edges_.emplace(current_, next ? 15u : 24u).second) {
                consume(left_.edges, "Terminal wrapper edge limit exceeded");
            }
            if (next) {
                terminal_marshaller_ = next;
                enqueue(next);
            }
            return checked;
        }
        if (current_ == plan_.entry &&
            (class_wrapper_ || bcl::net10::matches_string_allocator(scope_, method.definition) ||
             bcl::net10::matches_string_constructor(scope_, method.definition, true) ||
             bcl::net10::matches_array_string_constructor(scope_, method.definition, true) ||
             bcl::net10::matches_managed_string_constructor(scope_, method.definition, true) ||
             bcl::net10::array_identity_detail::is_szarray_helper_caller(table_, current_) ||
             bcl::net10::is_matrix_view_caller(table_, current_))) {
            reject(Error::Unsupported, "Runtime helper requires a certified caller");
        }
        if (current_ == plan_.entry && types::is_finalizer_method(table_, current_)) {
            if (!allow_lifetime_ || !allows_lifetime_hierarchy(scope_, table_, method.owner, allow_tracing_)) {
                reject(Error::Unsupported, "Finalizer execution requires an explicit lifetime host");
            }
        }
        if (allow_lifetime_ && scope_.is_framework(method.definition.image)) {
            const auto boundary = bcl::net10::classify_lifetime_boundary(scope_, method.definition);
            if (boundary != bcl::net10::LifetimeBoundary::None &&
                boundary != bcl::net10::LifetimeBoundary::RuntimeLifetime &&
                !(allow_tracing_ && boundary == bcl::net10::LifetimeBoundary::PlatformEventTracing)) {
                reject(Error::Unsupported, "Framework method requires additional runtime boundary");
            }
        }
        if (current_ == string_allocator_) {
            auto allocation = bcl::net10::project_string_allocator(table_, current_);
            if (!allocation) {
                reject(Error::Unsupported, "Missing string allocator proof");
            }
            if (charged_edges_.emplace(current_, 14).second) {
                consume(left_.edges, "String allocation edge limit exceeded");
            }
            return std::move(*allocation);
        }
        if (bcl::net10::is_initialize_array(table_, current_)) {
            if (current_ == plan_.entry) {
                reject(Error::Unsupported, "Runtime helper requires a certified caller");
            }
            MethodId next{};
            auto checked = bcl::net10::project_initialize_array(table_, current_, next);
            for (const auto& site : checked.sites) {
                if (site.op == ManagedOp::Call && charged_edges_.emplace(current_, site.il_offset).second) {
                    consume(left_.edges, "InitializeArray edge limit exceeded");
                }
                if (site.binding.service == static_cast<Index>(bcl::net10::Service::InitializeArrayData)) {
                    const auto token = table_.field(site.binding.symbol).definition.token;
                    (void)field(ManagedOp::LoadStatic, token, site.il_offset, true);
                }
            }
            if (next) {
                enqueue(next);
            }
            return checked;
        }
        auto input = signature(method, body);
        if (allow_lifetime_) {
            lifetime_wrapper_ = bcl::net10::prove_lifetime_wrapper(table_, current_);
        }
        input.storage_size = [](void* context, TypeId id) {
            return static_cast<ManagedPlanner*>(context)->layouts_.stack(id).layout.size_bytes();
        };
        set_resolvers(input);
        writer_candidates_.clear();
        forbid_candidates_.clear();
        calls_.clear();
        const auto il_body = (platform_sync_wrapper_ && !platform_sync_wrapper_->code.empty())
                                 ? platform_sync_wrapper_->il()
                           : resource_wrapper_ ? resource_wrapper_->il()
                           : tracing_wrapper_ ? tracing_wrapper_->il()
                           : lifetime_wrapper_ ? lifetime_wrapper_->il()
                           : pinned_ ? pinned_->il() : language_ ? language_->il()
                           : resource_index_ ? resource_index_->il()
                           : iterator_.il().size ? iterator_.il() : body.il;
        const auto max_stack = platform_sync_wrapper_
            ? std::max(body.max_stack, platform_sync_wrapper_->min_max_stack)
            : resource_wrapper_
            ? std::max(body.max_stack, resource_wrapper_->min_max_stack)
            : body.max_stack;
        il::BorrowReview review{lookup_return, remaining_work_};
        const bool borrow = input.verify_borrow_return;
        const auto verify_body = [&]() {
            if (borrow) {
                plan_.borrow_calls.erase(current_);
                borrow_call_tokens_.clear();
            }
            return il::verify({il_body, static_cast<Index>(input.arguments.size()),
                               static_cast<Index>(input.locals.size()), max_stack,
                               body.init_locals, input.result.kind != Kind::Void, this, nullptr, &input},
                              borrow ? &review : nullptr);
        };
        auto checked = verify_body();
        if (method.vararg) {
            const auto floor = optional_floor_.find(current_);
            bcl::net10::prove_argument_frames(table_, current_, checked,
                floor == optional_floor_.end() ? 0 : floor->second);
        }
        project(checked);
        if (current_ == plan_.entry || enumeration_.awaits(current_)) {
            enumeration_.observe(table_, current_, checked, field_facts_, input.exclusive_owner);
        }
        if (enumeration_.refine_empty(current_)) {
            // Once every use has been certified, reverify the normal
            // return edge of MoveNext without removing the invocation.
            set_resolvers(input);
            writer_candidates_.clear();
            forbid_candidates_.clear();
            virtual_writers_.restart(current_);
            constrained_readonly_.restart(current_);
            virtual_borrow_returns_.erase(current_);
            calls_.clear();
            checked = verify_body();
            project(checked);
        }
        // Signature traversal may visit an infeasible arm. Only surviving
        // instruction offsets can create reverse dependencies in the plan.
        if (const auto calls = plan_.borrow_calls.find(current_); calls != plan_.borrow_calls.end()) {
            const auto& code = checked.instructions;
            for (auto it = calls->second.begin(); it != calls->second.end();) {
                charge_review(remaining_work_);
                const auto offset = it->first;
                const auto found = std::lower_bound(code.begin(), code.end(), offset,
                    [](const ir::Instruction& ins, Index target) { return ins.il_offset < target; });
                if (found == code.end() || found->il_offset != offset) {
                    it = calls->second.erase(it);
                } else {
                    if (found->op == ir::Op::Managed && found->y < checked.sites.size()) {
                        const auto& site = checked.sites[found->y];
                        auto updated = it->second.binding();
                        if (site.binding.readonly_receiver && !updated.readonly_receiver &&
                            !updated.constructor && !updated.service &&
                            updated.owner.kind == Kind::Value && updated.symbol) {
                            const auto* summary = writes_.query(
                                table_, layouts_, current_, updated.symbol, offset,
                                remaining_work_, detail::WriteTarget::Fixed, allow_lifetime_,
                                allow_platform_sync_);
                            const auto tok = borrow_call_tokens_.find(offset);
                            if (summary && summary->is_readonly(0) && tok != borrow_call_tokens_.end()) {
                                updated.readonly_receiver = true;
                                if (updated == site.binding) {
                                    it->second = BorrowCall(table_, current_, tok->second, offset,
                                                            site.source, updated);
                                }
                            }
                        }
                    }
                    ++it;
                }
            }
            if (calls->second.empty()) {
                plan_.borrow_calls.erase(calls);
            }
        }
        if (!writer_candidates_.empty()) {
            for (const auto& ins : checked.instructions) {
                charge_review(remaining_work_);
                const auto found = writer_candidates_.find(ins.il_offset);
                if (found == writer_candidates_.end()) continue;
                const auto [target, summary] = found->second;
                for (Index i = 0; i < summary->arguments.size(); ++i) {
                    charge_review(remaining_work_);
                    const auto& effect = summary->arguments[i];
                    if (summary->permits(i) ||
                        (effect.referent && effect.consistent() && !effect.may_escape &&
                         effect.fields.guaranteed)) {
                        record_write(ins.il_offset, target, i);
                    }
                }
            }
        }
        if (!forbid_candidates_.empty()) {
            for (const auto& ins : checked.instructions) {
                charge_review(remaining_work_);
                const auto found = forbid_candidates_.find(ins.il_offset);
                if (found == forbid_candidates_.end()) continue;
                forbid_raw_bytes_.insert(found->second.begin(), found->second.end());
            }
        }
        if (input.exclusive_owner) {
            enumeration_.transfer(current_, checked);
            field_facts_.refine_bounds(current_, inputs_.at(current_), checked, true);
        }
        collect_calls(method, checked);
        if (borrow) {
            finish_return(review);
        } else if (bit_cast_ && bcl::net10::bit_cast_identity(table_, current_) &&
                   input.result.kind == Kind::Value && types::is_byref_like(table_, method.result) &&
                   !layouts_.stack(method.result).borrow_offsets.empty()) {
            il::BorrowReview known{nullptr, remaining_work_};
            known.origins.values = 1;
            if (bcl::net10::read_only_span(table_, method.result)) {
                known.origins.readonly = true;
                known.origins.readonly_owner = method.result;
            }
            finish_return(known);
        } else if (input.returns_borrowed_field) {
            il::BorrowReview known{nullptr, remaining_work_};
            known.origins.embedded = 1;
            finish_return(known);
        } else if (input.returns_indexed_borrow) {
            il::BorrowReview known{nullptr, remaining_work_};
            known.origins.indirect = 1;
            known.origins.readonly = method.read_only_index;
            finish_return(known);
        } else if (const auto span = span_return_origins(
                       table_, current_, bcl::net10::borrowed_span_return_kind(table_, current_))) {
            il::BorrowReview known{nullptr, remaining_work_};
            known.origins = *span;
            finish_return(known);
        }
        return checked;
    }

    il::ManagedInput signature(const types::MethodInstance& method, const metadata::MethodBody& body) {
        il::ManagedInput input;
        // A domain has one execution owner between observable transitions.
        // Calls, prefixes, joins and writes invalidate repeated field reads.
        input.exclusive_owner = true;
        input.argument_handle_type = argument_handle_;
        input.argument_iterator_type = argument_iterator_;
        input.vararg_method = method.vararg;
        input.returns_typed_reference = bcl::net10::returns_typed_reference(scope_, method.definition);
        if (method.vararg && current_ == plan_.entry) {
            reject(Error::Unsupported, "Vararg method requires a managed call site");
        }
        input.returns_borrowed_field = current_ == span_reference_;
        input.returns_indexed_borrow = current_ != plan_.entry &&
            bcl::net10::indexed_span_return(table_, current_);
        input.returns_readonly_field_address = current_ != plan_.entry &&
            bcl::net10::returns_string_view(table_, current_);
        views_.begin(table_, current_, current_ == plan_.entry, remaining_work_);
        runtime_type_ = RuntimeTypeView::prove(table_, layouts_, current_);
        pinned_ = bcl::net10::prove_pinned_move(table_, current_);
        clone_ = bcl::net10::prove_clone(table_, current_);
        const bool size_query = clone_ && clone_->size_query;
        language_ = bcl::net10::prove_windows_languages(table_, current_);
        if (allow_tracing_) {
            tracing_wrapper_ = bcl::net10::prove_tracing_wrapper(table_, current_);
        }
        if (allow_resources_ && !tracing_wrapper_) {
            resource_wrapper_ = bcl::net10::prove_resource_wrapper(table_, current_);
        }
        if (allow_platform_sync_ && !tracing_wrapper_ && !resource_wrapper_) {
            platform_sync_wrapper_ = bcl::net10::prove_platform_sync_wrapper(table_, current_);
        }
        pinned_string_ = (pinned_ || language_ || size_query || tracing_wrapper_ ||
                          resource_wrapper_ || platform_sync_wrapper_)
            ? PinnedStringView{}
            : PinnedStringView::prove(table_, current_, current_ == plan_.entry, remaining_work_);
        stack_struct_view_ = (pinned_ || language_ || size_query || tracing_wrapper_ ||
                              resource_wrapper_ || platform_sync_wrapper_ ||
                              pinned_string_.active())
            ? StackStructView{}
            : StackStructView::prove(table_, layouts_, current_, current_ == plan_.entry,
                                     remaining_work_);
        if (!(method.flags & 0x10)) {
            if (const auto arg = views_.parameter(0)) {
                input.arguments.push_back(*arg);
            } else {
                input.arguments.push_back(describe(table_.this_type(method.owner)));
            }
        }
        const auto stack_span = stack_span_elements_.find(current_);
        for (Index i = 0; i < method.parameters.size(); ++i) {
            if (const auto ps = pinned_string_.parameter(static_cast<Index>(input.arguments.size()))) {
                input.arguments.push_back(*ps);
                continue;
            }
            if (const auto sv = stack_struct_view_.parameter(static_cast<Index>(input.arguments.size()))) {
                input.arguments.push_back(*sv);
                continue;
            }
            if (const auto arg = views_.parameter(static_cast<Index>(input.arguments.size()))) {
                input.arguments.push_back(*arg);
                continue;
            }
            if (!i && current_ == resource_read_) {
                input.arguments.push_back({Kind::Resource, method.parameters[i]});
                continue;
            }
            input.arguments.push_back(!i && stack_span != stack_span_elements_.end()
                ? ValueType{Kind::ByRef, stack_span->second} : describe(method.parameters[i]));
        }
        if (bcl::net10::is_guid_equals_core(table_, current_) && input.arguments.size() == 2u) {
            input.arguments[0].readonly_byref = true;
            input.arguments[1].readonly_byref = true;
        }
        if ((bcl::net10::volatile_readonly_receiver(scope_, method.definition) ||
             bcl::net10::atomic_read_caller(scope_, method.definition)) &&
            input.arguments.size() == 1u && input.arguments[0].kind == Kind::ByRef) {
            input.arguments[0].readonly_byref = true;
        }
        if (const auto ps_res = pinned_string_.result()) {
            input.result = *ps_res;
        } else if (current_ != plan_.entry && function_producers_.count(current_)) {
            input.result = {Kind::Function, function_producers_.at(current_).signature};
        } else {
            input.result = describe(method.result);
            input.result.readonly_byref = method.read_only_index;
        }
        input.returns_readonly_aggregate = input.result.kind == Kind::Value &&
            is_readonly_byref_like(method.result);
        input.returns_readonly_span_reference = current_ != plan_.entry &&
            input.result.kind == Kind::ByRef &&
            bcl::net10::readonly_bytes::readonly_ref_getter(table_, current_);
        if (input.result.kind == Kind::TypedRef && !input.returns_typed_reference) {
            reject(Error::Unsupported, "Typed reference return lacks an active frame proof");
        }
        inline_ = bcl::net10::prove_inline_projection(table_, layouts_, current_, inputs_.at(current_), &remaining_work_);
        input.returns_borrowed_argument = input.result.kind == Kind::ByRef && inline_.returns_address();
        input.returns_checked_pointer = current_ != plan_.entry && pinned_string_.returns_pointer_argument();
        if (input.result.kind == Kind::ByRef && current_ != plan_.entry &&
            !input.returns_borrowed_field && !input.returns_borrowed_argument &&
            !input.returns_readonly_field_address && !input.returns_indexed_borrow &&
            !input.returns_checked_pointer) {
            input.verify_borrow_return = true;
        }
        if (input.result.kind == Kind::Value && types::is_byref_like(table_, method.result)) {
            if (current_ == plan_.entry) {
                reject(Error::Unsupported, "Return requires a byref-like lifetime proof");
            }
            // A stack-only value with no interior address has no borrowed
            // lifetime to transfer. Frame handles remain opaque.
            const bool frame = method.result == argument_handle_ || method.result == argument_iterator_;
            input.verify_borrow_return = !inline_.returns_span() && !bcl::net10::borrowed_span_return(table_, current_) &&
                                         !bcl::net10::is_field_span(table_, current_) &&
                                         !(bit_cast_ && bcl::net10::bit_cast_identity(table_, current_)) &&
                                         (frame || !layouts_.stack(method.result).borrow_offsets.empty());
        } else if (input.result.kind == Kind::Void && current_ != plan_.entry &&
                   is_byref_like_ctor(current_) &&
                   return_readers_.count(current_) && !return_readers_.at(current_).empty()) {
            input.verify_borrow_return = true;
            input.returns_readonly_aggregate = is_readonly_byref_like(method.owner);
        }
        iterator_ = bcl::net10::prove_arg_iterator(table_, current_);
        if (size_query) {
            input.locals = {clone_->object, {Kind::NativeInt, table_.primitive(0x19)}};
        }
        resource_index_ = bcl::net10::ResourceIndex::prove(table_, current_);
        const bool custom_locals = pinned_ || language_ || size_query || pinned_string_.has_locals() ||
            stack_struct_view_.has_locals() ||
            (tracing_wrapper_ && tracing_wrapper_->has_locals()) ||
            (resource_wrapper_ && resource_wrapper_->replace_locals) ||
            (platform_sync_wrapper_ && platform_sync_wrapper_->replace_locals);
        functions_ = {};
        if (!custom_locals) {
            functions_.locals = table_.executable_locals(current_);
        }
        if (language_) {
            functions_.locals = language_->locals;
            input.guarded_stack_span = true;
        } else if (platform_sync_wrapper_ && platform_sync_wrapper_->replace_locals) {
            functions_.locals = platform_sync_wrapper_->locals;
        } else if (resource_wrapper_ && resource_wrapper_->replace_locals) {
            functions_.locals = resource_wrapper_->locals;
        } else if (tracing_wrapper_ && tracing_wrapper_->has_locals()) {
            functions_.locals = tracing_wrapper_->locals;
        } else if (pinned_string_.has_locals()) {
            functions_.locals = pinned_string_.ordinary_locals();
        } else if (stack_struct_view_.has_locals()) {
            functions_.locals = stack_struct_view_.ordinary_locals();
        }
        const auto& locals = functions_.locals;
        stack_window_ = bcl::net10::prove_stack_window(table_, current_, locals);
        local_alloc_ = (!pinned_ && !clone_ && !language_ && !size_query && !tracing_wrapper_ &&
                        !resource_wrapper_ && !platform_sync_wrapper_ && !stack_window_.element)
            ? LocalAllocPlan::prove(table_, layouts_, current_, locals, remaining_work_)
            : LocalAllocPlan{};
        rva_spans_ = bcl::net10::prove_rva_spans(table_, current_, locals);
        views_.complete(table_, current_, locals, inputs_.at(current_), custom_locals,
                        remaining_work_);
        for (Index i = 0; i < locals.size(); ++i) {
            if (i < functions_.functions.size() && functions_.functions[i]) {
                input.locals.push_back({Kind::Function, functions_.functions[i]});
                continue;
            }
            if (const auto alloc_loc = local_alloc_.projected_local(i)) {
                input.locals.push_back(*alloc_loc);
                continue;
            }
            if (const auto view = views_.local(i)) {
                input.locals.push_back(*view);
                continue;
            }
            if (const auto ps = pinned_string_.projected_local(i)) {
                input.locals.push_back(*ps);
                continue;
            }
            if (const auto sv = stack_struct_view_.projected_local(i)) {
                input.locals.push_back(*sv);
                continue;
            }
            if (const auto rt = runtime_type_.local(i)) {
                input.locals.push_back(*rt);
                continue;
            }
            const auto id = locals[i];
            types::validate_constraints(table_, id);
            input.locals.push_back(describe(id));
        }
        if (bcl::net10::is_guid_equals_core(table_, current_) && input.locals.size() == 2u) {
            input.locals[0].readonly_byref = true;
            input.locals[1].readonly_byref = true;
        }
        if (!(resource_wrapper_ && resource_wrapper_->strip_regions) &&
            !(platform_sync_wrapper_ && platform_sync_wrapper_->strip_regions)) {
            regions(input, body);
        }
        input.exception_type = exception_type_;
        return input;
    }

    void set_resolvers(il::ManagedInput& input) {
        input.require_virtual_writes = [](void* context, const ManagedBinding& binding,
                                            Index offset, bool signatures) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            return self.virtual_writers_.require(self.table_, self.layouts_, self.writes_,
                                                 self.current_, binding, offset, signatures,
                                                 self.allow_lifetime_, self.remaining_work_);
        };
        input.readonly_constrained = [](void* context, const ManagedBinding& binding,
                                        Index offset, bool signatures) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            return self.constrained_readonly_.require(self.table_, self.layouts_, self.writes_,
                                                      self.current_, binding, offset, signatures,
                                                      self.allow_lifetime_, self.remaining_work_);
        };
        input.forbid_raw_bytes = [](void* context, TypeId type, Index offset) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            self.forbid_candidates_[offset].insert(type);
        };
        input.is_byref_like = [](void* context, TypeId id) {
            return types::is_byref_like(static_cast<ManagedPlanner*>(context)->table_, id);
        };
        input.checked_pointer_arithmetic = [](void* context, Index offset, bool scale) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            return self.pinned_string_.allows_pointer_arithmetic(offset, scale) ||
                   self.stack_struct_view_.allows_pointer_arithmetic(offset, scale) ||
                   self.local_alloc_.allows_pointer_arithmetic(offset, scale);
        };
        input.checked_pointer_convert = [](void* context, Index offset, ValueType source) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            const auto ps = self.pinned_string_.convert(offset, source);
            return ps.kind != Kind::Void ? ps : self.stack_struct_view_.convert(offset, source);
        };
        input.checked_pointer_load = [](void* context, Index offset, ValueType source, std::uint8_t element) {
            return static_cast<ManagedPlanner*>(context)->pinned_string_.load(offset, source, element);
        };
        input.fixed_instance_call = [](void* context, const ManagedBinding& binding) {
            return static_cast<ManagedPlanner*>(context)->fixed_instance_call(binding);
        };
        input.returns_borrowed_view = [](void* context, const ManagedBinding& binding, Index offset) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            if (bcl::net10::intrinsic_call::static_call(binding) && binding.parameters.size() == 1 &&
                binding.parameters[0].kind == Kind::Ref && binding.parameters[0].type &&
                binding.value.kind == Kind::ByRef && binding.value.type &&
                !binding.value.readonly_byref && binding.symbol) {
                const auto& target = self.table_.method(binding.symbol);
                const auto& scope = self.scope_;
                if (target.definition.image == scope.core_library() &&
                    scope.is_framework(target.definition.image) &&
                    (target.flags & 0x10u) && !target.vararg &&
                    target.arguments.size() == 1 && target.parameters.size() == 1 &&
                    target.arguments[0] == binding.value.type &&
                    bcl::net10::classify_service(scope, target.definition) ==
                        bcl::net10::Service::ArrayData &&
                    (!binding.service ||
                     binding.service == static_cast<Index>(bcl::net10::Service::ArrayData))) {
                    const auto& p0 = self.table_.type(target.parameters[0]);
                    if (p0.element == 0x1du && p0.arguments.size() == 1 &&
                        p0.arguments[0] == binding.value.type &&
                        target.parameters[0] == binding.parameters[0].type) {
                        return true;
                    }
                }
            }
            return self.views_.preserves_root(binding, offset) ||
                   bcl::net10::is_string_byte_view(self.table_, self.current_, binding, offset) ||
                   bcl::net10::is_matrix_view_call(self.table_, self.layouts_, self.current_,
                                                   binding, offset, &self.remaining_work_) ||
                   bcl::net10::is_value_reinterpret(self.table_, self.layouts_, self.current_,
                                                    binding, offset, &self.remaining_work_) ||
                   bcl::net10::span_cast_site(self.table_, self.current_, binding, offset) ||
                   (!self.bit_cast_ &&
                    !bcl::net10::span_cast_caller(self.table_, self.current_, false) &&
                    !bcl::net10::span_cast_caller(self.table_, self.current_, true) &&
                    bcl::net10::identity_byref_view(self.table_, self.current_, binding, offset,
                                                    &self.remaining_work_));
        };
        input.readonly_static_field = [](void* context, const ManagedBinding& binding, Index offset) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            if (binding.constructor || binding.service || !binding.symbol || !binding.parameters.empty()) {
                return false;
            }
            const auto* rva = self.rva_spans_.at_address(offset);
            return rva && rva->field == binding.symbol;
        };
        input.borrow_operation = [](void* context, const ManagedBinding& binding, Index offset) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            if (bcl::net10::null_location_source(
                    self.table_, self.current_, binding, offset, self.remaining_work_)) {
                return il::BorrowOperation::NullLocation;
            }
            if (binding.constructor && !binding.service && binding.symbol &&
                (self.rva_spans_.matches_constructor(binding.symbol, offset) ||
                 (binding.owner.kind == Kind::Value && binding.owner.type &&
                  binding.value == binding.owner &&
                  self.is_readonly_byref_like(binding.owner.type)))) {
                return il::BorrowOperation::ReadonlyAggregate;
            }
            if (!binding.constructor && !binding.service && binding.owner.kind == Kind::Void &&
                binding.parameters.size() == 1 && binding.value.kind == Kind::Value &&
                binding.symbol && bcl::net10::is_field_span(self.table_, binding.symbol)) {
                return il::BorrowOperation::ReadonlyAggregate;
            }
            if (!binding.constructor && !binding.service && binding.owner.kind == Kind::Value &&
                binding.owner.type && binding.symbol && !binding.constrained_type &&
                !binding.delegate && !binding.host_callback &&
                binding.transfer == ir::CallTransfer::Normal &&
                !(self.table_.method(binding.symbol).flags & 0x50u)) {
                if (binding.value.kind == Kind::ByRef &&
                    bcl::net10::indexed_span_return(self.table_, binding.symbol)) {
                    return il::BorrowOperation::IndexedRead;
                }
                if (binding.value.kind != Kind::ByRef &&
                    (!binding.value.type || !types::is_byref_like(self.table_, binding.value.type))) {
                    const auto summary = self.writes_.query(
                        self.table_, self.layouts_, self.current_, binding.symbol,
                        offset, self.remaining_work_, WriteTarget::Fixed, self.allow_lifetime_,
                        self.allow_platform_sync_);
                    if (summary && summary->is_readonly(0)) {
                        return il::BorrowOperation::ReadonlyValueReceiver;
                    }
                }
            }
            if (bcl::net10::intrinsic_call::static_call(binding) && binding.parameters.size() == 2 &&
                binding.parameters[0].kind == Kind::ByRef && binding.parameters[0].type &&
                !binding.parameters[0].readonly_byref && binding.value == binding.parameters[0] &&
                !binding.parameters[1].readonly_byref && binding.parameters[1].type) {
                const auto& target = self.table_.method(binding.symbol);
                const auto& scope = self.scope_;
                if (target.definition.image == scope.core_library() &&
                    scope.is_framework(target.definition.image) &&
                    (target.flags & 0x10u) && !target.vararg &&
                    target.arguments.size() == 1 && target.arguments[0] == binding.parameters[0].type &&
                    target.parameters.size() == 2 && target.result == target.parameters[0]) {
                    const auto elem_id = target.arguments[0];
                    const auto& elem = self.table_.type(elem_id);
                    const auto& p0 = self.table_.type(target.parameters[0]);
                    const auto offset_elem = self.table_.type(target.parameters[1]).element;
                    if (!elem.open_definition && elem.element != 0x01 && elem.element != 0x16 &&
                        elem_id != self.argument_handle_ && elem_id != self.argument_iterator_ &&
                        !types::is_byref_like(self.table_, elem_id) &&
                        p0.element == 0x10 && p0.arguments.size() == 1 &&
                        p0.arguments[0] == elem_id) {
                        const auto svc = bcl::net10::classify_service(scope, target.definition);
                        const bool is_i32_off =
                            (svc == bcl::net10::Service::AddInt32 ||
                             svc == bcl::net10::Service::SubtractByRefInt32) &&
                            binding.parameters[1].kind == Kind::I32 && offset_elem == 0x08;
                        const bool is_nint_off =
                            (svc == bcl::net10::Service::AddNativeInt ||
                             svc == bcl::net10::Service::SubtractByRefNativeInt) &&
                            binding.parameters[1].kind == Kind::NativeInt && offset_elem == 0x18;
                        const bool is_nuint_off =
                            (svc == bcl::net10::Service::AddNativeUInt ||
                             svc == bcl::net10::Service::SubtractByRefNativeUInt) &&
                            binding.parameters[1].kind == Kind::NativeInt && offset_elem == 0x19;
                        if ((is_i32_off || is_nint_off || is_nuint_off) &&
                            (!binding.service || binding.service == static_cast<Index>(svc))) {
                            const auto source_def = self.table_.method(self.current_).definition;
                            const auto body_size =
                                scope.image(source_def.image).body(source_def.token).il.size;
                            bcl::net10::intrinsic_call::reserve_scans(
                                source_def, offset, body_size, self.remaining_work_);
                            if (bcl::net10::intrinsic_call::call_operand(
                                    self.table_, self.current_, offset, binding.symbol) != 0) {
                                return il::BorrowOperation::Offset;
                            }
                        }
                    }
                }
            }
            using bcl::net10::StringBorrow;
            const auto shape = bcl::net10::string_borrow_operation(
                self.table_, self.current_, binding, offset, self.remaining_work_);
            switch (shape) {
            case StringBorrow::ReadonlyInterior: return il::BorrowOperation::ReadonlyInterior;
            case StringBorrow::Offset: return il::BorrowOperation::Offset;
            case StringBorrow::ReadonlyAggregate: return il::BorrowOperation::ReadonlyAggregate;
            default: return il::BorrowOperation::Unknown;
            }
        };
        input.uses_write_summary = [](void* context, const ManagedBinding& binding) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            // Freeze the existing authenticated exceptions. No unresolved
            // ordinary method can gain permission from a failed analysis.
            return !(binding.writes_last_argument && binding.symbol &&
                     self.table_.method(binding.symbol).definition.image == self.scope_.core_library());
        };
        input.write_summary = [](void* context, const ManagedBinding& binding, Index offset) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            const auto summary = self.writes_.query(self.table_, self.layouts_, self.current_, binding.symbol,
                                                    offset, self.remaining_work_, WriteTarget::Fixed,
                                                    self.allow_lifetime_, self.allow_platform_sync_);
            if (summary && summary->complete && summary->reach_normal) {
                self.writer_candidates_[offset] = {binding.symbol, summary};
            }
            return summary;
        };
        input.can_transfer = [](void* context, MethodId method) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            const auto& caller = self.table_.method(self.current_);
            const auto& target = self.table_.method(method);
            return caller.definition.image == target.definition.image &&
                   ordinary_transfer_method(self.table_, caller) && ordinary_transfer_method(self.table_, target);
        };
        input.bind = bind<true>;
        input.bind_signature = bind<false>;
        input.borrow_constructor = [](void* context, const ManagedBinding& binding, Index offset) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            return (self.rva_spans_.matches_constructor(binding.symbol, offset) &&
                    bcl::net10::is_rva_span_constructor(self.table_, binding.symbol)) ||
                   constructor_sources(self.table_, self.current_, binding, offset, self.remaining_work_);
        };
        input.fixed_value_constructor = [](void* context, const ManagedBinding& binding) {
            return static_cast<ManagedPlanner*>(context)->fixed_value_constructor(binding);
        };
        input.bind_static_virtual = bind_static_virtual;
        input.local_allocation = [](void* context, Index offset) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            if (self.stack_window_.element && self.stack_window_.offset == offset) {
                return ValueType{Kind::ByRef, self.stack_window_.element};
            }
            if (self.language_ && offset == 0x31) {
                return ValueType{Kind::ByRef, self.table_.primitive(3)};
            }
            if (const auto alloc = self.local_alloc_.allocation_type(offset); alloc.kind != Kind::Void) {
                return alloc;
            }
            return bcl::net10::stack_span_allocation(self.table_, self.current_, offset);
        };
        input.local_allocation_width = [](void* context, Index offset) -> Index {
            auto& self = *static_cast<ManagedPlanner*>(context);
            if (self.stack_window_.element && self.stack_window_.offset == offset) {
                return self.table_.type(self.stack_window_.element).element == 3 ? 2u : 1u;
            }
            if (self.language_ && offset == 0x31) {
                return 2u;
            }
            if (const auto size = self.local_alloc_.element_size(offset)) {
                return size;
            }
            const auto legacy = bcl::net10::stack_span_allocation(self.table_, self.current_, offset);
            if (legacy.kind == Kind::ByRef && legacy.type) {
                const auto elem = self.table_.type(legacy.type).element;
                return elem == 3 ? 2u : elem == 5 ? 1u : 0u;
            }
            return 0u;
        };
        input.scoped_local_elements = [](void* context, Index offset) -> Index {
            return static_cast<ManagedPlanner*>(context)->local_alloc_.scoped_elements(offset);
        };
        input.project_local_field = [](void* context, Index field, Index owner) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            WriteFields layout{self.table_, self.layouts_, self.current_, self.remaining_work_};
            return layout.project(field, owner);
        };
        input.common_reference = [](void* context, Index left, Index right) {
            return types::common_stack_reference(static_cast<ManagedPlanner*>(context)->table_, left, right);
        };
        input.compatible = compatible;
        input.maybe_array = [](void* context, ValueType value) {
            return bcl::net10::maybe_array(static_cast<ManagedPlanner*>(context)->table_, value);
        };
        input.argument_facts = inputs_.at(current_);
        input.fold_call = [](void* context, const ManagedBinding& binding,
                             const ir::Fact* args, Index count) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            if (binding.host_callback) {
                return ir::Fact{}; // Native results have no managed proof.
            }
            if (self.allow_lifetime_ && bcl::net10::is_lifetime_service_tag(binding.service)) {
                const auto lsvc = bcl::net10::lifetime_service_from_tag(binding.service);
                if (lsvc == bcl::net10::LifetimeService::ExperimentResourceKeysTrue &&
                    self.lifetime_options_.resource_key_experiment) {
                    return ir::Fact{ir::FactKind::I32, 1u};
                }
                if (lsvc == bcl::net10::LifetimeService::ExperimentComInfoAbsent &&
                    self.lifetime_options_.com_absent_experiment) {
                    return ir::Fact{ir::FactKind::Null};
                }
                return ir::Fact{};
            }
            if (self.allow_tracing_ && bcl::net10::is_tracing_service_tag(binding.service)) {
                const auto tsvc = bcl::net10::tracing_service_from_tag(binding.service);
                if (bcl::net10::describe_tracing_service(tsvc).non_null_result) {
                    return ir::Fact{ir::FactKind::NonNull};
                }
                return ir::Fact{};
            }
            if (self.allow_resources_ && bcl::net10::is_resource_service_tag(binding.service)) {
                const auto rsvc = bcl::net10::resource_service_from_tag(binding.service);
                if (bcl::net10::describe_resource_service(rsvc).non_null_result) {
                    return ir::Fact{ir::FactKind::NonNull};
                }
                return ir::Fact{};
            }
            if (self.allow_platform_sync_ && bcl::net10::is_platform_sync_service_tag(binding.service)) {
                const auto psvc = bcl::net10::platform_sync_service_from_tag(binding.service);
                if (bcl::net10::describe_platform_sync_service(psvc).null_result) {
                    return ir::Fact{ir::FactKind::Null};
                }
                return ir::Fact{};
            }
            if (binding.service == static_cast<Index>(bcl::net10::Service::InternalAllocFast)) {
                // An authenticated allocation either supplies a fresh shell or raises a VM fault.
                return ir::Fact{ir::FactKind::NonNull};
            }
            if (self.class_wrapper_) {
                return bcl::net10::fold_class_constructor(self.table_, binding);
            }
            if (const auto proof = self.plan_.dispatch.factory(self.current_)) {
                using bcl::net10::Service;
                if (count == 2) {
                    switch (static_cast<Service>(binding.service)) {
                    case Service::MakeUnaryType:
                        return proof->targets.size() == 1
                            ? ir::Fact{ir::FactKind::Type, proof->targets.front().interface_type}
                            : ir::Fact{ir::FactKind::NonNull};
                    case Service::TypeAssignable: {
                        if (proof->targets.empty()) return ir::Fact{};
                        const bool first = proof->is_primary_constructor(
                            self.table_, proof->targets.front().constructor);
                        for (const auto& t : proof->targets) {
                            if (proof->is_primary_constructor(self.table_, t.constructor) != first) {
                                return ir::Fact{};
                            }
                        }
                        return ir::Fact{ir::FactKind::I32, first ? 1u : 0u};
                    }
                    case Service::ActivateGeneric:
                        return ir::Fact{ir::FactKind::NonNull};
                    default: break;
                    }
                    if (!binding.service && binding.symbol && args &&
                        args[0].kind == ir::FactKind::Type && args[1].kind == ir::FactKind::Type &&
                        args[0].bits != 0 && args[1].bits != 0 &&
                        bcl::net10::classify_service(self.scope_, self.table_.method(binding.symbol).definition,
                                                      {Service::TypeEquality}) == Service::TypeEquality) {
                        return ir::Fact{ir::FactKind::I32, args[0].bits == args[1].bits ? 1u : 0u};
                    }
                } else if (count == 1 && !proof->sort_helper && !binding.service && binding.symbol &&
                           !binding.constrained_type && binding.transfer == ir::CallTransfer::Normal &&
                           binding.owner.kind == Kind::Ref && binding.parameters.empty() &&
                           binding.value == ir::ValueType{Kind::I32, self.table_.primitive(0x02)} &&
                           args && (args[0].kind == ir::FactKind::Unknown || args[0].kind == ir::FactKind::NonNull ||
                                    (args[0].kind == ir::FactKind::Type && args[0].bits == 0)) &&
                           !proof->targets.empty()) {
                    bool all_same = true;
                    std::optional<std::uint32_t> uniform;
                    for (const auto& t : proof->targets) {
                        const ir::Fact arg{ir::FactKind::Type, t.argument};
                        const auto folded = RuntimeTypeView::fold(self.table_, self.current_, binding, 1u, &arg);
                        if (folded.kind != ir::FactKind::I32 || (folded.bits != 0u && folded.bits != 1u)) {
                            all_same = false;
                            break;
                        }
                        if (uniform && *uniform != folded.bits) {
                            all_same = false;
                            break;
                        }
                        uniform = folded.bits;
                    }
                    if (all_same && uniform) {
                        return ir::Fact{ir::FactKind::I32, *uniform};
                    }
                }
            }
            if (binding.service == static_cast<Index>(bcl::net10::Service::GetAssemblyIfExists)) {
                return bcl::net10::fold_assembly(self.table_, self.current_, binding, count);
            }
            if (const auto rt = RuntimeTypeView::fold(self.table_, self.current_, binding, count, args);
                rt.kind != ir::FactKind::Unknown) {
                return rt;
            }
            if (!binding.service && binding.symbol) {
                if (bcl::net10::matches_string_allocator(self.scope_,
                                                         self.table_.method(binding.symbol).definition)) {
                    return ir::Fact{ir::FactKind::NonNull};
                }
                if (!binding.constrained_type && binding.owner.kind == Kind::Void) {
                    const auto vector = self.vector_returns_.query(binding, self.remaining_work_);
                    if (vector.kind != ir::FactKind::Unknown) return vector;
                }
                const auto value = self.field_facts_.fold_call(self.current_, self.inputs_.at(self.current_),
                                                               binding, args, count);
                if (value.kind != ir::FactKind::Unknown) {
                    return value;
                }
                if (binding.constrained_type) return ir::Fact{};
            }
            if (const auto view_fact = self.views_.fold(self.table_, binding, args, count)) {
                return *view_fact;
            }
            const auto length = bcl::net10::literal_length(self.table_, binding, args, count);
            if (length.kind != ir::FactKind::Unknown) return length;
            return bcl::net10::fold_call(self.table_, binding, args, count,
                                          &self.layouts_, self.current_, &self.remaining_work_);
        };
        input.fold_closed_call = [](void* context, const ManagedBinding& binding,
                                    const ir::Fact* args, Index count) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            if (self.class_wrapper_ || binding.host_callback || binding.service != 0) {
                return ir::Fact{};
            }
            return bcl::net10::fold_call(self.table_, binding, args, count,
                                          &self.layouts_, self.current_, &self.remaining_work_);
        };
        input.constrained = [](void* context, Index token, Index offset) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            if (const auto rt = self.runtime_type_.constrained(token, offset)) {
                return *rt;
            }
            const auto id = self.table_.bind_type(self.current_, token);
            types::validate_constraints(self.table_, id);
            const auto call = self.calls_.find(offset);
            if (call == self.calls_.end() || !call->second.receiver ||
                !types::constrained_receiver(self.table_, id, call->second.receiver)) {
                reject(Error::BadImage, "Constraint cannot implement the declared receiver");
            }
            return id;
        };
        input.describe = [](void* context, TypeId id) {
            return static_cast<ManagedPlanner*>(context)->describe(id);
        };
        input.primitive = [](void* context, std::uint8_t element) {
            return static_cast<ManagedPlanner*>(context)->table_.primitive(element);
        };
        input.integer_element = [](void* context, TypeId id) {
            return static_cast<ManagedPlanner*>(context)->layouts_.integer_element(id);
        };
        input.element = [](void* context, TypeId id) {
            auto& self = *static_cast<ManagedPlanner*>(context);
            const auto& type = self.table_.type(id);
            if (type.element != 0x1d || type.arguments.size() != 1) {
                reject(Error::BadImage, "Array operation requires a vector");
            }
            return self.describe(type.arguments.front());
        };
        field_facts_.configure(input);
        enumeration_.configure(current_, input);
    }

    void project(ir::CheckedMethod& checked) {
        bcl::net10::validate_read_only_indices(table_, checked);
        bcl::net10::readonly_bytes::verify(table_, current_, checked, &remaining_work_);
        bcl::net10::project_array_byte_reads(table_, current_, checked, remaining_work_);
        bcl::net10::validate_atomic_views(table_, current_, checked,
                                          layouts_.storage(table_.primitive(0x18)).size_bytes());
        bcl::net10::validate_delegate_views(table_, current_, checked);
        if (pinned_) {
            pinned_->validate(checked);
        }
        bcl::net10::project_stack_window(stack_window_, checked);
        local_alloc_.lower(table_, current_, checked);
        bcl::net10::project_span_argument(table_, current_, checked, inputs_.at(current_));
        bcl::net10::project_field_spans(table_, current_, checked, inputs_.at(current_), &rva_spans_);
        if (bcl::net10::is_field_span(table_, current_)) {
            for (const auto& site : checked.sites) {
                if (site.binding.service == static_cast<Index>(bcl::net10::Service::FieldSpanData)) {
                    const auto token = table_.field(site.binding.symbol).definition.token;
                    (void)field(ManagedOp::LoadStatic, token, site.il_offset, true);
                }
            }
        }
        for (const auto type : bcl::net10::project_class_constructors(table_, current_, checked)) {
            include_type(type, true);
            plan_.types[types_.at(type)].explicit_run = true;
        }
        bcl::net10::project_array_type_queries(table_, current_, checked);
        bcl::net10::project_type_queries(table_, current_, checked);
        views_.lower(checked);
        runtime_type_.lower(checked);
        if (clone_) {
            clone_->lower(checked);
        }
    }

    void collect_calls(const types::MethodInstance& method, ir::CheckedMethod& checked) {
        // Only approved whole-chain rewrites may remove a call. Never enqueue
        // abstract declarations in place of their concrete implementations.
        for (auto& site : checked.sites) {
            if (site.op == ManagedOp::FieldAddress && site.binding.owner.kind == Kind::Value) {
                charge_review(remaining_work_);
                const auto it = plan_.field_references.find({current_, site.il_offset});
                if (it != plan_.field_references.end()) it->second.record_address(site);
            }
            if (site.op == ManagedOp::RefAnyType ||
                site.binding.service == static_cast<Index>(bcl::net10::Service::ArgIteratorNextType)) {
                prepare_type_handle(table_, layouts_, site.result);
            }
            if (site.op == ManagedOp::TypeToken) {
                prepare_type_token(table_, layouts_, plan_, current_, site);
                continue;
            }
            if (site.op == ManagedOp::InvokeDelegate) {
                // Prior invocations may have published this delegate into static storage.
                // Invalidate narrower call facts even when a direct edge also reaches it.
                const auto owner = site.binding.owner.type;
                if (admitted_delegates_.insert(owner).second) {
                    for (const auto& [origin, target, token] : pending_captures_[owner]) {
                        add_call(target, token, {}, origin);
                    }
                    pending_captures_.erase(owner);
                    // Bindings may have been discovered in other callers.
                    // Validate their own substitution, not the Invoke token.
                    for (const auto& edge : pending_virtuals_[owner]) {
                        try {
                            register_virtual(edge, edge.token);
                            enqueue(edge.target.method);
                        } catch (Failure& failure) {
                            locate_call(failure, table_.method(edge.caller).definition, edge.il_offset);
                            throw;
                        }
                    }
                    pending_virtuals_.erase(owner);
                    const auto known = delegates_.find(owner);
                    if (known != delegates_.end()) {
                        for (const auto id : known->second) {
                            consume(left_.edges, "Delegate plan edge limit exceeded");
                            enqueue(id);
                            plan_.dispatch.include_delegate(owner, id);
                        }
                    }
                }
                continue;
            }
            if (site.op == ManagedOp::LoadFunction || site.op == ManagedOp::LoadVirtualFunction ||
                site.op == ManagedOp::NewDelegate) {
                try {
                    const auto& binding = site.binding;
                    if (site.op == ManagedOp::LoadFunction) {
                        const auto token = calls_.at(site.il_offset).token;
                        const auto* next = &site + 1;
                        const bool capture = next != checked.sites.data() + checked.sites.size() &&
                                             next->op == ManagedOp::NewDelegate;
                        if (capture && !admitted_delegates_.count(next->binding.owner.type)) {
                            pending_captures_[next->binding.owner.type].emplace(current_, binding.symbol, token);
                        } else {
                            if (!capture) {
                                if (binding.value.kind != Kind::Function || !binding.value.type) {
                                    reject(Error::Unsupported, "Unsupported managed function pointer target");
                                }
                                plan_.dispatch.include_function(binding.value.type, binding.symbol);
                            }
                            // Calls through function locals and invoked delegates
                            // must never inherit facts from their creation site.
                            add_call(binding.symbol, token);
                        }
                    } else if (site.op == ManagedOp::NewDelegate) {
                        if (&site == checked.sites.data()) {
                            reject(Error::BadImage, "Missing method load");
                        }
                        const auto& load = *(&site - 1);
                        const bool virt = load.op == ManagedOp::LoadVirtualFunction;
                        if ((!virt && load.op != ManagedOp::LoadFunction) ||
                            binding.function != load.binding.symbol) {
                            reject(Error::BadImage, "Mismatched delegate sequence");
                        }
                        const auto shape = types::delegate_shape(table_, binding.owner.type);
                        // A literal null faults at ldvirtftn, before construction.
                        // Validate the closed method against its declared receiver anyway.
                        const auto receiver = virt && !binding.receiver_type
                            ? table_.method(binding.function).owner : binding.receiver_type;
                        const auto kind = types::delegate_binding(table_, shape, binding.function, receiver, virt);
                        const auto access_receiver = kind == types::DelegateBinding::OpenInstance
                            ? table_.method(shape.invoke).parameters.front() : binding.receiver_type;
                        if (!virt && load.binding.owner.kind == Kind::Ref &&
                            !types::can_cast(table_, access_receiver, load.binding.owner.type)) {
                            reject(Error::BadImage, "Delegate receiver outside permitted hierarchy");
                        }
                    }
                } catch (Failure& failure) {
                    locate_call(failure, method.definition, site.il_offset);
                    throw;
                }
                continue;
            }
            if (site.op == ManagedOp::ElementAddress && site.binding.service) {
                bcl::net10::reserve_restricted_site(table_, current_, site, remaining_work_);
                continue;
            }
            if (site.op == ManagedOp::FieldAddress &&
                site.binding.service == static_cast<Index>(bcl::net10::Service::GuidReadonlyView)) {
                bcl::net10::reserve_restricted_site(table_, current_, site, remaining_work_);
                if (!bcl::net10::valid_guid_equals_site(
                        table_, current_, method.definition, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven Guid readonly field view",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                continue;
            }
            if (site.op == ManagedOp::CallIndirect) {
                if (site.binding.owner.kind == Kind::Function && site.binding.owner.type != 0) {
                    const auto sig = site.binding.owner.type;
                    plan_.dispatch.invoke_function(sig);
                    if (admitted_functions_.insert(sig).second) {
                        const auto known = functions_known_.find(sig);
                        if (known != functions_known_.end()) {
                            for (const auto id : known->second) {
                                consume(left_.edges, "Function plan edge limit exceeded");
                                enqueue(id);
                                plan_.dispatch.include_function(sig, id);
                            }
                        }
                    }
                }
                continue;
            }
            if (site.op != ManagedOp::Call && site.op != ManagedOp::CallVirt &&
                site.op != ManagedOp::NewObject) {
                continue;
            }
            auto& binding = site.binding;
            // A projection can carry a FieldId. Its consumer is validated
            // by the proof and must not be looked up as a MethodId.
            if (binding.host_callback && binding.transfer != ir::CallTransfer::Normal) {
                throw Failure{Error::Unsupported, "Host callback cannot replace a managed frame",
                              unknown_offset, site.il_offset, method.definition.token, 0, method.definition.image};
            }
            if (binding.host_callback || binding.service) {
                bcl::net10::require_array_identity_site(table_, current_, site, remaining_work_);
                bcl::net10::reserve_restricted_site(table_, current_, site, remaining_work_);
                bcl::net10::require_zero_window_site(table_, current_, checked, site, remaining_work_);
                if ((binding.service == static_cast<Index>(bcl::net10::Service::BoxedPrimitiveData) ||
                     binding.service == static_cast<Index>(bcl::net10::Service::BoxedPrimitiveView)) &&
                    !bcl::net10::valid_boxed_primitive_site(table_, current_, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven boxed primitive service consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if (binding.service == static_cast<Index>(bcl::net10::Service::ArrayElementReinterpret) &&
                    !bcl::net10::valid_array_element_reinterpret_site(table_, current_, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven array element reinterpret consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if (binding.service == static_cast<Index>(bcl::net10::Service::ArrayAssignmentQuery) &&
                    !bcl::net10::valid_assignment_site(table_, current_, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven array assignment service consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if (((binding.service == static_cast<Index>(bcl::net10::Service::ReinterpretByRef) &&
                      bcl::net10::span_cast_caller(table_, current_, false)) ||
                     (binding.service == static_cast<Index>(bcl::net10::Service::ReadonlyBytes) &&
                      bcl::net10::span_cast_caller(table_, current_, true))) &&
                    !bcl::net10::valid_span_cast_site(table_, current_, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven span cast service consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if ((binding.service == static_cast<Index>(bcl::net10::Service::ArrayGetValueQuery) ||
                     binding.service == static_cast<Index>(bcl::net10::Service::BoxArrayElement)) &&
                    !bcl::net10::valid_array_get_value_site(table_, current_, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven array get-value service consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if (bcl::net10::is_guid_view_service(
                        static_cast<bcl::net10::Service>(binding.service)) &&
                    !bcl::net10::valid_guid_equals_site(
                        table_, current_, method.definition, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven Guid readonly view consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if (binding.service == static_cast<Index>(bcl::net10::Service::ReadonlySpanGetReference) &&
                    !bcl::net10::valid_readonly_span_ref_site(table_, current_, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven ReadOnlySpan reference consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if (binding.service == static_cast<Index>(bcl::net10::Service::ArrayRawDataReference) &&
                    !bcl::net10::valid_array_raw_data_ref_site(table_, current_, site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven array raw data reference consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if (binding.service == static_cast<Index>(bcl::net10::Service::WriteUnaligned) &&
                    bcl::net10::is_bitconverter_write_caller(scope_, method.definition) &&
                    !bcl::net10::valid_bitconverter_write_site(table_, current_, method.definition,
                                                               site, &checked)) {
                    throw Failure{Error::Unsupported, "Unproven BitConverter write service consumer",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                }
                if (binding.service == static_cast<Index>(bcl::net10::Service::ActivateGeneric)) {
                    const auto* factory = plan_.dispatch.factory(current_);
                    if (!factory) reject(Error::Unsupported, "Missing activation proof");
                    bool any_target = false;
                    for (const auto& target : factory->targets) {
                        if (!factory->site_matches_constructor(table_, site.il_offset, target.constructor)) {
                            continue;
                        }
                        any_target = true;
                        layouts_.object_data(table_.method(target.constructor).owner);
                        enqueue(target.constructor);
                    }
                    if (!any_target) reject(Error::Unsupported, "Missing activation proof");
                }
                continue;
            }
            bcl::net10::raw_data::require_use(table_, current_, site, remaining_work_);
            const auto& target = table_.method(binding.symbol);
            if (site.op == ManagedOp::NewObject && table_.type(target.owner).element == 0x0e) {
                // The verified private static factory consumes exactly the
                // newobj arguments. No ordinary receiver is preallocated.
                site.op = ManagedOp::Call;
                const auto factory = string_factories_.find(binding.symbol);
                if (factory == string_factories_.end()) {
                    reject(Error::Unsupported, "Missing string factory declaration");
                }
                binding.symbol = factory->second;
                binding.owner = {};
                binding.constructor = false;
                enqueue(binding.symbol, site.input_facts);
                continue;
            }
            if (site.op == ManagedOp::CallVirt && (target.flags & 0x40)) {
                continue;
            }
            try {
                auto facts = site.input_facts;
                // Optional arguments are owned by this invocation only. They
                // are absent from the fixed MethodDef and its dataflow facts.
                if (binding.vararg_start != UINT32_MAX) {
                    if (!target.vararg || binding.vararg_start != target.parameters.size() ||
                        binding.vararg_start > binding.parameters.size() ||
                        (!facts.empty() && facts.size() != binding.parameters.size())) {
                        reject(Error::InternalError, "Incorrect vararg fact count");
                    }
                    if (!facts.empty()) facts.resize(binding.vararg_start);
                    const auto count = static_cast<Index>(binding.parameters.size()) - binding.vararg_start;
                    const auto [floor, first] = optional_floor_.emplace(binding.symbol, count);
                    if (!first && count < floor->second) {
                        // Fewer optional arguments can invalidate a cursor
                        // proof even when all fixed input facts are unchanged.
                        floor->second = count;
                        if (pending_.insert(binding.symbol).second) queue_.push_back(binding.symbol);
                    }
                }
                if (site.op == ManagedOp::NewObject && !facts.empty()) {
                    facts.insert(facts.begin(), ir::Fact{});
                }
                if (!facts.empty() && facts.size() != target.parameters.size() +
                    ((target.flags & 0x10) ? 0u : 1u)) {
                    reject(Error::InternalError, "Incorrect call fact count");
                }
                if (site.op == ManagedOp::CallVirt && !(target.flags & 0x10u) &&
                    !table_.is_value_type(target.owner) && binding.owner.kind == Kind::Ref) {
                    if (facts.empty()) {
                        facts.resize(target.parameters.size() + 1);
                    }
                    if (facts[0].kind == ir::FactKind::Unknown ||
                        facts[0].kind == ir::FactKind::Null) {
                        facts[0] = ir::Fact{ir::FactKind::NonNull};
                    }
                }
                if (site.op == ManagedOp::Call && binding.constrained_type) {
                    enqueue(binding.symbol, facts);
                } else {
                    add_call(binding.symbol, calls_.at(site.il_offset).token, facts);
                    // Record each proven incoming Type before the callee's
                    // ordinary dataflow facts lose that distinction. A new
                    // target can require re-verification even after a join.
                    if (plan_.dispatch.bind_factory(table_, binding.symbol, facts) &&
                        pending_.insert(binding.symbol).second) {
                        queue_.push_back(binding.symbol);
                    }
                }
            } catch (Failure& failure) {
                locate_call(failure, method.definition, site.il_offset);
                throw;
            }
        }
        auto token_at = [](void* context, Index offset) {
            const auto& calls = static_cast<ManagedPlanner*>(context)->calls_;
            const auto at = calls.find(offset);
            return at == calls.end() ? 0u : at->second.token;
        };
        for (const auto& edge : virtuals_.observe(table_, current_, checked, plan_.dispatch, this, token_at)) {
            try {
                if (edge.added) {
                    consume(left_.edges, "Virtual plan edge limit exceeded");
                    if (edge.delegate_owner && !admitted_delegates_.count(edge.delegate_owner)) {
                        pending_virtuals_[edge.delegate_owner].push_back(edge);
                        continue;
                    }
                    register_virtual(edge, edge.token);
                    if (!edge.delegate_owner) invalidate_dependents(edge.caller);
                }
                auto edge_inputs = edge.inputs;
                if (!edge.delegate_owner) {
                    const auto& edge_target = table_.method(edge.target.method);
                    if (!(edge_target.flags & 0x10u) && !table_.is_value_type(edge_target.owner)) {
                        if (edge_inputs.empty()) {
                            edge_inputs.resize(edge_target.parameters.size() + 1);
                        }
                        if (edge_inputs[0].kind == ir::FactKind::Unknown ||
                            edge_inputs[0].kind == ir::FactKind::Null) {
                            edge_inputs[0] = ir::Fact{ir::FactKind::NonNull};
                        }
                    }
                }
                enqueue(edge.target.method, std::move(edge_inputs));
            } catch (Failure& failure) {
                const auto caller = table_.method(edge.caller).definition;
                locate_call(failure, caller, edge.il_offset);
                throw;
            }
        }
    }

    // Cold blocks still require exact binding and type checks. They do not
    // contribute executable dependencies, initializer obligations or grants.
    template<bool executable>
    static ManagedBinding bind(void* context, ManagedOp op, Index token, Index offset) {
        auto& self = *static_cast<ManagedPlanner*>(context);
        try {
            if (executable && self.charged_edges_.emplace(self.current_, offset).second) {
                consume(self.left_.edges, "Managed plan edge limit exceeded");
            }
            if (self.pinned_) {
                return self.pinned_->binding(op, token, offset);
            }
            if (self.clone_) {
                if (const auto view = self.clone_->binding(self.table_, self.current_, op, token, offset)) {
                    return *view;
                }
            }
            const auto source_method = self.table_.method(self.current_).definition;
            if (op == ManagedOp::Call && source_method.token == 0x06008135 &&
                source_method.image == self.scope_.core_library()) {
                return bcl::net10::hash_worker_call(self.table_, self.current_, token, offset);
            }
            if (self.language_ && op == ManagedOp::Call && token == 0x06000051) {
                if (offset == 0x1a) {
                    return self.language_->size;
                }
                if (offset == 0x62) {
                    return self.language_->data;
                }
                reject(Error::Unsupported, "Unverified UI language call");
            }
            if (self.lifetime_wrapper_) {
                if (const auto lw = self.lifetime_wrapper_->binding(op, token, offset)) {
                    if (executable) {
                        self.include_type(self.table_.method(lw->symbol).owner);
                    }
                    return *lw;
                }
            }
            if (self.platform_sync_wrapper_) {
                if (const auto pw = self.platform_sync_wrapper_->binding(op, token, offset)) {
                    if (executable) {
                        if (pw->symbol) {
                            self.include_type(self.table_.method(pw->symbol).owner);
                        }
                        for (const auto ex_t :
                             bcl::net10::platform_sync_service_exception_types(self.table_, pw->service)) {
                            if (ex_t && self.table_.type(ex_t).element == 0u) {
                                self.include_type(ex_t);
                                if (!self.table_.is_value_type(ex_t)) {
                                    self.prepare_object_allocation(ex_t);
                                }
                            }
                        }
                    }
                    if (op == ManagedOp::Call || op == ManagedOp::CallVirt || op == ManagedOp::NewObject) {
                        self.calls_.emplace(offset, Declaration{token, pw->owner.type});
                    }
                    return *pw;
                }
            }
            if (self.resource_wrapper_) {
                if (const auto rw = self.resource_wrapper_->binding(op, token, offset)) {
                    if (executable) {
                        if (rw->symbol) {
                            self.include_type(self.table_.method(rw->symbol).owner);
                        }
                        if (const auto alloc_t =
                                bcl::net10::resource_service_allocation_type(self.table_, rw->service)) {
                            if (self.table_.type(alloc_t).element == 0u) {
                                self.include_type(alloc_t);
                                if (!self.table_.is_value_type(alloc_t)) {
                                    self.prepare_object_allocation(alloc_t);
                                }
                            }
                        }
                        for (const auto ex_t :
                             bcl::net10::resource_service_exception_types(self.table_, rw->service)) {
                            if (ex_t && self.table_.type(ex_t).element == 0u) {
                                self.include_type(ex_t);
                                if (!self.table_.is_value_type(ex_t)) {
                                    self.prepare_object_allocation(ex_t);
                                }
                            }
                        }
                    }
                    if (op == ManagedOp::Call || op == ManagedOp::CallVirt || op == ManagedOp::NewObject) {
                        self.calls_.emplace(offset, Declaration{token, rw->owner.type});
                    }
                    return *rw;
                }
            }
            if (self.tracing_wrapper_) {
                if (const auto tw = self.tracing_wrapper_->binding(op, token, offset)) {
                    if (executable) {
                        if (tw->symbol) {
                            self.include_type(self.table_.method(tw->symbol).owner);
                        }
                        if (bcl::net10::is_tracing_service_tag(tw->service) &&
                            bcl::net10::tracing_service_from_tag(tw->service) ==
                                bcl::net10::TracingService::NewProviderWeakRef &&
                            tw->value.kind == Kind::Ref && tw->value.type) {
                            self.include_type(tw->value.type);
                            self.prepare_object_allocation(tw->value.type);
                        }
                    }
                    if (op == ManagedOp::Call || op == ManagedOp::CallVirt || op == ManagedOp::NewObject) {
                        self.calls_.emplace(offset, Declaration{token, tw->owner.type});
                    }
                    return *tw;
                }
            }
            if (const auto projection = self.iterator_.binding(op, token, offset)) {
                if (executable) {
                    types::validate_method_constraints(self.table_, projection->symbol);
                    self.include_type(self.table_.method(projection->symbol).owner);
                }
                return *projection;
            }
            if (const auto rt = self.runtime_type_.binding(op, token, offset)) {
                if (executable && op == ManagedOp::Call) {
                    self.calls_.emplace(offset, Declaration{token, rt->owner.type});
                    if (rt->service == static_cast<Index>(bcl::net10::Service::RuntimeTypeCacheCast)) {
                        self.include_type(rt->value.type);
                    }
                }
                return *rt;
            }
            if (const auto ps = self.pinned_string_.binding(op, token, offset)) {
                if (op == ManagedOp::Call || op == ManagedOp::CallVirt) {
                    self.calls_.emplace(offset, Declaration{token, ps->owner.type});
                    if (executable) {
                        const auto& ps_target = self.table_.method(ps->symbol);
                        self.access(ps_target.owner, ps_target.flags);
                        types::validate_method_constraints(self.table_, ps->symbol);
                        self.include_type(ps_target.owner);
                    }
                } else if (op == ManagedOp::ElementAddress && executable) {
                    self.layouts_.storage(ps->symbol);
                }
                return *ps;
            }
            if (const auto sv = self.stack_struct_view_.binding(op, token, offset)) {
                if (op == ManagedOp::Call) {
                    self.calls_.emplace(offset, Declaration{token, sv->owner.type});
                    if (executable) {
                        const auto& sv_target = self.table_.method(sv->symbol);
                        self.access(sv_target.owner, sv_target.flags);
                        types::validate_method_constraints(self.table_, sv->symbol);
                        self.include_type(sv_target.owner);
                    }
                } else if (op == ManagedOp::FieldAddress && executable) {
                    const auto& f = self.table_.field(sv->symbol);
                    self.access(f.owner, f.flags);
                    self.layouts_.field_offset(sv->symbol);
                    self.layouts_.stack(f.value);
                }
                return *sv;
            }
            if (const auto query = self.views_.binding(op, token, offset)) {
                if (op == ManagedOp::Call) {
                    self.calls_.emplace(offset, Declaration{token, query->owner.type});
                    if (executable) {
                        types::validate_method_constraints(self.table_, query->symbol);
                        self.include_type(self.table_.method(query->symbol).owner);
                    }
                }
                return *query;
            }
            switch (op) {
            case ManagedOp::LoadString: {
                const auto caller = self.table_.method(self.current_).definition;
                Bytes bytes{};
                try {
                    bytes = metadata::string_literal(self.scope_.image(caller.image), token);
                } catch (Failure& failure) {
                    // A #US token always belongs to the calling image. Retain
                    // the heap offset when adding the caller and IL position.
                    failure.image_index = caller.image;
                    throw;
                }
                ManagedBinding string;
                string.symbol = token;
                string.value = self.describe(self.table_.core_type("String"));
                string.string_length = bytes.size / 2;
                return string;
            }
            case ManagedOp::LoadFunction: case ManagedOp::LoadVirtualFunction: case ManagedOp::CallIndirect: {
                auto binding = self.bind_function(op, token, offset, executable);
                self.calls_.emplace(offset, Declaration{token, binding.owner.type});
                return binding;
            }
            case ManagedOp::Call: case ManagedOp::CallVirt: case ManagedOp::NewObject: {
                auto binding = self.call(op, token, offset, executable && !self.class_wrapper_);
                if (binding.argument_frame && op == ManagedOp::Call) {
                    binding.nonzero_result = bcl::net10::argument_nonzero(
                        self.table_, self.current_, self.inputs_.at(self.current_), op, token, offset);
                }
                self.calls_.emplace(offset, Declaration{token, binding.owner.type});
                return binding;
            }
            case ManagedOp::LoadField: case ManagedOp::StoreField: case ManagedOp::FieldAddress:
            case ManagedOp::LoadStatic: case ManagedOp::StoreStatic: case ManagedOp::StaticAddress: {
                auto binding = self.field(op, token, offset, executable);
                if (binding.argument_frame && op == ManagedOp::LoadField) {
                    binding.nonzero_result = bcl::net10::argument_nonzero(
                        self.table_, self.current_, self.inputs_.at(self.current_), op, token, offset);
                }
                return binding;
            }
            default:
                return self.type_use(op, token, executable);
            }
        } catch (Failure& failure) {
            locate_call(failure, self.table_.method(self.current_).definition, offset);
            throw;
        }
    }

    static ManagedBinding bind_static_virtual(void* context, Index token, Index constraint,
                                              Index offset, bool signatures) {
        auto& self = *static_cast<ManagedPlanner*>(context);
        const auto source = self.table_.method(self.current_).definition;
        try {
            if (!signatures && self.charged_edges_.emplace(self.current_, offset).second) {
                consume(self.left_.edges, "Static dispatch edge limit exceeded");
            }
            const auto receiver = self.table_.bind_type(self.current_, constraint);
            const auto declaration = self.table_.bind_method(self.current_, token);
            const auto& slot = self.table_.method(declaration);
            self.access(slot.owner, slot.flags);
            // A private explicit implementation remains callable through
            // its accessible interface slot, never by its MethodDef alone.
            ManagedBinding binding;
            binding.constrained_type = receiver;
            binding.symbol = types::resolve_static_interface(self.table_, receiver, declaration);
            const auto& method = self.table_.method(binding.symbol);
            if (!signatures && !slot.arguments.empty()) {
                // A MethodImpl substitutes the closed receiver for the
                // interface owner, but forwards the MethodSpec unchanged.
                // Attribute growing method arguments to the actual body.
                auto call = self.table_.symbolic_call(source, token);
                if (call.definition != slot.definition || method.arguments != slot.arguments) {
                    reject(Error::BadImage, "Inconsistent generic static dispatch");
                }
                call.definition = method.definition;
                call.owner_arguments.clear();
                self.substitutions_.record(source, call);
            }
            if (!(method.flags & 0x10) || method.result != slot.result ||
                method.parameters != slot.parameters) {
                reject(Error::BadImage, "Static interface implementation signature mismatch");
            }
            binding.value = self.describe(method.result, !signatures);
            binding.value.readonly_byref = method.read_only_index;
            for (const auto parameter : method.parameters) {
                binding.parameters.push_back(self.describe(parameter, !signatures));
            }
            if (!signatures && bcl::net10::classify_planned_service(
                    self.scope_, source, method.definition, offset, self.remaining_work_) != bcl::net10::Service::Managed) {
                reject(Error::Unsupported, "Static interface target requires an ordinary IL body");
            }
            return binding;
        } catch (Failure& failure) {
            locate_call(failure, source, offset);
            throw;
        }
    }

    TypeId access(TypeId owner, Index flags) {
        const auto caller = table_.method(current_).owner;
        const auto source = table_.type(caller).definition;
        const auto target = table_.type(owner).definition;
        const bool same = source.image == target.image;
        const auto visibility = flags & 7u;
        const bool family = visibility == 4 || (visibility == 2 && same) ||
                            (visibility == 5 && !same);
        const bool is_static = (flags & 0x10u) != 0;
        bool declared_in_self_or_outer = false;
        if (family && same && target.token) {
            for (auto outer = source; outer.token; outer.token = scope_.enclosing(outer)) {
                if (outer.token == target.token) {
                    declared_in_self_or_outer = true;
                    break;
                }
            }
        }
        TypeId family_receiver = owner;
        if (family && !declared_in_self_or_outer) {
            const bool owner_interface = target.token &&
                (scope_.image(target.image).tables().column(target.token, 0) & 0x20u) != 0;
            const auto in_class_hierarchy = [&](TypeId start) {
                auto current = start;
                std::set<TypeId> seen;
                while (current) {
                    if (current == owner || (is_static && target.token &&
                                             table_.type(current).definition == target)) {
                        return true;
                    }
                    if (!seen.insert(current).second) {
                        reject(Error::BadImage, "Cycle in protected access path");
                    }
                    current = table_.base_type(current);
                }
                return false;
            };
            const auto in_interface_hierarchy = [&](TypeId start) {
                if (!is_static) {
                    return types::constrained_receiver(table_, start, owner);
                }
                if (!target.token) return false;
                std::vector<TypeId> pending{start};
                std::set<TypeId> seen{start};
                while (!pending.empty()) {
                    consume(remaining_work_, "Protected interface hierarchy limit exceeded");
                    const auto current = pending.back();
                    pending.pop_back();
                    if (current == owner || table_.type(current).definition == target) {
                        return true;
                    }
                    const auto base = table_.base_type(current);
                    if (base) {
                        if (!seen.insert(base).second) {
                            reject(Error::BadImage, "Cycle in protected access path");
                        }
                        pending.push_back(base);
                    }
                    for (const auto iface : types::direct_interfaces(table_, current)) {
                        if (seen.insert(iface).second) {
                            pending.push_back(iface);
                        }
                    }
                }
                return false;
            };
            const auto matches = [&](TypeId start) {
                return owner_interface ? in_interface_hierarchy(start) : in_class_hierarchy(start);
            };
            TypeId granted = 0;
            if (matches(caller)) {
                granted = caller;
            } else if (source.token) {
                const auto& caller_args = table_.type(caller).arguments;
                for (auto outer = scope_.enclosing(source); outer; outer = scope_.enclosing({source.image, outer})) {
                    Index arity = 0;
                    table_.relations(source.image).parameters.visit((outer & 0x00ffffffu) << 1,
                                                                    [&](Index) { ++arity; });
                    TypeId enclosing = 0;
                    if (arity == 0) {
                        enclosing = table_.bind_type_in(caller, outer);
                    } else if (arity == 1 && !caller_args.empty()) {
                        const auto& arg = table_.type(caller_args.front());
                        if (!arg.open_definition && arg.definition.token &&
                            arg.element != 1 && arg.element != 0x16) {
                            enclosing = table_.construct_unary(table_.bind_type_token(current_, outer),
                                                               caller_args.front());
                        }
                    }
                    if (enclosing && matches(enclosing)) {
                        granted = enclosing;
                        break;
                    }
                }
            }
            if (!granted) {
                reject(Error::Unsupported, "Protected access outside declaring hierarchy");
            }
            if (!is_static) {
                family_receiver = granted;
            }
        }
        check_access(scope_, source, target, flags, family);
        return family_receiver;
    }

    ManagedBinding bind_function(ManagedOp op, Index token, Index offset, bool executable) {
        ManagedBinding binding;
        if (op == ManagedOp::CallIndirect) {
            const auto sig = validate_managed_calli_signature(table_, current_, token);
            const auto& args = table_.type(sig).arguments;
            binding.symbol = 0;
            binding.owner = {Kind::Function, sig};
            types::validate_constraints(table_, args[0]);
            binding.value = describe(args[0], executable);
            for (std::size_t i = 1; i < args.size(); ++i) {
                types::validate_constraints(table_, args[i]);
                binding.parameters.push_back(describe(args[i], executable));
            }
            return binding;
        }
        binding.symbol = table_.bind_method(current_, token);
        const auto& target = table_.method(binding.symbol);
        views_.check_consumer(scope_, target.definition, offset);
        const auto receiver = access(target.owner, target.flags);
        types::validate_method_constraints(table_, binding.symbol);
        const auto info = scope_.image(target.definition.image).method(target.definition.token);
        const bool instance = (target.flags & 0x10) == 0;
        if (info.name == ".ctor" || info.name == ".cctor" ||
            (op == ManagedOp::LoadVirtualFunction && (!instance || !(target.flags & 0x40))) ||
            (op == ManagedOp::LoadFunction && (target.flags & 0x400))) {
            reject(Error::BadImage, "Invalid method pointer declaration");
        }
        if (executable && types::is_finalizer_method(table_, binding.symbol)) {
            if (!allow_lifetime_ || op != ManagedOp::Call ||
                !types::is_finalizer_method(table_, current_) ||
                !allows_lifetime_hierarchy(scope_, table_, target.owner, allow_tracing_)) {
                reject(Error::Unsupported, "Finalizer execution requires an explicit lifetime host");
            }
        }
        if ((target.flags & 0x2000) || (op == ManagedOp::LoadFunction && (target.flags & 0x60) == 0x40) ||
            (instance && table_.is_value_type(target.owner)) ||
            !types::core_method_attributes(table_, binding.symbol, "System.Runtime.InteropServices",
                                            "UnmanagedCallersOnlyAttribute").empty()) {
            reject(Error::Unsupported, "Unsupported managed method pointer shape");
        }
        if (is_function_producer_candidate(table_, binding.symbol)) {
            reject(Error::Unsupported, "Function producer cannot be captured as a function pointer or delegate");
        }
        if (instance) {
            binding.owner = describe(receiver, executable);
            if (op == ManagedOp::LoadFunction) {
                binding.value = {Kind::Function, 0};
            }
        } else if (op == ManagedOp::LoadFunction) {
            try {
                const auto sig = validate_managed_function_target(table_, binding.symbol, token);
                binding.value = {Kind::Function, sig};
            } catch (const Failure& failure) {
                if (failure.code != Error::Unsupported) {
                    throw;
                }
                binding.value = {Kind::Function, 0};
            }
        }
        return binding;
    }

    ManagedBinding call(ManagedOp op, Index token, Index offset, bool executable) {
        ManagedBinding binding;
        binding.symbol = table_.bind_method(current_, token);
        const auto& target = table_.method(binding.symbol);
        views_.check_consumer(scope_, target.definition, offset);
        types::validate_method_constraints(table_, binding.symbol);
        const auto receiver = access(target.owner, target.flags);
        const auto info = scope_.image(target.definition.image).method(target.definition.token);
        const bool instance = (target.flags & 0x10) == 0;
        binding.argument_frame = target.owner == argument_handle_ || target.owner == argument_iterator_;
        binding.returns_typed_reference = bcl::net10::returns_typed_reference(scope_, target.definition);
        if (op != ManagedOp::Call && !instance) {
            reject(Error::BadImage, "Static method used as instance");
        }
        if (executable && (target.flags & 0x2000) && !scope_.is_framework(target.definition.image)) {
            if (!plan_.host_entry || plan_.callback != target.definition || op != ManagedOp::Call ||
                (approved_callback_ ? approved_callback_ != binding.symbol
                                    : !callback_import(table_, binding.symbol))) {
                reject(Error::Unsupported, "Unapproved host import");
            }
            approved_callback_ = binding.symbol;
            binding.host_callback = true;
            binding.value = describe(target.result);
            binding.parameters.push_back(binding.value);
            include_type(target.owner);
            return binding;
        }
        if (info.name == ".cctor") {
            reject(Error::Unsupported, "Explicit type initializer call");
        }
        if (executable && types::is_finalizer_method(table_, binding.symbol)) {
            if (!allow_lifetime_ || op != ManagedOp::Call ||
                !types::is_finalizer_method(table_, current_) ||
                !allows_lifetime_hierarchy(scope_, table_, target.owner, allow_tracing_)) {
                reject(Error::Unsupported, "Finalizer execution requires an explicit lifetime host");
            }
        }
        if (target.definition.token == 0x06000551 &&
            bcl::net10::terminal_wrapper(table_, binding.symbol)) {
            reject(Error::Unsupported, "Unverified terminal marshalling caller");
        }
        if (instance) {
            binding.owner = describe(receiver, executable);
        }
        if (op == ManagedOp::Call) {
            const auto& caller = table_.method(current_);
            const auto operation = bcl::net10::object_type_operation(
                scope_, caller.definition, target.definition, offset);
            if (operation != bcl::net10::Service::Managed) {
                binding.parameters.push_back(describe(caller.owner, executable));
                binding.value = operation == bcl::net10::Service::TypeReceiver
                    ? binding.parameters.front() : describe(target.result, executable);
                if (executable) {
                    include_type(target.owner);
                    binding.service = static_cast<Index>(operation);
                    if (operation == bcl::net10::Service::ResolveRuntimeType) {
                        prepare_type_identity(table_, layouts_);
                    }
                }
                return binding;
            }
            if (const auto wu_elem = local_alloc_.write_unaligned_element(binding.symbol, offset)) {
                binding.parameters = {ValueType{Kind::ByRef, wu_elem}, describe(wu_elem, executable)};
                binding.value = {};
                return binding;
            }
        }
        const bool resource_read = op == ManagedOp::Call && resource_index_ &&
            resource_index_->read(binding.symbol, offset);
        if (executable && resource_read) {
            resource_read_ = binding.symbol;
        }
        const bool resource_span = op == ManagedOp::NewObject && current_ == resource_read_ &&
            bcl::net10::resource_span_call(table_, current_, binding.symbol, offset);
        const bool typed_stack = !target.parameters.empty() &&
            table_.type(target.parameters.front()).element == 0x0f &&
            ((op == ManagedOp::NewObject &&
              ((language_ && offset == 0x35 && language_->span_constructor == binding.symbol) ||
               (stack_window_.creation == offset && stack_window_.constructor == binding.symbol) ||
               bcl::net10::stack_span_call(table_, current_, binding.symbol, offset))) ||
             ((op == ManagedOp::NewObject || op == ManagedOp::Call) &&
              (local_alloc_.matches_constructor(binding.symbol, offset) ||
               rva_spans_.matches_constructor(binding.symbol, offset))));
        const auto stack_element = typed_stack || resource_span ? table_.type(target.owner).arguments.at(0) : 0u;
        if ((typed_stack || resource_span) && executable) {
            stack_span_elements_.emplace(binding.symbol, stack_element);
        }
        for (Index i = 0; i < target.parameters.size(); ++i) {
            if (!i && (resource_read || resource_span)) {
                const auto ptr = resource_read ? target.parameters[i] : table_.method(current_).parameters[i];
                binding.parameters.push_back({Kind::Resource, ptr});
                continue;
            }
            binding.parameters.push_back(!i && typed_stack
                ? ValueType{Kind::ByRef, stack_element} : describe(target.parameters[i], executable));
        }
        if (target.vararg) {
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
            const auto optional = table_.vararg_count(current_, token, binding.symbol);
            binding.vararg_start = static_cast<Index>(target.parameters.size());
            binding.parameters.insert(binding.parameters.end(), optional, describe(table_.primitive(8)));
#else
            reject(Error::Unsupported, "No reviewed vararg frame for this target");
#endif
        }
        if (op == ManagedOp::Call && table_.type(target.result).element == 0x0f &&
            bcl::net10::alignment_projection(table_, current_, binding.symbol, offset,
                                              inputs_.at(current_))) {
            binding.value = {Kind::NativeInt, table_.primitive(0x19)};
            if (executable) {
                include_type(target.owner);
                binding.service = static_cast<Index>(bcl::net10::Service::AddressAlignment);
            }
            return binding;
        }
        binding.value = describe(target.result, executable);
        if (op == ManagedOp::Call && !instance && !binding.service && !binding.host_callback &&
            !binding.constrained_type && binding.symbol != plan_.entry &&
            binding.value.kind == Kind::NativeInt &&
            table_.type(target.result).element == 0x18u) {
            if (const auto prod = proven_function_producer(table_, binding.symbol)) {
                binding.value = {Kind::Function, prod->signature};
                if (executable) {
                    function_producers_.emplace(binding.symbol, *prod);
                }
            }
        }
        if (function_producers_.count(binding.symbol) && binding.value.kind != Kind::Function) {
            reject(Error::BadImage, "Promoted function producer cannot be called as native int");
        }
        binding.value.readonly_byref = target.read_only_index;
        if (op == ManagedOp::Call) {
            if (const auto matrix_svc = bcl::net10::bind_matrix_view(
                    table_, layouts_, current_, binding, offset, &remaining_work_);
                matrix_svc != bcl::net10::Service::Managed) {
                if (executable) {
                    include_type(target.owner);
                    binding.service = static_cast<Index>(matrix_svc);
                }
                return binding;
            }
            if (const auto guid_svc = bcl::net10::bind_guid_view_call(
                    table_, layouts_, current_, binding, offset, &remaining_work_);
                guid_svc != bcl::net10::Service::Managed) {
                if (executable) {
                    include_type(target.owner);
                } else {
                    binding.service = 0;
                }
                return binding;
            }
            if (bcl::net10::bind_same_root_byte_offset(
                    table_, current_, binding, offset, &remaining_work_)) {
                if (executable) {
                    include_type(target.owner);
                } else {
                    binding.service = 0;
                }
                return binding;
            }
        }
        if (binding.value.kind == Kind::TypedRef && !binding.returns_typed_reference) {
            reject(Error::Unsupported, "Unapproved typed reference producer");
        }
        if (op == ManagedOp::Call && !instance && !binding.parameters.empty() &&
            binding.parameters.back().kind == Kind::ByRef) {
            binding.writes_last_argument = bcl::net10::span_data_call(table_, current_, binding.symbol, offset) ||
                (!binding.parameters.back().readonly_byref && binding.parameters.size() == 1 &&
                 binding.value.kind == Kind::Void && target.arguments.size() == 1 &&
                 !types::is_byref_like(table_, target.arguments[0]) &&
                 bcl::net10::matches_skip_init(scope_, target.definition));
        }
        if (op == ManagedOp::Call && !instance && binding.parameters.size() == 2 &&
            binding.parameters[0].kind == Kind::ByRef &&
            bcl::net10::simd_readonly_receiver(scope_, target.definition)) {
            binding.parameters[0].readonly_byref = true;
        }
        if (op == ManagedOp::Call && !instance && binding.parameters.size() == 2 &&
            binding.parameters[0].kind == Kind::ByRef && binding.parameters[1].kind == Kind::ByRef &&
            bcl::net10::is_guid_equals_core(scope_, target.definition)) {
            binding.parameters[0].readonly_byref = true;
            binding.parameters[1].readonly_byref = true;
        }
        if (op == ManagedOp::Call && !instance && binding.parameters.size() == 1 &&
            binding.parameters[0].kind == Kind::ByRef &&
            (bcl::net10::volatile_readonly_receiver(scope_, target.definition) ||
             (bcl::net10::volatile_readonly_receiver(scope_, table_.method(current_).definition) &&
              bcl::net10::classify_service_at(scope_, table_.method(current_).definition,
                                              target.definition) ==
                  bcl::net10::Service::VolatileBorrow) ||
             bcl::net10::atomic_read_caller(scope_, target.definition) ||
             (bcl::net10::atomic_read_caller(scope_, table_.method(current_).definition) &&
              bcl::net10::matches_inline_projection(scope_, target.definition,
                                                    bcl::net10::Service::InlineBorrow)))) {
            binding.parameters[0].readonly_byref = true;
        }
        binding.constructor = instance && info.name == ".ctor" &&
            (target.flags & 0x1800) == 0x1800 && binding.value.kind == Kind::Void;
        if (binding.constructor && op == ManagedOp::Call && binding.owner.kind == Kind::Value) {
            binding.writes_receiver = (target.owner == argument_iterator_ &&
                target.parameters.size() == 1 && target.parameters.front() == argument_handle_) ||
                typed_stack;
        }
        if (op == ManagedOp::NewObject) {
            const auto def = table_.type(target.owner).definition;
            const auto flags = scope_.image(def.image).tables().column(def.token, 0);
            if (receiver != target.owner || !binding.constructor || (flags & 0x80)) {
                reject(Error::BadImage, "Invalid object constructor");
            }
            const auto owner_element = table_.type(target.owner).element;
            const bool native_int_value = binding.owner.kind == Kind::NativeInt &&
                table_.is_value_type(target.owner) &&
                (owner_element == 0x18 || owner_element == 0x19);
            if (executable && binding.owner.kind != Kind::Ref && binding.owner.kind != Kind::Value &&
                !native_int_value) {
                reject(Error::Unsupported, "Primitive construction requires a separate contract");
            }
            if (executable && native_int_value) {
                const auto& layout = layouts_.stack(target.owner);
                if (!layout.borrow_offsets.empty() || layout.layout.kind() != types::StorageKind::NativeInt ||
                    layout.layout.size_bytes() != layout.layout.target().pointer_bytes) {
                    reject(Error::Unsupported, "Primitive construction requires a separate contract");
                }
            }
            if (executable && table_.type(target.owner).element == 0x0e) {
                if (!string_factories_.count(binding.symbol)) {
                    if (bcl::net10::matches_array_string_constructor(scope_, target.definition, false)) {
                        const auto id = bcl::net10::array_string_factory(table_, binding.symbol);
                        string_factories_.emplace(binding.symbol, id);
                    } else if (bcl::net10::matches_managed_string_constructor(scope_, target.definition, false)) {
                        const auto id = bcl::net10::managed_string_factory(table_, binding.symbol);
                        string_factories_.emplace(binding.symbol, id);
                    } else {
                        string_factory_ = bcl::net10::string_factory(table_, binding.symbol);
                        string_allocator_ = table_.bind_method(string_factory_, 0x06000966);
                        span_reference_ = table_.bind_method(string_factory_, 0x2b000006);
                        string_factories_.emplace(binding.symbol, string_factory_);
                    }
                }
                binding.value = binding.owner;
                return binding;
            }
            if (executable && binding.owner.kind == Kind::Ref) {
                prepare_object_allocation(target.owner);
            }
            binding.value = binding.owner;
        }
        if ((op == ManagedOp::NewObject || op == ManagedOp::CallVirt) &&
            types::is_delegate_type(table_, target.owner)) {
            const auto shape = types::delegate_shape(table_, target.owner);
            if (binding.symbol != (op == ManagedOp::NewObject ? shape.constructor : shape.invoke)) {
                reject(Error::Unsupported, "Only delegate construction and Invoke are supported");
            }
            if (executable) {
                types::validate_delegate_layout(table_, layouts_, target.owner);
                include_type(target.owner);
            }
            binding.delegate = true;
            return binding;
        }
        if (allow_lifetime_) {
            const auto caller_def = table_.method(current_).definition;
            if (allow_tracing_) {
                const auto tsvc = bcl::net10::classify_tracing_service_at(scope_, caller_def, target.definition);
                if (tsvc != bcl::net10::TracingService::None) {
                    const auto& desc = bcl::net10::describe_tracing_service(tsvc);
                    const bool call_ok = desc.caller_restricted
                        ? (op == ManagedOp::Call && !(target.flags & 0x40u))
                        : ((op == ManagedOp::Call || op == ManagedOp::CallVirt) && !(target.flags & 0x40u));
                    if (call_ok) {
                        if (desc.writes_last_argument) {
                            binding.writes_last_argument = true;
                        }
                        if (executable) {
                            include_type(target.owner);
                            binding.service = bcl::net10::tracing_service_tag(tsvc);
                            return binding;
                        }
                    }
                }
            }
            if (allow_platform_sync_ && op == ManagedOp::Call && !(target.flags & 0x40u)) {
                const auto psvc = bcl::net10::classify_platform_sync_service_at(
                    scope_, caller_def, target.definition);
                if (executable && psvc != bcl::net10::PlatformSyncService::None) {
                    include_type(target.owner);
                    const auto tag = bcl::net10::platform_sync_service_tag(psvc);
                    for (const auto ex_t :
                         bcl::net10::platform_sync_service_exception_types(table_, tag)) {
                        if (ex_t && table_.type(ex_t).element == 0u) {
                            include_type(ex_t);
                            if (!table_.is_value_type(ex_t)) {
                                prepare_object_allocation(ex_t);
                            }
                        }
                    }
                    binding.service = tag;
                    return binding;
                }
            }
            if (op == ManagedOp::Call && !(target.flags & 0x40u)) {
                const auto lsvc = bcl::net10::classify_lifetime_service_at(scope_, caller_def, target.definition);
                if (lsvc == bcl::net10::LifetimeService::DependentGetTargetAndDependent) {
                    binding.writes_last_argument = true;
                }
                if (executable && lsvc != bcl::net10::LifetimeService::None) {
                    include_type(target.owner);
                    binding.service = bcl::net10::lifetime_service_tag(lsvc);
                    return binding;
                }
            }
            if (executable &&
                (lifetime_options_.resource_key_experiment || lifetime_options_.com_absent_experiment)) {
                const auto exp = bcl::net10::classify_lifetime_experiment_at(
                    scope_, caller_def, target.definition, lifetime_options_);
                if (exp != bcl::net10::LifetimeService::None &&
                    ((op == ManagedOp::Call && !(target.flags & 0x40u)) ||
                     (exp == bcl::net10::LifetimeService::ExperimentComRefusal &&
                      (op == ManagedOp::Call || op == ManagedOp::CallVirt)))) {
                    include_type(target.owner);
                    binding.service = bcl::net10::lifetime_service_tag(exp);
                    return binding;
                }
            }
        }
        if (executable) {
            if (const auto proof = plan_.dispatch.factory(current_)) {
                const auto service = proof->service(table_, binding.symbol, op, offset);
                if (bcl::net10::factory_service(service)) {
                    binding.service = static_cast<Index>(service);
                    return binding;
                }
            }
        }
        if (!executable || (op == ManagedOp::CallVirt && (target.flags & 0x40))) {
            return binding;
        }
        if (bcl::net10::matches_string_constructor(scope_, target.definition, true) ||
            bcl::net10::matches_array_string_constructor(scope_, target.definition, true) ||
            bcl::net10::matches_managed_string_constructor(scope_, target.definition, true)) {
            reject(Error::Unsupported, "String factory requires a verified constructor");
        }
        if (bcl::net10::matches_string_allocator(scope_, target.definition)) {
            if (bcl::net10::concat_allocator(table_, current_, offset)) {
                string_allocator_ = binding.symbol;
            } else if (current_ != string_factory_ || offset != 0x17 || binding.symbol != string_allocator_) {
                reject(Error::Unsupported, "String allocation requires a verified construction chain");
            }
        }
        if (target.definition.image == scope_.core_library() &&
            target.definition.token == 0x06007baf && binding.value.kind == Kind::ByRef &&
            (binding.symbol != span_reference_ || current_ != string_factory_ || offset != 0x23) &&
            !(op == ManagedOp::Call &&
              (bcl::net10::readonly_bytes::source(table_, current_, binding) ||
               bcl::net10::readonly_bytes::readonly_span_ref_call(table_, current_, binding)))) {
            if (op == ManagedOp::Call &&
                bcl::net10::bind_readonly_span_get_reference(
                    table_, layouts_, current_, binding, offset, &remaining_work_)) {
                include_type(target.owner);
                return binding;
            }
            reject(Error::Unsupported, "Unproven lifetime of returned span reference");
        }
        if (op == ManagedOp::Call &&
            bcl::net10::bind_array_raw_data_reference(
                table_, current_, binding, offset, &remaining_work_)) {
            include_type(target.owner);
            return binding;
        }
        if (op == ManagedOp::Call) {
            const auto service = bcl::net10::readonly_bytes::bind(table_, current_, binding, offset, remaining_work_);
            if (service != bcl::net10::Service::Managed) {
                if (service == bcl::net10::Service::BitwiseEquatable) {
                    (void)bcl::net10::bitwise_equatable(table_, binding.symbol);
                }
                include_type(target.owner);
                binding.service = static_cast<Index>(service);
                return binding;
            }
        }
        if (op == ManagedOp::Call && bcl::net10::is_field_span(table_, current_) &&
            (offset == 18 || offset == 23)) return binding;
        if (op == ManagedOp::Call && offset == 7 &&
            bcl::net10::span_covariance_site(table_, current_, binding, offset)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::SpanCovariance);
            return binding;
        }
        if (op == ManagedOp::Call && (offset == 0x64u || offset == 0x65u) &&
            bcl::net10::span_cast_site(table_, current_, binding, offset)) {
            const auto from = table_.method(current_).arguments[0];
            const auto to = table_.method(current_).arguments[1];
            if (!bcl::net10::valid_span_cast_layouts(table_, layouts_, from, to)) {
                reject(Error::Unsupported, "Span cast requires unmanaged fixed layout value types");
            }
            include_type(target.owner);
            binding.service = static_cast<Index>(
                offset == 0x64u ? bcl::net10::Service::ReadonlyBytes
                                : bcl::net10::Service::ReinterpretByRef);
            return binding;
        }
        if (op == ManagedOp::Call &&
            (inline_.bind(binding, offset) ||
             bcl::net10::bind_enum_read(table_, current_, binding, offset, remaining_work_) ||
             bcl::net10::bind_boxed_primitive_read(table_, current_, binding, offset, remaining_work_) ||
             bcl::net10::bind_array_identity(table_, layouts_, current_, binding) ||
             bcl::net10::bind_zero_window(table_, layouts_, binding) ||
             bcl::net10::bind_byte_clear(table_, layouts_, current_, binding, offset, remaining_work_))) {
            include_type(target.owner);
            return binding;
        }
        if (op == ManagedOp::Call && bcl::net10::unaligned_word_read(table_, current_, binding, offset)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::ReadUnaligned);
            return binding;
        }
        if (op == ManagedOp::Call && bcl::net10::is_string_byte_view(table_, current_, binding, offset)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::ReinterpretByRef);
            return binding;
        }
        if (op == ManagedOp::Call &&
            bcl::net10::is_value_reinterpret(table_, layouts_, current_, binding, offset, &remaining_work_)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::ReinterpretValue);
            return binding;
        }
        if (op == ManagedOp::Call && table_.method(current_).definition.image == scope_.core_library() &&
            bcl::net10::atomic_reference_view(table_, binding)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::AtomicReferenceView);
            return binding;
        }
        if (op == ManagedOp::Call && table_.method(current_).definition.image == scope_.core_library() &&
            bcl::net10::atomic_integer_view(table_, current_, binding,
                                            layouts_.storage(table_.primitive(0x18)).size_bytes())) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::AtomicIntegerView);
            return binding;
        }
        if (op == ManagedOp::Call && offset == 0x0au &&
            bcl::net10::atomic_read_cas_target(scope_, table_.method(current_).definition,
                                               target.definition)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::AtomicCompareExchange);
            return binding;
        }
        if (op == ManagedOp::Call && !bit_cast_ &&
            !bcl::net10::span_cast_caller(table_, current_, false) &&
            !bcl::net10::span_cast_caller(table_, current_, true) &&
            bcl::net10::identity_byref_view(table_, current_, binding, offset, &remaining_work_)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::IdentityByRef);
            return binding;
        }
        if (op == ManagedOp::Call && !bit_cast_ &&
            bcl::net10::readonly_primitive_view(table_, current_, binding, offset, &remaining_work_)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::ReadonlyBytes);
            return binding;
        }
        if (op == ManagedOp::Call && !bit_cast_ &&
            bcl::net10::readonly_bytes::readonly_byte_widen_view(
                table_, current_, binding, offset, &remaining_work_)) {
            include_type(target.owner);
            binding.service = static_cast<Index>(bcl::net10::Service::ReadonlyByteWiden);
            return binding;
        }
        const auto service = bit_cast_ && op == ManagedOp::Call && (offset == 0x37 || offset == 0x3c)
            ? bcl::net10::bit_cast_service(table_, current_, binding, offset)
            : bcl::net10::classify_planned_service(scope_, table_.method(current_).definition,
                                                   target.definition, offset, remaining_work_);
        binding.service = static_cast<Index>(service);
        if (service == bcl::net10::Service::BitwiseEquatable) {
            (void)bcl::net10::bitwise_equatable(table_, binding.symbol);
        }
        if (service == bcl::net10::Service::InlineElement || service == bcl::net10::Service::InlineBorrow) {
            bcl::net10::require_inline_element(table_, layouts_, current_, binding.symbol);
        }
        if (service == bcl::net10::Service::SkipInit) {
            if (op != ManagedOp::Call || instance || target.arguments.size() != 1 ||
                binding.parameters.size() != 1 || binding.parameters[0].kind != Kind::ByRef ||
                binding.parameters[0].readonly_byref || binding.value.kind != Kind::Void ||
                types::is_byref_like(table_, target.arguments[0])) {
                reject(Error::Unsupported, "Invalid SkipInit call");
            }
            (void)layouts_.storage(target.arguments[0]);
        }
        if (service == bcl::net10::Service::SubtractByRefInt32 ||
            service == bcl::net10::Service::SubtractByRefNativeInt ||
            service == bcl::net10::Service::SubtractByRefNativeUInt ||
            service == bcl::net10::Service::AddInt32 ||
            service == bcl::net10::Service::AddNativeInt ||
            service == bcl::net10::Service::AddNativeUInt) {
            if (op != ManagedOp::Call || instance || target.arguments.size() != 1 ||
                binding.parameters.size() != 2 || binding.parameters[0].kind != Kind::ByRef ||
                binding.parameters[0].readonly_byref || !(binding.value == binding.parameters[0]) ||
                binding.parameters[1].readonly_byref || !binding.parameters[1].type ||
                target.arguments[0] != binding.parameters[0].type) {
                reject(Error::Unsupported, "Invalid Unsafe element offset call");
            }
            const auto elem_id = target.arguments[0];
            const auto& elem = table_.type(elem_id);
            if (elem.open_definition || elem.element == 0x01 || elem.element == 0x16 ||
                elem_id == argument_handle_ || elem_id == argument_iterator_ ||
                types::is_byref_like(table_, elem_id)) {
                reject(Error::Unsupported, "Unsafe element offset requires a non-byref-like storage type");
            }
            (void)layouts_.storage(elem_id);
        }
        if (bcl::net10::is_simd_service(service)) {
            if (op != ManagedOp::Call || instance) {
                reject(Error::Unsupported, "Invalid SIMD service call");
            }
            bcl::net10::validate_simd_binding(table_, layouts_, binding, service);
        }
        if (service == bcl::net10::Service::MathSinCos) {
            if (op != ManagedOp::Call || instance) {
                reject(Error::Unsupported, "Invalid Math/MathF::SinCos service call");
            }
            bcl::net10::validate_math_sincos_binding(table_, layouts_, binding);
            include_type(target.result);
        }
        if (service == bcl::net10::Service::FloatToIntegerNative) {
            if (op != ManagedOp::Call || instance) {
                reject(Error::Unsupported, "Invalid ConvertToIntegerNative service call");
            }
            bcl::net10::validate_float_to_int_native_binding(table_, layouts_, current_, binding);
        }
        if (service != bcl::net10::Service::Managed) {
            include_type(target.owner);
        }
        return binding;
    }

    ManagedBinding field(ManagedOp op, Index token, Index offset, bool executable) {
        ManagedBinding binding;
        const FieldReference reference(table_, current_, token);
        binding.symbol = reference.id();
        const auto& field = table_.field(binding.symbol);
        if (types::is_delegate_storage_owner(table_, field.owner) && !views_.delegate_field(op, token, offset) &&
            (op != ManagedOp::LoadField ||
             !types::reads_invocation_storage(table_, layouts_, current_, binding.symbol))) {
            reject(Error::Unsupported, "Delegate storage is private to the execution engine");
        }
        const auto receiver = access(field.owner, field.flags);
        if (executable) {
            verify_runtime_field(table_, binding.symbol);
        }
        types::validate_constraints(table_, field.owner);
        types::validate_constraints(table_, field.value);
        if (op == ManagedOp::StaticAddress) {
            if (const auto* rva = rva_spans_.at_address(offset); rva && rva->field == binding.symbol) {
                binding.owner = describe(field.owner, false);
                binding.value = describe(rva->element, executable);
                return binding;
            }
        }
        binding.owner = describe(receiver, executable);
        const bool resource = op == ManagedOp::LoadField && resource_index_ &&
            resource_index_->load(binding.symbol, offset);
        binding.value = resource ? ValueType{Kind::Resource, field.value} : describe(field.value, executable);
        if (binding.value.kind == Kind::ByRef) {
            binding.value.readonly_byref = types::is_read_only_referent(table_, binding.symbol);
        }
        binding.argument_frame = field.owner == argument_handle_ || field.owner == argument_iterator_;
        if (binding.value.kind == Kind::TypedRef || field.value == argument_handle_ ||
            field.value == argument_iterator_) {
            reject(Error::Unsupported, "Stack-only argument field");
        }
        const bool is_static = op == ManagedOp::LoadStatic || op == ManagedOp::StoreStatic ||
                               op == ManagedOp::StaticAddress;
        if (binding.value.kind == Kind::ByRef &&
            (is_static || op == ManagedOp::FieldAddress || !types::is_byref_like(table_, field.owner))) {
            reject(Error::Unsupported, "Unproven lifetime for byref field");
        }
        if (is_static != ((field.flags & 0x10) != 0) || (field.flags & 0x3140)) {
            reject(Error::Unsupported, "Field operation requires ordinary matching storage");
        }
        const bool string_storage = !is_static && table_.type(field.owner).element == 0x0e;
        const bool read_index = string_storage && op == ManagedOp::FieldAddress &&
            (bcl::CoreBootstrap::is_string_index(table_, current_, binding.symbol, offset) ||
             bcl::net10::is_string_copy_source(table_, current_, binding.symbol, offset) ||
             (offset == 1 && current_ != plan_.entry && bcl::net10::returns_string_view(table_, current_)));
        const bool fill = string_storage &&
            ((op == ManagedOp::FieldAddress && bcl::net10::is_string_fill(table_, current_, binding.symbol, offset)) ||
             (op == ManagedOp::StoreField && bcl::net10::is_string_store(table_, current_, binding.symbol, offset)));
        if ((field.flags & 0x20) && !read_index && !fill) {
            const auto& caller = table_.method(current_);
            const auto name = scope_.image(caller.definition.image).method(caller.definition.token).name;
            const bool writable = caller.owner == field.owner &&
                (caller.flags & 0x1810u) == (is_static ? 0x1810u : 0x1800u) &&
                name == (is_static ? ".cctor" : ".ctor");
            if (!writable && op != ManagedOp::LoadField && op != ManagedOp::LoadStatic) {
                if (!is_static && op == ManagedOp::FieldAddress && !string_storage) {
                    binding.readonly_field = true;
                } else {
                    reject(Error::Unsupported, "Write access to read-only field");
                }
            }
        }
        if (is_static) {
            if (!executable) {
                return binding;
            }
            const bool frozen = bcl::net10::configuration_null(table_, binding.symbol);
            if (frozen && op != ManagedOp::LoadStatic) {
                reject(Error::Unsupported, "Immutable configuration storage cannot be changed");
            }
            include_type(field.owner, true, token);
            const bool aggregate = binding.value.kind == Kind::Value;
            const auto kind = binding.value.kind;
            if (kind == Kind::NativeInt || kind == Kind::Function) {
                const auto code = table_.type(field.value).element;
                const auto& layout = layouts_.storage(field.value);
                const bool ok_code = kind == Kind::Function ? (code == 0x1bu)
                                                            : (code == 0x18u || code == 0x19u);
                if (!ok_code || binding.value.type != field.value ||
                    layout.kind() != types::StorageKind::NativeInt ||
                    layout.size_bytes() != layout.target().pointer_bytes) {
                    reject(Error::Unsupported, "Unverified native integer field");
                }
            } else if (!aggregate && kind != Kind::I32 && kind != Kind::Ref && kind != Kind::I64 &&
                       kind != Kind::F32 && kind != Kind::F64) {
                reject(Error::Unsupported, "Static field requires additional root storage");
            }
            const bool per_thread = thread_static(binding.symbol);
            if (aggregate || op == ManagedOp::StaticAddress) {
                if (per_thread || (op == ManagedOp::StaticAddress && (field.flags & 0x20))) {
                    reject(Error::Unsupported, "No writable domain cell for this static field");
                }
                // Bind the cell shape before execution. A raw stack layout
                // cannot back a persistent slot, including a byref-like value.
                if (layouts_.storage(field.value).size_bytes() > max_transfer_bytes) {
                    reject(Error::LimitExceeded, "Static field exceeds a single managed transfer");
                }
                table_.szarray(field.value);
            }
            if (fields_.insert(binding.symbol).second) {
                if (frozen && per_thread) {
                    reject(Error::BadImage, "Thread-local configuration cannot be immutable");
                }
                plan_.fields.push_back({binding.symbol, field.owner, binding.value.kind == Kind::Ref,
                                        frozen, per_thread});
            }
        } else if (executable) {
            if (string_storage) {
                const auto caller = table_.method(current_).definition.image;
                if (scope_.core_library() != caller || (op != ManagedOp::LoadField && !read_index && !fill) ||
                    bcl::CoreBootstrap::string_field(table_, binding.symbol) == bcl::StringField::None) {
                    reject(Error::Unsupported, "String storage requires a verified read-only projection");
                }
                if (fill) {
                    binding.service = static_cast<Index>(bcl::net10::Service::StringFill);
                }
            }
            if (resource) {
                layouts_.resource_offset(binding.symbol);
            } else if (binding.owner.kind == Kind::Ref && !table_.type(field.owner).element) {
                // Instance access checks a declaration. It cannot grant a
                // concrete allocation, even in the same preparation graph.
                layouts_.instance_offset(binding.symbol);
            } else {
                layouts_.field_offset(binding.symbol);
            }
            if (executable && op == ManagedOp::FieldAddress &&
                bcl::net10::bind_guid_view_field(
                    table_, layouts_, current_, binding, offset, &remaining_work_) !=
                    bcl::net10::Service::Managed) {
                return binding;
            }
            if (binding.owner.kind == Kind::Value &&
                (op == ManagedOp::LoadField || op == ManagedOp::StoreField ||
                 op == ManagedOp::FieldAddress)) {
                auto recorded = reference;
                if (!table_.type(field.value).element && table_.is_value_type(field.value) &&
                    table_.base_type(field.value) == table_.core_type("Enum")) {
                    recorded.record_enum(binding.value.kind);
                }
                plan_.field_references.insert_or_assign({current_, offset}, recorded);
            }
        }
        return binding;
    }

    ManagedBinding type_use(ManagedOp op, Index token, bool executable) {
        ManagedBinding binding;
        if (op == ManagedOp::Arglist) {
            if (token || !table_.method(current_).vararg) {
                reject(Error::BadImage, "arglist outside a vararg method");
            }
            binding.value = describe(argument_handle_, executable);
            return binding;
        }
        if (op == ManagedOp::RefAnyType) {
            if (token) reject(Error::BadImage, "Unexpected refanytype operand");
            binding.owner = describe(table_.primitive(0x16));
            binding.value = describe(table_.core_type("RuntimeTypeHandle"), executable);
            return binding;
        }
        const auto tag = token >> 24;
        if (op == ManagedOp::TypeToken && (tag == 4 || tag == 6 || tag == 10 || tag == 43)) {
            const auto def = table_.method(current_).definition;
            const auto& tables = scope_.image(def.image).tables();
            const auto row = token & 0x00ffffffu;
            if (!row || row > tables.rows(tag)) {
                reject(Error::BadImage, "Invalid member handle token");
            }
            if (tag == 4) {
                const auto& field = table_.field(table_.bind_field(current_, token));
                access(field.owner, field.flags);
                // No type-token fact. An adjacent consumer proof is required
                // before granting any access to the field or emitting an ID.
                binding.value = describe(table_.core_type("RuntimeFieldHandle"));
                return binding;
            }
            reject(Error::Unsupported, "Member handles require a separate binding contract");
        }
        binding.symbol = op == ManagedOp::TypeToken ? table_.bind_type_token(current_, token)
                                                    : table_.bind_type(current_, token);
        if (!table_.type(binding.symbol).open_definition) {
            types::validate_constraints(table_, binding.symbol);
        }
        if (op == ManagedOp::MkRefAny || op == ManagedOp::RefAnyVal) {
            const auto& type = table_.type(binding.symbol);
            if (type.element == 1 || type.element == 0x10 || type.element == 0x0f || type.element == 0x1b ||
                types::is_byref_like(table_, binding.symbol)) {
                reject(Error::BadImage, "Invalid typed reference target");
            }
            if (executable) layouts_.storage(binding.symbol);
            const auto typed = describe(table_.primitive(0x16));
            const ValueType address{Kind::ByRef, binding.symbol};
            binding.owner = op == ManagedOp::MkRefAny ? address : typed;
            binding.value = op == ManagedOp::MkRefAny ? typed : address;
            return binding;
        }
        if (op == ManagedOp::InitObject &&
            (binding.symbol == argument_handle_ || binding.symbol == argument_iterator_)) {
            binding.argument_frame = true;
        }
        if (op == ManagedOp::TypeToken) {
            binding.value = describe(table_.core_type("RuntimeTypeHandle"));
            return binding;
        }
        if ((op == ManagedOp::Box || op == ManagedOp::UnboxAny || op == ManagedOp::Unbox ||
             op == ManagedOp::CastClass || op == ManagedOp::IsInstance) &&
            (table_.type(binding.symbol).element == 0x0f || table_.type(binding.symbol).element == 0x1b)) {
            reject(Error::BadImage, "Invalid pointer type operation");
        }
        if (op == ManagedOp::Box || op == ManagedOp::UnboxAny || op == ManagedOp::Unbox) {
            if (types::is_byref_like(table_, binding.symbol)) {
                if (op != ManagedOp::Box) {
                    reject(Error::BadImage, "Cannot box a byref-like type");
                }
            } else if (const auto nullable = layouts_.nullable(binding.symbol)) {
                if (op == ManagedOp::Unbox) {
                    // The address denotes an independent nullable temporary,
                    // including for a null reference. Prepare its hidden owner.
                    table_.szarray(binding.symbol);
                }
                if (op == ManagedOp::Box) {
                    // The nullable itself is never allocated on this path.
                    binding.owner = {Kind::Ref, nullable->underlying};
                }
            }
        }
        binding.value = describe(binding.symbol, executable);
        if (op == ManagedOp::CopyObject) {
            if (binding.value.kind == Kind::Void || binding.value.kind == Kind::ByRef) {
                reject(Error::BadImage, "cpobj requires a storage type");
            }
            if (executable) {
                // The closed storage layout supplies both the byte width
                // and the precise GC map. Do not copy a stack-only byref
                // aggregate as if its managed addresses were integers.
                if (binding.value.kind == Kind::Value && types::is_byref_like(table_, binding.symbol)) {
                    reject(Error::Unsupported, "cpobj of a byref-like value");
                }
                layouts_.storage(binding.symbol);
            }
        }
        if (op == ManagedOp::Unbox) {
            if (!table_.is_value_type(binding.symbol)) {
                reject(Error::BadImage, "Unbox requires a value type");
            }
            if (executable) {
                layouts_.storage(binding.symbol);
            }
        }
        if (op == ManagedOp::NewArray || op == ManagedOp::ElementAddress ||
            op == ManagedOp::LoadElement || op == ManagedOp::StoreElement) {
            layouts_.storage(binding.symbol);
            binding.owner = describe(table_.szarray(binding.symbol));
        }
        return binding;
    }

    void validate_forbid_function_raw_bytes() {
        std::map<TypeId, bool> cache;
        const auto contains_fn = [&](TypeId root) -> bool {
            if (!root) return false;
            if (const auto it = cache.find(root); it != cache.end()) return it->second;
            std::set<TypeId> visited;
            auto walk = [&](auto& self, TypeId id, Index depth) -> bool {
                if (!id) return false;
                if (depth > 64) return true;
                if (!visited.insert(id).second) return false;
                charge_review(remaining_work_);
                const auto& type = table_.type(id);
                if (type.element == 0x1b) return true;
                if (type.element == 0x10 || type.element == 0x1d || type.element == 0x0f) {
                    for (const auto arg : type.arguments) {
                        if (self(self, arg, depth + 1)) return true;
                    }
                    return false;
                }
                if (type.element || type.open_definition || !type.definition.token) return false;
                const auto flags = scope_.image(type.definition.image).tables().column(
                    type.definition.token, 0);
                if ((flags & 0x20u) != 0) return false;
                for (const auto f : table_.instance_fields(id)) {
                    if (self(self, table_.field(f).value, depth + 1)) return true;
                }
                if (!table_.is_value_type(id)) {
                    if (const auto base = table_.base_type(id)) {
                        if (self(self, base, depth + 1)) return true;
                    }
                }
                return false;
            };
            const bool found = walk(walk, root, 0);
            cache.emplace(root, found);
            return found;
        };
        for (const auto& method : plan_.methods) {
            for (const auto& site : method.checked.sites) {
                charge_review(remaining_work_);
                const auto reject_fn = [&]() {
                    throw Failure{Error::Unsupported, "Function pointer cannot enter raw byte operation",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                };
                if (site.op == ManagedOp::CopyBlock || site.op == ManagedOp::InitBlock) {
                    const Index dst_slot = site.source;
                    const Index src_slot = site.source + 1;
                    for (const auto& root : site.roots) {
                        if ((root.slot == dst_slot ||
                             (site.op == ManagedOp::CopyBlock && root.slot == src_slot)) &&
                            contains_fn(root.value.type)) {
                            reject_fn();
                        }
                    }
                    continue;
                }
                if (site.op == ManagedOp::AddressCast) {
                    if (contains_fn(site.result.type)) reject_fn();
                    for (const auto& root : site.roots) {
                        if (root.slot == site.source && contains_fn(root.value.type)) reject_fn();
                    }
                    continue;
                }
                if (!site.binding.service) continue;
                const auto svc = static_cast<bcl::net10::Service>(site.binding.service);
                switch (svc) {
                case bcl::net10::Service::StructFieldTailView:
                    if (contains_fn(site.binding.owner.type)) reject_fn();
                    for (const auto& root : site.roots) {
                        if (root.slot == site.source && contains_fn(root.value.type)) reject_fn();
                    }
                    break;
                case bcl::net10::Service::ReinterpretValue:
                case bcl::net10::Service::MatrixImplView:
                case bcl::net10::Service::MatrixReadonlyBorrow:
                case bcl::net10::Service::MatrixReadonlyImplView:
                case bcl::net10::Service::GuidReadonlyView:
                case bcl::net10::Service::GuidReadonlyIntView:
                case bcl::net10::Service::GuidReadonlyAddInt:
                case bcl::net10::Service::ArrayRawDataReference:
                case bcl::net10::Service::InlineElement:
                case bcl::net10::Service::InlineBorrow:
                case bcl::net10::Service::RawObjectData:
                case bcl::net10::Service::RawObjectView:
                case bcl::net10::Service::BoxedPrimitiveData:
                case bcl::net10::Service::BoxedPrimitiveView:
                case bcl::net10::Service::ArrayElementReinterpret:
                case bcl::net10::Service::ReadUnaligned:
                case bcl::net10::Service::WriteUnaligned:
                case bcl::net10::Service::CopyBlockUnaligned:
                case bcl::net10::Service::ReadonlyByteWiden:
                case bcl::net10::Service::ReadonlyBytes:
                case bcl::net10::Service::BoxValue:
                case bcl::net10::Service::SimdLaneGet:
                case bcl::net10::Service::SimdLaneSet:
                case bcl::net10::Service::SimdHalfSet:
                case bcl::net10::Service::SimdBitwise64:
                case bcl::net10::Service::SimdVectorCast:
                    for (const auto& param : site.binding.parameters) {
                        if (contains_fn(param.type)) reject_fn();
                    }
                    if (contains_fn(site.result.type)) reject_fn();
                    break;
                default:
                    break;
                }
            }
        }
    }

    void validate_forbid_raw_bytes() {
        validate_forbid_function_raw_bytes();
        if (forbid_raw_bytes_.empty()) return;
        std::map<TypeId, bool> cache;
        const auto contains = [&](TypeId root) -> bool {
            if (!root) return false;
            if (const auto it = cache.find(root); it != cache.end()) return it->second;
            std::set<TypeId> visited;
            auto walk = [&](auto& self, TypeId id, Index depth) -> bool {
                if (!id) return false;
                if (depth > 64) return true;
                if (forbid_raw_bytes_.count(id)) return true;
                if (!visited.insert(id).second) return false;
                charge_review(remaining_work_);
                const auto& type = table_.type(id);
                if (type.element == 0x10 || type.element == 0x1d || type.element == 0x0f) {
                    for (const auto arg : type.arguments) {
                        if (self(self, arg, depth + 1)) return true;
                    }
                    return false;
                }
                if (type.element || type.open_definition || !type.definition.token) return false;
                const auto flags = scope_.image(type.definition.image).tables().column(
                    type.definition.token, 0);
                if ((flags & 0x20u) != 0) return false;
                for (const auto f : table_.instance_fields(id)) {
                    if (self(self, table_.field(f).value, depth + 1)) return true;
                }
                if (!table_.is_value_type(id)) {
                    if (const auto base = table_.base_type(id)) {
                        if (self(self, base, depth + 1)) return true;
                    }
                }
                return false;
            };
            const bool found = walk(walk, root, 0);
            cache.emplace(root, found);
            return found;
        };
        for (const auto& method : plan_.methods) {
            for (const auto& site : method.checked.sites) {
                charge_review(remaining_work_);
                const auto reject_raw = [&]() {
                    throw Failure{Error::Unsupported, "Padded value cannot enter raw byte operation",
                                  unknown_offset, site.il_offset, method.definition.token, 0,
                                  method.definition.image};
                };
                if (site.op == ManagedOp::CopyBlock) {
                    const Index src_slot = site.source + 1;
                    for (const auto& root : site.roots) {
                        if (root.slot == src_slot && contains(root.value.type)) reject_raw();
                    }
                    continue;
                }
                if (site.op == ManagedOp::AddressCast) {
                    if (contains(site.result.type)) reject_raw();
                    for (const auto& root : site.roots) {
                        if (root.slot == site.source && contains(root.value.type)) reject_raw();
                    }
                    continue;
                }
                if (!site.binding.service) continue;
                const auto svc = static_cast<bcl::net10::Service>(site.binding.service);
                switch (svc) {
                case bcl::net10::Service::StructFieldTailView:
                    if (contains(site.binding.owner.type)) reject_raw();
                    for (const auto& root : site.roots) {
                        if (root.slot == site.source && contains(root.value.type)) reject_raw();
                    }
                    break;
                case bcl::net10::Service::ReinterpretByRef:
                case bcl::net10::Service::ReinterpretValue:
                case bcl::net10::Service::MatrixImplView:
                case bcl::net10::Service::MatrixReadonlyBorrow:
                case bcl::net10::Service::MatrixReadonlyImplView:
                case bcl::net10::Service::GuidReadonlyView:
                case bcl::net10::Service::GuidReadonlyIntView:
                case bcl::net10::Service::GuidReadonlyAddInt:
                case bcl::net10::Service::ArrayRawDataReference:
                case bcl::net10::Service::InlineElement:
                case bcl::net10::Service::InlineBorrow:
                case bcl::net10::Service::RawObjectData:
                case bcl::net10::Service::RawObjectView:
                case bcl::net10::Service::BoxedPrimitiveData:
                case bcl::net10::Service::BoxedPrimitiveView:
                case bcl::net10::Service::ArrayElementReinterpret:
                case bcl::net10::Service::ArrayPayload:
                case bcl::net10::Service::ArrayRawView:
                case bcl::net10::Service::ReadUnaligned:
                case bcl::net10::Service::WriteUnaligned:
                case bcl::net10::Service::MoveBytes:
                case bcl::net10::Service::ReadonlyByteWiden:
                    for (const auto& param : site.binding.parameters) {
                        if (contains(param.type)) reject_raw();
                    }
                    if (svc == bcl::net10::Service::MoveBytes) {
                        const Index src_slot = site.source + 1;
                        for (const auto& root : site.roots) {
                            if (root.slot == src_slot && contains(root.value.type)) reject_raw();
                        }
                    }
                    if ((svc == bcl::net10::Service::ReadUnaligned ||
                         svc == bcl::net10::Service::ReinterpretValue ||
                         bcl::net10::is_matrix_view_service(svc)) &&
                        contains(site.result.type)) {
                        reject_raw();
                    }
                    break;
                default:
                    break;
                }
            }
        }
    }
};

}  // namespace

CallPlan plan_managed(types::InstantiationTable& table, types::MethodId entry,
                      PlanLimits limits, const types::DelegateTargets& known,
                      const std::set<types::TypeId>& receivers,
                      const types::DelegateTargets& known_functions) {
    return ManagedPlanner::plan(table, limits, known, receivers, entry, false, {}, false, {}, false,
                                known_functions);
}

CallPlan plan_host(types::InstantiationTable& table, types::MethodId entry,
                   types::Definition callback, const types::DelegateTargets& known,
                   PlanLimits limits, const std::set<types::TypeId>& receivers,
                   const types::DelegateTargets& known_functions) {
    const auto def = table.method(entry).definition;
    if (table.scope().is_framework(def.image) || table.entry_values(def) != entry) {
        reject(Error::Unsupported, "Host entry requires an ordinary closed user method");
    }
    return ManagedPlanner::plan(table, limits, known, receivers, entry, true, callback, false, {}, false,
                                known_functions);
}

CallPlan plan_managed_lifetime(types::InstantiationTable& table, types::MethodId entry,
                               PlanLimits limits, const types::DelegateTargets& known,
                               const std::set<types::TypeId>& receivers,
                               LifetimePlanOptions options, bool allow_tracing,
                               const types::DelegateTargets& known_functions,
                               bool allow_resources, bool allow_platform_sync) {
    return ManagedPlanner::plan(table, limits, known, receivers, entry, false, {},
                                true, options, allow_tracing, known_functions,
                                allow_resources, allow_platform_sync);
}

CallPlan plan_host_lifetime(types::InstantiationTable& table, types::MethodId entry,
                            types::Definition callback, const types::DelegateTargets& known,
                            PlanLimits limits, const std::set<types::TypeId>& receivers,
                            bool allow_tracing,
                            const types::DelegateTargets& known_functions,
                            bool allow_resources, bool allow_platform_sync) {
    const auto def = table.method(entry).definition;
    if (table.scope().is_framework(def.image) || table.entry_values(def) != entry) {
        reject(Error::Unsupported, "Host entry requires an ordinary closed user method");
    }
    return ManagedPlanner::plan(table, limits, known, receivers, entry, true, callback,
                                true, LifetimePlanOptions{false, false}, allow_tracing,
                                known_functions, allow_resources, allow_platform_sync);
}

bool valid_host_callback(const CallPlan& plan, const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    if (!plan.instances || !plan.host_entry || !plan.callback.token || !binding.host_callback ||
        site.op != ManagedOp::Call || !binding.symbol || site.count != 1) {
        return false;
    }
    const auto& method = plan.instances->method(binding.symbol);
    ir::ManagedBinding expected;
    expected.symbol = binding.symbol;
    expected.host_callback = true;
    expected.value = {ir::Kind::I32, method.result};
    expected.parameters.push_back(expected.value);
    return method.definition == plan.callback && binding == expected && site.result == expected.value &&
           callback_import(*plan.instances, binding.symbol);
}

}  // namespace novaclr::prepare
