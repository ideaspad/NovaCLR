#include "vm/typed/async_closed.h"
#include "vm/typed/generic_virtual.h"
#include "vm/typed/imported_static_value.h"
#include "vm/typed/static_class_graph.h"
#include "metadata/method_identity.h"
#include "vm/typed/initializer_handle.h"
#include "vm/typed/member_base.h"
#include "vm/typed/member_query.h"
#include "vm/typed/member_registry.h"
#include "vm/typed/plan.h"
#include "vm/typed/boxed_address.h"
#include "vm/typed/thread_static.h"
#include "vm/typed/local_int_cursor.h"
#include "vm/managed_calls.h"
#include "vm/typed/method_invoke.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/linked_value_awaiter.h"
#include "vm/typed/linked_nullable.h"
#include "vm/typed/linked_kvp.h"
#include "vm/typed/linked_array_segment.h"
#include "vm/typed/linked_lazy.h"
#include "vm/typed/linked_hash_code.h"
#include "vm/typed/linked_timespan_text.h"
#include "vm/typed/linked_encoding_utf32.h"
#include "vm/typed/linked_sorted_set.h"
#include "vm/typed/linked_time_comparer.h"
#include "vm/typed/linked_time_format.h"
#include "metadata/generic_constraints.h"
#include "metadata/linked_generic.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/instance_imports.h"
#include "vm/typed/imported_derived.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/linked_guid.h"
#include "vm/typed/linked_builder_append.h"
#include "vm/typed/linked_string_writer.h"
#include "vm/typed/linked_span.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/linked_stack.h"
#include "vm/typed/linked_queue.h"
#include "vm/typed/linked_list_span.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_sorted_list.h"
#include "vm/typed/linked_array_fill.h"
#include "vm/typed/linked_string_reader.h"
#include "vm/typed/linked_priority_queue.h"
#include "vm/typed/linked_buffered_stream.h"
#include "vm/typed/linked_type_test.h"
#include "vm/typed/linked_decimal_calc.h"
#include "vm/typed/property_invoke.h"
#include "vm/typed/parameter_invoke.h"
#include "vm/typed/field_invoke.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/linked_ctor_invoke.h"
#include "vm/typed/linked_manifest.h"
#include "vm/typed/linked_thread_pool.h"
#include "vm/typed/linked_json_writer.h"
#include "vm/typed/linked_lock.h"
#include "vm/typed/linked_string_slice.h"
#include "vm/typed/linked_string_casing.h"
#include "vm/typed/linked_bit_array.h"
#include "vm/typed/linked_convert_base64.h"
#include "vm/typed/linked_math_helpers.h"
#include "vm/typed/linked_path.h"
#include "vm/typed/linked_encoding.h"
#include "vm/typed/linked_cancellation.h"
#include "vm/typed/linked_convert_hex.h"
#include "vm/typed/linked_crypto.h"
#include "vm/typed/linked_string_edit.h"
#include "vm/typed/linked_uri.h"
#include "vm/typed/linked_string_ops.h"
#include "vm/typed/linked_sha_hash.h"
#include "vm/typed/linked_hmac_hash.h"
#include "vm/typed/linked_big_integer.h"
#include "vm/typed/linked_enum_parse.h"
#include "vm/typed/linked_string_format.h"
#include "vm/typed/linked_vector_io.h"
#include "vm/typed/linked_binary.h"
#include "vm/typed/linked_record.h"
#include "vm/typed/linked_runtime_info.h"
#include "vm/typed/linked_stopwatch.h"
#include "vm/typed/linked_random.h"
#include "vm/typed/linked_environment.h"
#include "vm/typed/linked_version.h"
#include "vm/typed/linked_binary_io.h"
#include "vm/typed/linked_os.h"
#include "vm/typed/linked_encoding_wide.h"
#include "vm/typed/linked_stream_text.h"
#include "vm/typed/linked_span_transfer.h"
#include "vm/typed/linked_memory_ops.h"
#include "vm/typed/numeric_query.h"
#include "vm/typed/linked_sequence.h"
#include "vm/typed/linked_linq_extra.h"
#include "vm/typed/linq.h"
#include "vm/typed/ambient.h"
#include "vm/typed/array_handle.h"
#include "vm/typed/module_index.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/dynamic_variance.h"
#include "vm/typed/generic_matrix.h"
#include "vm/typed/registered_matrix.h"
#include "vm/typed/queryable.h"
#include "vm/typed/sync_primitive.h"
#include "vm/typed/atomic_access.h"
#include "vm/typed/linked_interlocked.h"
#include "vm/typed/task_value.h"
#include "vm/typed/strong_box.h"
#include "vm/typed/root_bind.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/nfloat.h"
#include "vm/typed/vector_bind.h"
#include "vm/typed/uri_value.h"
#include "vm/typed/list_value.h"
#include "vm/typed/set_interface.h"
#include "vm/typed/linked_hash_set.h"
#include "vm/typed/pair_collection.h"
#include "vm/typed/dictionary_cursor.h"
#include "vm/typed/linked_semaphore_slim.h"
#include "vm/typed/dictionary_lookup.h"
#include "vm/typed/dictionary_mutation.h"
#include "vm/typed/linked_linked_list.h"
#include "vm/typed/int_map.h"
#include "vm/typed/time_value.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/bit_collections.h"
#include "vm/typed/sql_instance.h"
#include "vm/typed/data_strings.h"
#include "vm/typed/data_container.h"
#include "vm/typed/design_command.h"
#include "vm/typed/interop_wrapper.h"
#include "vm/typed/annotation_bind.h"
#include "vm/typed/access_bind.h"
#include "vm/typed/db_null.h"
#include "vm/typed/emit_opcode.h"
#include "vm/typed/symbol_bind.h"
#include "vm/typed/table_bind.h"
#include "vm/typed/metadata_handle.h"
#include "vm/typed/color_value.h"
#include "vm/typed/complex_bind.h"
#include "vm/typed/trace_value.h"
#include "vm/typed/generic_number.h"
#include "vm/typed/total_order.h"
#include "vm/typed/wide_members.h"
#include "vm/typed/big_integer_bind.h"
#include "vm/typed/json_document_bind.h"
#include "vm/typed/json_node_bind.h"
#include "vm/typed/json_stream_bind.h"
#include "vm/typed/json_constraint.h"
#include "vm/typed/geometry.h"
#include "vm/typed/interop_methods.h"
#include "vm/typed/utf8_text.h"
#include "vm/typed/date_value.h"
#include "vm/typed/task_span.h"
#include "vm/typed/appdomain.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/async_bind.h"
#include "vm/typed/async_machine.h"
#include "vm/typed/aggregate_exception.h"
#include "vm/typed/runtime_helper.h"
#include "vm/typed/literal_catalog.h"
#include "vm/typed/type_identity.h"
#include "vm/typed/observer.h"
#include "vm/typed/composite.h"
#include "vm/typed/memory_manager.h"
#include "vm/typed/handle_lifetime.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/throw_bind.h"

#include "bcl/net10/corelib.h"
#include "metadata/assembly_refs.h"
#include "metadata/field_data.h"
#include "metadata/user_string.h"
#include "metadata/type_spec.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/remote_static.h"
#include "vm/typed/dispatch_arguments.h"
#include "vm/typed/dispatch_debug.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/linked_delegate_iteration.h"
#include "vm/typed/generic.h"
#include "vm/typed/constrained_values.h"
#include "vm/typed/generic_field.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/field_ref.h"
#include "vm/typed/value_tuple.h"
#include "vm/typed/rune.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/bit_converter.h"
#include "vm/typed/char_span.h"
#include "vm/typed/tuple_bind.h"
#include "vm/typed/linked_tuple_read.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/attribute_bind.h"
#include "vm/typed/split_span.h"
#include "vm/typed/reference_span.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/memory_view.h"
#include "vm/typed/interpolated.h"
#include "vm/typed/integer_try_format.h"
#include "vm/typed/native_integer.h"
#include "vm/typed/nullable.h"
#include "vm/typed/string_bind.h"
#include "vm/typed/path_value.h"
#include "vm/typed/resource_manifest.h"
#include "vm/typed/io_reader.h"
#include "vm/typed/io_record.h"
#include "vm/typed/enum_array.h"
#include "vm/typed/nullable_enum.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/linked_linq_setops.h"

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>

namespace novaclr::vm::typed {

void prepare_enum(const Module& module, Plan& plan, uint32_t token) {
    if (!plan.enums.count(token)) {
        plan.enums.emplace(token, read_enum(module, token));
    }
}

namespace {

// A substituted scalar carries the CLI element in Type.token, while a
// concrete operand names a runtime TypeRef. Both must select the same box.
using OperandTag = metadata::ElementType;
constexpr struct {
    std::string_view name;
    OperandTag tag;
    Kind kind;
} primitive_operands[] = {
    {"Char", OperandTag::Char, Kind::Character}, {"Boolean", OperandTag::Boolean, Kind::Boolean},
    {"SByte", OperandTag::I1, Kind::I8}, {"Byte", OperandTag::U1, Kind::U8},
    {"Int16", OperandTag::I2, Kind::I16}, {"UInt16", OperandTag::U2, Kind::U16},
    {"UInt32", OperandTag::U4, Kind::U32}, {"Int64", OperandTag::I8, Kind::I64},
    {"UInt64", OperandTag::U8, Kind::U64}, {"IntPtr", OperandTag::NativeInt, Kind::BoxIntPtr},
    {"UIntPtr", OperandTag::NativeUInt, Kind::BoxUIntPtr}
};

} // namespace

Type closed_box_operand(Type type) {
    if (type.token && (type.kind == Kind::I32 || type.kind == Kind::I64)) {
        for (const auto& primitive : primitive_operands) {
            const auto stack = boxable(primitive.kind) ? Kind::I32 : wide_box_stack(primitive.kind);
            if (type.kind == stack && type.token == static_cast<uint32_t>(primitive.tag))
                return {primitive.kind};
        }
    }
    return type;
}

namespace {

Type operand_type(const Module& module, uint32_t token, bool box = false) {
    if (token >> 24 == 1) {
        const auto row = token & 0xffffffu;
        const auto name = module.tables.string(module.tables.get(1, row, 1));
        for (const auto& primitive : primitive_operands) {
            if (name == primitive.name && (box || !native_box(primitive.kind)) &&
                bcl::net10::is_runtime_ref(module.tables, row, module.image.bytes, "System", name)) {
                return {primitive.kind};
            }
        }
    }
    return module.type(token);
}

// A valid PropertyInfo site can need a dispatch table even in a single
// application PE. Unwind the speculative builder before projecting classes.
struct ProjectAccessors {};

struct ModuleTarget {
    const Module* source = nullptr;
    uint32_t reference = 0;
    uint32_t owner = 0;
    uint32_t method = 0;
    Signature signature;
};

// Resolve the actual MemberRef in its registered application assembly. A
// module guard is not permission to run arbitrary instance or linked code.
ModuleTarget module_target(const Module& caller, ManagedCalls& images, uint32_t member) {
    if (member >> 24 != 10 || !caller.classes.at(0x02000001u).initializer) return {};
    const auto parent = caller.tables.get(10, member & 0xffffffu, 0);
    if ((parent & 7u) != 1) return {};
    const auto reference = 0x01000000u | (parent >> 3);
    uint32_t owner = 0;
    const auto* source = images.static_field_class(caller, reference, owner);
    if (!source || !source->classes.at(0x02000001u).initializer) return {};
    const auto& type = source->classes.at(owner);
    if (type.generic || type.initializer || !type.extends_object || type.enclosing) return {};
    const auto binding = metadata::resolve_method_identity(caller.pe, caller.tables, member,
                                                           source->pe, source->tables);
    if (binding.declaring_type != owner || binding.referenced_type != owner ||
        binding.target_mvid != source->image.mvid || source->owners.at(binding.method_token) != owner) return {};
    const auto& method = source->image.methods.at((binding.method_token & 0xffffffu) - 1);
    if (!method.supported || !method.rva || (method.flags & 0x17u) != 0x16u ||
        (method.impl_flags & 0x20u) || // Synchronized requires a class monitor.
        method.calling_convention || method.has_sections || !method.locals_i32 ||
        method.name == ".ctor" || method.name == ".cctor") return {};
    const auto sig = source->signature(method.token);
    if (sig.instance || sig.result != Type{Kind::I32}) return {};
    for (const auto parameter : sig.parameters) if (parameter != Type{Kind::I32}) return {};
    return {source, reference, owner, method.token, sig};
}

class Builder {
public:
    explicit Builder(const Module& module, const std::shared_ptr<ManagedCalls>& images,
                     InstanceImports* imports = nullptr, bool async_disposals = true)
        : module_(module), imports_(imports), async_disposals_(async_disposals) {
        plan_.image = &module.image;
        plan_.dependencies = images;
        plan_.classes = module_.classes;
    }

    enum class Entry { Method, ModuleHelper, PrivateModule };
    Plan build(const Method& entry, const std::vector<uint32_t>& targets = {},
               const std::vector<Type>* initializer_arguments = nullptr, Entry mode = Entry::Method) {
        if (initializer_arguments) {
            const auto type = module_.owners.at(entry.token);
            const auto& cls = module_.classes.at(type);
            if (entry.name != ".cctor" || entry.token != cls.initializer ||
                cls.generic == initializer_arguments->empty() || !targets.empty())
                fail(entry.token, 0, 3, "invalid imported initializer entry");
        }
        if (initializer_arguments && !initializer_arguments->empty()) {
            const auto instance = owner_instance(module_.owners.at(entry.token), *initializer_arguments);
            plan_.entry = plan_.closed_owners.at(instance).initializer;
        } else {
            plan_.entry = entry.token;
            enqueue(entry.token);
        }
        current_ = entry.token;
        for (const auto method : targets) {
            if (closed_async::retained(method)) {
                const auto move = 0x06000000u | (method & closed_async::row_mask);
                const auto found = module_.owners.find(move);
                const Type type{(method & 0x01000000u) ? Kind::I64 : Kind::I32};
                if (found == module_.owners.end() ||
                    prepare_async_body(closed_async::machine(found->second, type)) != method)
                    fail(entry.token, 0, 3, "invalid retained async body");
                continue;
            }
            if (method >> 24 == 10) {
                // An image can retain a closed boxed listener across entry
                // plans. Rebind its metadata slot, never a previous graph.
                Instruction slot{};
                slot.operand = method;
                if (!boxed_listener(slot, plan_.methods.at(plan_.entry)))
                    fail(entry.token, 0, 5, "unsupported retained boxed delegate");
                continue;
            }
            if (closed_identity(method) && !closed_rank(method)) {
                close_finalizer(method, true);
                continue;
            }
            if (method >> 24 == 0xe2 || imported_listener(method)) {
                if (!imports_) fail(entry.token, 0, 5, "retained delegate needs imported methods");
                imports_->retain(plan_, method);
                continue;
            }
            enqueue(method);
            const auto& target = module_.image.methods.at((method & 0xffffffu) - 1);
            if (target.name == "Finalize") finalizer(module_.owners.at(method));
            else if (delegate_needs_dispatch(target.flags)) deferred_virtuals_.push_back(method);
        }
        // Imported field plans prepare <Module> once per defining image,
        // independently of their potentially many closed type owners.
        if (mode != Entry::ModuleHelper) {
            if (!initializer_arguments) initialize(0x02000001u);
            const auto init = module_.classes.at(0x02000001u).initializer;
            if (init) module_methods_.insert(init);
        } else {
            // The defining module was scheduled by the importing plan.
            // Its helper and local callees can reach another guarded peer.
            module_methods_.insert(entry.token);
        }
        for (size_t index = 0;; ++index) {
            // A nested callvirt in a dependency may discover a caller-side
            // override, whose body in turn reaches another imported method.
            if (index == queue_.size()) {
                if (hash_code_dynamic_overrides_) {
                    auto enqueue_hash_override = [&](uint32_t cls_tok) {
                        if ((cls_tok >> 24) != 2) return;
                        const auto cit = module_.classes.find(cls_tok);
                        if (cit == module_.classes.end() || cit->second.generic ||
                            cit->second.is_interface || cit->second.delegate) return;
                        for (uint32_t cur = cls_tok, d = 0; d < 32 && (cur >> 24) == 2; ++d) {
                            const uint32_t rid = cur & 0xffffffu;
                            const uint32_t begin = module_.tables.get(2, rid, 5);
                            const uint32_t end = rid == module_.tables.count(2)
                                ? module_.tables.count(6) + 1 : module_.tables.get(2, rid + 1, 5);
                            for (uint32_t m = begin; m < end; ++m) {
                                if (module_.tables.string(module_.tables.get(6, m, 3)) != "GetHashCode") continue;
                                const uint16_t flags = static_cast<uint16_t>(module_.tables.get(6, m, 2));
                                const uint16_t impl = static_cast<uint16_t>(module_.tables.get(6, m, 1));
                                if ((flags & 0x0550u) != 0x0040u || (impl & 3u) != 0u) continue;
                                const auto sig = module_.tables.blob(module_.tables.get(6, m, 4));
                                if (sig.size == 3 && module_.image.bytes[sig.offset] == 0x20u &&
                                    module_.image.bytes[sig.offset + 1] == 0u &&
                                    module_.image.bytes[sig.offset + 2] == 8u &&
                                    m <= module_.image.methods.size() && module_.image.methods[m - 1].il_size > 0) {
                                    enqueue(0x06000000u | m);
                                    return;
                                }
                            }
                            const auto bc = module_.classes.find(cur);
                            if (bc == module_.classes.end() || !bc->second.base) break;
                            cur = bc->second.base;
                        }
                    };
                    for (uint32_t cls_tok : constructed_) enqueue_hash_override(cls_tok);
                    for (uint32_t cls_tok : allocated_) enqueue_hash_override(cls_tok);
                    for (const auto& [tok, tp] : plan_.types) {
                        if ((tp.kind == Kind::Struct || tp.kind == Kind::Object) && (tp.token >> 24) == 2)
                            enqueue_hash_override(tp.token);
                    }
                }
                if (imports_) {
                    for (const auto token : imports_->expand(plan_, remaining_il_, data_remaining_,
                                                             rebind_delegates_, add_sites_)) enqueue(token);
                    // A retained listener may be the first use of this local
                    // implementation. Its full closure fixes a durable key.
                    for (const auto& item : imports_->take_generic_overrides()) {
                        const auto& method = module_.image.methods.at((item.token & 0xffffffu) - 1);
                        // A covariant body has its own result type. Its caller
                        // continues to use the signature of the original slot.
                        const auto& types = item.declaring;
                        uint32_t instance = 0;
                        uint32_t retained = 0;
                        if (!types.empty()) {
                            instance = owner_instance(module_.owners.at(item.token), types);
                            retained = derived_method_key(item.token, item.declaring, item.arguments);
                        } else {
                            retained = constructed_override_key(item.token, item.arguments);
                        }
                        if (!retained) fail(entry.token, 0, 7, "projected override RID limit");
                        ClosedMethod body{item.token, item.arguments, types, item.signature,
                                          closed_locals(module_, method, item.arguments, types)};
                        const auto key = specialize(std::move(body), instance, retained);
                        if (item.operand) plan_.overrides.at(item.operand).emplace(item.receiver, key);
                    }
                }
                if (index == queue_.size()) break;
            }
            key_ = queue_[index];
            auto& fn = plan_.methods.at(key_);
            current_ = fn.method->token;
            il_ = 0;
            if (module_.classes.at(fn.owner).handle_base != HandleBase::None) finalizer(fn.owner);
            try {
                prepare(fn);
            } catch (const metadata::ParseError& e) {
                fail(current_, il_, e.status, e.reason);
            }
        }
        // A cached exception can own mutable properties or a wrapped object
        // even when the initializer never writes a static reference field.
        if (!plan_.reference_statics &&
            std::any_of(plan_.methods.begin(), plan_.methods.end(), [](const auto& item) {
                return item.second.method->name == ".cctor";
            }) &&
            std::any_of(plan_.calls.begin(), plan_.calls.end(), [](const auto& item) {
                const auto& call = item.second;
                if (call.builtin == Builtin::ExceptionCtor)
                    return call.id == static_cast<uint32_t>(ExceptionOp::Wrapped);
                if (call.builtin != Builtin::ExceptionExtra) return false;
                const auto op = static_cast<ExceptionOp>(call.id);
                return op == ExceptionOp::Data || op == ExceptionOp::GetHelp ||
                       op == ExceptionOp::SetHelp || op == ExceptionOp::GetSource ||
                       op == ExceptionOp::SetSource || op == ExceptionOp::WrappedObject;
            })) plan_.reference_statics = true;
        // String and thread-only slots have their own publication paths.
        const bool requires_object_heap = initializer_arguments &&
            (plan_.reference_statics || module_.owners.at(entry.token) == 0x02000001u);
        if (string_statics_) plan_.reference_statics = true;
        // Thread-local scalars use the image's immutable FieldDef index. The
        // actual numeric slots still belong to this image's StaticState.
        if (!plan_.reference_statics && std::any_of(plan_.fields.begin(), plan_.fields.end(),
            [](const auto& item) { return item.second.is_static; })) {
            const auto locals = thread_static_fields(module_.tables, module_.image.bytes);
            for (const auto& item : plan_.fields) {
                const auto& field = item.second;
                if (!field.is_static) continue;
                if (field.owner_instance && plan_.closed_owners.at(field.owner_instance).defining_image) continue;
                if (locals.count(field.owner_instance ? field.definition : item.first)) {
                    if (initializer_arguments && field.type.kind != Kind::I32 && field.type.kind != Kind::I64 &&
                        field.type.kind != Kind::F32 && field.type.kind != Kind::F64)
                        fail(entry.token, 0, 5, "unsupported imported thread static initializer field");
                    plan_.reference_statics = true;
                    if (!initializer_arguments) break;
                }
            }
        }
        // A reference kept by a static can be observed through a different
        // entry point. Materialize complete layouts before allocating it.
        if (plan_.reference_statics) {
            for (const auto& member : module_.owners) {
                if (member.first >> 24 == 4 && allocated_.count(member.second) &&
                    !(module_.tables.get(4, member.first & 0xffffffu, 0) & 0x10u)) {
                    plan_.fields.emplace(member.first, module_.field(member.first));
                }
            }
        }
        if (needs_fields_) prepare_field_refs(module_, plan_);
        const auto& sig = plan_.methods.at(plan_.entry).signature;
        // Only the privately selected MethodDef can return a vector to
        // MethodBase.Invoke. Ordinary host entries remain scalar-only.
        const bool private_array = !initializer_arguments && sig.parameters.empty() && LinkedArrayEmpty::supported(sig.result) &&
            plan_.dependencies && plan_.dependencies->private_array_entry(entry);
        if (initializer_arguments || mode == Entry::PrivateModule) {
            if (sig.instance || sig.result != Type{} || !sig.parameters.empty())
                fail(entry.token, 0, 3, "invalid imported initializer signature");
        } else if (sig.instance || (sig.result.kind != Kind::I32 && !private_array) ||
            std::any_of(sig.parameters.begin(), sig.parameters.end(),
                        [](Type value) { return value.kind != Kind::I32; })) {
            fail(entry.token, 0, 5, "unsupported typed entry");
        }
        if (imports_) imports_->finish(plan_, remaining_maps_, imported_values_);
        const bool debug_calls = !static_faults_.empty() && materialize_debug_calls(module_);
        for (auto& item : plan_.methods) {
            auto& fn = item.second;
            if (imports_ && imports_->bindings().method(item.first)) continue;
            try {
                fn.frame_map = imports_ ? verify_instance_frame(module_, plan_, fn, imports_->bindings(), 0)
                                        : verify_frame(module_, plan_, fn);
                bind_builder_overrides(fn);
                bind_version_overrides(fn);
                if (static_faults_.count(item.first)) mark_dispatch_arguments(fn, plan_, debug_calls);
                const auto bytes = fn.frame_map->storage_bytes();
                if (bytes > remaining_maps_) fail(fn.method->token, 0, 7, "typed frame map limit");
                remaining_maps_ -= bytes;
            } catch (const metadata::ParseError& e) {
                fail(fn.method->token, 0, e.status, e.reason);
            }
        }
        // Decide on the complete graph used by execution, including the
        // remaining fields materialized for objects that survive this call.
        if (requires_object_heap && !static_class_graph::local_initializer(plan_))
            fail(entry.token, 0, 5, "imported initializer needs persistent reference storage");
        if (resources_) io_record::resources::manifest(module_, plan_, data_remaining_, entry.token);
        bind_boxed_time_formats();
        bind_boxed_timespan_texts();
        return std::move(plan_);
    }

private:
    void bind_boxed_time_formats() {
        if (!plan_.dependencies) return;
        bool boxes_time_only = false;
        for (const auto& item : plan_.methods) {
            if (imports_ && imports_->bindings().method(item.first)) continue;
            for (const auto& ins : item.second.code) {
                if (ins.op == 0x8c) {
                    const auto t = plan_.types.find(ins.operand);
                    if (t != plan_.types.end() && t->second == Type{Kind::TimeOnly}) {
                        boxes_time_only = true;
                        break;
                    }
                }
            }
            if (boxes_time_only) break;
        }
        if (!boxes_time_only) return;
        for (const auto& item : plan_.methods) {
            if (imports_ && imports_->bindings().method(item.first)) continue;
            for (const auto& ins : item.second.code) {
                if (ins.op != 0x6f || ins.constraint || ins.tail) continue;
                const auto found = plan_.calls.find(ins.operand);
                if (found == plan_.calls.end()) continue;
                const auto& bound = found->second;
                uint8_t slot = 255;
                if (bound.builtin == Builtin::StringToString && bound.signature.parameters.empty()) {
                    slot = 0;
                } else if (bound.builtin == Builtin::Composite) {
                    const auto op = static_cast<CompositeOp>(bound.id);
                    if (op == CompositeOp::FormatScalar) slot = 1;
                    else if (op == CompositeOp::TryFormatChars) slot = 2;
                    else if (op == CompositeOp::TryFormatBytes) slot = 3;
                }
                if (slot == 255) continue;
                if (plan_.dependencies->boxed_time_format(module_.image, ins.operand)) continue;
                try {
                    const auto* graph = plan_.dependencies->bind_boxed_time_format(module_, ins.operand, slot);
                    if (!graph) continue;
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(item.first, ins.il, 7, "external call limit");
                    if (graph->bytes() > remaining_il_) fail(item.first, ins.il, 7, "external IL limit");
                    remaining_il_ -= graph->bytes();
                    ++add_sites_;
                } catch (const metadata::ParseError& e) {
                    fail(item.first, ins.il, e.status == 4 ? 5 : e.status, e.reason);
                }
            }
        }
    }
    void bind_boxed_timespan_texts() {
        if (!plan_.dependencies) return;
        bool boxes_timespan = false;
        for (const auto& item : plan_.methods) {
            for (const auto& ins : item.second.code) {
                if (ins.op != 0x8c) continue;
                const auto found = plan_.types.find(ins.operand);
                if (found != plan_.types.end() && found->second == Type{Kind::TimeSpan}) {
                    boxes_timespan = true;
                    break;
                }
            }
            if (boxes_timespan) break;
        }
        if (!boxes_timespan) return;
        for (const auto& item : plan_.methods) {
            const auto& fn = item.second;
            for (const auto& ins : fn.code) {
                if (ins.op != 0x6f || ins.constraint || ins.tail) continue;
                const auto found = plan_.calls.find(ins.operand);
                if (found == plan_.calls.end()) continue;
                const auto& call = found->second;
                uint8_t slot = 255;
                if (call.builtin == Builtin::StringToString && call.signature.parameters.empty()) {
                    slot = 0;
                } else if (call.builtin == Builtin::Composite) {
                    if (call.id == static_cast<uint32_t>(CompositeOp::FormatScalar)) slot = 1;
                    else if (call.id == static_cast<uint32_t>(CompositeOp::TryFormatChars)) slot = 2;
                    else if (call.id == static_cast<uint32_t>(CompositeOp::TryFormatBytes)) slot = 3;
                }
                if (slot == 255 || plan_.dependencies->boxed_timespan_text(module_.image, ins.operand)) continue;
                try {
                    const auto* graph = plan_.dependencies->bind_boxed_timespan_text(module_, ins.operand, slot);
                    if (!graph) continue;
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(fn.method->token, ins.il, 7, "external call limit");
                    if (graph->bytes() > remaining_il_) fail(fn.method->token, ins.il, 7, "external IL limit");
                    remaining_il_ -= graph->bytes();
                    ++add_sites_;
                } catch (const metadata::ParseError& e) {
                    fail(fn.method->token, ins.il, e.status == 4 ? 5 : e.status, e.reason);
                }
            }
        }
    }
    // Roslyn shares Object.ToString between many receiver types. Only
    // reachable calls whose verified receiver is a builder need this graph.
    // Preserve the original MemberRef for the other virtual dispatches.
    void bind_builder_overrides(const Function& fn) {
        if (object_text_slots_.empty()) return;
        for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            if (ins.op != 0x6f || ins.constraint || ins.tail || !object_text_slots_.count(ins.operand)) continue;
            const auto* point = fn.frame_map->point(pc);
            if (!point || point->slots.empty()) continue;
            if (point->slots.back().type == Type{Kind::Object}) {
                // Boxed enums may dispatch virtually through Object.ToString.
                // Link Enum.ToString() only when the plan actually touches an enum.
                const bool has_enum = !plan_.enums.empty() || std::any_of(
                    plan_.types.begin(), plan_.types.end(),
                    [](const auto& entry) { return enum_box_storage(entry.second) != 0; });
                if (!has_enum) continue;
                try {
                    if (!plan_.dependencies->interpolation(module_.image, ins.operand, 0, enum_object_tostring_spec)) {
                        Call target = plan_.calls.at(ins.operand);
                        if (const auto bytes = plan_.dependencies->bind_interpolation(
                                module_, ins.operand, target, enum_object_tostring_spec)) {
                            if (plan_.external.size() + plan_.linked_calls.size() +
                                plan_.sequences.size() + add_sites_ >= 128)
                                fail(fn.method->token, ins.il, 7, "external call limit");
                            if (bytes > remaining_il_) fail(fn.method->token, ins.il, 7, "external IL limit");
                            remaining_il_ -= bytes;
                            ++add_sites_;
                        }
                    }
                } catch (const metadata::ParseError& e) {
                    fail(fn.method->token, ins.il, e.status == 4 ? 5 : e.status, e.reason);
                }
                continue;
            }
            if (point->slots.back().type != Type{Kind::Builder}) continue;
            object_text_slots_.erase(ins.operand);
            try {
                const auto* graph = plan_.dependencies->bind_builder_override(module_, ins.operand);
                if (!graph) continue;
                if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                    fail(fn.method->token, ins.il, 7, "external call limit");
                if (graph->bytes() > remaining_il_) fail(fn.method->token, ins.il, 7, "external IL limit");
                remaining_il_ -= graph->bytes();
                ++add_sites_;
            } catch (const metadata::ParseError& e) {
                fail(fn.method->token, ins.il, e.status == 4 ? 5 : e.status, e.reason);
            }
        }
    }

    void bind_version_overrides(const Function& fn) {
        if (object_version_slots_.empty()) return;
        for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            if (ins.op != 0x6f || ins.constraint || ins.tail || !object_version_slots_.count(ins.operand)) continue;
            const auto* point = fn.frame_map->point(pc);
            const auto& call = plan_.calls.at(ins.operand);
            if (!point || point->slots.size() <= call.signature.parameters.size()) continue;
            const auto recv = point->slots[point->slots.size() - 1 - call.signature.parameters.size()].type;
            bool is_ver = false;
            if (recv.kind == Kind::AppDomain && (recv.token >> 24) == 1u) {
                const uint32_t row = recv.token & 0xffffffu;
                is_ver = row && row <= module_.tables.count(1) &&
                         module_.tables.string(module_.tables.get(1, row, 1)) == "Version" &&
                         module_.tables.string(module_.tables.get(1, row, 2)) == "System";
            }
            if (!is_ver && !(version_charged_ && recv == Type{Kind::Object})) continue;
            object_version_slots_.erase(ins.operand);
            try {
                const auto* ver = plan_.dependencies->bind_version_override(module_, ins.operand);
                if (!ver) continue;
                if (!version_charged_) {
                    if (ver->program_bytes() > remaining_il_) fail(fn.method->token, ins.il, 7, "external IL limit");
                    remaining_il_ -= ver->program_bytes();
                    version_charged_ = true;
                }
                plan_.reference_statics = true;
            } catch (const metadata::ParseError& e) {
                fail(fn.method->token, ins.il, e.status == 4 ? 5 : e.status, e.reason);
            }
        }
    }

    void enqueue(uint32_t token, uint32_t specialization = 0) {
        const auto rid = token & 0xffffffu;
        if ((token >> 24) != 6 || !rid || rid > module_.image.methods.size()) {
            fail(current_, il_, 3, "invalid typed method reference");
        }
        const auto key = specialization ? specialization : token;
        if (plan_.methods.count(key)) {
            return;
        }
        const auto& method = module_.image.methods[rid - 1];
        if (queue_.size() == 4096 || method.il_size > remaining_il_) {
            fail(current_, il_, 7, "typed graph budget");
        }
        remaining_il_ -= method.il_size;
        auto& fn = plan_.methods[key];
        fn.method = &method;
        fn.owner = module_.owners.at(token);
        queue_.push_back(key);
    }

    uint32_t declared_finalizer(uint32_t owner) const {
        const auto& tables = module_.tables;
        const auto rid = owner & 0xffffffu;
        const auto end = rid == tables.count(2) ? tables.count(6) + 1 : tables.get(2, rid + 1, 5);
        uint32_t selected = 0;
        for (auto row = tables.get(2, rid, 5); row < end; ++row) {
            const auto& method = module_.image.methods.at(row - 1);
            if (method.name != "Finalize" || !(method.flags & 0x40) || method.parameter_count) continue;
            if (selected || (method.flags & 0x557u) != 0x44u || !method.rva ||
                method.impl_flags || method.calling_convention != 0x20) {
                fail(current_, il_, 5, "unsupported finalizer override");
            }
            const auto sig = module_.signature(method.token);
            if (!sig.instance || !sig.parameters.empty() || sig.result.kind != Kind::Void) {
                fail(current_, il_, 3, "invalid finalizer signature");
            }
            selected = method.token;
        }
        return selected;
    }

    // Build finalization edges only for reachable classes. A derived class
    // without its own override inherits the nearest valid finalizer.
    uint32_t finalizer(uint32_t type) {
        if ((type >> 24) != 2) return 0;
        if (auto cached = finalizer_cache_.find(type); cached != finalizer_cache_.end()) {
            return cached->second;
        }
        if (module_.classes.at(type).handle_base != HandleBase::None) {
            const auto callbacks = handle_callbacks(module_, type);
            plan_.handles.emplace(type, callbacks);
            if (callbacks.invalid) enqueue(callbacks.invalid);
            enqueue(callbacks.release);
            plan_.reference_statics = true;
            plan_.finalizers[type] = callbacks.release;
            finalizer_cache_[type] = callbacks.release;
            return callbacks.release;
        }
        std::vector<uint32_t> chain;
        for (auto current = type; current >> 24 == 2; current = module_.classes.at(current).base) {
            if (finalizer_cache_.count(current)) break;
            chain.push_back(current);
            if (chain.size() > 256) fail(current_, il_, 7, "finalizer hierarchy depth");
        }
        uint32_t selected = finalizer_cache_[module_.classes.at(chain.back()).base];
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            if (const auto method = declared_finalizer(*it)) {
                selected = method;
                enqueue(method);
            }
            finalizer_cache_[*it] = selected;
            if (selected) {
                plan_.finalizers[*it] = selected;
                plan_.reference_statics = true;
            }
        }
        return selected;
    }

    void initialize(uint32_t owner) {
        if ((owner >> 24) != 2) {
            return;
        }
        const auto init = module_.classes.at(owner).initializer;
        if (init) {
            enqueue(init);
        }
    }

    const std::vector<Type>& arguments() const {
        static const std::vector<Type> empty;
        const auto it = arguments_.find(key_);
        return it == arguments_.end() ? empty : it->second;
    }

    const std::vector<Type>& declaring_arguments() const {
        static const std::vector<Type> empty;
        const auto it = declaring_arguments_.find(key_);
        return it == declaring_arguments_.end() ? empty : it->second;
    }

    bool local_instantiation(uint32_t token) const {
        if ((token >> 24) == 0x2b) {
            const auto target = module_.tables.get(43, token & 0xffffffu, 0);
            if (!(target & 1u)) return true;
            token = 0x0a000000u | (target >> 1);
        }
        if ((token >> 24) != 10) return false;
        const auto parent = module_.tables.get(10, token & 0xffffffu, 0);
        if ((parent & 7u) != 4) return false;
        const auto spec = metadata::read_type_spec(module_.pe, module_.tables, 0x1b000000u | (parent >> 3),
            {static_cast<uint32_t>(declaring_arguments().size()), static_cast<uint32_t>(arguments().size())});
        return spec.type.kind == metadata::ElementType::GenericInst && !spec.type.children.empty() &&
               (spec.type.children[0].type_token >> 24) == 2;
    }

    void add_exception(uint32_t type) {
        const auto base = exception_base(module_, type);
        if (!base) fail(current_, il_, 5, "unsupported exception hierarchy");
        const auto name = framework_exception_name(module_, base);
        if (!name) fail(current_, il_, 5, "unsupported exception scope");
        plan_.exceptions.emplace(base, name);
        if (base != type) {
            plan_.exception_bases[type] = base;
            if ((type >> 24) == 2 && !plan_.overrides[exception_message_slot].count(type)) {
                uint32_t cur = type;
                for (uint32_t depth = 0; depth < 64 && (cur >> 24) == 2; ++depth) {
                    const auto rid = cur & 0xffffffu;
                    const auto start = module_.tables.get(2, rid, 5);
                    const auto end = rid == module_.tables.count(2)
                        ? module_.tables.count(6) + 1 : module_.tables.get(2, rid + 1, 5);
                    uint32_t found = 0;
                    for (uint32_t row = start; row < end; ++row) {
                        const auto& m = module_.image.methods.at(row - 1);
                        if (m.name != "get_Message" || (m.flags & 0x2557u) != 0x0046u ||
                            !m.il_size || (m.impl_flags & 0x20u)) continue;
                        if (Shape(module_, {m.signature_offset, m.signature_size}).end({0x20, 0, 0x0e})) {
                            found = m.token;
                            break;
                        }
                    }
                    if (found) {
                        plan_.overrides[exception_message_slot][type] = found;
                        enqueue(found);
                        break;
                    }
                    const auto cls = module_.classes.find(cur);
                    if (cls == module_.classes.end()) break;
                    cur = cls->second.base;
                }
            }
        }
    }

    bool aggregate_verified_ = false;
    void verify_aggregate_core() {
        if (aggregate_verified_ || !plan_.dependencies) return;
        try {
            const Image* facade = nullptr;
            bool framework = false;
            const Image* core = resolve_aggregate_core(plan_.dependencies.get(), module_.image, facade, framework);
            if (core) (void)bind_aggregate_program(*core, facade);
        } catch (const metadata::ParseError& e) {
            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
        } catch (const StorageError& e) {
            fail(current_, il_, e.status, e.reason);
        }
        aggregate_verified_ = true;
    }

    uint32_t specialize(ClosedMethod closed, uint32_t instance_id, uint32_t retained = 0,
                        bool nullable_payload = false, uint32_t boxed_receiver = 0) {
        // Ordinary MethodSpecs continue to use transient plan keys. Give a
        // retained implementation its own namespace regardless of visit order.
        // A closed finalizer still uses its MethodDef and declaring arguments.
        const auto definition = constructed_instance_override(retained) || derived_override(retained)
            ? retained : closed.method;
        // The same MethodDef may also serve a readonly constrained interface
        // slot. Never share its frame contract with a writable payload borrow.
        // Closed box tokens also distinguish defaults shared by several
        // structs and separate their writable callbacks from direct borrows.
        const uint64_t receiver = boxed_receiver ? boxed_receiver : static_cast<uint32_t>(nullable_payload);
        std::vector<uint64_t> identity{definition, closed.declaring_arguments.size(), receiver};
        for (const auto type : closed.declaring_arguments) {
            identity.push_back((static_cast<uint64_t>(type.kind) << 32) | type.token);
        }
        for (const auto type : closed.arguments) {
            identity.push_back((static_cast<uint64_t>(type.kind) << 32) | type.token);
        }
        const auto id = retained ? retained : 0xff000000u + static_cast<uint32_t>(instantiations_.size());
        const auto instance = instantiations_.emplace(std::move(identity), id);
        const auto body = instance.first->second;
        if (instance.second) {
            enqueue(closed.method, body);
            auto& fn = plan_.methods.at(body);
            fn.owner_instance = instance_id;
            fn.locals = std::move(closed.locals);
            fn.signature = std::move(closed.signature);
            fn.method_arguments = closed.arguments;
            fn.declaring_arguments = closed.declaring_arguments;
            fn.storage = std::move(closed.storage);
            arguments_.emplace(body, std::move(closed.arguments));
            declaring_arguments_.emplace(body, std::move(closed.declaring_arguments));
        }
        return body;
    }

    void prepare_initializer(uint32_t instance, const std::vector<Type>& types) {
        auto& info = plan_.closed_owners.at(instance);
        const auto owner = static_cast<uint32_t>(info.identity.front());
        const auto init = module_.classes.at(owner).initializer;
        if (init && !info.initializer) {
            info.initializer = specialize(close_initializer(module_, init, types), instance);
        }
    }

    // Binding an inherited member may expose a constructed declaring type
    // even when the user's IL never loads its token directly. Intern those
    // identities without allocating an object or requesting a .cctor.
    void member_bases(uint32_t owner, std::vector<Type> arguments) {
        std::set<uint32_t> seen;
        for (;;) {
            const auto parent = module_.classes.at(owner).base;
            if ((parent >> 24) != 0x1b && !member_query::inherited_spec(module_.classes, parent)) return;
            if (!seen.insert(owner).second) fail(current_, il_, 3, "cyclic generic base");
            if (seen.size() > 512 || data_remaining_ < 64) fail(current_, il_, 7, "member base budget");
            data_remaining_ -= 64;
            if ((parent >> 24) == 2) {
                owner = parent;
                arguments.clear();
                continue;
            }
            const auto base = initializer_handle(module_, parent, current_, {}, arguments, plan_.dependencies.get());
            if (!base.owner) return;
            const auto& cls = module_.classes.at(base.owner);
            if (base.array_rank || cls.is_interface || cls.sealed)
                fail(current_, il_, 3, "invalid constructed base type");
            const auto instance = owner_instance(base.owner, base.arguments, false);
            if (!instance || instance > 0xffffffu) fail(current_, il_, 7, "closed base handle limit");
            const Type binding{Kind::TypeHandle, instance};
            const auto entry = plan_.types.emplace(base.runtime_id(instance), binding);
            if (entry.first->second != binding) fail(current_, il_, 3, "ambiguous closed base handle");
            owner = base.owner;
            arguments = base.arguments;
        }
    }

    uint32_t owner_instance(uint32_t owner, const std::vector<Type>& types, bool prepare = true,
                            const ClosedField* imported = nullptr) {
        // An ordinary imported owner still needs a plan-local binding to
        // its defining image. Its persistent identity is just the TypeDef.
        if (types.empty() && !imported) return 0;
        // Distinguish caller TypeRefs while interning, but persist the real
        // TypeDef and closed arguments in the defining image's key space.
        std::vector<uint64_t> identity{imported ? imported->reference : owner};
        for (const auto type : types) {
            identity.push_back((static_cast<uint64_t>(type.kind) << 32) | type.token);
        }
        const auto id = static_cast<uint32_t>(owners_.size()) + 1;
        const auto entry = owners_.emplace(identity, id);
        if (entry.second) {
            auto& info = plan_.closed_owners[id];
            info.identity = std::move(identity);
            if (imported) {
                info.identity.front() = owner;
                info.defining_image = &imported->source->image;
                info.generation = plan_.dependencies.get();
                const auto& definition = imported->source->classes.at(owner);
                info.initializer = definition.initializer;
                info.before_field_init = (definition.attributes & 0x100000u) != 0;
                return id;
            }
            info.before_field_init = (module_.tables.get(2, owner & 0xffffffu, 0) & 0x100000u) != 0;
            if (!prepare && module_.classes.at(owner).initializer) pending_handles_.emplace(id, types);
        }
        const auto instance = entry.first->second;
        if (!imported && prepare && (entry.second || pending_handles_.erase(instance)))
            prepare_initializer(instance, types);
        return instance;
    }

    // A job can outlive this entry plan. A closed receiver has exactly one
    // Finalize override here (sealed class, direct System.Object base), so
    // its stable image identity also names the body in every expanded plan.
    void close_finalizer(uint32_t receiver, bool retained) {
        if (plan_.finalizers.count(receiver)) return;
        const auto owner = closed_definition(receiver);
        const auto& type = module_.classes.at(owner);
        if (!type.generic || !type.extends_object || !type.sealed || type.abstract || type.is_interface ||
            (type.attributes & 0x1038u)) fail(current_, il_, 3, "invalid closed finalizer owner");
        auto cached = finalizer_cache_.try_emplace(owner);
        if (cached.second) cached.first->second = declared_finalizer(owner);
        const auto method = cached.first->second;
        if (!method) {
            if (retained) fail(current_, il_, 3, "missing closed finalizer");
            return;
        }

        // Reverse the existing projection and validate its arguments and
        // constraints again when a later entry retains only the job key.
        const auto node = generic_argument_node(module_, {Kind::Object, receiver});
        const auto argument = generic_argument_type(module_, node.children.at(1));
        if (closed_instance_type(module_, owner, argument) != Type{Kind::Object, receiver})
            fail(current_, il_, 3, "invalid closed finalizer identity");
        ClosedMethod closed{};
        closed.method = method;
        closed.signature = module_.signature(method);
        closed.declaring_arguments = {argument};
        closed.locals = closed_locals(module_, module_.image.methods.at((method & 0xffffffu) - 1),
                                      {}, closed.declaring_arguments);
        const auto instance = owner_instance(owner, closed.declaring_arguments);
        if (specialize(std::move(closed), instance, receiver) != receiver)
            fail(current_, il_, 3, "conflicting closed finalizer");
        plan_.finalizers.emplace(receiver, receiver);
        plan_.reference_statics = true;
    }

    uint32_t instance_field(ClosedField closed) {
        auto& field = closed.field;
        if (field.is_static || closed.declaring_arguments.empty() || closed.declaring_arguments.size() > 2)
            fail(current_, il_, 5, "unsupported closed instance field");
        if (const auto value = closed_value_receiver(module_, closed); value != Type{}) {
            // Register the layout only in this plan. The open TypeDef still
            // owns the static fields, .cctor and methods of each closure.
            auto& layout = plan_.classes[value.token];
            layout.value_type = true;
            layout.sealed = true;
            field.owner = value.token;
            field.definition = closed.definition;
            const auto key = closed_instance_field(value.token, field.definition);
            plan_.fields.emplace(key, field);
            return key;
        }
        const auto& types = closed.declaring_arguments;
        const auto derived = derived_type(module_, field.owner, types);
        const auto receiver = derived.token ? derived :
            types.size() == 1 ? closed_instance_type(module_, field.owner, types.front()) : Type{};
        if (receiver == Type{}) fail(current_, il_, 5, "unsupported closed field receiver");
        field.owner_instance = owner_instance(field.owner, closed.declaring_arguments);
        field.definition = closed.definition;
        const auto key = derived.token ? derived_field_key(module_, field.owner, types, field.definition)
                                       : closed_instance_field(receiver.token, field.definition);
        plan_.fields.emplace(key, field);
        return key;
    }

    void close_constructor(Instruction& ins) {
        const auto& enclosing = plan_.methods.at(key_);
        const auto direct_base = ins.op == 0x28 && enclosing.method->name == ".ctor"
            ? derived_base(module_, enclosing, ins.operand) : 0;
        auto closed = close_local_constructor(module_, ins.operand, arguments(), declaring_arguments(),
                                              plan_.dependencies.get(), direct_base);
        const auto method = closed.method;
        const auto owner = module_.owners.at(method);
        const auto receiver = closed_constructor_type(module_, owner, closed.declaring_arguments);
        const bool value = closed_static_receiver(receiver);
        const bool derived = derived_definition(receiver.token) != 0;
        const bool parent = derived && direct_base == receiver.token;
        if (receiver == Type{} || (!value && ins.op != 0x73 && !parent))
            fail(current_, il_, 5, "unsupported closed object layout");
        // Struct values use ValueLayout and the invocation's ValuePool. Only
        // reference types need all fields published to the shared image heap.
        if (!value && closed_layouts_.insert(receiver.token).second) {
            if (!derived) close_finalizer(receiver.token, false);
            // Reach every slot before allocation. Another entry can observe the
            // same object after a shared image heap has attached a different plan.
            const auto& t = module_.tables;
            const auto rid = owner & 0xffffffu;
            const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            const auto start = t.get(2, rid, 4);
            const auto visits = uint64_t{end - start} + t.count(15) + t.count(16);
            if (visits > closed_layout_budget_) fail(current_, il_, 7, "closed instance layout budget");
            closed_layout_budget_ -= static_cast<uint32_t>(visits);
            for (uint32_t row = 1; row <= t.count(15); ++row) {
                if (t.get(15, row, 2) == rid) fail(current_, il_, 5, "explicit closed class layout");
            }
            for (uint32_t row = 1; row <= t.count(16); ++row) {
                const auto field = t.get(16, row, 1);
                if (field >= start && field < end) fail(current_, il_, 5, "explicit closed field offset");
            }
            for (auto row = start; row < end; ++row) {
                if (t.get(4, row, 0) & 0x10u) continue;
                instance_field(close_instance_field(module_, 0x04000000u | row, {},
                                                    closed.declaring_arguments, method));
            }
        }
        const auto instance = owner_instance(owner, closed.declaring_arguments);
        const auto body = specialize(std::move(closed), instance);
        Call binding{plan_.methods.at(body).signature, receiver, method};
        binding.specialization = body;
        binding.id = ins.operand;
        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
        plan_.calls.emplace(ins.operand, std::move(binding));
    }

    void close_instance_call(Instruction& ins) {
        const auto caller_owner = plan_.methods.at(key_).owner;
        auto closed = close_local_instance_method(module_, ins.operand, arguments(), declaring_arguments(),
                                                  plan_.dependencies.get(), caller_owner);
        const auto method = closed.method;
        const auto owner = module_.owners.at(method);
        const auto receiver = closed_constructor_type(module_, owner, closed.declaring_arguments);
        const bool value = closed_static_receiver(receiver);
        if (receiver == Type{} || (value && ins.op != 0x28) ||
            (!value && ins.op != 0x28 && ins.op != 0x6f))
            fail(current_, il_, 5, "unsupported closed instance call");
        const auto instance = owner_instance(owner, closed.declaring_arguments);
        const auto body = specialize(std::move(closed), instance);
        Call binding{plan_.methods.at(body).signature, receiver, method};
        binding.specialization = body;
        binding.id = ins.operand;
        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
        if (ins.op == 0x6f) plan_.overrides.emplace(ins.operand, std::map<uint32_t, uint32_t>{});
        plan_.calls.emplace(ins.operand, std::move(binding));
    }

    void close_field(Instruction& ins) {
        if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d) {
            ins.operand = instance_field(close_instance_field(module_, ins.operand, arguments(),
                declaring_arguments(), current_, plan_.dependencies.get()));
            return;
        }
        const auto closed = close_static_field(module_, ins.operand, arguments(),
                                               declaring_arguments(), current_, plan_.dependencies.get());
        auto field = closed.field;
        if (!field.is_static || (!closed.source && closed.declaring_arguments.empty())) {
            fail(current_, il_, 5, "unsupported closed static field");
        }
        field.owner_instance = owner_instance(field.owner, closed.declaring_arguments, true,
                                              closed.source ? &closed : nullptr);
        field.definition = closed.definition;
        if (imported_static_value::projected(field.type) &&
            imported_values_.insert(field.type.token).second) {
            imported_static_value::materialize(module_, plan_, field.type, imported_values_);
        }
        // A closed reference can be loaded by another entry after this plan is discarded.
        if (field.type.kind == Kind::String) {
            string_statics_ = true;
        } else if (field.type.kind == Kind::Array || field.type == Type{Kind::StringArray} ||
                   field.type == Type{Kind::ObjectArray} || typed_reference_vector(field.type) ||
                   field.type.kind == Kind::Struct || field.type.kind == Kind::Object ||
                   field.type.kind == Kind::Delegate) {
            plan_.reference_statics = true;
        }
        const auto key = std::make_pair(field.owner_instance, field.definition);
        const auto id = 0xff000000u + static_cast<uint32_t>(closed_fields_.size());
        ins.operand = closed_fields_.emplace(key, id).first->second;
        plan_.fields.emplace(ins.operand, field);
    }

    // The same MethodSpec can appear in several callers with different
    // substitutions. Keep the source token on the binding, and store only
    // closed function keys or dispatch faults in the callvirt table.
    void close_generic_virtual(Instruction& ins) {
        const auto token = ins.operand;
        metadata::ClosedMethodSpec slot{};
        const auto closed = close_virtual_method(module_, token, arguments(), declaring_arguments(), &slot);
        const auto owner = module_.owners.at(closed.method);
        const bool constructed = !closed.declaring_arguments.empty();
        Call binding{closed.signature, constructed ? Type{Kind::Object, owner} : module_.type(owner), closed.method};
        binding.id = token;
        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
        if (ins.op == 0x28) {
            if (module_.classes.at(owner).is_interface)
                fail(current_, il_, 5, "direct call to generic interface method");
            // A base call is direct even when the receiver is a derived class.
            if (module_.image.methods.at((closed.method & 0xffffffu) - 1).flags & 0x400u)
                fail(current_, il_, 3, "direct generic call to abstract method");
            binding.specialization = specialize(closed, 0);
        } else {
            VirtualScopes scopes;
            auto targets = generic_virtual_targets(module_, closed.method, constructed ? &slot : nullptr, &scopes);
            if (targets.empty()) fail(current_, il_, 5, "no generic virtual receiver");
            // One default MethodDef can occur in multiple closed declaring
            // interfaces. A class override instead has no declaring arguments.
            std::map<std::pair<uint32_t, uint32_t>, uint32_t> instances;
            for (auto& entry : targets) {
                if (dispatch_fault(entry.second)) continue;
                const auto scope = scopes.find(entry.first);
                const auto id = scope == scopes.end() ? 0 :
                    owner_instance(module_.owners.at(entry.second), scope->second);
                auto inserted = instances.try_emplace(std::make_pair(entry.second, id));
                if (inserted.second) {
                    auto implementation = closed;
                    implementation.method = entry.second;
                    const auto& method = module_.image.methods.at((entry.second & 0xffffffu) - 1);
                    if (id) implementation.declaring_arguments = scope->second;
                    else implementation.declaring_arguments.clear();
                    implementation.locals = closed_locals(module_, method, closed.arguments,
                                                          implementation.declaring_arguments);
                    inserted.first->second = specialize(std::move(implementation), id);
                }
                entry.second = inserted.first->second;
            }
            plan_.overrides.emplace(ins.operand, std::move(targets));
        }
        plan_.calls.emplace(ins.operand, std::move(binding));
    }

    // A MethodSpec can contain !!n from its caller. Bind it in that caller's
    // environment, but share a body for identical closed instantiations, even
    // across recursive calls. Only internal maps see the synthetic keys.
    void close_call(Instruction& ins, const std::vector<Type>& implementation_arguments = {}) {
        if (ins.op != 0x28) {
            fail(current_, il_, 5, "expected direct closed static call");
        }
        const auto site = std::make_pair(key_, ins.operand);
        const auto found = projected_calls_.find(site);
        // Two constrained operands in one caller may share the same
        // MemberRef and still select different static interface bodies.
        if (!ins.constraint && found != projected_calls_.end()) {
            ins.operand = found->second;
            return;
        }
        auto closed = ins.constraint ? static_declaration(module_, ins.operand, plan_.methods.at(key_))
                    : plan_.dependencies
                        ? scoped_method(module_, ins.operand, plan_.methods.at(key_), *plan_.dependencies)
                        : close_method(module_, ins.operand, arguments(), declaring_arguments());
        if (ins.constraint && ins.implementation != closed.method) {
            // The MethodSpec supplies !!n. A MethodImpl can introduce a
            // different !n scope, including a non-generic concrete owner.
            closed.method = ins.implementation;
            closed.declaring_arguments = implementation_arguments;
            const auto& impl = module_.image.methods.at((closed.method & 0xffffffu) - 1);
            closed.locals = closed_locals(module_, impl, closed.arguments, closed.declaring_arguments);
        }
        const auto method = closed.method;
        const auto owner = module_.owners.at(method);
        const auto instance_id = owner_instance(owner, closed.declaring_arguments);
        const auto body = specialize(std::move(closed), instance_id);
        const auto& function = plan_.methods.at(body);
        const auto receiver = module_.classes.at(owner).generic ? Type{Kind::Object, owner} : module_.type(owner);
        Call binding{function.signature, receiver, method};
        binding.specialization = body;
        if (ins.constraint) {
            ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
        } else {
            if (arguments_.count(key_)) {
                ins.operand = 0xff000000u + static_cast<uint32_t>(projected_calls_.size());
            }
            projected_calls_.emplace(site, ins.operand);
        }
        plan_.calls.emplace(ins.operand, std::move(binding));
    }

    // A typed plan owns the local functions and every selected external
    // graph. Both forms share the reachable IL limit with the caller.
    size_t add_sites_ = 0;
    bool string_format_charged_ = false;
    void charge_external(size_t bytes) {
        if (bytes > remaining_il_) fail(current_, il_, 7, "external IL limit");
        remaining_il_ -= bytes;
    }

    void attach_list_cursor(const Instruction& ins, const Call& binding) {
        if (!plan_.dependencies || !LinkedListCursor::accepts(binding)) return;
        const auto bytes = plan_.dependencies->bind_list_cursor(module_, plan_.methods.at(key_),
                                                                 binding, ins.constraint);
        if (!bytes) return;
        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
            fail(current_, il_, 7, "external call limit");
        charge_external(bytes);
        ++add_sites_;
    }

    bool hash_set_charged_ = false;
    void attach_hash_set(bool required) {
        if (hash_set_charged_ || !plan_.dependencies) return;
        try {
            const auto* graph = plan_.dependencies->bind_hash_set(module_, required);
            if (!graph) return;
            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                fail(current_, il_, 7, "external call limit");
            ++add_sites_;
            charge_external(graph->bytes);
            if (graph->literal_units > data_remaining_ / 2) fail(current_, il_, 7, "HashSet resource key limit");
            data_remaining_ -= graph->literal_units * 2;
            hash_set_charged_ = true;
        } catch (const metadata::ParseError& e) {
            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
        }
    }

    bool buffered_stream_charged_ = false;
    void charge_buffered_stream(const LinkedBufferedStream& graph) {
        if (buffered_stream_charged_) return;
        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
            fail(current_, il_, 7, "external call limit");
        ++add_sites_;
        charge_external(graph.bytes());
        buffered_stream_charged_ = true;
    }

    bool lookup_charged_ = false;
    bool encoding_charged_ = false;
    bool string_reader_charged_ = false;
    bool json_writer_charged_ = false;
    bool string_writer_charged_ = false;
    bool random_charged_ = false;
    bool version_charged_ = false;
    bool pq_charged_ = false;
    bool bit_array_charged_ = false;
    bool interlocked_charged_ = false;
    void attach_interlocked(uint32_t token, const Call& binding) {
        if (!plan_.dependencies) return;
        const auto op = static_cast<AtomicOp>(binding.id & 0xffu);
        if (op >= AtomicOp::Enter && op <= AtomicOp::Wait) return;
        const auto* linked = plan_.dependencies->bind_interlocked(module_, token, binding);
        if (!linked) return;
        if (!interlocked_charged_) {
            charge_external(linked->graph_bytes());
            interlocked_charged_ = true;
        } else {
            charge_external(linked->target().il_size);
        }
    }
    bool linq_setops_attached_ = false;
    bool string_cursors_ = false;
    void attach_linq_setops(bool required) {
        if (linq_setops_attached_) return;
        if (!plan_.dependencies) {
            if (required) fail(current_, il_, 5, "linked LINQ set operations require System.Linq.dll");
            return;
        }
        try {
            const auto* graph = plan_.dependencies->bind_linq_setops(module_, required);
            if (!graph) return;
            charge_external(graph->il_bytes);
            linq_setops_attached_ = true;
        } catch (const metadata::ParseError& e) {
            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
        }
    }
    void attach_dictionary_lookup() {
        if (lookup_charged_ || !plan_.dependencies) return;
        try {
            const auto* graph = plan_.dependencies->bind_dictionary_lookup(module_);
            if (!graph) return;
            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                fail(current_, il_, 7, "external call limit");
            ++add_sites_;
            charge_external(graph->bytes);
            if (graph->literal_units > data_remaining_ / 2) fail(current_, il_, 7, "dictionary resource key limit");
            data_remaining_ -= graph->literal_units * 2;
            lookup_charged_ = true;
        } catch (const metadata::ParseError& e) {
            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
        }
    }

    bool mutation_charged_ = false;
    void attach_dictionary_mutation() {
        if (mutation_charged_ || !plan_.dependencies) return;
        attach_dictionary_lookup();
        try {
            const auto* graph = plan_.dependencies->bind_dictionary_mutation(module_);
            if (!graph) return;
            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                fail(current_, il_, 7, "external call limit");
            ++add_sites_;
            charge_external(graph->bytes);
            if (graph->literal_units > data_remaining_ / 2)
                fail(current_, il_, 7, "dictionary resource key limit");
            data_remaining_ -= graph->literal_units * 2;
            mutation_charged_ = true;
        } catch (const metadata::ParseError& e) {
            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
        }
    }

    bool semaphore_charged_ = false;
    void attach_semaphore_slim(uint32_t token, const Call& binding) {
        if (!plan_.dependencies || !LinkedSemaphoreSlim::candidate(binding)) return;
        try {
            const auto* graph = plan_.dependencies->bind_semaphore_slim(module_, token, binding);
            if (!graph) return;
            plan_.reference_statics = true;
            if (semaphore_charged_) return;
            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                fail(current_, il_, 7, "external call limit");
            ++add_sites_;
            charge_external(graph->bytes);
            if (graph->literal_units > data_remaining_ / 2) fail(current_, il_, 7, "SemaphoreSlim resource key limit");
            data_remaining_ -= graph->literal_units * 2;
            semaphore_charged_ = true;
        } catch (const metadata::ParseError& e) {
            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
        }
    }

    bool cursor_charged_[DictionaryCursor::Variants]{};
    bool cancellation_charged_ = false;
    bool linked_list_charged_[2]{};
    void charge_linked_list(const LinkedLinkedList& graph) {
        auto& charged = linked_list_charged_[graph.element == 8u ? 0u : 1u];
        if (charged) return;
        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
            fail(current_, il_, 7, "external call limit");
        ++add_sites_;
        charge_external(graph.bytes);
        if (graph.literal_units > data_remaining_ / 2)
            fail(current_, il_, 7, "linked list resource key limit");
        data_remaining_ -= graph.literal_units * 2;
        charged = true;
    }
    bool encoding_wide_charged_ = false;
    void attach_dictionary_cursor(const Call& binding) {
        if (!plan_.dependencies || DictionaryCursor::entry(binding) == DictionaryCursor::Size) return;
        auto& charged = cursor_charged_[DictionaryCursor::select(binding)];
        if (charged) return;
        try {
            const auto* graph = plan_.dependencies->bind_dictionary_cursor(module_, binding);
            if (!graph) return;
            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                fail(current_, il_, 7, "external call limit");
            ++add_sites_;
            charge_external(graph->bytes);
            if (graph->literal_units > data_remaining_ / 2)
                fail(current_, il_, 7, "dictionary resource key limit");
            data_remaining_ -= graph->literal_units * 2;
            charged = true;
        } catch (const metadata::ParseError& e) {
            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
        }
    }

    void attach_linked(Instruction& ins, std::shared_ptr<const LinkedGraph> linked, bool scoped) {
        const auto token = ins.operand;
        // Object.Equals and GetHashCode share a MemberRef across concrete
        // receivers. Preserve the actual declaration in Call::method and
        // give each constrained receiver its own checked dispatch key.
        const bool time_override = ins.constraint &&
            (linked->root().time_receiver() || linked->root().rune_object_override() || linked->guid() ||
             linked->root().wide_int_receiver());
        // A constrained operand can be repeated within one closed caller.
        // Verify each prefix before sharing the graph or its IL charge.
        if (ins.constraint) {
            uint32_t cached = 0;
            if (time_override) {
                const auto found = time_calls_.find({key_, token, ins.constraint});
                if (found != time_calls_.end()) cached = found->second;
            } else {
                const auto found = projected_calls_.find(std::make_pair(key_, token));
                if (found != projected_calls_.end()) cached = found->second;
            }
            if (cached) {
                const auto body = plan_.linked_calls.find(cached);
                if (body == plan_.linked_calls.end() || !body->second ||
                    body->second->conversion_constraint() != ins.constraint ||
                    body->second->root().function.method != linked->root().function.method ||
                    !(body->second->root().arguments == linked->root().arguments))
                    fail(current_, il_, 3, "inconsistent constrained call");
                ins.operand = cached;
                return;
            }
        }
        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
            fail(current_, il_, 7, "external call limit");
        charge_external(linked->bytes());
        if (linked->frame_bytes() > remaining_maps_) fail(current_, il_, 7, "typed frame map limit");
        remaining_maps_ -= linked->frame_bytes();
        // One MethodSpec containing !!n can occur in multiple closed
        // callers. Only the plan key is synthetic, never the IL identity.
        if (time_override) {
            ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
            time_calls_.emplace(std::array<uint32_t, 3>{key_, token, ins.constraint}, ins.operand);
        } else if (scoped) {
            ins.operand = 0xfc000000u + static_cast<uint32_t>(projected_calls_.size());
            projected_calls_.emplace(std::make_pair(key_, token), ins.operand);
        }
        // Retain the shared slot for other stream instances and primitive
        // formatters. The live receiver selects the body before execution.
        if (linked->root().stream_receiver() || linked->root().rune_formatter()) {
            plan_.calls.emplace(ins.operand, bind_call(module_, token, current_));
        } else {
            plan_.calls.emplace(ins.operand, Call{linked->root().function.signature, {}, token});
        }
        // Both forms observe the same intern table across entry methods.
        if (linked->root().string_pool_call()) plan_.reference_statics = true;
        // CoreLib's t_currentThread must survive the caller's next invocation
        // even if this method touches no application static fields.
        if (linked->root().current_thread() || linked->root().thread_alive()) plan_.reference_statics = true;
        plan_.linked_calls.emplace(ins.operand, std::move(linked));
    }

    bool encoding_utf32_charged_ = false;
    void attach_encoding_utf32(const Instruction& ins, const Call& binding) {
        if (!plan_.dependencies || !LinkedEncodingUtf32::candidate(binding) || plan_.calls.count(ins.operand)) return;
        if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f))
            fail(current_, il_, 5, "invalid utf32 encoding call");
        if (const auto* graph = plan_.dependencies->bind_encoding_utf32(module_, ins.operand)) {
            if (!encoding_utf32_charged_) {
                if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                    fail(current_, il_, 7, "external call limit");
                ++add_sites_;
                charge_external(graph->bytes());
                encoding_utf32_charged_ = true;
            }
        }
    }

    void attach_scalar(uint32_t key, uint32_t member, std::shared_ptr<const ManagedBody> body) {
        const auto& graph = body->program();
        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
            fail(current_, il_, 7, "external call limit");
        for (const auto& fn : graph.functions) charge_external(fn.method->il_size);
        const auto count = graph.functions.front().method->parameter_count;
        const Type integer{Kind::I32};
        plan_.calls.emplace(key, Call{{integer, std::vector<Type>(count, integer), false}, {}, member});
        plan_.external.emplace(key, std::move(body));
    }

    bool managed_order(Instruction& ins, const Call& order) {
        if (!plan_.dependencies || !generic_number::integer_order_call(order)) return false;
        const std::array<uint32_t, 3> site{key_, ins.operand, ins.constraint};
        const auto found = order_calls_.find(site);
        if (found != order_calls_.end()) {
            ins.operand = found->second;
            return true;
        }
        try {
            auto body = plan_.dependencies->bind_order(module_, ins.operand, ins.constraint, plan_.methods.at(key_));
            if (!body) return false;
            const auto key = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
            attach_scalar(key, ins.operand, std::move(body));
            order_calls_.emplace(site, key);
            ins.operand = key;
            return true;
        } catch (const ir::Error& error) {
            if (error.image) throw;
            fail(current_, il_, error.status, error.reason);
        } catch (const metadata::ParseError& e) {
            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
        }
    }

    static bool caller_variable(const metadata::TypeNode& node) {
        using E = metadata::ElementType;
        return node.kind == E::Var || node.kind == E::MethodVar ||
               std::any_of(node.children.begin(), node.children.end(), caller_variable);
    }

    bool boxed_listener(Instruction& ins, const Function& caller) {
        const auto token = ins.operand;
        metadata::MemberIdentity ref;
        if (!plan_.dependencies || ins.constraint || ins.tail || token >> 24 != 10 ||
            metadata::read_member_identity(module_.pe, module_.tables, token, ref) ||
            !linked_convertible_member(ref)) return false;
        const auto found = plan_.linked_calls.find(token);
        if (found != plan_.linked_calls.end())
            return found->second && found->second->root().boxed_receiver() &&
                found->second->matches(plan_.dependencies.get(), module_.image, token, caller);
        if (plan_.calls.count(token)) return false;
        auto graph = plan_.dependencies->bind_typed(module_.image, module_.pe, module_.tables, token, &caller);
        if (!graph || !graph->root().boxed_receiver() || graph->scoped() || graph->conversion_constraint() ||
            !graph->matches(plan_.dependencies.get(), module_.image, token, caller)) return false;
        attach_linked(ins, std::move(graph), false);
        return true;
    }

    void prepare_constructors() {
        plan_.reference_statics = true;
        if (!imports_ && plan_.dependencies) throw ProjectAccessors{};
        if (ctor_enqueued_) return;
        ctor_enqueued_ = true;
        if (imports_) imports_->constructors(plan_);
        const auto& t = module_.tables;
        for (const auto& [type, cls] : module_.classes) {
            if ((type >> 24) != 2 || type == 0x02000001u || cls.generic || cls.delegate || cls.is_interface) continue;
            if (cls.abstract && cls.sealed) continue;
            if (exception_base(module_, type)) continue;
            if (cls.value_type) {
                if (!cls.sealed || enum_type(module_, type)) continue;
            } else {
                if (!cls.instance_supported) continue;
                if (!cls.abstract) {
                    allocated_.insert(type);
                    finalizer(type);
                    initialize(type);
                }
            }
            const auto rid = type & 0xffffffu;
            const auto begin = t.get(2, rid, 5);
            const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
            for (auto row = begin; row < end; ++row) {
                const auto& m = module_.image.methods.at(row - 1);
                if (m.name != ".ctor" || (m.flags & 0x10u) || (m.flags & 0x2440u) ||
                    (m.impl_flags & 0x27u) || !m.il_size || m.calling_convention != 0x20) continue;
                try {
                    const auto sig = module_.signature(m.token);
                    if (!sig.instance || sig.result != Type{}) continue;
                } catch (const metadata::ParseError&) {
                    continue;
                }
                enqueue(m.token);
            }
        }
    }

    bool managed_call(Instruction& ins) {
        const auto token = ins.operand;
        if (ins.op == 0xfe07) return boxed_listener(ins, plan_.methods.at(key_));
        if (ins.op == 0x6f && !ins.constraint && !ins.tail && plan_.dependencies &&
            (token >> 24 == 10 || token >> 24 == 43)) {
            auto member = token;
            if (token >> 24 == 43) {
                const auto coded = module_.tables.get(43, token & 0xffffffu, 0);
                if (!(coded & 1u)) return false;
                member = 0x0a000000u | (coded >> 1);
            }
            if (module_.tables.string(module_.tables.get(10, member & 0xffffffu, 1)) == "CreateDelegate") {
                const auto* query = plan_.dependencies->bind_type_query(module_, token, true);
                if (!query || !query->factory()) return false;
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                        add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(query->bytes());
                    Signature signature{{Kind::Delegate}, {}, true};
                    if (query->generic_factory()) {
                        signature.result.token = LinkedTypeQuery::delegate_argument(module_, token);
                        prepare_delegate(signature.result);
                    } else {
                        signature.parameters.push_back({Kind::RuntimeType});
                    }
                    if (query->takes_target()) signature.parameters.push_back({Kind::Object});
                    plan_.calls.emplace(token, Call{std::move(signature), member_query::method, token,
                                                    Builtin::LinkedTypeQuery});
                }
                return true;
            }
        }
        const bool instance = ins.op == 0x6f && (token >> 24) == 10;
        const bool construct = ins.op == 0x73 && token >> 24 == 10;
        if ((!instance && !construct && ins.op != 0x28) || ins.constraint || ins.tail ||
            ((token >> 24) != 10 && (token >> 24) != 43) || !plan_.dependencies) return false;
        bool interval = false;
        if (token >> 24 == 10) {
            const auto parent = module_.tables.get(10, token & 0xffffffu, 0);
            const auto owner = (parent & 7u) == 1
                ? module_.tables.string(module_.tables.get(1, parent >> 3, 1)) : std::string_view{};
            interval = owner == "Index" || owner == "Range";
            if (owner == "BigInteger" && (ins.op == 0x28 || ins.op == 0x73)) {
                try {
                    if (const auto* graph = plan_.dependencies->bind_big_integer(module_, token, 0)) {
                        if (!plan_.calls.count(token)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(graph->bytes());
                            plan_.reference_statics = true;
                            plan_.calls.emplace(token, Call{graph->signature(),
                                graph->signature().instance ? big_integer::value_type : Type{},
                                token, Builtin::LinkedBigInteger, graph->member_id()});
                        }
                        return true;
                    }
                } catch (const metadata::ParseError& e) {
                    fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                }
            }
            if (owner == "ThreadPool" && ins.op == 0x28) {
                if (const auto* body = plan_.dependencies->bind_thread_pool(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(body->bytes());
                        prepare_delegate(body->signature().parameters.front());
                        plan_.calls.emplace(token, Call{body->signature(), {}, token, Builtin::LinkedThreadPool});
                    }
                    return true;
                }
            }
            if ((owner == "Lock" || owner == "Scope") &&
                (ins.op == 0x73 || ins.op == 0x6f || ins.op == 0x28)) {
                if (const auto* body = plan_.dependencies->bind_lock(module_, token)) {
                    const bool is_ctor = body->operation() == LinkedLock::Op::LockCtor;
                    if (is_ctor != construct) {
                        fail(current_, il_, 5, "Lock constructor requires newobj");
                    }
                    if (body->operation() == LinkedLock::Op::ScopeDispose && ins.op != 0x28) {
                        fail(current_, il_, 5, "Lock.Scope.Dispose requires direct call");
                    }
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(body->bytes());
                        plan_.calls.emplace(token, body->call_shape());
                    }
                    return true;
                }
            }
            if (owner == "Environment" && ins.op == 0x28) {
                const auto name = module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
                Call call;
                if ((name == "get_ExitCode" || name == "set_ExitCode" || name == "get_CurrentManagedThreadId") &&
                    plan_.dependencies->bind_environment_service(module_, token, call)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        plan_.calls.emplace(token, std::move(call));
                    }
                    return true;
                }
                if (const auto* env = plan_.dependencies->bind_environment_readonly(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(env->bytes());
                        plan_.calls.emplace(token, Call{env->signature(), {}, token, Builtin::LinkedEnvironment});
                    }
                    plan_.reference_statics = true;
                    return true;
                }
            }
            if ((owner == "JitInfo" || owner == "Marshal") && ins.op == 0x28) {
                const auto name = module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
                Call call;
                if ((owner == "JitInfo"
                        ? (name == "GetCompiledILBytes" || name == "GetCompiledMethodCount")
                        : name == "AreComObjectsAvailableForCleanup") &&
                    plan_.dependencies->bind_runtime_service(module_, token, call)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        plan_.calls.emplace(token, std::move(call));
                    }
                    return true;
                }
            }
            if (owner == "Stopwatch") {
                if (const auto* sw = plan_.dependencies->bind_stopwatch(module_, token)) {
                    if (sw->constructs() != construct || (!sw->instance() && !sw->constructs() && ins.op != 0x28))
                        fail(current_, il_, 3, "invalid Stopwatch call opcode");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(sw->bytes());
                        plan_.calls.emplace(token, Call{sw->signature(), sw->receiver(), token,
                                                        Builtin::LinkedStopwatch});
                    }
                    plan_.reference_statics = true;
                    return true;
                }
            }
            if ((owner == "CryptographicOperations" || owner == "RandomNumberGenerator") && ins.op == 0x28) {
                if (const auto* graph = plan_.dependencies->bind_crypto(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                        plan_.calls.emplace(token, Call{graph->signature(), {}, token, Builtin::LinkedCrypto});
                    }
                    return true;
                }
            }
            if (owner == "OperatingSystem" && ins.op == 0x28) {
                if (const auto* os = plan_.dependencies->bind_os(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(os->bytes());
                        plan_.calls.emplace(token, Call{os->signature(), {}, token, Builtin::LinkedOs});
                    }
                    return true;
                }
            }
            if (owner == "Version" || ((owner == "ICloneable" || owner == "String") &&
                module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1)) == "Clone")) {
                if (const auto* record = plan_.dependencies->bind_record(module_, token)) {
                    if (record->constructs() != construct || (record->interface_call() && !instance))
                        fail(current_, il_, 3, "invalid record call opcode");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(record->bytes());
                        for (const auto& item : record->overrides()) enqueue(item.second);
                        plan_.calls.emplace(token, Call{record->signature(), record->receiver(), token,
                                                        Builtin::LinkedRecord});
                    }
                    plan_.reference_statics = true;
                    return true;
                }
                if (owner == "Version") {
                    if (const auto* ver = plan_.dependencies->bind_version(module_, token)) {
                        if (ver->constructs() != construct || (!ver->signature().instance && instance))
                            fail(current_, il_, 3, "invalid version call opcode");
                        if (!plan_.calls.count(token)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            if (!version_charged_) {
                                charge_external(ver->program_bytes());
                                version_charged_ = true;
                            }
                            plan_.calls.emplace(token, Call{ver->signature(), ver->receiver(), token,
                                                            Builtin::LinkedVersion});
                        }
                        plan_.reference_statics = true;
                        return true;
                    }
                }
            }
            if (owner == "OSPlatform" || owner == "RuntimeInformation") {
                if (const auto* rt = plan_.dependencies->bind_runtime_info(module_, token)) {
                    if (construct || ins.op != 0x28)
                        fail(current_, il_, 3, "invalid runtime info call opcode");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(rt->bytes());
                        plan_.calls.emplace(token, Call{rt->signature(), rt->receiver(), token,
                                                        Builtin::LinkedRuntimeInfo});
                    }
                    plan_.reference_statics = true;
                    return true;
                }
            }
            if (owner == "Utf8JsonWriter" || owner == "JsonWriterOptions") {
                if (const auto* writer = plan_.dependencies->bind_json_writer(module_, token)) {
                    if (writer->is_ctor() != construct || (writer->is_options() && ins.op != 0x28))
                        fail(current_, il_, 3, "invalid JSON writer call opcode");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        if (!json_writer_charged_) {
                            charge_external(writer->bytes());
                            json_writer_charged_ = true;
                        } else {
                            charge_external(writer->target().il_size);
                        }
                        plan_.calls.emplace(token, writer->binding());
                    }
                    return true;
                }
            }
            if (owner == "Random") {
                if (const auto* random = plan_.dependencies->bind_random(module_, token)) {
                    if (random->constructs() != construct)
                        fail(current_, il_, 3, "invalid random call opcode");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        if (!random_charged_) {
                            charge_external(random->bytes());
                            random_charged_ = true;
                        }
                        plan_.calls.emplace(token, Call{random->signature(), {Kind::RandomValue}, token,
                                                        Builtin::LinkedRandom});
                    }
                    return true;
                }
            }
            if (owner == "BinaryReader" || owner == "BinaryWriter") {
                if (const auto* bio = plan_.dependencies->bind_binary_io(module_, token)) {
                    if (bio->constructs() != construct)
                        fail(current_, il_, 3, "invalid binary I/O call opcode");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bio->bytes());
                        plan_.calls.emplace(token, Call{bio->signature(), bio->receiver(), token,
                                                        Builtin::LinkedBinaryIO});
                    }
                    return true;
                }
            }
            if (owner == "StreamReader" || owner == "StreamWriter") {
                if (const auto* st = plan_.dependencies->bind_stream_text(module_, token)) {
                    if (st->constructs() != construct)
                        fail(current_, il_, 3, "invalid text stream call opcode");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(st->bytes());
                        plan_.calls.emplace(token, Call{st->signature(), st->receiver(), token,
                                                        Builtin::LinkedStreamText});
                    }
                    return true;
                }
            }
        }
        if (instance) {
            if (const auto* graph = plan_.dependencies->bind_pair_collection(module_, token)) {
                if (graph->methods[PairCollection::Find].fn.method) attach_dictionary_lookup();
                if (graph->methods[PairCollection::TryInsert].fn.method ||
                    graph->methods[PairCollection::Remove].fn.method) attach_dictionary_mutation();
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(graph->bytes);
                    plan_.calls.emplace(token, Call{graph->signature, PairCollection::contract, token,
                                                   Builtin::IntMap, PairCollection::id});
                }
                return true;
            }
            if (const auto* slot = plan_.dependencies->bind_set_slot(module_, token)) {
                attach_hash_set(false);
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(slot->body.method->il_size);
                    if (!slot->shared())
                        plan_.calls.emplace(token, Call{slot->signature, slot->contract, token,
                                                       Builtin::IntList, SetSlot::id});
                }
                // ICollection<int> also serves dictionary views. Preserve the
                // normal binding for them, and for IReadOnlyCollection on lists.
                if (!slot->shared()) return true;
            }
            if (const auto* list_add = plan_.dependencies->bind_list_collection_add(module_, token)) {
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(list_add->bytes());
                }
            }
            if (const auto* sl_view = plan_.dependencies->bind_sorted_list_view(module_, token)) {
                if (!plan_.calls.count(token)) {
                    charge_external(sl_view->bytes());
                }
            }
        }
        if (const auto* sl = plan_.dependencies->bind_sorted_list(module_, token)) {
            if (sl->constructs() != construct) fail(current_, il_, 3, "invalid SortedList call opcode");
            if (!plan_.calls.count(token)) {
                if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                    fail(current_, il_, 7, "external call limit");
                ++add_sites_;
                charge_external(sl->bytes());
                plan_.calls.emplace(token, Call{sl->signature(), sl->receiver(), token,
                                               Builtin::IntList, static_cast<uint32_t>(ListOp::LinkedSortedList)});
            }
            return true;
        }
        if ((token >> 24) == 10 && (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 1) {
            const auto name = module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
            if (name == ".ctor" || name == "Close" || name == "Dispose" || name == "Peek" ||
                name == "Read" || name == "ReadBlock" || name == "ReadLine" || name == "ReadToEnd") {
                if (const auto* reader_entry = plan_.dependencies->bind_string_reader(module_, token)) {
                    if (construct != reader_entry->is_ctor())
                        fail(current_, il_, 5, "invalid StringReader call form");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        if (!string_reader_charged_) {
                            charge_external(reader_entry->bytes());
                            string_reader_charged_ = true;
                        }
                        // A shared TextReader/TextWriter site can also receive a stream.
                        if (const auto* st = plan_.dependencies->bind_stream_text(module_, token))
                            charge_external(st->bytes());
                        plan_.calls.emplace(token, Call{reader_entry->signature(), reader_entry->owner(),
                                                        token, Builtin::IoRecord, reader_entry->legacy_op()});
                    }
                    return true;
                }
            }
        }
        if (token >> 24 == 10) {
            const auto parent = module_.tables.get(10, token & 0xffffffu, 0);
            const auto owner = (parent & 7u) == 1
                ? module_.tables.string(module_.tables.get(1, parent >> 3, 1)) : std::string_view{};
            if (owner == "StringWriter" || owner == "TextWriter") {
                const auto name = module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
                if (name == ".ctor" || name == "Close" || name == "Dispose" || name == "Flush" ||
                    name == "GetStringBuilder" || name == "ToString" || name == "get_NewLine" ||
                    name == "set_NewLine" || name == "get_FormatProvider" ||
                    name == "Write" || name == "WriteLine") {
                    if (const auto* writer = plan_.dependencies->bind_string_writer(module_, token)) {
                        if (writer->is_ctor() != construct)
                            fail(current_, il_, 3, "invalid StringWriter call opcode");
                        if (!plan_.calls.count(token)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            if (!string_writer_charged_) {
                                charge_external(writer->bytes());
                                string_writer_charged_ = true;
                            }
                            // A shared TextReader/TextWriter site can also receive a stream.
                            if (const auto* st = plan_.dependencies->bind_stream_text(module_, token))
                                charge_external(st->bytes());
                            plan_.calls.emplace(token, Call{writer->signature(), writer->owner(), token,
                                                            Builtin::IoRecord, writer->legacy_op()});
                        }
                        return true;
                    }
                }
            }
        }
        if (pq_is_member_call(module_, token)) {
            const LinkedPriorityQueueSite* pq_site = nullptr;
            try {
                pq_site = plan_.dependencies->bind_priority_queue(module_, token, plan_.methods.at(key_));
            } catch (const metadata::ParseError& e) {
                fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
            }
            if (!pq_site) return false;
            if (pq_site->is_ctor != construct) fail(current_, il_, 3, "invalid PriorityQueue call opcode");
            if (!pq_charged_) {
                if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                    fail(current_, il_, 7, "external call limit");
                ++add_sites_;
                charge_external(pq_site->graph->total_il_bytes);
                pq_charged_ = true;
            }
            if (!plan_.calls.count(token)) {
                plan_.calls.emplace(token, Call{pq_site->signature, pq_site->owner, token,
                                                Builtin::LinkedPriorityQueue, pq_site->id});
                if (const auto base = integer_order_type(pq_cli_from_tag(pq_site->prio)); base != Type{}) {
                    order_slots_.emplace(token, base);
                    plan_.overrides.try_emplace(token);
                    for (const auto owner : constructed_) prepare_order(token, base, owner);
                }
            }
            plan_.reference_statics = true;
            return true;
        }
        SpanTransferRequest memory_ctor;
        const bool memory_new = construct &&
            SpanTransferRequest::parse(module_, token, arguments(), declaring_arguments(), memory_ctor) &&
            memory_ctor.operation == SpanTransferRequest::Operation::MemoryCtor;
        MemoryOpsRequest mem_ops_ctor;
        const bool mem_ops_new = construct && !memory_new &&
            MemoryOpsRequest::parse(module_, token, arguments(), declaring_arguments(), mem_ops_ctor) &&
            mem_ops_ctor.constructs();
        const auto closed_element = closed_list_element(module_, token);
        const auto stack_elem = stack_element_tag(module_, token);
        if (stack_elem) {
            if (const auto cached = plan_.calls.find(token); cached != plan_.calls.end()) {
                if (cached->second.builtin == Builtin::IntList &&
                    cached->second.id == static_cast<uint32_t>(ListOp::LinkedStack))
                    return plan_.dependencies->stack_call(module_.image, token) != nullptr;
            }
            if (const auto* stack = plan_.dependencies->bind_stack(module_, token)) {
                if (stack->constructs() != construct)
                    fail(current_, il_, 3, "invalid Stack<T> call opcode");
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(stack->bytes());
                    plan_.calls.emplace(token, Call{stack->signature(), stack->owner(), token,
                                                    Builtin::IntList, static_cast<uint32_t>(ListOp::LinkedStack)});
                }
                return true;
            }
        }
        const auto queue_el = queue_element(module_, token);
        if (construct && !memory_new && !mem_ops_new && !closed_element && !queue_el) {
            // A value constructor can be invoked by newobj or by call with
            // a writable destination. Both forms use the same MemberRef.
            uint32_t assembly = 0;
            uint8_t count = 0;
            if (module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1)) != ".ctor") return false;
            if (!linked_span_request(module_, token, assembly, count) &&
                !linked_integer_tuple_request(module_, token)) {
                metadata::MemberIdentity ref;
                if (metadata::read_member_identity(module_.pe, module_.tables, token, ref) ||
                    (!linked_json_member(ref) && !linked_time_candidate(ref) && !linked_guid_candidate(ref) &&
                     !linked_wide_int_candidate(ref, &module_.tables) &&
                     !(ref.type == "System.Text.Rune" && linked_candidate(ref))))
                    return false;
            }
        }
        const bool constructed = (token >> 24) == 43 ||
            (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 4;
        const auto transfer_name = constructed ? std::string_view{} :
            module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
        const bool char_copy = (instance || ins.op == 0x28) &&
            (transfer_name == "ToCharArray" || transfer_name == "CopyTo" || transfer_name == "TryCopyTo");
        if (memory_new || char_copy || (ins.op == 0x28 && (constructed || interval || transfer_name == "AsSpan"))) {
            auto request = memory_ctor;
            if ((memory_new || SpanTransferRequest::parse(module_, token, arguments(), declaring_arguments(), request)) &&
                !(request.operation == SpanTransferRequest::Operation::MemorySpan &&
                  request.readonly && request.element.tag == 3)) {
                // A concrete ReadOnlyMemory<char>.Slice can use the character-view graph,
                // which executes the named range exception and its base constructors.
                // A TypeSpec with !0 or !!0 still needs per-instantiation projection.
                if (request.operation == SpanTransferRequest::Operation::MemorySlice &&
                    request.readonly && request.element.tag == 3) {
                    const auto parent = module_.tables.get(10, token & 0xffffffu, 0);
                    Shape owner(module_, module_.tables.blob(module_.tables.get(27, parent >> 3, 0)));
                    if (owner.take({0x15, 0x11}) && owner.runtime("ReadOnlyMemory`1") && owner.end({1, 3})) {
                        auto binding = request.binding();
                        binding.builtin = Builtin::MemoryView;
                        binding.id = static_cast<uint32_t>(MemoryOp::Slice);
                        if (const auto* view = plan_.dependencies->bind_char_view(module_, token, binding)) {
                            if (!plan_.calls.count(token)) {
                                if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                    add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                                ++add_sites_;
                                charge_external(view->bytes());
                                plan_.calls.emplace(token, binding);
                            }
                            return true;
                        }
                    }
                }
                if (const auto* graph = plan_.dependencies->bind_span_transfer(module_, request, plan_.methods.at(key_))) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                        add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(graph->bytes());
                    if (request.subarray() || request.span_snapshot()) plan_.reference_statics = true;
                    // A single MemberRef on Span<!!0> can name several concrete
                    // elements in the same plan. Keep the source token for audit.
                    ins.operand = 0xfc000000u + static_cast<uint32_t>(projected_calls_.size());
                    projected_calls_.emplace(std::make_pair(key_, token), ins.operand);
                    plan_.calls.emplace(ins.operand, graph->request().binding());
                    return true;
                }
            }
        }
        if (ins.op == 0x28 && !constructed) {
            const LinkedDecimalCalc* calc = nullptr;
            try {
                calc = plan_.dependencies->bind_decimal_calc(module_, token);
            } catch (const metadata::ParseError& e) {
                fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
            }
            if (calc) {
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                        add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(calc->bytes());
                    plan_.calls.emplace(token, Call{calc->signature(), {}, token, Builtin::LinkedDecimalCalc});
                }
                return true;
            }
        }
        if (mem_ops_new || ins.op == 0x28) {
            auto request = mem_ops_ctor;
            if (mem_ops_new || MemoryOpsRequest::parse(module_, token, arguments(), declaring_arguments(), request)) {
                if (const auto* graph = plan_.dependencies->bind_memory_ops(module_, request, plan_.methods.at(key_))) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                        add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(graph->bytes());
                    if (request.uses_empty_array() || request.uses_hash()) plan_.reference_statics = true;
                    ins.operand = 0xfc000000u + static_cast<uint32_t>(projected_calls_.size());
                    projected_calls_.emplace(std::make_pair(key_, token), ins.operand);
                    plan_.calls.emplace(ins.operand, graph->request().binding());
                    return true;
                }
            }
        }
        if (ins.op == 0x28) {
            if (const auto* graph = plan_.dependencies->bind_vector_io(module_, token)) {
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                        add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(graph->bytes());
                    plan_.calls.emplace(token, graph->call(token));
                }
                return true;
            }
            if (!constructed) {
                if (const auto* graph = plan_.dependencies->bind_path(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                        plan_.calls.emplace(token, Call{graph->signature(), {}, token, Builtin::LinkedPath});
                    }
                    return true;
                }
                if (const auto* graph = plan_.dependencies->bind_sha_hash(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                        plan_.calls.emplace(token, Call{graph->signature(), {}, token, Builtin::LinkedShaHash});
                    }
                    return true;
                }
                if (const auto* graph = plan_.dependencies->bind_hmac_hash(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                        plan_.calls.emplace(token, Call{graph->signature(), {}, token, Builtin::LinkedHmacHash});
                    }
                    return true;
                }
            }
            if (const auto* graph = plan_.dependencies->bind_binary_primitive(module_, token)) {
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                        add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(graph->bytes());
                    plan_.calls.emplace(token, graph->call(token));
                }
                return true;
            }
        }
        if (!construct && (ins.op == 0x28 || ins.op == 0x6f)) {
            if (const auto* fmt = plan_.dependencies->bind_string_format(module_, token)) {
                if (!fmt->signature().instance && ins.op != 0x28)
                    fail(current_, il_, 3, "invalid string format call opcode");
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                        add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    if (!string_format_charged_) {
                        charge_external(fmt->program_bytes());
                        string_format_charged_ = true;
                    }
                    plan_.calls.emplace(token, Call{fmt->signature(), fmt->receiver(), token,
                                                    Builtin::LinkedStringFormat});
                }
                plan_.reference_statics = true;
                return true;
            }
        }
        if (!constructed) {
            const auto name = module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
            if (name == "GetType" || name == "GetMethod" || name == "GetConstructor" || name == "GetProperty" ||
                name == "GetField" || name == "GetFields" ||
                name == "GetUnderlyingType" || name == "get_IsGenericType" ||
                name == "get_IsGenericTypeDefinition" || name == "GetGenericTypeDefinition" ||
                name == "GetGenericArguments" || name == "get_GenericTypeArguments" ||
                name == "MakeGenericMethod" || name == "GetGenericMethodDefinition" ||
                name == "get_IsGenericMethod" || name == "get_IsGenericMethodDefinition" ||
                name == "get_IsConstructedGenericMethod" ||
                name == "GetGenericParameterConstraints" || name == "MakeGenericType" ||
                name == "get_DeclaringMethod" || name == "get_IsGenericMethodParameter" ||
                name == "get_IsGenericTypeParameter" ||
                name == "get_IsGenericParameter" || name == "get_GenericParameterPosition" ||
                name == "get_ContainsGenericParameters" || name == "get_DeclaringType" ||
                name == "get_MetadataToken" || name == "get_Namespace") {
                const bool receiver = instance ||
                    (ins.op == 0x28 && (name == "GetProperty" || name == "GetType" || name == "GetConstructor" ||
                                       name == "GetField" || name == "GetFields"));
                if (const auto* query = plan_.dependencies->bind_type_query(module_, token, receiver)) {
                    if (query->field_search()) needs_fields_ = true;
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(query->bytes());
                        // MemberInfo has non-Type receivers at the same MemberRef. Preserve its
                        // existing verified member binding and dispatch only RuntimeType below.
                        if (query->member()) return false;
                        const auto type = query->operand_type();
                        const auto args = query->searches() ? query->search_parameters() :
                            query->takes_types() ? std::vector<Type>{query->type_array()} :
                            receiver ? std::vector<Type>{} : std::vector<Type>{type};
                        plan_.calls.emplace(token, Call{{query->result_type(), args, receiver},
                            receiver ? type : Type{}, token, Builtin::LinkedTypeQuery});
                        if (query->constructor()) {
                            if (const auto* ctor = plan_.dependencies->bind_ctor_invoke(module_, token, true))
                                charge_external(ctor->bytes());
                        }
                    }
                    return true;
                }
            }
        }
        if ((ins.op == 0x28 || ins.op == 0x6f) && ((token >> 24) == 10 || (token >> 24) == 43)) {
            uint32_t mtok = token;
            if ((token >> 24) == 43) {
                const auto coded = module_.tables.get(43, token & 0xffffffu, 0);
                mtok = (coded & 1u) ? (0x0a000000u | (coded >> 1)) : 0u;
            }
            if (mtok && (mtok >> 24) == 10) {
                const auto cname = module_.tables.string(module_.tables.get(10, mtok & 0xffffffu, 1));
                if (cname == "GetConstructor" || cname == "GetConstructors" ||
                    cname == "Invoke" || cname == "CreateInstance") {
                    const bool ctor_inst = cname != "CreateInstance";
                    if (ins.op == 0x28 || ctor_inst) {
                        if (const auto* ctor = plan_.dependencies->bind_ctor_invoke(module_, token, ctor_inst)) {
                            if (!plan_.calls.count(token)) {
                                if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                    add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                                ++add_sites_;
                                charge_external(ctor->bytes());
                                plan_.calls.emplace(token, ctor->call(token));
                            }
                            if (ctor->needs_constructors()) prepare_constructors();
                            if (ctor->entry() == LinkedCtorInvoke::Entry::ActivatorGenericT &&
                                imported_static_value::projected(ctor->generic_result())) {
                                plan_.reference_statics = true;
                                if ((!imports_ || !imports_->materialize_value(plan_, ctor->generic_result().token)) &&
                                    imported_values_.insert(ctor->generic_result().token).second)
                                    imported_static_value::materialize(module_, plan_, ctor->generic_result(), imported_values_);
                            }
                            return true;
                        }
                    }
                }
            }
        }
        // A MethodSpec RID belongs to table 43, not to the MemberRef table.
        const auto member_name = !constructed
            ? module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1)) : std::string_view{};
        if (!construct && !constructed && (member_name == "Append" || member_name == "AppendLine" ||
                                          member_name == "Clear" || member_name == "set_Length" ||
                                          member_name == "CopyTo" || member_name == "ToString" ||
                                          member_name == "Replace" || member_name == "Insert")) {
            if (const auto* append = plan_.dependencies->bind_builder_append(module_, token)) {
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(append->bytes());
                    plan_.calls.emplace(token, Call{append->call_signature(), {Kind::Builder},
                                                    token, Builtin::Builder, LinkedBuilderAppend::id});
                }
                return true;
            }
        }
        if (instance && !constructed) {
            const auto name = module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
            if (name == "GetManifestResourceStream") {
                const auto row = module_.tables.get(10, token & 0xffffffu, 0);
                if ((row & 7u) != 1 || !runtime_type(module_, row >> 3, "Assembly", "System.Reflection"))
                    return false;
                const auto* body = plan_.dependencies->bind_manifest(module_, token);
                if (!body) return false;
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(body->bytes());
                    const Type owner{Kind::AssemblyContext, 0x01000000u | (row >> 3)};
                    Signature signature{io_record::stream_type, {{Kind::String}}, true};
                    if (body->namespaced()) signature.parameters.insert(signature.parameters.begin(), Type{Kind::RuntimeType});
                    plan_.calls.emplace(token, Call{std::move(signature), owner, token, Builtin::LinkedManifest});
                }
                return true;
            }
            if (name == "IsInstanceOfType") {
                const auto* test = plan_.dependencies->bind_type_test(module_, token);
                if (!test) return false;
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(test->bytes());
                    plan_.calls.emplace(token, Call{{{Kind::I32}, {{Kind::Object}}, true},
                                                    {Kind::RuntimeType}, token, Builtin::LinkedTypeTest});
                }
                return true;
            }
            if (!linked_convertible::operation(name) && name != "TryFormat" && name != "CompareTo" &&
                name != "get_ManagedThreadId" && name != "get_IsAlive" && name != "get_Length" && name != "get_Chars" &&
                name != "Trim" && name != "TrimStart" && name != "TrimEnd" &&
                name != "Equals" && name != "Contains" && name != "IndexOf" && name != "LastIndexOf" &&
                name != "StartsWith" && name != "EndsWith" && name != "get_AlgorithmType" && name != "get_IsReadOnly" &&
                name != "GetHour" && name != "GetMinute" && name != "GetSecond" && name != "GetMilliseconds" &&
                name != "get_CanRead" &&
                name != "get_CanSeek" && name != "get_CanWrite" && name != "get_Position" &&
                name != "get_Capacity" && name != "set_Capacity" && name != "SetLength" &&
                name != "ReadExactly" && name != "ReadAtLeast" && name != "WriteAsync" && name != "ReadAsync" &&
                name != "set_Position" && name != "Read" && name != "Seek" && name != "GetBuffer" &&
                name != "ToArray" && name != "TryGetBuffer" && name != "WriteTo" && name != "CopyTo" &&
                name != "CopyToAsync" && name != "Flush" && name != "FlushAsync" &&
                name != "Write" && name != "WriteByte" && name != "ReadByte" && name != "get_MaxCapacity" && name != "set_Chars") return false;
            metadata::MemberIdentity ref;
            if (metadata::read_member_identity(module_.pe, module_.tables, token, ref) ||
                (!linked_string_instance(ref) && !linked_stream_reader(ref) &&
                 !linked_builder_instance(ref) && !linked_calendar_member(ref) &&
                 !linked_rune_format_member(ref) && !linked_rune_comparable_member(ref) &&
                 !linked_convertible_member(ref) &&
                 !linked_thread_reader_member(ref))) return false;
        }
        const bool scoped = constructed && (!arguments().empty() || !declaring_arguments().empty());
        if (!scoped) {
            if (plan_.external.count(token) || plan_.linked_calls.count(token)) return true;
            const auto cached = plan_.calls.find(token);
            if (cached != plan_.calls.end()) {
                // Multiple methods, including iterator callbacks, can share
                // one closed MemberRef or MethodSpec. Reuse its authenticated
                // binding without consulting a native registration again.
                const auto& call = cached->second;
                if (call.builtin == Builtin::ArrayFill && call.id == 1)
                    return plan_.dependencies->array_fill(module_.image, token) != nullptr;
                if (call.builtin != Builtin::IntList) return false;
                if (call.id == static_cast<uint32_t>(ListOp::LinkedItem)) {
                    const auto* entry = plan_.dependencies->list_item(module_.image, token);
                    return entry && (instance || entry->array_search() ||
                                     (ins.op == 0x28 && direct_list_entry(*entry)));
                }
                if (call.id == static_cast<uint32_t>(ListOp::LinkedAdd))
                    return plan_.dependencies->list_add(module_.image, token) != nullptr;
                if (call.id == static_cast<uint32_t>(ListOp::LinkedQueue))
                    return plan_.dependencies->queue(module_.image, token) != nullptr;
                return call.id == static_cast<uint32_t>(ListOp::LinkedSpan) &&
                       plan_.dependencies->list_span(module_.image, token);
            }
        }
        Call intrinsic;
        if (token >> 24 == 43) {
            if (ins.op == 0x28) {
                if (const auto* fill = plan_.dependencies->bind_array_fill(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(fill->bytes());
                        plan_.calls.emplace(token, Call{fill->signature(), {}, token, Builtin::ArrayFill, 1});
                    }
                    return true;
                }
            }
            if (const auto* search = plan_.dependencies->bind_array_search(module_, token)) {
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(search->bytes());
                    plan_.calls.emplace(token, Call{search->signature(), {}, token, Builtin::IntList,
                                                    static_cast<uint32_t>(ListOp::LinkedItem)});
                }
                return true;
            }
            if (const auto* projection = plan_.dependencies->bind_list_span(module_, token)) {
                if (!plan_.calls.count(token)) {
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(projection->target().il_size);
                    plan_.calls.emplace(token, Call{{{Kind::Span}, {{Kind::IntList}}, false}, {}, token,
                                                    Builtin::IntList, static_cast<uint32_t>(ListOp::LinkedSpan)});
                }
                return true;
            }
        }
        if (token >> 24 == 43 && plan_.dependencies->bind_span_data(module_, token, intrinsic)) {
            plan_.calls.emplace(token, std::move(intrinsic));
            return true;
        }
        std::shared_ptr<const ManagedBody> body;
        if (!constructed) body = plan_.dependencies->bind(module_.image, module_.pe, module_.tables, token);
        if (!body) {
            const auto& caller = plan_.methods.at(key_);
            std::shared_ptr<const LinkedGraph> linked;
            const LinkedListAdd* add = nullptr;
            const LinkedListItem* item_plan = nullptr;
            if (constructed && token >> 24 == 10 && queue_el) {
                if (const auto* q = plan_.dependencies->bind_queue(module_, token)) {
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(q->bytes());
                        plan_.calls.emplace(token, Call{q->signature(), {queue_kind(q->element())}, token,
                                                        Builtin::IntList, static_cast<uint32_t>(ListOp::LinkedQueue)});
                    }
                    return true;
                }
            }
            if (constructed && token >> 24 == 10) {
                const auto name = module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
                const bool direct = ins.op == 0x28 &&
                    (name == "AddRange" || name == "InsertRange" || direct_list_candidate(name));
                linked = plan_.dependencies->bind_instance(module_, token, caller, &add,
                                                           instance || direct ? &item_plan : nullptr);
                if (direct && item_plan && !direct_list_entry(*item_plan))
                    fail(current_, il_, 3, "invalid direct list target");
            }
            if (add || item_plan) {
                if (!plan_.calls.count(token)) {
                    if (item_plan && item_plan->range() && cursor_consumers_.insert(8).second) {
                        for (const auto owner : allocated_) prepare_cursor(owner, 8);
                    }
                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                        fail(current_, il_, 7, "external call limit");
                    ++add_sites_;
                    charge_external(item_plan ? item_plan->bytes() : add->bytes());
                    const auto op = item_plan ? ListOp::LinkedItem : ListOp::LinkedAdd;
                    const auto& signature = item_plan ? item_plan->signature() : add->signature();
                    const auto kind = closed_element ? closed_list_kind(closed_element) : Kind::IntList;
                    plan_.calls.emplace(token, Call{signature, {kind}, token,
                                                    Builtin::IntList, static_cast<uint32_t>(op)});
                }
                return true;
            }
            if (!linked && (!instance || !constructed)) {
                try {
                    linked = plan_.dependencies->bind_typed(module_.image, module_.pe, module_.tables, token, &caller);
                } catch (const ir::Error& e) {
                    if (e.status == 5 && e.image && !instance && !constructed && imports_ &&
                        imports_->call(plan_, caller, ins, e.image)) return true;
                    throw;
                }
            }
            if (!linked) return false;
            attach_linked(ins, std::move(linked), scoped);
            return true;
        }
        attach_scalar(token, token, std::move(body));
        return true;
    }

    void prepare_delegate(Type type) {
        if (plan_.delegate_signatures.count(type.token)) return;
        Signature invoke;
        switch (type.token >> 24) {
        case 1:
            if (!nongeneric_delegate_invocation(module_, type.token, invoke)) {
                fail(current_, il_, 5, "unsupported runtime delegate");
            }
            break;
        case 0x1b:
        case embedded_delegate_tag >> 24:
        case inline_delegate_tag >> 24:
            if (!reflective_delegate_signature(module_, type.token, invoke))
                fail(current_, il_, 5, "unsupported generic delegate");
            break;
        case 2: {
            uint32_t method = 0;
            for (const auto& item : module_.owners) {
                if (item.second != type.token || (item.first >> 24) != 6 ||
                    module_.image.methods.at((item.first & 0xffffffu) - 1).name != "Invoke") continue;
                if (method) fail(current_, il_, 3, "ambiguous delegate Invoke");
                method = item.first;
            }
            if (!method) fail(current_, il_, 3, "missing delegate Invoke");
            invoke = module_.signature(method);
            // Named provider delegates need the same reflective identity as
            // their constructed Func counterpart, including unsigned results.
            if (invoke.parameters.size() == 1 && invoke.parameters.front() == number_provider) {
                for (const auto& type_info : linked_convertible::types) {
                    if (!provider_invoke(module_, method, type_info.tag)) continue;
                    invoke.result = {type_info.box};
                    break;
                }
            }
            break;
        }
        default: fail(current_, il_, 5, "unsupported delegate type");
        }
        if (!invoke.instance) fail(current_, il_, 3, "invalid delegate Invoke");
        // The named creation path compares the complete Invoke parameter
        // list. A matching arity can be discovered in a later method.
        const auto arity = invoke.parameters.size();
        if (delegate_arities_.insert(arity).second) {
            const auto deferred = deferred_named_.find(arity);
            if (deferred != deferred_named_.end()) {
                for (const auto& item : deferred->second) {
                    enqueue(item.second);
                    plan_.named_delegate_targets.at(item.first).push_back(item.second);
                }
                deferred_named_.erase(deferred);
            }
        }
        plan_.delegate_signatures.emplace(type.token, std::move(invoke));
    }

    void static_callback(Instruction& ins, Type receiver, uint32_t method) {
        ins.implementation = method;
        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
        if (!closed_static_receiver(receiver)) {
            enqueue(method);
            plan_.calls.emplace(ins.operand, Call{module_.signature(method), receiver, method});
            return;
        }
        auto closed = close_static_body(module_, receiver, method);
        const auto owner = module_.owners.at(method);
        const auto instance = owner_instance(owner, closed.declaring_arguments);
        const auto key = specialize(std::move(closed), instance);
        Call binding{plan_.methods.at(key).signature, {Kind::Object, owner}, method};
        binding.specialization = key;
        plan_.calls.emplace(ins.operand, std::move(binding));
    }

    void bind_value_slot(Instruction& ins, ValueDispatch selected, bool boxed) {
        const auto value = selected.receiver;
        const Type receiver = boxed ? Type{Kind::BoxedStruct, value.token} : value;
        Call call{selected.declaration.signature, receiver, selected.declaration.method};
        call.id = ins.operand;
        auto target = selected.body.method;
        if (!dispatch_fault(target)) {
            const auto owner = module_.owners.at(target);
            const auto id = owner_instance(owner, selected.body.declaring_arguments);
            const bool is_default = module_.classes.at(owner).is_interface;
            const bool struct_box = closed_static_receiver(value) ||
                (value.kind == Kind::Struct && (value.token >> 24) == 2 && module_.type(value.token) == value);
            const auto box = struct_box && (boxed || is_default) ? value.token : 0u;
            target = specialize(std::move(selected.body), id, 0, false, box);
            if (box && is_default) default_boxes_.emplace(target, value);
        }
        // A nested callvirt has no constrained. prefix. Keep its original
        // opcode and use the private specialization even for a deferred fault.
        if (boxed) call.specialization = target;
        else ins.implementation = target;
        // One constrained. !!0 and MemberRef pair can be shared by several
        // closed caller frames. Do not overwrite the source TypeSpec mapping.
        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
        plan_.calls.emplace(ins.operand, std::move(call));
    }

    void constrained_instance(Instruction& ins) {
        bind_value_slot(ins, constrained_value_slot(module_, ins.operand, ins.constraint, plan_.methods.at(key_)), false);
    }

    // Keep the MethodDef and its verified declaring arguments separate
    // from the stable key used when a continuation survives this plan.
    uint32_t prepare_async_body(uint32_t machine) {
        const auto known = plan_.async_targets.find(machine);
        if (known != plan_.async_targets.end()) return known->second;
        const auto* scalar = closed_async::family(machine);
        const auto move = async_move_next(module_, machine);
        if (!scalar || !move) fail(current_, il_, 3, "invalid closed async body");
        const auto owner = closed_async::definition(machine);
        const auto& method = module_.image.methods.at((move & 0xffffffu) - 1);
        const std::vector<Type> types{scalar->payload};
        const auto instance = owner_instance(owner, types);
        ClosedMethod body{move, {}, types, {{}, {}, true}, closed_locals(module_, method, {}, types)};
        const auto key = closed_async::body(machine, move);
        if (specialize(std::move(body), instance, key) != key)
            fail(current_, il_, 3, "conflicting async specialization");
        plan_.async_targets.emplace(machine, key);
        return key;
    }

    void call(Instruction& ins) {
        if (ins.op == 0x28 && !ins.constraint && !ins.tail && module_methods_.count(current_)) {
            if (ins.operand >> 24 == 6) {
                module_methods_.insert(ins.operand);
            } else if (plan_.dependencies) {
                const auto target = module_target(module_, *plan_.dependencies, ins.operand);
                if (target.source) {
                    const ClosedField owner{0, {}, {}, target.source, target.reference};
                    const auto instance = owner_instance(target.owner, {}, true, &owner);
                    const Call binding{target.signature, {}, ins.operand, Builtin::ModuleStatic,
                                       target.method, instance};
                    const auto result = plan_.calls.emplace(ins.operand, binding);
                    if (!result.second && result.first->second.builtin != Builtin::ModuleStatic)
                        fail(current_, il_, 3, "inconsistent module call");
                    return;
                }
            }
        }
        if (const auto found = plan_.calls.find(ins.operand);
            found != plan_.calls.end() && found->second.builtin == Builtin::ModuleStatic)
            fail(current_, il_, 5, "module call outside bootstrap");
        if (imports_ && imports_->call(plan_, plan_.methods.at(key_), ins)) return;
        const auto token = ins.operand;
        if (ins.op == 0x6f && !ins.constraint && !ins.tail && !default_boxes_.empty()) {
            const auto box = default_boxes_.find(key_);
            if (box != default_boxes_.end()) {
                auto selected = boxed_default_slot(module_, token, box->second, plan_.methods.at(key_));
                if (selected.receiver != Type{}) {
                    bind_value_slot(ins, std::move(selected), true);
                    return;
                }
            }
        }
        if (ins.constraint) {
            Call specialized;
            if (ins.op == 0x6f && ((token >> 24) == 6 || local_instantiation(token))) {
                // A non-generic contract names a MethodDef even when this
                // caller's !!0 is a constructed struct. Preserve its closed
                // identity instead of rewriting the prefix to an open TypeDef.
                const bool member = (token >> 24) == 10 || ((token >> 24) == 43 &&
                    (module_.tables.get(43, token & 0xffffffu, 0) & 1u));
                if (member || closed_static_receiver(static_receiver_type(module_, ins.constraint,
                                                                          plan_.methods.at(key_)))) {
                    constrained_instance(ins);
                    return;
                }
            }
            if (ins.op == 0x28) {
                const bool local = (token >> 24) == 6 || local_instantiation(token);
                RemoteDefault fallback;
                const auto remote = local ? 0u : remote_static_target(module_, token, ins.constraint,
                    plan_.methods.at(key_), plan_.dependencies.get(), fallback);
                if (fallback.source) {
                    for (const auto& body : prepare_remote_default(module_, plan_, ins, fallback, remaining_il_))
                        static_callback(*body.site, body.receiver, body.method);
                    if (dispatch_fault(ins.implementation)) static_faults_.insert(key_);
                    return;
                }
                if (remote || local) {
                    const auto type = static_receiver_type(module_, ins.constraint, plan_.methods.at(key_));
                    if (remote && closed_static_receiver(type)) {
                        static_callback(ins, type, remote);
                        return;
                    }
                    if (type.kind != Kind::Struct)
                        fail(current_, il_, 5, "unsupported static constrained type");
                    std::vector<Type> implementation_arguments;
                    ins.implementation = remote ? remote : constrained_static_target(
                        module_, token, type.token, plan_.methods.at(key_), implementation_arguments);
                    if (dispatch_fault(ins.implementation)) {
                        static_faults_.insert(key_);
                        // Retain the closed declaration for the verifier and argument
                        // stack. There is no selected body to schedule or initialize.
                        const auto slot = static_declaration(module_, token, plan_.methods.at(key_));
                        const Type face{Kind::Object, module_.owners.at(slot.method)};
                        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                        plan_.calls.emplace(ins.operand, Call{slot.signature, face, slot.method});
                        return;
                    }
                    const auto owner = module_.owners.at(ins.implementation);
                    const auto& declaring = module_.classes.at(owner);
                    if ((token >> 24) == 0x2b || (declaring.is_interface && declaring.generic)) {
                        // The receiver is a type argument, not a stack slot.
                        // Close the original slot in its caller's scope.
                        close_call(ins, implementation_arguments);
                        return;
                    }
                    enqueue(ins.implementation);
                    // The same declaration may select different bodies for
                    // different instantiations of the enclosing method.
                    ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                    plan_.calls.emplace(ins.operand, Call{module_.signature(ins.implementation),
                                                         module_.type(owner), ins.implementation});
                    return;
                }
                if ((token >> 24 == 43 || token >> 24 == 10) && plan_.dependencies) {
                    try {
                        const auto& caller = plan_.methods.at(key_);
                        auto linked = token >> 24 == 43 ? plan_.dependencies->bind_conversion(module_, caller, ins)
                            : plan_.dependencies->bind_typed_order(module_, caller, ins);
                        if (linked) {
                            attach_linked(ins, std::move(linked), true);
                            return;
                        }
                    } catch (const metadata::ParseError& e) {
                        // As in managed_call, the user MethodDef resolved.
                        // A missing implementation during invocation is unsupported.
                        fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                    }
                }
                if (!generic_number::bind(module_, token, ins.constraint, arguments(), specialized) &&
                    !generic_number::conversion_hook(module_, token, ins.constraint, plan_,
                                                     plan_.methods.at(key_), specialized))
                    fail(current_, il_, 5, "unsupported constrained static dispatch");
                if (managed_order(ins, specialized)) return;
                ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                plan_.calls.emplace(ins.operand, std::move(specialized));
                return;
            }
            if (plan_.dependencies && ins.op == 0x6f && !ins.tail && ins.constraint >> 24 == 27 &&
                token >> 24 == 10) {
                // A single Object MemberRef may dispatch through several
                // distinct Nullable<T> constraints within the same caller.
                const std::array<uint32_t, 3> site{key_, token, ins.constraint};
                const auto found = nullable_calls_.find(site);
                if (found != nullable_calls_.end()) {
                    ins.operand = found->second;
                    return;
                }
                try {
                    if (const auto* ll = plan_.dependencies->bind_linked_list(module_, token, ins.constraint)) {
                        charge_linked_list(*ll->graph);
                        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                        nullable_calls_.emplace(site, ins.operand);
                        plan_.calls.emplace(ins.operand, ll->call);
                        return;
                    }
                    if (const auto* ss = plan_.dependencies->bind_sorted_set(module_, token, ins.constraint)) {
                        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                        nullable_calls_.emplace(site, ins.operand);
                        plan_.calls.emplace(ins.operand, ss->call);
                        return;
                    }
                    const auto& scope = plan_.methods.at(key_);
                    if (const auto* graph = plan_.dependencies->bind_nullable(module_, token, scope, ins.constraint)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                        auto binding = graph->call();
                        if (graph->closed_callback()) {
                            auto body = graph->close_callback(module_);
                            const auto instance = owner_instance(module_.owners.at(body.method),
                                                                 body.declaring_arguments);
                            binding.specialization = specialize(std::move(body), instance, 0, true);
                        } else if (graph->callback()) {
                            enqueue(graph->callback());
                        }
                        if (local_nullable_enum(binding.owner) && binding.owner.kind == Kind::NullableNumeric &&
                            enum_box_type(binding.owner.token) == Type{})
                            fail(current_, il_, 3, "invalid nullable enum");
                        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                        nullable_calls_.emplace(site, ins.operand);
                        plan_.calls.emplace(ins.operand, std::move(binding));
                        return;
                    }
                } catch (const metadata::ParseError& error) {
                    fail(current_, il_, error.status == 4 ? 5 : error.status, error.reason);
                }
                const auto seg_found = array_segment_calls_.find(site);
                if (seg_found != array_segment_calls_.end()) {
                    ins.operand = seg_found->second;
                    return;
                }
                try {
                    const auto& scope = plan_.methods.at(key_);
                    if (const auto* graph = plan_.dependencies->bind_array_segment(module_, token, scope, ins.constraint)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                        plan_.reference_statics = true;
                        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                        array_segment_calls_.emplace(site, ins.operand);
                        plan_.calls.emplace(ins.operand, graph->call());
                        return;
                    }
                } catch (const metadata::ParseError& error) {
                    fail(current_, il_, error.status == 4 ? 5 : error.status, error.reason);
                }
            }
            if (plan_.dependencies && ins.op == 0x6f && !ins.tail && ins.constraint >> 24 == 1 &&
                token >> 24 == 10) {
                const std::array<uint32_t, 3> site{key_, token, ins.constraint};
                const auto found = hash_code_calls_.find(site);
                if (found != hash_code_calls_.end()) {
                    ins.operand = found->second;
                    return;
                }
                try {
                    const auto& scope = plan_.methods.at(key_);
                    if (const auto* graph = plan_.dependencies->bind_hash_code(module_, token, scope, ins.constraint)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                        ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                        hash_code_calls_.emplace(site, ins.operand);
                        plan_.calls.emplace(ins.operand, graph->call());
                        return;
                    }
                } catch (const metadata::ParseError& error) {
                    fail(current_, il_, error.status == 4 ? 5 : error.status, error.reason);
                }
            }
            if (plan_.dependencies && ins.constraint >> 24 == 1) {
                try {
                    auto linked = plan_.dependencies->bind_time_override(module_, plan_.methods.at(key_), ins);
                    if (linked) {
                        attach_linked(ins, std::move(linked), false);
                        return;
                    }
                    if (!ins.tail) {
                        if (const auto* rt = plan_.dependencies->bind_runtime_info(module_, token, ins.constraint)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(rt->bytes());
                            plan_.reference_statics = true;
                            ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                            plan_.calls.emplace(ins.operand, Call{rt->signature(), rt->receiver(), token,
                                                                  Builtin::LinkedRuntimeInfo});
                            return;
                        }
                    }
                } catch (const metadata::ParseError& e) {
                    // The caller resolved. Missing implementation is unsupported
                    // at invocation, as for a direct managed call.
                    fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                }
            }
            if (plan_.dependencies && ins.op == 0x6f && !ins.tail && ins.constraint >> 24 == 27 &&
                token >> 24 == 10) {
                MemoryOpsRequest req;
                if (MemoryOpsRequest::parse_constrained(module_, token, ins.constraint, arguments(),
                                                        declaring_arguments(), req)) {
                    try {
                        if (const auto* graph = plan_.dependencies->bind_memory_ops(
                                module_, req, plan_.methods.at(key_))) {
                            if (req.uses_hash()) plan_.reference_statics = true;
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(graph->bytes());
                            ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                            plan_.calls.emplace(ins.operand, graph->request().binding());
                            return;
                        }
                    } catch (const metadata::ParseError& e) {
                        fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                    }
                }
            }
            if (generic_number::bind(module_, token, ins.constraint, arguments(), specialized) ||
                bind_constrained_geometry(module_, token, ins.constraint, specialized) ||
                total_order::constrained(module_, token, ins.constraint, specialized) ||
                wide_members::constrained(module_, token, ins.constraint, specialized) ||
                big_integer::constrained(module_, token, ins.constraint, specialized) ||
                complex_number::constrained(module_, token, ins.constraint, specialized) ||
                regex_bcl::dispose(module_, token, ins.constraint, specialized) ||
                interop_record::constrained(module_, token, ins.constraint, specialized) ||
                trace_value::constrained(module_, token, ins.constraint, specialized) ||
                bind_constrained_color(module_, token, ins.constraint, specialized) ||
                json_write::constrained(module_, token, ins.constraint, specialized) ||
                utf8_text::constrained(module_, token, ins.constraint, specialized) ||
                bind_constrained_guid(module_, token, ins.constraint, specialized) ||
                bind_constrained_ip_network(module_, token, ins.constraint, specialized) ||
                ambient::constrained(module_, token, ins.constraint, specialized) ||
                bind_constrained_bits(module_, token, ins.constraint, specialized) ||
                integer_try_format::constrained(module_, token, ins.constraint, plan_.methods.at(key_), specialized,
                                                plan_.dependencies && !ins.tail) ||
                bind_constrained_value(module_, token, ins.constraint, plan_, plan_.methods.at(key_), specialized) ||
                table_types::dispose(module_, token, ins.constraint, specialized) ||
                metadata_handle::constrained(module_, token, ins.constraint, specialized) ||
                json_dom::constrained(module_, token, ins.constraint, specialized) ||
                bind_constrained_time(module_, token, ins.constraint, specialized) ||
                bind_os_platform_virtual(module_, token, ins.constraint, specialized) ||
                bind_constrained_list(module_, token, ins.constraint, specialized) ||
                bind_constrained_map(module_, token, ins.constraint, specialized) ||
                bind_constrained_date(module_, token, ins.constraint, specialized) ||
                bind_constrained_decimal(module_, token, ins.constraint, specialized) ||
                sql::bind_constrained(module_, token, ins.constraint, specialized) ||
                bind_constrained_nfloat(module_, token, ins.constraint, specialized) ||
                bind_constrained_vector(module_, token, ins.constraint, specialized) ||
                bind_constrained_rune(module_, token, ins.constraint, specialized) ||
                root_bind::constrained(module_, token, ins.constraint, specialized) ||
                bind_constrained_tuple(module_, token, ins.constraint, specialized) ||
                bind_text_dispose(module_, token, ins.constraint, specialized) ||
                bind_span_split_dispose(module_, token, ins.constraint, specialized) ||
                bind_reflection_scope_dispose(module_, token, ins.constraint, specialized) ||
                bind_constrained_interval(module_, token, ins.constraint, specialized) ||
                bind_constrained_char_span(module_, token, ins.constraint, specialized) ||
                bind_constrained_char(module_, token, ins.constraint, specialized) ||
                array_handle::constrained(module_, token, ins.constraint, specialized) ||
                bind_constrained_memory(module_, token, ins.constraint, specialized) ||
                bind_constrained_interpolated(module_, token, ins.constraint, specialized) ||
                bind_constrained_enum_format(module_, token, ins.constraint, specialized) ||
                bind_constrained_nullable(module_, token, ins.constraint, specialized)) {
                attach_list_cursor(ins, specialized);
                attach_dictionary_cursor(specialized);
                if (specialized.builtin == Builtin::BigInteger && plan_.dependencies && !ins.tail) {
                    try {
                        if (const auto* graph = plan_.dependencies->bind_big_integer(module_, token, ins.constraint)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(graph->bytes());
                            plan_.reference_statics = true;
                            specialized.builtin = Builtin::LinkedBigInteger;
                        }
                    } catch (const metadata::ParseError& e) {
                        fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                    }
                }
                if (LinkedHashSet::entry(specialized) != LinkedHashSet::Size)
                    attach_hash_set(LinkedHashSet::is_string_call(specialized));
                if (enum_constrained_format(specialized)) {
                    validate_enum_once(ins.constraint);
                    if (enum_type(module_, ins.constraint)) prepare_enum(module_, plan_, ins.constraint);
                }
                if ((specialized.builtin == Builtin::Interpolated || integer_try_format::linked(specialized) ||
                     enum_constrained_format(specialized)) &&
                    plan_.dependencies && !ins.tail) {
                    const auto bytes = plan_.dependencies->bind_interpolation(module_, token, specialized, ins.constraint);
                    if (!bytes && integer_try_format::linked(specialized) && integer_try_format::text(specialized)) {
                        // With no registered implementation, preserve only
                        // the scalar contracts already supported without it.
                        if (!bind_constrained_value(module_, token, ins.constraint, plan_, plan_.methods.at(key_),
                                                    specialized))
                            fail(current_, il_, 5, "missing constrained integer formatter");
                    }
                    if (bytes) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (date_only_format_call(specialized) && plan_.dependencies && !ins.tail) {
                    try {
                        if (const auto bytes = plan_.dependencies->bind_date_format(module_, token, specialized,
                                                                                    ins.constraint)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128)
                                fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(bytes);
                        }
                    } catch (const metadata::ParseError& e) {
                        fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                    }
                }
                if (plan_.dependencies && !ins.tail && LinkedCancellation::constrained_candidate(specialized)) {
                    try {
                        if (const auto* graph = plan_.dependencies->bind_cancellation(module_, token, specialized, ins.constraint)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                                fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(cancellation_charged_ ? graph->target().il_size : graph->bytes());
                            cancellation_charged_ = true;
                        }
                    } catch (const metadata::ParseError& e) {
                        fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                    }
                }
                if (plan_.dependencies && !ins.tail && LinkedTimeFormat::candidate(specialized)) {
                    try {
                        if (const auto bytes = plan_.dependencies->bind_time_format(module_, token, specialized, ins.constraint)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                                fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(bytes);
                        }
                    } catch (const metadata::ParseError& e) {
                        fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                    }
                }
                if (plan_.dependencies && !ins.tail && dto_format_call(specialized)) {
                    try {
                        if (const auto bytes = plan_.dependencies->bind_dto_format(module_, token, specialized,
                                                                                   ins.constraint)) {
                            if (plan_.external.size() + plan_.linked_calls.size() +
                                plan_.sequences.size() + add_sites_ >= 128)
                                fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(bytes);
                        }
                    } catch (const metadata::ParseError& error) {
                        fail(current_, il_, error.status == 4 ? 5 : error.status, error.reason);
                    }
                }
                if (plan_.dependencies && !ins.tail && LinkedTimeSpanText::candidate(specialized)) {
                    if (const auto bytes = plan_.dependencies->bind_timespan_text(module_, token, specialized, ins.constraint)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                plan_.calls.emplace(ins.operand, std::move(specialized));
                return;
            }
        }
        if (arguments_.count(key_) && !ins.constraint && !ins.tail && (ins.op == 0x28 || ins.op == 0x6f)) {
            Call target;
            if (closed_async::bind_call(module_, plan_.methods.at(key_), token, target)) {
                if (token >> 24 == 43) prepare_async_body(target.signature.parameters.back().token);
                ins.operand = closed_async::call_base | static_cast<uint32_t>(plan_.calls.size());
                if (!plan_.calls.emplace(ins.operand, std::move(target)).second)
                    fail(current_, il_, 3, "conflicting closed async call");
                return;
            }
        }
        if ((token >> 24) == 6 && ins.op == 0x73 && !ins.constraint) {
            Call ctor;
            if (bind_async_constructor(module_, token, ctor)) {
                plan_.calls.emplace(token, std::move(ctor));
                return;
            }
        }
        if ((token >> 24) == 0x2b && ins.op == 0x28 && !ins.constraint) {
            Call async_call;
            if (bind_async_call(module_, token, async_call)) {
                const auto& parameters = async_call.signature.parameters;
                if (parameters.empty() || parameters.back().kind != Kind::AsyncMachineAddress) {
                    fail(current_, il_, 3, "invalid async state machine argument");
                }
                const auto machine = parameters.back().token;
                const auto target = async_move_next(module_, machine);
                if (!target) fail(current_, il_, 3, "missing async continuation");
                if (plan_.async_targets.emplace(machine, target).second) enqueue(target);
                plan_.calls.emplace(token, std::move(async_call));
                return;
            }
            Call inline_call;
            if (bind_task_inline(module_, token, inline_call) ||
                bind_inline_array(module_, token, inline_call)) {
                plan_.calls.emplace(ins.operand, std::move(inline_call));
                return;
            }
            if (bind_user_inline_array(module_, token, inline_call)) {
                plan_.calls.emplace(ins.operand, std::move(inline_call));
                return;
            }
        }
        if (local_instantiation(token)) {
            if (!ins.constraint && (token >> 24) == 10 &&
                (ins.op == 0x73 || (ins.op == 0x28 &&
                 module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1)) == ".ctor"))) {
                close_constructor(ins);
                return;
            }
            if ((token >> 24) == 43 && !ins.constraint && (ins.op == 0x6f || ins.op == 0x28)) {
                const auto method = module_.tables.get(43, token & 0xffffffu, 0);
                if (((method & 1u) && ins.op == 0x6f) ||
                    (!(method & 1u) && method && !(module_.tables.get(6, method >> 1, 2) & 0x10u))) {
                    close_generic_virtual(ins);
                    return;
                }
            }
            if (!ins.constraint && (token >> 24) == 10 && (ins.op == 0x6f || ins.op == 0x28)) {
                const auto row = token & 0xffffffu;
                const auto parent = module_.tables.get(10, row, 0);
                const auto spec = metadata::read_type_spec(module_.pe, module_.tables, 0x1b000000u | (parent >> 3),
                    {static_cast<uint32_t>(declaring_arguments().size()), static_cast<uint32_t>(arguments().size())});
                const auto& info = module_.classes.at(spec.type.children[0].type_token);
                if (!info.is_interface) {
                    const auto sig_blob = module_.tables.blob(module_.tables.get(10, row, 2));
                    const bool has_this = sig_blob.size > 0 &&
                                          (module_.image.bytes.at(sig_blob.offset) & 0x20u) != 0;
                    if (ins.op == 0x6f || has_this) {
                        close_instance_call(ins);
                        return;
                    }
                }
            }
            if (ins.op == 0x6f && !ins.constraint && (token >> 24) == 10) {
                const bool scoped = !arguments().empty() || !declaring_arguments().empty();
                // Use the closed MemberRef as the dispatch key for unscoped callers.
                // Scoped callers substitute !n/!!n and need a synthetic call key.
                if (!scoped && plan_.calls.count(token)) return;
                metadata::ClosedMethodSpec slot{};
                ClosedMethod declaration{};
                std::map<uint32_t, std::vector<Type>> scopes;
                std::map<uint32_t, uint32_t> targets;
                if (scoped) {
                    declaration = close_interface_slot(module_, token, arguments(), declaring_arguments(), &slot);
                    targets = closed_virtual_targets(module_, slot, scopes);
                } else {
                    slot = metadata::close_method_spec(module_.pe, module_.tables, token);
                    targets = closed_virtual_targets(module_, token, scopes);
                }
                if (targets.empty()) fail(current_, il_, 5, "no concrete closed interface target");
                // virtual_targets has matched each MethodDef against the substituted
                // declaration. Compare actual signatures before sharing a projection:
                // Boolean, Int32 and some enums share an I4 evaluation stack slot.
                const auto& image = module_.image;
                const Method* first = nullptr;
                Signature signature;
                for (const auto& entry : targets) {
                    if (dispatch_fault(entry.second) || scopes.count(entry.first)) continue;
                    const auto& body = image.methods.at((entry.second & 0xffffffu) - 1);
                    if (!first) {
                        first = &body;
                        signature = module_.signature(entry.second);
                    } else if (first->signature_size != body.signature_size ||
                               !std::equal(image.bytes.data() + first->signature_offset,
                                           image.bytes.data() + first->signature_offset + first->signature_size,
                                           image.bytes.data() + body.signature_offset)) {
                        fail(current_, il_, 3, "inconsistent closed interface target signatures");
                    }
                    enqueue(entry.second);
                }
                // The declaration determines the call signature even when every
                // receiver faults. Each executable default has its own !n scope.
                if (!first || !scopes.empty()) {
                    if (!scoped) declaration = close_interface_slot(module_, token);
                    if (!first) signature = declaration.signature;
                }
                const auto supported_slot = [&](Type type, bool allow_void, bool allow_param_tags) {
                    if (allow_void && type.kind == Kind::Void) return true;
                    if (type == Type{Kind::I32} || type == Type{Kind::I64} ||
                        type == Type{Kind::F32} || type == Type{Kind::F64} ||
                        type == Type{Kind::String} || type == Type{Kind::Object} ||
                        enum_slot_storage(module_, type)) return true;
                    if (allow_param_tags &&
                        (type == Type{Kind::I32, static_cast<uint32_t>(metadata::ElementType::U4)} ||
                         type == Type{Kind::I32, static_cast<uint32_t>(metadata::ElementType::Boolean)}))
                        return true;
                    return false;
                };
                if (!signature.instance || !supported_slot(signature.result, true, false))
                    fail(current_, il_, 5, "unsupported closed interface signature");
                for (const auto parameter : signature.parameters) {
                    if (!supported_slot(parameter, false, true))
                        fail(current_, il_, 5, "unsupported closed interface parameter");
                }
                for (const auto& [receiver, types] : scopes) {
                    auto& target = targets.at(receiver);
                    auto body = declaration;
                    body.method = target;
                    body.declaring_arguments = types;
                    const auto& method = image.methods.at((target & 0xffffffu) - 1);
                    body.locals = closed_locals(module_, method, {}, types);
                    const auto instance = owner_instance(module_.owners.at(target), types);
                    target = specialize(std::move(body), instance);
                }
                Call call{signature, Type{Kind::Object, slot.declaring_type}, slot.method_token};
                if (scoped) {
                    call.id = token;
                    ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                }
                plan_.calls.emplace(ins.operand, std::move(call));
                plan_.overrides.emplace(ins.operand, std::move(targets));
                return;
            }
            close_call(ins);
            return;
        }
        const auto key = std::make_pair(key_, token);
        const auto cached = projected_calls_.find(key);
        if (cached != projected_calls_.end()) {
            ins.operand = cached->second;
            return;
        }
        if (sites_.insert(key).second) {
            try {
                if (plan_.dependencies && !ins.constraint && !ins.tail && token >> 24 == 10 &&
                    (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73)) {
                    if (const auto* ss = plan_.dependencies->bind_sorted_set(module_, token)) {
                        if (plan_.calls.count(token)) return;
                        plan_.calls.emplace(token, ss->call);
                        return;
                    }
                }
                if (token >> 24 == 10 &&
                    (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 4 &&
                    (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) && !ins.constraint && !ins.tail) {
                    const auto lazy_cand = LinkedLazy::candidate(module_, token);
                    if (lazy_cand.builtin == Builtin::LinkedLazy) {
                        if (!plan_.dependencies)
                            fail(current_, il_, 5, "missing System.Private.CoreLib for System.Lazy<T>");
                        const auto* body = plan_.dependencies->bind_lazy(module_, token);
                        if (!body) fail(current_, il_, 5, "unsupported System.Lazy<T> binding");
                        if (!plan_.calls.count(token)) {
                            if (plan_.external.size() + plan_.linked_calls.size() +
                                plan_.sequences.size() + add_sites_ >= 128)
                                fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(body->bytes());
                            if (body->default_ctor()) enqueue(body->default_ctor());
                            for (const auto& [rt, ov] : body->tostring_overrides()) enqueue(ov);
                            for (const auto param : body->call().signature.parameters) {
                                if (param.kind == Kind::Delegate && param.token) prepare_delegate(param);
                            }
                            if (const auto* ts = plan_.dependencies->bind_lazy_tostring(module_, body->call().owner)) {
                                for (const auto& [rt, ov] : ts->tostring_overrides()) enqueue(ov);
                            }
                            plan_.calls.emplace(token, body->call());
                        }
                        return;
                    }
                }
                const bool hash_code_candidate = ins.op == 0x28 && !ins.constraint && !ins.tail &&
                    ((token >> 24 == 10 && (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 1) ||
                     token >> 24 == 43);
                if (plan_.dependencies && hash_code_candidate) {
                    const auto& scope = plan_.methods.at(key_);
                    if (const auto* body = plan_.dependencies->bind_hash_code(module_, token, scope)) {
                        if (!scope.method_arguments.empty() || !scope.declaring_arguments.empty()) {
                            ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                            projected_calls_.emplace(key, ins.operand);
                        }
                        if (plan_.calls.count(ins.operand)) return;
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(body->bytes());
                        for (const uint32_t cb : body->callbacks()) enqueue(cb);
                        if (body->dynamic_overrides()) hash_code_dynamic_overrides_ = true;
                        plan_.calls.emplace(ins.operand, body->call());
                        return;
                    }
                }
                const bool nullable_member = token >> 24 == 10 &&
                    (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 4 &&
                    (ins.op == 0x28 || ins.op == 0x73);
                const bool nullable_spec = token >> 24 == 43 && ins.op == 0x28;
                if (plan_.dependencies && !ins.constraint && !ins.tail && (nullable_member || nullable_spec)) {
                    const auto& scope = plan_.methods.at(key_);
                    if (const auto* body = plan_.dependencies->bind_nullable(module_, token, scope)) {
                        if (!scope.method_arguments.empty() || !scope.declaring_arguments.empty()) {
                            ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                            projected_calls_.emplace(key, ins.operand);
                        }
                        if (plan_.calls.count(ins.operand)) return;
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(body->bytes());
                        if (local_nullable_enum(body->call().owner) &&
                            body->call().owner.kind == Kind::NullableNumeric &&
                            enum_box_type(body->call().owner.token) == Type{})
                            fail(current_, il_, 3, "invalid nullable enum");
                        plan_.calls.emplace(ins.operand, body->call());
                        return;
                    }
                    if ((ins.op == 0x28 || ins.op == 0x73) && !ins.constraint && !ins.tail) {
                        if (const auto* body = plan_.dependencies->bind_kvp(module_, token, scope)) {
                            if (!scope.method_arguments.empty() || !scope.declaring_arguments.empty()) {
                                ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                                projected_calls_.emplace(key, ins.operand);
                            }
                            if (plan_.calls.count(ins.operand)) return;
                            if (plan_.external.size() + plan_.linked_calls.size() +
                                plan_.sequences.size() + add_sites_ >= 128)
                                fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(body->bytes());
                            plan_.calls.emplace(ins.operand, body->call());
                            return;
                        }
                        if (const auto* body = plan_.dependencies->bind_array_segment(module_, token, scope)) {
                            if (!scope.method_arguments.empty() || !scope.declaring_arguments.empty()) {
                                ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                                projected_calls_.emplace(key, ins.operand);
                            }
                            plan_.reference_statics = true;
                            if (plan_.calls.count(ins.operand)) return;
                            if (plan_.external.size() + plan_.linked_calls.size() +
                                plan_.sequences.size() + add_sites_ >= 128)
                                fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(body->bytes());
                            plan_.calls.emplace(ins.operand, body->call());
                            return;
                        }
                    }
                }
                if (plan_.dependencies && token >> 24 == 10 &&
                    (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 4) {
                    if ((ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) && !ins.constraint && !ins.tail) {
                        if (const auto* ll = plan_.dependencies->bind_linked_list(module_, token, 0)) {
                            if (plan_.calls.count(token)) return;
                            charge_linked_list(*ll->graph);
                            plan_.calls.emplace(token, ll->call);
                            return;
                        }
                    }
                    const LinkedTimeDefault* getter = nullptr;
                    auto comparer = plan_.dependencies->bind_time_comparer(module_, ins, getter);
                    if (comparer || getter) {
                        if (plan_.calls.count(token)) return;
                        if (comparer) {
                            if (comparer->root().local_comparer()) {
                                for (const auto& edge : comparer->root().edges)
                                    if (edge.second.kind == LinkedKind::ConstrainedValue)
                                        enqueue(edge.second.data.at(0));
                            }
                            attach_linked(ins, std::move(comparer), false);
                        } else {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(getter->bytes());
                            plan_.calls.emplace(token, getter->call(token));
                            TimeComparerRequest site;
                            if (getter->scalar_operation() && site.read(module_, token) && order_interface(module_, site)) {
                                order_slots_.emplace(token, site.receiver);
                                plan_.overrides.try_emplace(token);
                                for (const auto owner : constructed_) prepare_order(token, site.receiver, owner);
                            }
                        }
                        return;
                    }
                }
                if (plan_.dependencies && (ins.op == 0x6f || ins.op == 0x28) &&
                    !ins.constraint && !ins.tail && token >> 24 == 10) {
                    const auto name = module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1));
                    if (ins.op == 0x6f && (name == "GetValue" || name == "SetValue")) {
                        if (const auto* property = plan_.dependencies->bind_property(module_, token)) {
                            if (!imports_) throw ProjectAccessors{};
                            // PropertyInfo and MethodInfo share the accessor's
                            // invocation strategy across entry points.
                            plan_.reference_statics = true;
                            imports_->accessors(plan_, property->write());
                            charge_external(property->bytes());
                            plan_.calls.emplace(token, property->call(token));
                            return;
                        }
                    }
                    if (FieldInvocation::field_candidate(name)) {
                        if (const auto* field_edge = plan_.dependencies->bind_field(module_, token)) {
                            needs_fields_ = true;
                            if (field_edge->needs_storage()) {
                                if (!imports_) throw ProjectAccessors{};
                                plan_.reference_statics = true;
                                if (!requests_initializer_) {
                                    requests_initializer_ = true;
                                    const auto init_chain = [&](uint32_t cur) {
                                        while ((cur >> 24) == 2 && module_.classes.count(cur)) {
                                            initialize(cur);
                                            cur = module_.classes.at(cur).base;
                                        }
                                    };
                                    for (const auto target : type_handles_) init_chain(target);
                                    for (const auto target : allocated_) init_chain(target);
                                    for (const auto& handle : pending_handles_)
                                        prepare_initializer(handle.first, handle.second);
                                    pending_handles_.clear();
                                }
                                imports_->reflected_fields(plan_);
                            }
                            charge_external(field_edge->bytes());
                            plan_.calls.emplace(token, field_edge->call(token));
                            return;
                        }
                    }
                    if (ins.op == 0x6f && FieldInvocation::member_candidate(name)) {
                        if (const auto* fmem = plan_.dependencies->bind_field_member(module_, token)) {
                            charge_external(fmem->bytes());
                        }
                    }
                    if (ins.op == 0x6f && ParameterInvocation::candidate(name)) {
                        if (const auto* parameters = plan_.dependencies->bind_parameter(module_, token)) {
                            charge_external(parameters->bytes());
                            plan_.calls.emplace(token, parameters->call(token));
                            return;
                        }
                    }
                }
                if (plan_.dependencies && ins.op == 0x28 && !ins.constraint && !ins.tail && token >> 24 == 43) {
                    const auto& kvp_scope = plan_.methods.at(key_);
                    if (const auto* body = plan_.dependencies->bind_kvp(module_, token, kvp_scope)) {
                        if (!kvp_scope.method_arguments.empty() || !kvp_scope.declaring_arguments.empty()) {
                            ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                            projected_calls_.emplace(key, ins.operand);
                        }
                        if (plan_.calls.count(ins.operand)) return;
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(body->bytes());
                        plan_.calls.emplace(ins.operand, body->call());
                        return;
                    }
                    const auto* scope = LinkedArrayEmpty::scope(plan_.methods.at(key_));
                    if (const auto* empty = plan_.dependencies->bind_array_empty(module_, token, scope)) {
                        if (!scope && plan_.calls.count(token)) return;
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(empty->bytes());
                        plan_.reference_statics = true;
                        if (scope) {
                            ins.operand = 0xfc000000u + static_cast<uint32_t>(projected_calls_.size());
                            projected_calls_.emplace(key, ins.operand);
                        }
                        plan_.calls.emplace(ins.operand, empty->call(token));
                        return;
                    }
                }
                if (plan_.dependencies && ins.op == 0x6f && !ins.constraint && !ins.tail &&
                    token >> 24 == 10 && module_.tables.string(module_.tables.get(10, token & 0xffffffu, 1)) == "Invoke") {
                    if (const auto* invocation = plan_.dependencies->bind_invocation(module_, token)) {
                        charge_external(invocation->bytes());
                        plan_.calls.emplace(token, invocation->call(token));
                        return;
                    }
                }
                if (plan_.dependencies && (ins.op == 0x28 || ins.op == 0x6f) && !ins.constraint && !ins.tail &&
                    (token >> 24 == 10 || token >> 24 == 43)) {
                    if (const auto* graph = plan_.dependencies->bind_enum_parse(module_, token)) {
                        if (!plan_.calls.count(token)) {
                            if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(graph->bytes());
                            if (graph->enum_token()) {
                                validate_enum_once(graph->enum_token());
                                if (const auto* shape = enum_array_storage(module_, graph->enum_token()))
                                    plan_.enum_underlying.emplace(graph->enum_token(), shape->element_kind);
                            }
                            plan_.calls.emplace(token, Call{graph->signature(), graph->owner(), token,
                                                            Builtin::LinkedEnumParse});
                        }
                        return;
                    }
                }
                if (plan_.dependencies && !ins.constraint && !ins.tail && token >> 24 == 10 &&
                    (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73)) {
                    try {
                        if (const auto* bs = plan_.dependencies->bind_buffered_stream(module_, token)) {
                            if (!plan_.calls.count(token)) {
                                charge_buffered_stream(*bs);
                                plan_.calls.emplace(token, Call{bs->signature(), bs->owner(), token,
                                                                Builtin::IoRecord, bs->legacy_op()});
                            }
                            return;
                        }
                    } catch (const metadata::ParseError& e) {
                        fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                    }
                }
                if (managed_call(ins)) return;
                if ((ins.op == 0x28 || ins.op == 0x73) && token >> 24 == 10 &&
                    (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 4 &&
                    (!arguments().empty() || !declaring_arguments().empty())) {
                    const uint32_t spec_tok = 0x1b000000u | (module_.tables.get(10, token & 0xffffffu, 0) >> 3);
                    const auto spec = metadata::read_type_spec(module_.pe, module_.tables, spec_tok,
                        {static_cast<uint32_t>(declaring_arguments().size()),
                         static_cast<uint32_t>(arguments().size())});
                    if (spec.type.kind == metadata::ElementType::GenericInst && !spec.type.children.empty() &&
                        kvp_slot::is_closed_pair_ref(module_, spec.type.children.front().type_token) &&
                        caller_variable(spec.type)) {
                        fail(current_, il_, 5, "unresolved generic dependency");
                    }
                }
                if ((ins.op == 0x28 || ins.op == 0x73) && !ins.constraint && !ins.tail &&
                    (!arguments().empty() || !declaring_arguments().empty())) {
                    Call scoped;
                    const auto& caller_fn = plan_.methods.at(key_);
                    if (bind_scoped_reference_span(module_, token, caller_fn, scoped) ||
                        bind_scoped_scalar_span(module_, token, caller_fn, scoped)) {
                        ins.operand = 0xfc000000u + static_cast<uint32_t>(projected_calls_.size());
                        projected_calls_.emplace(key, ins.operand);
                        plan_.calls.emplace(ins.operand, std::move(scoped));
                        return;
                    }
                }
                // Missing a dependency must not turn a well-formed !!n
                // in the caller's MethodSpec into a malformed global token.
                if (ins.op == 0x28 && (token >> 24 == 43 ||
                    (token >> 24 == 10 && (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 4)) &&
                    (!arguments().empty() || !declaring_arguments().empty())) {
                    // Validate all slots before deciding that the target is unavailable.
                    // The unscoped primitive binder cannot consume a caller variable.
                    auto member = token;
                    bool open = false;
                    if (token >> 24 == 43) {
                        const auto spec = metadata::read_method_spec(module_.pe, module_.tables, token,
                            {static_cast<uint32_t>(declaring_arguments().size()),
                             static_cast<uint32_t>(arguments().size())});
                        member = spec.method_token;
                        open = std::any_of(spec.arguments.begin(), spec.arguments.end(), caller_variable);
                        // AppendFormatted<!n> or AppendFormatted<!!n> needs a per-instantiation
                        // call key. Keep the original MethodSpec on the call for audit and binding.
                        if (open && plan_.dependencies && !ins.constraint && !ins.tail &&
                            member >> 24 == 10 && spec.arguments.size() == 1 &&
                            module_.tables.string(module_.tables.get(10, member & 0xffffffu, 1)) == "AppendFormatted") {
                            Call formatted;
                            if (const auto bytes = plan_.dependencies->bind_scoped_interpolation(
                                    module_, token, plan_.methods.at(key_), formatted)) {
                                if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                    add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                                ++add_sites_;
                                charge_external(bytes);
                                ins.operand = 0xfc000000u + static_cast<uint32_t>(projected_calls_.size());
                                projected_calls_.emplace(key, ins.operand);
                                plan_.calls.emplace(ins.operand, std::move(formatted));
                                return;
                            }
                        }
                        if (open && !ins.constraint && !ins.tail &&
                            member >> 24 == 10 && spec.arguments.size() == 1) {
                            Call scoped_atomic;
                            if (bind_scoped_atomic(module_, token, plan_.methods.at(key_), scoped_atomic)) {
                                const auto tag = scoped_atomic.id >> 8;
                                if (tag == 0x0e || tag == 0x1c) plan_.reference_statics = true;
                                ins.operand = 0xfc000000u + static_cast<uint32_t>(projected_calls_.size());
                                projected_calls_.emplace(key, ins.operand);
                                attach_interlocked(token, scoped_atomic);
                                plan_.calls.emplace(ins.operand, std::move(scoped_atomic));
                                return;
                            }
                        }
                    }
                    const auto path = metadata::read_linked_generic_ref(module_.pe, module_.tables, member);
                    if (open || (path.assembly_ref &&
                        metadata::read_assembly_ref(module_.pe, module_.tables, path.assembly_ref)
                            .find(", PublicKeyToken=null, ") != std::string::npos)) {
                        if (plan_.dependencies) plan_.dependencies->check_private_token(module_, token);
                        fail(current_, il_, 5, "unresolved generic dependency");
                    }
                }
                // The existing Span<!!0> projection is valid only when !!0
                // denotes Int32. A concrete Span<int> needs no caller context.
                const bool int_context = arguments().empty() || arguments().front() == Type{Kind::I32};
                Call direct_uri{};
                const bool direct_uri_ref = token >> 24 == 10 &&
                                            LinkedUri::direct_uri_member_call(module_, token, direct_uri);
                Call binding{};
                if (direct_uri_ref) {
                    binding = std::move(direct_uri);
                } else {
                    try {
                        binding = bind_call(module_, token, current_, int_context);
                    } catch (const ir::Error& error) {
                        if (error.status == 5 && plan_.dependencies)
                            plan_.dependencies->check_private_token(module_, token);
                        throw;
                    }
                }
                if (direct_uri_ref && !plan_.dependencies)
                    fail(current_, il_, 5, "missing System.Private.Uri dependency");
                if (plan_.dependencies && !plan_.calls.count(token) &&
                    (binding.builtin == Builtin::UriCtor || binding.builtin == Builtin::Uri) &&
                    token >> 24 == 10 && !ins.constraint && !ins.tail) {
                    if (const auto* site = plan_.dependencies->bind_uri(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        if (site->charged_bytes) charge_external(site->charged_bytes);
                    } else if (direct_uri_ref) {
                        fail(current_, il_, 5, "unbound System.Private.Uri call");
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && token >> 24 == 10 &&
                    !ins.constraint && !ins.tail) {
                    const uint8_t uov = binding.builtin == Builtin::StringToString ? static_cast<uint8_t>(UriOverrideKind::ToString)
                        : (binding.builtin == Builtin::ObjectEquals || binding.builtin == Builtin::ObjectStaticEquals) ? static_cast<uint8_t>(UriOverrideKind::EqualsObject)
                        : binding.builtin == Builtin::DelegateHashCode ? static_cast<uint8_t>(UriOverrideKind::GetHashCode)
                        : 255u;
                    if (uov != 255u) {
                        if (const auto* site = plan_.dependencies->bind_uri_override(module_, token, uov)) {
                            if (site->charged_bytes) charge_external(site->charged_bytes);
                        }
                    }
                }
                if (LinkedDelegateIteration::argument(binding)) {
                    if (!plan_.dependencies || ins.constraint || ins.tail || ins.op != 0x28)
                        fail(current_, il_, 5, "expected direct invocation list call");
                    if (!plan_.calls.count(token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        const auto bytes = plan_.dependencies->bind_delegate_iteration(module_, token, binding);
                        if (!bytes) fail(current_, il_, 5, "missing invocation list implementation");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) &&
                    LinkedTupleRead::candidate(binding)) {
                    if (const auto bytes = plan_.dependencies->bind_tuple_read(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && root_bind::weak_ref_op(binding)) {
                    if (ins.constraint || ins.tail ||
                        (root_bind::reference_ctor(binding) ? ins.op != 0x73 : (ins.op != 0x28 && ins.op != 0x6f)))
                        fail(current_, il_, 5, "invalid weak reference call");
                    if (const auto bytes = plan_.dependencies->bind_weak_ref(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && !ins.constraint && !ins.tail &&
                    dto_format_call(binding)) {
                    try {
                        if (const auto bytes = plan_.dependencies->bind_dto_format(module_, token, binding, 0)) {
                            if (plan_.external.size() + plan_.linked_calls.size() +
                                plan_.sequences.size() + add_sites_ >= 128)
                                fail(current_, il_, 7, "external call limit");
                            ++add_sites_;
                            charge_external(bytes);
                        }
                    } catch (const metadata::ParseError& error) {
                        fail(current_, il_, error.status == 4 ? 5 : error.status, error.reason);
                    }
                }
                const bool dimension_query = array_dimension_method(binding) != nullptr;
                if (plan_.dependencies && !plan_.calls.count(token) && !ins.constraint && !ins.tail &&
                    token >> 24 == 10 && (((dimension_query || array_copy_to(binding)) &&
                    (ins.op == 0x28 || ins.op == 0x6f)) ||
                    (ins.op == 0x28 && (binding.builtin == Builtin::ArrayCopy ||
                     binding.builtin == Builtin::ArrayClear || constrained_array_copy(binding))))) {
                    if (const auto bytes = plan_.dependencies->bind_value_array(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedStringSlice::candidate(binding)) {
                    if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f))
                        fail(current_, il_, 5, "invalid string slice call");
                    if (const auto* graph = plan_.dependencies->bind_string_slice(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedStringCasing::candidate(binding)) {
                    if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f))
                        fail(current_, il_, 5, "invalid string casing call");
                    if (const auto* graph = plan_.dependencies->bind_string_casing(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedBitArray::candidate(binding)) {
                    if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73))
                        fail(current_, il_, 5, "invalid BitArray call");
                    if (const auto* graph = plan_.dependencies->bind_bit_array(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        if (!bit_array_charged_) {
                            charge_external(graph->program_bytes());
                            bit_array_charged_ = true;
                        }
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedEncoding::candidate(binding)) {
                    if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f))
                        fail(current_, il_, 5, "invalid encoding call");
                    if (const auto* graph = plan_.dependencies->bind_encoding(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        if (!encoding_charged_) {
                            charge_external(graph->bytes());
                            encoding_charged_ = true;
                        }
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedCancellation::candidate(module_, binding)) {
                    if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73))
                        fail(current_, il_, 5, "invalid cancellation call");
                    if (const auto* graph = plan_.dependencies->bind_cancellation(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(cancellation_charged_ ? graph->target().il_size : graph->bytes());
                        cancellation_charged_ = true;
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && !ins.constraint && !ins.tail &&
                    ins.op == 0x6f && LinkedCancellation::dispose_interface_candidate(binding)) {
                    if (const auto* graph = plan_.dependencies->bind_cancellation_dispose(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(cancellation_charged_ ? graph->target().il_size : graph->bytes());
                        cancellation_charged_ = true;
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedConvertHex::candidate(binding)) {
                    if (ins.constraint || ins.tail || ins.op != 0x28)
                        fail(current_, il_, 5, "invalid convert hex call");
                    if (const auto* graph = plan_.dependencies->bind_convert_hex(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedStringEdit::candidate(binding)) {
                    if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f))
                        fail(current_, il_, 5, "invalid string edit call");
                    if (const auto* graph = plan_.dependencies->bind_string_edit(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedStringOps::candidate(binding)) {
                    if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f))
                        fail(current_, il_, 5, "invalid string op call");
                    if (const auto* graph = plan_.dependencies->bind_string_ops(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedConvertBase64::candidate(binding)) {
                    if (ins.constraint || ins.tail || ins.op != 0x28)
                        fail(current_, il_, 5, "invalid convert base64 call");
                    if (const auto* graph = plan_.dependencies->bind_convert_base64(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->size_bytes());
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedMathHelpers::candidate(binding)) {
                    if (ins.constraint || ins.tail || ins.op != 0x28)
                        fail(current_, il_, 5, "invalid Math helper call");
                    if (const auto* graph = plan_.dependencies->bind_math_helpers(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        if (!math_helpers_charged_) {
                            charge_external(graph->program_bytes());
                            math_helpers_charged_ = true;
                        }
                    }
                }
                if (plan_.dependencies && binding.builtin == Builtin::StringToString)
                    object_text_slots_.insert(token);
                if (plan_.dependencies &&
                    (binding.builtin == Builtin::StringToString ||
                     binding.builtin == Builtin::ObjectEquals ||
                     binding.builtin == Builtin::DelegateHashCode))
                    object_version_slots_.insert(token);
                if (!plan_.calls.count(token)) attach_list_cursor(ins, binding);
                const bool view = LinkedBuilderAppend::reads_view(binding);
                const bool cursor = binding.builtin == Builtin::Builder &&
                    binding.id >= static_cast<uint32_t>(ChunkOp::Create) &&
                    binding.id <= static_cast<uint32_t>(ChunkOp::Current);
                if (plan_.dependencies && (cursor || view) && !plan_.calls.count(token) &&
                    !ins.constraint && !ins.tail && (ins.op == 0x28 || ins.op == 0x6f)) {
                    const auto* graph = view ? plan_.dependencies->bind_char_view(module_, token, binding) :
                                               plan_.dependencies->bind_builder_cursor(module_, token, binding);
                    if (graph) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                    }
                }
                if (plan_.dependencies && LinkedValueAwaiter::candidate(binding) &&
                    (ins.op == 0x28 || (ins.op == 0x73 && binding.builtin == Builtin::TaskValueCtor)) &&
                    !ins.constraint && !ins.tail) {
                    if (const auto* graph = plan_.dependencies->bind_value_awaiter(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(graph->bytes());
                        binding.builtin = Builtin::LinkedValueAwaiter;
                        binding.id = 0;
                    }
                }
                attach_dictionary_cursor(binding);
                if (LinkedSemaphoreSlim::candidate(binding)) attach_semaphore_slim(token, binding);
                if (DictionaryLookup::entry(binding) != DictionaryLookup::Size) attach_dictionary_lookup();
                if (DictionaryMutation::entry(binding) != DictionaryMutation::Size) attach_dictionary_mutation();
                if (LinkedHashSet::entry(binding) != LinkedHashSet::Size)
                    attach_hash_set(LinkedHashSet::is_string_call(binding));
                if (plan_.dependencies && !plan_.calls.count(token) && LinkedEncodingWide::candidate(binding)) {
                    if (ins.constraint || ins.tail || (ins.op != 0x28 && ins.op != 0x6f))
                        fail(current_, il_, 5, "invalid wide encoding call");
                    if (const auto* graph = plan_.dependencies->bind_encoding_wide(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() +
                            plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        if (!encoding_wide_charged_) {
                            charge_external(graph->bytes());
                            encoding_wide_charged_ = true;
                        }
                    }
                }
                if (binding.builtin == Builtin::LinqArray && linq_setops::operation(binding.id)) {
                    // These interface members can also be implemented by SortedSet<string>
                    // or its reverse iterator without a reference to System.Linq.
                    const auto action = linq_setops::action(binding.id);
                    const bool shared = binding.signature.instance &&
                        linq_setops::elem_code(binding.id) == linq_setops::Elem::String &&
                        (action == linq_setops::Action::GetEnumerator || action == linq_setops::Action::GetCurrent);
                    // A bare member-name view has its own narrow projection.
                    // Ordinary sequences still require a graph at verification.
                    attach_linq_setops(!shared && !linq_setops::name_consumer(binding));
                } else if (linq_setops::is_int_combinator(binding))
                    attach_linq_setops(false);
                const bool format = ins.op == 0x28 && integer_try_format::candidate(binding);
                if (plan_.dependencies && (binding.builtin == Builtin::Interpolated || format ||
                                           enum_format_member(binding)) &&
                    !plan_.calls.count(token) && !ins.constraint && !ins.tail &&
                    (ins.op == 0x28 || ins.op == 0x6f ||
                     (ins.op == 0x73 && (binding.owner.kind == Kind::WriteHandler ||
                                         binding.owner.kind == Kind::Interpolated)))) {
                    if (const auto bytes = plan_.dependencies->bind_interpolation(module_, token, binding)) {
                        if (format) integer_try_format::close(binding);
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (plan_.dependencies && LinkedTimeSpanText::candidate(binding) &&
                    !plan_.calls.count(token) && !ins.constraint && !ins.tail && ins.op == 0x28) {
                    if (const auto bytes = plan_.dependencies->bind_timespan_text(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (plan_.dependencies && !plan_.calls.count(token) && !ins.constraint && !ins.tail &&
                    ins.op == 0x28 && LinkedTimeFormat::candidate(binding)) {
                    if (const auto bytes = plan_.dependencies->bind_time_format(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (plan_.dependencies && date_only_format_call(binding) &&
                    !plan_.calls.count(token) && !ins.constraint && !ins.tail && ins.op == 0x28) {
                    if (const auto bytes = plan_.dependencies->bind_date_format(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(bytes);
                    }
                }
                if (plan_.dependencies && binding.builtin == Builtin::LinqArray && ins.op == 0x28 &&
                    !ins.constraint && !ins.tail) {
                    if (const auto* graph = plan_.dependencies->bind_linq_extra(module_, token, binding)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        charge_external(graph->bytes());
                        ++add_sites_;
                        if (graph->uses_statics()) plan_.reference_statics = true;
                        if (!enumeration_sources_ && graph->entry_kind() != LinkedLinqExtra::Entry::ReverseArray) {
                            enumeration_sources_ = true;
                            for (const auto owner : allocated_) prepare_enumeration(owner);
                        }
                        if (!reverse_sources_ && graph->entry_kind() == LinkedLinqExtra::Entry::ReverseEnumerable) {
                            reverse_sources_ = true;
                            for (const auto owner : allocated_) prepare_reverse_source(owner);
                        }
                    }
                }
                if (plan_.dependencies && (local_cursor::consumer(binding) || local_cursor::producer(binding)) &&
                    ins.op == 0x28 &&
                    (token >> 24 == 10 || token >> 24 == 43) &&
                    !ins.constraint && !ins.tail && !plan_.sequences.count(token)) {
                    if (auto graph = plan_.dependencies->bind_sequence(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() + add_sites_ >= 128)
                            fail(current_, il_, 7, "external call limit");
                        charge_external(graph->bytes());
                        // Projections and exception resources read framework statics.
                        // Keep their initialization across entry methods.
                        if (graph->uses_statics()) plan_.reference_statics = true;
                        plan_.sequences.emplace(token, std::move(graph));
                    }
                }
                attach_encoding_utf32(ins, binding);
                if (plan_.dependencies && !plan_.calls.count(token) &&
                    binding.builtin == Builtin::IoRecord &&
                    (binding.owner == io_record::reader || binding.owner == io_record::writer) &&
                    !ins.constraint && !ins.tail && (ins.op == 0x28 || ins.op == 0x6f)) {
                    if (const auto* st = plan_.dependencies->bind_stream_text(module_, token)) {
                        if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                            add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                        ++add_sites_;
                        charge_external(st->bytes());
                    }
                }
                plan_.calls.emplace(token, std::move(binding));
            } catch (const ir::Error& error) {
                if (error.image) throw;
                fail(current_, il_, error.status, error.reason);
            } catch (const metadata::ParseError& e) {
                fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
            }
        }
        if (plan_.external.count(token) || plan_.linked_calls.count(token)) return;
        const auto& bound = plan_.calls.at(token);
        if (bound.builtin == Builtin::LinkedRecord || bound.builtin == Builtin::LinkedStopwatch ||
            bound.builtin == Builtin::LinkedRandom || bound.builtin == Builtin::LinkedEnvironment ||
            bound.builtin == Builtin::LinkedBinaryIO || bound.builtin == Builtin::LinkedOs ||
            bound.builtin == Builtin::LinkedStreamText ||
            bound.builtin == Builtin::LinkedRuntimeInfo) return;
        if (plan_.sequences.count(token) && local_cursor::producer(bound) &&
            local_cursor::slice_producer(bound.id) && !slice_sources_) {
            slice_sources_ = true;
            for (const auto owner : allocated_) prepare_slice_source(owner);
        }
        if (bound.builtin == Builtin::LinkedVersion) {
            const auto* ver = plan_.dependencies ? plan_.dependencies->version(module_.image, token) : nullptr;
            if (!ver) fail(current_, il_, 5, "missing linked version");
            if (ver->constructs() && ins.op != 0x73) fail(current_, il_, 5, "constructor requires newobj");
            if (!ver->constructs() && ins.op == 0x73) fail(current_, il_, 3, "newobj requires a constructor");
            return;
        }
        if (linq_setops_attached_ && bound.builtin == Builtin::LinqArray &&
            (linq_setops::operation(bound.id) || linq_setops::is_int_combinator(bound))) {
            if (!string_cursors_) {
                string_cursors_ = true;
                for (const auto owner : allocated_)
                    prepare_cursor_slots(owner, linq_setops::resolve_string_cursor(module_, owner));
            }
            if (cursor_consumers_.insert(8).second) {
                for (const auto owner : allocated_) prepare_cursor(owner, 8);
            }
        }
        if (plan_.sequences.count(token) && local_cursor::consumer(bound) &&
            bound.signature.parameters.front().kind != Kind::QueryNumbers) {
            if (local_cursor::element_terminal(bound.id) && !element_collections_) {
                element_collections_ = true;
                for (const auto owner : allocated_) prepare_element_collection(owner);
            }
            if (local_cursor::single_value(bound.id) && !list_sources_) {
                list_sources_ = true;
                for (const auto owner : allocated_) prepare_list_source(owner);
            }
            if (local_cursor::contains_terminal(bound.id)) {
                if (!contains_sources_) {
                    contains_sources_ = true;
                    for (const auto owner : allocated_) prepare_contains_source(owner);
                }
            } else if (local_cursor::count_terminal(bound.id)) {
                if (!count_sources_) {
                    count_sources_ = true;
                    for (const auto owner : allocated_) prepare_count_source(owner);
                }
            } else if (local_cursor::enumeration_terminal(bound.id) ||
                       local_cursor::single_value(bound.id) ||
                       local_cursor::single_predicate(bound.id)) {
                if (!enumeration_sources_) {
                    enumeration_sources_ = true;
                    for (const auto owner : allocated_) prepare_enumeration(owner);
                }
            } else {
                const auto tag = local_cursor::source_tag(bound);
                if (cursor_consumers_.insert(tag).second) {
                    for (const auto owner : allocated_) prepare_cursor(owner, tag);
                }
            }
        }
        if (bound.builtin == Builtin::IoRecord && bound.owner == io_record::resources::manager) resources_ = true;
        if (bound.builtin == Builtin::DelegateCtor) prepare_delegate(bound.owner);
        if (bound.owner.kind == Kind::Attribute && !plan_.validation_rules.count(bound.owner.token)) {
            const auto rule = annotations::rule(module_, bound.owner);
            if (rule != annotations::Rule::Unknown)
                plan_.validation_rules.emplace(bound.owner.token, static_cast<uint32_t>(rule));
        }
        if (context_name_probe(bound) && !plan_.overrides.count(context_load_slot)) {
            auto targets = context_load_targets(module_);
            // The complete slot map identifies inherited and hidden slots.
            // Only constructed receivers make an override body reachable.
            for (const auto& target : targets) {
                if (constructed_.count(target.first)) enqueue(target.second);
            }
            plan_.overrides.emplace(context_load_slot, std::move(targets));
        }
        if (bound.builtin == Builtin::TraceDispatch) {
            plan_.reference_statics = true;
            const auto direct = direct_listener(bound.id);
            if ((bound.id == static_cast<uint32_t>(ExceptionOp::TraceAdd) || direct) && !plan_.overrides.count(token)) {
                auto targets = trace_listener_targets(module_, direct);
                for (const auto& target : targets) enqueue(target.second);
                plan_.overrides.emplace(token, std::move(targets));
            }
        }
        // A value receiver uses its own managed address. Keep the original
        // MemberRef available for class calls in this same method.
        if (ins.constraint && ins.op == 0x6f && !ins.tail && bound.builtin == Builtin::Observer &&
            bound.owner == subscription && ((ins.constraint >> 24) == 2 || (ins.constraint >> 24) == 27)) {
            constrained_instance(ins);
            return;
        }
        if (bound.builtin == Builtin::Observer || async_dispose_slot(bound)) {
            if (ins.op != 0x6f || ins.constraint) fail(current_, il_, 5, "unsupported observer dispatch");
            if (bound.builtin == Builtin::Observer && bound.owner == subscription && plan_.dependencies) {
                size_t dispose_bytes = 0;
                if (plan_.dependencies->bind_binary_io_dispose(module_, token, dispose_bytes) && dispose_bytes)
                    charge_external(dispose_bytes);
                dispose_bytes = 0;
                if (plan_.dependencies->bind_stream_text_dispose(module_, token, dispose_bytes) && dispose_bytes)
                    charge_external(dispose_bytes);
            }
            if ((bound.builtin == Builtin::Observer || async_disposals_) && !plan_.overrides.count(token)) {
                auto targets = observer_targets(module_, bound);
                for (const auto& target : targets) enqueue(target.second);
                plan_.overrides.emplace(token, std::move(targets));
            }
        }
        switch (bound.builtin) {
        case Builtin::RuntimeHelper:
            if (!requests_initializer_ &&
                bound.id == static_cast<uint32_t>(RuntimeHelperOp::RunClassConstructor)) {
                requests_initializer_ = true;
                for (const auto target : type_handles_) initialize(target);
                for (const auto& handle : pending_handles_) prepare_initializer(handle.first, handle.second);
                pending_handles_.clear();
            }
            break;
        case Builtin::ExceptionExtra:
            if (bound.id == static_cast<uint32_t>(ExceptionOp::SetUnhandled) ||
                bound.id == static_cast<uint32_t>(ExceptionOp::RaiseUnhandled)) {
                plan_.reference_statics = true;
            }
            break;
        case Builtin::EnumOperation:
            if (enum_type(module_, bound.owner.token)) prepare_enum(module_, plan_, bound.owner.token);
            break;
        case Builtin::FieldRawConstant: case Builtin::FieldDetails:
        case Builtin::TypeGetField: case Builtin::MakeTypedReference:
            needs_fields_ = true;
            break;
        case Builtin::SyncPrimitive:
            // Locked LazyInitializer overloads may borrow the same monitor.
            if (bound.id >= static_cast<uint32_t>(sync_primitive::Op::EnsureLocked) &&
                bound.id <= static_cast<uint32_t>(sync_primitive::Op::EnsureFlagFactory))
                plan_.reference_statics = true;
            break;
        case Builtin::Atomic: {
            // A lock on an interned string or Thread.CurrentThread can be
            // observed again without accessing any reference static field.
            const auto op = static_cast<AtomicOp>(bound.id & 0xffu);
            if (op >= AtomicOp::Enter && op <= AtomicOp::Wait) {
                plan_.reference_statics = true;
            } else {
                const auto tag = bound.id >> 8;
                if (tag == 0x0e || tag == 0x1c) plan_.reference_statics = true;
                if (!ins.constraint && !ins.tail)
                    attach_interlocked(token, bound);
            }
            break;
        }
        case Builtin::MemoryStatistics:
        case Builtin::RootOperation:
        case Builtin::GCMaxGeneration: case Builtin::GCGetGeneration: case Builtin::GCCollectionCount:
        case Builtin::InteropWrapper:
        case Builtin::Uri: case Builtin::UriCtor: case Builtin::IPAddressCtor: case Builtin::AppDomainCtor:
        case Builtin::DateValue:
        case Builtin::TraceValue:
        case Builtin::Geometry:
        case Builtin::InteropMethod:
        case Builtin::ColorValue:
        case Builtin::GuidValue:
        case Builtin::TimeValue: case Builtin::AppDomain: case Builtin::GCCollect: case Builtin::GCWaitForPendingFinalizers:
        case Builtin::GCSuppressFinalize: case Builtin::GCReRegisterForFinalize: case Builtin::GCKeepAlive:
        case Builtin::AssemblyContextCtor: case Builtin::AssemblyContext:
        case Builtin::ArrayCallback: case Builtin::StringEmpty: case Builtin::Segment:
        case Builtin::LinkedArraySegment:
            plan_.reference_statics = true;
            break;
        default: break;
        }
        if (bound.builtin == Builtin::ExceptionCtor) {
            if (ins.op != 0x73) fail(current_, il_, 5, "exception constructor requires newobj");
            add_exception(bound.owner.token);
        }
        if (bound.builtin == Builtin::ExceptionExtra && bound.owner.kind == Kind::Exception && bound.owner.token) {
            add_exception(bound.owner.token);
        }
        if (is_aggregate_call(bound, plan_.exceptions, plan_.exception_bases)) {
            verify_aggregate_core();
        }
        const bool encoding_ctor = bound.builtin == Builtin::TextCodec &&
                                   !(ins.op == 0x28 && bound.owner == Type{Kind::Encoding} &&
                                     encoding_member_base(module_, bound.method)) &&
                                   (bound.owner == Type{Kind::Encoding} || bound.owner == Type{Kind::UnicodeRange} ||
                                    bound.id == static_cast<uint32_t>(CodecStreamOp::ConstructBuffer) ||
                                    bound.owner == Type{Kind::EncoderFallback} || bound.owner == Type{Kind::DecoderFallback}) &&
                                   bound.signature.result.kind == Kind::Void;
        const bool new_only = rectangular_ctor(bound) ||
                              encoding_ctor || bound.builtin == Builtin::AsyncSourceCtor ||
            (bound.builtin == Builtin::HandleLifetime && bound.id == static_cast<uint32_t>(HandleOp::Wrap)) ||
            (bound.builtin == Builtin::TaskValue && bound.id == static_cast<uint32_t>(TaskOp::WorkCtor)) ||
            bound.builtin == Builtin::UriBuilderCtor || bound.builtin == Builtin::UriCtor ||
            (bound.builtin == Builtin::GlobalText && bound.id == 0) ||
            (bound.builtin == Builtin::WebCodec && bound.id == 0) ||
            io_record::record_constructor(bound) ||
            (bound.builtin == Builtin::BufferOwner && bound.id == 0) ||
            (bound.builtin == Builtin::RegexMember && bound.id == 0) ||
            (bound.builtin == Builtin::JsonNode && bound.id == 0) ||
            (bound.builtin == Builtin::JsonWriter && bound.id == 0) ||
            (bound.builtin == Builtin::LinkedJsonWriter && bound.id == 1) ||
            (bound.builtin == Builtin::CalendarInstance && bound.id == 0) ||
            (bound.builtin == Builtin::Claims && bound.id == 0) ||
            (bound.builtin == Builtin::Ambient && bound.id == 0) ||
            (bound.builtin == Builtin::DesignService && bound.id == 0) ||
            (bound.builtin == Builtin::Validation && bound.id == 0) ||
            (bound.builtin == Builtin::RuleData && bound.id == 0) ||
            (bound.builtin == Builtin::CertificateData && bound.id == 0) ||
            (bound.builtin == Builtin::SyncPrimitive && sync_primitive::constructor(bound.id)) ||
            (bound.builtin == Builtin::XmlSettings && bound.id == 0) ||
            (bound.builtin == Builtin::SqlBuffer && bound.id == 0) ||
            (symbols::ctor(bound) && (bound.owner == symbols::builder || bound.owner == symbols::stream_reader)) ||
            (bound.builtin == Builtin::MaskedText && bound.id == 0) ||
            (bound.builtin == Builtin::TypeConverter && bound.id == 0) ||
            (bound.builtin == Builtin::DataContainer && bound.id == 0) ||
            (bound.builtin == Builtin::DbCommon && bound.id == 0) ||
            (bound.builtin == Builtin::VbCollection && bound.id == 0) ||
            (bound.builtin == Builtin::Command && bound.id == 0) ||
            wrapper::constructor(bound) ||
            (bound.builtin == Builtin::ProcessStart && bound.id == 0) ||
            bound.builtin == Builtin::IPAddressCtor || bound.builtin == Builtin::AppDomainCtor ||
            bound.builtin == Builtin::EventArgsCtor || bound.builtin == Builtin::StrongBoxCtor ||
            root_bind::reference_ctor(bound) ||
            bound.builtin == Builtin::ComponentEventCtor ||
            bound.builtin == Builtin::AssemblyContextCtor ||
            bound.builtin == Builtin::DynamicCtor || bound.builtin == Builtin::StringExtraCtor ||
            bound.builtin == Builtin::ExceptionEventCtor ||
            (bound.builtin == Builtin::LinkedSortedSet && bound.signature.instance &&
             (bound.method >> 24) == 0x0a &&
             module_.tables.string(module_.tables.get(10, bound.method & 0xffffffu, 1)) == ".ctor");
        if (new_only && ins.op != 0x73 && !(ins.op == 0x28 && named_context_constructor(bound)))
            fail(current_, il_, 5, "constructor requires newobj");
        if (ins.op == 0x73 && !new_only && bound.builtin != Builtin::DelegateCtor &&
            !(bound.builtin == Builtin::ExceptionExtra && bound.owner.kind == Kind::CancelToken) &&
            !(bound.builtin == Builtin::GCCollect && bound.owner.kind == Kind::GCHandle && bound.owner.token &&
              bound.id <= static_cast<uint32_t>(array_handle::Op::AllocateWeak)) &&
            !(bound.builtin == Builtin::SyncPrimitive && bound.owner.kind == Kind::SpinValue &&
              bound.id == static_cast<uint32_t>(sync_primitive::Op::SpinCtor)) &&
            bound.builtin != Builtin::MemoryView && bound.builtin != Builtin::Nullable &&
            !(bound.builtin == Builtin::LinkedNullable && bound.signature.instance &&
              bound.signature.result == Type{} && bound.signature.parameters.size() == 1) &&
            !(bound.builtin == Builtin::LinkedKeyValuePair && bound.signature.instance &&
              bound.signature.result == Type{} && bound.signature.parameters.size() == 2) &&
            !(bound.builtin == Builtin::LinkedArraySegment && bound.signature.instance &&
              bound.signature.result == Type{} &&
              (bound.signature.parameters.size() == 1 || bound.signature.parameters.size() == 3)) &&
            !(bound.builtin == Builtin::LinkedLinkedList &&
              LinkedLinkedList::is_constructor(static_cast<LinkedLinkedList::Target>(bound.id))) &&
            !(bound.builtin == Builtin::LinkedLazy && bound.signature.instance &&
              bound.signature.result == Type{}) &&
            !(bound.builtin == Builtin::LinkedMemoryOps && bound.signature.instance &&
              bound.signature.result == Type{}) &&
            bound.builtin != Builtin::TaskValueCtor && bound.builtin != Builtin::IntList &&
            bound.builtin != Builtin::BitCollections &&
            bound.builtin != Builtin::IntMap &&
            bound.builtin != Builtin::LegacyList &&
            bound.builtin != Builtin::LegacyMap &&
            bound.builtin != Builtin::DelegateBaseCtor &&
            !(bound.builtin == Builtin::TimeValue && time_constructor(bound)) &&
            !(bound.builtin == Builtin::Complex && complex_number::constructor(bound)) &&
            !(bound.builtin == Builtin::RootOperation && bound.owner == root_bind::dependent &&
              bound.id == static_cast<uint32_t>(root_bind::Op::NewDependent)) &&
            !(bound.builtin == Builtin::TraceValue && trace_value::constructor(bound)) &&
            !(bound.builtin == Builtin::SingleBuffer && bound.signature.instance &&
              (bound.method >> 24) == 0x0a && module_.tables.string(module_.tables.get(
                  10, bound.method & 0xffffffu, 1)) == ".ctor") &&
            !((bound.builtin == Builtin::BigInteger || bound.builtin == Builtin::LinkedBigInteger) &&
              big_integer::constructor(bound)) &&
            !(bound.builtin == Builtin::Geometry && geometry_ctor(bound)) &&
            !(bound.builtin == Builtin::ByteSequence && bound.id == 0 && bound.signature.instance) &&
            !(bound.builtin == Builtin::InteropMethod && interop_record::constructor(bound)) &&
            !symbols::ctor(bound) &&
            !metadata_handle::constructor(bound) &&
            !(bound.builtin == Builtin::VectorOp && bound.signature.instance &&
              bound.owner.kind == Kind::IsaValue && bound.signature.result.kind == Kind::Void) &&
            !(bound.builtin == Builtin::Utf8Text && bound.id == utf8_text::Construct) &&
            !(bound.builtin == Builtin::GuidValue && guid_constructor(bound)) &&
            !(bound.builtin == Builtin::Uri && bound.owner == Type{Kind::IPNetwork} &&
              bound.signature.instance && bound.signature.result.kind == Kind::Void) &&
            !sql::constructor(bound) &&
            !(bound.builtin == Builtin::JsonReader && json_scan::constructor(bound)) &&
            !(bound.builtin == Builtin::JsonNode && bound.owner == json_tree::optional &&
              bound.id == static_cast<uint32_t>(json_tree::Op::Wrap)) &&
            !(bound.builtin == Builtin::DateValue && date_constructor(bound)) &&
            !(bound.builtin == Builtin::Decimal && decimal_constructor(bound)) &&
            !(bound.builtin == Builtin::LinqArray && bound.id == queryable::construct) &&
            nfloat_operation(bound) != NFloatOp::Construct &&
            bound.builtin != Builtin::Interpolated && bound.builtin != Builtin::CharSpan &&
            bound.builtin != Builtin::ReferenceSpan && bound.builtin != Builtin::VarArgs &&
            bound.builtin != Builtin::SpanArrayCtor && bound.builtin != Builtin::SpanPointerCtor &&
            !(bound.builtin == Builtin::TaskSpan && bound.signature.instance &&
              bound.id == static_cast<uint32_t>(TaskSpanOp::Convert)) &&
            bound.builtin != Builtin::RvaSpanCtor &&
            !(bound.builtin == Builtin::LinkedValueAwaiter && bound.signature.result == Type{} &&
              bound.signature.parameters.size() == 1 && async_result_value(bound.owner) &&
              bound.signature.parameters.front() == async_scalar(bound.owner)->payload) &&
            bound.builtin != Builtin::ObjectCtor && bound.builtin != Builtin::StringRepeatCtor &&
            bound.builtin != Builtin::AttributeCtor && bound.builtin != Builtin::TupleCtor &&
            !(bound.builtin == Builtin::TaskValue && bound.owner.kind == Kind::TaskService &&
              (bound.id == static_cast<uint32_t>(TaskOp::FactoryCtor) ||
               bound.id == static_cast<uint32_t>(TaskOp::PairCtor) ||
               bound.id == static_cast<uint32_t>(TaskOp::EventCtor))) &&
            bound.builtin != Builtin::Builder && bound.builtin != Builtin::ValueTuple &&
            bound.builtin != Builtin::Rune && bound.builtin != Builtin::Segment &&
            !(bound.builtin == Builtin::SpanOperation &&
              (bound.owner.kind == Kind::IndexValue || bound.owner.kind == Kind::RangeValue)) &&
            bound.builtin != Builtin::NativeIntegerCtor && bound.builtin != Builtin::ExceptionCtor &&
            bound.builtin != Builtin::LinkedPriorityQueue) {
            if (bound.builtin != Builtin::None || (bound.method >> 24) != 6 ||
                module_.image.methods[(bound.method & 0xffffffu) - 1].name != ".ctor") {
                fail(current_, il_, 3, "newobj requires a constructor");
            }
            if (bound.owner.kind != Kind::Struct) {
                if (!allowed_instance(module_, bound.owner.token)) {
                    fail(current_, il_, 5, "unsupported instance layout");
                }
                finalizer(bound.owner.token);
                if (constructed_.insert(bound.owner.token).second) {
                    for (const auto& slot : order_slots_) prepare_order(slot.first, slot.second, bound.owner.token);
                    const auto slots = plan_.overrides.find(context_load_slot);
                    if (slots != plan_.overrides.end()) {
                        const auto slot = slots->second.find(bound.owner.token);
                        if (slot != slots->second.end()) enqueue(slot->second);
                    }
                }
                auto type = bound.owner.token;
                while ((type >> 24) == 2 && allocated_.insert(type).second) {
                    if (element_collections_) prepare_element_collection(type);
                    if (list_sources_) prepare_list_source(type);
                    if (count_sources_) prepare_count_source(type);
                    if (contains_sources_) prepare_contains_source(type);
                    if (slice_sources_) prepare_slice_source(type);
                    if (enumeration_sources_) prepare_enumeration(type);
                    if (reverse_sources_) prepare_reverse_source(type);
                    if (string_cursors_) prepare_cursor_slots(type, linq_setops::resolve_string_cursor(module_, type));
                    for (const auto tag : cursor_consumers_) prepare_cursor(type, tag);
                    for (const auto target : memory_manager_targets(module_, type)) enqueue(target);
                    if (io_record::stream_base(module_, module_.classes.at(type).base)) {
                        try {
                            for (const auto target : io_record::stream_override_targets(module_, type))
                                enqueue(target);
                            if (plan_.dependencies) {
                                if (const auto* bs = plan_.dependencies->ensure_buffered_stream_graph(module_))
                                    charge_buffered_stream(*bs);
                            }
                        } catch (const metadata::ParseError& e) {
                            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                        }
                    }
                    for (const auto target : format_overrides(module_, type)) enqueue(target);
                    if (dynamic_binder_base(module_, module_.classes.at(type).base)) {
                        // DLR dispatch reaches an override without a direct IL
                        // call. Include the checked local body in this plan.
                        const auto rid = type & 0xffffffu;
                        const auto end = rid == module_.tables.count(2)
                            ? module_.tables.count(6) + 1 : module_.tables.get(2, rid + 1, 5);
                        for (auto row = module_.tables.get(2, rid, 5); row < end; ++row) {
                            const auto& candidate = module_.image.methods.at(row - 1);
                            if (!(candidate.flags & 0x40)) continue;
                            if (!dynamic_override(module_, candidate.token, module_.signature(candidate.token)))
                                fail(current_, il_, 5, "unsupported binder override");
                            enqueue(candidate.token);
                        }
                    }
                    type = module_.classes.at(type).base;
                }
            }
        }
        if (bound.builtin == Builtin::None) {
            const bool indirect = ins.op == 0x6f || ins.op == 0xfe07;
            const auto& method = module_.image.methods.at((bound.method & 0xffffffu) - 1);
            if (ins.constraint) {
                const auto type = closed_type(module_, ins.constraint, arguments(), declaring_arguments());
                if ((type.kind != Kind::Struct && type.kind != Kind::Object) || (type.token >> 24) != 2) {
                    fail(current_, il_, 5, "unsupported constrained type");
                }
                ins.constraint = type.token;
                plan_.types[ins.constraint] = type;
                ins.implementation = constrained_target(module_, bound.method, type.token);
                if (!dispatch_fault(ins.implementation)) {
                    enqueue(ins.implementation);
                }
                return;
            }
            if (indirect && !plan_.overrides.count(token)) {
                if (imports_ && token == bound.method && imports_->local_virtual(plan_, token)) return;
                auto targets = virtual_targets(module_, bound.method);
                if (module_.classes.at(module_.owners.at(bound.method)).is_interface) {
                    targets.merge(boxed_targets(module_, bound.method));
                }
                for (const auto& pair : targets) {
                    if (!dispatch_fault(pair.second)) {
                        enqueue(pair.second);
                    }
                }
                plan_.overrides.emplace(token, std::move(targets));
            }
            if (indirect && !plan_.overrides.at(token).empty()) {
                return;
            }
            if (!(method.flags & 0x0400u)) {
                enqueue(bound.method);
            } else if (!indirect) {
                fail(current_, il_, 3, "direct call to abstract method");
            }
        }
    }

    void prepare_delegate_slots(uint32_t method) {
        if (plan_.overrides.count(method)) return;
        const auto& owner = module_.classes.at(module_.owners.at(method));
        if (owner.generic || owner.value_type || owner.delegate) return;
        if (imports_ && imports_->local_virtual(plan_, method)) return;
        auto targets = virtual_targets(module_, method);
        // The same token can also appear in a later callvirt. Preserve
        // that instruction's complete dispatch table in a shared plan.
        if (owner.is_interface) targets.merge(boxed_targets(module_, method));
        for (const auto& target : targets) {
            if (!dispatch_fault(target.second)) enqueue(target.second);
        }
        plan_.overrides.emplace(method, std::move(targets));
    }

    void prepare_open_delegates(const Function& fn, const std::vector<uint32_t>& addresses) {
        // A raw instance pointer can enter a delegate only in its own
        // function. Closed constructors bind this now and need no dispatch
        // table. Open forms have an additional receiver in Invoke.
        std::set<size_t> arities;
        for (const auto& ins : fn.code) {
            if (ins.op != 0x73) continue;
            const auto ctor = plan_.calls.find(ins.operand);
            if (ctor == plan_.calls.end() || ctor->second.builtin != Builtin::DelegateCtor) continue;
            const auto& params = plan_.delegate_signatures.at(ctor->second.owner.token).parameters;
            if (!params.empty() && params.front().kind == Kind::Object && (params.front().token >> 24) == 2) {
                arities.insert(params.size() - 1);
            }
        }
        for (const auto method : addresses) {
            if (plan_.overrides.count(method)) continue;
            const auto& target = module_.image.methods.at((method & 0xffffffu) - 1);
            if (rebind_delegates_ || arities.count(target.parameter_count)) {
                prepare_delegate_slots(method);
            } else {
                deferred_virtuals_.push_back(method);
            }
        }
    }

    void prepare_reflected_target(const Function& fn, size_t pc, uint32_t flags,
                                  const LinkedTypeQuery* factory = nullptr, size_t invoke_arity = 0) {
        // A MethodInfo from typeof(T).GetMethod("M") has no ldftn edge.
        // Only use the literal as a planning hint. The actual method identity
        // and the closed first argument are still checked at invocation.
        const auto& code = fn.code;
        if (factory || invoke_arity) {
            // Trace only straight-line stack effects. Account for a nested
            // factory or the target and argument array above this MethodInfo.
            size_t above = factory ? (factory->generic_factory() ? 0u : 1u) +
                                     (factory->takes_target() ? 1u : 0u) : invoke_arity;
            const auto start = pc;
            while (pc) {
                if (start - pc >= 64) return;
                const auto& prior = code[pc - 1];
                const auto op = prior.op;
                if ((op >= 0x0a && op <= 0x0d) || op == 0x13 || op == 0xfe0e || op == 0x26) {
                    ++above;
                } else if (op == 0x25) {
                    if (above) --above;
                } else if (invoke_arity && op == 0xa2) {
                    above += 3; // stelem.ref consumes the vector, index and boxed value.
                } else if (invoke_arity && above && (op == 0x8c || op == 0x8d)) {
                    // box and newarr each replace one stack value.
                } else if (above && op >= 0x58 && op <= 0x64) {
                    // Binary arithmetic can feed the constructor of a target
                    // above the MethodInfo. Trace its two inputs, no evaluation.
                    ++above;
                } else if (op == 0x28 || op == 0x6f || op == 0x73) {
                    const auto call = plan_.calls.find(prior.operand);
                    if (call == plan_.calls.end()) return;
                    const auto& sig = call->second.signature;
                    if (op == 0x73 || sig.result != Type{}) {
                        if (!above) break;
                        --above;
                    }
                    above += sig.parameters.size() + (op != 0x73 && sig.instance);
                } else if ((op >= 2 && op <= 9) || op == 0x0e || op == 0x11 || op == 0xfe09 || op == 0xfe0c ||
                           (op >= 0x14 && op <= 0x23) || op == 0x72 || op == 0x7e || op == 0xd0) {
                    if (!above) break;
                    --above;
                } else return;
                --pc;
            }
            if (above) return;
        }
        if (flags & HasThrowFlag) {
            if (!pc || (code[pc - 1].op != 0x16 && code[pc - 1].op != 0x17)) return;
            --pc;
        }
        if (!pc) return;
        const auto& last = code[pc - 1];
        if ((last.op >= 0x06 && last.op <= 0x09) || last.op == 0x11 || last.op == 0xfe0c) {
            const auto slot = last.op <= 0x09 ? last.op - 0x06 : last.operand;
            while (--pc) {
                const auto& store = code[pc - 1];
                if ((store.op >= 0x0a && store.op <= 0x0d && store.op - 0x0a == slot) ||
                    ((store.op == 0x13 || store.op == 0xfe0e) && store.operand == slot)) {
                    --pc;
                    break;
                }
            }
        }
        if (pc < 4 || code[pc - 4].op != 0xd0 || code[pc - 3].op != 0x28 || code[pc - 2].op != 0x72 ||
            (code[pc - 1].op != 0x28 && code[pc - 1].op != 0x6f)) return;
        const auto owner = code[pc - 4].operand;
        if (plan_.calls.at(code[pc - 3].operand).builtin != Builtin::TypeGetTypeFromHandle) return;
        const auto& query = plan_.calls.at(code[pc - 1].operand);
        if (query.builtin != Builtin::ImageQuery || query.id != static_cast<uint32_t>(member_query::Op::One) ||
            !query.signature.instance || query.signature.result != member_query::method ||
            query.signature.parameters.size() != 1 || query.signature.parameters.front() != member_query::text) return;
        const auto& name = plan_.literals.at(code[pc - 2].operand);
        if ((factory || invoke_arity) && member_query::application_class(module_, owner)) {
            // Retry through InstanceImports even for static methods without
            // a constructor or an ldftn edge in the original caller.
            if (!imports_) fail(current_, il_, 5, "delegate factory requires imported methods");
            imports_->reflected_delegate(owner, name);
            return;
        }
        const auto type = module_.classes.find(owner);
        if ((owner >> 24) != 2 || type == module_.classes.end() || type->second.generic) return;
        const auto rid = owner & 0xffffffu;
        const auto end = rid == module_.tables.count(2)
            ? module_.tables.count(6) + 1 : module_.tables.get(2, rid + 1, 5);
        const Method* selected = nullptr;
        for (auto row = module_.tables.get(2, rid, 5); row < end; ++row) {
            const auto& method = module_.image.methods.at(row - 1);
            if ((method.flags & 7u) != 6 ||
                !std::equal(name.begin(), name.end(), method.name.begin(), method.name.end())) continue;
            if (selected) return; // Leave overload ambiguity to reflection.
            selected = &method;
        }
        if (!selected && (factory || invoke_arity)) {
            // A local class may inherit this member from an already projected
            // constructed class. Never skip a hiding local declaration.
            const auto parent = type->second.base;
            if ((parent & 0xff000000u) == imported_instance_tag && imports_)
                imports_->reflected_delegate(parent, name);
            else if ((parent >> 24) == 27 && member_query::application_class(module_, parent) && !imports_)
                fail(current_, il_, 5, "inherited factory requires imported methods");
        }
        if (invoke_arity || !selected || (selected->calling_convention & 0x10) || !selected->il_size) return;
        const auto count = selected->parameter_count;
        const bool instance = !(selected->flags & 0x10);
        if ((!instance && count && delegate_arities_.count(count - 1)) ||
            (factory && (delegate_arities_.count(count) || (instance && delegate_arities_.count(count + 1)))))
            enqueue(selected->token);
    }

    // Follow only local bases. GetMethod(string) exposes inherited public
    // instance members without FlattenHierarchy. Dynamic lookup still
    // resolves hiding, ambiguity and the reflected type at the call site.
    const Method* local_invocation_candidate(uint32_t token, const std::u16string& name) {
        for (uint32_t depth = 0; (token >> 24) == 2; ++depth) {
            if (depth > 512) fail(current_, il_, 7, "reflected base depth");
            const auto owner = module_.classes.find(token);
            if (owner == module_.classes.end() || owner->second.generic || owner->second.is_interface ||
                owner->second.value_type || owner->second.delegate) return nullptr;
            const auto rid = token & 0xffffffu;
            const auto end = rid == module_.tables.count(2) ? module_.tables.count(6) + 1 :
                module_.tables.get(2, rid + 1, 5);
            const Method* target = nullptr;
            for (auto r = module_.tables.get(2, rid, 5); r < end; ++r) {
                const auto& m = module_.image.methods.at(r - 1);
                if ((m.flags & 7u) != 6 || (depth && (m.flags & 16u)) ||
                    !std::equal(name.begin(), name.end(), m.name.begin(), m.name.end())) continue;
                if (target) return nullptr;
                target = &m;
            }
            if (target || owner->second.extends_object) return target;
            token = owner->second.base;
        }
        return nullptr;
    }

    void prepare_local_invocations(const Function& fn) {
        for (size_t pc = 3; pc < fn.code.size(); ++pc) {
            const auto& code = fn.code;
            if (code[pc - 3].op != 0xd0 || code[pc - 2].op != 0x28 || code[pc - 1].op != 0x72 ||
                (code[pc].op != 0x28 && code[pc].op != 0x6f) || code[pc - 3].operand >> 24 != 2) continue;
            const auto& query = plan_.calls.at(code[pc].operand);
            if (plan_.calls.at(code[pc - 2].operand).builtin != Builtin::TypeGetTypeFromHandle ||
                query.builtin != Builtin::ImageQuery || query.id != static_cast<uint32_t>(member_query::Op::One) ||
                query.signature.result != member_query::method || !query.signature.instance ||
                query.signature.parameters.size() != 1 || query.signature.parameters[0] != member_query::text) continue;
            const auto& name = plan_.literals.at(code[pc - 1].operand);
            const auto* target = local_invocation_candidate(code[pc - 3].operand, name);
            if (!target || (target->flags & 0x400u) || !target->il_size ||
                target->name == ".ctor" || target->parameter_count > 16) continue;
            const bool instance = !(target->flags & 0x10u);
            const uint8_t convention = instance ? 0x20 : 0;
            if (target->calling_convention != convention) continue;
            Shape shape(module_, {target->signature_offset, target->signature_size});
            if (!shape.take({convention, static_cast<uint8_t>(target->parameter_count)})) continue;
            if (!shape.take({8}) && (!instance || !(shape.take({1}) || shape.take({14}) || shape.take({28}))))
                continue;
            size_t i = 0;
            for (; i < target->parameter_count; ++i) {
                if (shape.take({8}) || shape.take({14}) || shape.take({28})) continue;
                if (!shape.take({17}) || (!shape.runtime("Decimal") && !shape.runtime("DateTime"))) break;
            }
            if (i != target->parameter_count || !shape.end()) continue;
            enqueue(target->token);
            if (instance && delegate_needs_dispatch(target->flags)) prepare_delegate_slots(target->token);
        }
    }

    void prepare_named_delegates(const Function& fn) {
        // The actual receiver may only be known at invocation time. Enqueue
        // candidate method bodies now so the whole graph is checked first.
        std::set<std::string> pending;
        std::string key;
        for (const auto& ins : fn.code) {
            if (ins.op != 0x72 || !delegate_name_key(plan_.literals.at(ins.operand), key)) continue;
            if (plan_.named_delegate_targets.try_emplace(key).second) pending.insert(key);
        }
        if (pending.empty()) return;
        for (const auto& method : module_.image.methods) {
            if (!delegate_name_key(method.name, key) || !pending.count(key)) continue;
            if (!method.il_size || (method.flags & 0x0400u) || (method.calling_convention & 0x10) ||
                method.name == ".ctor" || method.name == ".cctor") continue;
            const auto owner = module_.owners.at(method.token);
            const auto& info = module_.classes.at(owner);
            if (info.generic || info.delegate || info.is_interface || info.value_type) continue;
            if (!delegate_arities_.count(method.parameter_count)) {
                deferred_named_[method.parameter_count].emplace_back(key, method.token);
                continue;
            }
            enqueue(method.token);
            plan_.named_delegate_targets.at(key).push_back(method.token);
        }
    }

    void prepare_bytes(uint32_t token) {
        if (plan_.byte_data.count(token)) return;
        const auto owner = module_.owners.at(token);
        const auto& type = module_.classes.at(owner);
        if (type.generic || type.initializer) fail(current_, il_, 5, "unsupported RVA owner");
        auto bytes = metadata::read_byte_data(module_.pe, module_.tables, token);
        if (bytes.size() > data_remaining_) fail(current_, il_, 7, "static data budget");
        data_remaining_ -= bytes.size();
        plan_.byte_data.emplace(token, std::move(bytes));
    }

    void prepare_element_collection(uint32_t owner) {
        prepare_cursor_slots(owner, local_cursor::collection_slots(module_, owner));
    }

    void prepare_list_source(uint32_t owner) {
        prepare_cursor_slots(owner, local_cursor::list_slots(module_, owner));
    }

    void prepare_enumeration(uint32_t owner) {
        prepare_cursor_slots(owner, local_cursor::enumeration_slots(module_, owner));
    }

    void prepare_count_source(uint32_t owner) {
        if (local_cursor::range_interfaces(module_, owner)) prepare_enumeration(owner);
        else prepare_cursor_slots(owner, local_cursor::count_slots(module_, owner));
    }

    void prepare_contains_source(uint32_t owner) {
        prepare_cursor_slots(owner, local_cursor::contains_slots(module_, owner));
    }

    void prepare_reverse_source(uint32_t owner) {
        const auto token = LinkedLinqExtra::resolve_copy_to(module_, owner);
        if (!token) return;
        prepare_count_source(owner);
        const auto key = LinkedLinqExtra::copy_to_key_tag | (owner & 0xffffffu);
        if (plan_.overrides[key].emplace(0, token).first->second != token)
            fail(current_, il_, 3, "conflicting collection CopyTo slot");
        enqueue(token);
    }

    void prepare_slice_source(uint32_t owner) {
        prepare_cursor_slots(owner, local_cursor::slice_slots(module_, owner));
    }

    void prepare_cursor_slots(uint32_t owner, const local_cursor::Targets& targets) {
        if (targets.empty()) return;
        // Existing consumers can have requested the four ordinary slots
        // already. Count and Item must augment an identical dispatch table.
        auto& slots = plan_.overrides[owner];
        for (const auto& target : targets) {
            if (slots.emplace(target).first->second != target.second)
                fail(current_, il_, 3, "conflicting collection cursor slot");
            enqueue(target.second);
        }
    }

    void prepare_order(uint32_t token, Type receiver, uint32_t owner) {
        const auto method = order_implementation(module_, receiver, owner);
        if (!method) return;
        plan_.overrides.at(token).emplace(owner, method);
        enqueue(method);
    }

    void prepare_cursor(uint32_t owner, uint8_t tag) {
        prepare_cursor_slots(owner, local_cursor::resolve(module_, owner, tag));
    }

    void validate_enum_once(uint32_t token) {
        if (!enum_signatures_.insert(token).second) return;
        if (enum_type(module_, token)) prepare_enum(module_, plan_, token);
        else validate_enum_storage(module_, token);
    }

    Type enum_box_type(uint32_t token) {
        const auto* shape = enum_array_storage(module_, token);
        if (!shape) return {};
        validate_enum_once(token);
        // Full TypeDef tokens and literal TypeRefs have separate table tags.
        plan_.enum_underlying.emplace(token, shape->element_kind);
        return {shape->element_kind, token};
    }

    void prepare(Function& fn) {
        const auto& m = *fn.method;
        if (!m.il_size || (m.impl_flags & 0x27u) || (m.flags & 0x2400u)) {
            fail(current_, 0, 5, "unsupported typed method implementation");
        }
        if (uint64_t{m.max_stack} + m.local_count + m.parameter_count + 1 > 65536) {
            fail(current_, 0, 7, "typed register limit");
        }
        if (!arguments_.count(key_)) {
            // The slot declares IEnumerator<T>. Narrow its return to the
            // verified sealed iterator, including a collection's separate
            // enumerator, and check every reachable ret against that owner.
            const auto* slots = local_cursor::find(plan_, fn.owner);
            if (slots && slots->count(local_cursor::Open) && slots->at(local_cursor::Open) == current_) {
                const auto iterator = module_.owners.at(slots->at(local_cursor::Current));
                fn.signature = {{Kind::Object, iterator}, {}, true};
            } else {
                fn.signature = module_.signature(current_);
            }
            // Share the existing frame conversions for entry, starg and ret.
            // The instance receiver is not an explicit signature parameter.
            const auto prepare_slot = [&](Type type, size_t index) {
                if (local_enum_array(type) || local_nullable_enum(type)) return validate_enum_once(type.token);
                // Char, I1, U1, I2 and U2 retain the element tag directly.
                const bool narrow = type.kind == Kind::I32 && type.token >= 3 && type.token <= 7;
                const auto tag = narrow ? static_cast<uint8_t>(type.token) : enum_slot_storage(module_, type);
                if (!tag) return;
                if (!narrow) validate_enum_once(type.token);
                if (tag < 8) {
                    if (fn.storage.empty()) fn.storage.resize(fn.signature.parameters.size() + 1);
                    fn.storage[index] = tag;
                }
            };
            prepare_slot(fn.signature.result, 0);
            for (size_t i = 0; i < fn.signature.parameters.size(); ++i)
                prepare_slot(fn.signature.parameters[i], i + 1);
            try {
                fn.locals = module_.locals(m);
            } catch (const metadata::ParseError& error) {
                if (error.status == 5) {
                    if (m.local_signature && (m.local_signature >> 24) == 17) {
                        const auto rid = m.local_signature & 0xffffffu;
                        if (rid && rid <= module_.tables.count(17)) {
                            const auto sig = module_.tables.blob(module_.tables.get(17, rid, 0));
                            const auto* base = module_.image.bytes.data();
                            const auto* s_begin = base + sig.offset;
                            const auto* s_end = s_begin + sig.size;
                            const uint32_t spec_count = std::min<uint32_t>(module_.tables.count(27), 65536u);
                            for (uint32_t row = 1; row <= spec_count; ++row) {
                                const auto spec_blob = module_.tables.blob(module_.tables.get(27, row, 0));
                                if (spec_blob.size < 4 || spec_blob.size > sig.size ||
                                    base[spec_blob.offset] != 0x15u || base[spec_blob.offset + 1] != 0x12u)
                                    continue;
                                if (std::search(s_begin, s_end, base + spec_blob.offset,
                                                base + spec_blob.offset + spec_blob.size) != s_end) {
                                    const uint32_t spec = 0x1b000000u | row;
                                    if (imports_) imports_->check_contract_fault(spec);
                                    dynamic_variance::check_fault(module_, spec);
                                }
                            }
                        }
                    }
                    if (plan_.dependencies) plan_.dependencies->check_private_locals(module_, m);
                }
                throw;
            }
        }
        const auto materialize_struct = [&](Type type) {
            if (!imports_) return;
            if (type.kind != Kind::Struct && type.kind != Kind::StructAddress && type.kind != Kind::StructArray)
                return;
            if (imports_->materialize_value(plan_, type.token)) return;
            // A local struct can embed a cross-assembly struct even if this
            // method only copies, boxes or arrays the outer local struct.
            if ((type.token >> 24) != 2 || !module_.classes.count(type.token) ||
                !module_.classes.at(type.token).value_type)
                return;
            std::vector<uint32_t> pending{type.token};
            std::set<uint32_t> seen{type.token};
            for (size_t i = 0; i < pending.size() && seen.size() <= 64; ++i) {
                const auto rid = pending[i] & 0xffffffu;
                const auto first = module_.tables.get(2, rid, 4);
                const auto last = rid == module_.tables.count(2) ? module_.tables.count(4) + 1
                                                                 : module_.tables.get(2, rid + 1, 4);
                for (auto row = first; row < last; ++row) {
                    if (module_.tables.get(4, row, 0) & 0x10u) continue;
                    const auto blob = module_.tables.blob(module_.tables.get(4, row, 2));
                    if (blob.size < 3 || module_.image.bytes[blob.offset] != 6 ||
                        module_.image.bytes[blob.offset + 1] != 0x11)
                        continue;
                    const auto shape = metadata::decode_type_spec(
                        module_.image.bytes.data() + blob.offset + 1, blob.size - 1, blob.offset + 1,
                        {module_.tables.count(2), module_.tables.count(1), 0, 0});
                    if (shape.kind != metadata::ElementType::ValueType) continue;
                    if ((shape.type_token >> 24) == 1) {
                        imports_->materialize_value(plan_, shape.type_token);
                    } else if ((shape.type_token >> 24) == 2 && module_.classes.count(shape.type_token) &&
                               module_.classes.at(shape.type_token).value_type &&
                               seen.insert(shape.type_token).second) {
                        pending.push_back(shape.type_token);
                    }
                }
            }
        };
        materialize_struct(fn.signature.result);
        for (const auto type : fn.signature.parameters) materialize_struct(type);
        const auto register_struct_type = [&](Type type) {
            if (type.kind != Kind::Struct && type.kind != Kind::StructAddress && type.kind != Kind::StructArray) return;
            const auto elem = type.kind == Kind::StructArray ? struct_element_token(type) : type.token;
            if (closed_static_receiver({Kind::Struct, elem})) {
                auto& layout = plan_.classes[elem];
                layout.value_type = true;
                layout.sealed = true;
                return;
            }
            if (imported_static_value::projected({Kind::Struct, elem})) {
                // Use the element's registered instance projection for all ranks.
                // A second static projection would assign a different identity to
                // nested values without a caller TypeRef, but reuse their field keys.
                if (imports_ && imports_->materialize_value(plan_, elem)) return;
                const auto found = module_.classes.find(elem);
                if (found != module_.classes.end() && found->second.value_type) {
                    plan_.classes.emplace(elem, found->second);
                    if (imported_values_.insert(elem).second) {
                        imported_static_value::materialize(module_, plan_, {Kind::Struct, elem}, imported_values_);
                    }
                    for (const auto nested_token : imported_values_) {
                        if (!plan_.classes.count(nested_token)) {
                            const auto nested = module_.classes.find(nested_token);
                            if (nested != module_.classes.end() && nested->second.value_type)
                                plan_.classes.emplace(nested_token, nested->second);
                        }
                    }
                }
            }
        };
        register_struct_type(fn.signature.result);
        for (const auto type : fn.signature.parameters) register_struct_type(type);
        for (const auto type : fn.method_arguments) {
            if (local_enum_array(type) || enum_slot_storage(module_, type)) validate_enum_once(type.token);
            materialize_struct(type);
        }
        auto prepare_lazy_slot = [&](Type type) {
            if (type.kind != Kind::LazyRef || !plan_.dependencies) return;
            try {
                if (const auto* ts = plan_.dependencies->bind_lazy_tostring(module_, type)) {
                    for (const auto& [rt, ov] : ts->tostring_overrides()) enqueue(ov);
                }
            } catch (const metadata::ParseError& error) {
                fail(current_, il_, error.status == 4 ? 5 : error.status, error.reason);
            }
        };
        prepare_lazy_slot(fn.signature.result);
        for (const auto type : fn.signature.parameters) prepare_lazy_slot(type);
        for (const auto type : fn.locals) {
            register_struct_type(type);
            if (local_enum_array(type) || local_nullable_enum(type)) validate_enum_once(type.token);
            materialize_struct(type);
            prepare_lazy_slot(type);
        }
        if (!fn.owner_instance) initialize(fn.owner);
        decode(module_, fn);
        if (m.has_sections) {
            decode_handlers(module_, fn);
            for (const auto& h : fn.handlers) {
                if (!h.catch_type) {
                    continue; // finally has no exception type
                }
                if (catch_all(module_, h.catch_type)) {
                    plan_.types[h.catch_type] = {Kind::Object};
                } else {
                    add_exception(h.catch_type);
                    plan_.types[h.catch_type] = {Kind::Exception, h.catch_type};
                }
            }
        }
        bool named_delegates = false;
        bool reflected_invoke = false;
        std::vector<uint32_t> virtual_addresses;
        for (size_t pc = 0; pc < fn.code.size(); ++pc) {
            auto& ins = fn.code[pc];
            il_ = ins.il;
            const auto token = ins.operand;
            switch (ins.op) {
            case 0x29: {
                Call site;
                site.signature = module_.standalone(token);
                plan_.calls.emplace(token, std::move(site));
                break;
            }
            case 0x28: case 0x6f: case 0x73: case 0xfe06: case 0xfe07:
                call(ins);
                if (const auto bound_it = plan_.calls.find(ins.operand); bound_it != plan_.calls.end()) {
                    register_struct_type(bound_it->second.owner);
                    register_struct_type(bound_it->second.signature.result);
                    for (const auto p : bound_it->second.signature.parameters) register_struct_type(p);
                }
                if (ins.op == 0xfe06 && (token >> 24) == 6 &&
                    delegate_needs_dispatch(module_.image.methods.at((token & 0xffffffu) - 1).flags)) {
                    virtual_addresses.push_back(token);
                }
                if (ins.op == 0x28 || ins.op == 0x6f) {
                    const auto& binding = plan_.calls.at(ins.operand);
                    if (binding.builtin == Builtin::RuntimeHelper && binding.owner.kind == Kind::Struct)
                        materialize_struct(binding.owner);
                    const bool factory = binding.builtin == Builtin::LinkedTypeQuery &&
                                         binding.owner == member_query::method;
                    if (factory)
                        prepare_reflected_target(fn, pc, 0, plan_.dependencies->type_query(module_.image, token));
                    if (binding.builtin == Builtin::ImageQuery && binding.id == MethodInvocation::operation) {
                        // Local and imported RuntimeMethodInfo entries retain
                        // their invocation strategy in the image heap.
                        plan_.reference_statics = true;
                        prepare_reflected_target(fn, pc, 0, nullptr, binding.signature.parameters.size());
                    }
                    if (binding.builtin == Builtin::DelegateCreate && (binding.id & HasFirstArgument) &&
                        !(binding.id & ByMethodName)) prepare_reflected_target(fn, pc, binding.id);
                    // Delegate.Method can expose a direct base ldftn from a
                    // different reachable method or a previous entry point.
                    if ((factory || (binding.builtin == Builtin::DelegateCreate && !(binding.id & ByMethodName))) &&
                        !rebind_delegates_) {
                        rebind_delegates_ = true;
                        for (const auto method : deferred_virtuals_) prepare_delegate_slots(method);
                        deferred_virtuals_.clear();
                    }
                    if ((binding.builtin == Builtin::DelegateCreate && (binding.id & ByMethodName)) ||
                        (binding.builtin == Builtin::DelegateBaseCtor && ins.op == 0x28)) {
                        named_delegates = true;
                    }
                    if (binding.builtin == Builtin::ImageQuery && binding.id == MethodInvocation::operation)
                        reflected_invoke = true;
                }
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80: {
                if ((token >> 24) == 4) {
                    const auto rid = token & 0xffffffu;
                    if (ins.op == 0x7f && rid && rid <= module_.tables.count(4) &&
                        (module_.tables.get(4, rid, 0) & 0x100)) {
                        prepare_bytes(token);
                        break;
                    }
                    Call async_field;
                    if (bind_async_field(module_, token, async_field)) {
                        plan_.calls.emplace(token, std::move(async_field));
                        break;
                    }
                }
                Call member;
                bool input = false;
                if (ins.op <= 0x7d && arguments_.count(key_) &&
                    closed_async::bind_field(module_, fn, token, member, input)) {
                    ins.operand = member.method;
                    plan_.calls.emplace(ins.operand, std::move(member));
                    break;
                }
                // The same tuple field token can be closed over several
                // scalar types in the same plan.
                if (generic_number::pair_field(module_, token, arguments(), member)) {
                    ins.operand = 0xfd000000u + static_cast<uint32_t>(plan_.calls.size());
                    plan_.calls.emplace(ins.operand, std::move(member));
                    break;
                }
                if ((token >> 24) == 10 && plan_.dependencies) {
                    const auto parent = module_.tables.get(10, token & 0xffffffu, 0);
                    if ((parent & 7u) == 1 &&
                        module_.tables.string(module_.tables.get(1, parent >> 3, 1)) == "Stopwatch") {
                        try {
                            if (const auto* sw = plan_.dependencies->bind_stopwatch_field(module_, token)) {
                                if (ins.op != 0x7e) fail(current_, il_, 5, "readonly Stopwatch static field");
                                if (!plan_.calls.count(token)) {
                                    if (plan_.external.size() + plan_.linked_calls.size() + plan_.sequences.size() +
                                        add_sites_ >= 128) fail(current_, il_, 7, "external call limit");
                                    ++add_sites_;
                                    charge_external(sw->bytes());
                                    plan_.calls.emplace(token, Call{sw->signature(), {}, token,
                                                                    Builtin::LinkedStopwatch});
                                }
                                plan_.reference_statics = true;
                                break;
                            }
                        } catch (const metadata::ParseError& e) {
                            fail(current_, il_, e.status == 4 ? 5 : e.status, e.reason);
                        }
                    }
                }
                LiteralKind kind;
                if ((token >> 24) == 10 && (bind_literal_access(module_, ins, member, kind) ||
                    bind_imported_literal_access(module_, ins, plan_.dependencies.get(), member) ||
                    bind_time_field(module_, token, member) ||
                    bind_color_field(module_, token, member) ||
                    complex_number::field(module_, token, member) ||
                    bind_geometry_field(module_, token, member) ||
                    interop_record::bind(module_, token, member) ||
                    bind_guid_field(module_, token, member) ||
                    bind_immutable_empty(module_, token, member) ||
                    sql::field(module_, token, member) ||
                    bind_persistent_empty(module_, token, member) ||
                    bind_data_string_field(module_, token, member) ||
                    design::field(module_, token, member) ||
                    annotations::field(module_, token, member) ||
                    access_model::field(module_, token, member) ||
                    db_null::field(module_, token, member) ||
                    emit::field(module_, token, member) ||
                    metadata_handle::field(module_, token, member) ||
                    bind_date_field(module_, token, member) ||
                    bind_uri_field(module_, token, member) ||
                    bind_decimal_field(module_, token, member) ||
                    bind_value_tuple_field(module_, token, member) ||
                    bind_handle_field(module_, token, member) ||
                    bind_native_field(module_, token, member) || bind_string_empty(module_, token, member) ||
                    bind_bit_converter_endian(module_, token, member) ||
                    bind_path_field(module_, token, member) ||
                    io_record::resources::field(module_, token, member) ||
                    bind_dynamic_field(module_, token, member) || bind_attribute_field(module_, token, member) ||
                    bind_strong_field(module_, token, member) || bind_missing_field(module_, token, member) ||
                    bind_type_empty_types(module_, token, member))) {
                    if (member.builtin == Builtin::DbNullField ||
                        member.builtin == Builtin::DataStringField ||
                        member.builtin == Builtin::StringEmpty || member.builtin == Builtin::AttributeStatic ||
                        member.builtin == Builtin::UriField) {
                        plan_.reference_statics = true;
                    }
                    plan_.calls.emplace(token, std::move(member));
                    break;
                }
                if (imports_ && ins.op <= 0x7d && imports_->value_field(plan_, ins)) break;
                if (imports_ && ins.op <= 0x7d && imports_->field(plan_, plan_.methods.at(key_), ins)) break;
                if (ins.op <= 0x7d && token >> 24 == 10 && plan_.dependencies &&
                    (module_.tables.get(10, token & 0xffffffu, 0) & 7u) == 1) {
                    const auto field = imported_static_value::bind(module_, token, *plan_.dependencies);
                    plan_.reference_statics = true;
                    if (imported_values_.insert(field.second.owner).second)
                        imported_static_value::materialize(module_, plan_, {Kind::Struct, field.second.owner}, imported_values_);
                    ins.operand = field.first;
                    plan_.fields.emplace(field);
                    break;
                }
                const auto owner = module_.owners.find(token);
                if ((token >> 24) == 10 || (owner != module_.owners.end() &&
                    module_.classes.at(owner->second).generic)) {
                    try {
                        close_field(ins);
                    } catch (const metadata::ParseError& error) {
                        if (error.status == 5 && plan_.dependencies)
                            plan_.dependencies->check_private_token(module_, token);
                        throw;
                    }
                    break;
                }
                const bool value_member = ins.op <= 0x7d && owner != module_.owners.end() &&
                                          module_.classes.at(owner->second).value_type;
                const auto field = value_member ?
                    imported_static_value::declared_member(module_, token, plan_.dependencies.get()) : module_.field(token);
                if (value_member && !field.is_static && imported_static_value::projected(field.type)) {
                    if (imports_ && imports_->materialize_value(plan_, field.type.token)) {
                        // Admitted cross-assembly value type materialized in plan_.fields.
                    } else if (imported_values_.insert(field.type.token).second) {
                        imported_static_value::materialize(module_, plan_, field.type, imported_values_);
                    }
                }
                const bool wide = field.type.kind == Kind::F32 || field.type.kind == Kind::F64 ||
                                  field.type.kind == Kind::I64;
                const bool static_value = field.type.kind == Kind::Struct && (field.type.token >> 24) == 2 &&
                                          !module_.classes.at(field.owner).is_interface &&
                                          !module_.classes.at(field.owner).value_type;
                if (field.is_static && field.type.kind != Kind::I32 && !wide) {
                    if (field.type.kind != Kind::String && field.type.kind != Kind::Array &&
                        field.type != Type{Kind::MethodInfo} && field.type != Type{Kind::ObjectArray} &&
                        field.type != Type{Kind::StringArray} && !typed_reference_vector(field.type) &&
                        !static_value && field.type.kind != Kind::StructArray &&
                        field.type.kind != Kind::WeakTable && field.type.kind != Kind::WeakTarget &&
                        field.type.kind != Kind::LinkedList && field.type.kind != Kind::LinkedListNode &&
                        !deferred_task_field(field.type) &&
                        field.type != Type{Kind::SyncPrimitive, sync_primitive::ActiveThread} &&
                        field.type != Type{Kind::Stopwatch} &&
                        field.type.kind != Kind::Delegate && field.type.kind != Kind::Object && !dynamic_site(field.type)) {
                        fail(current_, il_, 5, "unsupported static field type");
                    }
                    if (field.type.kind == Kind::String) string_statics_ = true;
                    else plan_.reference_statics = true;
                }
                plan_.fields.emplace(token, field);
                initialize(field.owner);
                break;
            }
            case 0xc2: case 0xc6:
            case 0x70: case 0x71: case 0x74: case 0x75: case 0x8d: case 0x8f:
            case 0x79: case 0x81: case 0x8c: case 0xa3: case 0xa4: case 0xa5: case 0xfe15: case 0xfe1c: {
                if ((token >> 24) == 1 && module_.classes.count(token) && module_.classes.at(token).value_type) {
                    register_struct_type({Kind::Struct, token});
                    plan_.types[token] = {Kind::Struct, token};
                    break;
                }
                if ((ins.op == 0xfe15 || ins.op == 0x71 || ins.op == 0x81 || ins.op == 0x70) &&
                    imported_values_.count(token)) {
                    plan_.types[token] = {Kind::Struct, token};
                    break;
                }
                const bool box = ins.op == 0x74 || ins.op == 0x75 || ins.op == 0x8c || ins.op == 0xa5 ||
                                 ins.op == 0x79 || ins.op == 0x71 || ins.op == 0x81;
                if ((token >> 24) == 0x1b && (ins.op == 0x74 || ins.op == 0x75)) {
                    // Local enum vectors retain their TypeDef identity. They do not have a
                    // managed object hierarchy and must not enter the class layout path.
                    const auto rid = token & 0xffffffu;
                    if (rid && rid <= module_.tables.count(27)) {
                        Shape shape(module_, module_.tables.blob(module_.tables.get(27, rid, 0)));
                        uint32_t elem = 0;
                        if (shape.take({0x1d, 0x11}) && shape.type_def(elem) && shape.end()) {
                            if (const auto* storage = enum_array_storage(module_, elem)) {
                                validate_enum_once(elem);
                                ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                                plan_.types.emplace(ins.operand, Type{storage->kind, elem});
                                break;
                            }
                        }
                    }
                    const auto live_matrix = matrix_cast_spec(module_, token, arguments(), declaring_arguments());
                    if (struct_matrix_rank(live_matrix)) {
                        if (arguments_.count(key_) || plan_.types.count(token) ||
                            (struct_element_token(live_matrix) >> 24) == 1 || closed_identity(live_matrix.token))
                            ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                        plan_.types[ins.operand] = live_matrix;
                        register_struct_type(live_matrix);
                        break;
                    }
                    if (imports_) imports_->check_contract_fault(token);
                    dynamic_variance::check_fault(module_, token);
                    const auto other = registered_spec(module_, plan_, token);
                    if (other.handle) {
                        other.publish(plan_, token);
                        break;
                    }
                    if (live_matrix != Type{}) {
                        if (arguments_.count(key_))
                            ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                        plan_.types[ins.operand] = live_matrix;
                        break;
                    }
                }
                if ((ins.op == 0x74 || ins.op == 0x75) && (token >> 24) == 0x1b && !arguments_.count(key_)) {
                    // ldtoken may use the same TypeSpec. Keep the executable
                    // cast target distinct from the reflection projection.
                    Type type{};
                    try {
                        type = closed_type(module_, token, {}, {});
                    } catch (const metadata::ParseError& error) {
                        if (error.status == 5 && plan_.dependencies)
                            plan_.dependencies->check_private_token(module_, token);
                        throw;
                    }
                    if (typed_reference_vector(type) || local_enum_array(type) ||
                        (enum_array_kind(type.kind) && !type.token) ||
                        (type.kind == Kind::Object &&
                         (closed_identity(type.token) || (type.token & 0xff000000u) == imported_instance_tag))) {
                        if (local_enum_array(type)) validate_enum_once(type.token);
                        ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                        plan_.types.emplace(ins.operand, type);
                        break;
                    }
                }
                if ((token >> 24) == 2 && (ins.op == 0x8c || ins.op == 0xa5 || ins.op == 0x74 || ins.op == 0x75)) {
                    if (const auto boxed = enum_box_type(token); boxed != Type{}) {
                        plan_.types[token] = boxed;
                        break;
                    }
                }
                if (ins.op == 0x8c && (token >> 24) == 2 && plan_.dependencies) {
                    // A transient box retains both the local TypeDef and the exact
                    // primitive storage kind. Do not overwrite the ldtoken projection.
                    const auto* storage = enum_array_storage(module_, token);
                    if (storage && storage->element != 8) {
                        validate_enum_once(token);
                        ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                        plan_.types.emplace(ins.operand, Type{storage->element_kind, token});
                        break;
                    }
                }
                if (ins.op == 0x8d && (token >> 24) == 2) {
                    // I4 already has an executable enum operand shared with boxing.
                    if (const auto* storage = enum_array_storage(module_, token); storage && storage->element != 8) {
                        validate_enum_once(token);
                        // Keep this storage projection separate from an ldtoken for the same enum.
                        ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                        plan_.types.emplace(ins.operand, Type{storage->element_kind});
                        break;
                    }
                }
                if (ins.op == 0x8d && (token >> 24) == 0x1b && !arguments_.count(key_)) {
                    const auto element = array_type_spec(module_, token);
                    if (closed_reference_vector(module_, element) != Type{}) {
                        // ldtoken and newarr can refer to the very same TypeSpec.
                        plan_.types[token] = element;
                        break;
                    }
                }
                if ((token >> 24) == 0x1b && arguments_.count(key_)) {
                    auto resolved = closed_type(module_, token, arguments(), declaring_arguments());
                    if (const auto tag = enum_slot_storage(module_, resolved)) {
                        if (ins.op == 0x8d || ins.op == 0x8f || ins.op == 0xa3 || ins.op == 0xa4) {
                            const auto* storage = enum_array_storage(module_, resolved.token);
                            resolved = {storage->kind, resolved.token};
                        } else if (ins.op == 0xfe15 || ins.op == 0x71 || ins.op == 0x81) {
                            resolved = enum_scalar_storage(tag);
                        } else {
                            fail(current_, il_, 5, "unsupported closed enum operand");
                        }
                    }
                    if (box) resolved = closed_box_operand(resolved);
                    if (ins.op == 0x8d && resolved.kind == Kind::Object && closed_identity(resolved.token))
                        resolved.kind = Kind::TypeHandle;
                    ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                    plan_.types.emplace(ins.operand, resolved);
                } else {
                    if ((token >> 24) == 0x1b) {
                        metadata::read_type_spec(module_.pe, module_.tables, token,
                                                 {0, (m.calling_convention & 0x10) ? 1u : 0u});
                    }
                    if (enum_type(module_, token)) {
                        prepare_enum(module_, plan_, token);
                        plan_.types[token] = {Kind::I32, token};
                    } else {
                        Type type{};
                        try {
                            type = operand_type(module_, token, box);
                        } catch (const metadata::ParseError& error) {
                            if (error.status == 5 && plan_.dependencies)
                                plan_.dependencies->check_private_token(module_, token);
                            throw;
                        }
                        if (type.kind == Kind::Delegate && type.token && (ins.op == 0x74 || ins.op == 0x75))
                            prepare_delegate(type);
                        // ldtoken and sizeof can reference the very same TypeRef.
                        // A closed delegate's ldtoken keeps its registered
                        // reflection handle even when a cast uses the same TypeSpec.
                        if (native_box(type.kind) || (type.kind == Kind::Delegate && token >> 24 == 0x1b &&
                            (ins.op == 0x74 || ins.op == 0x75)))
                            ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                        plan_.types[ins.operand] = type;
                    }
                }
                if (ins.op == 0x8d && plan_.types.at(ins.operand).kind == Kind::Delegate &&
                    ((token >> 24) != 1 || !bcl::net10::is_runtime_ref(module_.tables,
                     token & 0xffffffu, module_.image.bytes, "System", "Delegate"))) {
                    fail(current_, il_, 5, "unsupported delegate array element type");
                }
                if (const auto operand = plan_.types.at(ins.operand); local_nullable_enum(operand)) {
                    if (operand.kind == Kind::NullableNumeric && box) {
                        if (enum_box_type(operand.token) == Type{}) fail(current_, il_, 3, "invalid nullable enum");
                    } else validate_enum_once(operand.token);
                }
                if (plan_.types.at(ins.operand).kind == Kind::Struct) {
                    materialize_struct(plan_.types.at(ins.operand));
                }
                if (plan_.types.at(ins.operand).kind == Kind::Exception) {
                    add_exception(plan_.types.at(ins.operand).token);
                }
                break;
            }
            case 0x72:
                if (!plan_.literals.count(token)) {
                    auto text = metadata::UserStringHeap(module_.pe).read(
                        token, m.il_offset + ins.il + 1, data_remaining_ / 2);
                    data_remaining_ -= text.size() * 2;
                    plan_.literals.emplace(token, std::move(text));
                }
                break;
            case 0xd0:
                if ((token >> 24) == 10) {
                    // A literal MemberRef has a Constant row but no runtime
                    // field handle. It must never be interpreted as RVA data.
                    Call field;
                    LiteralKind kind;
                    if (bind_literal_access(module_, ins, field, kind) ||
                        bind_imported_literal_access(module_, ins, plan_.dependencies.get(), field)) {
                        plan_.calls.emplace(token, std::move(field));
                        break;
                    }
                }
                // An open TypeDef has no construction or storage, only a reflection identity.
                if (token >> 24 == 2) {
                    const auto definition = module_.classes.find(token);
                    if (definition == module_.classes.end()) fail(current_, il_, 3, "unknown TypeDef");
                    if (definition->second.generic) {
                        plan_.types[token] = {Kind::TypeHandle, token};
                        break;
                    }
                }
                // A type handle may flow to RunClassConstructor or FieldInfo.GetValue/SetValue
                // in another method. Queue the body (and local bases) for validation, never run it here.
                if (token >> 24 == 2 && type_handles_.insert(token).second && requests_initializer_) {
                    for (auto cur = token; (cur >> 24) == 2 && module_.classes.count(cur);
                         cur = module_.classes.at(cur).base) {
                        initialize(cur);
                    }
                }
                if (token >> 24 == 1 && runtime_type(module_, token & 0xffffffu, "Nullable`1")) {
                    plan_.types[token] = {Kind::TypeHandle, nullable_definition_id};
                    break;
                }
                if (token >> 24 == 1 && access_model::target(access_model::local(module_, token & 0xffffff))) {
                    plan_.types[token] = access_model::local(module_, token & 0xffffff);
                    break;
                }
                if (token >> 24 == 1 && literal_type(module_, token)) {
                    auto& names = plan_.literal_type_names;
                    if (!names.count(token)) names.emplace(token, literal_type_identity(module_, token));
                    if (std::get<1>(names.at(token)) && !plan_.enum_underlying.count(token)) {
                        LiteralKind kind{};
                        if (!literal_enum_kind(module_, token, kind)) fail(current_, il_, 5, "unknown enum base");
                        plan_.enum_underlying.emplace(token, literal_result(kind).kind);
                    }
                    if (literal_scalar_owner(std::get<0>(names.at(token)))) {
                        plan_.types[token] = operand_type(module_, token);
                    } else {
                        plan_.types[token] = {Kind::LiteralOwner, token};
                    }
                    plan_.literal_types.insert(token);
                    break;
                }
                if (token >> 24 == 1 || token >> 24 == 0x1b) {
                    if (plan_.dependencies) {
                        const auto id = plan_.dependencies->bind_reflected_generic(module_, token, current_);
                        if (id) {
                            Signature invoke;
                            if (delegate_invocation(module_, token, invoke))
                                prepare_delegate({Kind::Delegate, token});
                            plan_.types[token] = {Kind::TypeHandle, id};
                            break;
                        }
                    }
                    // The same TypeRef can also be an unbox.any operand. Keep its
                    // reflection identity separate from its checked struct layout.
                    if ((token >> 24) == 1 && module_.classes.count(token) &&
                        module_.classes.at(token).value_type && plan_.dependencies) {
                        register_struct_type({Kind::Struct, token});
                        ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                        plan_.types.emplace(ins.operand, Type{Kind::TypeHandle, token});
                        break;
                    }
                    const auto other = registered_spec(module_, plan_, token);
                    if (other.handle) {
                        other.publish(plan_, token);
                        break;
                    }
                }
                if (token >> 24 == 0x1b) {
                    if (imports_) imports_->check_contract_fault(token);
                    dynamic_variance::check_fault(module_, token);
                    if (module_.classes.count(token) && module_.classes.at(token).is_interface) {
                        plan_.types[token] = {Kind::Object, token};
                        break;
                    }
                    // A scoped T[,] can be an array of a constructed class.
                    // Preserve its element owner and rank for GetElementType
                    // before trying the scalar and struct matrix projections.
                    const auto handle = initializer_handle(module_, token, current_, arguments(),
                                                           declaring_arguments(), plan_.dependencies.get());
                    if (handle.owner) {
                        // Keep the original TypeSpec. The same token may refer to
                        // different owners in two specializations of this IL.
                        if (handle.arguments.empty()) {
                            if (type_handles_.insert(handle.owner).second && requests_initializer_)
                                initialize(handle.owner);
                            ins.target = handle.owner;
                            break;
                        }
                        const auto instance = owner_instance(handle.owner, handle.arguments, requests_initializer_);
                        if (!instance || instance > 0xffffffu) fail(current_, il_, 7, "closed handle limit");
                        // An array handle carries rank, but GetElementType
                        // must reach the same owner as a direct type token.
                        ins.target = handle.token_id(instance);
                        const Type binding{Kind::TypeHandle, instance};
                        const auto entry = plan_.types.emplace(handle.runtime_id(instance), binding);
                        if (entry.first->second != binding) fail(current_, il_, 3, "ambiguous closed handle");
                        if (entry.second && !handle.array_rank) member_bases(handle.owner, handle.arguments);
                        break;
                    }
                    const auto matrix = scoped_matrix(module_, token, arguments(), declaring_arguments());
                    if (matrix != Type{}) {
                        ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                        plan_.types.emplace(ins.operand, matrix);
                        break;
                    }
                    const auto target = dynamic_site_spec(module_, token);
                    if (dynamic_target(target)) {
                        plan_.types[token] = target;
                        break;
                    }
                    {
                        const auto row = token & 0xffffffu;
                        Shape arr(module_, module_.tables.blob(module_.tables.get(27, row, 0)));
                        if (arr.take({0x1d, 0x11})) {
                            auto dec = arr, span = arr, rng = arr;
                            if (dec.runtime("Decimal") && dec.end()) { plan_.types[token] = {Kind::DecimalArray}; break; }
                            if (span.runtime("TimeSpan") && span.end()) { plan_.types[token] = {Kind::TimeSpanArray}; break; }
                            if (rng.runtime("Range") && rng.end()) { plan_.types[token] = {Kind::RangeArray}; break; }
                        }
                    }
                    if (const auto array_type = array_type_spec(module_, token); array_type != Type{}) {
                        plan_.types[token] = array_type;
                        break;
                    }
                }
                if (const auto handle = io_record::stream_handle(module_, token); handle != Type{}) {
                    plan_.types[token] = handle;
                    break;
                }
                if (token >> 24 == 1 && runtime_type(module_, token & 0xffffffu, "Array")) {
                    plan_.types[token] = {Kind::SystemArray};
                    break;
                }
                // Bind exception TypeRefs through the same assembly-aware
                // catalog used by catch/isinst, including reflection errors.
                if (token >> 24 == 1 && framework_exception_name(module_, token)) {
                    add_exception(token);
                    plan_.types[token] = {Kind::Exception, token};
                    break;
                }
                if (token >> 24 == 2) {
                    if (const auto boxed = enum_box_type(token); boxed != Type{}) {
                        plan_.types[token] = boxed;
                        break;
                    }
                }
                if (token >> 24 == 2 && plan_.dependencies) {
                    if (const auto* storage = enum_array_storage(module_, token); storage && storage->element != 8) {
                        validate_enum_once(token);
                        plan_.types[token] = {storage->element_kind, token};
                        break;
                    }
                }
                if (token >> 24 == 1 || token >> 24 == 0x1b) {
                    if (member_query::registered_handle(module_, plan_, token)) {
                        if ((token >> 24) == 1 && module_.classes.count(token)) {
                            ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                            plan_.types.emplace(ins.operand, Type{Kind::TypeHandle, token});
                        } else {
                            plan_.types[token] = {Kind::TypeHandle, token};
                        }
                        break;
                    }
                    if (token >> 24 == 1) {
                        const auto rid = token & 0xffffffu;
                        if (runtime_type(module_, rid, "IntPtr") || runtime_type(module_, rid, "UIntPtr")) {
                            const Kind native = runtime_type(module_, rid, "IntPtr")
                                ? Kind::BoxIntPtr : Kind::BoxUIntPtr;
                            ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                            plan_.types.emplace(ins.operand, Type{native});
                            break;
                        }
                        if (runtime_type(module_, rid, "TypeInfo", "System.Reflection") ||
                            runtime_type(module_, rid, "MemberInfo", "System.Reflection")) {
                            const uint32_t tag = runtime_type(module_, rid, "TypeInfo", "System.Reflection") ? 1u : 2u;
                            ins.operand = 0xff000000u + static_cast<uint32_t>(plan_.types.size());
                            plan_.types.emplace(ins.operand, Type{Kind::RuntimeType, tag});
                            break;
                        }
                    } else {
                        const auto row = token & 0xffffffu;
                        Shape shape(module_, module_.tables.blob(module_.tables.get(27, row, 0)));
                        uint32_t ref = 0;
                        if (shape.take({0x15, 0x12}) && shape.type_ref(ref) && list_type_ref(module_, ref, false)) {
                            auto f32 = shape, f64 = shape;
                            if (f32.end({1, 12})) { plan_.types[token] = {Kind::SingleList}; break; }
                            if (f64.end({1, 13})) { plan_.types[token] = {Kind::DoubleList}; break; }
                        }
                    }
                    const auto type = operand_type(module_, token);
                    if (type.kind == Kind::Delegate && type.token) {
                        prepare_delegate(type);
                    } else if (type != Type{Kind::I32} && type != Type{Kind::NullableInt} &&
                               numeric_query::nullable_box(type) == Type{} &&
                               type != Type{Kind::DateFormatInfo} && type != Type{Kind::DateTime} &&
                               type != Type{Kind::DateTimeOffset} && type != Type{Kind::DateOnly} &&
                               type != Type{Kind::TimeOnly} && type != Type{Kind::GuidValue} &&
                               type != Type{Kind::HashCode} &&
                               type != Type{Kind::Decimal} && type != Type{Kind::RuntimeType} &&
                               type != Type{Kind::Builder} && type != Type{Kind::IntList} &&
                               type != Type{Kind::Boolean} && type != Type{Kind::String} && type != Type{Kind::Object} &&
                               !(type.kind == Kind::Object && type.token == token && (token >> 24) == 1 &&
                                 module_.classes.count(token) &&
                                 (module_.classes.at(token).instance_supported || module_.classes.at(token).is_interface)) &&
                               !(type.kind == Kind::VoidType && token >> 24 == 1)) {
                        fail(current_, il_, 5, "unsupported external type handle");
                    }
                    plan_.types[token] = type;
                    break;
                }
                if (token >> 24 == 2) {
                    const auto spec = member_query::inherited_spec(module_.classes, token);
                    if (spec && initializer_handle(module_, spec, current_, {}, {}, plan_.dependencies.get()).owner) {
                        member_bases(token, {});
                        plan_.types[token] = {Kind::TypeHandle, token};
                        break;
                    }
                    if (member_query::registered_handle(module_, plan_, token)) {
                        plan_.types[token] = {Kind::TypeHandle, token};
                        break;
                    }
                    const auto type = module_.type(token);
                    if (type.kind == Kind::Delegate) {
                        prepare_delegate(type);
                    } else if (type.kind == Kind::Exception && exception_base(module_, token)) {
                        add_exception(token);
                    } else if (type.kind != Kind::Object && type.kind != Kind::Struct) {
                        fail(current_, il_, 5, "unsupported runtime type handle");
                    }
                    plan_.types[token] = type;
                    break;
                }
                // InitializeArray copies an exact byte extent. In particular a char[]
                // initializer can have an odd number of UTF-16 code units. Other
                // handle uses, including CreateSpan<int>, retain the i32 layout checks.
                if ((token >> 24) == 4 && (token & 0xffffffu) &&
                    (token & 0xffffffu) <= module_.tables.count(4) && pc + 1 < fn.code.size()) {
                    const auto& next = fn.code[pc + 1];
                    if (next.op == 0x28 && (next.operand >> 24) == 0x0a) {
                        const auto bound = bind_call(module_, next.operand, current_);
                        if (bound.builtin == Builtin::RuntimeHelper &&
                            bound.id == static_cast<uint32_t>(RuntimeHelperOp::InitializeArray)) {
                            prepare_bytes(token);
                            break;
                        }
                    } else if (next.op == 0x28 && (next.operand >> 24) == 0x2b) {
                        const auto spec_rid = next.operand & 0xffffffu;
                        if (spec_rid && spec_rid <= module_.tables.count(43)) {
                            const auto coded = module_.tables.get(43, spec_rid, 0);
                            const auto ref_rid = coded >> 1;
                            if ((coded & 1u) && ref_rid && ref_rid <= module_.tables.count(10) &&
                                module_.tables.string(module_.tables.get(10, ref_rid, 1)) == "CreateSpan") {
                                Call span_call;
                                if (!(plan_.dependencies &&
                                      plan_.dependencies->bind_span_data(module_, next.operand, span_call))) {
                                    const auto bound = bind_call(module_, next.operand, current_);
                                    if (bound.builtin == Builtin::CreateSpan && bound.id != 0) {
                                        prepare_bytes(token);
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
                if (!plan_.data.count(token)) {
                    auto values = metadata::read_i32_data(module_.pe, module_.tables, token);
                    if (values.size() > data_remaining_ / 4) {
                        fail(current_, il_, 7, "static data budget");
                    }
                    data_remaining_ -= values.size() * 4;
                    plan_.data.emplace(token, std::move(values));
                }
                break;
            default: break;
            }
        }
        if (!virtual_addresses.empty()) prepare_open_delegates(fn, virtual_addresses);
        if (named_delegates) prepare_named_delegates(fn);
        if (reflected_invoke) prepare_local_invocations(fn);
    }

    bool string_statics_ = false;
    bool needs_fields_ = false;
    bool requests_initializer_ = false;
    bool rebind_delegates_ = false;
    std::vector<uint32_t> deferred_virtuals_;
    std::set<size_t> delegate_arities_;
    std::map<size_t, std::vector<std::pair<std::string, uint32_t>>> deferred_named_;
    std::set<uint32_t> module_methods_;
    std::set<uint32_t> type_handles_;
    std::map<uint32_t, std::vector<Type>> pending_handles_;
    std::set<uint32_t> enum_signatures_;
    std::set<uint32_t> static_faults_;
    std::set<uint32_t> object_text_slots_;
    std::set<uint32_t> object_version_slots_;
    std::map<uint32_t, uint32_t> finalizer_cache_;
    std::map<uint32_t, Type> order_slots_;
    std::set<uint32_t> constructed_; // exact newobj types, excluding inherited layouts
    std::set<uint32_t> allocated_;
    std::set<uint32_t> closed_layouts_;
    uint32_t closed_layout_budget_ = 65536;
    std::set<uint8_t> cursor_consumers_;
    bool element_collections_ = false;
    bool list_sources_ = false;
    bool count_sources_ = false;
    bool contains_sources_ = false;
    bool slice_sources_ = false;
    bool enumeration_sources_ = false;
    bool reverse_sources_ = false;
    const Module& module_;
    InstanceImports* imports_;
    bool async_disposals_;
    Plan plan_;
    std::vector<uint32_t> queue_;
    std::map<std::array<uint32_t, 3>, uint32_t> order_calls_;
    std::map<std::array<uint32_t, 3>, uint32_t> time_calls_;
    std::map<std::array<uint32_t, 3>, uint32_t> nullable_calls_;
    std::map<std::array<uint32_t, 3>, uint32_t> array_segment_calls_;
    std::map<std::array<uint32_t, 3>, uint32_t> hash_code_calls_;
    bool hash_code_dynamic_overrides_ = false;
    std::set<std::pair<uint32_t, uint32_t>> sites_;
    std::set<uint32_t> imported_values_;
    std::map<std::vector<uint64_t>, uint32_t> owners_;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> closed_fields_;
    std::map<std::vector<uint64_t>, uint32_t> instantiations_;
    std::map<uint32_t, Type> default_boxes_;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> projected_calls_;
    std::map<uint32_t, std::vector<Type>> arguments_;
    std::map<uint32_t, std::vector<Type>> declaring_arguments_;
    uint32_t key_ = 0;
    bool resources_ = false;
    bool math_helpers_charged_ = false;
    bool ctor_enqueued_ = false;
    uint32_t current_ = 0;
    uint32_t il_ = 0;
    size_t remaining_il_ = 1024 * 1024;
    size_t remaining_maps_ = frame_map_limit;
    size_t data_remaining_ = 4 * 1024 * 1024;
};

// Only retry a rejected plan, before any initializer or instruction has run.
// A normal local or linked plan never pays for a projected class table.
Plan build_graph(const Module& module, const std::shared_ptr<ManagedCalls>& images, const Method& entry,
                 const std::vector<uint32_t>& targets, bool async_disposals,
                 const std::vector<Type>* initializer_arguments = nullptr) {
    const auto project = [&](bool accessors) {
        InstanceImports imports(module, *images);
        const auto delegates = imports.delegate_types();
        if (!accessors && imports.empty() && delegates.empty()) throw;
        const auto modules = imports.constraints();
        const ImportedClosure scope(imports.module(), modules, imports.elements(), delegates);
        auto plan = Builder(imports.module(), images, &imports, async_disposals)
            .build(entry, targets, initializer_arguments);
        // Retain the original rejection for unrelated instance calls in
        // scalar initializers. Only a projected value needs this second pass.
        if (initializer_arguments && !static_class_graph::projected_initializer(plan)) {
            if (!accessors) throw;
            fail(entry.token, 0, 5, "unsupported initializer instance import");
        }
        return plan;
    };
    const auto local_dynamic = [&] {
        Module overlay(module.image);
        if (!dynamic_variance::index(overlay)) return std::optional<Plan>{};
        return std::optional<Plan>(
            Builder(overlay, images, nullptr, async_disposals).build(entry, targets, initializer_arguments));
    };
    try {
        return Builder(module, images, nullptr, async_disposals).build(entry, targets, initializer_arguments);
    } catch (const ProjectAccessors&) {
        return project(true);
    } catch (const ir::Error& error) {
        if (error.status != 5) throw;
        if (!error.image) {
            if (images) {
                try {
                    return project(false);
                } catch (const ir::Error& next) {
                    if (next.status != 5 || next.image || initializer_arguments) throw;
                    if (auto plan = local_dynamic()) return std::move(*plan);
                    throw;
                }
            }
            if (!initializer_arguments) {
                if (auto plan = local_dynamic()) return std::move(*plan);
            }
            throw;
        }
        if (!images || initializer_arguments || !images->contains_image(*error.image)) throw;
        try {
            return project(false);
        } catch (const ir::Error& projected) {
            if (projected.status != 5) throw;
            throw error;
        } catch (...) {
            throw error;
        }
    }
}

Plan build_plan(const Module& module, const std::shared_ptr<ManagedCalls>& images, const Method& entry,
                const std::vector<uint32_t>& targets = {}) {
    // Cursor-only graphs must not import unrelated DisposeAsync bodies.
    // A verified class receiver expands the graph once, before publication.
    try {
        return build_graph(module, images, entry, targets, false);
    } catch (const AsyncDisposeTargetsRequired& request) {
        if (request.image) throw;
        return build_graph(module, images, entry, targets, true);
    }
}
}  // namespace

bool valid_module_static(const Module& module, const Plan& plan, const Call& call) {
    if (!plan.dependencies || plan.image != &module.image || call.builtin != Builtin::ModuleStatic ||
        call.owner != Type{} || !plan.closed_owners.count(call.specialization)) return false;
    const auto& owner = plan.closed_owners.at(call.specialization);
    const auto target = module_target(module, *plan.dependencies, call.method);
    return target.source && owner.generation == plan.dependencies.get() &&
           owner.defining_image == &target.source->image && owner.identity.size() == 1 &&
           owner.identity.front() == target.owner && !owner.initializer && call.id == target.method &&
           !call.signature.instance && call.signature.result == target.signature.result &&
           call.signature.parameters == target.signature.parameters;
}

Plan compile_module_static(const Plan& caller, const Call& call) {
    try {
        if (!caller.image || !valid_module_static(Module(*caller.image), caller, call))
            fail(caller.entry, 0, 3, "invalid bootstrap call target");
        const auto& owner = caller.closed_owners.at(call.specialization);
        const auto& source = *owner.defining_image;
        const Module module(source);
        const auto& entry = source.methods.at((call.id & 0xffffffu) - 1);
        auto body = Builder(module, caller.dependencies).build(entry, {}, nullptr, Builder::Entry::ModuleHelper);
        // A suspended initializer owns its root set. Admit only verified
        // scalar calls, including local helpers and guarded module edges.
        const auto reject = [&] {
            throw ir::Error{5, entry.token, 0, "unsupported bootstrap helper body", &source};
        };
        if (body.reference_statics || !body.external.empty() || !body.linked_calls.empty() ||
            !body.sequences.empty() || !body.types.empty() || !body.literals.empty() ||
            !body.finalizers.empty()) reject();
        std::set<uint32_t> peers;
        for (const auto& item : body.calls) {
            const auto& edge = item.second;
            if (edge.builtin == Builtin::ModuleStatic) {
                peers.insert(edge.specialization);
                continue;
            }
            if (edge.builtin != Builtin::None || edge.method != item.first ||
                edge.specialization || !body.methods.count(edge.method)) reject();
        }
        if (peers.size() != body.closed_owners.size()) reject();
        for (const auto& item : body.methods) {
            const auto& fn = item.second;
            const auto& method = *fn.method;
            const auto& type = module.classes.at(fn.owner);
            if (fn.origin || fn.owner_instance || !fn.method_arguments.empty() || !fn.handlers.empty() ||
                method.token != item.first || !linked_static_body(method) || !method.supported ||
                !method.locals_i32 || method.calling_convention || method.has_sections ||
                type.generic || type.initializer || type.enclosing || !type.extends_object ||
                fn.signature.instance || fn.signature.result != Type{Kind::I32}) reject();
            for (auto parameter : fn.signature.parameters) if (parameter != Type{Kind::I32}) reject();
            for (const auto& ins : fn.code) {
                if (ins.op == 0x27 || ins.op == 0x29 || ins.op == 0x6f || ins.op == 0x73 ||
                    ins.op == 0xfe06 || ins.op == 0xfe07) reject();
                if (ins.op != 0x28) continue;
                if (ins.constraint || ins.tail) reject();
                const auto& edge = body.calls.at(ins.operand);
                if (edge.builtin == Builtin::ModuleStatic) continue;
                const auto& target = body.methods.at(edge.method);
                if (!linked_module_access(*target.method, fn.owner == target.owner)) reject();
            }
        }
        for (const auto& item : body.fields) {
            const auto& field = item.second;
            if (!field.is_static || field.owner_instance || !static_class_graph::scalar(field.type))
                throw ir::Error{5, entry.token, 0, "unsupported bootstrap helper slot", &source};
        }
        return body;
    } catch (const metadata::ParseError& error) {
        fail(caller.entry, 0, error.status, error.reason);
    } catch (const std::out_of_range&) {
        fail(caller.entry, 0, 3, "invalid bootstrap call metadata");
    }
}

// Binding a private delegate initializes its module but does not execute or
// require the target body. Resolve and verify only the actual module graph.
Plan compile_private_module(const Image& image, const std::shared_ptr<ManagedCalls>& scope) {
    try {
        if (!scope || !scope->contains_image(image)) fail(0, 0, 3, "unbound private module");
        const Module module(image);
        const auto init = scope->static_module_initializer(image);
        if (!init || init != module.classes.at(0x02000001u).initializer)
            fail(init, 0, 3, "invalid private module initializer");
        const auto& entry = image.methods.at((init & 0xffffffu) - 1);
        if (entry.token != init || entry.name != ".cctor" || module.owners.at(init) != 0x02000001u)
            fail(init, 0, 3, "invalid private module entry");
        return Builder(module, scope).build(entry, {}, nullptr, Builder::Entry::PrivateModule);
    } catch (const metadata::ParseError& error) {
        fail(0, 0, error.status, error.reason);
    } catch (const std::out_of_range&) {
        fail(0, 0, 3, "invalid private module metadata");
    }
}

Plan compile_imported_initializer(const Plan& caller, const ClosedOwner& owner) {
    try {
        const auto* source = owner.defining_image;
        if (!source || !caller.dependencies || owner.generation != caller.dependencies.get() ||
            source == caller.image || !caller.dependencies->contains_image(*source) ||
            owner.identity.empty() || owner.identity.size() > 65 || !owner.initializer)
            fail(caller.entry, 0, 3, "invalid imported initializer owner");
        const Module module(*source);
        const auto type = static_cast<uint32_t>(owner.identity.front());
        const auto& cls = module.classes.at(type);
        if (owner.identity.front() != type || cls.generic != (owner.identity.size() > 1) ||
            cls.initializer != owner.initializer)
            fail(caller.entry, 0, 3, "imported initializer definition mismatch");
        std::vector<Type> arguments;
        for (size_t i = 1; i < owner.identity.size(); ++i) {
            const auto word = owner.identity[i];
            const Type argument{static_cast<Kind>(word >> 32), static_cast<uint32_t>(word)};
            if (static_cast<uint32_t>(argument.kind) != (word >> 32))
                fail(caller.entry, 0, 3, "invalid imported initializer argument");
            arguments.push_back(argument);
        }
        const auto& entry = source->methods.at((owner.initializer & 0xffffffu) - 1);
        auto plan = [&] {
            try {
                if (arguments.empty()) return Builder(module, caller.dependencies).build(entry, {}, &arguments);
                return build_graph(module, caller.dependencies, entry, {}, true, &arguments);
            } catch (ir::Error& error) {
                // The failing MethodDef belongs to this initializer's image.
                // A same-numbered method in the importing image is unrelated.
                if (!error.image) error.image = source;
                throw;
            }
        }();
        const auto& body = plan.methods.at(plan.entry);
        if (body.method != &entry || body.owner != type ||
            (arguments.empty() ? body.owner_instance != 0 :
                plan.closed_owners.at(body.owner_instance).identity != owner.identity))
            fail(caller.entry, 0, 3, "imported initializer binding mismatch");
        // Finalizable objects require a complete suspended root set.
        if (!plan.finalizers.empty())
            fail(caller.entry, 0, 5, "imported initializer needs persistent reference storage");
        return plan;
    } catch (const metadata::ParseError& error) {
        fail(caller.entry, 0, error.status, error.reason);
    } catch (const std::out_of_range&) {
        fail(caller.entry, 0, 3, "invalid imported initializer metadata");
    }
}

Plan compile(const Image& image, const Method& entry) {
    ModuleIndex index;
    return index.compile(image, entry);
}

std::shared_ptr<ManagedCalls> ModuleIndex::managed(const std::vector<const Image*>& images) {
    if (images.empty()) {
        managed_.reset();
    } else if (!managed_ || !managed_->covers(images)) {
        managed_ = std::make_shared<ManagedCalls>(images);
    }
    return managed_;
}

Plan ModuleIndex::compile(const Image& image, const Method& entry, const std::vector<const Image*>& images) {
    try {
        if (current_ && &current_->image == &image) {
            return build_plan(*current_, managed(images), entry);
        }
        current_.reset();
        auto module = std::make_unique<const Module>(image);
        // Bound retained map nodes separately from the transient definition
        // limits. Oversize images still use the ordinary checked builder.
        constexpr size_t max_nodes = 65536;
        if (module->classes.size() + module->owners.size() > max_nodes) {
            return build_plan(*module, managed(images), entry);
        }
        current_ = std::move(module);
        return build_plan(*current_, managed(images), entry);
    } catch (const metadata::ParseError& error) {
        fail(entry.token, 0, error.status, error.reason);
    } catch (const std::out_of_range&) {
        fail(entry.token, 0, 3, "invalid typed metadata index");
    }
}

Plan compile_with_targets(const Plan& base, const std::vector<uint32_t>& targets) {
    try {
        const Module module(*base.image);
        return build_plan(module, base.dependencies, *base.methods.at(base.entry).method, targets);
    } catch (const metadata::ParseError& error) {
        fail(base.entry, 0, error.status, error.reason);
    } catch (const std::out_of_range&) {
        fail(base.entry, 0, 3, "invalid retained target");
    }
}

}  // namespace novaclr::vm::typed
