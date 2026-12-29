#include "vm/typed/async_closed.h"
#include "vm/typed/generic_virtual.h"
#include "vm/typed/imported_static_value.h"
#include "vm/typed/boxed_address.h"
#include "vm/typed/initializer_handle.h"
#include "vm/typed/property_invoke.h"
#include "vm/typed/parameter_invoke.h"
#include "vm/typed/member_base.h"
#include "vm/typed/member_registry.h"
#include "vm/typed/activity_tags.h"
#include "vm/typed/indirect.h"
#include "vm/typed/linked_integer_closure.h"
#include "vm/typed/tail.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/linked_guid.h"
#include "vm/typed/composite.h"
#include "vm/typed/linked_composite.h"
#include "vm/typed/static_interface_target.h"
#include "vm/typed/linked_builder_append.h"
#include "vm/typed/linked_string_writer.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/linked_stack.h"
#include "vm/typed/linked_queue.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_array_fill.h"
#include "vm/typed/linked_string_reader.h"
#include "vm/typed/list_interface.h"
#include "vm/typed/set_interface.h"
#include "vm/typed/linked_hash_set.h"
#include "vm/typed/pair_collection.h"
#include "vm/typed/linked_linked_list.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/linked_decimal_calc.h"
#include "bcl/net10/corelib.h"
#include "vm/typed/linked_vector_io.h"
#include "vm/typed/linked_binary.h"
#include "vm/typed/linked_record.h"
#include "vm/typed/linked_stopwatch.h"
#include "vm/typed/linked_environment.h"
#include "vm/typed/linked_random.h"
#include "vm/typed/linked_tuple_read.h"
#include "vm/typed/linked_weak_ref.h"
#include "vm/typed/linked_manifest.h"
#include "vm/typed/linked_thread_pool.h"
#include "vm/typed/linked_path.h"
#include "vm/typed/linked_cancellation.h"
#include "vm/typed/linked_uri.h"
#include "vm/typed/linked_crypto.h"
#include "vm/typed/linked_json_writer.h"
#include "vm/typed/linked_span_transfer.h"
#include "vm/typed/linked_span.h"
#include "vm/typed/linked_bit_converter.h"
#include "vm/typed/linked_sequence.h"
#include "vm/typed/linq.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/instance_imports.h"
#include "vm/typed/imported_derived.h"
#include "vm/typed/plan.h"
#include "vm/typed/thread_static.h"
#include "vm/typed/local_int_cursor.h"
#include "vm/typed/value_layout.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"
#include "vm/typed/method_invoke.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/linked_value_awaiter.h"
#include "vm/typed/linked_nullable.h"
#include "vm/typed/linked_kvp.h"
#include "vm/typed/linked_array_segment.h"
#include "vm/typed/linked_time_comparer.h"
#include "vm/typed/ambient.h"
#include "vm/typed/array_handle.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/struct_field_borrow.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/static_class_graph.h"
#include "vm/typed/generic_matrix.h"
#include "vm/typed/registered_matrix.h"
#include "vm/typed/calendar_types.h"
#include "vm/typed/grouping.h"
#include "vm/typed/sync_primitive.h"
#include "vm/typed/atomic_access.h"
#include "vm/typed/xml_value.h"
#include "vm/typed/async_bind.h"
#include "vm/typed/finalization.h"
#include "vm/typed/root_bind.h"
#include "vm/typed/async_machine.h"
#include "vm/typed/appdomain.h"

#include "ir/stack_types.h"
#include "vm/typed/attribute_bind.h"
#include "vm/typed/managed_stack.h"
#include "vm/typed/diagnostics.h"
#include "vm/typed/claims.h"
#include "vm/typed/reflection_property.h"
#include "vm/typed/bit_converter.h"
#include "vm/typed/binary.h"
#include "vm/typed/runtime_helper.h"
#include "vm/typed/checked_reference.h"
#include "vm/typed/char_span.h"
#include "vm/typed/reference_span.h"
#include "vm/typed/tuple_bind.h"
#include "vm/typed/array_callback.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/throw_bind.h"
#include "vm/typed/strong_box.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/remote_static.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/math_scalar.h"
#include "vm/typed/constrained_values.h"
#include "vm/typed/nfloat.h"
#include "vm/typed/uri_value.h"
#include "vm/typed/network_option.h"
#include "vm/typed/service_option.h"
#include "vm/typed/color_value.h"
#include "vm/typed/complex_bind.h"
#include "vm/typed/trace_value.h"
#include "vm/typed/generic.h"
#include "vm/typed/generic_field.h"
#include "vm/typed/generic_number.h"
#include "vm/typed/total_order.h"
#include "vm/typed/wide_members.h"
#include "vm/typed/big_integer_bind.h"
#include "vm/typed/json_document_bind.h"
#include "vm/typed/json_node_bind.h"
#include "vm/typed/json_stream_bind.h"
#include "vm/typed/byte_sequence.h"
#include "vm/typed/json_constraint.h"
#include "vm/typed/geometry.h"
#include "vm/typed/interop_methods.h"
#include "vm/typed/utf8_text.h"
#include "vm/typed/date_value.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/bit_collections.h"
#include "vm/typed/sql_instance.h"
#include "vm/typed/data_strings.h"
#include "vm/typed/strings.h"
#include "vm/typed/component_convert.h"
#include "vm/typed/design_command.h"
#include "vm/typed/design_services.h"
#include "vm/typed/interop_wrapper.h"
#include "vm/typed/annotation_bind.h"
#include "vm/typed/access_bind.h"
#include "vm/typed/certificate_bind.h"
#include "vm/typed/db_null.h"
#include "vm/typed/emit_opcode.h"
#include "vm/typed/symbol_bind.h"
#include "vm/typed/table_bind.h"
#include "vm/typed/metadata_handle.h"
#include "vm/typed/task_span.h"
#include "vm/typed/task_value.h"
#include "vm/typed/literal_catalog.h"
#include "vm/typed/type_identity.h"
#include "vm/typed/memory_manager.h"
#include "vm/typed/handle_lifetime.h"
#include "vm/typed/list_value.h"
#include "vm/typed/queryable.h"
#include "vm/typed/int_map.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/time_value.h"
#include "vm/typed/observer.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/value_tuple.h"
#include "vm/typed/value_base.h"
#include "vm/typed/rune.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/member_query.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/enum_array.h"
#include "vm/typed/nullable_enum.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/interpolated.h"
#include "vm/typed/interpolation_reference.h"
#include "vm/typed/interpolation_scope.h"
#include "vm/typed/integer_try_format.h"
#include "vm/typed/isa_shape.h"
#include "vm/typed/vector_bind.h"
#include "vm/typed/nullable.h"
#include "vm/typed/numeric_query.h"
#include "vm/typed/memory_view.h"
#include "vm/typed/native_integer.h"
#include "vm/typed/numbers.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/split_span.h"
#include "vm/typed/string_bind.h"
#include "vm/typed/path_value.h"
#include "vm/typed/io_record.h"
#include "vm/typed/data_container.h"
#include "vm/typed/db_common.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <initializer_list>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

namespace {

// Match the lossless local identity used for closed owners. Foreign graphs
// already retain the exact element tag, including signedness and native width.
uint64_t frame_argument(Type type) noexcept {
    return (static_cast<uint64_t>(type.kind) << 32) | type.token;
}

uint64_t frame_argument(uint8_t tag) noexcept {
    return tag;
}

bool local_closure(const Function& fn) noexcept {
    return !fn.declaring_arguments.empty() || !fn.method_arguments.empty();
}

// The entry point already owns exact declarations. Compare them in place,
// including uninitialized locals, without duplicating their metadata.
bool closed_slots_match(const FrameMap& map, const Function& fn) noexcept {
    const auto* entry = map.point(0);
    size_t slot = fn.signature.instance ? 1u : 0u;
    if (!entry || map.layout.argument_count != slot + fn.signature.parameters.size() ||
        map.layout.local_count != fn.locals.size() || entry->slots.size() < map.layout.stack_begin())
        return false;
    for (auto type : fn.signature.parameters) if (entry->slots[slot++].type != type) return false;
    for (auto type : fn.locals) if (entry->slots[slot++].type != type) return false;
    return true;
}

}  // namespace

bool FrameMap::belongs_to(const Image& image, const Function& fn, const LinkedFunction* linked) const noexcept {
    // A default body is verified against its defining MethodDef and projected
    // to the caller's closed interface TypeSpec. Its declaring arguments below
    // retain the selected branch, which can differ from that requested slot.
    const bool projected_default = (owner_ >> 24) == 0x1b && !owner_instance_ &&
        fn.signature.instance && !fn.declaring_arguments.empty();
    if (image_ != &image || method_ != fn.method || owner_ != fn.owner ||
        owner_instance_ != fn.owner_instance || linked_ != (linked != nullptr) ||
        fn.origin != (linked || projected_default || instance_projection(owner_) ? &image : nullptr)) return false;
    const auto matches = [&](const auto& declaring, const auto& method) {
        const bool closed = !linked && local_closure(fn);
        const size_t origins = linked ? linked->arguments.enum_types.size() : (closed ? fn.storage.size() + 3 : 0);
        const size_t named = linked ? linked->enum_slots.size() : 0;
        if (declaring.size() != declaring_count_ ||
            declaring.size() + method.size() + origins + 2 * named != arguments_.size()) return false;
        size_t index = 0;
        const auto match = [&](uint64_t value) {
            if (linked) value |= uint64_t{linked->arguments.enum_token(index)} << 32;
            return arguments_[index++] == value;
        };
        for (const auto type : declaring) if (!match(frame_argument(type))) return false;
        for (const auto type : method) if (!match(frame_argument(type))) return false;
        if (closed) {
            if (arguments_[index++] != frame_argument(fn.signature.result) ||
                arguments_[index++] != uint64_t{fn.signature.instance} || arguments_[index++] != fn.storage.size() ||
                !closed_slots_match(*this, fn)) return false;
            for (auto tag : fn.storage) if (!match(tag)) return false;
        }
        if (linked) {
            for (const auto& type : linked->arguments.enum_types)
                if (arguments_[index++] != reinterpret_cast<uintptr_t>(type.image)) return false;
            for (const auto& slot : linked->enum_slots) {
                if (arguments_[index++] != ((uint64_t{slot.position} << 32) | slot.definition.token) ||
                    arguments_[index++] != reinterpret_cast<uintptr_t>(slot.definition.image)) return false;
            }
        }
        return true;
    };
    if (!linked) return matches(fn.declaring_arguments, fn.method_arguments);
    return &linked->function == &fn && matches(linked->arguments.declaring, linked->arguments.method);
}

// Keep the most recent map at each stack height. Adjacent instructions often
// alternate between two heights without changing any variables. Exact equality
// is required before sharing, and total work is linear in the verified states.
struct FrameMapBuilder {
    FrameMap result;
    std::vector<uint32_t> latest;

    FrameMapBuilder(const Image& image, const Function& fn, const LinkedFunction* linked,
                    uint32_t projection, Type result_type, Type projected_argument) {
        result.image_ = &image;
        result.method_ = fn.method;
        result.owner_ = projection ? projection : fn.owner;
        // A projected owner already identifies a single closed application
        // class. Its defining module's owner ordinal has no caller meaning.
        result.owner_instance_ = projection ? 0 : fn.owner_instance;
        result.linked_ = linked != nullptr;
        const auto remember = [&](const auto& declaring, const auto& method) {
            result.declaring_count_ = declaring.size();
            const size_t origins = linked ? linked->arguments.enum_types.size() + 2 * linked->enum_slots.size() : 0;
            result.arguments_.reserve(declaring.size() + method.size() + origins);
            for (const auto type : declaring) result.arguments_.push_back(frame_argument(type));
            for (const auto type : method) result.arguments_.push_back(frame_argument(type));
        };
        if (linked) {
            remember(linked->arguments.declaring, linked->arguments.method);
            for (size_t i = 0; i < result.arguments_.size(); ++i)
                result.arguments_[i] |= uint64_t{linked->arguments.enum_token(i)} << 32;
            // A closed method can consume two same-RID enums from distinct
            // images. Keep the matching image sequence private to this map.
            for (const auto& type : linked->arguments.enum_types)
                result.arguments_.push_back(reinterpret_cast<uintptr_t>(type.image));
            // Explicit declarations may come from images other than either
            // generic argument scope. Include them in the retained map budget.
            for (const auto& slot : linked->enum_slots) {
                result.arguments_.push_back((uint64_t{slot.position} << 32) | slot.definition.token);
                result.arguments_.push_back(reinterpret_cast<uintptr_t>(slot.definition.image));
            }
        } else {
            if (local_closure(fn)) {
                result.arguments_.reserve(fn.declaring_arguments.size() + fn.method_arguments.size() +
                                          fn.storage.size() + 3);
            }
            if (projected_argument != Type{})
                remember(fn.declaring_arguments, std::array<Type, 1>{projected_argument});
            else
                remember(fn.declaring_arguments, fn.method_arguments);
            // The result has a physical slot but no declaration in the entry
            // map. Also retain the receiver flag and exact narrow storage tags.
            if (local_closure(fn)) {
                result.arguments_.push_back(frame_argument(result_type));
                result.arguments_.push_back(fn.signature.instance);
                result.arguments_.push_back(fn.storage.size());
                for (auto tag : fn.storage) result.arguments_.push_back(tag);
            }
        }
    }

    static bool equal(const FrameVariable& left, const FrameVariable& right) {
        const auto& a = left.slot;
        const auto& b = right.slot;
        return left.type == right.type && left.backing == right.backing &&
               a.kind == b.kind && a.root == b.root && a.lifetime == b.lifetime &&
               a.initialized == b.initialized && a.root_layout == b.root_layout && a.access == b.access;
    }

    void record(uint32_t pc, const FramePoint& point) {
        const size_t height = point.slots.size() - result.layout.stack_begin();
        if (latest.size() <= height) {
            latest.resize(height + 1, UINT32_MAX);
        }
        auto& index = latest[height];
        if (index == UINT32_MAX ||
            !std::equal(point.slots.begin(), point.slots.end(), result.points_[index].slots.begin(), equal)) {
            index = static_cast<uint32_t>(result.points_.size());
            result.points_.push_back(point);
            result.slots_bytes_ += result.points_.back().slots.capacity() * sizeof(FrameVariable);
        }
        // Allocate only through the last reachable pc. No map is created
        // for an unreachable tail, including a tail after an early return.
        result.indices_.resize(static_cast<size_t>(pc) + 1, UINT32_MAX);
        result.indices_[pc] = index;
    }
};

namespace {

using ir::stack::Access;
using ir::stack::Lifetime;

constexpr Type integer{Kind::I32};
constexpr Type boolean_address{Kind::ByRef, static_cast<uint32_t>(metadata::ElementType::Boolean)};
constexpr auto object_field_address = struct_field_borrow::object;
bool integral_local(Type type) {
    return type.kind == Kind::I32 && ((type.token >= 0x02 && type.token <= 0x07) || type.token == 0x09);
}
constexpr Type array{Kind::Array};
constexpr Type delegate_array{Kind::DelegateArray};
constexpr Type root_object{Kind::Object};
constexpr Type text{Kind::String};
constexpr Type native_width{sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
constexpr Type native_address{sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress};

// Invocation-owned arrays have no general Object representation. Keep them
// distinct even when the element layouts happen to have the same width.
bool exact_array(Type type) {
    if (local_enum_array(type)) return true;
    if (type.kind == Kind::NullableIntegerArray && local_nullable_enum(type)) return true;
    if (type == Type{Kind::DoubleArray}) return true;
    if (root_bind::wrapper_element(type) != Type{}) return true;
    if (typed_reference_vector(type) || type == Type{Kind::SingleArray} || type == Type{Kind::ULongArray}) return true;
    return type == delegate_array || type.kind == Kind::StructArray || type == Type{Kind::LongArray} ||
           (type.kind == Kind::DynamicHandle && dynamic_element(type) != Type{}) ||
           type.kind == Kind::AssemblyArray || type == Type{Kind::RangeArray} ||
           type == Type{Kind::IntPairArray} ||
           type == Type{Kind::NullableIntegerArray, 8} || type == Type{Kind::NullableIntegerArray, 10} ||
           type == Type{Kind::BooleanArray} ||
           type == Type{Kind::FieldInfoArray} || member_query::element(type).kind != Kind::Void ||
           type == Type{Kind::UnicodeRangeArray} ||
           type == Type{Kind::ByteArray} ||
           type == Type{Kind::I8Array} || type == Type{Kind::U32Array} ||
           type == Type{Kind::I16Array} || type == Type{Kind::U16Array} ||
           type == Type{Kind::CharArray} || type == Type{Kind::ObjectArray} ||
           type == Type{Kind::StringArray} || (type.kind == Kind::TaskArray && type.token <= 1) ||
           type == Type{Kind::ZoneRuleArray} ||
           type == Type{Kind::TimeSpanArray} || type == Type{Kind::DecimalArray} ||
           type == Type{Kind::SyncArray} ||
           type.kind == Kind::ExceptionArray;
}

bool local_handle(Type type) {
    return type.kind == Kind::Tuple || type.kind == Kind::Attribute ||
           type.kind == Kind::FieldInfo || type.kind == Kind::FieldInfoArray || member_query::local(type) ||
           type.kind == Kind::AppDomain ||
           type.kind == Kind::DynamicHandle || type.kind == Kind::AsyncResult;
}

bool bit_reference(Type type) {
    return type == Type{Kind::PackedBits} || type == Type{Kind::BoxStack} || type == Type{Kind::BoxQueue};
}

bool comparer_slot(Type type) {
    return type == int_order_slot || comparer_reference(type) || order_interface_receiver(type) != Type{};
}

bool exact_reference(Type type) {
    if (persistent::container(type.kind) && !type.token) return true;
    if (root_bind::reference(type)) return true;
    if (type == Type{Kind::ReadOnlyBuilder}) return true;
    return exact_array(type) || local_handle(type) || type.kind == Kind::RuntimeType ||
           type == Type{Kind::RuntimeModule} ||
           type == Type{Kind::Builder} || (type.kind == Kind::ExceptionList && type.token <= 1) ||
           type == Type{Kind::ExceptionDispatch} || type == Type{Kind::UnhandledEvent} ||
           type == Type{Kind::ExceptionEvent} || type.kind == Kind::AssemblyContext ||
           type.kind == Kind::ComponentEvent || type.kind == Kind::AssemblyEnumerable ||
           (type.kind == Kind::SerializationInfo && type.token <= 1) ||
           (type.kind == Kind::FormatterConverter && type.token <= 1) ||
           type == Type{Kind::SafeSerializationEvent} ||
           type == Type{Kind::SearchChars} || type == Type{Kind::SearchStrings} ||
           type == Type{Kind::StrongBox} || type == Type{Kind::BooleanList} ||
           (type.kind == Kind::StringList && type.token <= 1) || type == Type{Kind::IntList} || closed_list(type) ||
           linked_list_reference_type(type) ||
           type == Type{Kind::Uri} || type == Type{Kind::RandomValue} ||
           stack_value_type(type) || type == Type{Kind::IntQueue} || ref_queue(type) ||
           type == Type{Kind::IntSortedSet} || type == Type{Kind::IntHashSet} || type == Type{Kind::IntCollection} ||
           type == Type{Kind::IntArrayBuilder} ||
           type == Type{Kind::IntSortedList} ||
           type == Type{Kind::IntImmutableList} || type == Type{Kind::IntImmutableBuilder} ||
           type == PairCollection::contract ||
           (type.kind == Kind::IntMap && type.token && type.token <= map_immutable_interface) ||
           type.kind == Kind::IntEnumerable ||
           type.kind == Kind::QueryNumbers || type == Type{Kind::AsyncCursor} ||
           type == queryable::sequence || type == queryable::ordered || type == queryable::untyped ||
           type == Type{Kind::CancelSource} || type == Type{Kind::TraceListeners} ||
           io_record::resources::valid(type) ||
           type == Type{Kind::StringInfo} || type == Type{Kind::TextElementEnumerator} ||
           type == Type{Kind::IdnMapping} ||
           (type.kind == Kind::WebEncoder && type.token <= 4) ||
           (type.kind == Kind::IoRecord && network_option::valid(type.token)) ||
           (type.kind == Kind::IoRecord && header_record::valid(type.token)) ||
           (type.kind == Kind::IoRecord && service_option::valid(type.token)) ||
           type == io_record::field_parser ||
           io_record::pipe_io::valid(type) ||
           io_record::tar::valid(type) ||
           (type.kind == Kind::IoRecord && type.token >= 1 && type.token <= 22) ||
           type == Type{Kind::ConverterValues} ||
           (type.kind == Kind::TypeConverter && type.token < static_cast<uint32_t>(component_convert::Family::Last)) ||
           type == Type{Kind::MaskedText} ||
           type == Type{Kind::VbCollection} ||
           type == Type{Kind::BasicError} ||
           type == Type{Kind::DesignCommand} ||
           (type.kind == Kind::BufferOwner && type.token < 6) ||
           (type.kind == Kind::InteropWrapper && type.token < std::size(wrapper::names)) ||
           (type.kind == Kind::RegexReference && type.token <= 6) ||
           (type.kind == Kind::CalendarReference && type.token < calendars::Count) ||
           type == Type{Kind::LegacyZone} || type == Type{Kind::LegacyDaylight} ||
           claims::valid(type) ||
           (type.kind == Kind::AmbientReference && ambient::valid(type)) ||
           type.kind == Kind::DesignService ||
           type.kind == Kind::Validation || type.kind == Kind::ValidationRules ||
           type.kind == Kind::RuleData || type.kind == Kind::IdentityArray ||
           type.kind == Kind::CertificateData || type.kind == Kind::CertificateArray ||
           type == Type{Kind::DateFormatInfo} ||
           type == Type{Kind::DateZoneInfo} ||
           type == Type{Kind::ZoneRule} ||
           (type.kind == Kind::SyncPrimitive && sync_primitive::valid(type.token)) ||
           (type.kind == Kind::XmlSettings && type.token < xml_settings_count) ||
           type == Type{Kind::SqlByteBuffer} || type == Type{Kind::SqlCharBuffer} ||
           managed_stack::supported(type) ||
           (type.kind == Kind::DataContainer && relational::valid(type.token)) ||
           (type.kind == Kind::DbCommon && db_common::valid(type.token)) ||
           (type.kind == Kind::ProcessStartInfo && type.token <= diagnostics::max_token) ||
           (type.kind == Kind::TaskSource && (type.token == 1 || async_scalar(type))) ||
           type == Type{Kind::UriBuilder} ||
           (endpoint_kind(type.kind) && !type.token) || type == Type{Kind::IPAddress} || type == Type{Kind::HttpMethod} ||
           type == Type{Kind::SocketAddress} ||
           type == Type{Kind::PhysicalAddress} ||
           type == Type{Kind::JsonNaming} ||
           type == Type{Kind::JsonDoc} ||
           json_tree::valid(type) ||
           type == Type{Kind::JsonWriter} ||
           (codec_stream_kind(type.kind) && !type.token) ||
           type == Type{Kind::EncoderFallback} || type == Type{Kind::DecoderFallback} ||
           type == Type{Kind::Encoding} || type == Type{Kind::UnicodeRange} ||
           type == Type{Kind::IntOrdered} ||
           type == Type{Kind::Stopwatch} ||
           type.kind == Kind::TaskValue || type.kind == Kind::TaskService ||
           type == Type{Kind::Formattable} || type == Type{Kind::CompareInfo} ||
           type == Type{Kind::CompositeFormat} || type == Type{Kind::InvariantCulture} ||
           type == invariant_number_info || type == invariant_text_info || type == number_provider ||
           type == Type{Kind::SymbolBuilder} || type == symbols::stream_reader ||
           type == Type{Kind::MetadataComparer} ||
           type == Type{Kind::MethodInfo} || comparer_slot(type) ||
           type == Type{Kind::StringComparer} || type == Type{Kind::ExceptionData} ||
           type == Type{Kind::ExceptionMethod} || type == Type{Kind::CharEnumerator} ||
           bit_reference(type) ||
           type == Type{Kind::LegacyList} || type == Type{Kind::LegacyView} || type == Type{Kind::LegacyCollection} ||
           type == Type{Kind::LegacyMapCursor} || (type.kind == Kind::LegacyMap && type.token && type.token <= 10) ||
           rectangular_type(type) || type == Type{Kind::SystemArray} || type == Type{Kind::ArrayEnumerator} ||
           type == Type{Kind::ReadOnlyArray} || type == Type{Kind::ITuple};
}

bool reference(Type type) {
    return type.kind == Kind::Object || type.kind == Kind::Array || type.kind == Kind::Delegate ||
           type.kind == Kind::String || type.kind == Kind::Exception || type.kind == Kind::Null ||
           type.kind == Kind::BoxedStruct;
}

bool byte_span(Type type) {
    return type == Type{Kind::ByteSpan} || type == Type{Kind::ReadOnlyByteSpan};
}

// A value in a frame slot can be initialized, passed to its own instance
// members, or copied. Its address is never an ordinary Int32&.
Type value_address(Type type) {
    switch (type.kind) {
    case Kind::BufferCursor: return {Kind::BufferCursorAddress, type.token};
    case Kind::TotalOrder: return {Kind::NativeAddress, type.token | 0x20000u};
    case Kind::IsaValue: return {Kind::IsaAddress, type.token};
    case Kind::CharMemory: return {Kind::CharMemoryAddress};
    case Kind::ReadOnlyCharMemory: return {Kind::ReadOnlyCharMemoryAddress};
    case Kind::ByteMemory: return {Kind::ByteMemoryAddress};
    case Kind::ReadOnlyByteMemory: return {Kind::ReadOnlyByteMemoryAddress};
    case Kind::ByteSegment: return {Kind::ByteSegmentAddress};
    case Kind::StringSegment: return {Kind::StringSegmentAddress};
    case Kind::CancelToken: return {Kind::CancelAddress};
    case Kind::AmbientValue: return {Kind::AmbientAddress, type.token};
    case Kind::SpinValue: return {Kind::SpinAddress, type.token};
    case Kind::LockCookie: return {Kind::LockCookieAddress};
    case Kind::LockScope: return {Kind::LockScopeAddress};
    case Kind::WaitOptions: return {Kind::WaitOptionsAddress};
    case Kind::WriteHandler: return {Kind::WriteHandlerAddress};
    case Kind::SpanSplitEnumerator: return {Kind::SpanSplitAddress};
    case Kind::StreamingContext: return {Kind::StreamingAddress};
    case Kind::ChunkEnumerator: return {Kind::ChunkAddress};
    case Kind::SegmentEnumerator: return {Kind::SegmentEnumeratorAddress};
    case Kind::IntImmutableArray: return {Kind::IntImmutableArrayAddress};
    case Kind::IntArrayIterator: return {Kind::IntArrayIteratorAddress};
    case Kind::ArgIterator: return {Kind::ArgIteratorAddress};
    case Kind::ArgumentHandle: return {Kind::ArgumentHandleAddress};
    case Kind::RegexMatchCursor: case Kind::RegexSplitCursor: case Kind::RegexValueMatch:
    case Kind::StringRuneEnumerator: case Kind::SpanRuneEnumerator: case Kind::SpanLineEnumerator:
        return {Kind::TextEnumeratorAddress, static_cast<uint32_t>(type.kind)};
    case Kind::SpanEnumerator: return {Kind::SpanEnumeratorAddress};
    case Kind::ReadOnlySpanEnumerator: return {Kind::ReadOnlySpanEnumeratorAddress};
    case Kind::DependentRoot: return {Kind::DependentRootAddress};
    case Kind::MemoryHandle: return {Kind::MemoryHandleAddress};
    case Kind::MemoryReport: return {Kind::MemoryReportAddress};
    case Kind::GenerationRecord: return {Kind::GenerationRecordAddress};
    case Kind::GenerationView: return {Kind::GenerationViewAddress};
    case Kind::PauseView: return {Kind::PauseViewAddress};
    case Kind::GCHandle: return {Kind::GCHandleAddress};
    case Kind::ModuleHandle: return {Kind::ModuleHandleAddress};
    case Kind::MethodHandle: return {Kind::MethodHandleAddress};
    case Kind::Decimal: return {Kind::DecimalAddress};
    case Kind::NFloatBits: return nfloat_address;
    case Kind::Int128Bits: return {Kind::NativeAddress, 0x102u};
    case Kind::UInt128Bits: return {Kind::NativeAddress, 0x103u};
    case Kind::DateTime: return {Kind::DateTimeAddress};
    case Kind::DateTimeOffset: return {Kind::DateTimeOffsetAddress};
    case Kind::DateOnly: return {Kind::DateOnlyAddress};
    case Kind::TimeOnly: return {Kind::TimeOnlyAddress};
    case Kind::ComplexValue: return complex_number::address_type;
    case Kind::TraceValue: return {Kind::TraceAddress, type.token};
    case Kind::BigValue: return big_integer::address_type;
    case Kind::GeometryValue: return {Kind::GeometryAddress, type.token};
    case Kind::InteropValue: return {Kind::InteropAddress, type.token};
    case Kind::ColorValue: return {Kind::ColorAddress};
    case Kind::JsonOptions: return {Kind::JsonOptionsAddress};
    case Kind::JsonText: return {Kind::JsonTextAddress};
    case Kind::StandardFormat: return {Kind::StandardFormatAddress};
    case Kind::GuidValue: return {Kind::GuidAddress};
    case Kind::IPNetwork: return {Kind::IPNetworkAddress};
    case Kind::SqlScalar: return {Kind::SqlAddress, type.token};
    case Kind::JsonDocOptions: return {Kind::JsonDocOptionsAddress};
    case Kind::JsonNodeSettings: return {Kind::JsonNodeSettingsAddress};
    case Kind::JsonReader: return {Kind::JsonReaderAddress};
    case Kind::JsonReadSettings: return {Kind::JsonReadSettingsAddress};
    case Kind::JsonState: return {Kind::JsonStateAddress};
    case Kind::NullableJsonSettings: return {Kind::NullableJsonSettingsAddress};
    case Kind::JsonElement: return {Kind::JsonElementAddress};
    case Kind::JsonProperty: return {Kind::JsonPropertyAddress};
    case Kind::JsonArrayIter: return {Kind::JsonArrayIterAddress};
    case Kind::JsonObjectIter: return {Kind::JsonObjectIterAddress};
    case Kind::ZoneTransition: return {Kind::ZoneTransitionAddress};
    case Kind::LegacyEntry: return {Kind::LegacyEntryAddress};
    case Kind::EmitCode: return {Kind::EmitAddress};
    case Kind::SymbolValue: return {Kind::SymbolAddress, type.token};
    case Kind::MetadataValue: return {Kind::MetadataAddress, type.token};
    case Kind::OSPlatform: return {Kind::OSPlatformAddress};
    case Kind::NullableBool: return {Kind::NullableBoolAddress};
    case Kind::TimeSpan: return {Kind::TimeSpanAddress};
    case Kind::TaskAwaiter: return {Kind::TaskAwaiterAddress, type.token};
    case Kind::AsyncBuilder: return {Kind::AsyncBuilderAddress, type.token};
    case Kind::ConfiguredTask: return {Kind::ConfiguredTaskAddress, type.token};
    case Kind::ConfiguredAwaiter: return {Kind::ConfiguredAwaiterAddress, type.token};
    case Kind::AsyncMachine: return {Kind::AsyncMachineAddress, type.token};
    case Kind::TaskInline: return {Kind::TaskInlineAddress, type.token};
    case Kind::ValueTaskInt: return {Kind::ValueTaskAddress, type.token};
    case Kind::IntListEnumerator: return {Kind::IntListEnumeratorAddress, type.token};
    case Kind::LinkedListEnumerator: return {Kind::LinkedListEnumeratorAddress, type.token};
    case Kind::IntPair: return {Kind::IntPairAddress, type.token};
    case Kind::ClosedPair: return {Kind::ClosedPairAddress, type.token};
    case Kind::MapCursor: return {Kind::MapCursorAddress, type.token};
    case Kind::Memory: return {Kind::MemoryAddress};
    case Kind::ReadOnlyMemory: return {Kind::ReadOnlyMemoryAddress};
    case Kind::NullableInt: return {Kind::NullableAddress};
    case Kind::NullableNumeric: return {Kind::NullableNumericAddress, type.token};
    case Kind::NullableStruct: return {Kind::NullableStructAddress, type.token};
    case Kind::DelegateEnumerator: return {Kind::DelegateEnumeratorAddress, type.token};
    case Kind::Interpolated: return {Kind::InterpolatedAddress};
    case Kind::AppendHandler: return {Kind::AppendHandlerAddress};
    case Kind::ReflectionScope: return {Kind::ReflectionScopeAddress, type.token};
    case Kind::Rune: return {Kind::RuneAddress};
    case Kind::Segment: return {Kind::SegmentAddress};
    case Kind::BitVector: return {Kind::BitVectorAddress};
    case Kind::BitSection: return {Kind::BitSectionAddress};
    case Kind::IndexValue: return {Kind::IndexAddress};
    case Kind::RangeValue: return {Kind::RangeAddress};
    case Kind::ValueTuple: return {Kind::ValueTupleAddress, type.token};
    default: return {};
    }
}

bool slot_value(Type type) {
    return value_address(type).kind != Kind::Void;
}

bool nullable_integer_address(Type address) {
    return address == Type{Kind::NullableAddress} || address == Type{Kind::NullableNumericAddress, 10} ||
           (address.kind == Kind::NullableNumericAddress && local_nullable_enum(address));
}

bool nullable_local_alias(Type address) {
    return nullable_integer_address(address) || address == Type{Kind::NullableBoolAddress} ||
           (address.kind == Kind::NullableNumericAddress && numeric_query::nullable_i4(address.token));
}

bool machine_awaiter(Type type) {
    return (type.kind == Kind::ConfiguredAwaiter && configured_shape(type.token)) ||
           (type.kind == Kind::TaskAwaiter && (type.token <= 6 || async_awaiter(type)));
}

// A value temporary can be addressed and cleared by MoveNext. It cannot
// stand in for an awaiter in a builder transition.
bool machine_temporary(Type type) {
    return async_result_value(type) || machine_awaiter(type);
}

bool char_span(Type type) {
    return type == Type{Kind::CharSpan} || type == Type{Kind::ReadOnlyCharSpan};
}

bool reference_span(Type type) {
    return type == Type{Kind::ReadOnlyObjectSpan} || type == Type{Kind::ReadOnlyStringSpan} ||
           type == Type{Kind::ObjectSpan} || type == Type{Kind::StringSpan};
}

bool readonly_element(Type type) {
    return type == Type{Kind::ReadOnlyObjectAddress} || type == Type{Kind::ReadOnlyStringAddress};
}

bool writable_reference_element(Type type) {
    return type == Type{Kind::ObjectElementAddress} || type == Type{Kind::StringElementAddress};
}

Type span_address(Type type) {
    if (numeric_span_kind(type.kind) || value_span_kind(type.kind))
        return {Kind::SpanAddress, (type.token << 16) | static_cast<uint32_t>(type.kind)};
    if (type == Type{Kind::ReadOnlySpan, 9} || type == Type{Kind::Span, 9})
        return {Kind::SpanAddress, 0x10000u | static_cast<uint32_t>(type.kind)};
    if (type.kind == Kind::SingleSpan || type.kind == Kind::ReadOnlySingleSpan)
        return {Kind::SingleSpanAddress, static_cast<uint32_t>(type.kind)};
    if (type.kind == Kind::TaskSpan && type.token <= 1) return {Kind::TaskSpanAddress, type.token};
    if (type == Type{Kind::RangeSpan}) return {Kind::RangeSpanAddress, static_cast<uint32_t>(type.kind)};
    if (type == Type{Kind::ReadOnlyObjectSpan} || type == Type{Kind::ObjectSpan})
        return {Kind::ObjectSpanAddress, static_cast<uint32_t>(type.kind)};
    if (type == Type{Kind::ReadOnlyStringSpan} || type == Type{Kind::StringSpan})
        return {Kind::StringSpanAddress, static_cast<uint32_t>(type.kind)};
    if (char_span(type)) return {Kind::CharSpanAddress, static_cast<uint32_t>(type.kind)};
    return {byte_span(type) ? Kind::ByteSpanAddress : Kind::SpanAddress, static_cast<uint32_t>(type.kind)};
}

bool span(Type type) {
    if (value_span_kind(type.kind)) return value_span_array(type) != Kind::Void;
    if (numeric_span_kind(type.kind)) return numeric_span_array(type.token) != Kind::Void;
    if (type == Type{Kind::SingleSpan} || type == Type{Kind::ReadOnlySingleSpan}) return true;
    return type.kind == Kind::Span || type.kind == Kind::ReadOnlySpan || byte_span(type) || char_span(type) ||
           reference_span(type) || type == Type{Kind::RangeSpan} || (type.kind == Kind::TaskSpan && type.token <= 1);
}

bool native_tag(uint32_t tag) {
    return tag == static_cast<uint8_t>(metadata::ElementType::NativeInt) ||
           tag == static_cast<uint8_t>(metadata::ElementType::NativeUInt);
}

bool wide_reference(Type type) {
    return type.kind == Kind::NativeAddress &&
           (!type.token || type.token == 12 || type.token == 13 || tagged_reference(type));
}

Type wide_address(Type type) {
    const uint32_t tag = type.kind == Kind::I64 ? 0u : type.kind == Kind::F32 ? 12u :
                         type.kind == Kind::F64 ? 13u : 0x101u;
    return {Kind::NativeAddress, tag};
}

bool managed(Type type) {
    return type.kind == Kind::ByRef || type.kind == Kind::StructAddress ||
           type.kind == Kind::CharAddress || wide_reference(type);
}

Type address_of(Type type) {
    return type.kind == Kind::Struct ? Type{Kind::StructAddress, type.token} : Type{Kind::ByRef};
}

bool integral(Type type) {
    return type == integer || type.kind == Kind::I64;
}

bool wide_box(Type type) {
    return type == Type{Kind::I64} || type == Type{Kind::U64} || (native_box(type.kind) && !type.token) ||
           type == Type{Kind::F32} || type == Type{Kind::F64};
}

bool local_value(Type type) {
    if (type.kind == Kind::NullableIntegerArray) return true;
    if (local_enum_array(type)) return true;
    if (type == Type{Kind::DoubleArray}) return true;
    if (type.kind == Kind::QueryNumbers || type.kind == Kind::AsyncCursor) return true;
    if (type.kind == Kind::MemoryReport || type.kind == Kind::GenerationRecord ||
        type.kind == Kind::GenerationView || type.kind == Kind::PauseView) return true;
    if (type == root_bind::dependent) return true;
    if (type == Type{Kind::SingleArray} || type == Type{Kind::ULongArray}) return true;
    if (type == Type{Kind::EmitCode}) return true;
    if (type.kind == Kind::TotalOrder) return total_order::valid(type);
    if (type.kind == Kind::IsaValue) return true;
    if (type.kind == Kind::SqlScalar) return true;
    if (type.kind == Kind::TaskService || type.kind == Kind::TaskSource || type.kind == Kind::AsyncMachine ||
        type.kind == Kind::ConfiguredTask || type.kind == Kind::ConfiguredAwaiter ||
        type.kind == Kind::AsyncBuilder) return true;
    if (type.kind == Kind::TaskInline || type.kind == Kind::TaskSpan) return true;
    if (type == Type{Kind::StringInfo} || type == Type{Kind::TextElementEnumerator} ||
        type == Type{Kind::IdnMapping}) return true;
    if (type.kind == Kind::WebEncoder || type == Type{Kind::UnicodeRangeArray}) return true;
    if (type.kind == Kind::IoRecord) return true;
    if (type.kind == Kind::TypeConverter || type.kind == Kind::ConverterValues) return true;
    if (type.kind == Kind::MaskedText) return true;
    if (type.kind == Kind::ReadOnlyBuilder) return true;
    if (type.kind == Kind::VbCollection) return true;
    if (type.kind == Kind::BasicError) return true;
    if (type.kind == Kind::DesignCommand) return true;
    if (type.kind == Kind::BufferCursor) return true;
    if (type.kind == Kind::BufferOwner) return true;
    if (type.kind == Kind::InteropWrapper) return true;
    if (type.kind == Kind::RegexReference) return true;
    if (type.kind == Kind::CalendarReference) return true;
    if (type.kind == Kind::ClaimsReference) return true;
    if (type.kind == Kind::AmbientReference || type.kind == Kind::AmbientValue) return true;
    if (type.kind == Kind::DesignService) return component_model::is_local(type);
    if (type == annotations::context || type == annotations::result || type.kind == Kind::ValidationRules) return true;
    if (access_model::valid(type)) return true;
    if (type == Type{Kind::LegacyZone} || type == Type{Kind::LegacyDaylight}) return true;
    if (cert_data::valid(type)) return true;
    if (type.kind == Kind::DateFormatInfo) return true;
    if (type.kind == Kind::DateZoneInfo) return true;
    if (type.kind == Kind::ZoneRule || type.kind == Kind::ZoneRuleArray) return true;
    if (type.kind == Kind::TimeSpanArray) return true;
    if (type.kind == Kind::SyncPrimitive) return true;
    if (type.kind == Kind::SyncArray || type.kind == Kind::SpinValue) return true;
    if (type == Type{Kind::LockCookie}) return true;
    if (type == Type{Kind::LockScope} || type == Type{Kind::WaitOptions}) return true;
    if (type.kind == Kind::XmlSettings) return true;
    if (type == Type{Kind::SqlByteBuffer} || type == Type{Kind::SqlCharBuffer}) return true;
    if (type.kind == Kind::DataContainer) return true;
    if (type.kind == Kind::DbCommon) return true;
    if (type.kind == Kind::ProcessStartInfo) return true;
    if (type.kind == Kind::TraceListeners || type.kind == Kind::IntEnumerable ||
        type.kind == Kind::IntOrdered) return true;
    if (type.kind == Kind::TaskArray || type.kind == Kind::TaskValue ||
        type.kind == Kind::TaskAwaiter || type.kind == Kind::ValueTaskInt ||
        list_container(type.kind) || type.kind == Kind::IntList || closed_list(type) || ref_queue(type) ||
        type.kind == Kind::IntListEnumerator || type.kind == Kind::LinkedListEnumerator) return true;
    if (type.kind == Kind::MemoryHandle || type.kind == Kind::GCHandle ||
        type.kind == Kind::MethodHandle || type.kind == Kind::ModuleHandle || type.kind == Kind::RuntimeModule ||
        type.kind == Kind::SpanEnumerator || type.kind == Kind::ReadOnlySpanEnumerator ||
        type.kind == Kind::BooleanList || type.kind == Kind::BooleanArray) return true;
    // Assembly snapshots and deferred queries are invocation-owned handles.
    // Their element identity is validated separately for every method.
    return type.kind == Kind::ArgIterator || type.kind == Kind::ArgumentHandle ||
           type.kind == Kind::ChunkEnumerator || type.kind == Kind::SegmentEnumerator ||
           type.kind == Kind::CompareInfo ||
           type.kind == Kind::SpanSplitEnumerator || type.kind == Kind::RangeArray ||
           type.kind == Kind::WriteHandler || type.kind == Kind::StringRuneEnumerator ||
           type.kind == Kind::RegexMatchCursor || type.kind == Kind::RegexSplitCursor ||
           type.kind == Kind::RegexValueMatch ||
           type.kind == Kind::SpanRuneEnumerator || type.kind == Kind::SpanLineEnumerator ||
           type == Type{Kind::SystemArray} || type.kind == Kind::LongArray ||
           type.kind == Kind::ReadOnlyArray || type.kind == Kind::ArrayEnumerator ||
           type.kind == Kind::ITuple || type.kind == Kind::CharEnumerator ||
           type.kind == Kind::MethodInfo || type.kind == Kind::IntComparer ||
           type.kind == Kind::ExceptionMethod || type.kind == Kind::ExceptionData ||
           type.kind == Kind::NativePair || type.kind == Kind::ReflectionScope ||
           type.kind == Kind::Interpolated || type.kind == Kind::AppendHandler ||
           type.kind == Kind::ValueTuple || type.kind == Kind::DelegateEnumerator;
}

bool transient(Type type) {
    if (type.kind == Kind::BoxAddress) return true;
    if (type.kind == Kind::SpanElementAddress || type.kind == Kind::NarrowElementAddress) return true;
    if (type.kind == Kind::StructReferenceAddress || type.kind == Kind::StaticReferenceAddress) return true;
    if (type.kind == Kind::NullableNumericAddress || type.kind == Kind::NullableStructAddress) return true;
    if (type.kind == Kind::MemoryReportAddress || type.kind == Kind::GenerationRecordAddress ||
        type.kind == Kind::GenerationViewAddress || type.kind == Kind::PauseViewAddress ||
        type.kind == Kind::GenerationItem || type.kind == Kind::PauseItem) return true;
    if (type.kind == Kind::SingleAddress || type.kind == Kind::SingleSpanAddress) return true;
    if (type.kind == Kind::StandardFormatAddress) return true;
    if (type.kind == Kind::HttpRecordRef) return true;
    if (type.kind == Kind::IsaAddress) return true;
    if (type.kind == Kind::SymbolAddress) return true;
    if (type.kind == Kind::MetadataAddress) return true;
    if (type.kind == Kind::AsyncMachineAddress || type.kind == Kind::AsyncBuilderAddress ||
        type.kind == Kind::ConfiguredAwaiterAddress || type.kind == Kind::ConfiguredTaskAddress) return true;
    if (type.kind == Kind::LiteralOwner || type.kind == Kind::DecimalAddress || type.kind == Kind::DateTimeAddress ||
        type.kind == Kind::TaskAwaiterAddress || type.kind == Kind::ValueTaskAddress ||
        type.kind == Kind::TaskInlineAddress || type.kind == Kind::TaskElementAddress ||
        type.kind == Kind::TaskSpanAddress ||
        type.kind == Kind::IntListEnumeratorAddress ||
           type.kind == Kind::LinkedListEnumeratorAddress ||
           type.kind == Kind::IntPairAddress || type.kind == Kind::ClosedPairAddress || type.kind == Kind::MapCursorAddress ||
        type.kind == Kind::TimeSpanAddress || type.kind == Kind::NullableBoolAddress) return true;
    if (type.kind == Kind::BufferCursorAddress) return true;
    if (type.kind == Kind::VoidType || type.kind == Kind::PinPointer ||
        type.kind == Kind::DependentRootAddress ||
        type.kind == Kind::MemoryHandleAddress || type.kind == Kind::GCHandleAddress ||
        type.kind == Kind::ModuleHandleAddress || type.kind == Kind::MethodHandleAddress ||
        type.kind == Kind::SpanEnumeratorAddress || type.kind == Kind::ReadOnlySpanEnumeratorAddress) return true;
    if (type.kind == Kind::ByteMemoryAddress || type.kind == Kind::ReadOnlyByteMemoryAddress ||
        type.kind == Kind::ByteSegmentAddress || type.kind == Kind::StringSegmentAddress || type.kind == Kind::IPAddressAddress ||
        type.kind == Kind::IPEndPointAddress ||
        type.kind == Kind::DateTimeOffsetAddress || type.kind == Kind::DateOnlyAddress || type.kind == Kind::TimeOnlyAddress ||
        type.kind == Kind::ComplexAddress ||
        type.kind == Kind::TraceAddress ||
        type.kind == Kind::BigAddress ||
        type.kind == Kind::GeometryAddress || type.kind == Kind::ColorAddress || type.kind == Kind::GuidAddress ||
        type.kind == Kind::IPNetworkAddress ||
        type.kind == Kind::PhysicalAddressRef ||
        type.kind == Kind::SqlAddress ||
        type.kind == Kind::InteropAddress || type.kind == Kind::InteropPartAddress ||
        type.kind == Kind::InteropIntegerAddress ||
        type.kind == Kind::JsonDocOptionsAddress || type.kind == Kind::JsonElementAddress ||
        type.kind == Kind::JsonNodeSettingsAddress || type.kind == Kind::NullableJsonSettingsAddress ||
        type.kind == Kind::JsonReaderAddress || type.kind == Kind::JsonReadSettingsAddress || type.kind == Kind::JsonStateAddress ||
        type.kind == Kind::JsonPropertyAddress || type.kind == Kind::JsonArrayIterAddress ||
        type.kind == Kind::JsonObjectIterAddress ||
        type.kind == Kind::JsonOptionsAddress || type.kind == Kind::JsonTextAddress ||
        type.kind == Kind::ZoneTransitionAddress ||
        type.kind == Kind::DateZoneInfoAddress ||
           type.kind == Kind::LegacyEntryAddress ||
        type.kind == Kind::EmitAddress) return true;
    if (type.kind == Kind::UriAddress || type.kind == Kind::BoxedOSPlatform ||
        type.kind == Kind::ByteAddress || type.kind == Kind::U64 || type.kind == Kind::BoxedDecimal ||
        type.kind == Kind::OSPlatformAddress ||
        type.kind == Kind::SegmentEnumeratorAddress || type.kind == Kind::BoxedInterval ||
           type.kind == Kind::BitVectorAddress || type.kind == Kind::BitSectionAddress ||
        type.kind == Kind::IntArrayIteratorAddress || type.kind == Kind::IntImmutableArrayAddress ||
        type.kind == Kind::ChunkAddress || type.kind == Kind::CompareInfoAddress ||
        type.kind == Kind::StreamingAddress || type.kind == Kind::ArgIteratorAddress ||
        type.kind == Kind::ArgumentHandleAddress || type.kind == Kind::RangeSpanAddress ||
        type.kind == Kind::SpanSplitAddress ||
        type.kind == Kind::ObjectSpanAddress || type.kind == Kind::StringSpanAddress ||
        type.kind == Kind::ReadOnlyObjectAddress || type.kind == Kind::ReadOnlyStringAddress ||
        type.kind == Kind::ObjectElementAddress || type.kind == Kind::StringElementAddress ||
        type.kind == Kind::TextEnumeratorAddress || type.kind == Kind::WriteHandlerAddress ||
        type.kind == Kind::CharMemoryAddress || type.kind == Kind::ReadOnlyCharMemoryAddress ||
        type.kind == Kind::CancelAddress || type.kind == Kind::PrimitiveArray ||
        type.kind == Kind::AmbientAddress ||
           type.kind == Kind::SpinAddress || type.kind == Kind::LockCookieAddress ||
           type.kind == Kind::LockScopeAddress || type.kind == Kind::WaitOptionsAddress ||
        type.kind == Kind::DelegateEnumeratorAddress || type.kind == Kind::MemoryAddress ||
        type.kind == Kind::ReadOnlyMemoryAddress ||
        type.kind == Kind::NullableAddress || type.kind == Kind::ReflectionScopeAddress ||
        type.kind == Kind::CharSpanAddress || type.kind == Kind::InterpolatedAddress ||
        type.kind == Kind::AppendHandlerAddress || type.kind == Kind::BinarySpan ||
        type.kind == Kind::BinaryReadOnlySpan) return true;
    return type.kind == Kind::RuneAddress || type.kind == Kind::SegmentAddress ||
           type.kind == Kind::ValueTupleAddress || type.kind == Kind::IndexAddress ||
           type.kind == Kind::RangeAddress || type.kind == Kind::ByteSpanAddress ||
           type.kind == Kind::StackPtr || type.kind == Kind::TypedRef || type.kind == Kind::TypedRefAddress ||
           type.kind == Kind::TypeHandle || type.kind == Kind::ReferenceAddress ||
           type.kind == Kind::NativeAddress || type.kind == Kind::RuntimeType ||
           type.kind == Kind::ReadOnlyDelegateSpan;
}

bool floating(Type type) {
    return type.kind == Kind::F32 || type.kind == Kind::F64;
}

// Void marks a variable without definite assignment. Only the verifier
// associates source identities with addresses and pointers, never the VM.
enum class SuspendedException { None, Caught, Reloaded };

enum class JsonSlice : uint8_t { Whole, Prefix, Suffix };

struct Slot {
    Type type;
    Lifetime lifetime = Lifetime::None;
    Access access = Access::Direct;
    bool uninitialized_this = false;
    size_t origin = 0; // One-based variable index for in-place initialization.
    bool may_be_boxed = false; // Survives widening to an interface or object slot.
    bool may_be_exception = false;
    bool native = false; // Native-width stack arithmetic, never an ordinary I8 local.
    bool virtual_pointer = false;
    bool current_this = false;
    bool slot_address = false; // Direct ldarga/ldloca, not a field or array element.
    uint32_t boxed_enum = 0; // Retain identity only while every incoming path proves it.
    uint32_t linked_box = 0; // Exact CoreLib TypeDef of a private interface receiver.
    // Primitive IConvertible sources use the low bits. Rune participates
    // only in the span formatting interfaces.
    static constexpr uint16_t rune_box = 1u << 15;
    uint16_t box_sources = 0; // Proven application receiver kinds. Zero includes unknown or null.
    bool zero = false; // Proven ldc.i4.0 or its native conversion.
    bool writable_rest = false; // Only a projected tuple field of a writable slot.
    bool boxed_geometry = false; // Only while all incoming paths prove the boxed family.
    uint32_t machine_field = 0; // A field address retains the containing machine's origin.
    bool database_value = false; // A database scalar or DBNull, checked again at use.
    bool machine_reference = false; // Proven class identity, only on an async machine local.
    bool out_written = false; // A borrowed out argument was written on every incoming path.
    uint8_t out_argument = 0; // One-based local out parameter, distinct from a direct slot address.
    bool declared_native = false; // Storage identity only. Does not prove a native pointer conversion.
    bool array_u64 = false; // Bounded element of invocation-owned UInt64 storage.
    uint8_t address_element = 0; // Retain exact storage when the address kind erases width or signedness.
    uint8_t integer_variable = 0; // Original generic variable of a direct integer address.
    SuspendedException suspended = SuspendedException::None;
    uint32_t cursor_owner = 0; // A proven imported sequence or enumerator in an interface local.
    uint8_t numeric_argument = 0; // Exact local declaration for forwarding a numeric reference.
    bool default_order = false; // Unaddressed IComparer<int> local proven to hold the singleton or null.
    JsonSlice json_slice = JsonSlice::Whole;
};

Slot exception_slot(Type type) {
    Slot slot{type};
    slot.may_be_exception = true;
    if (type == root_object) slot.suspended = SuspendedException::Caught;
    return slot;
}

// The original stream buffer is a read-only source. A nonempty snapshot
// cannot escape until its independent allocation has received the full copy.
enum class SnapshotState : uint8_t { None, Empty, Allocated, Stored, Copied };

struct State {
    std::vector<Slot> variables;
    std::vector<Slot> stack;
    bool needs_ctor = false;
    uint32_t initialized_fields = 0;
    SnapshotState snapshot = SnapshotState::None;
};

struct Entry {
    State state;
    bool queued = false;
};

// A single finally can run for many independent leaves and for exceptional
// unwinding. Keep the continuation as part of the dataflow key. In particular
// a handler may change a byref local before normal control flow resumes.
using Path = std::pair<uint32_t, uint32_t>; // pc, continuation ID (zero outside cleanup)
struct Continuation {
    const Handler* cleanup;
    Path next;
};
constexpr uint32_t unwinding = UINT32_MAX;

class Verifier {
public:
    Verifier(const Module& module, const Plan& plan, const Function& function, const LinkedFunction* linked,
             const InstanceBindings* bindings, uint32_t projected_owner)
        : module_(module), plan_(plan), function_(function), method_(*function.method), linked_(linked),
          bindings_(bindings), projected_owner_(projected_owner) {}

    void run() {
        if (function_.code.empty()) {
            reject("empty method body");
        }
        const auto& sig = function_.signature;
        const bool value_ctor = linked_ && method_.name == ".ctor";
        if (linked_) {
            if (plan_.image != &module_.image || function_.origin != &module_.image ||
                plan_.entry != method_.token || function_.locals.size() != method_.local_count ||
                &definition(method_.token) != &method_ || lookup(module_.owners, method_.token) != function_.owner ||
                !indirect::equal(sig, linked_->slots.signature) ||
                sig.parameters.size() != linked_->slots.parameters.size() ||
                (value_ctor && !valid_value_ctor(*linked_)) ||
                ((!value_ctor || linked_->thread_handle_ctor()) && !linked_definition())) {
                reject("invalid linked method definition");
            }
            // A filter can retain the dispatch handle in an ordinary user local.
            if (std::any_of(function_.locals.begin(), function_.locals.end(), [](Type type) {
                    return type.kind == Kind::ExceptionDispatch;
                }) && (!linked_->arguments.empty() || sig.instance || linked_core_module(module_) ||
                       function_.locals != module_.locals(method_)))
                reject("invalid linked dispatch declaration");
            // Ordinary linked Decimal locals may lend an address. Recheck the
            // original declaration once, before accepting any projected slot.
            if (!sig.instance && linked_->arguments.empty() &&
                std::find(function_.locals.begin(), function_.locals.end(), Type{Kind::Decimal}) !=
                    function_.locals.end() && !linked_core_module(module_) &&
                function_.locals != module_.locals(method_))
                reject("linked Decimal local declaration mismatch");
        } else if (function_.origin) {
            remote_owner_ = &check_remote_frame(module_, plan_, function_);
        }
        const auto& declaring = remote_owner_ ? *remote_owner_ : check_owner(function_.owner, function_.owner_instance);
        if ((method_.calling_convention & 0x0fu) == 5) {
            const auto& source = definition(method_.token);
            if (source.calling_convention != 5 || method_.calling_convention != 5 ||
                !(source.flags & 0x10u) || sig.instance || sig.result != integer ||
                sig.parameters.size() != source.parameter_count ||
                !std::all_of(sig.parameters.begin(), sig.parameters.end(), [](Type t) { return t == integer; }) ||
                lookup(module_.owners, method_.token) != function_.owner) {
                reject("invalid vararg definition");
            }
            // Verify raw I4 types before trusting the normalized stack slots.
            const auto original = module_.signature(method_.token);
            if (original.instance || original.result != sig.result || original.parameters != sig.parameters) {
                reject("vararg definition signature mismatch");
            }
        }
        if (method_.name == ".cctor" &&
            (declaring.initializer != method_.token || sig.instance || !sig.parameters.empty() ||
             sig.result.kind != Kind::Void)) {
            reject("invalid type initializer binding");
        }
        check_declared_type(sig.result);
        if (linked_ && sig.result.kind == Kind::IntPair &&
            (!metadata::record_shape::is_pair(linked_->slots.result) ||
             linked_record_type(linked_->slots.result) != sig.result)) reject("invalid linked pair result");
        constexpr Type thread{Kind::SyncPrimitive, sync_primitive::ActiveThread};
        if (sig.result == thread ||
            std::find(sig.parameters.begin(), sig.parameters.end(), thread) != sig.parameters.end()) {
            if (linked_ ? (!linked_->current_thread() && !linked_->current_thread(true) && !linked_->thread_keep_alive()) :
                declaring.generic || plan_.entry == method_.token ||
                !indirect::equal(sig, module_.signature(method_.token))) {
                reject("invalid managed thread method signature");
            }
        }
        constexpr Type stopwatch{Kind::Stopwatch};
        if (sig.result == stopwatch ||
            std::find(sig.parameters.begin(), sig.parameters.end(), stopwatch) != sig.parameters.end()) {
            if (linked_ || declaring.generic || plan_.entry == method_.token ||
                !indirect::equal(sig, module_.signature(method_.token))) {
                reject("invalid Stopwatch method signature");
            }
        }
        const auto closed_kickoff = !linked_ && !sig.instance && !function_.method_arguments.empty()
            ? closed_async::scope(module_, function_) : 0;
        if (closed_kickoff && !valid_closed_integer_signature(module_, function_))
            reject("invalid closed async signature");
        const bool task_return = (sig.result == Type{Kind::TaskValue} ||
                                  (sig.result.kind == Kind::TaskValue && async_scalar(sig.result)) ||
                                  async_result_value(sig.result) ||
                                  sig.result == Type{Kind::ValueTaskInt, 1} ||
                                  sig.result == apm_result) &&
            plan_.entry != method_.token &&
            (closed_kickoff ? async_builder_result(async_machine_builder(module_, closed_kickoff)) == sig.result
                            : module_.signature(method_.token).result == sig.result);
        // IEnumerable<int> and System.Array may carry invocation-owned storage.
        // Never publish it through the entry point or a foreign frame.
        const bool sequence_slot = !linked_ && plan_.entry != method_.token && !sig.instance;
        // The handle denotes a reference in this invocation's IntLists.
        // Recheck the entire local signature before a callee can return it.
        constexpr Type list_type{Kind::IntList};
        Signature list_slots;
        const bool list_owner = function_.owner_instance && declaring.generic &&
            (projected_owner_ & 0xff000000u) == imported_instance_tag &&
            function_.declaring_arguments.size() == 1 && function_.declaring_arguments.front() == integer;
        const bool list_generic = method_.calling_convention == 0x10 &&
            function_.method_arguments.size() == 1 && function_.method_arguments.front() == integer;
        const bool closed_list = sequence_slot && bindings_ && projected_owner_ && !function_.origin &&
            plan_.image == &module_.image && (list_generic || list_owner) &&
            (list_owner || (!declaring.generic && !function_.owner_instance && function_.declaring_arguments.empty())) &&
            (list_generic || (!method_.calling_convention && function_.method_arguments.empty())) &&
            &definition(method_.token) == &method_ && lookup(module_.owners, method_.token) == function_.owner &&
            (method_.flags & 7u) == 6 && linked_static_body(method_) && !method_.has_sections &&
            imported_list_signature(module_, method_.token, list_slots, list_generic,
                                    list_owner ? projected_owner_ : 0) && indirect::equal(sig, list_slots);
        // The projected receiver and the closed owner identity are checked
        // below against the original instance MethodDef, including its !0.
        const bool receiver_list = list_owner && bindings_ && !linked_ && !function_.origin && sig.instance &&
            plan_.image == &module_.image && plan_.entry != method_.token && function_.method_arguments.empty() &&
            imported_list_instance(module_, method_.token, integer, list_slots) && indirect::equal(sig, list_slots);
        const bool list_method = receiver_list || closed_list || (!linked_ && !function_.origin && !function_.owner_instance &&
            plan_.image == &module_.image && plan_.entry != method_.token &&
            (sig.result == list_type || (sig.instance &&
             std::find(sig.parameters.begin(), sig.parameters.end(), list_type) != sig.parameters.end())) &&
            &definition(method_.token) == &method_ &&
            !declaring.generic && !declaring.is_interface && !declaring.delegate && !declaring.value_type &&
            (!sig.instance || declaring.instance_supported) &&
            method_.calling_convention == (sig.instance ? 0x20u : 0u) &&
            sig.instance == !(method_.flags & 0x10u) && function_.method_arguments.empty() &&
            function_.declaring_arguments.empty() && lookup(module_.owners, method_.token) == function_.owner &&
            indirect::equal(sig, module_.signature(method_.token)));
        // The numeric pools live for this invocation. A static method may
        // forward an exact T[] to another frame sharing those pools. Only
        // private reflection permits a vector entry, with a separate check
        // on the actual returned allocation before it can leave the image.
        const auto vector_slot = [&](Type type) {
            if (linked_ && !linked_->arguments.empty() && linked_vector_type(type))
                return valid_linked_closure(*linked_);
            if (type.kind == Kind::NullableIntegerArray) {
                // Array handles stay in this invocation's pool. A concrete
                // local receiver can pass or return them just like a static
                // helper. Neither the entry nor a projected body owns them.
                return exact_array(type) && !linked_ && !function_.origin && !function_.owner_instance &&
                       plan_.entry != method_.token && plan_.image == &module_.image &&
                       !declaring.generic && !declaring.is_interface &&
                       (!sig.instance || (!declaring.value_type && !declaring.delegate &&
                                         declaring.instance_supported && !(method_.flags & 0x40u))) &&
                       function_.method_arguments.empty() && function_.declaring_arguments.empty() &&
                       sig.instance == !(method_.flags & 0x10u) && method_.signature_size &&
                       method_.calling_convention == (sig.instance ? 0x20u : 0u) &&
                       &definition(method_.token) == &method_ && lookup(module_.owners, method_.token) == function_.owner &&
                       indirect::equal(sig, module_.signature(method_.token));
            }
            const bool local_enum = local_enum_array(type);
            if (local_enum && (plan_.entry == method_.token || declaring.generic || function_.owner_instance))
                return false;
            if ((!local_enum && !LinkedArrayEmpty::supported(type)) || linked_ || function_.origin || sig.instance ||
                !(method_.flags & 0x10u) || plan_.image != &module_.image ||
                &definition(method_.token) != &method_ || lookup(module_.owners, method_.token) != function_.owner)
                return false;
            if (plan_.entry == method_.token && (!sig.parameters.empty() || !plan_.dependencies ||
                !plan_.dependencies->private_array_entry(method_))) return false;
            if (local_enum && (method_.calling_convention || LinkedArrayEmpty::scope(function_)))
                return valid_closed_integer_signature(module_, function_);
            return LinkedArrayEmpty::scope(function_) || indirect::equal(sig, module_.signature(method_.token));
        };
        const bool task_projection = linked_ && (linked_->task_stream() || linked_->task_helper() ||
                                                  linked_->flush_worker() || linked_->apm_worker()) &&
            (((linked_->flush_worker() || linked_->apm_worker()) &&
              (sig.result.kind == Kind::TaskService || sig.result.kind == Kind::AsyncResult)) ||
             sig.result.kind == Kind::TaskValue || sig.result == Type{Kind::CancelToken} ||
             ((linked_->async_memory() || linked_->value_factory()) && sig.result.kind == Kind::ValueTaskInt));
        // The tuple pool outlives all local frames in this invocation. Only
        // exact MethodDef slots, including closed local static specializations,
        // can carry its immutable payload between them.
        const auto tuple_slot = [](Type type) {
            return type.kind == Kind::ValueTuple &&
                ((type.token >= 1 && type.token <= 21) || metadata::record_shape::is_tuple(type.token));
        };
        const bool local_tuple = !linked_ && !function_.origin && !function_.owner_instance &&
            plan_.entry != method_.token && plan_.image == &module_.image &&
            (tuple_slot(sig.result) || std::any_of(sig.parameters.begin(), sig.parameters.end(), tuple_slot)) &&
            !declaring.generic && !declaring.is_interface && !declaring.delegate &&
            (!sig.instance || (!declaring.value_type && declaring.instance_supported)) &&
            function_.declaring_arguments.empty() &&
            sig.instance == !(method_.flags & 0x10u) && method_.signature_size &&
            &definition(method_.token) == &method_ && lookup(module_.owners, method_.token) == function_.owner &&
            (function_.method_arguments.empty()
                ? method_.calling_convention == (sig.instance ? 0x20u : 0u) &&
                  indirect::equal(sig, module_.signature(method_.token))
                : valid_closed_integer_signature(module_, function_));
        const bool stream_return = linked_
            ? linked_->sync_factory() && sig.result == io_record::stream_type && valid_linked_internal(*linked_)
            : (sig.result == io_record::stream_type || sig.result == io_record::memory_stream) &&
              plan_.entry != method_.token && module_.signature(method_.token).result == sig.result;
        const bool binder_override = (sig.result == dynamic_detail::meta || sig.result == dynamic_detail::expression) &&
            dynamic_override(module_, method_.token, sig) && lookup(module_.owners, method_.token) == function_.owner;
        const bool manager_override = memory_manager_base(module_, declaring.base) &&
            lookup(module_.owners, method_.token) == function_.owner &&
            memory_manager_override(module_, method_.token, sig);
        if (symbols::frame_only(sig.result)) reject("metadata reader return would escape its frame");
        // A reflected type is a plan-local identity, not a native address.
        // A static specialization may return it only to its same-module caller.
        const bool type_return = sig.result == Type{Kind::RuntimeType} &&
            ((sequence_slot && (!function_.method_arguments.empty() || !function_.declaring_arguments.empty())) ||
             (linked_ && linked_->type_from_handle()));
        const bool field_return = sig.result == object_field_address && !linked_ && !sig.instance &&
            !method_.calling_convention && (method_.flags & 0x10u) && method_.signature_size &&
            plan_.entry != method_.token && !declaring.generic && !declaring.is_interface &&
            indirect::equal(sig, module_.signature(method_.token));
        const bool direct_type_result = sequence_slot && sig.result == Type{Kind::RuntimeType} &&
            !method_.calling_convention && (method_.flags & 0x10u) && method_.signature_size &&
            !declaring.generic && !declaring.is_interface && indirect::equal(sig, module_.signature(method_.token));
        // Local static helpers share the image's loader IDs and root scan.
        // Verify the complete MethodDef before admitting these references.
        const auto local_static_slot = [&](Type type) {
            return (type == Type{Kind::RuntimeModule} || type == member_query::type ||
                    type == member_query::array(member_query::type) ||
                    type == int_order_slot || nullable_order_tag(type) || order_interface_receiver(type) != Type{}) &&
                sequence_slot && !function_.origin &&
                !function_.owner_instance && function_.method_arguments.empty() &&
                function_.declaring_arguments.empty() && !declaring.generic && !declaring.is_interface &&
                !method_.calling_convention && (method_.flags & 0x10u) && method_.signature_size &&
                plan_.image == &module_.image && &definition(method_.token) == &method_ &&
                lookup(module_.owners, method_.token) == function_.owner &&
                indirect::equal(sig, module_.signature(method_.token));
        };
        if (sig.result.kind == Kind::SafeSerializationEvent ||
            (transient(sig.result) && !wide_reference(sig.result) && !field_return && !type_return && !direct_type_result &&
             !(linked_ && (linked_->json_span_empty() ||
                           (linked_->reader_iteration() && sig.result == Type{Kind::ReadOnlyByteSpan})))) ||
            sig.result.kind == Kind::Function || (carries_pointer(sig) && !pointer_method(method_, sig)) ||
            sig.result.kind == Kind::DelegateArray ||
            (local_handle(sig.result) && !local_static_slot(sig.result) && !binder_override &&
             !((task_return || task_projection) && sig.result == apm_result)) ||
            (local_value(sig.result) && sig.result != thread && sig.result.kind != Kind::LinkedListEnumerator &&
             !task_return && !stream_return && !task_projection &&
             !vector_slot(sig.result) && !local_static_slot(sig.result) &&
             !(list_method && sig.result == list_type) &&
             !(sequence_slot && (sig.result == Type{Kind::IntEnumerable} || sig.result == Type{Kind::SystemArray})) &&
             !(manager_override && sig.result == Type{Kind::MemoryHandle}) &&
             !(linked_ && linked_->sincos_pair() && valid_linked_internal(*linked_)) &&
             !(sig.result.kind == Kind::ValueTuple &&
               ((sig.result.token >= 1 && sig.result.token <= 21) ||
                (local_tuple && tuple_slot(sig.result)) ||
                (linked_ && metadata::record_shape::is_tuple(sig.result.token) &&
                 sig.result == linked_record_type(linked_->slots.result)))))) {
            reject("unsupported transient return type", 5);
        }
        if (method_.name == ".ctor" && (!sig.instance || sig.result.kind != Kind::Void)) {
            reject("invalid instance constructor signature");
        }
        State initial;
        const auto machine = closed_async::owner(function_);
        const bool move_next = sig.instance && !linked_ && async_machine_type(module_, machine);
        const bool value_body = !move_next && sig.instance && !linked_ && !remote_owner_ && declaring.generic &&
            (method_.flags & 0x40u) && (declaring.base >> 24) == 1 &&
            runtime_type(module_, declaring.base & 0xffffffu, "ValueType");
        bool writable_payload = false;
        if (sig.instance) {
            if (linked_) {
                declared_.push_back(linked_->receiver);
                initial.needs_ctor = value_ctor && !((linked_->exception_initializer() || linked_->sync_initializer()) &&
                                                      method_.type == "System.Object");
            } else if (value_body) {
                const auto& types = function_.declaring_arguments;
                const auto& identity = lookup(plan_.closed_owners, function_.owner_instance).identity;
                if (types.size() != 1 || identity.size() != 2 || identity.front() != function_.owner ||
                    identity.back() != ((static_cast<uint64_t>(types.front().kind) << 32) | types.front().token) ||
                    &definition(method_.token) != &method_ || lookup(module_.owners, method_.token) != function_.owner ||
                    method_.calling_convention != (function_.method_arguments.empty() ? 0x20u : 0x30u))
                    reject("invalid constrained value body");
                const auto value = constrained_value_type(module_, function_.owner, types);
                if (!closed_static_receiver(value)) reject("invalid constrained value type");
                writable_payload = nullable_receiver(function_, value) || boxed_callback(function_, value);
                root_layout(value);
                declared_.push_back(address_of(value));
            } else if (declaring.generic && declaring.is_interface) {
                // The caller proves membership in the exact closed slot.
                // Never expose an open interface TypeDef as a receiver.
                const auto& identity = lookup(plan_.closed_owners, function_.owner_instance).identity;
                const auto& args = function_.declaring_arguments;
                const auto convention = function_.method_arguments.empty() ? 0x20u : 0x30u;
                if (args.empty() || identity.size() != args.size() + 1 || identity.front() != function_.owner ||
                    &definition(method_.token) != &method_ || method_.calling_convention != convention ||
                    (method_.flags & 0x450u) != 0x40u || lookup(module_.owners, method_.token) != function_.owner)
                    reject("invalid closed interface body");
                for (size_t i = 0; i < args.size(); ++i)
                    if (identity[i + 1] != ((static_cast<uint64_t>(args[i].kind) << 32) | args[i].token))
                        reject("invalid closed interface arguments");
                declared_.push_back({Kind::Object});
            } else if (move_next) {
                if (method_.token != async_move_next(module_, machine) ||
                    lookup(module_.owners, method_.token) != function_.owner ||
                    sig.result != Type{} || !sig.parameters.empty()) reject("invalid async body");
                if (const auto* scalar = closed_async::family(machine)) {
                    const auto& id = lookup(plan_.closed_owners, function_.owner_instance).identity;
                    if (closed_async::scope(module_, function_) != machine || id.size() != 2 ||
                        id.front() != function_.owner ||
                        id.back() != (static_cast<uint64_t>(scalar->payload.kind) << 32) ||
                        &definition(method_.token) != &method_ ||
                        closed_locals(module_, method_, {}, function_.declaring_arguments) != function_.locals)
                        reject("invalid closed async body");
                }
                declared_.push_back({Kind::AsyncMachineAddress, machine});
                // A managed address can outlive a store into its local. Do not
                // retain the proof through an aliased object local.
                for (const auto& ins : function_.code) {
                    if (ins.op == 0x12 || ins.op == 0xfe0d) addressed_locals_.insert(ins.operand);
                }
            } else {
                Type owner{};
                if (!function_.owner_instance) {
                    owner = module_.type(function_.owner);
                } else if (method_.name == ".ctor" &&
                           (projected_owner_ & 0xff000000u) != imported_instance_tag) {
                    owner = constructor_receiver(function_);
                } else {
                    const auto& types = function_.declaring_arguments;
                    const auto& closed = lookup(plan_.closed_owners, function_.owner_instance);
                    if (!matches_closed_owner(closed.identity, function_.owner, types))
                        reject("invalid closed constructor receiver");
                    const auto derived = derived_receiver(module_, function_);
                    if (bindings_ && (projected_owner_ & 0xff000000u) == imported_instance_tag) {
                        owner = imported_instance_receiver(module_, function_.owner, types);
                    } else if (!projected_owner_ && derived != Type{}) {
                        owner = derived;
                    } else if (types.size() == 1) {
                        owner = closed_instance_type(module_, function_.owner, types.front());
                        if (owner == Type{}) owner = closed_constructor_type(module_, function_.owner, types);
                    }
                    if (owner == Type{}) reject("invalid closed constructor receiver");
                    if (method_.name == "Finalize" && (projected_owner_ & 0xff000000u) != imported_instance_tag) {
                        check_closed_finalizer(owner);
                    } else if (method_.name != ".ctor") {
                        const bool local_closed_instance = !projected_owner_ && !linked_ &&
                            &definition(method_.token) == &method_ &&
                            lookup(module_.owners, method_.token) == function_.owner &&
                            valid_local_instance_body(module_, method_, types, function_.method_arguments,
                                                      sig, function_.locals, function_.storage);
                        if (local_closed_instance) {
                            if (closed_static_receiver(owner)) root_layout(owner);
                        } else {
                            const bool instance_method = (projected_owner_ & 0xff000000u) == imported_instance_tag ||
                                (!projected_owner_ && derived != Type{} && !function_.method_arguments.empty());
                            Signature expected{};
                            if (!bindings_ || &definition(method_.token) != &method_ ||
                                lookup(module_.owners, method_.token) != function_.owner ||
                                function_.method_arguments.size() > imported_method_arity_limit ||
                                !((instance_method && imported_instance_signature(
                                        module_, method_, types, expected, function_.method_arguments)) ||
                                  (projected_owner_ && function_.method_arguments.size() <= 1 && bindings_->cursor_signature(
                                        module_, plan_, function_, projected_owner_, expected))) ||
                                !indirect::equal(expected, sig))
                                reject("invalid imported closed receiver");
                        }
                    }
                }
                declared_.push_back(owner.kind == Kind::Struct ? address_of(owner) : owner);
                initial.needs_ctor = method_.name == ".ctor" && owner.kind != Kind::Struct;
            }
        }
        declared_.insert(declared_.end(), sig.parameters.begin(), sig.parameters.end());
        arguments_ = declared_.size();
        declared_.insert(declared_.end(), function_.locals.begin(), function_.locals.end());
        read_storage_tags();
        if (!linked_) {
            parameters_ = directions(method_, sig, &function_);
            // Param.Sequence excludes this. Only the callee's variable array
            // includes it; the caller consumes the unshifted signature.
            parameters_.first = sig.instance ? 1u : 0u;
        }
        for (Type type : declared_) {
            check_declared_type(type);
            const bool parameter = initial.variables.size() < arguments_;
            if (linked_ && linked_->async_memory()) {
                const auto position = initial.variables.size();
                if (position == 1 && type == sig.parameters.front()) {
                    initial.variables.push_back({type, Lifetime::Frame, Access::ReadOnly, false, 2});
                    continue;
                }
                if ((position == arguments_ && type == Type{Kind::ByteSegment}) ||
                    (position == arguments_ + 1 && type == sig.result) ||
                    (linked_->synchronized_buffer() && position > arguments_ &&
                     (type == Type{Kind::ByteArray} || type == Type{Kind::ReadOnlyByteSpan}))) {
                    initial.variables.push_back({});
                    continue;
                }
            }
            if (linked_ && linked_->apm_worker()) {
                const auto position = initial.variables.size();
                if (parameter) {
                    if (sig.instance && !position) {
                        Slot self{type};
                        self.uninitialized_this = initial.needs_ctor;
                        self.current_this = true;
                        initial.variables.push_back(self);
                    } else if (type.kind == Kind::ByteArray) {
                        const auto access = linked_->readonly_array() ? Access::ReadOnly : Access::Writable;
                        initial.variables.push_back({type, Lifetime::Frame, access, false, position + 1});
                    } else {
                        initial.variables.push_back({type});
                    }
                } else {
                    initial.variables.push_back({});
                }
                continue;
            }
            if (linked_ && linked_->flush_worker() && parameter &&
                (type.kind == Kind::TaskService || type == io_record::stream_type || type == Type{Kind::TaskValue} ||
                 type == Type{Kind::CancelToken} || type == Type{Kind::I32})) {
                initial.variables.push_back({type});
                continue;
            }
            if (linked_ && (linked_->task_stream() || linked_->task_helper())) {
                if (parameter && initial.variables.empty() && sig.instance &&
                    (type == linked_task_cache || type == Type{Kind::CancelAddress})) {
                    initial.variables.push_back({type, Lifetime::Frame,
                        type == linked_task_cache ? Access::Writable : Access::ReadOnly, false, 1});
                    continue;
                }
                if (type == Type{Kind::CancelToken} || type == Type{Kind::CancelSource} ||
                    type.kind == Kind::TaskValue || type.kind == Kind::Exception) {
                    initial.variables.push_back({type});
                    continue;
                }
            }
            if (typed::closed_list(type) && (linked_ || parameter)) reject("closed list requires a local slot", 5);
            if (list_interface::view(type) && (linked_ || parameter))
                reject("list interface requires a local slot", 5);
            if (type == PairCollection::contract && (linked_ || parameter))
                reject("pair collection requires a local slot", 5);
            if (set_interface::view(type) && (linked_ || parameter))
                reject("set interface requires a local slot", 5);
            if (linked_ && linked_->thread_handle_ctor() && initial.variables.empty()) {
                if (!parameter || type != linked_->receiver) reject("invalid ThreadHandle destination");
                initial.variables.push_back({type, Lifetime::Frame, Access::Writable, false, 1});
                continue;
            }
            if (linked_ && linked_->string_handle_ctor()) {
                const size_t i = initial.variables.size();
                if (!parameter || i > 1 || type != (i ? linked_string_slot : linked_->receiver))
                    reject("invalid string handle constructor parameter");
                initial.variables.push_back({type, Lifetime::Frame, Access::Writable, false, i + 1});
                continue;
            }
            if (linked_ && linked_->monitor_wait_bridge() && type.kind == Kind::ReadOnlyObjectAddress) {
                if (!parameter || !initial.variables.empty() || !type.token)
                    reject("invalid Monitor handle parameter");
                initial.variables.push_back({type, Lifetime::Frame, Access::ReadOnly, false, 1});
                continue;
            }
            if (linked_ && linked_->rune_formatter() && parameter &&
                ((initial.variables.size() == 3 && type == Type{Kind::ReadOnlyCharSpan}) ||
                 (initial.variables.size() == 4 && type == Type{Kind::InvariantCulture}))) {
                if (type.kind == Kind::ReadOnlyCharSpan)
                    initial.variables.push_back({type, Lifetime::Frame, Access::ReadOnly, false, 4});
                else initial.variables.push_back({type});
                continue;
            }
            if (linked_ && ((linked_->rune_encoder() && type == Type{linked_->rune_span_kind()}) ||
                            (linked_->reader_copy() && type == sig.parameters.at(0)))) {
                if (!parameter || initial.variables.size() != 1) reject("invalid encoder span parameter");
                initial.variables.push_back({type, Lifetime::Frame, Access::Writable, false, 2});
                continue;
            }
            if (linked_ && !parameter && linked_->reader_escape() && type == Type{Kind::ReadOnlyByteSpan}) {
                initial.variables.push_back({});
                continue;
            }
            if (linked_ && (linked_->utf8_input() || linked_->json_parse_integer() || linked_->reader_text()) &&
                type == Type{Kind::ReadOnlyByteSpan}) {
                const auto origin = linked_->json_parse_integer() || linked_->reader_text() ? 2u : 1u;
                if (!parameter || initial.variables.size() + 1 != origin) reject("invalid parser source parameter");
                initial.variables.push_back({type, Lifetime::Frame, Access::ReadOnly, false, origin});
                continue;
            }
            if (linked_ && linked_->rune_decoder() && type == Type{linked_->rune_span_kind()}) {
                if (!parameter || !initial.variables.empty()) reject("invalid decoder span parameter");
                initial.variables.push_back({type, Lifetime::Frame, Access::ReadOnly, false, 1});
                continue;
            }
            if (linked_ && linked_->exponent_reader() && sig.instance && initial.variables.empty()) {
                if (!parameter || type != linked_->receiver || !valid_linked_internal(*linked_))
                    reject("invalid exponent reader receiver");
                initial.variables.push_back({type, Lifetime::Frame, Access::ReadOnly, false, 1});
                continue;
            }
            if (linked_ && (linked_numeric_address(type) ||
                            (integer_closure(*linked_) && linked_integer_parameter(type)))) {
                const size_t i = initial.variables.size();
                if (sig.instance && !i && linked_->comparison_receiver() && valid_linked_internal(*linked_)) {
                    initial.variables.push_back({type, Lifetime::Frame, Access::ReadOnly, false, 1});
                    continue;
                }
                if (sig.instance && parameter && linked_out_parameter(i) &&
                    ((linked_->time_outputs() && type == Type{Kind::ByRef}) ||
                     (i == 1 && linked_->reader_try_integer() &&
                      type == linked_integer_text::output(linked_->reader_try_integer())))) {
                    initial.variables.push_back({type, Lifetime::Frame, Access::Writable, false, i + 1});
                    continue;
                }
                if (sig.instance && linked_->rune_encoder() && parameter && i == 2 &&
                    type == Type{Kind::ByRef} && linked_out_parameter(i)) {
                    initial.variables.push_back({type, Lifetime::Frame, Access::Writable, false, i + 1});
                    continue;
                }
                if (!parameter || i >= 32 || sig.instance) reject("invalid linked numeric reference");
                const bool read_only = linked_->slots.readonly_parameters & (uint32_t{1} << i);
                initial.variables.push_back({type, Lifetime::Frame,
                    read_only ? Access::ReadOnly : Access::Writable, false, i + 1});
                continue;
            }
            // Borrowed references keep their own argument identity. Only a
            // fresh constructor receiver or a verified out parameter is writable.
            if (linked_ && !parameter && linked_->reader_value_buffer() &&
                (type == Type{Kind::ReadOnlyByteSpan} || type == byte_sequence::sequence)) {
                initial.variables.push_back({});
                continue;
            }
            if (linked_ && !parameter && linked_->reader_skip() && type == Type{Kind::JsonReader}) {
                initial.variables.push_back({type});
                continue;
            }
            if (linked_ && ((parameter && (linked_->reader_ctor() || linked_->reader_writer()) &&
                 (type == Type{Kind::JsonReadSettings} || type == Type{Kind::JsonState} ||
                  type == Type{Kind::ReadOnlyByteSpan} || type.kind == Kind::BufferCursor)) ||
                (!parameter && (linked_->json_span_empty() || linked_->reader_read() || linked_->reader_scan()) &&
                 type == Type{Kind::ReadOnlyByteSpan}) ||
                (parameter && linked_->reader_thrower() && type == Type{Kind::ReadOnlyByteSpan}))) {
                initial.variables.push_back({type});
                continue;
            }
            if (value_ctor && linked_->json_ctor() && parameter &&
                (type.kind == Kind::LinkedJsonPart || type == Type{Kind::JsonReadSettings})) {
                initial.variables.push_back({type});
                continue;
            }
            if (value_ctor && linked_->borrowed_span_ctor() && type == Type{Kind::LinkedU32Reference}) {
                if (!parameter || initial.variables.size() != 1) reject("invalid span constructor reference");
                initial.variables.push_back({type, Lifetime::Frame, Access::ReadOnly, false, 2});
                continue;
            }
            if (linked_ && !parameter && linked_->trim_array_entry() &&
                (type == linked_trim_pointer || type == Type{Kind::CharAddress})) {
                initial.variables.push_back({});
                continue;
            }
            if (linked_ && (linked_borrow(type) ||
                            (value_ctor && initial.variables.empty() && linked_->time_tuple_ctor() &&
                             type == linked_->receiver) ||
                            (linked_->reader_iteration() && type.kind == Kind::LinkedJsonStackAddress))) {
                if (!parameter) reject("linked reference local");
                const size_t origin = initial.variables.size() + 1;
                const bool write = ((value_ctor || linked_->json_setter() || linked_->reader_mutates()) && origin == 1) ||
                                   type.kind == Kind::LinkedU64Address ||
                                   (linked_->date_pair() && linked_out_parameter(origin - 1)) ||
                                   (type.kind == Kind::RuneAddress && linked_out_parameter(origin - 1)) ||
                                   (type == Type{Kind::ByteSegmentAddress} && linked_->stream_segment() &&
                                    origin == 2 && linked_out_parameter(origin - 1)) ||
                                   (linked_->rune_surrogates() && type.kind == Kind::CharAddress &&
                                    linked_out_parameter(origin - 1));
                initial.variables.push_back({type, Lifetime::Frame,
                    write ? Access::Writable : Access::ReadOnly, false, origin});
                continue;
            }
            if (linked_ && parameter && type == Type{Kind::TypeHandle} && linked_->type_from_handle()) {
                initial.variables.push_back({type});
                continue;
            }
            if (linked_ && (linked_->stream_span_argument() || linked_->stream_snapshot()) && byte_span(type)) {
                if (parameter) {
                    if (initial.variables.size() != 1 || type != sig.parameters.front())
                        reject("invalid stream span argument");
                    initial.variables.push_back({type, Lifetime::Frame, linked_->stream_writer()
                        ? Access::ReadOnly : Access::Writable, false, 2});
                } else {
                    // Read's temporary cannot be borrowed before newobj and
                    // stloc have published a checked view of _buffer.
                    if (linked_->stream_writer() || type != Type{Kind::ByteSpan})
                        reject("invalid stream span local");
                    initial.variables.push_back({});
                }
                continue;
            }
            if (linked_ && (type.kind == Kind::LinkedU32Span || type == linked_byte_reference ||
                            linked_word_reference(type))) {
                if (parameter) {
                    if (type != linked_byte_span || sig.result != linked_byte_reference)
                        reject("linked span parameter");
                    initial.variables.push_back({type, Lifetime::External, Access::ReadOnly});
                    continue;
                }
                // A zero-filled local does not prove a static RVA source.
                initial.variables.push_back({});
                continue;
            }
            if ((!parameter && (integral_local(type) || enum_value(type) || enum_slot_storage(module_, type))) ||
                (parameter && projected_parameter(type))) type = Type{type.kind};
            if (linked_ && parameter && type.kind == Kind::IntPair) {
                const auto i = initial.variables.size();
                if (sig.instance || i >= linked_->slots.parameters.size() ||
                    !metadata::record_shape::is_pair(linked_->slots.parameters[i]) ||
                    linked_record_type(linked_->slots.parameters[i]) != type) reject("invalid linked pair parameter");
            }
            if (type.kind == Kind::DelegateEnumerator && type.token) {
                Signature invocation;
                if (parameter || linked_ || function_.origin ||
                    !declared_delegate_invocation(module_, type.token, invocation))
                    reject("unsupported invocation list argument", 5);
            }
            const bool linked_this = linked_ && initial.variables.empty() && type == linked_->receiver &&
                                     (linked_->list_receiver() || linked_->calendar_receiver() || linked_->time_comparer());
            // Check the complete tuple shape, including the order of mixed fields.
            // Its storage is immutable and belongs to this invocation.
            const auto first = sig.instance ? 1u : 0u;
            const auto position = initial.variables.size();
            const bool tuple_parameter = parameter && tuple_slot(type) &&
                (local_tuple || (linked_ && (!sig.instance || linked_->time_tuple_ctor()) && position >= first &&
                 position - first < linked_->slots.parameters.size() &&
                 linked_record_type(linked_->slots.parameters[position - first]) == type));
            // A captured scalar ValueTask carries its immediate value or a
            // task identity in this invocation. Verify the complete local
            // signature before accepting a by-value argument of either form.
            const bool task_parameter = parameter && ((type.kind == Kind::TaskValue && async_scalar(type)) || async_result_value(type)) &&
                !linked_ && !function_.origin &&
                !sig.instance && !declaring.generic && plan_.entry != method_.token &&
                (closed_kickoff || indirect::equal(sig, module_.signature(method_.token)));
            if ((parameter && !linked_this && !tuple_parameter && !task_parameter && local_value(type) &&
                 !list_container(type.kind) && !ref_queue(type) && type != Type{Kind::TaskValue} &&
                 !(list_method && type == list_type) && !vector_slot(type) && !local_static_slot(type) &&
                 !(sequence_slot && (type == Type{Kind::IntEnumerable} || type == Type{Kind::SystemArray} ||
                                    (type == Type{Kind::IntList} && !method_.calling_convention &&
                                     (method_.flags & 0x10u)))) &&
                 type != Type{Kind::RegexReference, regex_bcl::Match} &&
                 type != Type{Kind::StringInfo} && type != Type{Kind::TextElementEnumerator} &&
                 type != Type{Kind::IdnMapping} &&
                 type.kind != Kind::WebEncoder &&
                 type != thread && type != Type{Kind::SyncPrimitive, sync_primitive::Barrier} &&
                 type != io_record::stream_type && type != io_record::memory_stream &&
                 type != io_record::buffered_stream && !io_record::compression_type(type) &&
                 !(type.kind == Kind::IoRecord && network_option::http_content(type.token)) &&
                 type != Type{Kind::TaskValue, 1} && type.kind != Kind::TaskArray && type.kind != Kind::TaskSource &&
                 !ambient::flow_reference(type) &&
                 type != apm_result && type != apm_callback) ||
                (type.kind == Kind::NativePair && type.token != nfloat_tag && type.token != 0x18 && type.token != 0x19 &&
                 !(type.token >= 0x4700001bu && type.token <= 0x4700001du) &&
                 type != wide_members::pair(true) && type != wide_members::pair(false) &&
                 type.token != 0x101 &&
                 type.token != big_integer::pair_tag &&
                 !(type.token >= 4 && type.token <= 7) && !(type.token >= 9 && type.token <= 13)) ||
                (type.kind == Kind::ReflectionScope && assembly_context_type(module_, type.token) != type) ||
                (parameter && symbols::frame_only(type)) ||
                (type.kind == Kind::SymbolValue && !symbols::valid(type.token)) ||
                (type.kind == Kind::MetadataValue && !metadata_handle::valid(type.token)) ||
                (type.kind == Kind::ValueTuple && type.token > 21 &&
                 !metadata::record_shape::is_tuple(type.token)) ||
                (type.kind == Kind::TraceValue && (type.token < 1 || type.token > 6)) ||
                (type.kind == Kind::GeometryValue && (type.token < 21 || type.token > 33)) ||
                (type.kind == Kind::SqlScalar && !sql::valid(type.token)) ||
                (type.kind == Kind::InteropValue && !interop_record::valid(type.token)) ||
                (slot_value(type) && type.kind != Kind::ReflectionScope && type.kind != Kind::IsaValue &&
                 type.kind != Kind::SqlScalar &&
                 type.kind != Kind::TraceValue &&
                 type.kind != Kind::SymbolValue &&
                 type.kind != Kind::MetadataValue &&
                 type.kind != Kind::TotalOrder &&
                 type.kind != Kind::GeometryValue &&
                 type.kind != Kind::BufferCursor && type.kind != Kind::NullableNumeric &&
                 type.kind != Kind::NullableStruct && type.kind != Kind::InteropValue &&
                 type.kind != Kind::TaskAwaiter && type.kind != Kind::TaskInline && type.kind != Kind::AsyncMachine &&
                 type.kind != Kind::ValueTaskInt &&
                 type.kind != Kind::AmbientValue &&
                 type.kind != Kind::SpinValue &&
                 type.kind != Kind::ConfiguredTask && type.kind != Kind::ConfiguredAwaiter &&
                 type.kind != Kind::AsyncBuilder &&
                 type.kind != Kind::GCHandle &&
                 type.kind != Kind::MapCursor && !integer_pair(type) && type.kind != Kind::ClosedPair &&
                 type.kind != Kind::LinkedListEnumerator &&
                 type.kind != Kind::DelegateEnumerator && type.kind != Kind::ValueTuple &&
                 type.kind != Kind::IntListEnumerator && type.token)) {
                reject("unsupported value slot", 5);
            }
            if (type.kind == Kind::Void) {
                reject("void variable");
            }
            // A stored receiver must keep the exact span mutability and
            // definite-assignment origin. Zero initialization is not a borrow.
            const bool span_alias = !linked_ && (type == span_address({Kind::CharSpan}) ||
                                                 type == span_address({Kind::ReadOnlyCharSpan}));
            const bool typed_local = !parameter && (span_alias || (!linked_ && nullable_local_alias(type)) ||
                                      (!linked_ && type.kind == Kind::BoxAddress) ||
                                      (!linked_ && struct_field_borrow::projected(type)) ||
                                      type == Type{Kind::ReadOnlyDelegateSpan} ||
                                      type == Type{Kind::TypedRef} ||
                                      type == Type{Kind::ByteAddress} ||
                                      type == Type{Kind::StackPtr} || type == Type{Kind::PinPointer});
            const bool type_local = type == Type{Kind::RuntimeType} &&
                (!parameter || local_static_slot(type) ||
                 (linked_ && method_.type == "System.Type" && valid_linked_internal(*linked_)));
            const bool machine_this = move_next && initial.variables.empty();
            const bool field_parameter = parameter && struct_field_borrow::projected(type) && !linked_ &&
                plan_.entry != method_.token && !sig.instance && !method_.calling_convention &&
                method_.signature_size && (method_.flags & 0x10u);
            // Only a direct, nongeneric static MethodDef can receive a
            // writable handler borrow. directions() checked the exact
            // signature, Param flags and custom attributes of this method.
            const bool handler_parameter = parameter && interpolation_reference(type) && sequence_slot &&
                !function_.origin && !function_.owner_instance && !declaring.generic && !declaring.is_interface &&
                !method_.calling_convention && (method_.flags & 0x10u) && method_.signature_size &&
                plan_.image == &module_.image && &definition(method_.token) == &method_ &&
                lookup(module_.owners, method_.token) == function_.owner;
            const bool kvp_ref_param = parameter && !linked_ && !function_.origin &&
                plan_.entry != method_.token && !sig.instance && (method_.flags & 0x10u) &&
                (type.kind == Kind::ClosedPairAddress || type.kind == Kind::IntPairAddress ||
                 type.kind == Kind::ReferenceAddress);
            if (type.kind == Kind::Function || type.kind == Kind::SpanAddress ||
                (transient(type) && !wide_reference(type) && !typed_local && !type_local && !machine_this &&
                 !field_parameter && !handler_parameter && !kvp_ref_param)) {
                reject("unsupported pointer variable", 5);
            }
            if (type.kind == Kind::DelegateArray && (parameter || type != delegate_array)) {
                reject("delegate arrays require a local slot", 5);
            }
            if (local_handle(type) && ((parameter && !binder_override && type != apm_result &&
                                       !local_static_slot(type)) || !valid_handle(type))) {
                reject("unsupported local handle", 5);
            }
            // Zero bits provide neither a callable method nor a valid managed address.
            if (!parameter && (!method_.init_locals || managed(type) || typed_local ||
                               type.kind == Kind::FieldHandle || type.kind == Kind::FunctionLocal)) {
                initial.variables.push_back({});
            } else if (managed(type) || field_parameter || handler_parameter || kvp_ref_param) {
                const auto index = initial.variables.size();
                // A boxed callback borrows only its own payload. Its frame
                // cannot be shared with a direct, readonly constrained call.
                const bool read_only = (value_body && !index && !writable_payload) || parameters_.reads_only(index);
                const bool out = parameters_.output(index);
                initial.variables.push_back({type, out ? Lifetime::Frame : Lifetime::External,
                                             read_only ? Access::ReadOnly : Access::Writable});
                auto& ref = initial.variables.back();
                if (out) ref.out_argument = static_cast<uint8_t>(index + 1);
                if (tagged_reference(type)) ref.address_element = static_cast<uint8_t>(type.token);
                const bool local_float = linked_float_address(type) && !sig.instance && !method_.calling_convention &&
                    method_.signature_size && !function_.origin && !function_.owner_instance;
                if (parameter && index < 255 && (tagged_reference(type) || type == linked_u4_address ||
                                                 narrow_integer_reference(type) || local_float))
                    ref.numeric_argument = static_cast<uint8_t>(index + 1);
            } else {
                initial.variables.push_back({type});
            }
        }
        for (const Handler& h : function_.handlers) {
            if (h.begin >= h.end || h.end > function_.code.size() ||
                h.handler >= h.handler_end || h.handler_end > function_.code.size() || !h.handler ||
                (h.filter != UINT32_MAX && (!h.filter || h.filter >= h.handler || h.fault || h.catch_type)) ||
                (h.fault && h.catch_type)) {
                reject("invalid exception region");
            }
        }
        schedule({0, 0}, initial);
        while (!queue_.empty()) {
            const auto path = queue_.front();
            queue_.pop_front();
            auto& entry = entries_.at(path);
            entry.queued = false;
            state_ = entry.state;
            continuation_ = path.second;
            const auto pc = path.first;
            il_ = function_.code[pc].il;
            transfer(pc, function_.code[pc]);
        }
    }

    uint32_t offset() const { return il_; }

    // The worklist keeps finally continuations separate while verifying use
    // and escape. A suspended runtime frame only exposes its instruction index,
    // so project a compatible map for all continuations at that index.
    std::shared_ptr<const FrameMap> frame_map() {
        Type result = function_.signature.result;
        if (projected_owner_ && result.kind == Kind::Object && result.token &&
            (function_.owner_instance || (!function_.method_arguments.empty() && closed_identity(result.token)))) {
            result.token = bindings_->project(module_.image, result.token);
            if (!result.token) reject("unbound projected method result");
        }
        Type projected_argument{};
        if (projected_owner_ && imported_reference_body(function_)) {
            const auto local = function_.method_arguments.front().token;
            const auto token = bindings_->project(module_.image, local);
            if (!token) reject("missing imported class projection");
            projected_argument = {Kind::Object, token};
        }
        FrameMapBuilder builder(remote_owner_ ? *function_.origin : module_.image,
                                function_, linked_, projected_owner_, result, projected_argument);
        auto& layout = builder.result.layout;
        layout.argument_count = static_cast<uint32_t>(arguments_);
        layout.local_count = static_cast<uint32_t>(function_.locals.size());
        layout.stack_capacity = method_.max_stack;
        layout.init_locals = method_.init_locals;
        if (result.kind != Kind::Void) {
            Slot returned{result};
            if (readonly_result(method_, function_.signature, &function_)) returned.access = Access::ReadOnly;
            layout.result = describe_slot(result, returned, native_result_).slot;
        }
        if (!layout.valid()) reject("invalid typed frame layout");

        FramePoint point;
        for (auto entry = entries_.begin(); entry != entries_.end();) {
            const auto pc = entry->first.first;
            il_ = function_.code[pc].il;
            point.slots.clear();
            bool merge = false;
            do {
                const auto& state = entry->second.state;
                const auto count = state.variables.size() + state.stack.size();
                if (state.variables.size() != declared_.size() || count > layout.register_count() ||
                    (merge && point.slots.size() != count)) {
                    reject("invalid typed frame height");
                }
                point.slots.reserve(count);
                for (size_t i = 0; i < count; ++i) {
                    const bool variable = i < declared_.size();
                    const auto& source = variable ? state.variables[i] : state.stack[i - declared_.size()];
                    auto type = variable ? declared_[i] : source.type;
                    if (projected_owner_ && type.kind == Kind::ObjectArray) {
                        const auto element = local_vector_element(type.token);
                        if (element) {
                            const auto projection = bindings_->project(module_.image, element);
                            type = imported_vector(projection);
                            if (type == Type{}) reject("unbound projected reference array");
                        }
                    }
                    if (projected_owner_ && type.kind == Kind::Object) {
                        // G<G<T>> and G<T> share a TypeDef. Match the full
                        // receiver before mapping other closed frame slots.
                        if (type.token == function_.owner || (function_.owner_instance &&
                            function_.signature.instance && type == declared_.front() &&
                            closed_identity(type.token) && closed_definition(type.token) == function_.owner)) {
                            type.token = projected_owner_;
                        } else if (const auto token = bindings_->project(module_.image, type.token)) {
                            type.token = token;
                        }
                    }
                    const bool native = variable ? native_slot(i) : source.native || source.declared_native;
                    const auto projected = describe_slot(type, source, native);
                    if (merge) {
                        merge_description(point.slots[i], projected);
                    } else {
                        point.slots.push_back(projected);
                    }
                }
                merge = true;
                ++entry;
            } while (entry != entries_.end() && entry->first.first == pc);
            builder.record(pc, point);
        }
        return std::make_shared<const FrameMap>(std::move(builder.result));
    }

private:
    [[noreturn]] void reject(const char* reason, int32_t status = 3) const {
        fail(method_.token, il_, status, reason);
    }

    struct Directions {
        uint32_t readonly_mask = 0;
        uint32_t out_mask = 0;
        uint32_t location_mask = 0;

        size_t first = 0;
        bool test(uint32_t mask, size_t i) const {
            return i >= first && i - first < 32 && (mask & (uint32_t{1} << (i - first)));
        }
        bool reads_only(size_t i) const { return test(readonly_mask, i); }
        bool output(size_t i) const { return test(out_mask, i); }
    };

    static bool kvp_reference_param(Type type) {
        return type.kind == Kind::ClosedPairAddress || type.kind == Kind::IntPairAddress ||
               type.kind == Kind::ReferenceAddress;
    }

    static bool directional_reference(Type type) {
        return type == Type{Kind::ByRef} || type == boolean_address || type == Type{Kind::CharAddress} ||
               type == linked_u4_address || narrow_integer_reference(type) || type.kind == Kind::StructAddress ||
               struct_field_borrow::projected(type) || interpolation_reference(type) || tagged_reference(type);
    }

    bool pair_directions(const Method& method, const Signature& sig, Directions& result) const {
        const auto row = method.token & 0xffffffu;
        const auto count = sig.parameters.size();
        if ((method.token >> 24) != 6 || !row || row > module_.image.methods.size() ||
            !count || count > 32 || count != method.parameter_count) return false;
        uint32_t mask = 0;
        for (size_t i = 0; i < count; ++i) {
            if (kvp_reference_param(sig.parameters[i])) mask |= uint32_t{1} << i;
        }
        if (!mask) return true;
        const auto& t = module_.tables;
        const auto first = t.get(6, row, 5);
        const auto end = row == t.count(6) ? t.count(8) + 1 : t.get(6, row + 1, 5);
        if (!first || end < first || end > t.count(8) + 1) return false;
        for (uint32_t param = first; param < end; ++param) {
            const auto seq = t.get(8, param, 1);
            if (!seq || seq > count) continue;
            const auto bit = uint32_t{1} << (seq - 1);
            if (!(mask & bit)) continue;
            const auto flags = t.get(8, param, 0);
            if (flags == 1) result.readonly_mask |= bit;
            else if (flags == 2) result.out_mask |= bit;
            else if (flags) return false;
        }
        return true;
    }

    // The call site describes a managed address, but its direction belongs to
    // the exact definition. A MethodSpec must retain its own argument
    // identity, even when several bodies share a MethodDef and stack width.
    Directions directions(const Method& method, const Signature& sig, const Function* body = nullptr) {
        const bool closed = body && !sig.instance && method.calling_convention == 0x10 &&
            !body->method_arguments.empty() && body->declaring_arguments.empty() && !body->origin;

        const bool boolean_ctor = sig.instance && method.name == ".ctor" &&
            std::find(sig.parameters.begin(), sig.parameters.end(), boolean_address) != sig.parameters.end();
        const bool integer_instance = sig.instance && tagged_integer_parameters(sig) && integer_instance_method(module_, method);
        const bool has_directional = std::any_of(sig.parameters.begin(), sig.parameters.end(), [&](Type type) {
            return directional_reference(type) ||
                   (!sig.instance && !method.calling_convention && linked_float_address(type));
        });
        const bool has_kvp_ref = !sig.instance && (method.flags & 0x10u) &&
            std::any_of(sig.parameters.begin(), sig.parameters.end(), kvp_reference_param);
        if (!method.signature_size ||
            (!closed && !boolean_ctor && !integer_instance &&
             (sig.instance || method.calling_convention || !(method.flags & 0x10u))) ||
            (!has_directional && !has_kvp_ref)) return {};
        const auto& declared = definition(method.token);
        if (closed) {
            if (body->method != &declared || !indirect::equal(sig, body->signature))
                reject("managed reference closure mismatch");
            const auto known = closed_directions_.find(body);
            if (known != closed_directions_.end()) return known->second;
            charge(method.signature_size);
            if (!valid_closed_integer_signature(module_, *body)) reject("invalid closed parameter signature");
        } else {
            const auto known = directions_.find(method.token);
            if (known != directions_.end()) return known->second;
            if (!indirect::equal(sig, module_.signature(method.token)))
                reject("managed reference declaration mismatch");
        }
        charge(module_.tables.count(12));
        Directions result;
        if (has_directional &&
            !local_reference_directions(module_, declared, sig, result.readonly_mask, result.out_mask,
                                        &result.location_mask))
            reject("unsupported managed reference parameter contract", 5);
        if (has_kvp_ref && !pair_directions(declared, sig, result))
            reject("unsupported KeyValuePair reference parameter contract", 5);
        if (closed) closed_directions_.emplace(body, result);
        else directions_.emplace(method.token, result);
        return result;
    }

    uint8_t storage_tag(const metadata::TypeNode& node, const Function& scope) const {
        using Element = metadata::ElementType;
        const auto* current = &node;
        while (current->kind == Element::RequiredModifier || current->kind == Element::OptionalModifier ||
               current->kind == Element::Pinned) {
            current = &current->children.at(0);
        }
        if (current->kind == Element::Var || current->kind == Element::MethodVar) {
            const bool owner = current->kind == Element::Var;
            if (linked_) {
                const auto& closed = linked_->arguments;
                if (closed.empty()) return 0; // Fixed internal CoreLib receiver.
                return (owner ? closed.declaring : closed.method).at(current->variable);
            }
            const auto& args = owner ? scope.declaring_arguments : scope.method_arguments;
            const auto actual = args.at(current->variable);
            if (!scope.origin) {
                if (const auto tag = enum_slot_storage(module_, actual)) return tag;
            }
            if (!integer_variables_.empty() && actual == Type{Kind::I32, 9})
                return static_cast<uint8_t>(Element::U4);
            // A named token's low byte is never an element tag.
            if (actual == Type{Kind::I64}) return static_cast<uint8_t>(Element::I8);
            if (actual.kind == native_width.kind && native_tag(actual.token))
                return static_cast<uint8_t>(actual.token);
            if (actual.kind == Kind::I64 && (actual.token == static_cast<uint8_t>(Element::I8) ||
                actual.token == static_cast<uint8_t>(Element::U8))) return static_cast<uint8_t>(actual.token);
            return 0;
        }
        return static_cast<uint8_t>(current->kind);
    }

    bool native_node(const metadata::TypeNode& node, const Function& scope) const {
        return native_tag(storage_tag(node, scope));
    }

    const Module& declaration_scope(const Function& function) const {
        return !linked_ && function.origin ? remote_default_source(module_, plan_, function) : module_;
    }

    uint32_t declaring_arity(const Function& function) const {
        if (!linked_ && function.origin) return static_cast<uint32_t>(function.declaring_arguments.size());
        if (function.owner_instance) {
            const auto& closed = lookup(plan_.closed_owners, function.owner_instance);
            if (closed.identity.empty()) reject("missing declaring arguments");
            return static_cast<uint32_t>(closed.identity.size() - 1);
        }
        // Foreign closed owners are indexed by their graph, not the
        // caller's local closed_owners table. !0 and !!0 are independent.
        if (!linked_) return 0;
        if (linked_->receiver.kind == Kind::LinkedU32SpanAddress) return 1;
        return static_cast<uint32_t>(linked_->arguments.declaring.size());
    }

    metadata::MethodSignatureTree declared_signature(const Module& scope, const Method& source, uint32_t arity) const {
        const auto& bytes = scope.image.bytes;
        metadata::ByteReader(bytes).require(source.signature_offset, source.signature_size,
                                            "invalid method declaration range");
        const metadata::SignatureContext context{scope.tables.count(2), scope.tables.count(1),
                                                  arity, 0};
        return metadata::decode_method_signature_tree(bytes.data() + source.signature_offset,
            source.signature_size, source.signature_offset, context, metadata::MethodSignatureKind::Definition);
    }

    metadata::MethodSignatureTree declared_signature(const Function& function) const {
        return declared_signature(declaration_scope(function), *function.method, declaring_arity(function));
    }

    // Both I8 and native int use the same physical slot on x64 (I4 on wasm32).
    // Recover the storage identity from the complete signature, never the
    // width. Synthetic inputs without a signature have no such provenance.
    void read_storage_tags() {
        const auto shared_width = [](Type type) { return type == native_width || type.kind == Kind::I64; };
        const auto uses_variable = [&](const Instruction& ins) {
            if (generic_integer_operand(ins)) return true;
            if (ins.op != 0x6f || !ins.constraint || ins.operand >> 24 != 0xfd) return false;
            const auto binding = plan_.calls.find(ins.operand);
            return binding != plan_.calls.end() && integer_try_format::linked(binding->second);
        };
        const bool constrained = !linked_ &&
            (!function_.method_arguments.empty() || !function_.declaring_arguments.empty()) &&
            std::any_of(function_.code.begin(), function_.code.end(), uses_variable);
        if (constrained) integer_variables_.resize(declared_.size());
        if (!constrained && function_.signature.result != native_width &&
            std::none_of(declared_.begin(), declared_.end(), shared_width)) return;
        storage_tags_.resize(declared_.size());
        const size_t first = function_.signature.instance ? 1 : 0;
        uint32_t method_arity = 0;
        if (method_.signature_size) {
            const auto signature = declared_signature(function_);
            const auto& nodes = signature.signature.children;
            if (nodes.size() != function_.signature.parameters.size() + 1) {
                reject("method declaration slot count");
            }
            method_arity = signature.generic_arity;
            native_result_ = linked_ ? native_tag(linked_->slots.result) : native_node(nodes[0], function_);
            for (size_t i = first; i < arguments_; ++i) {
                if (constrained) integer_variables_[i] = integer_variable(nodes[1 + i - first]);
                storage_tags_[i] = linked_ ? linked_->slots.parameters.at(i - first)
                                           : storage_tag(nodes[1 + i - first], function_);
            }
        }
        if (method_.local_signature &&
            (constrained || std::any_of(function_.locals.begin(), function_.locals.end(), shared_width))) {
            const auto& scope = declaration_scope(function_);
            const auto& tables = scope.tables;
            const auto blob = tables.blob(tables.get(17, method_.local_signature & 0xffffffu, 0));
            const metadata::SignatureContext context{tables.count(2), tables.count(1),
                                                      declaring_arity(function_), method_arity};
            const auto locals = metadata::decode_local_signature_tree(scope.image.bytes.data() + blob.offset,
                blob.size, blob.offset, context);
            if (locals.size() != function_.locals.size()) reject("local declaration slot count");
            for (size_t i = 0; i < locals.size(); ++i) {
                if (constrained) integer_variables_[arguments_ + i] = integer_variable(locals[i]);
                storage_tags_[arguments_ + i] = storage_tag(locals[i], function_);
            }
        }
    }

    // Roslyn can join the address of a generic argument with the address
    // of a temporary copy. Accept the join only when both declare the same
    // !n or !!n. Stack width alone cannot identify that variable.
    static uint8_t integer_variable(const metadata::TypeNode& node) {
        using E = metadata::ElementType;
        if (node.variable >= 64 || (node.kind != E::Var && node.kind != E::MethodVar)) return 0;
        return static_cast<uint8_t>(1 + node.variable * 2 + (node.kind == E::MethodVar));
    }

    bool generic_integer_operand(const Instruction& ins) const {
        if ((ins.op != 0x71 && ins.op != 0xfe15) || ins.operand >> 24 != 0xff) return false;
        const auto type = lookup(plan_.types, ins.operand);
        return type == Type{Kind::I64} || type == Type{Kind::I64, 11} || type == Type{Kind::I32, 9} ||
               type == Type{Kind::U32} || type == Type{Kind::U64};
    }

    bool integer_receiver(uint8_t variable, uint32_t constraint) const {
        if (!variable) return false;
        const auto scope = metadata::method_definition_scope(module_.tables, method_.token);
        const auto spec = metadata::read_type_spec(module_.pe, module_.tables, constraint, scope);
        return variable == integer_variable(spec.type);
    }

    bool native_slot(size_t index) const {
        return !storage_tags_.empty() && native_tag(storage_tags_[index]);
    }

    uint8_t wide_element(size_t position) const {
        using Element = metadata::ElementType;
        const auto type = declared_[position];
        if (type.kind == Kind::F32) return static_cast<uint8_t>(Element::R4);
        if (type.kind == Kind::F64) return static_cast<uint8_t>(Element::R8);
        if (type.kind != Kind::I64) return 0;
        const auto tag = storage_tags_.at(position);
        // Signed Int64 carries no element token in a generic argument.
        if (!tag && !integer_variables_.empty() && integer_variables_[position])
            return static_cast<uint8_t>(Element::I8);
        if (tag == static_cast<uint8_t>(Element::I8) || tag == static_cast<uint8_t>(Element::U8) ||
            (type == native_width && native_tag(tag))) return tag;
        return 0;
    }

    bool native_return(const Call& call) {
        if (call.signature.result != native_width) return false;
        const bool member = call.builtin == Builtin::NativeInteger || call.builtin == Builtin::NativeBigMul;
        if (!member && call.builtin != Builtin::None) return false;
        const auto token = call.specialization ? call.specialization : call.method;
        const auto known = native_returns_.find(token);
        if (known != native_returns_.end()) return known->second;
        if (member) {
            // The checked IntPtr and UIntPtr bindings also include ToInt64
            // and ToUInt64. Only the original return tag distinguishes them
            // from native-width results on a 64-bit target.
            if ((token >> 24) != 0x0a) return false;
            const auto signature = metadata::read_method_signature(module_.pe, module_.tables, token);
            const bool native = native_tag(static_cast<uint8_t>(signature.signature.children.at(0).kind));
            native_returns_.emplace(token, native);
            return native;
        }
        const auto found = plan_.methods.find(token);
        if (found == plan_.methods.end() || !found->second.method || !found->second.method->signature_size) {
            return false;
        }
        const auto signature = declared_signature(found->second);
        const bool native = native_node(signature.signature.children.at(0), found->second);
        native_returns_.emplace(token, native);
        return native;
    }

    // A local value layout uses its TypeDef. Adapter values with managed
    // backing use the existing typed value visitor, selected by their exact
    // Kind and token. Their payload is never interpreted as raw GC offsets.
    uint32_t root_layout(Type type) const {
        if (type.kind == Kind::ClosedPair) {
            if (linked_ || function_.origin || !kvp_slot::valid_pair(module_, type))
                reject("invalid closed KeyValuePair root layout", 5);
            const auto [k, v] = kvp_slot::split_pair(type);
            const auto kt = kvp_slot::value_type(module_, k);
            const auto vt = kvp_slot::value_type(module_, v);
            if (kt.kind == Kind::Struct || kt.kind == Kind::ClosedPair) root_layout(kt);
            if (vt.kind == Kind::Struct || vt.kind == Kind::ClosedPair) root_layout(vt);
            return 0x80000000u | static_cast<uint32_t>(Kind::ClosedPair);
        }
        if (type.kind == Kind::NullableStruct) {
            // A present payload is a normal ValuePool record. The absent state
            // has no record and contributes no roots to this same frame slot.
            if (linked_ || function_.origin) reject("foreign nullable value layout", 5);
            return root_layout({Kind::Struct, type.token});
        }
        if (type.kind == Kind::Struct) {
            const auto found = struct_roots_.find(type.token);
            if (found != struct_roots_.end()) return found->second;
            const bool closed = closed_static_receiver(type);
            if (closed) validate_value_owner(module_, type, plan_.dependencies.get());
            const auto* image = &module_.image;
            if (linked_ && linked_->local_comparer()) {
                if (type.token != local_comparer_owner(linked_->receiver) || !valid_linked_internal(*linked_))
                    reject("wrong comparer argument layout");
                image = linked_->arguments.enum_types.front().image;
            }
            const bool admitted = imported_static_value::imported_value_type(plan_, type.token);
            const bool projected = !admitted && imported_static_value::projected(type);
            if (projected && (linked_ || function_.origin)) reject("foreign imported value frame", 5);
            if (admitted && linked_) reject("foreign imported value frame", 5);
            const auto layout = admitted ? imported_static_value::imported_layout(module_, plan_, type.token)
                                         : projected ? imported_static_value::layout(module_, plan_, type.token)
                                                     : imported_static_value::local_layout(*image, plan_, type.token);
            if (!layout.pool_storage()) reject("unsupported frame value layout", 5);
            // Closed locals use the same ValuePool as concrete structs.
            // The exact closed layout supplies offsets for the frame's GC
            // map. References cannot be projected across image boundaries.
            const auto id = layout.descriptor().reference_offsets.empty() ? 0u : type.token;
            const bool local_slots = id && !linked_ && !function_.origin;
            if (closed && (!layout.array_storage() || (!layout.numeric_storage() && !local_slots)))
                reject("unsupported closed value field layout", 5);
            struct_roots_.emplace(type.token, id);
            return id;
        }
        switch (type.kind) {
        case Kind::IntListEnumerator:
            return type == string_hash_iterator ? (0x80000000u | static_cast<uint32_t>(type.kind)) : 0u;
        case Kind::Span: case Kind::ReadOnlySpan: case Kind::ReadOnlyObjectSpan: case Kind::ObjectSpan:
        case Kind::Segment: case Kind::SegmentEnumerator: case Kind::StringSegment:
        case Kind::SingleSpan: case Kind::ReadOnlySingleSpan:
        case Kind::ReadOnlyDelegateSpan: case Kind::SpanEnumerator: case Kind::ReadOnlySpanEnumerator:
        case Kind::Memory: case Kind::ReadOnlyMemory: case Kind::MemoryHandle:
        case Kind::AsyncMachine: case Kind::AsyncBuilder: case Kind::ConfiguredTask:
        case Kind::ConfiguredAwaiter: case Kind::TaskAwaiter: case Kind::ValueTaskInt:
        case Kind::TaskInline: case Kind::TaskSpan: case Kind::InteropValue:
        case Kind::Function: case Kind::DelegateEnumerator: case Kind::VbCursor:
        case Kind::ReflectionScope: case Kind::LinkedListEnumerator:
            return 0x80000000u | static_cast<uint32_t>(type.kind);
        default:
            return 0;
        }
    }

    FrameVariable describe_slot(Type type, const Slot& state, bool native) {
        using Physical = ir::stack::Kind;
        using ir::stack::Root;
        FrameVariable description{type, {}};
        auto& slot = description.slot;
        slot.initialized = state.type.kind != Kind::Void;
        if (type.kind == Kind::StackPtr) {
            slot.kind = Physical::NativeInt;
            description.backing = state.lifetime;
        } else if (type.kind == Kind::LinkedU32Span || type.kind == Kind::FieldHandle) {
            // The verifier also uses ReadOnly to prove an RVA data source.
            // A span or field handle is itself a value, even in that state.
            slot.kind = Physical::Value;
            description.backing = state.lifetime;
        } else if (state.access != Access::Direct || managed(type) || kvp_reference_param(type) ||
                   type.kind == Kind::TypedRef ||
                   type.kind == Kind::BoxAddress || type.kind == Kind::StructReferenceAddress ||
                   type.kind == Kind::StaticReferenceAddress ||
                   type.kind == Kind::CharSpanAddress || type.kind == Kind::ByteAddress ||
                   type.kind == Kind::PinPointer ||
                   type.kind == Kind::AsyncMachineAddress || type.kind == Kind::LinkedU32Reference) {
            slot.kind = Physical::ByRef;
            slot.root = Root::Interior;
            slot.access = state.access;
            if (slot.access == Access::Direct) {
                slot.access = type.kind == Kind::LinkedU32Reference ? Access::ReadOnly : Access::Writable;
            }
            if (slot.initialized) {
                slot.lifetime = state.lifetime;
                if (slot.lifetime == Lifetime::None) {
                    slot.lifetime = type.kind == Kind::AsyncMachineAddress ? Lifetime::Frame : Lifetime::External;
                }
            }
        } else if (native) {
            if (type != native_width) reject("native frame width mismatch");
            slot.kind = Physical::NativeInt;
        } else if (boxable(type.kind)) {
            slot.kind = Physical::I32;
        } else if (type.kind == Kind::I64 || type.kind == Kind::U64) {
            slot.kind = Physical::I64;
        } else if (floating(type)) {
            slot.kind = Physical::Float;
        } else if (reference(type) || exact_reference(type) || type.kind == Kind::BoxedDecimal ||
                   type.kind == Kind::BoxedInterval || type.kind == Kind::BoxedOSPlatform ||
                   type.kind == Kind::PrimitiveArray) {
            slot.kind = type.kind == Kind::Null ? Physical::Null : Physical::Reference;
            slot.root = Root::Object;
        } else {
            slot.kind = Physical::Value;
            slot.root_layout = root_layout(type);
            slot.root = slot.root_layout ? Root::Aggregate : Root::None;
            description.backing = state.lifetime;
        }
        if (!slot.valid()) reject("invalid typed frame slot");
        return description;
    }

    static Lifetime common_lifetime(Lifetime a, Lifetime b) {
        if (a == Lifetime::Frame || b == Lifetime::Frame) return Lifetime::Frame;
        if (a == Lifetime::External || b == Lifetime::External) return Lifetime::External;
        return Lifetime::None;
    }

    void merge_description(FrameVariable& current, const FrameVariable& other) const {
        using Physical = ir::stack::Kind;
        auto& a = current.slot;
        const auto& b = other.slot;
        if (a.root != b.root || a.root_layout != b.root_layout) {
            reject("incompatible roots across cleanup continuations");
        }
        if (a.root == ir::stack::Root::Object && current.type != other.type) {
            if (current.type.kind == Kind::Null) current.type = other.type;
            else if (other.type.kind != Kind::Null) current.type = root_object;
            a.kind = Physical::Reference;
        } else if (current.type != other.type) {
            reject("incompatible slots across cleanup continuations");
        } else if (a.kind != b.kind) {
            if (current.type != native_width) reject("incompatible frame kinds");
            a.kind = sizeof(void*) == 4 ? Physical::I32 : Physical::I64;
        }
        a.initialized &= b.initialized;
        a.lifetime = a.initialized ? common_lifetime(a.lifetime, b.lifetime) : Lifetime::None;
        if (b.access == Access::ReadOnly) a.access = Access::ReadOnly;
        current.backing = common_lifetime(current.backing, other.backing);
        if (!a.valid()) reject("invalid merged frame slot");
    }

    template<class T>
    const T& lookup(const std::map<uint32_t, T>& table, uint32_t key) const {
        const auto it = table.find(key);
        if (it == table.end()) {
            reject("unbound IL operand");
        }
        return it->second;
    }

    bool implemented_by(uint32_t face, uint32_t value_type) const {
        const auto receiver = module_.classes.find(value_type);
        const auto contract = module_.classes.find(face);
        if ((value_type >> 24) != 2 || (face >> 24) != 2 ||
            receiver == module_.classes.end() || contract == module_.classes.end() ||
            !receiver->second.value_type || receiver->second.generic || receiver->second.is_interface ||
            !contract->second.is_interface || contract->second.generic) {
            return false;
        }
        const auto& interfaces = receiver->second.interfaces;
        return std::binary_search(interfaces.begin(), interfaces.end(), face);
    }

    // Copy-only plans may not mention any of the individual managed fields.
    // The layout walker checks all nested members and closed substitutions.
    void check_static_value(uint32_t token) {
        if (!static_value_types_.insert(token).second) return;
        const auto layout = imported_static_value::local_layout(module_.image, plan_, token);
        if (!layout.static_storage()) reject("unsupported static value layout", 5);
        charge(layout.descriptor().fields.size() + layout.descriptor().reference_offsets.size());
    }

    void check_closed_reference(const Field& field) {
        using Element = metadata::ElementType;
        const auto& t = module_.tables;
        const auto row = field.definition & 0xffffffu;
        const auto blob = t.blob(t.get(4, row, 2));
        const auto& identity = lookup(plan_.closed_owners, field.owner_instance).identity;
        if (!plan_.reference_statics || blob.size < 2 || module_.image.bytes[blob.offset] != 6 ||
            identity.size() > 65) {
            reject("invalid closed reference declaration");
        }
        const auto shape = metadata::decode_type_spec(module_.image.bytes.data() + blob.offset + 1,
            blob.size - 1, blob.offset + 1, {t.count(2), t.count(1), static_cast<uint32_t>(identity.size() - 1), 0});
        const bool vector = field.type == array || field.type == Type{Kind::ObjectArray} ||
                            field.type == Type{Kind::StringArray} || typed_reference_vector(field.type);
        // check_closed_static_field separately rebinds the entire constructed
        // signature, including nested arguments, in the source IL's scope.
        const bool constructed = field.type.kind == Kind::Object && closed_identity(field.type.token);
        const auto tag = field.type == text ? Element::String : vector ? Element::SzArray :
                         field.type == root_object ? Element::Object :
                         constructed ? Element::GenericInst : Element::Class;
        if (tag == Element::Class) {
            const auto token = field.type.token;
            if ((token >> 24) != 2 || module_.type(token) != field.type ||
                lookup(module_.classes, token).is_interface)
                reject("invalid closed static class");
        }
        if (field.storage_element != static_cast<uint8_t>(tag)) reject("invalid closed reference storage");
        if (shape.kind == Element::Var) {
            // A bare !n inherits its exact type from the closed owner.
            const auto key = (static_cast<uint64_t>(field.type.kind) << 32) | field.type.token;
            if (identity.at(1 + shape.variable) != key) reject("closed reference argument mismatch");
        } else if (shape.kind != tag || (tag == Element::Class && shape.type_token != field.type.token)) {
            reject("closed reference field mismatch");
        } else if (vector) {
            if (shape.children.size() != 1) reject("invalid closed vector declaration");
            const auto& child = shape.children.front();
            const auto element = typed_reference_vector(field.type) ? reference_element(field.type.token) : 0;
            if (child.kind == Element::Var) {
                // Preserve both the CLI primitive tag and the exact local class
                // or constructed element, even for equal-layout classes.
                const auto kind = field.type == array ? Kind::I32 :
                                  field.type == Type{Kind::StringArray} ? Kind::String : Kind::Object;
                if (identity.at(1 + child.variable) != frame_argument(Type{kind, element}))
                    reject("closed vector element mismatch");
            } else if (element) {
                // The full generic argument list is re-bound against the source
                // MemberRef in check_closed_static_field.
                if (closed_vector(field.type) ? child.kind != Element::GenericInst :
                    child.kind != Element::Class || child.type_token != element)
                    reject("closed vector element mismatch");
            } else if (child.kind != (field.type == array ? Element::I4 :
                                      field.type == Type{Kind::StringArray} ? Element::String : Element::Object)) {
                reject("closed vector element mismatch");
            }
        }
    }

    // Reflection alone must not require a runnable initializer. A later
    // RunClassConstructor in any function of the plan changes that contract.
    bool handle_only() {
        if (!handle_only_.has_value()) {
            handle_only_ = std::none_of(plan_.calls.begin(), plan_.calls.end(), [](const auto& entry) {
                const auto& call = entry.second;
                return call.builtin == Builtin::RuntimeHelper &&
                       call.id == static_cast<uint32_t>(RuntimeHelperOp::RunClassConstructor);
            });
        }
        return *handle_only_;
    }

    const Class& check_owner(uint32_t owner, uint32_t instance, bool deferred = false) const {
        const auto& type = lookup(module_.classes, owner);
        // This closed type is attested by valid_linked_internal and the
        // MemberRef's TypeSpec, independently of local closed_owners.
        if (linked_ && owner == function_.owner && !instance && type.generic &&
            (linked_->receiver == Type{Kind::LinkedU32SpanAddress} ||
             linked_->apm_worker() ||
             !linked_->arguments.declaring.empty())) return type;
        if (type.generic != (instance != 0)) {
            reject("missing or unexpected closed class binding");
        }
        if (instance) {
            const auto& closed = lookup(plan_.closed_owners, instance);
            if (closed.defining_image || closed.generation || closed.identity.size() < 2 ||
                closed.identity.front() != owner ||
                (bool(closed.initializer) != bool(type.initializer) && !(deferred && !closed.initializer))) {
                reject("invalid closed class identity");
            }
            if (closed.initializer) {
                const auto& init = lookup(plan_.methods, closed.initializer);
                if (init.owner != owner || init.owner_instance != instance ||
                    init.method != &definition(type.initializer)) {
                    reject("wrong closed class initializer");
                }
            }
        }
        return type;
    }

    void check_initializer_handle(const Instruction& ins) {
        if ((ins.operand >> 24) != 0x1b || ins.operand != source_token(ins))
            reject("invalid initializer operand");
        const auto handle = initializer_handle(module_, ins.operand, function_.method->token,
                                               function_.method_arguments, function_.declaring_arguments,
                                               plan_.dependencies.get());
        if (!handle.owner) reject("missing initializer handle");
        if (handle.arguments.empty()) {
            if (ins.target != handle.owner) reject("wrong initializer type argument");
            const auto init = check_owner(handle.owner, 0).initializer;
            if (init && !handle_only()) {
                const auto& body = lookup(plan_.methods, init);
                if (body.owner != handle.owner || body.owner_instance || body.method != &definition(init))
                    reject("wrong type argument initializer");
            }
            return;
        }
        const auto key = closed_rank(ins.target) ? closed_element(ins.target) : ins.target;
        const auto binding = lookup(plan_.types, key);
        if (binding.kind != Kind::TypeHandle || !binding.token || binding.token > 0xffffffu)
            reject("invalid closed type handle");
        if (handle.token_id(binding.token) != ins.target)
            reject("invalid constructed handle identity");
        const auto& closed = lookup(plan_.closed_owners, binding.token);
        const bool deferred = !closed.initializer && lookup(module_.classes, handle.owner).initializer && handle_only();
        const auto& owner = check_owner(handle.owner, binding.token, deferred);
        if (closed.identity.size() != handle.arguments.size() + 1 ||
            closed.before_field_init != bool(owner.attributes & 0x100000u) ||
            (closed.initializer &&
             lookup(plan_.methods, closed.initializer).declaring_arguments != handle.arguments)) {
            reject("wrong closed handle initializer");
        }
        for (size_t i = 0; i < handle.arguments.size(); ++i) {
            const auto arg = handle.arguments[i];
            if (closed.identity[i + 1] != ((static_cast<uint64_t>(arg.kind) << 32) | arg.token))
                reject("wrong closed handle argument");
        }
    }

    // Primitive box storage alone cannot authorize a nullable enum cast.
    // Validate both the exact IL token and its independently prepared tag.
    bool enum_box_operand(const Instruction& ins, Type type) const {
        const auto tag = enum_box_storage(plan_, type);
        if (tag == Kind::Void) return false;
        const auto* shape = enum_array_storage(module_, type.token);
        if (!shape || shape->element_kind != tag || linked_ || function_.origin ||
            source_token(ins) != ins.operand || ins.alignment || ins.is_volatile || ins.read_only ||
            ins.tail || ins.constraint || (type.kind == Kind::NullableNumeric
                ? (ins.operand >> 24) != 27 || module_.type(ins.operand) != type
                : ins.operand != type.token))
            reject("invalid enum box operand");
        return true;
    }

    bool enum_value(Type type) const {
        return type.kind == Kind::I32 && (type.token >> 24) == 2 && enum_type(module_, type.token);
    }

    bool projected_parameter(Type type) const {
        return integral_local(type) || enum_slot_storage(module_, type);
    }

    Type constructor_receiver(const Function& body) const {
        if (!body.method || body.method->name != ".ctor" || body.declaring_arguments.empty())
            reject("invalid closed constructor receiver");
        const auto& identity = lookup(plan_.closed_owners, body.owner_instance).identity;
        if (!matches_closed_owner(identity, body.owner, body.declaring_arguments))
            reject("inconsistent closed constructor owner");
        const auto type = closed_constructor_type(module_, body.owner, body.declaring_arguments);
        if (type == Type{}) reject("unsupported closed constructor receiver", 5);
        if (closed_static_receiver(type)) root_layout(type);
        return type;
    }

    void check_declared_type(Type type) const {
        if (reference_matrix(type) && !object_matrix(type)) {
            const auto element = reference_matrix_element(type.token);
            if (!module_.classes.count(element) || local_reference_vector(module_.classes, element) == Type{})
                reject("invalid reference matrix element");
        }
        if (!linked_ && linked_only(type)) reject("linked type outside internal graph");
        if (type.kind == Kind::IntPair && !integer_pair(type)) reject("invalid pair storage");
        if (type.kind == Kind::ClosedPair && (linked_ || function_.origin || !kvp_slot::valid_pair(module_, type)))
            reject("invalid closed KeyValuePair storage");
        if (type.kind == Kind::QueryNumbers) {
            const auto tag = type.token & ~numeric_query::parallel;
            if (!numeric_query::scalar(tag & ~numeric_query::optional) || tag == 8)
                reject("invalid numeric sequence");
        }
        if (type.kind == Kind::NullableBool && type.token) reject("invalid boolean nullable");
        if (local_nullable_enum(type) && (linked_ || function_.origin || !enum_storage_tag(module_, type.token)))
            reject("invalid nullable enum definition");
        if (type.kind == Kind::NullableNumeric && !local_nullable_enum(type) &&
            !numeric_query::nullable_i4(type.token) && type.token != 0x0b &&
            (!numeric_query::scalar(type.token) || type.token == 8))
            reject("invalid numeric nullable");
        if (type.kind == Kind::InvariantCulture && type.token &&
            type != invariant_number_info && type != invariant_text_info && type != number_provider) {
            reject("invalid invariant provider type");
        }
        if ((type.kind == Kind::SymbolValue && !symbols::valid(type.token)) ||
            ((type.kind == Kind::SymbolBuilder || type.kind == Kind::SymbolMetadata) && type.token))
            reject("invalid blob data shape");
        if ((type.kind == Kind::MetadataValue && !metadata_handle::valid(type.token)) ||
            (type.kind == Kind::MetadataComparer && type.token)) reject("invalid metadata handle shape");
        if (type.kind == Kind::TotalOrder && !total_order::valid(type)) reject("invalid total-order comparer");
        if (type.kind == Kind::IsaValue && !valid_isa_token(type.token)) {
            reject("invalid ISA value shape");
        }
        if ((type.kind == Kind::AsyncMachine && !async_machine_type(module_, type.token)) ||
            ((type.kind == Kind::OSPlatform || type.kind == Kind::UriBuilder) && type.token) ||
            ((type.kind == Kind::ConfiguredTask || type.kind == Kind::ConfiguredAwaiter) &&
             !configured_shape(type.token))) {
            reject("invalid async slot");
        }
        if ((type.kind == Kind::TaskInline && !task_inline_type(module_, type.token)) ||
            (type.kind == Kind::TaskSpan && type.token > 1)) {
            reject("invalid task storage type");
        }
        if (type.kind == Kind::GCHandle && type.token > array_handle::weak.token) reject("invalid GC handle type");
        if ((type.kind == Kind::BufferCursor || type.kind == Kind::BufferCursorAddress) && type.token > 3)
            reject("invalid byte sequence type");
        if (type.kind == Kind::BufferOwner && type.token >= 6) reject("invalid buffer owner");
        if (type.kind == Kind::RegexReference && type.token > 6) reject("invalid regular expression type");
        if (type.kind == Kind::CalendarReference && type.token >= calendars::Count) reject("invalid calendar type");
        if ((type.kind == Kind::LegacyZone || type.kind == Kind::LegacyDaylight) && type.token)
            reject("invalid legacy time zone type");
        if (type.kind == Kind::ClaimsReference && !claims::valid(type)) reject("invalid claim record");
        if ((type.kind == Kind::AmbientReference || type.kind == Kind::AmbientValue) && !ambient::valid(type))
            reject("invalid ambient type");
        if (type.kind == Kind::DesignService && !component_model::valid(type)) reject("invalid design service");
        if (type.kind == Kind::Validation && (!type.token || type.token > annotations::failures.token))
            reject("invalid validation type");
        if (type.kind == Kind::ValidationRules && annotations::rule(module_, {Kind::Attribute, type.token}) !=
                annotations::Rule::Base) reject("invalid validation array type");
        if ((type.kind == Kind::RuleData || type.kind == Kind::IdentityArray) && !access_model::valid(type))
            reject("invalid rule data type");
        if ((type.kind == Kind::CertificateData || type.kind == Kind::CertificateArray) &&
            !cert_data::valid(type)) reject("invalid certificate data type");
        if (type.kind == Kind::DataContainer && !relational::valid(type.token)) reject("invalid data container");
        if (type.kind == Kind::DbCommon && !db_common::valid(type.token)) reject("invalid data options");
        if (type.kind == Kind::Stopwatch && type.token) reject("invalid Stopwatch type identity");
        if (type.kind == Kind::DateFormatInfo && type.token) reject("invalid date format type");
        if (type.kind == Kind::DateZoneInfo && type.token) reject("invalid time zone type");
        if (type.kind == Kind::NullableIntegerArray && !exact_array(type)) reject("invalid nullable array type");
        if (type.kind == Kind::DecimalArray && type.token) reject("invalid Decimal array type");
        if (type.kind == Kind::TimeSpanArray && type.token) reject("invalid TimeSpan array type");
        if ((type.kind == Kind::ZoneRule || type.kind == Kind::ZoneRuleArray ||
             type.kind == Kind::ZoneTransition) && type.token) reject("invalid time zone rule type");
        if (type.kind == Kind::SyncPrimitive && !sync_primitive::valid(type.token)) reject("invalid synchronization type");
        if (type.kind == Kind::SpinValue && (type.token != 1 && type.token != 2)) reject("invalid spin type");
        if (type.kind == Kind::XmlSettings && type.token >= xml_settings_count) {
            reject("invalid XML settings type");
        }
        if (linked_ && linked_->flush_worker() &&
            (type == stream_work_slot::singleton || type == stream_work_slot::action)) return;
        if (linked_ && linked_->apm_worker() &&
            (stream_apm_slot::valid(type) || type == stream_apm_slot::scheduler ||
             type == Type{Kind::TaskAwaiter, 1})) return;
        if ((type.kind == Kind::TaskService && (type.token < 1 || type.token == 5 || type.token > 12)) ||
            (type.kind == Kind::AsyncResult && type.token) ||
            (type.kind == Kind::TaskValue && type.token > 4 && !async_scalar(type)) ||
            (type.kind == Kind::TaskAwaiter && type.token > 6 && !async_awaiter(type)) ||
            (type.kind == Kind::ValueTaskInt && type.token != 1 && !async_result_value(type)) ||
            (type.kind == Kind::TaskArray && type.token > 1) ||
            (type.kind == Kind::TaskSource && type.token != 1 && !async_scalar(type)) ||
            (type.kind == Kind::AsyncBuilder && (type.token > 6 && !async_scalar(type))) ||
            (type.kind == Kind::AsyncCursor && type.token) ||
            (type.kind == Kind::IntEnumerable && type.token > 7 && !grouping::type(type)) ||
            ((type.kind == Kind::DateTime || type.kind == Kind::DateTimeOffset ||
              endpoint_kind(type.kind) || type.kind == Kind::IPAddress || type.kind == Kind::HttpMethod ||
              type.kind == Kind::SocketAddress ||
              type.kind == Kind::PhysicalAddress ||
              type.kind == Kind::JsonNaming ||
              type.kind == Kind::JsonDoc ||
              type.kind == Kind::JsonWriter ||
              codec_stream_kind(type.kind) ||
              type.kind == Kind::EncoderFallback || type.kind == Kind::DecoderFallback ||
              type.kind == Kind::Encoding || type.kind == Kind::UnicodeRange ||
              type.kind == Kind::IntOrdered ||
              type.kind == Kind::ReadOnlyBuilder ||
              (type.kind == Kind::IntList && !list_interface::view(type)) ||
              (list_container(type.kind) && !set_interface::view(type) && !stack_value_type(type)) ||
              (type.kind == Kind::IntListEnumerator && type.token > static_cast<uint32_t>(IteratorFamily::StringHash)) ||
              (type.kind == Kind::StringList && type.token > 1) || closed_list({type.kind}) ||
              type.kind == Kind::StringQueue || type.kind == Kind::ObjectQueue ||
              (type.kind == Kind::ProcessStartInfo && type.token > diagnostics::max_token &&
               !managed_stack::supported(type)) ||
              type.kind == Kind::TraceListeners || type.kind == Kind::CancelSource || type.kind == Kind::Uri ||
              type.kind == Kind::RandomValue) &&
             type.token)) {
            reject("invalid projected value identity");
        }
        if ((type.kind == Kind::LinkedList || type.kind == Kind::LinkedListNode ||
             type.kind == Kind::LinkedListEnumerator) && !linked_list_element_tag(type.token))
            reject("invalid linked list element type");
        if (type.kind == Kind::SerializationInfo && type.token > 1) reject("invalid serialization info type");
        if (type.kind == Kind::FormatterConverter && type.token > 1) reject("invalid formatter converter type");
        if (type.kind == Kind::JsonNode && !json_tree::valid(type)) reject("invalid JSON node identity");
        if (type.kind == Kind::WebEncoder && type.token > 4) reject("invalid web encoder identity");
        if (type.kind == Kind::IoRecord && type != io_record::field_parser &&
            !io_record::pipe_io::valid(type) && !network_option::valid(type.token) &&
            !io_record::tar::valid(type) &&
            !header_record::valid(type.token) &&
            !service_option::valid(type.token) &&
            !io_record::resources::valid(type) &&
            (type.token < 1 || type.token > 22)) reject("invalid I/O record");
        if ((type.kind == Kind::AssemblyContext && !valid_handle(type)) ||
            (type.kind == Kind::ComponentEvent && component_event_type(module_, type.token) != type)) {
            reject("invalid projected reference identity");
        }
        if (type.kind == Kind::AssemblyArray || type.kind == Kind::AssemblyEnumerable) {
            const auto row = type.token & 0xffffffu;
            if (assembly_context_type(module_, type.token) != Type{Kind::AssemblyContext, type.token} ||
                (!loader_context_ref(module_, row) && !runtime_type(module_, row, "Assembly", "System.Reflection") &&
                 !(type.kind == Kind::AssemblyArray && runtime_type(module_, row, "AssemblyName", "System.Reflection")))) {
                reject("invalid assembly sequence element");
            }
        }
        if (type.token && enum_array_kind(type.kind)) {
            const auto* storage = enum_array_storage(module_, type.token);
            if (linked_ || !storage || storage->kind != type.kind) reject("invalid enum array type");
        }
        if (value_span_kind(type.kind) && value_span_array(type) == Kind::Void)
            reject("invalid span value type");
        if ((type.kind == Kind::DoubleArray && type.token) ||
            (numeric_span_kind(type.kind) && numeric_span_array(type.token) == Kind::Void))
            reject("invalid numeric array or span");
        if (type.kind != Kind::StructArray) {
            return;
        }
        const auto element_token = struct_element_token(type);
        if (closed_static_receiver({Kind::Struct, element_token})) {
            root_layout({Kind::Struct, element_token});
            return;
        }
        const auto& element = lookup(module_.classes, element_token);
        const bool imported_value = imported_static_value::imported_value_type(plan_, element_token);
        if (!imported_value && (element_token >> 24) != 2) {
            reject("invalid struct array element");
        }
        if (!element.value_type || element.generic || element.is_interface) {
            reject("invalid struct array element");
        }
        const auto layout = imported_value ? (element.attributes & 0x18u)
                                           : (module_.tables.get(2, type.token & 0xffffffu, 0) & 0x18u);
        if (layout != 0x08u && layout != 0x10u) {
            reject("unsupported struct array layout", 5);
        }
        if (imported_value) root_layout({Kind::Struct, element_token});
    }

    Type array_of(Type element) const {
        if (element == integer) {
            return array;
        }
        const Type result{Kind::StructArray, element.token};
        check_declared_type(result);
        return result;
    }

    bool valid_handle(Type type) const {
        if (type.kind == Kind::Tuple) {
            return type.token >= 1 && type.token <= 21;
        }
        if (type.kind == Kind::AssemblyContext) return assembly_context_type(module_, type.token) == type;
        if (type.kind == Kind::DynamicHandle) return dynamic_handle(type);
        if (member_query::local(type) || type == Type{Kind::FieldInfo} || type == Type{Kind::FieldInfoArray} ||
            type == Type{Kind::AsyncResult}) return true;
        if (type.kind == Kind::AppDomain && (type.token >> 24) == 1) {
            const auto rid = type.token & 0xffffffu;
            return rid && rid <= module_.tables.count(1) &&
                   (runtime_type(module_, rid, "AppDomain") || runtime_type(module_, rid, "AppDomainSetup") ||
                    runtime_type(module_, rid, "FrameworkName", "System.Runtime.Versioning") ||
                    runtime_type(module_, rid, "Version") || runtime_type(module_, rid, "OperatingSystem") ||
                    runtime_type(module_, rid, "PermissionSet", "System.Security"));
        }
        return type.kind == Kind::Attribute && attribute_type(module_, type.token);
    }

    // The AppDomain carrier also represents Version, AppDomainSetup and
    // other projected values. Only the real domain can be an event sender.
    bool app_domain_reference(Type type) const {
        return type.kind == Kind::AppDomain && valid_handle(type) &&
               runtime_type(module_, type.token & 0xffffffu, "AppDomain");
    }

    bool record_reference(Type type) const {
        return type.kind == Kind::AppDomain && valid_handle(type) &&
               (runtime_type(module_, type.token & 0xffffffu, "Version") ||
                runtime_type(module_, type.token & 0xffffffu, "OperatingSystem"));
    }

    static bool concrete_array(Type type) {
        return type == array || rectangular_type(type) || type.kind == Kind::StructArray;
    }

    bool clone_contract(Type type) const {
        const auto rid = type.token & 0xffffffu;
        return type.kind == Kind::Object && (type.token >> 24) == 1 && rid && rid <= module_.tables.count(1) &&
               runtime_type(module_, rid, "ICloneable");
    }

    static bool gc_object_argument(const Call& target, Type value) {
        const bool wrapper = value.kind == Kind::WeakTarget && root_bind::reference(value);
        const bool builder = value == Type{Kind::Builder};
        const bool writer = value == io_record::string_writer || value == io_record::writer;
        const bool random = value == Type{Kind::RandomValue};
        const bool ll_ref = linked_list_reference_type(value);
        if (!wrapper && !builder && !writer && !random && !ll_ref && !root_bind::heap_array(value.kind)) return false;
        switch (target.builtin) {
        case Builtin::ObjectReferenceEquals: return wrapper || builder || writer || random || ll_ref;
        case Builtin::GCGetGeneration: return !writer;
        case Builtin::GCKeepAlive: return true;
        case Builtin::GCSuppressFinalize: case Builtin::GCReRegisterForFinalize:
            return !wrapper && !builder && !writer && !random && !ll_ref;
        case Builtin::GCCollect:
            return !builder && !writer &&
                   ((target.owner == Type{} && target.id == static_cast<uint32_t>(GCOperation::HandleAlloc)) ||
                    (target.owner == Type{Kind::GCHandle} && target.id == static_cast<uint32_t>(GCOperation::HandleSet)));
        case Builtin::RootOperation:
            return !writer && (target.owner == root_bind::untyped || target.owner == root_bind::object_ref) &&
                   (target.id == static_cast<uint32_t>(root_bind::Op::NewWeak) ||
                    target.id == static_cast<uint32_t>(root_bind::Op::SetTarget));
        default: return false;
        }
    }

    bool accepts(Type expected, Type actual) const {
        if (expected == int_order_slot)
            return actual == expected || actual == Type{Kind::IntComparer} || actual.kind == Kind::Null;
        const auto receiver = order_interface_receiver(expected);
        if (receiver != Type{}) {
            return actual == expected || actual == receiver || actual.kind == Kind::Null ||
                   (receiver == Type{Kind::IntComparer} && actual == int_order_slot) ||
                   (!linked_ && actual.kind == Kind::Object && order_implementation(module_, receiver, actual.token));
        }
        if (clone_contract(expected)) {
            if (actual.kind == Kind::Object)
                return expected == actual || imported_interface_match(module_, expected.token, actual.token);
            return actual.kind == Kind::Null || actual == text || actual == array || actual.kind == Kind::Delegate ||
                   actual.kind == Kind::SystemArray || actual.kind == Kind::StructArray ||
                   (record_reference(actual) && runtime_type(module_, actual.token & 0xffffffu, "Version"));
        }
        if (expected == root_object && (record_reference(actual) || linked_list_reference_type(actual))) return true;
        if (expected == root_object && stack_value_type(actual)) return true;
        if (expected == root_object && actual == Type{Kind::Stopwatch}) return true;
        if (expected == Type{Kind::IntEnumerable} && actual == Type{Kind::LinkedList, 8}) return true;
        if (expected == PairCollection::contract)
            return actual == expected || actual == Type{Kind::IntMap, map_hash} || actual == Type{Kind::Null};
        if (actual == PairCollection::contract) return false;
        if (set_interface::view(expected)) return set_interface::accepts(expected, actual);
        if (set_interface::view(actual)) return false;
        if (list_interface::view(expected)) {
            return actual == expected || actual == Type{Kind::IntList} || actual == Type{Kind::Null} ||
                   (expected == list_interface::counted && actual == list_interface::readable) ||
                   (expected == list_interface::collection && actual == list_interface::writable);
        }
        if (list_interface::view(actual)) return false;
        // Conversion to IFormatProvider is one-way. TextInfo, DateTimeFormatInfo
        // and arbitrary user objects are outside this number-format projection.
        if (expected == number_provider)
            return actual == number_provider || actual == Type{Kind::InvariantCulture} ||
                   actual == invariant_number_info || actual == Type{Kind::Null};
        if (expected.kind == Kind::ClaimsReference) return claims::assignable(expected, actual);
        if (expected == Type{Kind::FormatterConverter, 1} && actual == Type{Kind::FormatterConverter}) return true;
        if (!actual.token && !expected.token && persistent::converts(actual.kind, expected.kind)) return true;
        if (expected == root_object && bit_reference(actual)) return true;
        if (grouping::accepts(expected, actual)) return true;
        if (component_convert::accepts(expected, actual)) return true;
        if (expected == Type{Kind::IntMap, map_immutable_interface} && actual.kind == Kind::IntMap &&
            (actual.token == map_immutable || actual.token == map_immutable_sorted)) return true;
        if (expected.kind == Kind::IntMap && expected.token >= map_interface && expected.token <= map_sequence) {
            if (actual.kind == Kind::IntMap && ((actual.token >= map_hash && actual.token <= map_ordered) ||
                actual.token == map_concurrent || actual.token == map_wrapper || actual.token == map_frozen_dict ||
                (actual.token >= map_immutable && actual.token <= map_sorted_builder) ||
                (actual.token == map_immutable_interface && expected.token != map_interface))) return true;
            if (expected.token == map_sequence && (actual == Type{Kind::IntPairArray} ||
                actual == Type{Kind::IntMap, map_interface} || actual == Type{Kind::IntMap, map_readonly})) return true;
        }
        if (expected.kind == Kind::IntMap && actual.kind == Kind::IntMap &&
            (expected.token == map_collection || expected.token == map_generic_sequence) &&
            ((actual.token >= 4 && actual.token <= 9) || actual.token == map_collection ||
             actual.token == map_wrapped_keys || actual.token == map_wrapped_values)) return true;
        if (actual == Type{Kind::LegacyMap, 5} && expected == Type{Kind::LegacyMap, 9}) return true;
        if (actual.kind == Kind::LegacyMap && (actual.token <= 5 || actual.token == 9) && (expected == Type{Kind::ExceptionData} ||
            expected == Type{Kind::LegacyCollection} || expected == root_object)) return true;
        if (actual == Type{Kind::LegacyMapCursor} && expected == Type{Kind::ArrayEnumerator}) return true;
        if (expected == Type{Kind::LegacyView} && actual == Type{Kind::LegacyList}) return true;
        if (expected == Type{Kind::LegacyCollection} &&
            (actual == Type{Kind::LegacyList} || actual == Type{Kind::LegacyView})) return true;
        if (expected == root_object && (actual == Type{Kind::LegacyList} || actual == Type{Kind::LegacyView} ||
            actual == Type{Kind::LegacyCollection})) return true;
        if (expected.kind == Kind::SyncPrimitive && actual.kind == Kind::SyncPrimitive)
            return sync_primitive::accepts(expected.token, actual.token);
        if (expected == Type{Kind::IoRecord, network_option::header_values} &&
            (actual == Type{Kind::StringArray} || actual == Type{Kind::LinkedList, 14}))
            return true;
        if (expected.kind == Kind::AssemblyEnumerable && actual.kind == Kind::AssemblyArray)
            return module_.assignable(expected, actual);
        if (diagnostics::accepts(expected, actual)) return true;
        if (expected.kind == Kind::BufferOwner && actual.kind == Kind::BufferOwner)
            return module_.assignable(expected, actual);
        if (component_model::member_base(expected, actual)) return true;
        if (annotations::compatible(module_, expected, actual)) return true;
        if (expected.kind == Kind::RegexReference && actual.kind == Kind::RegexReference)
            return module_.assignable(expected, actual);
        if (access_model::base(expected, actual)) return true;
        if (expected.kind == Kind::XmlSettings && actual.kind == Kind::XmlSettings)
            return module_.assignable(expected, actual);
        if (cert_data::base(expected, actual)) return true;
        if (expected.kind == Kind::DataContainer && actual.kind == Kind::DataContainer)
            return relational::assignable(expected.token, actual.token);
        if (expected.kind == Kind::CalendarReference && actual.kind == Kind::CalendarReference)
            return module_.assignable(expected, actual);
        if (expected.kind == Kind::WebEncoder && actual.kind == Kind::WebEncoder)
            return module_.assignable(expected, actual);
        // RenamedEventArgs and StringReader can call inherited members.
        if (json_tree::valid(expected) && json_tree::valid(actual))
            return module_.assignable(expected, actual);
        if (expected.kind == Kind::IoRecord && actual.kind == Kind::IoRecord)
            return module_.assignable(expected, actual);
        // AddressFamily is declared on EndPoint. Its two concrete receivers
        // remain distinct for all operations requiring an exact reference.
        if (expected == Type{Kind::EndPoint} && endpoint_kind(actual.kind))
            return module_.assignable(expected, actual);
        if (expected == Type{Kind::IntEnumerable, 1} && actual == Type{Kind::IntEnumerable, 2}) return true;
        if (expected == Type{Kind::IntEnumerable, 3} && actual == Type{Kind::IntEnumerable, 4}) return true;
        // Only erase to System.Array. A concrete vector or matrix must still
        // pass a checked cast before a typed element access or return.
        if (expected == Type{Kind::SystemArray} && concrete_array(actual)) return true;
        if (reference_matrix(expected) && reference_matrix(actual)) return module_.assignable(expected, actual);
        if ((expected == Type{Kind::IntEnumerable} || expected == queryable::sequence ||
             expected == queryable::untyped) &&
            (actual == queryable::sequence || actual == queryable::ordered)) return true;
        // Static parameter, local and return slots accept the same closed
        // integer containers as direct LINQ inputs. Keep the concrete handle.
        if (expected == Type{Kind::IntEnumerable} && module_.assignable(expected, actual)) return true;
        if (expected == Type{Kind::TaskValue} && actual.kind == Kind::TaskValue) return actual.token <= 4 || async_scalar(actual);
        if (expected == apm_result && actual.kind == Kind::TaskValue) return actual.token <= 4 || async_scalar(actual);
        if (expected == apm_callback && actual.kind == Kind::Delegate && (actual.token >> 24) == 1)
            return runtime_type(module_, actual.token & 0xffffffu, "AsyncCallback");
        if (expected == Type{Kind::ITuple} && actual.kind == Kind::Tuple) return valid_handle(actual);
        if (expected.kind == Kind::DynamicHandle && actual.kind == Kind::Object) {
            return dynamic_binder_accepts(module_, expected, actual);
        }
        if (expected.kind == Kind::DynamicHandle && actual.kind == Kind::DynamicHandle) {
            return dynamic_assignable(expected, actual);
        }
        if (root_bind::wrapper_element(expected) != Type{})
            return actual == expected || actual.kind == Kind::Null;
        if (expected == Type{Kind::ObjectArray} && root_bind::wrapper_element(actual) != Type{}) return true;
        if (expected.kind == Kind::ObjectArray && typed_reference_vector(actual))
            return module_.assignable(expected, actual);
        if (expected == Type{Kind::ExceptionList, 1}) {
            return module_.assignable(expected, actual);
        }
        if (exact_reference(expected) || exact_reference(actual)) {
            return exact_reference(expected) && (actual == expected || actual.kind == Kind::Null);
        }
        if (expected.kind == Kind::BoxedStruct) {
            return actual == expected || actual.kind == Kind::Null;
        }
        if (actual.kind == Kind::BoxedStruct) {
            return expected.kind == Kind::Object &&
                   (!expected.token || implemented_by(expected.token, actual.token));
        }
        return expected == actual || (reference(expected) && reference(actual) &&
                                     module_.assignable(expected, actual));
    }

    // A verifier-only tag, never a storage location. A selection involving
    // a frame slot can be read only while that frame is alive.
    static constexpr Type selected_decimal{Kind::DecimalAddress, UINT32_MAX - 1};

    bool decimal_slot(const Slot& slot, const State& state) const {
        return slot.type == Type{Kind::DecimalAddress} && slot.lifetime == Lifetime::Frame &&
               slot.slot_address && slot.origin && slot.origin <= declared_.size() &&
               declared_[slot.origin - 1] == Type{Kind::Decimal} &&
               state.variables.at(slot.origin - 1).type == Type{Kind::Decimal} &&
               !slot.current_this && slot.access != Access::Direct;
    }

    bool decimal_borrow(const Slot& slot) const {
        if (linked_ || slot.type.kind != Kind::DecimalAddress || !slot.type.token ||
            slot.access != Access::ReadOnly || slot.origin || slot.slot_address || slot.current_this)
            return false;
        if (slot.type == selected_decimal) return slot.lifetime == Lifetime::Frame;
        if (slot.lifetime != Lifetime::External) return false;
        if (slot.type.token == decimal_element_borrow) return true;
        if (slot.type.token >> 24 != 4) return false;
        const auto& field = lookup(plan_.fields, slot.type.token);
        return !field.is_static && field.type == Type{Kind::Decimal};
    }

    bool join_operand(State& saved, const State& incoming, size_t i, uint32_t target) {
        auto& slot = saved.stack[i];
        const auto& other = incoming.stack[i];
        if (!linked_ && slot.type.kind == Kind::DecimalAddress && other.type.kind == Kind::DecimalAddress &&
            (slot.origin != other.origin || slot.type == selected_decimal || other.type == selected_decimal)) {
            // Check definite assignment on each edge before merging the variables.
            // Discard write permissions and any single initialization origin. The
            // executor retains the actual owner and reads it after argument effects.
            if ((!decimal_slot(slot, saved) && !decimal_borrow(slot)) ||
                (!decimal_slot(other, incoming) && !decimal_borrow(other)))
                fail(method_.token, target, 5, "invalid Decimal address at join");
            if (slot.type == selected_decimal) return false;
            slot = {selected_decimal, Lifetime::Frame, Access::ReadOnly};
            return true;
        }
        return join(slot, other, target);
    }

    bool join(Slot& slot, const Slot& other, uint32_t target) {
        if (slot.type.kind == Kind::Void) {
            return false;
        }
        if (other.type.kind == Kind::Void) {
            slot = {};
            return true;
        }
        if (slot.json_slice != other.json_slice)
            fail(method_.token, target, 3, "incompatible JSON text views");
        if (slot.uninitialized_this != other.uninitialized_this) {
            fail(method_.token, target, 3, "inconsistent constructor state");
        }
        bool changed = false;
        // On a 32-bit target ByRef is shared by int, nint and nuint.
        // On a 64-bit target NativeAddress also represents long and ulong.
        const bool same_address = slot.type == other.type &&
            (slot.type == Type{Kind::ByRef} || wide_reference(slot.type));
        if (same_address && slot.address_element != other.address_element &&
            (native_tag(slot.address_element) || native_tag(other.address_element) ||
             (slot.address_element && other.address_element)))
            fail(method_.token, target, 5, "ambiguous initialization address at join");
        if (slot.origin != other.origin) {
            // Only initialized addresses of identical numeric storage can
            // forget the exact variable. Never credit a store to both paths.
            if (!same_address || !slot.address_element || slot.address_element != other.address_element ||
                slot.lifetime == Lifetime::None || other.lifetime == Lifetime::None ||
                (!slot.slot_address && slot.origin) || (!other.slot_address && other.origin))
                fail(method_.token, target, 5, "ambiguous initialization address at join");
            changed = slot.origin != 0;
            slot.origin = 0;
        }
        if (slot.numeric_argument && slot.numeric_argument != other.numeric_argument) {
            slot.numeric_argument = 0;
            changed = true;
        }
        if (slot.array_u64 && !other.array_u64) {
            slot.array_u64 = false;
            changed = true;
        }
        if (slot.cursor_owner && slot.cursor_owner != other.cursor_owner) {
            slot.cursor_owner = 0;
            changed = true;
        }
        if (slot.address_element && !other.address_element) {
            slot.address_element = 0;
            changed = true;
        }
        if (slot.type != other.type) {
            const auto shared = access_model::common(slot.type, other.type);
            if (shared.kind != Kind::Void) {
                changed = slot.type != shared;
                slot.type = shared;
            }
        }
        if (slot.type != other.type && decimal_borrow(slot) && decimal_borrow(other)) {
            // Both producers proved a readonly Decimal. Keep the first type as
            // a verifier witness only. Runtime values retain their actual field
            // or element and owner through the call.
        } else if (slot.type != other.type && slot.type.kind == Kind::StaticReferenceAddress &&
                   other.type.kind == Kind::StaticReferenceAddress) {
            // The verifier keeps a witness for the exact closed pointee.
            // The runtime address still identifies the branch's actual slot.
            if (lookup(plan_.fields, slot.type.token).type != lookup(plan_.fields, other.type.token).type)
                fail(method_.token, target, 3, "incompatible static reference fields at join");
        } else if (slot.type != other.type && slot.type.kind == other.type.kind &&
                   (slot.type.kind == Kind::StructReferenceAddress ||
                    (slot.type.kind == Kind::ReferenceAddress && (slot.type.token >> 24) == 4 &&
                     (other.type.token >> 24) == 4))) {
            // Each ldflda proved its own owner. Keep one FieldDef to describe
            // the pointee at this join, never as the runtime storage location.
            // Projected types alone may erase modifiers or array element tags.
            const auto a = slot.type.token;
            const auto b = other.type.token;
            if ((a >> 24) != 4 || (b >> 24) != 4)
                fail(method_.token, target, 3, "incompatible reference fields at join");
            const auto left = module_.tables.blob(module_.tables.get(4, a & 0xffffffu, 2));
            const auto right = module_.tables.blob(module_.tables.get(4, b & 0xffffffu, 2));
            const auto* bytes = module_.image.bytes.data();
            if (lookup(plan_.fields, a).type != lookup(plan_.fields, b).type ||
                left.size != right.size || !std::equal(bytes + left.offset, bytes + left.offset + left.size,
                                                      bytes + right.offset))
                fail(method_.token, target, 3, "incompatible reference fields at join");
        } else if (slot.type != other.type && pointer_type(slot.type) && pointer_type(other.type)) {
            // Keep one stable signature witness only after both branches
            // prove the same storage, modifiers and Param directions.
            const auto merged = compatible_pointer(slot.type, other.type, target);
            changed = slot.type != merged;
            slot.type = merged;
        } else if (slot.type != other.type && concrete_array(slot.type) && concrete_array(other.type)) {
            // Only the common base survives a choice between different array shapes.
            // The actual handle still owns its bounds and requires a checked cast for typed access.
            slot.type = {Kind::SystemArray};
            changed = true;
        } else if (!accepts(slot.type, other.type)) {
            if (accepts(other.type, slot.type)) {
                slot.type = other.type;
            } else {
                // Distinct class references can meet before isinst/castclass
                // or an object local. Retain only their common object view.
                const auto class_reference = [&](Type type) {
                    return (type.kind == Kind::Object && (type.token >> 24) == 2 &&
                            module_.classes.count(type.token)) || record_reference(type) || type == text;
                };
                if (!class_reference(slot.type) || !class_reference(other.type) ||
                    !accepts(root_object, slot.type) || !accepts(root_object, other.type))
                    fail(method_.token, target, 3, "incompatible stack types at join");
                slot.type = root_object;
            }
            changed = true;
        }
        if (other.lifetime != Lifetime::None &&
            (slot.lifetime == Lifetime::None ||
             (other.lifetime == Lifetime::Frame && slot.lifetime != Lifetime::Frame))) {
            slot.lifetime = other.lifetime;
            changed = true;
        }
        if (other.access == Access::ReadOnly && slot.access != Access::ReadOnly) {
            slot.access = Access::ReadOnly;
            changed = true;
        }
        if (slot.out_argument != other.out_argument)
            fail(method_.token, target, 5, "ambiguous out argument at join");
        if (slot.out_written && !other.out_written) {
            slot.out_written = false;
            changed = true;
        }
        if (other.may_be_boxed && !slot.may_be_boxed) {
            slot.may_be_boxed = true;
            changed = true;
        }
        if (other.may_be_exception && !slot.may_be_exception) {
            slot.may_be_exception = true;
            changed = true;
        }
        if (slot.suspended != SuspendedException::None && slot.suspended != other.suspended) {
            slot.suspended = SuspendedException::None;
            changed = true;
        }
        if (slot.linked_box && slot.linked_box != other.linked_box) {
            slot.linked_box = 0;
            changed = true;
        }
        if (slot.box_sources) {
            // Union only proven alternatives. A single unknown path invalidates
            // the entire proof, even if every earlier edge was a supported box.
            const auto sources = other.box_sources ? slot.box_sources | other.box_sources : 0;
            if (slot.box_sources != sources) {
                slot.box_sources = static_cast<uint16_t>(sources);
                changed = true;
            }
        }
        if (slot.boxed_enum && slot.boxed_enum != other.boxed_enum) {
            slot.boxed_enum = 0;
            changed = true;
        }
        if (slot.database_value && !other.database_value) {
            slot.database_value = false;
            changed = true;
        }
        if (slot.boxed_geometry && !other.boxed_geometry) {
            slot.boxed_geometry = false;
            changed = true;
        }
        if (slot.zero && !other.zero) {
            slot.zero = false;
            changed = true;
        }
        if (slot.native && !other.native) {
            slot.declared_native = other.declared_native;
            slot.native = false;
            changed = true;
        }
        if (slot.declared_native && !other.declared_native && !other.native) {
            slot.declared_native = false;
            changed = true;
        }
        if (!slot.virtual_pointer && other.virtual_pointer) {
            slot.virtual_pointer = true;
            changed = true;
        }
        if (slot.machine_reference && (!other.machine_reference || slot.current_this != other.current_this)) {
            slot.machine_reference = false;
            changed = true;
        }
        if (slot.current_this && !other.current_this) {
            slot.current_this = false;
            changed = true;
        }
        if (slot.default_order && !other.default_order) {
            slot.default_order = false;
            changed = true;
        }
        if (slot.writable_rest && !other.writable_rest) {
            slot.writable_rest = false;
            changed = true;
        }
        if (slot.machine_field != other.machine_field) reject("ambiguous machine field address");
        if (slot.integer_variable && slot.integer_variable != other.integer_variable) {
            slot.integer_variable = 0;
            changed = true;
        }
        if (slot.slot_address && !other.slot_address) {
            slot.slot_address = false;
            changed = true;
        }
        return changed;
    }

    void charge(size_t count) {
        if (count > remaining_) {
            reject("typed verification work limit", 7);
        }
        remaining_ -= count;
    }

    void schedule(Path path, const State& incoming) {
        const auto pc = path.first;
        if (pc >= function_.code.size()) {
            reject("control flow outside method");
        }
        // Bound both repeated joins and snapshot storage for hostile products
        // of method length, variable count, stack height and branch fan-out.
        charge(8 + incoming.variables.size() + incoming.stack.size());
        auto inserted = entries_.try_emplace(path);
        auto& entry = inserted.first->second;
        bool changed = inserted.second;
        if (changed) {
            entry.state = incoming;
        } else {
            const auto target = function_.code[pc].il;
            auto& saved = entry.state;
            if (saved.needs_ctor != incoming.needs_ctor || saved.initialized_fields != incoming.initialized_fields ||
                saved.snapshot != incoming.snapshot || saved.stack.size() != incoming.stack.size()) {
                fail(method_.token, target, 3, "inconsistent constructor state or stack height at join");
            }
            for (size_t i = 0; i < saved.stack.size(); ++i) {
                changed |= join_operand(saved, incoming, i, target);
            }
            for (size_t i = 0; i < saved.variables.size(); ++i) {
                changed |= join(saved.variables[i], incoming.variables[i], target);
            }
        }
        if (changed && !entry.queued) {
            queue_.push_back(path);
            entry.queued = true;
        }
    }

    static bool inside(uint32_t pc, uint32_t first, uint32_t end) {
        return first <= pc && pc < end;
    }

    enum class Edge { Fallthrough, Branch, Leave };

    static bool catch_handler(const Handler& h) {
        return h.catch_type != 0 || h.filter != UINT32_MAX;
    }

    Path cleanup(const Handler& h, Path next) {
        const auto key = std::make_pair(h.handler, next);
        const auto id = static_cast<uint32_t>(continuations_.size());
        const auto result = cleanup_ids_.try_emplace(key, id);
        if (result.second) {
            continuations_.push_back({&h, next});
        }
        return {h.handler, result.first->second};
    }

    // A nested handler inside this cleanup preserves its pending resume.
    // An exception escaping it abandons the resume, including any cleanups
    // not yet entered. Outer protected regions have their own exception edges.
    uint32_t enclosing_cleanup(uint32_t pc, uint32_t dest) {
        for (auto id = continuation_; id; id = continuations_[id].next.second) {
            charge(1);
            const auto& h = *continuations_[id].cleanup;
            if (inside(pc, h.handler, h.handler_end) && inside(dest, h.handler, h.handler_end)) {
                return id;
            }
        }
        return 0;
    }

    void edge(uint32_t pc, uint32_t target, Edge edge_kind) {
        charge(function_.handlers.size());
        Path path{target, continuation_};
        bool exits_region = false;
        // decode_handlers orders inner clauses first. Build a continuation
        // from the outside in so the innermost cleanup runs first.
        for (auto it = function_.handlers.rbegin(); it != function_.handlers.rend(); ++it) {
            const auto& h = *it;
            const bool in_try = inside(pc, h.begin, h.end);
            const bool to_try = inside(target, h.begin, h.end);
            const bool in_handler = inside(pc, h.handler, h.handler_end);
            const bool to_handler = inside(target, h.handler, h.handler_end);
            if (inside(pc, h.filter, h.handler) != inside(target, h.filter, h.handler)) {
                reject("illegal transfer across filter boundary");
            }
            if (edge_kind == Edge::Leave) {
                if ((!in_try && to_try) || (!in_handler && to_handler)) {
                    reject("leave enters protected region");
                }
                if (!catch_handler(h) && in_handler && !to_handler) {
                    reject("leave exits cleanup");
                }
                exits_region |= (in_try && !to_try) || (in_handler && !to_handler);
                if (!catch_handler(h) && !h.fault && in_try && !to_try) {
                    path = cleanup(h, path);
                }
            } else if (in_handler != to_handler ||
                       (in_try != to_try && !(edge_kind == Edge::Fallthrough && target == h.begin &&
                                             state_.stack.empty()))) {
                reject("illegal transfer across exception boundary");
            }
        }
        if (edge_kind == Edge::Leave && continuation_ && !exits_region) {
            reject("leave directly inside cleanup");
        }
        schedule(path, state_);
    }

    const Handler* exceptions(uint32_t pc, uint32_t op, const Handler*& filter) {
        const Handler* handler = nullptr;
        const Handler* inner_try = nullptr;
        charge(function_.handlers.size());
        for (const auto& h : function_.handlers) {
            const bool in_try = inside(pc, h.begin, h.end);
            const bool in_handler = inside(pc, h.handler, h.handler_end);
            if (inside(pc, h.filter, h.handler)) {
                if (op == 0x2a || op == 0xdd || op == 0xde || op == 0xdc || op == 0xfe1a) {
                    reject("invalid filter exit");
                }
                filter = &h;
            }
            // Clauses are sorted by try length. A short try can have a
            // large finally that contains another try and its handlers.
            if (in_handler && (!handler || inside(h.handler, handler->handler, handler->handler_end))) {
                handler = &h;
            }
            if (in_try && !inner_try) {
                inner_try = &h;
            }
            if (op == 0x2a && (in_try || in_handler)) {
                reject("ret in protected region");
            }
            // A rejected or faulting filter resumes search at the next
            // sibling. Its writes are observable even on that path. Feed
            // all possible failure sites into the remaining clauses so a
            // shortened byref lifetime cannot be lost after endfilter.
            const bool after_filter = filter && filter != &h &&
                                      filter->begin == h.begin && filter->end == h.end;
            if (in_try || after_filter) {
                const auto outer = enclosing_cleanup(pc, h.handler);
                if (!catch_handler(h)) {
                    schedule(cleanup(h, {unwinding, outer}), {state_.variables, {}, state_.needs_ctor});
                    continue;
                }
                if (!method_.max_stack) {
                    reject("catch exceeds MaxStack");
                }
                if (h.filter != UINT32_MAX) {
                    schedule({h.filter, outer}, {state_.variables, {exception_slot({Kind::Object})}, state_.needs_ctor});
                    continue;
                }
                const auto type = lookup(plan_.types, h.catch_type);
                if (catch_all(module_, h.catch_type) ? type != root_object : type.kind != Kind::Exception) {
                    reject("invalid catch type");
                }
                // At a fault the evaluation stack is discarded. A variable
                // must be safe on every protected path before a handler read.
                State caught{state_.variables, {exception_slot(type)}, state_.needs_ctor};
                schedule({h.handler, outer}, caught);
            }
        }
        if (op == 0xdc && inner_try &&
            (!handler || !inside(handler->handler, inner_try->begin, inner_try->end))) {
            reject("endfinally exits nested try");
        }
        return handler;
    }

    void push(Slot slot) {
        if (state_.stack.size() >= method_.max_stack || slot.type.kind == Kind::Void) {
            reject("invalid evaluation slot or MaxStack");
        }
        // Register declarations keep their pointee tag. On the evaluation
        // stack ldarg/ldloc and ref returns use the same representation as
        // ldarga, ldloca and ldflda, including their exact storage identity.
        if (tagged_reference(slot.type)) {
            slot.address_element = static_cast<uint8_t>(slot.type.token);
            slot.type.token = 0;
        }
        slot.may_be_boxed |= slot.type.kind == Kind::BoxedStruct;
        slot.may_be_exception |= slot.type.kind == Kind::Exception;
        state_.stack.push_back(slot);
    }

    enum class Use { Value, ConstructorReceiver, ClearReference, Discard, RvaSpan };

    Slot pop(Use use = Use::Value) {
        if (state_.stack.empty()) {
            reject("stack underflow");
        }
        const auto value = state_.stack.back();
        if (value.type.kind == Kind::RvaBytes && use != Use::RvaSpan) {
            reject("unsupported use of static data address", 5);
        }
        if (value.uninitialized_this && use != Use::ConstructorReceiver) {
            reject("uninitialized this");
        }
        if (value.type.kind == Kind::ReferenceAddress && use != Use::ClearReference && use != Use::Discard) {
            reject("unsupported use of reference slot address", 5);
        }
        state_.stack.pop_back();
        return value;
    }

    Slot take(Type expected, bool destination = false) {
        const auto value = pop();
        if (!accepts(expected, value.type)) {
            if (value.type.kind == Kind::PinPointer) reject("unsupported pin pointer use", 5);
            if (expected == number_provider &&
                (value.type.kind == Kind::Object || value.type.kind == Kind::DateFormatInfo))
                reject("unsupported interface format provider", 5);
            // These objects implement a valid interface in CoreLib, but their
            // storage and target slots cannot be projected as a List<Int32>.
            if (list_interface::view(expected) &&
                (value.type == Type{Kind::Array} || value.type == Type{Kind::ReadOnlyArray} ||
                 value.type == Type{Kind::IntCollection} || value.type == Type{Kind::IntImmutableList} ||
                 value.type == Type{Kind::IntImmutableBuilder} ||
                 (expected == list_interface::counted && (int_set_kind(value.type.kind) ||
                    value.type == Type{Kind::IntStack} || value.type == Type{Kind::IntQueue}))))
                reject("unsupported list interface receiver", 5);
            reject("operand type mismatch");
        }
        if (!destination && value.origin && state_.variables.at(value.origin - 1).type.kind == Kind::Void) {
            reject("read through uninitialized address");
        }
        if (!destination && value.out_argument && !state_.variables.at(value.out_argument - 1).out_written)
            reject("read from unassigned out parameter");
        return value;
    }

    Slot take_declared(Type expected, bool destination = false) {
        // A Single[] element keeps its distinct GC root kind at run time.
        // Project only an exact ldelema into a scoped float& declaration.
        if (!linked_ && expected == Type{Kind::NativeAddress, 12} && !state_.stack.empty() &&
            state_.stack.back().type == Type{Kind::SingleAddress} && state_.stack.back().address_element == 12) {
            auto ref = take({Kind::SingleAddress}, destination);
            if (ref.lifetime != Lifetime::External || ref.access == Access::Direct)
                reject("invalid Single array address");
            ref.type = expected;
            ref.lifetime = Lifetime::Frame;
            return ref;
        }
        if (expected == linked_u4_address) {
            const auto ref = take(expected, destination);
            // A span item may also have a U4 tag. Accept only a direct local
            // or the exact declared reference of a previously checked caller.
            if (!ref.slot_address && !ref.numeric_argument) reject("unproven UInt32 reference");
            return ref;
        }
        if (expected != native_address && !tagged_reference(expected)) return take(expected, destination);
        const auto address = take({expected.kind}, destination);
        // An uninitialized wide slot keeps its direct origin instead of an
        // element tag. An out call still has to match its declared storage.
        auto element = address.address_element;
        if (!element && address.slot_address && address.origin && address.type.kind == Kind::NativeAddress)
            element = wide_element(address.origin - 1);
        if (expected.token ? element != expected.token : native_tag(element))
            reject("managed reference storage mismatch");
        return address;
    }

    Type reference_pointee(Type borrow) const {
        // An array slot containing G<T> has the closed element as its
        // witness. It is distinct from a field containing a G<T>[] vector.
        if (borrow.kind == Kind::StructReferenceAddress && closed_identity(borrow.token) &&
            !closed_rank(borrow.token) &&
            closed_reference_vector(module_, {Kind::TypeHandle, borrow.token}) != Type{})
            return {Kind::Object, borrow.token};
        const auto projected = struct_field_borrow::pointee(borrow);
        if (projected != Type{}) return projected;
        return lookup(plan_.fields, borrow.token).type;
    }

    void assign_pointee(const Slot& ref, Type type) {
        if (ref.out_argument) state_.variables.at(ref.out_argument - 1).out_written = true;
        else if (ref.origin) state_.variables.at(ref.origin - 1) = {type};
    }

    void assign_address(Type type) {
        const auto destination = take(address_of(type), true);
        if (destination.access != Access::Writable) {
            reject("write through readonly address");
        }
        assign_pointee(destination, type);
    }

    void native_destination() {
        const auto address = take(native_address, true);
        if (!address.slot_address || address.access != Access::Writable) {
            reject("native integer destination requires a writable variable address");
        }
        if (address.origin) state_.variables.at(address.origin - 1) = {native_width};
    }

    bool boxed_callback(const Function& body, Type value) const {
        if (!closed_static_receiver(value) || body.origin || !body.owner_instance ||
            body.owner != closed_definition(value.token)) return false;
        for (const auto& [key, call] : plan_.calls) {
            if (call.builtin != Builtin::None || (key >> 24) != 0xfd ||
                call.owner != Type{Kind::BoxedStruct, value.token} || dispatch_fault(call.specialization) ||
                (call.specialization >> 24) != 0xff) continue;
            if (&lookup(plan_.methods, call.specialization) == &body && indirect::equal(body.signature, call.signature))
                return true;
        }
        return false;
    }

    bool nullable_receiver(const Function& body, Type value) const {
        if (!plan_.dependencies || !body.method || body.method->flags != 0xc6 ||
            !body.method_arguments.empty() || !body.owner_instance) return false;
        for (const auto& site : plan_.calls) {
            const auto& call = site.second;
            if (call.builtin != Builtin::LinkedNullable || call.specialization >> 24 != 0xff ||
                call.owner != Type{Kind::NullableStruct, value.token}) continue;
            if (&lookup(plan_.methods, call.specialization) == &body && site.first >> 24 == 0xfd &&
                indirect::equal(call.signature, body.signature)) return true;
        }
        return false;
    }

    void value_receiver(Type type, bool initialize, bool allow_element = false) {
        const auto pointer = take(value_address(type), initialize);
        // ldelema does not designate a variable and cannot initialize one.
        // Only checked value operations and linked Nullable<T> can use it.
        if (!linked_ && nullable_integer_address(pointer.type) && !pointer.slot_address &&
            !pointer.origin && !pointer.machine_field && pointer.lifetime == Lifetime::Frame) {
            if (!allow_element) reject("nullable array receiver requires linked method", 5);
            if (pointer.access == Access::Writable || (!initialize && pointer.access == Access::ReadOnly)) return;
            reject("invalid nullable array access");
        }
        // A caller already proved definite assignment at the direct call.
        // The borrow may append or finish, but cannot replace its owner.
        if (!linked_ && !initialize && interpolation_reference(pointer.type) && !pointer.slot_address &&
            !pointer.origin && !pointer.machine_field && pointer.lifetime == Lifetime::External &&
            pointer.access == Access::Writable) return;
        // An alias with no initialization origin selects an already assigned
        // slot. A write must not give definite assignment to either branch.
        if (!linked_ && nullable_local_alias(pointer.type) && pointer.slot_address && !pointer.origin &&
            pointer.lifetime == Lifetime::Frame && pointer.access == Access::Writable) return;
        if (pointer.machine_field) {
            if (!pointer.origin || pointer.access != Access::Writable ||
                (initialize && !machine_temporary(type))) {
                reject("invalid machine field destination");
            }
            return;
        }
        if (!pointer.slot_address || !pointer.origin || pointer.origin > declared_.size() ||
            declared_[pointer.origin - 1] != type || pointer.access != Access::Writable) {
            reject("expected a writable value slot");
        }
        if (initialize) state_.variables[pointer.origin - 1] = {type};
    }

    // A later argument can contain scalar arithmetic before the call.
    // Track the height above this byte reference. No branch, store, or
    // unproven operation may consume it. The call checks all slot types.
    bool linked_byte_consumer(size_t pc, uint32_t tag) {
        size_t above = 0;
        for (size_t i = pc + 1; i < function_.code.size(); ++i) {
            charge(1);
            const auto& ins = function_.code[i];
            const auto op = ins.op;
            if ((op >= 0x02 && op <= 0x09) || op == 0x0e || op == 0x11 || op == 0x12 ||
                (op >= 0x15 && op <= 0x21) || op == 0xfe09 || op == 0xfe0c || op == 0xfe0d) {
                if (++above >= method_.max_stack) return false;
                continue;
            }
            if ((op >= 0x58 && op <= 0x5a) || (op >= 0x5f && op <= 0x64)) {
                if (above < 2) return false;
                --above;
                continue;
            }
            if (op != 0x28 || ins.constraint || !plan_.linked_calls.count(ins.operand)) return false;
            const auto call = plan_.calls.find(ins.operand);
            if (call == plan_.calls.end()) return false;
            const auto& target = call->second;
            const auto& args = target.signature.parameters;
            return (target.method >> 24) == 43 && !target.specialization && !target.signature.instance &&
                   target.builtin == Builtin::None && above < args.size() &&
                   args[args.size() - above - 1] == Type{Kind::ByRef, tag};
        }
        return false;
    }

    Slot interface_box(bool format, bool comparable = false) {
        // BoxedDecimal is a valid IConvertible but uses separate VM storage.
        // Reject it as unsupported before requiring an ordinary object slot.
        if (!state_.stack.empty() && state_.stack.back().type == Type{Kind::BoxedDecimal})
            reject("unsupported decimal interface box", 5);
        const auto self = take(root_object);
        if (self.type != root_object || !self.box_sources ||
            (comparable ? self.box_sources != Slot::rune_box : !format && (self.box_sources & Slot::rune_box)))
            reject("unproven boxed interface receiver", 5);
        if (format) {
            for (const auto& primitive : linked_convertible::types) {
                if (!(self.box_sources & primitive.bit())) continue;
                if (primitive.box != Kind::I8 && primitive.box != Kind::U8 &&
                    primitive.box != Kind::I16 && primitive.box != Kind::U16 &&
                    primitive.box != Kind::I32 && primitive.box != Kind::U32)
                    reject("unsupported local format box", 5);
            }
        }
        return self;
    }

    void variable(uint32_t op, uint32_t index, size_t pc) {
        const bool arg = op <= 0x05 || (op >= 0x0e && op <= 0x10) || (op >= 0xfe09 && op <= 0xfe0b);
        const bool store = (op >= 0x0a && op <= 0x0d) || op == 0x10 || op == 0x13 ||
                           op == 0xfe0b || op == 0xfe0e;
        const bool address = op == 0x0f || op == 0x12 || op == 0xfe0a || op == 0xfe0d;
        if (op <= 0x0d && index != (op - 2) % 4) {
            reject("inconsistent implicit variable index");
        }
        if (index >= (arg ? arguments_ : declared_.size() - arguments_)) {
            reject("invalid variable index");
        }
        const auto position = arg ? index : arguments_ + index;
        if (linked_ && arg && !index && store && linked_->rune_last_utf8()) {
            state_.variables[0] = rune_suffix();
            return;
        }
        if (linked_ && (linked_->stream_span_argument() || linked_->stream_snapshot()) && byte_span(declared_[position])) {
            if (address) return linked_address(function_.code[pc], arg, position);
            if (arg && !store) {
                push(state_.variables.at(position));
            } else if (!arg && store) {
                const auto value = take({Kind::ByteSpan});
                if (value.lifetime != Lifetime::Frame || value.access != Access::ReadOnly ||
                    value.origin != 1 || value.slot_address) reject("invalid stream source span");
                state_.variables[position] = value;
            } else reject("invalid stream span access");
            return;
        }
        if (linked_ && linked_->async_memory() && ((arg && index == 1) || (!arg && !index))) {
            if (address) return linked_address(function_.code[pc], arg, position);
            if (!arg || store) reject("invalid stream memory assignment");
            push(state_.variables.at(position));
            return;
        }
        if (linked_ && arg && linked_->token_argument(static_cast<uint32_t>(position))) {
            if (address) return linked_address(function_.code[pc], arg, position);
            if (store) reject("invalid stream token assignment");
        }
        if (linked_ && arg && (linked_->array_argument() || linked_->buffer_validator() ||
                               linked_->capacity_setter() || linked_->changes_length())) {
            if (store || address) reject("invalid buffer argument access");
            if (declared_[position] == Type{Kind::ByteArray}) {
                if (position != (linked_->buffer_validator() ? 0u : 1u)) reject("invalid linked array position");
                const bool destination = linked_->array_argument() && !linked_->readonly_array();
                push({{Kind::ByteArray}, Lifetime::Frame, destination ? Access::Writable : Access::ReadOnly,
                      false, static_cast<uint32_t>(position + 1)});
                return;
            }
        }
        if (linked_ && arg && linked_->trim_array_entry() && declared_[position] == Type{Kind::CharArray}) {
            if (store || address || position != 1u) reject("invalid Trim array argument access");
            push({{Kind::CharArray}, Lifetime::Frame, Access::ReadOnly, false, 2});
            return;
        }
        if (linked_ && !arg && linked_->trim_array_entry() &&
            (declared_[position] == linked_trim_pointer || declared_[position] == Type{Kind::CharAddress})) {
            if (address) reject("invalid Trim local address");
            const auto expected = declared_[position];
            if (store) {
                const auto source = take(expected);
                if (source.type != expected || source.lifetime != Lifetime::Frame ||
                    source.access != Access::ReadOnly || source.origin != 2 ||
                    source.slot_address || source.current_this)
                    reject("invalid Trim pointer store");
                state_.variables[position] = source;
            } else {
                const auto& source = state_.variables.at(position);
                if (source.type != expected || source.lifetime != Lifetime::Frame ||
                    source.access != Access::ReadOnly || source.origin != 2 ||
                    source.slot_address || source.current_this)
                    reject("uninitialized Trim pointer local");
                push(source);
            }
            return;
        }
        if (linked_ && !arg && linked_->stream_snapshot() && declared_[position] == Type{Kind::ByteArray}) {
            if (address) reject("invalid snapshot array address");
            if (store) {
                if (state_.snapshot != SnapshotState::Allocated) reject("invalid snapshot local write");
                linked_array(2, Access::Writable);
                state_.snapshot = SnapshotState::Stored;
                state_.variables[position] = {{Kind::ByteArray}, Lifetime::Frame, Access::Writable, false, 2};
            } else {
                if (state_.snapshot != SnapshotState::Stored && state_.snapshot != SnapshotState::Copied)
                    reject("uninitialized snapshot local");
                push(state_.variables[position]);
            }
            return;
        }
        if (linked_ && !arg && linked_->capacity_setter()) {
            if (index || address || declared_[position] != Type{Kind::ByteArray})
                reject("invalid capacity local");
            // Only the fresh allocation can enter this local. Its identity is
            // checked again in the active frame before any copy or field store.
            if (store) {
                linked_array(0, Access::Writable);
                state_.variables[position] = {{Kind::ByteArray}};
            } else {
                if (state_.variables[position].type != Type{Kind::ByteArray})
                    reject("uninitialized capacity local");
                push({{Kind::ByteArray}, Lifetime::Frame, Access::Writable});
            }
            return;
        }
        if (!arg && declared_[position].kind == Kind::AsyncMachine &&
            async_machine_class(module_, declared_[position].token)) {
            // The generated class keeps identity across suspension. The
            // compiler takes a local alias of this for the byref builder
            // call. Preserve the original machine origin across this alias.
            const auto type = declared_[position];
            auto& local = state_.variables[position];
            if (store) {
                const auto source = take(value_address(type));
                if (source.machine_field || source.access != Access::Writable ||
                    (source.origin && (!source.current_this || source.origin != 1)))
                    reject("invalid async class assignment");
                local = {type};
                local.current_this = source.current_this;
                local.machine_reference = true;
            } else {
                if (!local.machine_reference) reject("uninitialized async class");
                push({value_address(type), Lifetime::Frame, Access::Writable, false, local.current_this ? 1 : position + 1});
                state_.stack.back().current_this = local.current_this;
                state_.stack.back().slot_address = !local.current_this;
            }
            return;
        }
        if (declared_[position].kind == Kind::AsyncMachine && !address) {
            reject("cannot copy async machine", 5);
        }
        if (declared_[position].kind == Kind::TaskInline && !address) {
            reject("inline task storage cannot be copied", 5);
        }
        auto& variable = state_.variables[position];
        if (linked_ && address) {
            linked_address(function_.code[pc], arg, position);
            return;
        }
        if (address && !arg && enum_slot_storage(module_, declared_[position])) {
            const auto etag = enum_slot_storage(module_, declared_[position]);
            const Type pointer{etag >= 10u ? Kind::NativeAddress : Kind::ByRef, declared_[position].token};
            push({pointer, Lifetime::Frame, Access::Writable, false, position + 1});
            state_.stack.back().slot_address = true;
            return;
        }
        const bool projected = (!arg && (integral_local(declared_[position]) || enum_value(declared_[position]) ||
                                         enum_slot_storage(module_, declared_[position]))) ||
                               (arg && projected_parameter(declared_[position]));
        if (address && !integer_variables_.empty() && integer_variables_[position] && storage_tags_[position] == 9) {
            // A closed UInt32 argument and its local copy must retain the
            // same element even if only the local signature kept its tag.
            const auto origin = variable.type.kind == Kind::Void ? position + 1 : 0;
            push({{Kind::ByRef, 9}, Lifetime::Frame, Access::Writable, false, origin});
            state_.stack.back().slot_address = true;
            state_.stack.back().integer_variable = integer_variables_[position];
            return;
        }
        if (address && projected) {
            if (arg && declared_[position].token == 9) reject("unsupported UInt32 parameter address", 5);
            if (arg && enum_slot_storage(module_, declared_[position])) reject("unsupported enum parameter address", 5);
            if (arg && declared_[position].token == 2) reject("unsupported Boolean parameter address", 5);
            if (arg) reject("unsupported narrow integer parameter address", 5);
            const auto tag = declared_[position].token;
            const bool closed_init = pc + 1 < function_.code.size() && !function_.method_arguments.empty() &&
                function_.code[pc + 1].op == 0xfe15 && (function_.code[pc + 1].operand >> 24) == 0xff &&
                lookup(plan_.types, function_.code[pc + 1].operand) == declared_[position];
            if ((tag == 0x04 || tag == 0x05) && !closed_init &&
                (plan_.linked_calls.empty() || !linked_byte_consumer(pc, tag))) {
                // Narrow addresses can only reach a direct typed consumer.
                // Only allow simple loads while preparing its arguments.
                auto next = pc + 1;
                for (; next < function_.code.size() && next <= pc + 4; ++next) {
                    const auto opcode = function_.code[next].op;
                    if ((opcode >= 0x02 && opcode <= 0x09) || opcode == 0x0e || opcode == 0x11 || opcode == 0x12 ||
                        (opcode >= 0x14 && opcode <= 0x20) || opcode == 0x72 ||
                        opcode == 0xfe09 || opcode == 0xfe0c) continue;
                    break;
                }
                if (next >= function_.code.size() ||
                    (function_.code[next].op != 0x28 && function_.code[next].op != 0x6f))
                    reject("unsupported byte local address", 5);
                const auto call = plan_.calls.find(function_.code[next].operand);
                if (call == plan_.calls.end()) reject("missing byte consumer", 5);
                const auto& target = call->second;
                // The exact local MethodDef owns the signed byte slot. A
                // delegate receiver precedes, never replaces, its arguments.
                const auto& params = target.signature.parameters;
                const auto& consumer = function_.code[next];
                const bool closed = target.specialization && target.builtin == Builtin::None && consumer.op == 0x28 &&
                    !target.signature.instance && (consumer.operand >> 24 == 43 || consumer.operand >> 24 == 0xff);
                const bool local_byte = (target.method >> 24) == 6 && !consumer.constraint &&
                    (closed || (!target.specialization && target.method == consumer.operand)) &&
                    (target.builtin == Builtin::None || target.builtin == Builtin::DelegateInvoke) &&
                    next - pc <= params.size() && params[params.size() - (next - pc)] == Type{Kind::ByRef, tag};
                if (!local_byte && function_.code[next].op != 0x28) reject("unsupported byte local address", 5);
                const bool instance = scalar_member(target) != ScalarMember::None &&
                    scalar_member_tag(target) == tag && target.signature.parameters.size() == next - pc - 1;
                const bool atomic = target.builtin == Builtin::Atomic &&
                    target.signature.parameters.size() == next - pc &&
                    target.signature.parameters.front() == Type{Kind::ByRef, tag};
                const bool reader_output = target.builtin == Builtin::ByteSequence && tag == 5 &&
                    next == pc + 1 && !target.signature.parameters.empty() &&
                    target.signature.parameters.back() == Type{Kind::ByRef, tag};
                const bool json_output = target.builtin == Builtin::JsonDocument && next == pc + 1 &&
                    target.id == (static_cast<uint32_t>(json_dom::Op::TryInteger) | (tag << 8)) &&
                    target.signature.parameters.size() == 1 && target.signature.parameters[0] == Type{Kind::ByRef, tag};
                const bool stream_output = target.builtin == Builtin::JsonReader && next == pc + 1 &&
                    target.id == (static_cast<uint32_t>(json_scan::Op::TryInteger) | (tag << 8)) &&
                    target.signature.parameters.size() == 1 && target.signature.parameters[0] == Type{Kind::ByRef, tag};
                const bool utf8 = target.builtin == Builtin::Utf8Text && (target.id & 255) == utf8_text::Read &&
                                  (target.id >> 8) == tag && target.signature.parameters.size() == 4 &&
                                  target.signature.parameters[1] == Type{Kind::ByRef, tag};
                const bool kvp_out = target.builtin == Builtin::LinkedKeyValuePair &&
                    target.id == static_cast<uint32_t>(LinkedKeyValuePair::Op::Deconstruct) &&
                    next - pc <= params.size() && params[params.size() - (next - pc)] == Type{Kind::ByRef, tag};
                if (!local_byte && !instance && !atomic && !json_output && !stream_output && !reader_output && !utf8 && !kvp_out &&
                    (next != pc + 1 || scalar_input_type(target) != tag ||
                    target.signature.parameters.empty() || target.signature.parameters.back() != Type{Kind::ByRef, tag}))
                    reject("invalid byte output slot", 5);
            }
            const Type pointer = tag == 0x03 ? Type{Kind::CharAddress} : Type{Kind::ByRef, tag};
            push({pointer, Lifetime::Frame, Access::Writable, false, position + 1});
            state_.stack.back().slot_address = true;
            return;
        }
        const Type type = projected ? Type{declared_[position].kind} : declared_[position];
        const bool interface_local = !linked_ && !arg && type.kind == Kind::Object && type.token >> 24 == 1;
        const auto rid = type.token & 0xffffffu;
        const bool format_local = interface_local && (runtime_type(module_, rid, "IUtf8SpanFormattable") ||
                                                       runtime_type(module_, rid, "ISpanFormattable"));
        const bool comparable_local = interface_local && runtime_type(module_, rid, "IComparable");
        if (format_local || comparable_local || (interface_local && runtime_type(module_, rid, "IConvertible"))) {
            if (address) reject("unsupported interface local address", 5);
            if (store) {
                // Preserve a proven null so ldvirtftn can fault at the
                // original instruction. Direct calls still require a box.
                if (!state_.stack.empty() && state_.stack.back().type == Type{Kind::Null}) {
                    variable = pop();
                    return;
                }
                variable = interface_box(format_local, comparable_local);
                variable.type = type;
            } else if (variable.type == Type{Kind::Null}) {
                push(variable);
            } else {
                if (variable.type != type || !variable.box_sources)
                    reject("unproven interface local", 5);
                auto source = variable;
                source.type = root_object;
                push(source);
            }
            return;
        }
        const bool receiver = arg && !index && function_.signature.instance;
        if (linked_ && store && (linked_borrow(type) || type.kind == Kind::ByRef || tagged_reference(type) ||
                                 linked_float_address(type) ||
                                 type.kind == Kind::ReadOnlyObjectAddress ||
                                 (arg && function_.signature.instance &&
                                  (method_.name != ".ctor" || function_.signature.parameters.size() != 1)))) {
            reject("cannot change a linked reference argument");
        }
        if (arg && interpolation_reference(type) && (address || store))
            reject("cannot redirect a borrowed interpolated string handler");
        if (receiver && (address || store)) {
            reject("mutating this slot", 5);
        }
        if (store) {
            if (arg && (parameters_.output(index) || parameters_.reads_only(index)))
                reject("cannot replace a directed reference parameter");
            if (struct_field_borrow::projected(type)) {
                const auto source = pop();
                if (source.type != type || source.access == Access::Direct ||
                    source.lifetime == Lifetime::None)
                    reject("expected object field address");
                variable = source;
                return;
            }
            if (type.kind == Kind::FunctionLocal) {
                compatible_pointer(type, pop().type, il_);
                variable = {type};
                return;
            }
            // A deconstruction can spill the first destination while the
            // remaining fields are evaluated. Keep the interior borrow and
            // its lifetime, never widen it to a general ref parameter.
            if (!linked_ && !arg && !state_.stack.empty() &&
                (state_.stack.back().type == tuple_item_address || state_.stack.back().type == tuple_long_address)) {
                const auto source = pop();
                const auto expected = source.type == tuple_item_address ? Type{Kind::ByRef} :
                    Type{Kind::NativeAddress, metadata::record_shape::i8};
                if (type != expected || source.lifetime != Lifetime::Frame ||
                    source.access == Access::Direct || source.origin || source.slot_address)
                    reject("invalid tuple field reference local");
                variable = source;
                return;
            }
            if (!linked_ && !arg && type.kind == Kind::BoxAddress) {
                const auto source = take(type);
                if (source.origin || source.slot_address || source.lifetime != Lifetime::Frame ||
                    source.access != Access::Writable) reject("invalid boxed local alias");
                variable = source;
                return;
            }
            if (!linked_ && !arg && nullable_local_alias(type)) {
                const auto source = take(type);
                if ((!source.slot_address && !nullable_integer_address(type)) || source.machine_field ||
                    source.origin || source.lifetime != Lifetime::Frame || source.access != Access::Writable)
                    reject("invalid nullable local alias");
                variable = source;
                return;
            }
            // Retain the descriptor projection when an unaddressed object local
            // receives a reference matrix. It is not an ordinary heap handle.
            if (!arg && !linked_ && type == root_object && !addressed_locals_.count(index) &&
                !state_.stack.empty() && reference_matrix(state_.stack.back().type)) {
                variable = pop();
                variable.type = {Kind::SystemArray};
                return;
            }
            // The same ICollection<int> local can hold dictionary projections
            // in other methods. Keep a proven set receiver distinct after
            // an implicit upcast. Do not project arbitrary collections.
            if (!arg && !linked_ && !state_.stack.empty() &&
                state_.stack.back().type.kind == Kind::IntHashSet &&
                (type == list_interface::counted || type == Type{Kind::IntMap, map_collection})) {
                const auto view = type == list_interface::counted ? set_interface::counted : set_interface::collection;
                take(view);
                variable = {view};
                return;
            }
            if (!arg && !linked_ && !state_.stack.empty() &&
                (state_.stack.back().type == Type{Kind::IntList} ||
                 state_.stack.back().type == list_interface::writable ||
                 state_.stack.back().type == list_interface::collection) &&
                type == Type{Kind::IntMap, map_collection}) {
                take(list_interface::collection);
                variable = {list_interface::collection};
                return;
            }
            // A U1& local can also hold an array or span address. Preserve
            // a managed byte borrow as such across spills and control flow.
            const Type byte_ref{Kind::ByRef, static_cast<uint32_t>(metadata::ElementType::U1)};
            const bool managed_byte = !arg && type == Type{Kind::ByteAddress} && !state_.stack.empty() &&
                                      state_.stack.back().type == byte_ref;
            const auto target = managed_byte ? byte_ref : type;
            // Keep the exact projected class on loads of a verified
            // sequence or enumerator local. Its declared slot is still a GC root.
            const bool sequence = type == Type{Kind::IntEnumerable};
            if (!arg && !linked_ && bindings_ && (sequence || type == Type{Kind::IntMap, map_element_iterator}) &&
                !state_.stack.empty() && state_.stack.back().type.kind == Kind::Object &&
                bindings_->cursor_result(plan_, state_.stack.back().type.token, sequence)) {
                variable = pop();
                variable.cursor_owner = variable.type.token;
            } else {
                variable = take_declared(target);
            }
            if (variable.suspended != SuspendedException::None &&
                (arg || type != root_object || addressed_locals_.count(index)))
                variable.suspended = SuspendedException::None;
            // A collection adapter can accept the default comparer, but
            // must never reinterpret a user object handle as its singleton.
            variable.default_order = !arg && !linked_ &&
                (target == int_order_slot || target == order_interface_type({Kind::IntComparer})) &&
                !addressed_locals_.count(index) && (variable.default_order || variable.type == Type{Kind::IntComparer} ||
                                                     variable.type.kind == Kind::Null);
            variable.type = target;
            variable.zero = false;
            variable.native = false;
            variable.declared_native = false;
            variable.slot_address = false;
            return;
        }
        if (address && wide_members::is_pair(type)) {
            push({wide_members::pair_address(type), Lifetime::Frame, Access::Writable, false, position + 1});
            state_.stack.back().slot_address = true;
            return;
        }
        if (address && slot_value(type)) {
            // The address retains its exact closed type. Only an initialized
            // inline nullable may forget its origin before a ref conditional.
            const auto pointer = value_address(type);
            const bool assigned = !linked_ && nullable_local_alias(pointer) && variable.type == type;
            push({pointer, Lifetime::Frame, Access::Writable, false, assigned ? 0 : position + 1});
            state_.stack.back().slot_address = true;
            return;
        }
        if (address && !arg && type.kind == Kind::IoRecord &&
            (network_option::parsed_header(type.token) || type.token == network_option::header_values)) {
            push({{Kind::HttpRecordRef, type.token}, Lifetime::Frame, Access::Writable, false, position + 1});
            state_.stack.back().slot_address = true;
            return;
        }
        if (address && type == Type{Kind::CompareInfo}) {
            push({{Kind::CompareInfoAddress}, Lifetime::Frame, Access::Writable, false, position + 1});
            state_.stack.back().slot_address = true;
            return;
        }
        if (address && !arg && type == Type{Kind::DateZoneInfo}) {
            push({{Kind::DateZoneInfoAddress}, Lifetime::Frame, Access::Writable, false, position + 1});
            state_.stack.back().slot_address = true;
            return;
        }
        if (address && !arg && (type == Type{Kind::Uri} || type == Type{Kind::IPAddress} ||
                                type == Type{Kind::PhysicalAddress} ||
                                type == Type{Kind::IPEndPoint})) {
            const auto destination = type.kind == Kind::Uri ? Kind::UriAddress :
                type.kind == Kind::PhysicalAddress ? Kind::PhysicalAddressRef :
                type.kind == Kind::IPAddress ? Kind::IPAddressAddress : Kind::IPEndPointAddress;
            push({{destination},
                  Lifetime::Frame, Access::Writable, false, position + 1});
            state_.stack.back().slot_address = true;
            return;
        }
        if (address && type == Type{Kind::TypedRef}) {
            // Only an explicitly initialized local may receive a direct instance call.
            if (variable.type != type) reject("uninitialized typed reference address", 5);
            push({{Kind::TypedRefAddress}, Lifetime::Frame, Access::ReadOnly});
            state_.stack.back().slot_address = true;
            return;
        }
        if (address && !arg && (type == json_dom::doc || type == Type{Kind::ByteArray})) {
            push({{Kind::ReferenceAddress, static_cast<uint32_t>(type.kind)}, Lifetime::Frame,
                  Access::Writable, false, position + 1});
            return;
        }
        if (address && !arg && type == json_tree::node) {
            push({{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::JsonNode)}, Lifetime::Frame,
                  Access::Writable, false, position + 1});
            return;
        }
        // A closed reference or vector may be cleared through its own
        // managed address. Keep the precise identity through initobj.
        if (address && !linked_ && (closed_vector(type) ||
            (type.kind == Kind::Object && closed_identity(type.token) && !closed_rank(type.token)))) {
            push({{Kind::ReferenceAddress, type.token}, Lifetime::Frame, Access::Writable, false, position + 1});
            return;
        }
        // An out T from WeakReference<T> and an atomic delegate slot are
        // invariant. Do not erase either to a System.Object address.
        if (address && !linked_ && ((type.kind == Kind::Object && (type.token >> 24) == 2) ||
                                    (type.kind == Kind::Delegate && type.token))) {
            push({{Kind::ReferenceAddress, type.token}, Lifetime::Frame, Access::Writable, false, position + 1});
            return;
        }
        if (address && (type == array || type == root_object || type == Type{Kind::ByteArray} ||
                        (!linked_ && (type == Type{Kind::ObjectArray} || type == Type{Kind::U32Array} ||
                                      type == Type{Kind::SingleArray} || type == root_bind::untyped)))) {
            push({{Kind::ReferenceAddress, static_cast<uint32_t>(type.kind)}, Lifetime::Frame,
                  Access::Writable, false, position + 1});
            return;
        }
        if (address && !arg && type.kind == Kind::AppDomain && valid_handle(type) &&
            runtime_type(module_, type.token & 0xffffffu, "Version")) {
            push({{Kind::ReferenceAddress, type.token}, Lifetime::Frame, Access::Writable, false, position + 1});
            return;
        }
        if (address && !arg && type == Type{Kind::RegexReference, regex_bcl::Group}) {
            push({{Kind::ReferenceAddress, static_cast<uint32_t>(type.kind)}, Lifetime::Frame,
                  Access::Writable, false, position + 1});
            return;
        }
        if (address && type == Type{Kind::String}) {
            // Even an initialized slot needs an identity: initobj clears
            // this particular argument or local, not a copy of its value.
            push({{Kind::ReferenceAddress}, Lifetime::Frame, Access::Writable, false, position + 1});
            return;
        }
        if (address && !linked_) {
            const auto ref_tok = kvp_slot::reference_address_token(type);
            if (ref_tok != UINT32_MAX) {
                push({{Kind::ReferenceAddress, ref_tok}, Lifetime::Frame, Access::Writable, false, position + 1});
                return;
            }
        }
        if (address && span(type)) {
            // A direct .ctor may initialize this slot for the first time.
            push({span_address(type), Lifetime::Frame,
                  Access::Writable, false, position + 1});
            return;
        }
        if (address) {
            if (type.kind == Kind::I64 || floating(type) || type.kind == Kind::HalfBits) {
                push({wide_address(type), Lifetime::Frame, Access::Writable, false, position + 1});
                state_.stack.back().slot_address = true;
                if (!integer_variables_.empty()) state_.stack.back().integer_variable = integer_variables_[position];
                if (variable.type == type) state_.stack.back().address_element = wide_element(position);
                return;
            }
            if (type != integer && type.kind != Kind::Struct) {
                reject("unsupported managed address target", 5);
            }
            const size_t origin = variable.type.kind == Kind::Void ? position + 1 : 0;
            const Type pointer = address_of(type);
            push({pointer, Lifetime::Frame, Access::Writable, false, origin});
            state_.stack.back().slot_address = true;
            if (!integer_variables_.empty()) state_.stack.back().integer_variable = integer_variables_[position];
            if (type == integer && native_slot(position))
                state_.stack.back().address_element = storage_tags_[position];
            return;
        }
        if (variable.type.kind == Kind::Void) {
            reject("use of uninitialized variable");
        }
        Slot value = variable;
        if (value.cursor_owner) {
            value.type = {Kind::Object, value.cursor_owner};
            value.cursor_owner = 0;
        }
        value.declared_native = native_slot(position);
        if (receiver && value.type.kind == Kind::AsyncMachineAddress) {
            value.origin = position + 1;
            value.access = Access::Writable;
            value.lifetime = Lifetime::Frame;
        }
        value.uninitialized_this = receiver && state_.needs_ctor;
        value.current_this = receiver;
        push(value);
    }

    const Method& definition(uint32_t token) const {
        const auto rid = token & 0xffffffu;
        if ((token >> 24) != 6 || !rid || rid > module_.image.methods.size()) {
            reject("invalid MethodDef");
        }
        return module_.image.methods[rid - 1];
    }

    Signature invocation(uint32_t type, uint32_t& local_method) {
        if ((type >> 24) == 0x1b) {
            Signature sig;
            if (!delegate_invocation(module_, type, sig)) reject("unsupported generic delegate", 5);
            return sig;
        }
        if ((type >> 24) == 1) {
            Signature sig;
            if (!nongeneric_delegate_invocation(module_, type, sig)) reject("unsupported delegate type", 5);
            return sig;
        }
        uint32_t invoke = 0;
        charge(module_.owners.size());
        for (const auto& pair : module_.owners) {
            if (pair.second == type && (pair.first >> 24) == 6 && definition(pair.first).name == "Invoke") {
                if (invoke) {
                    reject("ambiguous delegate Invoke");
                }
                invoke = pair.first;
            }
        }
        if (!invoke) {
            reject("missing delegate Invoke");
        }
        local_method = invoke;
        return module_.signature(invoke);
    }

    void create_delegate(const Call& ctor) {
        const auto function = pop();
        const auto pointer = function.type;
        const auto object = pop();
        const auto receiver = object.type;
        if (pointer.kind != Kind::Function || ctor.owner.kind != Kind::Delegate || !ctor.owner.token) {
            reject("invalid delegate constructor arguments");
        }
        const auto& target = lookup(plan_.calls, pointer.token);
        uint32_t local_method = 0;
        const auto sig = invocation(ctor.owner.token, local_method);
        const auto& parameters = target.signature.parameters;
        if (tagged_integer_parameters(target.signature) && !tagged_integer_parameters(sig))
            reject("integer delegate requires a matching reference parameter", 5);
        if ((ctor.owner.token >> 24) == 0x1b && ctor.id != sig.parameters.size() + 1) {
            reject("invalid delegate arity tag");
        }
        const bool generic = (ctor.owner.token >> 24) == 0x1b;
        const auto* provider = provider_result(module_, ctor.owner.token);
        const auto linked = plan_.linked_calls.find(pointer.token);
        if (linked != plan_.linked_calls.end()) {
            const auto& graph = linked->second;
            const bool boxed = receiver == root_object && object.box_sources &&
                                function.box_sources == object.box_sources;
            if (!graph || !graph->root().boxed_receiver() || !function.virtual_pointer ||
                (!boxed && (receiver != Type{Kind::Null} || function.box_sources)) ||
                !provider_slots(sig, graph->root().slots.result) || (!local_method && !generic))
                reject("invalid closed boxed delegate");
            const auto result = graph->root().slots.result;
            if (generic ? !provider || provider->tag != result : !provider_invoke(module_, local_method, result))
                reject("mismatched boxed delegate signature");
            push({ctor.owner});
            return;
        }
        const bool resolver = generic && unmanaged_resolver_delegate(module_, ctor.owner.token);
        const auto* imported = bindings_ ? bindings_->method(target.method) : nullptr;
        if (generic && imported && (imported->calling_convention == 0x30 ||
            (imported->calling_convention == 0x10 && imported_closed_method(target.method)))) {
            // Closed imports admit only I4, string and the exact plain tags.
            // No Boolean or native integer is folded into their I4 result.
            const auto* closed = bindings_->specification(pointer.token);
            if (!closed || !same_binding(*closed, target) || resolver || (provider && provider->tag != 8) ||
                predicate_delegate(module_, ctor.owner.token))
                reject("invalid imported generic delegate return type");
        } else if (generic && (sig.result == integer || resolver || provider)) {
            // Keep Boolean, I4 and native int distinct even when their
            // projected stack types coincide on the current target.
            const auto& method = imported ? *imported : definition(target.method);
            // An imported abstract slot has a metadata signature but no
            // executable frame. Its selected implementation owns the frame.
            const auto& bytes = imported ? bindings_->image(target.method).bytes : module_.image.bytes;
            const uint8_t tag = provider ? provider->tag : resolver ? 0x18 :
                                predicate_delegate(module_, ctor.owner.token) ? 0x02 : 0x08;
            if (method.signature_size < 3 || method.signature_offset > bytes.size() ||
                method.signature_size > bytes.size() - method.signature_offset ||
                method.parameter_count >= 128 || (method.calling_convention & 0x10u) ||
                bytes[method.signature_offset + 1] != method.parameter_count ||
                bytes[method.signature_offset + 2] != tag) {
                reject("generic delegate requires exact return type");
            }
        }
        if (tagged_integer_parameters(sig)) {
            // Invoke carries direction flags of its own. Accept only exact
            // local targets whose verified body honours those same borrows.
            if (!local_method || imported || target.specialization || target.method != pointer.token ||
                sig.parameters != parameters || target.builtin != Builtin::None)
                reject("invalid integer delegate target");
            const auto invoke = directions(definition(local_method), sig);
            const auto body = directions(definition(target.method), target.signature);
            if (invoke.readonly_mask != body.readonly_mask || invoke.out_mask != body.out_mask ||
                invoke.location_mask != body.location_mask) reject("delegate reference direction mismatch");
        }
        if ((generic || local_method) && target.signature.instance && receiver.kind == Kind::Null &&
            sig.parameters.size() == parameters.size() + 1) {
            if (imported) reject("unsupported open imported delegate", 5);
            const Type first = sig.parameters.front();
            // A value type receives the caller's exact managed address. Never
            // substitute a box, a copy, or the address of a different struct.
            const bool receiver_matches = target.owner.kind == Kind::Struct
                ? local_method && first == address_of(target.owner)
                : first.kind == Kind::Object && (first.token >> 24) == 2 && accepts(target.owner, first);
            if (function.virtual_pointer || target.method != pointer.token || target.specialization ||
                !receiver_matches ||
                sig.result != target.signature.result ||
                !std::equal(parameters.begin(), parameters.end(), sig.parameters.begin() + 1) ||
                !exact_open_delegate_signature(module_, target.method, local_method, sig)) {
                reject("invalid open instance delegate");
            }
            if (delegate_needs_dispatch(definition(target.method).flags)) {
                const auto& owner = lookup(module_.classes, target.owner.token);
                if (owner.generic || owner.value_type ||
                    lookup(plan_.overrides, target.method).empty()) {
                    reject("unsupported open virtual delegate", 5);
                }
            }
            push({ctor.owner});
            return;
        }
        const bool closed_static = !target.signature.instance && parameters.size() == sig.parameters.size() + 1;
        // A closed static delegate supplies the first formal parameter
        // itself. Null is a valid bound value and does not imply open form.
        if (!sig.instance || sig.result != target.signature.result ||
            !std::equal(sig.parameters.begin(), sig.parameters.end(),
                        parameters.begin() + (closed_static ? 1 : 0), parameters.end())) {
            reject("delegate target signature mismatch");
        }
        if (target.signature.instance) {
            if (object.may_be_boxed) {
                reject("unsupported boxed delegate target", 5);
            }
            if (receiver.kind == Kind::Null || !accepts(target.owner, receiver)) {
                reject("invalid delegate receiver");
            }
        } else if (closed_static) {
            if (parameters.front().kind != Kind::Object || object.may_be_boxed || object.may_be_exception ||
                (receiver.kind != Kind::Object && receiver.kind != Kind::Null)) {
                reject("unsupported closed static receiver", 5);
            }
            if (!accepts(parameters.front(), receiver)) {
                reject("incompatible closed static receiver");
            }
        } else if (receiver.kind != Kind::Null) {
            reject("open static delegate requires null receiver", 5);
        }
        push({ctor.owner});
    }

    Lifetime span_receiver(Type owner, bool construct, Lifetime backing = Lifetime::External) {
        const auto address = take(span_address(owner), construct);
        if (!address.origin || address.origin > state_.variables.size()) {
            reject("invalid span address");
        }
        auto& variable = state_.variables[address.origin - 1];
        if (construct) {
            variable = {owner, backing};
        } else if (variable.type != owner) {
            reject("uninitialized span receiver");
        }
        return variable.lifetime;
    }

    static bool same_binding(const Call& left, const Call& right) {
        return left.builtin == right.builtin && left.id == right.id &&
               left.method == right.method && left.owner == right.owner &&
               left.specialization == right.specialization &&
               left.signature.instance == right.signature.instance &&
               left.signature.parameters == right.signature.parameters &&
               left.signature.result == right.signature.result;
    }

    uint32_t source_token(const Instruction& ins) const {
        const auto prefix = ins.is_volatile ? 2u : 0u;
        const auto size = ins.op > 0xff ? 2u : 1u;
        if (ins.il > method_.il_size || method_.il_size - ins.il < prefix + size + 4) reject("missing source operand");
        const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
        const auto at = method_.il_offset + ins.il;
        if ((prefix && (reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x13)) ||
            (size == 2 && (ins.op >> 8 != 0xfe || reader.read8(at + prefix) != 0xfe)) ||
            reader.read8(at + prefix + size - 1) != (ins.op & 0xffu)) reject("source opcode mismatch");
        return reader.read32(at + prefix + size);
    }

    // The original MethodSpec may constrain a local value type against an
    // interface supplied by a loaded image. Recheck it in the same metadata
    // scope as the planner, including when the result is a type handle.
    ClosedMethod closed_static_source(uint32_t token) const {
        return plan_.dependencies ? scoped_method(module_, token, function_, *plan_.dependencies)
                                  : close_method(module_, token, function_.method_arguments,
                                                 function_.declaring_arguments);
    }

    // Static generic calls can have identical stack signatures even when
    // their declaring or method arguments differ. Rebind the original token
    // in this caller, including sites whose planned operand is a private key.
    void check_closed_static(const Instruction& ins, const Call& target, const Function& body) {
        const auto prefix = ins.tail ? 2u : 0u;
        if (linked_ || ins.implementation || ins.read_only || ins.alignment || ins.is_volatile ||
            ins.il > method_.il_size || method_.il_size - ins.il < prefix + 5)
            reject("invalid closed static instruction");
        const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
        const size_t start = method_.il_offset + ins.il;
        if ((prefix && (reader.read8(start) != 0xfe || reader.read8(start + 1) != 0x14)) ||
            reader.read8(start + prefix) != 0x28)
            reject("closed static instruction does not match source IL");
        const auto original = reader.read32(start + prefix + 1);
        if (((original >> 24) != 10 && (original >> 24) != 43) ||
            (ins.operand != original && (ins.operand >> 24) != 0xff))
            reject("invalid closed static source token");
        // The verifier revisits a site at joins. Charge one metadata
        // resolution per source token in each caller specialization.
        const auto checked = closed_calls_.emplace(original, ins.operand);
        if (!checked.second) {
            if (checked.first->second != ins.operand) reject("inconsistent closed static call key");
            return;
        }
        const auto expected = closed_static_source(original);
        if (target.method != expected.method || !indirect::equal(expected.signature, target.signature) ||
            body.method_arguments != expected.arguments || body.declaring_arguments != expected.declaring_arguments ||
            body.locals != expected.locals || body.storage != expected.storage)
            reject("closed static arguments or frame disagree with source IL");
        if (body.owner_instance)
            check_static_owner(body.owner, body.owner_instance, expected.declaring_arguments);
    }

    void check_static_owner(uint32_t owner, uint32_t instance, const std::vector<Type>& arguments,
                            const Module* source = nullptr) const {
        const auto& closed = lookup(plan_.closed_owners, instance);
        const auto& cls = lookup(source ? source->classes : module_.classes, owner);
        if (closed.defining_image != (source ? &source->image : nullptr) ||
            closed.generation != (source ? plan_.dependencies.get() : nullptr) ||
            (source && closed.initializer != cls.initializer) ||
            closed.identity.size() != arguments.size() + 1 || closed.identity.front() != owner ||
            closed.before_field_init != bool(cls.attributes & 0x100000u) ||
            (!source && closed.initializer &&
             lookup(plan_.methods, closed.initializer).declaring_arguments != arguments))
            reject("closed static owner disagrees with source IL");
        for (size_t i = 0; i < arguments.size(); ++i)
            if (closed.identity[i + 1] != frame_argument(arguments[i]))
                reject("closed static owner argument mismatch");
    }

    // A shared MemberRef can name different storage in each caller closure.
    // Rebind it once per function before granting .cctor write privileges.
    void check_closed_static_field(const Instruction& ins, const Field& field) {
        const auto token = source_token(ins);
        const auto checked = closed_fields_.emplace(token, ins.operand);
        if (!checked.second) {
            if (checked.first->second != ins.operand) reject("inconsistent closed static field key");
            return;
        }
        const auto expected = close_static_field(module_, token, function_.method_arguments,
                                                  function_.declaring_arguments, method_.token,
                                                  plan_.dependencies.get());
        if ((ins.operand >> 24) != 0xff || expected.definition != field.definition ||
            expected.field.owner != field.owner || expected.field.type != field.type ||
            expected.field.storage_element != field.storage_element || expected.field.read_only != field.read_only)
            reject("closed static field disagrees with source IL");
        check_static_owner(field.owner, field.owner_instance, expected.declaring_arguments, expected.source);
    }

    void check_constraint(const Instruction& ins, const Call& target) {
        if (ins.op == 0x28 && target.builtin == Builtin::None) {
            // The imported frame has already re-decoded every instruction and
            // checked every outgoing slot against its own immutable image.
            if (remote_owner_) return;
            // Re-read both source tokens. A same-signature static body from a
            // different closed instantiation must not pass verification.
            const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
            const auto at = method_.il_offset + ins.il;
            if (ins.il > method_.il_size || method_.il_size - ins.il < 11 || ins.tail ||
                reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x16 ||
                reader.read32(at + 2) != ins.constraint || reader.read8(at + 6) != 0x28)
                reject("static constrained source mismatch");
            const auto type = static_receiver_type(module_, ins.constraint, function_);
            const auto token = reader.read32(at + 7);
            RemoteDefault fallback;
            const auto remote = remote_static_target(module_, token, ins.constraint, function_,
                                                     plan_.dependencies.get(), fallback);
            if (fallback.source) {
                check_remote_default(module_, plan_, ins, target, fallback);
                return;
            }
            if (remote && closed_static_receiver(type)) {
                check_static_body(module_, plan_, ins, target, type, remote);
                return;
            }
            std::vector<Type> implementation_arguments;
            if (type.kind != Kind::Struct || target.id ||
                (remote ? remote : constrained_static_target(module_, token, type.token, function_,
                                                             implementation_arguments)) != ins.implementation)
                reject("static constrained slot mismatch");
            if (dispatch_fault(ins.implementation)) {
                // The plan still needs the exact declaration for argument
                // checking, but no executable body may replace the fault.
                const auto slot = static_declaration(module_, token, function_);
                if (target.specialization || target.method != slot.method ||
                    target.owner != Type{Kind::Object, lookup(module_.owners, slot.method)} ||
                    !indirect::equal(slot.signature, target.signature))
                    reject("invalid static dispatch fault");
                return;
            }
            if (target.method != ins.implementation) reject("static constrained body mismatch");
            if (target.specialization) {
                const auto owner = lookup(module_.owners, target.method);
                const auto& declaring = lookup(module_.classes, owner);
                const auto receiver = declaring.generic ? Type{Kind::Object, owner} : module_.type(owner);
                if ((!declaring.is_interface && owner != type.token) || target.owner != receiver)
                    reject("invalid static default owner");
                const auto expected = static_declaration(module_, token, function_);
                if (!declaring.generic && expected.arguments.empty()) reject("unexpected static specialization");
                const auto& body = lookup(plan_.methods, target.specialization);
                // The selected MethodImpl has been re-resolved from the
                // source above. Its declaration supplies the signature and
                // method arguments, while its own IL supplies the locals.
                const auto& impl = definition(target.method);
                if (body.method != &impl || body.owner != owner ||
                    implementation_arguments != body.declaring_arguments ||
                    body.method_arguments != expected.arguments || expected.storage != body.storage ||
                    closed_locals(module_, impl, expected.arguments, implementation_arguments) != body.locals ||
                    !indirect::equal(body.signature, target.signature) ||
                    !indirect::equal(expected.signature, target.signature))
                    reject("static default closure mismatch");
                if (!declaring.generic) {
                    if (body.owner_instance) reject("unexpected static implementation owner arguments");
                    return;
                }
                const auto& identity = lookup(plan_.closed_owners, body.owner_instance).identity;
                if (identity.size() != implementation_arguments.size() + 1 || identity.front() != owner)
                    reject("static default owner mismatch");
                for (size_t i = 0; i < implementation_arguments.size(); ++i) {
                    const auto arg = implementation_arguments[i];
                    const auto key = (static_cast<uint64_t>(arg.kind) << 32) | arg.token;
                    if (key != identity[i + 1]) reject("static default owner argument mismatch");
                }
                return;
            }
            // A non-generic interface can implement a closed static slot.
            // Its body has its own owner and no generic specialization.
            const auto owner = lookup(module_.owners, target.method);
            const auto& declaring = lookup(module_.classes, owner);
            if ((token >> 24) == 0x2b || declaring.generic || (!declaring.is_interface && owner != type.token) ||
                target.owner != module_.type(owner)) reject("static constrained receiver mismatch");
            const auto& body = lookup(plan_.methods, target.method);
            if (body.method != &definition(target.method) || body.owner != owner ||
                target.signature.instance || !indirect::equal(module_.signature(target.method), target.signature) ||
                !indirect::equal(body.signature, target.signature))
                reject("static constrained signature mismatch");
            return;
        }
        if (ins.op == 0x28 || target.builtin == Builtin::GenericNumber) {
            Call original;
            if (ins.op != (target.signature.instance ? 0x6fu : 0x28u) || ins.implementation ||
                (target.builtin != Builtin::GenericNumber && !scalar_input_type(target)) ||
                (!generic_number::bind(module_, target.method, ins.constraint, function_.method_arguments, original) &&
                 !generic_number::conversion_hook(module_, target.method, ins.constraint, plan_, function_, original)) ||
                !same_binding(original, target)) reject("invalid constrained static dispatch");
            return;
        }
        if (target.builtin != Builtin::None) {
            Call original;
            if (bindings_ && projected_owner_ && target.builtin == Builtin::IntList &&
                target.owner == Type{Kind::IntListEnumerator}) {
                const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
                const auto at = method_.il_offset + ins.il;
                if (ins.op != 0x6f || ins.implementation || ins.tail || ins.operand != target.method ||
                    ins.il > method_.il_size || method_.il_size - ins.il < 11 ||
                    reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x16 ||
                    reader.read32(at + 2) != ins.constraint || reader.read8(at + 6) != 0x6f ||
                    reader.read32(at + 7) != target.method ||
                    !bind_imported_list_cursor(module_, function_, target.method, ins.constraint, original) ||
                    !same_binding(original, target))
                    reject("invalid imported enumerator disposal");
                return;
            }
            if (integer_try_format::linked(target)) {
                linked_operand(ins, 0x6f, target.method, ins.constraint, true);
                if (linked_ || ins.operand >> 24 != 0xfd || plan_.image != &module_.image ||
                    lookup(module_.owners, method_.token) != function_.owner ||
                    !integer_try_format::constrained(module_, target.method, ins.constraint, function_, original) ||
                    !same_binding(original, target))
                    reject("invalid constrained integer formatter");
                if (!plan_.dependencies ||
                    !plan_.dependencies->interpolation(module_.image, target.method, ins.constraint, target.id))
                    reject("missing constrained integer formatter", 5);
                return;
            }
            if (target.builtin == Builtin::LinkedLinkedList) {
                const auto* ll = plan_.dependencies && !linked_ && !function_.origin
                    ? plan_.dependencies->linked_list(module_.image, target.method, ins.constraint) : nullptr;
                if (ins.op != 0x6f || ins.implementation || ins.tail || !ll || !ll->constrained ||
                    ll->call.id != target.id || ll->call.owner != target.owner ||
                    !indirect::equal(ll->call.signature, target.signature))
                    reject("invalid constrained LinkedList enumerator call");
                return;
            }
            if (target.builtin == Builtin::MathScalar &&
                bind_constrained_value(module_, target.method, ins.constraint, plan_, function_, original)) {
                if (ins.op != 0x6f || ins.implementation || !same_binding(original, target))
                    reject("invalid constrained scalar call");
                return;
            }
            const auto bind = target.builtin == Builtin::Rune ? bind_constrained_rune :
                              target.builtin == Builtin::RegexMember ? regex_bcl::dispose :
                              target.builtin == Builtin::Decimal ? bind_constrained_decimal :
                              target.builtin == Builtin::SqlScalar ? sql::bind_constrained :
                              target.builtin == Builtin::MathScalar ? bind_constrained_nfloat :
                              target.builtin == Builtin::VectorOp ? bind_constrained_vector :
                              target.builtin == Builtin::DateValue ? bind_constrained_date :
                              target.builtin == Builtin::CalendarInstance ? bind_constrained_date :
                              target.builtin == Builtin::TimeValue ? bind_constrained_time :
                              target.builtin == Builtin::Complex ? complex_number::constrained :
                              target.builtin == Builtin::TraceValue ? trace_value::constrained :
                              target.builtin == Builtin::TotalOrder ? total_order::constrained :
                              target.builtin == Builtin::WideMember ? wide_members::constrained :
                              target.builtin == Builtin::BigInteger ? big_integer::constrained :
                              target.builtin == Builtin::Geometry ? bind_constrained_geometry :
                              target.builtin == Builtin::InteropMethod ? interop_record::constrained :
                              target.builtin == Builtin::ColorValue ? bind_constrained_color :
                              target.builtin == Builtin::JsonWriter ? json_write::constrained :
                              target.builtin == Builtin::Utf8Text ? utf8_text::constrained :
                              target.builtin == Builtin::GuidValue ? bind_constrained_guid :
                              target.builtin == Builtin::Uri ? bind_constrained_ip_network :
                              target.builtin == Builtin::Ambient ? ambient::constrained :
                              target.builtin == Builtin::BitCollections ? bind_constrained_bits :
                              target.builtin == Builtin::SymbolData ? table_types::dispose :
                              target.builtin == Builtin::MetadataQuery ? metadata_handle::constrained :
                              target.builtin == Builtin::JsonDocument ? json_dom::constrained :
                              target.builtin == Builtin::AppDomain ? bind_os_platform_virtual :
                              target.builtin == Builtin::SpanOperation ? bind_constrained_interval :
                              target.builtin == Builtin::SpanSplit ? bind_span_split_dispose :
                              target.builtin == Builtin::AssemblyContext ? bind_reflection_scope_dispose :
                              target.builtin == Builtin::TextEnumerator ? bind_text_dispose :
                              target.builtin == Builtin::RootOperation ? root_bind::constrained :
                              target.builtin == Builtin::TupleObject ? bind_constrained_tuple :
                              target.builtin == Builtin::Nullable ? bind_constrained_nullable :
                              target.builtin == Builtin::GCCollect ? array_handle::constrained :
                              target.builtin == Builtin::MemoryView ? bind_constrained_memory :
                              target.builtin == Builtin::IntList ? bind_constrained_list :
                              target.builtin == Builtin::IntMap ? bind_constrained_map :
                              target.builtin == Builtin::Interpolated ? bind_constrained_interpolated :
                              target.builtin == Builtin::CharSpan ? bind_constrained_char_span :
                              target.builtin == Builtin::CharInstance ? bind_constrained_char : nullptr;
            if (!bind) reject("unsupported constrained builtin", 5);
            if (ins.op != 0x6f || ins.implementation ||
                !bind(module_, target.method, ins.constraint, original) || !same_binding(original, target)) {
                reject("invalid constrained builtin call");
            }
            if (plan_.dependencies && !linked_ && LinkedCancellation::constrained_candidate(target)) {
                const auto* graph = plan_.dependencies->cancellation(module_.image, target.method, ins.constraint);
                if (plan_.dependencies->has_cancellation_platform()) {
                    if (!graph || ins.tail || !graph->matches(target))
                        reject("invalid linked cancellation constrained call");
                } else if (graph) {
                    reject("unexpected linked cancellation constrained call");
                }
            }
            return;
        }
        const auto owner = lookup(plan_.types, ins.constraint);
        if (owner != Type{Kind::Struct, ins.constraint} || target.owner.kind != Kind::Object ||
            target.method != ins.operand || !target.signature.instance ||
            lookup(module_.owners, target.method) != target.owner.token ||
            !implemented_by(target.owner.token, ins.constraint)) {
            reject("constrained declaration mismatch");
        }
        // A compatible signature does not identify a slot. Validate explicit
        // MethodImpl and most-specific default selection with the same resolver
        // as the builder, once per declaration/receiver pair in this function.
        const auto key = std::make_pair(target.method, ins.constraint);
        auto found = constrained_.find(key);
        if (found == constrained_.end()) {
            const auto declaration = module_.signature(target.method);
            if (!declaration.instance || declaration.result != target.signature.result ||
                declaration.parameters != target.signature.parameters) {
                reject("constrained signature mismatch");
            }
            const auto method = constrained_target(module_, target.method, ins.constraint);
            found = constrained_.emplace(key, method).first;
        }
        if (found->second != ins.implementation) {
            reject("wrong constrained method slot");
        }
        // A fault describes this receiver/slot pair and has no body. Keep
        // checking receiver and arguments just as for a resolved dispatch.
        if (dispatch_fault(ins.implementation)) {
            return;
        }
        const auto& body = lookup(plan_.methods, ins.implementation);
        if (body.method != &definition(ins.implementation) ||
            lookup(module_.owners, ins.implementation) != body.owner ||
            (body.owner != ins.constraint && !implemented_by(body.owner, ins.constraint)) ||
            !body.signature.instance || body.signature.result != target.signature.result ||
            body.signature.parameters != target.signature.parameters) {
            reject("constrained implementation identity or signature mismatch");
        }
    }

    static bool carries_pointer(const Signature& sig) {
        return sig.result.kind == Kind::FunctionLocal ||
            std::any_of(sig.parameters.begin(), sig.parameters.end(),
                        [](Type t) { return t.kind == Kind::FunctionLocal; });
    }

    bool pointer_method(const Method& method, const Signature& sig) {
        if (linked_ || method.token == plan_.entry || sig.instance || method.calling_convention ||
            !(method.flags & 0x10u) || !method.signature_size) return false;
        charge(method.signature_size);
        return indirect::equal(sig, module_.signature(method.token));
    }

    // MethodDefs may return ref readonly from an instance getter or a
    // generic body. calli's scalar-only projection cannot represent either.
    bool readonly_result(const Method& method, const Signature& sig, const Function* body = nullptr) {
        using Element = metadata::ElementType;
        if (linked_ || !method.signature_size ||
            (sig.result != Type{Kind::ByRef} && sig.result.kind != Kind::StructAddress)) return false;
        charge(method.signature_size);
        if (&definition(method.token) != &method) reject("invalid reference return declaration");
        const auto tree = declared_signature(module_, method, body ? declaring_arity(*body) : 0);
        const auto& result = tree.signature.children.at(0);
        if (result.kind != Element::RequiredModifier) return false;
        if (tree.signature.calling_convention != method.calling_convention ||
            sig.instance == ((method.flags & 0x10u) != 0) || tree.signature.children.size() != sig.parameters.size() + 1 ||
            (result.type_token >> 24) != 1 ||
            !runtime_type(module_, result.type_token & 0xffffffu, "InAttribute", "System.Runtime.InteropServices") ||
            result.children.at(0).kind != Element::ByRef)
            reject("invalid readonly return modifier");
        if (!body || (body->method_arguments.empty() && body->declaring_arguments.empty())) {
            if (tree.generic_arity || !indirect::equal(module_.signature(method.token), sig))
                reject("readonly return signature mismatch");
        } else {
            // The caller has already checked the closed binding. Match the
            // pointee against this instantiation, never a default I4 slot.
            if (body->method != &method || tree.generic_arity != body->method_arguments.size() ||
                !indirect::equal(body->signature, sig)) reject("readonly return binding mismatch");
            const auto& element = result.children.at(0).children.at(0);
            Type actual{};
            if (element.kind == Element::MethodVar || element.kind == Element::Var) {
                const auto& args = element.kind == Element::MethodVar ? body->method_arguments : body->declaring_arguments;
                if (element.variable >= args.size()) reject("missing readonly return argument");
                actual = args[element.variable];
            } else if (element.kind == Element::I4) actual = integer;
            else if (element.kind == Element::ValueType) actual = module_.type(element.type_token);
            if ((actual != integer && actual.kind != Kind::Struct) || address_of(actual) != sig.result)
                reject("readonly return element mismatch");
        }
        return true;
    }

    static bool pointer_type(Type type) {
        return type.kind == Kind::Function || type.kind == Kind::FunctionLocal;
    }

    indirect::Projection pointer_shape(Type pointer, uint32_t at) {
        const auto& image = module_.image.bytes;
        if (pointer.kind == Kind::FunctionLocal && (pointer.token & indirect::method_witness))
            pointer = {Kind::Function, pointer.token & ~indirect::method_witness};
        size_t offset = pointer.token;
        size_t available = 0;
        const Signature* declared = nullptr;
        if (pointer.kind == Kind::Function) {
            const auto& target = lookup(plan_.calls, pointer.token);
            const auto& method = definition(target.method);
            if (target.builtin != Builtin::None || target.specialization || target.method != pointer.token ||
                target.signature.instance || !(method.flags & 0x10u) || method.calling_convention) {
                fail(method_.token, at, 5, "unsupported local function pointer");
            }
            offset = method.signature_offset;
            available = method.signature_size;
            declared = &target.signature;
        } else if (pointer.kind == Kind::FunctionLocal) {
            if (!offset) return {{integer, {integer}}, {8, 8}};
            if (offset < image.size()) available = image.size() - offset;
        } else {
            fail(method_.token, at, 3, "expected managed function pointer");
        }
        if (!offset || offset > image.size() || available > image.size() - offset)
            fail(method_.token, at, 3, "invalid indirect signature range");
        indirect::Projection actual;
        const auto length = indirect::project(module_, offset, available, actual);
        charge(length);
        if (!length || (declared && (length != available || !indirect::equal(actual.signature, *declared))))
            fail(method_.token, at, 3, "invalid managed function pointer signature");
        if (declared) {
            // C# static methods encode direction in Param and its attributes,
            // while FNPTR and calli have no Param table of their own.
            const auto flags = directions(definition(pointer.token), *declared);
            if ((actual.readonly_mask & ~flags.readonly_mask) || (actual.out_mask & ~flags.out_mask) ||
                ((actual.location_mask ^ flags.location_mask) & actual.readonly_mask))
                fail(method_.token, at, 3, "function pointer modifier conflicts with parameter");
            actual.readonly_mask = flags.readonly_mask;
            actual.out_mask = flags.out_mask;
            actual.location_mask = flags.location_mask;
        }
        return actual;
    }

    Type compatible_pointer(Type lhs, Type rhs, uint32_t at) {
        const auto a = pointer_shape(lhs, at);
        const auto b = pointer_shape(rhs, at);
        if (!indirect::equal(a, b)) fail(method_.token, at, 3, "function pointer signature mismatch");
        if (lhs.kind == Kind::FunctionLocal) return lhs;
        if (rhs.kind == Kind::FunctionLocal) return rhs;
        return {Kind::FunctionLocal, lhs.token | indirect::method_witness};
    }

    void write_outputs(const std::vector<size_t>& out_arguments) {
        // Credit writes only on the normal successor, after checking every
        // operand. Aliased inputs must be readable before the call itself.
        for (const auto i : out_arguments) {
            auto& value = state_.variables.at(i);
            if (parameters_.output(i)) value.out_written = true;
            // Narrow locals keep their exact declaration for ldloca,
            // while the value loaded by ldloc is an I4.
            else if (integral_local(declared_.at(i))) value = {integer};
            else value = {declared_.at(i)};
        }
    }

    void indirect_call(uint32_t token) {
        const auto pointer = pop().type;
        if (!pointer_type(pointer) || (token >> 24) != 0x11)
            reject("calli requires a function and a standalone signature");
        const auto& site = lookup(plan_.calls, token).signature;
        const auto blob = module_.tables.blob(module_.tables.get(17, token & 0xffffffu, 0));
        const auto actual = pointer_shape(pointer, il_);
        charge(blob.size);
        indirect::Projection expected;
        if (!blob.size || indirect::project(module_, blob.offset, blob.size, expected) != blob.size ||
            !indirect::equal(actual, expected) || !indirect::equal(site, expected.signature))
            reject("calli signature mismatch");

        Lifetime lifetime = Lifetime::External;
        std::vector<size_t> out_arguments;
        const Directions flags{actual.readonly_mask, actual.out_mask, actual.location_mask};
        for (size_t i = site.parameters.size(); i-- > 0;) {
            const auto type = site.parameters[i];
            if (!managed(type)) {
                take(integral_local(type) ? integer : type);
                continue;
            }
            const auto argument = take_declared(type, flags.output(i));
            if (argument.lifetime == Lifetime::None ||
                (argument.access != Access::Writable && !flags.reads_only(i)))
                reject("invalid calli reference access");
            if (flags.output(i)) {
                if (const auto origin = argument.out_argument ? argument.out_argument : argument.origin)
                    out_arguments.push_back(origin - 1);
            }
            if (argument.lifetime == Lifetime::Frame) lifetime = Lifetime::Frame;
        }
        write_outputs(out_arguments);
        if (managed(site.result)) {
            push({site.result, lifetime, actual.readonly_result ? Access::ReadOnly : Access::Writable});
        } else if (site.result.kind != Kind::Void) {
            push({integral_local(site.result) ? integer : site.result});
            state_.stack.back().declared_native = native_tag(actual.elements.front());
        }
    }

    void apply_signature(const Signature& site) {
        for (auto it = site.parameters.rbegin(); it != site.parameters.rend(); ++it) {
            take(*it == Type{Kind::I32, 2} ? integer : *it);
        }
        if (site.result.kind != Kind::Void) push({site.result});
    }

    bool base_exception(Type type) const {
        if (type.kind != Kind::Exception) {
            return false;
        }
        const char* name = framework_exception_name(module_, type.token);
        return name && std::string_view(name) == "System.Exception";
    }

    // Only these exact bindings may consume or produce a stack-only value.
    // Do not exempt every signature of a recognized builtin from escape checks.
    bool transient_call(const Call& target) const {
        if (target.builtin == Builtin::IoRecord && target.owner == io_record::resources::manager &&
            !target.id && target.signature.instance && target.signature.result == Type{})
            return true;
        if (target.builtin == Builtin::IoRecord && target.owner == io_record::resources::reader &&
            target.id == static_cast<uint32_t>(io_record::resources::Op::ReadData))
            return target.signature.instance && target.signature.result == Type{} &&
                   target.signature.parameters == std::vector<Type>{{Kind::String}, {Kind::ReferenceAddress},
                       {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::ByteArray)}};
        const auto& sig = target.signature;
        if (target.builtin == Builtin::RegexMember &&
            target.id == static_cast<uint32_t>(regex_bcl::Op::TryGroup)) {
            return target.owner == Type{Kind::RegexReference, regex_bcl::GroupList} &&
                   sig.instance && sig.result == Type{Kind::I32} &&
                   sig.parameters == std::vector<Type>{{Kind::String},
                       {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::RegexReference)}};
        }
        if (target.builtin == Builtin::LinqArray && target.id == queryable::element_type)
            return target.owner == queryable::untyped && sig.instance && sig.parameters.empty() &&
                   sig.result == Type{Kind::RuntimeType};
        constexpr Type typed{Kind::TypedRef};
        constexpr Type runtime_type{Kind::RuntimeType};
        constexpr Type handle{Kind::TypeHandle};
        constexpr Type delegates{Kind::ReadOnlyDelegateSpan};
        const auto matches = [&](Type result, std::initializer_list<Type> args) {
            if (sig.instance || sig.result != result ||
                !std::equal(args.begin(), args.end(), sig.parameters.begin(), sig.parameters.end())) {
                reject("invalid stack-only builtin signature");
            }
            return true;
        };
        // Binding already checked the exact signature. Limit any exception
        // to the escape rule to the specific handles the operation consumes.
        const auto permits = [&](std::initializer_list<Kind> inputs, std::initializer_list<Kind> results) {
            if (transient(sig.result) &&
                std::find(results.begin(), results.end(), sig.result.kind) == results.end()) return false;
            return std::all_of(sig.parameters.begin(), sig.parameters.end(), [&](Type t) {
                return !transient(t) || std::find(inputs.begin(), inputs.end(), t.kind) != inputs.end();
            });
        };
        if (target.builtin == Builtin::Uri && sig.parameters.size() == 2 &&
            sig.parameters[1].kind == Kind::HttpRecordRef) {
            if (sig.parameters[1].token == network_option::header_values)
                return sig.instance && target.owner == Type{Kind::IoRecord, network_option::BaseHeaders} &&
                       sig.result == integer && sig.parameters[0] == text;
            return network_option::parsed_header(sig.parameters[1].token) &&
                matches(integer, {text, sig.parameters[1]});
        }
        switch (target.builtin) {
        case Builtin::IntList:
            return LinkedHashSet::is_string_call(target) && permits({Kind::ReferenceAddress}, {});
        case Builtin::GCCollect:
            return target.owner == array_handle::weak && target.id == static_cast<uint32_t>(array_handle::Op::TryGet)
                && permits({Kind::ReferenceAddress}, {});
        case Builtin::VectorOp:
            return permits({Kind::IsaAddress, Kind::ByteAddress, Kind::SingleAddress, Kind::ByRef}, {});
        case Builtin::SingleBuffer: return permits({Kind::SingleAddress}, {Kind::SingleAddress});
        case Builtin::TypedReferenceToObject: return matches(root_object, {typed});
        case Builtin::TypedReferenceGetTargetType: return matches(runtime_type, {typed});
        case Builtin::RootOperation:
            return root_bind::reference(target.owner) && permits({Kind::ReferenceAddress}, {});
        case Builtin::TypedReferenceTargetTypeToken: return matches(handle, {typed});
        case Builtin::TypedReferenceSet: return matches({}, {typed, root_object});
        case Builtin::TypeGetTypeFromHandle: return matches(runtime_type, {handle});
        case Builtin::ObjectGetType: return sig.result == runtime_type;
        case Builtin::StringComparer: return permits({Kind::CompareInfoAddress}, {});
        case Builtin::StringExtraCtor: return permits({Kind::StackPtr}, {});
        case Builtin::VarArgs: return permits({Kind::TypeHandle}, {Kind::TypedRef, Kind::TypeHandle});
        case Builtin::HandleLifetime: return permits({Kind::ByRef}, {});
        case Builtin::MemoryManager: return permits({Kind::SegmentAddress}, {});
        case Builtin::MemoryView:
            if (static_cast<MemoryOp>(target.id) == MemoryOp::TryGetString)
                return matches(integer, {{Kind::ReadOnlyCharMemory}, {Kind::ReferenceAddress},
                                         {Kind::ByRef}, {Kind::ByRef}});
            if (static_cast<MemoryOp>(target.id) == MemoryOp::TryGetArray) {
                if (!sig.parameters.empty() && sig.parameters.front().kind == Kind::ReadOnlyByteMemory)
                    return matches(integer, {{Kind::ReadOnlyByteMemory}, {Kind::ByteSegmentAddress}});
                return matches(integer, {{Kind::ReadOnlyMemory}, {Kind::SegmentAddress}});
            }
            return permits({Kind::PinPointer}, {Kind::PinPointer});
        case Builtin::Composite: return permits({Kind::RuntimeType}, {});
        case Builtin::LegacyMap:
            return target.owner == Type{Kind::LegacyEntry} && sig.instance && sig.result.kind == Kind::Void &&
                sig.parameters.size() == 2 && sig.parameters[0] == sig.parameters[1] &&
                sig.parameters[0] == Type{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
        case Builtin::LegacyList:
            return target.owner == Type{Kind::LegacyList} && sig.instance &&
                   sig.result == Type{Kind::SystemArray} && sig.parameters.size() == 1 &&
                   sig.parameters.front() == runtime_type;
        case Builtin::ProcessStart:
            if (activity_tags::lookup(target)) return permits({Kind::ReferenceAddress}, {});
            return target.owner == diagnostics::attributes::dependency_type &&
                   permits({Kind::RuntimeType}, {Kind::RuntimeType});
        case Builtin::ComponentEvent: return permits({Kind::RuntimeType}, {Kind::RuntimeType});
        case Builtin::DesignService: return permits({Kind::RuntimeType}, {Kind::RuntimeType});
        case Builtin::Validation: return permits({Kind::RuntimeType}, {Kind::RuntimeType});
        case Builtin::RuleData: return permits({Kind::RuntimeType}, {});
        case Builtin::ComponentEventCtor:
        case Builtin::ExceptionEventCtor: return permits({Kind::RuntimeType}, {});
        case Builtin::AppDomain: return permits({Kind::ReferenceAddress}, {});
        case Builtin::DataContainer: return permits({Kind::RuntimeType}, {Kind::RuntimeType});
        case Builtin::DbCommon:
            if (target.id == static_cast<uint32_t>(db_common::Op::SchemaColumn) ||
                target.id == static_cast<uint32_t>(db_common::Op::MappedColumn))
                return permits({Kind::RuntimeType}, {});
            return target.id == static_cast<uint32_t>(db_common::Op::TryGet) && sig.instance &&
                   sig.result == integer && sig.parameters.size() == 2 && sig.parameters[0] == text &&
                   sig.parameters[1] == db_common::project(db_common::OutObject);
        case Builtin::Uri:
            return permits({Kind::UriAddress, Kind::IPAddressAddress, Kind::IPEndPointAddress,
                            Kind::IPNetworkAddress, Kind::PhysicalAddressRef}, {});
        case Builtin::MaskedText: return permits({Kind::ByRef}, {});
        case Builtin::TypeConverter: return permits({Kind::RuntimeType}, {Kind::RuntimeType});
        case Builtin::BasicSpecial: return permits({Kind::ReferenceAddress, Kind::RuntimeType}, {});
        case Builtin::ConvertValue: return permits({Kind::RuntimeType}, {});
        case Builtin::MemoryStatistics: return permits({}, {Kind::GenerationItem, Kind::PauseItem});
        case Builtin::TimeValue: return permits({Kind::TimeSpanAddress}, {});
        case Builtin::CalendarInstance:
            if (target.owner == Type{Kind::DateFormatInfo} && sig.instance &&
                sig.result == Type{Kind::DateFormatInfo} && sig.parameters.size() == 1 &&
                sig.parameters[0] == runtime_type) return true;
            return sig.parameters.size() == 2 && sig.parameters.back().kind == Kind::DateZoneInfoAddress &&
                   matches(integer, {{Kind::String}, {Kind::DateZoneInfoAddress}});
        case Builtin::DateValue:
            if (date_deconstruct(target) && target.owner == Type{Kind::DateTimeOffset}) {
                return sig.instance && sig.result == Type{} && sig.parameters.size() == 3 &&
                       sig.parameters[0] == Type{Kind::DateOnlyAddress} &&
                       sig.parameters[1] == Type{Kind::TimeOnlyAddress} &&
                       sig.parameters[2] == Type{Kind::TimeSpanAddress};
            }
            return permits({Kind::DateTimeAddress, Kind::DateTimeOffsetAddress, Kind::DateOnlyAddress,
                            Kind::TimeOnlyAddress}, {});
        case Builtin::Complex: return permits({Kind::ComplexAddress}, {});
        case Builtin::TraceValue: return permits({Kind::TraceAddress}, {});
        case Builtin::WideMember: return permits({Kind::NativeAddress}, {});
        case Builtin::BigInteger: return permits({Kind::BigAddress}, {});
        case Builtin::Geometry: return permits({Kind::GeometryAddress}, {});
        case Builtin::InteropMethod: return permits({Kind::InteropAddress}, {});
        case Builtin::ColorValue: return permits({Kind::ColorAddress}, {});
        case Builtin::LinkedJsonWriter:
        case Builtin::JsonWriter:
            return permits({Kind::ReadOnlyCharSpan, Kind::ReadOnlyByteSpan}, {Kind::ReadOnlyByteSpan});
        case Builtin::Utf8Text:
            return permits({Kind::StandardFormatAddress, Kind::ByRef, Kind::NativeAddress,
                            Kind::DecimalAddress, Kind::GuidAddress, Kind::TimeSpanAddress,
                            Kind::DateTimeAddress, Kind::DateTimeOffsetAddress}, {});
        case Builtin::GuidValue: return permits({Kind::GuidAddress}, {});
        case Builtin::JsonSerializer:
            return permits({Kind::RuntimeType, Kind::JsonReaderAddress, Kind::ReadOnlyCharSpan, Kind::ReadOnlyByteSpan}, {});
        case Builtin::JsonNode: return permits({Kind::ByRef, Kind::ReferenceAddress, Kind::ReadOnlyByteSpan}, {});
        case Builtin::JsonReader:
            return permits({Kind::ReferenceAddress, Kind::DateTimeAddress, Kind::DateTimeOffsetAddress,
                            Kind::ReadOnlyCharSpan, Kind::ReadOnlyByteSpan, Kind::JsonReaderAddress,
                            Kind::ByRef, Kind::NativeAddress, Kind::GuidAddress, Kind::DecimalAddress,
                            Kind::CharSpan, Kind::ByteSpan}, {Kind::ReadOnlyByteSpan});
        case Builtin::JsonDocument:
            return permits({Kind::ReferenceAddress, Kind::DateTimeAddress, Kind::DateTimeOffsetAddress,
                            Kind::ReadOnlyCharSpan, Kind::ReadOnlyByteSpan, Kind::JsonElementAddress,
                            Kind::ByRef, Kind::NativeAddress, Kind::GuidAddress, Kind::DecimalAddress}, {});
        case Builtin::EmitQuery: return permits({Kind::EmitAddress}, {});
        case Builtin::SymbolData:
            if (target.owner == symbols::value(symbols::Reader) || target.owner == symbols::stream_reader)
                return permits({Kind::StackPtr, Kind::ByRef}, {});
            return permits({Kind::SymbolAddress}, {});
        case Builtin::MetadataQuery: return permits({Kind::MetadataAddress, Kind::ByRef}, {});
        case Builtin::Atomic: return permits({Kind::NativeAddress, Kind::ReferenceAddress}, {});
        case Builtin::SyncPrimitive: return permits({Kind::LockCookieAddress, Kind::ReferenceAddress}, {});
        case Builtin::GenericNumber:
        case Builtin::MathScalar: return permits({Kind::NativeAddress}, {});
        case Builtin::Decimal: return permits({Kind::DecimalAddress}, {});
        case Builtin::TaskSpan: return permits({Kind::TaskInlineAddress}, {Kind::TaskElementAddress});
        case Builtin::RuntimeHelper:
            if (checked_reference::matches(target))
                return permits({Kind::ByteAddress, Kind::ByRef, Kind::RuntimeType}, {Kind::ByteAddress, Kind::ByRef});
            if (checked_reference::layout(target))
                return permits({Kind::RuntimeType, Kind::Struct}, {Kind::StructAddress});
            if (target.id == static_cast<uint32_t>(RuntimeHelperOp::BoxBytes)) {
                return matches(root_object, {{Kind::ByteAddress}, handle});
            }
            return permits({Kind::TypeHandle, Kind::FieldHandle, Kind::RuntimeType}, {Kind::TypeHandle});
        case Builtin::DelegateBaseCtor:
        case Builtin::DelegateCreate: return permits({Kind::RuntimeType}, {});
        case Builtin::ReferenceSpan:
            return permits({}, {Kind::ReadOnlyObjectAddress, Kind::ReadOnlyStringAddress,
                                Kind::ObjectElementAddress, Kind::StringElementAddress});
        case Builtin::ByteSequence:
            return permits({Kind::BufferCursorAddress, Kind::NativeAddress, Kind::ReadOnlyByteMemoryAddress,
                            Kind::ByteSpanAddress, Kind::ByRef}, {});
        case Builtin::Buffer: return permits({Kind::PrimitiveArray, Kind::StackPtr}, {});
        case Builtin::ThrowHelper: return permits({Kind::StackPtr}, {});
        case Builtin::DelegateArraySpan: return matches(delegates, {delegate_array});
        case Builtin::DelegateCombineSpan: return matches({Kind::Delegate}, {delegates});
        case Builtin::ArrayCallback:
            if (sig.parameters.empty() || sig.parameters.front().kind != Kind::ReferenceAddress) return false;
            return matches({}, {{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Array)}, integer});
        case Builtin::Binary:
            return permits({Kind::BinarySpan, Kind::BinaryReadOnlySpan, Kind::NativeAddress, Kind::ByteAddress},
                           {Kind::BinarySpan, Kind::BinaryReadOnlySpan, Kind::ByteAddress});
        case Builtin::DynamicCtor:
            return permits({Kind::RuntimeType}, {Kind::RuntimeType});
        case Builtin::Dynamic:
            return permits({Kind::RuntimeType, Kind::ReferenceAddress}, {Kind::RuntimeType});
        case Builtin::EnumOperation:
            return permits({Kind::RuntimeType, Kind::ReferenceAddress}, {Kind::RuntimeType});
        case Builtin::ImageQuery:
        case Builtin::TypeProperty:
            return permits({Kind::RuntimeType}, {Kind::RuntimeType});
        case Builtin::Nullable:
            return permits({Kind::RuntimeType, Kind::NullableAddress}, {Kind::RuntimeType});
        case Builtin::Builder:
            return permits({Kind::InterpolatedAddress, Kind::AppendHandlerAddress, Kind::WriteHandlerAddress,
                            Kind::StackPtr}, {});
        case Builtin::Interpolated:
            return permits({Kind::InterpolatedAddress, Kind::AppendHandlerAddress, Kind::WriteHandlerAddress}, {});
        case Builtin::ExceptionCtor:
            if (target.id == static_cast<uint32_t>(ExceptionOp::SecurityCtor)) {
                return sig.instance && sig.result == Type{} &&
                       (sig.parameters.size() == 2 || sig.parameters.size() == 3) &&
                       sig.parameters[0] == Type{Kind::String} && sig.parameters[1] == runtime_type &&
                       (sig.parameters.size() == 2 || sig.parameters[2] == Type{Kind::String});
            }
            if (target.id == static_cast<uint32_t>(ExceptionOp::LicenseCtor)) {
                const auto& args = sig.parameters;
                return sig.instance && sig.result == Type{} && !args.empty() && args.size() <= 4 &&
                       args[0] == runtime_type && (args.size() < 2 || args[1] == Type{Kind::Object}) &&
                       (args.size() < 3 || args[2] == Type{Kind::String}) &&
                       (args.size() < 4 || args[3].kind == Kind::Exception);
            }
            return target.id && !sig.parameters.empty() && sig.parameters.back() == runtime_type;
        case Builtin::NativeBigMul: return matches(native_width, {native_width, native_width, native_address});
        case Builtin::NativeTryParse:
            // Each overload was matched against its real MemberRef.
            return !sig.parameters.empty() && sig.parameters.back() == native_address;
        case Builtin::Rune:
            return std::find(sig.parameters.begin(), sig.parameters.end(), Type{Kind::RuneAddress}) !=
                   sig.parameters.end();
        case Builtin::MakeTypedReference:
            return matches(typed, {root_object, {Kind::FieldInfoArray}});
        case Builtin::ExceptionExtra:
            return permits({Kind::RuntimeType}, {Kind::RuntimeType});
        // These signatures have already been checked against their metadata.
        case Builtin::AttributeSet:
        case Builtin::AttributeCtor:
            return permits({Kind::RuntimeType}, {});
        case Builtin::AttributeGet:
            return sig.result == runtime_type;
        case Builtin::ArrayExtension:
            if (target.id == static_cast<uint32_t>(ArrayOp::MatrixAddress)) {
                const auto element = matrix_element(target.owner);
                if (element == Kind::Object) {
                    const auto token = reference_matrix_element(target.owner.token);
                    return sig.instance && sig.result == Type{Kind::StructReferenceAddress, token} &&
                           sig.parameters.size() == matrix_type_rank(target.owner) &&
                           std::all_of(sig.parameters.begin(), sig.parameters.end(), [](Type t) { return t == integer; });
                }
                const auto tag = element == Kind::I64 ? metadata::ElementType::I8 : metadata::ElementType::U8;
                return (element == Kind::I64 || element == Kind::U64) && sig.instance &&
                       sig.result == Type{Kind::NativeAddress, static_cast<uint8_t>(tag)} &&
                       sig.parameters.size() == (target.owner.token & 0xffu) &&
                       std::all_of(sig.parameters.begin(), sig.parameters.end(), [](Type t) { return t == integer; });
            }
            return !sig.parameters.empty() && sig.parameters.front() == runtime_type;
        default: return false;
        }
    }

    // Normalized stack types lose distinctions such as byte vs. enum, the
    // comparer type and the field projected by a getter. Check the complete
    // binding once per original token, including MethodSpec substitutions.
    void check_extension(const Instruction& ins, const Call& target) {
        if ((ins.operand & 0xff000000u) == closed_async::call_base) {
            Call actual;
            if (linked_ || ins.constraint || ins.tail || ins.implementation || ins.is_volatile || ins.alignment ||
                ins.read_only || (ins.op != 0x28 && ins.op != 0x6f) ||
                !closed_async::bind_call(module_, function_, source_token(ins), actual) ||
                !same_binding(actual, target))
                reject("invalid projected async call");
            return;
        }
        const bool scoped = target.builtin == Builtin::Interpolated && ins.operand >> 24 == 0xfc;
        const bool scoped_span = (ins.operand >> 24) == 0xfc &&
            (target.builtin == Builtin::ReferenceSpan ||
             target.builtin == Builtin::SpanArrayCtor ||
             target.builtin == Builtin::ArrayToSpan ||
             target.builtin == Builtin::ArrayToReadOnlySpan ||
             target.builtin == Builtin::SpanToReadOnlySpan);
        if (scoped_span) {
            linked_operand(ins, ins.op == 0x73 ? 0x73 : 0x28, target.method);
            if (linked_ || ins.constraint || ins.tail || plan_.image != &module_.image ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand))
                reject("invalid scoped span call");
        } else if (scoped) {
            // Even a cached projection must match the original instruction at this offset.
            linked_operand(ins, 0x28, target.method);
            if (linked_ || plan_.image != &module_.image || target.method >> 24 != 43 ||
                lookup(module_.owners, method_.token) != function_.owner || !plan_.dependencies ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand) ||
                !plan_.dependencies->interpolation(module_.image, target.method, 0, target.id))
                reject("invalid closed interpolation graph");
        } else if (!linked_ && target.builtin == Builtin::Interpolated &&
                   (!plan_.dependencies || plan_.image != &module_.image ||
                    !plan_.dependencies->interpolation(module_.image, ins.constraint ? target.method : ins.operand,
                                                       ins.constraint))) {
            // Construction and consumption may belong to different methods.
            // A borrowed descriptor must never cross between the legacy
            // representation and a linked CoreLib graph, even on failure.
            if (!transfers_interpolation_) {
                charge(plan_.methods.size());
                transfers_interpolation_ = std::any_of(plan_.methods.begin(), plan_.methods.end(), [](const auto& item) {
                    const auto& sig = item.second.signature;
                    return sig.result == number_provider ||
                           std::any_of(sig.parameters.begin(), sig.parameters.end(), [](Type type) {
                               return type == number_provider || interpolation_reference(type);
                           });
                });
            }
            if (*transfers_interpolation_) reject("interpolation transfer requires linked methods", 5);
        }
        // Constrained builtins have plan-local keys. check_constraint
        // validates the actual MemberRef and constraint on each instruction.
        if (ins.constraint) return;
        if (integer_try_format::linked(target)) {
            linked_operand(ins, 0x28, target.method);
            if (linked_ || plan_.image != &module_.image || target.method != ins.operand ||
                !plan_.dependencies || !plan_.dependencies->interpolation(module_.image, target.method, 0, target.id))
                reject("invalid linked integer formatter");
        }
        if (!checked_extensions_.insert(ins.operand).second) return;
        Call original;
        try {
            if (scoped_span) {
                const bool ok = target.builtin == Builtin::ReferenceSpan
                    ? bind_scoped_reference_span(module_, target.method, function_, original)
                    : bind_scoped_scalar_span(module_, target.method, function_, original);
                if (!ok) reject("invalid scoped span binding");
            } else if (scoped) {
                if (!interpolation_member(module_, target.method, function_, original))
                    reject("invalid projected interpolation signature");
            } else if (!(bindings_ && projected_owner_ && target.builtin == Builtin::IntList &&
                         bind_imported_list_cursor(module_, function_, ins.operand, 0, original))) {
                original = bind_call(module_, ins.operand, method_.token);
            }
        } catch (const ir::Error& error) {
            reject(error.reason, error.status);
        }
        if (integer_try_format::linked(target) && integer_try_format::candidate(original))
            integer_try_format::close(original);
        if (!same_binding(target, original)) {
            reject("invalid extension binding");
        }
        if (context_name_probe(target) && checked_extensions_.insert(context_load_slot).second &&
            lookup(plan_.overrides, context_load_slot) != context_load_targets(module_))
            reject("invalid assembly load dispatch table");
    }

    void check_builtin(const Instruction& ins, const Call& target) {
        const auto& sig = target.signature;
        const Type owner = target.owner;
        const auto& args = sig.parameters;
        const auto matches = [&](bool instance, Type result, std::initializer_list<Type> params) {
            return sig.instance == instance && sig.result == result &&
                   std::equal(params.begin(), params.end(), args.begin(), args.end());
        };
        switch (target.builtin) {
        case Builtin::RvaSpanCtor:
            if ((ins.op != 0x73 && ins.op != 0x28) || ins.constraint || ins.tail ||
                (ins.operand >> 24) != 0x0a) break;
            check_extension(ins, target);
            return;
        case Builtin::VectorOp:
            // Rebind both direct overloads and closed generic MethodSpecs to their lane types.
            if (ins.constraint && ins.op == 0x6f && sig.instance) return; // check_constraint rebinds Object.
            if (ins.constraint || (ins.op != 0x28 && !(ins.op == 0x73 && sig.instance)) ||
                ((ins.operand >> 24) != 0x0a && (sig.instance || (ins.operand >> 24) != 0x2b))) break;
            check_extension(ins, target);
            return;
        case Builtin::IsaUnsupported:
            // Rebind the real MemberRef including its full scalar and vector signature.
            if (ins.op != 0x28 || ins.constraint || sig.instance || (ins.operand >> 24) != 0x0a) break;
            check_extension(ins, target);
            return;
        case Builtin::TraceDispatch:
            check_extension(ins, target);
            if (direct_listener(target.id) && sig.instance &&
                target.id != static_cast<uint32_t>(ExceptionOp::ListenerIndent) && ins.op != 0x6f) reject("expected virtual listener dispatch", 5);
            if ((target.id == static_cast<uint32_t>(ExceptionOp::TraceAdd) || direct_listener(target.id)) &&
                lookup(plan_.overrides, ins.operand) != trace_listener_targets(module_, direct_listener(target.id))) {
                reject("invalid trace listener dispatch table");
            }
            return;
        case Builtin::Observer:
            if (ins.op != 0x6f || ins.constraint || !sig.instance || !observer_type(owner)) break;
            check_extension(ins, target);
            if (lookup(plan_.overrides, ins.operand) != observer_targets(module_, target)) {
                reject("invalid observer dispatch table");
            }
            return;
        case Builtin::ObjectCtor:
            if (owner == root_object && matches(true, {}, {})) return;
            // External base constructors must be direct calls on the
            // uninitialized receiver of their immediate local subclass.
            if (ins.op == 0x28 && owner.kind == Kind::Object && (owner.token >> 24) == 1 &&
                method_.name == ".ctor" && matches(true, {}, {}) &&
                lookup(module_.classes, function_.owner).base == owner.token) {
                check_extension(ins, target);
                return;
            }
            break;
        case Builtin::ObjectReferenceEquals:
        case Builtin::ObjectStaticEquals:
            if (owner == root_object && matches(false, integer, {root_object, root_object})) return;
            break;
        case Builtin::ObjectEquals:
            if (owner == root_object && matches(true, integer, {root_object})) return;
            break;
        case Builtin::ObjectMemberwiseClone:
            if (owner == root_object && matches(true, root_object, {}) && (ins.op == 0x28 || ins.op == 0x6f)) return;
            break;
        case Builtin::ObjectGetType:
            if (owner == root_object && matches(true, {Kind::RuntimeType}, {}) &&
                (ins.op == 0x28 || ins.op == 0x6f)) {
                check_extension(ins, target);
                return;
            }
            break;
        case Builtin::ExceptionCtor:
            if (plan_.dependencies && !linked_ && LinkedCancellation::candidate(module_, target)) {
                const auto* graph = plan_.dependencies->cancellation(module_.image, ins.operand, 0);
                if (plan_.dependencies->has_cancellation_platform()) {
                    if (!graph || ins.constraint || ins.tail || !graph->matches(target))
                        reject("invalid linked cancellation ctor");
                } else if (graph) {
                    reject("unexpected linked cancellation ctor");
                }
            }
            if (target.id) {
                check_extension(ins, target);
                return;
            }
            if (owner.kind != Kind::Exception || args.size() > 2 ||
                (!args.empty() && args[0] != text) || (args.size() == 2 && !base_exception(args[1]))) break;
            if ((owner.token >> 24) == 2) {
                // A cross-image base call was verified in both modules.
                // Re-reading the child alone cannot establish that proof.
                if (bindings_ && plan_.image == &module_.image && !linked_ && !ins.constraint && !ins.tail &&
                    ins.op == 0x73 && ins.operand >> 24 == 6 && target.method == ins.operand &&
                    plan_.exception_bases.count(owner.token)) {
                    const auto* proof = bindings_->exception_constructor(module_.image, ins.operand);
                    if (proof && same_binding(*proof, target) && source_token(ins) == ins.operand &&
                        lookup(module_.owners, ins.operand) == owner.token) return;
                }
                // Rebind the local MethodDef to validate the complete forwarding
                // chain. A protected base .ctor is not a public newobj target.
                if (ins.constraint || (ins.operand >> 24) != 6 || !exception_base(module_, owner.token)) break;
                check_extension(ins, target);
                return;
            }
            if (bindings_ && plan_.image == &module_.image && !linked_ && !ins.constraint && !ins.tail &&
                ins.op == 0x73 && ins.operand >> 24 == 10 && target.method == ins.operand &&
                owner.token >> 24 == 1 && plan_.exception_bases.count(owner.token)) {
                // A MemberRef is valid only in the image that requested the
                // constructor. The definition's TypeRef RIDs are unrelated.
                const auto* ctor = bindings_->exception_constructor(module_.image, ins.operand);
                if (ctor && same_binding(*ctor, target) && source_token(ins) == ins.operand &&
                    module_.tables.get(10, ins.operand & 0xffffffu, 0) == (((owner.token & 0xffffffu) << 3) | 1u))
                    return;
            }
            if (supports_exception_ctor(module_, owner.token, static_cast<unsigned>(args.size()))) return;
            break;
        case Builtin::ExceptionInner:
        case Builtin::ExceptionBase:
        case Builtin::ExceptionMessage:
        case Builtin::ExceptionHResult: {
            const Type result = target.builtin == Builtin::ExceptionMessage ? text :
                                target.builtin == Builtin::ExceptionHResult ? integer : owner;
            if (base_exception(owner) && matches(true, result, {})) return;
            break;
        }
        case Builtin::StringRepeatCtor:
        case Builtin::StringClone:
        case Builtin::StringToUpperInvariant:
        case Builtin::StringToLowerInvariant:
        case Builtin::StringConcatObjects:
        case Builtin::StringFormatObjects:
        case Builtin::StringToStringProvider:
        case Builtin::StringFormatProviderObjects:
        case Builtin::StringCopy:
        case Builtin::StringGetTypeCode:
        case Builtin::StringIndexOfCharOrdinal:
        case Builtin::StringReplaceOrdinal:
        case Builtin::StringReplaceLineEndings:
        case Builtin::ComponentEventCtor:
        case Builtin::ComponentEvent:
        case Builtin::VbCollection:
        case Builtin::BasicError:
        case Builtin::BasicSpecial:
        case Builtin::LateBinding:
        case Builtin::VarArgs:
        case Builtin::MemoryManager:
        case Builtin::TimeValue:
        case Builtin::DateValue:
        case Builtin::DelegateBaseCtor:
        case Builtin::DelegateFamily:
        case Builtin::RuntimeHelper:
        case Builtin::ConvertValue:
        case Builtin::StringList:
        case Builtin::TaskValue:
        case Builtin::AsyncOperation:
        case Builtin::AsyncSourceCtor:
        case Builtin::LinqArray:
        case Builtin::UriBuilderCtor:
        case Builtin::IoRecord:
        case Builtin::ByteSequence:
        case Builtin::BufferOwner:
        case Builtin::RegexMember:
        case Builtin::JsonSerializer:
        case Builtin::JsonNode:
        case Builtin::JsonWriter:
        case Builtin::CalendarInstance:
        case Builtin::Claims:
        case Builtin::Ambient:
        case Builtin::DesignService:
        case Builtin::Validation:
        case Builtin::RuleData:
        case Builtin::CertificateData:
        case Builtin::SyncPrimitive:
        case Builtin::XmlSettings:
        case Builtin::SqlBuffer:
        case Builtin::MaskedText:
        case Builtin::TypeConverter:
        case Builtin::DataContainer:
        case Builtin::DbCommon:
        case Builtin::Command:
        case Builtin::InteropWrapper:
        case Builtin::ProcessStart:
        case Builtin::TaskValueCtor:
        case Builtin::TaskSpan:
        case Builtin::IntImmutableArray:
        case Builtin::DbNullValue:
        case Builtin::IntList:
        case Builtin::UriCtor:
        case Builtin::IPAddressCtor:
        case Builtin::TypeProperty:
        case Builtin::Complex:
        case Builtin::TraceValue:
        case Builtin::SingleBuffer:
        case Builtin::GenericNumber:
        case Builtin::TotalOrder:
        case Builtin::WideMember:
        case Builtin::BigInteger:
        case Builtin::Geometry:
        case Builtin::InteropMethod:
        case Builtin::ColorValue:
        case Builtin::JsonDocument:
        case Builtin::JsonReader:
        case Builtin::GuidValue:
        case Builtin::EmitQuery:
        case Builtin::SymbolData:
        case Builtin::MetadataQuery:
        case Builtin::Uri:
        case Builtin::CustomConstantCtor:
        case Builtin::TraceListenerCtor:
        case Builtin::BitCollections:
        case Builtin::IntMap:
        case Builtin::LegacyList:
        case Builtin::LegacyMap:
        case Builtin::CustomConstantValue:
        case Builtin::AppDomainCtor:
        case Builtin::ValueBaseConstructor:
        case Builtin::FieldRawConstant:
        case Builtin::FieldDetails:
        case Builtin::GlobalText:
        case Builtin::WebCodec:
        case Builtin::TextCodec:
        case Builtin::Atomic:
        case Builtin::MathScalar:
        case Builtin::Utf8Text:
        case Builtin::SqlScalar:
        case Builtin::DelegateSerialize:
        case Builtin::Decimal:
        case Builtin::StringCreateSpan:
        case Builtin::StrongBox:
        case Builtin::StrongBoxCtor:
        case Builtin::BooleanList:
        case Builtin::AttributeEquals:
        case Builtin::AttributeHash:
        case Builtin::EventArgsCtor:
        case Builtin::AttributeSet:
        case Builtin::PathValue:
        case Builtin::LinkedPath:
        case Builtin::StringJoin:
        case Builtin::SpanSplit:
        case Builtin::ReferenceSpan:
        case Builtin::Composite:
        case Builtin::BitConverter:
        case Builtin::StringComparer:
        case Builtin::Buffer:
        case Builtin::ArrayView:
        case Builtin::TupleObject:
        case Builtin::TextEnumerator:
        case Builtin::DelegateCreate:
        case Builtin::DelegateMethod:
        case Builtin::MemoryView:
        case Builtin::ArrayCallback:
        case Builtin::DynamicInvoke:
        case Builtin::Dynamic:
        case Builtin::DynamicCtor:
        case Builtin::DelegateAsync:
        case Builtin::DelegateEnumerate:
        case Builtin::DelegateEnumerator:
        case Builtin::Nullable:
        case Builtin::CharSpan:
        case Builtin::CharInstance:
        case Builtin::NativeDivRem:
        case Builtin::Interpolated:
        case Builtin::StringExtra:
        case Builtin::StringExtraCtor:
        case Builtin::ImageQuery:
        case Builtin::AssemblyContextCtor:
        case Builtin::AssemblyContext:
        case Builtin::EnumOperation:
        case Builtin::ExceptionEventCtor:
        case Builtin::TypeGetField:
        case Builtin::MakeTypedReference:
        case Builtin::HandleLifetime:
        case Builtin::ObjectFinalize:
        case Builtin::MemoryStatistics:
        case Builtin::GCCollect:
        case Builtin::GCMaxGeneration:
        case Builtin::GCGetGeneration:
        case Builtin::GCCollectionCount:
        case Builtin::GCWaitForPendingFinalizers:
        case Builtin::GCSuppressFinalize:
        case Builtin::GCReRegisterForFinalize:
        case Builtin::RootOperation:
        case Builtin::GCKeepAlive:
        case Builtin::Builder:
        case Builtin::Rune:
        case Builtin::Segment:
        case Builtin::AppDomain:
        case Builtin::ValueTuple:
        case Builtin::Binary:
        case Builtin::NativeBigMul:
        case Builtin::NativeTryFormat:
        case Builtin::ExceptionExtra:
        case Builtin::StringToCharSpan:
        case Builtin::ThrowHelper:
        case Builtin::TypedReferenceEquals:
        case Builtin::TypedReferenceHashCode:
        case Builtin::Char:
        case Builtin::SpanOperation:
        case Builtin::NativeInteger:
        case Builtin::NativeIntegerCtor:
        case Builtin::NativeTryParse:
        case Builtin::ArrayExtension:
        case Builtin::AttributeCtor:
        case Builtin::AttributeGet:
        case Builtin::TupleCreate:
        case Builtin::TupleDeconstruct:
        case Builtin::TupleCtor:
        case Builtin::TupleItem:
            if (LinkedTupleRead::candidate(target)) {
                const auto* graph = plan_.dependencies
                    ? plan_.dependencies->tuple_read(module_.image, ins.operand) : nullptr;
                if (graph) {
                    if (linked_ || ins.constraint || !graph->matches(target) ||
                        (ins.op != 0x28 && (ins.op != 0x6f || graph->unpack.method || graph->factory)))
                        reject("invalid linked tuple access");
                } else if (target.builtin == Builtin::TupleItem && ins.op != 0x6f) break;
            }
            if (!ins.constraint && plan_.dependencies && !linked_ && LinkedCancellation::candidate(module_, target)) {
                const auto* graph = plan_.dependencies->cancellation(module_.image, ins.operand, 0);
                if (plan_.dependencies->has_cancellation_platform()) {
                    if (!graph || ins.tail || !graph->matches(target))
                        reject("invalid linked cancellation call");
                } else if (graph) {
                    reject("unexpected linked cancellation call");
                }
            }
            if (target.builtin == Builtin::UriCtor || target.builtin == Builtin::Uri) {
                Call direct{};
                if (ins.operand >> 24 == 10 && LinkedUri::direct_uri_member_call(module_, ins.operand, direct)) {
                    if (direct.builtin != target.builtin || direct.owner != target.owner ||
                        direct.signature.instance != target.signature.instance ||
                        direct.signature.result != target.signature.result ||
                        direct.signature.parameters != target.signature.parameters ||
                        !plan_.dependencies || !plan_.dependencies->uri_site(module_.image, ins.operand))
                        reject("invalid direct System.Private.Uri binding");
                    return;
                }
            }
            if (root_bind::weak_ref_op(target)) {
                const auto* graph = plan_.dependencies
                    ? plan_.dependencies->weak_ref(module_.image, ins.operand) : nullptr;
                if (graph) {
                    if (linked_ || ins.constraint || ins.tail || !graph->matches(target) ||
                        (root_bind::reference_ctor(target) ? ins.op != 0x73 : (ins.op != 0x28 && ins.op != 0x6f)))
                        reject("invalid linked weak reference call");
                }
            }
            check_extension(ins, target);
            return;
        case Builtin::NativePairField: case Builtin::NativeZero: case Builtin::StringEmpty:
        case Builtin::AsyncField:
        case Builtin::DateField: case Builtin::TimeField: case Builtin::DecimalField: case Builtin::LiteralLoad: case Builtin::UriField:
        case Builtin::ComplexField:
        case Builtin::GeometryField:
        case Builtin::InteropField:
        case Builtin::ColorField:
        case Builtin::GuidField:
        case Builtin::SqlField:
        case Builtin::DataStringField:
        case Builtin::ValidationSuccess:
        case Builtin::SidLength:
        case Builtin::CommandField:
        case Builtin::DbNullField:
        case Builtin::EmitField:
        case Builtin::MetadataField:
        case Builtin::HandleField:
        case Builtin::StrongField: case Builtin::MissingField: case Builtin::AttributeStatic:
        case Builtin::AttributeField:
        case Builtin::DynamicField: case Builtin::ValueTupleField: case Builtin::BitConverterEndian: break;
        case Builtin::DelegateHashCode:
            if (owner == Type{Kind::Delegate} && matches(true, integer, {})) return;
            break;
        case Builtin::SpanArrayCtor:
        case Builtin::ArrayToSpan:
        case Builtin::ArrayToReadOnlySpan:
        case Builtin::SpanToReadOnlySpan:
            if ((ins.operand >> 24) == 0xfc) check_extension(ins, target);
            return;
        default: return;
        }
        reject("invalid builtin binding");
    }

    void clone_receiver() {
        const auto& caller = lookup(module_.classes, function_.owner);
        const auto receiver = pop();
        Type owner{Kind::Object, function_.owner};
        if (caller.generic) {
            if (linked_ || !function_.owner_instance || function_.declaring_arguments.size() != 1)
                reject("missing closed clone owner");
            owner = closed_instance_type(module_, lookup(plan_.closed_owners, function_.owner_instance));
            if (owner == Type{} || owner != closed_instance_type(module_, function_.owner,
                                                                 function_.declaring_arguments.front()) ||
                owner != receiver.type) reject("wrong closed clone receiver");
        }
        if (lookup(module_.owners, method_.token) != function_.owner ||
            (!caller.generic && !caller.instance_supported) || caller.value_type || caller.delegate ||
            caller.is_interface || (caller.abstract && caller.sealed) ||
            receiver.type.kind != Kind::Object || !receiver.type.token || receiver.may_be_boxed ||
            receiver.may_be_exception || !accepts(owner, receiver.type)) {
            reject("protected clone requires a receiver of the accessing class");
        }
    }

    bool tuple_handle(Type type) const {
        return type == Type{Kind::ITuple} || (type.kind == Kind::Tuple && valid_handle(type));
    }

    // MemberRefs declared on other types can project to the same builtin.
    // Only Object virtuals can dispatch on an unrelated projected receiver.
    bool default_event(Type type) const {
        return type.kind == Kind::Attribute && default_event_type(module_, type.token);
    }

    bool comparer_override(const Instruction& ins, const Call& target) const {
        if (target.builtin != Builtin::StringComparer || ins.op != 0x6f ||
            target.owner != Type{Kind::StringComparer} || state_.stack.empty()) return false;
        const auto& args = target.signature.parameters;
        if (args.empty() || !std::all_of(args.begin(), args.end(), [](Type arg) { return arg == text; })) return false;
        const auto receiver = state_.stack.back().type;
        if (receiver.kind != Kind::Object) return false;
        const auto cls = module_.classes.find(receiver.token);
        if (cls == module_.classes.end()) return false;
        const auto base = cls->second.base;
        return (base >> 24) == 1 && runtime_type(module_, base & 0xffffffu, "StringComparer");
    }

    bool formattable_base(const Instruction& ins, const Call& target) const {
        if (target.builtin != Builtin::Composite || target.owner != Type{Kind::Formattable} ||
            ins.op != 0x28 || target.signature.result != text || !target.signature.parameters.empty() ||
            (target.method >> 24) != 0x0a || state_.stack.empty() || !state_.stack.back().current_this) return false;
        const auto base = lookup(module_.classes, function_.owner).base;
        const auto row = target.method & 0xffffffu;
        return (base >> 24) == 1 && runtime_type(module_, base & 0xffffffu, "FormattableString") &&
               module_.tables.get(10, row, 0) == (((base & 0xffffffu) << 3) | 1u) &&
               module_.tables.string(module_.tables.get(10, row, 1)) == "ToString" &&
               lookup(module_.owners, method_.token) == function_.owner;
    }

    bool projected_virtual(const Instruction& ins, const Call& target) {
        if (state_.stack.empty()) return false;
        const Type type = state_.stack.back().type;
        switch (target.builtin) {
        case Builtin::StringToString:
            if (type == claims::claim) break;
            if (type == Type{Kind::InvariantCulture} || type == Type{Kind::CompareInfo} ||
                type == invariant_text_info || type == invariant_number_info) break;
            if (type == ambient::local) break;
            if (type == annotations::result) break;
            if (access_model::identity_type(type)) break;
            if (type == db_common::project(db_common::Connection) ||
                type == db_common::project(db_common::ColumnMap) ||
                type == db_common::project(db_common::TableMap)) break;
            if (type == Type{Kind::DateZoneInfo}) break;
            if (type.kind == Kind::SyncPrimitive && sync_primitive::lazy(type.token)) break;
            if (type == Type{Kind::IoRecord, network_option::CookieValue}) break;
            if (type.kind == Kind::IoRecord && network_option::header_text(type.token)) break;
            if (type.kind == Kind::BoxedStruct) break;
            if (type == root_object && (state_.stack.back().boxed_geometry || state_.stack.back().database_value ||
                                        state_.stack.back().may_be_boxed)) break;
            if (type == Type{Kind::MaskedText}) break;
            if (json_tree::valid(type)) break;
            if (!tuple_handle(type) && !io_record::tar::entry(type) && type != io_record::zip_entry && type != io_record::string_writer &&
                type != io_record::writer && type != io_record::stream_writer &&
                type != Type{Kind::Builder} && type != Type{Kind::Formattable} &&
                type != Type{Kind::PhysicalAddress} &&
                type != Type{Kind::SocketAddress} &&
                !(type.kind == Kind::IoRecord && header_record::valid(type.token)) &&
                type.kind != Kind::Exception && type != Type{Kind::Uri} && type != Type{Kind::UriBuilder} &&
                type != Type{Kind::IPAddress} && type != Type{Kind::HttpMethod} &&
                type != Type{Kind::DesignCommand} && !endpoint_kind(type.kind) &&
                !(type.kind == Kind::AppDomain && valid_handle(type) &&
                  (runtime_type(module_, type.token & 0xffffffu, "AppDomain") ||
                   runtime_type(module_, type.token & 0xffffffu, "FrameworkName", "System.Runtime.Versioning") ||
                   runtime_type(module_, type.token & 0xffffffu, "Version") ||
                   runtime_type(module_, type.token & 0xffffffu, "OperatingSystem"))) &&
                !(type.kind == Kind::AssemblyContext && valid_handle(type) &&
                  loader_context_ref(module_, type.token & 0xffffffu))) return false;
            break;
        case Builtin::DelegateHashCode:
            if (access_model::value_type(type)) break;
            if (type == Type{Kind::DateZoneInfo}) break;
            if (type == Type{Kind::ZoneRule}) break;
            if (type.kind == Kind::IoRecord && network_option::header_text(type.token)) break;
            if (type == Type{Kind::IoRecord, network_option::CookieValue}) break;
            if (type.kind == Kind::BoxedStruct) break;
            if (type == root_object && (state_.stack.back().boxed_geometry || state_.stack.back().may_be_boxed)) break;
            if (type == Type{Kind::StringInfo} || type == Type{Kind::IdnMapping}) break;
            if (!tuple_handle(type) && type != text && type != Type{Kind::Uri} && type != Type{Kind::UriBuilder} &&
                type != Type{Kind::PhysicalAddress} &&
                type != Type{Kind::SocketAddress} &&
                type != Type{Kind::IPAddress} && type != Type{Kind::HttpMethod} &&
                type != Type{Kind::DesignCommand} && !endpoint_kind(type.kind) &&
                type != dynamic_detail::call_info && !default_event(type)) return false;
            break;
        case Builtin::ObjectEquals:
            if (type == Type{Kind::Stopwatch}) break;
            if (access_model::value_type(type)) break;
            if (type == Type{Kind::StringInfo} || type == Type{Kind::IdnMapping}) break;
            if (type == Type{Kind::DateZoneInfo}) break;
            if (type == Type{Kind::ZoneRule}) break;
            if (type.kind == Kind::IoRecord && network_option::header_text(type.token)) break;
            if (type == Type{Kind::IoRecord, network_option::CookieValue}) break;
            if (!tuple_handle(type) && type != Type{Kind::Uri} && type != Type{Kind::UriBuilder} &&
                type != Type{Kind::PhysicalAddress} &&
                type != Type{Kind::SocketAddress} &&
                type != Type{Kind::IPAddress} && type != Type{Kind::HttpMethod} &&
                type != Type{Kind::DesignCommand} && !endpoint_kind(type.kind) &&
                type != dynamic_detail::call_info && !default_event(type)) return false;
            break;
        default: return false;
        }
        check_extension(ins, target);
        if (ins.op != 0x6f || (target.method >> 24) != 0x0a) reject("expected Object virtual");
        const auto parent = module_.tables.get(10, target.method & 0xffffffu, 0);
        if ((parent & 7u) != 1 || !runtime_type(module_, parent >> 3, "Object")) {
            reject("projected receiver requires Object virtual");
        }
        return true;
    }

    // Only the MemberRef carries the optional argument types. Never use its
    // full argument count as the number of ldarg-accessible slots.
    void check_vararg_call(const Instruction& ins, const Call& target) {
        const auto& method = definition(target.method);
        const bool member = (ins.operand >> 24) == 0x0a;
        const auto row = ins.operand & 0xffffffu;
        const bool vararg_ref = member && row && row <= module_.tables.count(10) &&
                               (module_.tables.get(10, row, 0) & 7u) == 3;
        if ((method.calling_convention & 0x0fu) != 5 && !vararg_ref) return;
        const bool direct = ins.operand == target.method && target.signature.parameters.size() == target.id;
        if ((!vararg_ref && !direct) || method.calling_convention != 5 || ins.op != 0x28 || ins.tail ||
            ins.constraint || target.specialization || target.signature.instance ||
            target.signature.result != integer || target.id != method.parameter_count ||
            target.id > target.signature.parameters.size()) {
            reject("invalid vararg call site");
        }
        check_extension(ins, target);
        const auto& body = lookup(plan_.methods, target.method);
        if (body.method != &method || body.owner != lookup(module_.owners, target.method) ||
            body.signature.instance || body.signature.result != integer ||
            body.signature.parameters.size() != target.id ||
            !std::equal(body.signature.parameters.begin(), body.signature.parameters.end(),
                        target.signature.parameters.begin())) {
            reject("invalid vararg target");
        }
    }

    void check_closed_finalizer(Type owner) const {
        const auto& sig = function_.signature;
        const auto& binding = lookup(plan_.methods, owner.token);
        if (method_.name != "Finalize" || method_.calling_convention != 0x20 || method_.impl_flags ||
            (method_.flags & 0x557u) != 0x44u || !method_.rva || method_.parameter_count ||
            sig.result != Type{} || !sig.parameters.empty() || !function_.method_arguments.empty() ||
            !function_.storage.empty() || lookup(module_.owners, method_.token) != function_.owner ||
            &definition(method_.token) != &method_ || !indirect::equal(sig, module_.signature(method_.token)) ||
            function_.locals != closed_locals(module_, method_, {}, function_.declaring_arguments) ||
            lookup(plan_.finalizers, owner.token) != owner.token ||
            binding.method != &method_ || binding.owner_instance != function_.owner_instance ||
            binding.declaring_arguments != function_.declaring_arguments)
            reject("invalid closed finalizer binding");
    }

    static bool base_finalizer(const Call& target) {
        return target.builtin == Builtin::ObjectFinalize ||
               (target.builtin == Builtin::AssemblyContext && target.id == context_finalizer);
    }

    // The builder, machine and suspension site must belong to the same instance.
    Slot machine_address(Type machine) {
        const auto value = take(value_address(machine));
        if (!value.origin || value.origin > declared_.size() || value.access != Access::Writable ||
            value.machine_field || (!value.current_this && !value.slot_address)) reject("missing machine origin");
        const auto storage = declared_[value.origin - 1];
        if (value.current_this) {
            if (value.origin != 1 || storage != value.type || closed_async::owner(function_) != machine.token ||
                method_.token != async_move_next(module_, machine.token)) reject("invalid machine receiver");
        } else if (storage != machine || value.origin <= arguments_) {
            reject("invalid machine variable");
        }
        return value;
    }

    void async_transition(const Instruction& ins, const Call& target) {
        const bool start = target.id == static_cast<uint32_t>(AsyncOp::Start);
        const auto& args = target.signature.parameters;
        if (ins.op != 0x28 || ins.tail || ins.constraint || !target.signature.instance ||
            target.signature.result != Type{} || target.owner.kind != Kind::AsyncBuilder ||
            (target.owner.token > 6 && !async_scalar(target.owner)) ||
            args.size() != (start ? 1u : 2u) || args.back().kind != Kind::AsyncMachineAddress) {
            reject("invalid async transition");
        }
        const auto machine = args.back().token;
        if (target.owner != async_machine_builder(module_, machine)) reject("mismatched async builder");
        const auto move = async_move_next(module_, machine);
        const auto key = closed_async::body(machine, move);
        if (!move || lookup(module_.owners, move) != closed_async::definition(machine) ||
            lookup(plan_.async_targets, machine) != key) reject("missing async target");
        const auto& body = lookup(plan_.methods, key);
        if (body.method != &definition(move) || closed_async::owner(body) != machine || !body.signature.instance ||
            body.signature.result != Type{} || !body.signature.parameters.empty()) reject("invalid async target");
        const auto source = machine_address({Kind::AsyncMachine, machine});
        if (start) {
            if (method_.token != async_machine_kickoff(module_, machine) || source.current_this ||
                function_.signature.result != async_builder_result(target.owner)) {
                reject("builder Start requires local machine");
            }
        } else {
            const Type field{args.front().kind == Kind::ConfiguredAwaiterAddress
                ? Kind::ConfiguredAwaiter : Kind::TaskAwaiter, args.front().token};
            if (!source.current_this || method_.token != move || !machine_awaiter(field) ||
                !async_machine_has_awaiter(module_, machine, field) ||
                args.front() != value_address(field)) reject("invalid suspension site");
            const auto awaiter = take(args.front());
            if (!awaiter.origin || awaiter.access != Access::Writable ||
                (!awaiter.slot_address && (!awaiter.machine_field || awaiter.origin != source.origin))) {
                reject("missing awaiter address");
            }
        }
        const auto builder = take(value_address(target.owner));
        if (builder.access != Access::Writable || !builder.machine_field || builder.origin != source.origin) {
            reject("builder does not belong to machine");
        }
    }

    // A sealed graph authenticates its source MemberRef. Verify the use at
    // each original IL position too, even if the plan cached the binding.
    void linked_operand(const Instruction& ins, uint32_t opcode, uint32_t original = 0,
                        uint32_t constraint = 0, bool projected_variable = false) const {
        if (ins.op != opcode || ins.constraint != constraint || ins.tail || ins.implementation ||
            ins.is_volatile || ins.alignment || ins.read_only ||
            ins.il > method_.il_size || method_.il_size - ins.il < 5 || !ins.operand) {
            reject("invalid linked instruction");
        }
        const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
        size_t at = method_.il_offset + ins.il;
        if (constraint) {
            const bool variable = opcode == 0x6f && original >> 24 == 10 &&
                ((linked_ && linked_->comparison_guard()) ||
                 (projected_variable && !linked_ && ins.operand >> 24 == 0xfd));
            const bool comparer = opcode == 0x6f && linked_ && linked_->time_comparer() &&
                (original >> 24 == 10 || original >> 24 == 6);
            const bool concrete = !linked_ && opcode == 0x6f && original >> 24 == 10 &&
                                  ins.operand >> 24 == 0xfd && constraint >> 24 == 1;
            if ((!concrete && ((!variable && !comparer && opcode != 0x28) || constraint >> 24 != 27)) ||
                (!comparer && original >> 24 != 43 && original >> 24 != 10) ||
                method_.il_size - ins.il < 11 || reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x16 ||
                reader.read32(at + 2) != constraint)
                reject("linked prefix does not match source IL");
            at += 6;
        }
        if (opcode == 0xfe15 || opcode == 0xfe07 ||
            (opcode == 0xfe06 && linked_ && (linked_->flush_worker() || linked_->apm_worker()))) {
            if (method_.il_size - ins.il < 6 || reader.read8(at++) != 0xfe)
                reject("invalid linked extended opcode");
            opcode &= 0xffu;
        }
        if (reader.read8(at) != opcode || reader.read32(at + 1) != (original ? original : ins.operand)) {
            reject("linked instruction does not match source IL");
        }
    }

    static bool linked_only(Type type) {
        return type.kind == Kind::LinkedU64Address || type.kind == Kind::LinkedU32Span ||
               type.kind == Kind::LinkedU32SpanAddress || type.kind == Kind::LinkedU32Reference ||
               type.kind == Kind::LinkedI32Array;
    }

    static bool linked_borrow(Type type) {
        return type == Type{Kind::ByteSegmentAddress} ||
               type.kind == Kind::CharAddress || type.kind == Kind::RuneAddress || type.kind == Kind::DecimalAddress ||
               type == Type{Kind::JsonReaderAddress} || type == Type{Kind::JsonTextAddress} ||
               type == Type{Kind::DateTimeAddress} || type == Type{Kind::DateTimeOffsetAddress} ||
               type == Type{Kind::TimeSpanAddress} ||
               type == Type{Kind::DateOnlyAddress} || type == Type{Kind::TimeOnlyAddress} ||
               type == linked_tuple_address(12) || type == linked_tuple_address(13) ||
               type == Type{Kind::ValueTupleAddress, 2} || type == linked_i8_pair_address ||
               type == linked_int128_address ||
               type == Type{Kind::JsonStateAddress} || type == Type{Kind::JsonReadSettingsAddress} ||
               type.kind == Kind::LinkedU64Address ||
               type.kind == Kind::LinkedU32SpanAddress;
    }

    static bool by_value(const Signature& sig) {
        const auto address = [](Type type) {
            return managed(type) || linked_only(type) || type.kind == Kind::DecimalAddress ||
                   type.kind == Kind::FieldHandle;
        };
        return !sig.instance && !address(sig.result) &&
               std::none_of(sig.parameters.begin(), sig.parameters.end(), address);
    }

    static bool writes_u64(const Signature& sig) {
        return !sig.instance && sig.result == Type{Kind::I64} && !sig.parameters.empty() &&
               sig.parameters.back() == Type{Kind::LinkedU64Address};
    }

    static bool borrows_i4(const Signature& sig, const LinkedFunction* target) {
        return std::any_of(sig.parameters.begin(), sig.parameters.end(),
                           target && integer_closure(*target) ? linked_integer_parameter : linked_numeric_address);
    }

    static bool valid_i4_borrows(const LinkedFunction& body) {
        if (!body.arguments.empty()) return integer_closure(body) && valid_linked_closure(body);
        const auto& fn = body.function;
        const auto& slots = body.slots;
        LinkedSignature expected;
        return body.bindings && body.module && fn.method && fn.origin == &body.module->image &&
            body.arguments.empty() && body.receiver == Type{} && linked_static_body(*fn.method) &&
            linked_integer_definition(*body.module, *fn.method, expected) &&
            indirect::equal(expected.signature, fn.signature) && indirect::equal(fn.signature, slots.signature) &&
            expected.result == slots.result && expected.parameters == slots.parameters &&
            expected.readonly_parameters == slots.readonly_parameters && expected.out_parameters == slots.out_parameters;
    }

    static bool category_slots(const LinkedFunction& body) {
        const auto& slots = body.slots;
        const auto& fn = body.function;
        if (fn.signature.result == integer && slots.result == 0x11) return true;
        // Retain the declaration check when projection replaces an enum
        // result or an enum parameter with a primitive of the same width.
        if (!fn.method || !body.module || fn.origin != &body.module->image || fn.method->calling_convention ||
            fn.method->signature_size <= 3) return false;
        const auto& type = fn.method->type;
        const auto offset = fn.method->signature_offset;
        const bool result = (type == "System.Char" || type == "System.Globalization.CharUnicodeInfo") &&
            fn.origin->bytes.at(offset + 2) == 0x11;
        const bool argument = (type == "System.Char" || type == "System.ThrowHelper") &&
            fn.origin->bytes.at(offset + 3) == 0x11;
        return (result || argument) && linked_core_module(*body.module);
    }

    static bool internal_body(const LinkedFunction& body) {
        const auto& fn = body.function;
        const auto& sig = fn.signature;
        if (body.string_guard() || body.buffer_validator() || body.buffer_exception_helper() || body.copy_validator() ||
            body.range_thrower() || body.round_mode() || body.enum_error() || body.type_from_handle() ||
            body.truncation() || body.sincos_pair() ||
            (fn.method && fn.method->type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
             fn.method->name == "IsKnownConstant") ||
            body.read_minimum_validator() || body.end_of_file_helper()) return true;
        if (body.receiver != Type{} || !by_value(sig) || body.slots.result == 0x10 ||
            sig.result == Type{Kind::Int128Bits} ||
            (fn.method && fn.method->type == "System.Math" && fn.method->name == "DivRem" &&
             body.module && linked_core_module(*body.module) &&
             (sig.result.kind == Kind::ValueTuple || sig.result == Type{Kind::IntPair, linked_i8_pair})) ||
            category_slots(body) ||
            body.slots.result == 0x15 || std::any_of(fn.locals.begin(), fn.locals.end(), linked_only) ||
            std::find(body.slots.parameters.begin(), body.slots.parameters.end(), 0x10) !=
                body.slots.parameters.end()) return true;
        // Recheck the original method even if its projected signature was
        // replaced by an ordinary, by-value signature.
        return fn.method && body.module && fn.origin == &body.module->image && linked_core_module(*body.module) &&
            (fn.method->type == "System.String" || fn.method->type == "System.Text.StringBuilder" ||
             fn.method->type == "System.Int128" || fn.method->type == "System.UInt128" ||
             linked_core_candidate(*fn.method, 0) ||
             linked_char_numeric_tag(fn.method->type, fn.method->name) ||
             fn.method->type == "System.Text.Rune" ||
             (sig.result.kind == Kind::Exception && fn.method->type == "System.ThrowHelper") ||
             (fn.method->type == "System.Char" && fn.method->name == "ConvertToUtf32") ||
             ((fn.method->type == "System.Char" || fn.method->type == "System.Globalization.CharUnicodeInfo") &&
              !fn.method->calling_convention && fn.method->parameter_count == 2 && fn.method->signature_size == 5 &&
              fn.origin->bytes.at(fn.method->signature_offset + 3) == 0x0e) ||
             (fn.method->calling_convention == 0x10 && !sig.parameters.empty() &&
              (sig.parameters.front() == Type{Kind::Decimal} ||
               fn.method->type == "System.ArgumentOutOfRangeException")));
    }

    bool linked_definition() const {
        const auto& sig = function_.signature;
        const auto& slots = linked_->slots;
        if (linked_->sync_factory() || linked_->stream_receiver() || linked_->task_helper() ||
            linked_->flush_worker() || linked_->apm_worker() || linked_->buffer_validator() ||
            linked_->buffer_exception_helper() || linked_->copy_validator() ||
            linked_->read_minimum_validator() || linked_->end_of_file_helper())
            return valid_linked_internal(*linked_);
        if (linked_->utf8_parser() || linked_->utf8_helper() || linked_->utf8_formats() ||
            linked_->json_parse_integer() || linked_->exception_initializer() || linked_->json_receiver() ||
            linked_->json_span_empty() || linked_->json_error_helper() || linked_->json_string_test())
            return valid_linked_internal(*linked_);
        if (linked_->current_thread() || linked_->current_thread(true) || linked_->thread_state_frame()) {
            if (!valid_linked_internal(*linked_)) return false;
            // The current Thread initialization branch and IsAlive's state
            // mask must be exactly the ones decoded from CoreLib.
            Function original;
            original.method = &method_;
            original.owner = function_.owner;
            decode(module_, original);
            return original.code.size() == function_.code.size() &&
                std::equal(original.code.begin(), original.code.end(), function_.code.begin(),
                    [](const Instruction& a, const Instruction& b) {
                        return a.il == b.il && a.op == b.op && a.operand == b.operand && a.target == b.target &&
                            a.targets == b.targets && a.wide == b.wide && a.constraint == b.constraint &&
                            a.implementation == b.implementation && a.read_only == b.read_only &&
                            a.is_volatile == b.is_volatile && a.alignment == b.alignment && a.tail == b.tail;
                    });
        }
        if (linked_->thread_schedule()) {
            if (!valid_linked_internal(*linked_)) return false;
            // Authenticate the comparison, guard, arguments and service
            // sites against the complete IL before executing the graph.
            Function original;
            original.method = &method_;
            original.owner = function_.owner;
            decode(module_, original);
            return original.code.size() == function_.code.size() &&
                std::equal(original.code.begin(), original.code.end(), function_.code.begin(),
                    [](const Instruction& a, const Instruction& b) {
                        return a.il == b.il && a.op == b.op && a.operand == b.operand && a.target == b.target &&
                            a.targets == b.targets && a.wide == b.wide && a.constraint == b.constraint &&
                            a.implementation == b.implementation && a.read_only == b.read_only &&
                            a.is_volatile == b.is_volatile && a.alignment == b.alignment && a.tail == b.tail;
                    });
        }
        if (method_.name == ".cctor") return valid_linked_internal(*linked_);
        if (linked_->time_outputs()) return linked_->arguments.empty() && valid_linked_internal(*linked_);
        if ((method_.type == "System.Text.Rune" || linked_->rune_surrogates()) && linked_core_module(module_))
            return linked_->arguments.empty() && valid_linked_internal(*linked_);
        if (borrows_i4(sig, linked_)) return valid_i4_borrows(*linked_) &&
            (!linked_->arguments.empty() || function_.locals == module_.locals(method_));
        if (sig.result.kind == Kind::Exception && method_.type == "System.ThrowHelper" && linked_core_module(module_))
            return linked_->arguments.empty() && valid_linked_internal(*linked_);
        if (sig.result.kind == Kind::Exception || sig.result.kind == Kind::ExceptionDispatch ||
            std::any_of(sig.parameters.begin(), sig.parameters.end(), [](Type t) {
                return t.kind == Kind::Exception || t.kind == Kind::ExceptionDispatch;
            })) {
            LinkedSignature expected;
            const auto range = module_.tables.blob(module_.tables.get(6, method_.token & 0xffffffu, 4));
            const auto* data = module_.image.bytes.data() + range.offset;
            return linked_->arguments.empty() && linked_static_body(method_) && !linked_core_module(module_) &&
                !slots.readonly_parameters && !slots.out_parameters &&
                linked_exception_signature(module_, {data, data + range.size}, expected) &&
                indirect::equal(expected.signature, sig) && indirect::equal(slots.signature, sig) &&
                expected.result == slots.result && expected.parameters == slots.parameters;
        }
        if (slots.readonly_parameters || slots.out_parameters) return false;
        if (linked_->time_comparer() || linked_->trim_helper()) return valid_linked_internal(*linked_);
        if (linked_->round_mode() || linked_->enum_error() || linked_->type_from_handle() ||
            linked_->monitor() || linked_->time_call() || linked_->calendar_receiver() || linked_thread_receiver(*linked_) ||
            category_slots(*linked_) ||
            (method_.type == "System.ArgumentOutOfRangeException" && linked_core_module(module_) &&
             method_.calling_convention == 0x10) ||
            (method_.type == "System.DateTime" && method_.name == "CreateUnchecked" && linked_core_module(module_)))
            return linked_->arguments.empty() && valid_linked_internal(*linked_);
        if ((method_.type == "System.Int128" || method_.type == "System.UInt128") && linked_core_module(module_))
            return valid_linked_internal(*linked_);
        if ((sig.result.kind == Kind::Decimal) != (slots.result == 0x11)) return false;
        for (size_t i = 0; i < sig.parameters.size(); ++i) {
            const auto kind = sig.parameters[i].kind;
            if ((kind == Kind::Decimal || linked_wrapped_float(kind)) != (slots.parameters[i] == 0x11)) return false;
            if (linked_wrapped_float(kind) && !valid_linked_internal(*linked_)) return false;
        }
        if (linked_->borrowed_span_receiver() || linked_->list_receiver()) return valid_linked_internal(*linked_);
        if (!linked_->arguments.empty()) return valid_linked_closure(*linked_);
        if (internal_body(*linked_)) return valid_linked_internal(*linked_);
        return linked_static_body(method_);
    }

    static bool valid_value_ctor(const LinkedFunction& body) {
        if (body.borrow) return valid_span_ctor(body);
        if (body.sync_initializer() || body.apm_worker() || body.time_receiver() || body.time_tuple_ctor() ||
            body.exception_initializer() || body.string_handle_ctor() || body.thread_handle_ctor()) {
            return linked_value_ctor(body) &&
                std::all_of(body.function.code.begin(), body.function.code.end(), [&](const Instruction& ins) {
                    return linked_constructor_instruction(ins, body);
                });
        }
        const auto& sig = body.function.signature;
        const auto& slots = body.slots;
        return (body.receiver == Type{Kind::DecimalAddress} || body.json_ctor() || body.reader_ctor() || body.rune_ctor()) &&
               sig.instance && sig.result == Type{} && slots.result == 1 &&
               indirect::equal(sig, slots.signature) && linked_value_ctor(body) &&
               std::all_of(body.function.code.begin(), body.function.code.end(), [&](const Instruction& ins) {
                   return linked_constructor_instruction(ins, body);
               });
    }

    static bool linked_static_data(const Slot& slot) {
        return slot.lifetime == Lifetime::External && slot.access == Access::ReadOnly &&
               !slot.origin && !slot.current_this && !slot.slot_address;
    }

    // An application span returns a borrow of its receiver's backing store.
    // Keep it distinct from the static data referenced by Decimal helpers.
    Slot linked_span_slot(Type type) const {
        if (linked_->borrowed_element_ctor() && type == Type{Kind::LinkedU32Reference})
            return {type, Lifetime::Frame, Access::ReadOnly, false, 2};
        if ((linked_->borrowed_span_slice() &&
             (type == Type{Kind::LinkedU32Reference} || type == Type{Kind::LinkedU32Span})) ||
            (type == Type{Kind::LinkedU32Reference} && linked_->borrowed_span_item()) ||
            (type == linked_char_reference && linked_->string_data_reader()))
            return {type, Lifetime::Frame, Access::ReadOnly, false, 1};
        return {type, Lifetime::External, Access::ReadOnly};
    }

    bool linked_span_source(const Slot& slot) const {
        const auto expected = linked_span_slot(slot.type);
        return slot.lifetime == expected.lifetime && slot.origin == expected.origin &&
               slot.access == Access::ReadOnly && !slot.current_this && !slot.slot_address;
    }

    void linked_address(const Instruction& ins, bool arg, size_t position) {
        const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
        const auto at = method_.il_offset + ins.il;
        const bool wide = ins.op > 0xff;
        if (ins.il > method_.il_size || method_.il_size - ins.il < (wide ? 4u : 2u) ||
            (wide ? (reader.read8(at) != 0xfe || reader.read8(at + 1) != (ins.op & 0xffu) ||
                     reader.read16(at + 2) != ins.operand)
                  : (reader.read8(at) != ins.op || reader.read8(at + 1) != ins.operand))) {
            reject("linked variable address does not match source IL");
        }
        const auto type = declared_[position];
        if (!arg && !position && linked_->current_thread(true) && ins.op == 0x12 &&
            type == Type{Kind::SyncPrimitive, sync_primitive::ActiveThread} && state_.variables.at(0).type == type) {
            push({{Kind::ReferenceAddress, function_.owner}, Lifetime::Frame, Access::Writable, false, 1});
            state_.stack.back().slot_address = true;
        } else if (arg && position == 1 && type == integer && linked_->trim_char_entry() &&
            state_.variables.at(position).type == type && valid_linked_internal(*linked_)) {
            push({{Kind::CharAddress}, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (arg && linked_->token_argument(static_cast<uint32_t>(position)) && type == Type{Kind::CancelToken}) {
            push({{Kind::CancelAddress}, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (linked_->async_memory() && valid_linked_internal(*linked_) &&
                   ((arg && position == 1 && type == function_.signature.parameters.front()) ||
                    (!arg && position == arguments_ && type == Type{Kind::ByteSegment}) ||
                    (!arg && position == arguments_ + 1 && type == Type{Kind::ValueTaskInt, 1}))) {
            push({value_address(type), Lifetime::Frame, arg ? Access::ReadOnly : Access::Writable,
                  false, position + 1});
        } else if (!arg && linked_->apm_worker() && valid_linked_internal(*linked_)) {
            if (type == stream_apm_slot::params) {
                push({stream_apm_slot::params_addr, Lifetime::Frame, Access::Writable, false, position + 1});
            } else if (type == stream_apm_slot::void_result) {
                push({stream_apm_slot::void_addr, Lifetime::Frame, Access::Writable, false, position + 1});
            } else if (type == Type{Kind::CancelToken}) {
                push({{Kind::CancelAddress}, Lifetime::Frame, Access::Writable, false, position + 1});
            } else if (type == Type{Kind::TaskAwaiter, 1}) {
                push({{Kind::TaskAwaiterAddress, 1}, Lifetime::Frame, Access::Writable, false, position + 1});
            } else if (linked_->apm_sync() && type == integer &&
                       position == arguments_ + (linked_->apm_begin() ? 2u : 1u)) {
                push({boolean_address, Lifetime::Frame, Access::Writable, false, position + 1});
            } else {
                reject("invalid synchronized APM local address");
            }
        } else if (!arg && linked_->sync_stream_receiver() && position == arguments_ + 1 &&
                   type == integer && valid_linked_internal(*linked_)) {
            push({boolean_address, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (!arg && linked_->task_helper() && position == arguments_ &&
                   (type == Type{Kind::CancelToken} || type == integer)) {
            push({{type.kind == Kind::CancelToken ? Kind::CancelAddress : Kind::ByRef},
                  Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (arg && !position && linked_->exponent_argument() && type == Type{linked_->exponent_kind()} &&
            state_.variables.front().type == type && valid_linked_internal(*linked_)) {
            push({linked_->exponent_address(), Lifetime::Frame, Access::ReadOnly, false, 1});
        } else if (!arg && linked_->sincos_pair() && floating(type) && valid_linked_internal(*linked_)) {
            push({wide_address(type), Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (arg && !position && linked_->truncation() && valid_linked_internal(*linked_)) {
            push({{Kind::NativeAddress, linked_->slots.result}, Lifetime::Frame, Access::Writable, false, 1});
        } else if (arg && !position && linked_->type_from_handle() && valid_linked_internal(*linked_)) {
            push({{Kind::ReadOnlyObjectAddress}, Lifetime::Frame, Access::ReadOnly, false, 1});
        } else if ((linked_->stream_span_argument() || linked_->stream_snapshot()) && byte_span(type) &&
            valid_linked_internal(*linked_)) {
            const auto& slot = state_.variables.at(position);
            if (slot.type != type || slot.lifetime != Lifetime::Frame || slot.origin != (arg ? 2u : 1u) ||
                (arg ? position != 1 : linked_->stream_writer() || slot.access != Access::ReadOnly))
                reject("uninitialized stream span");
            push({span_address(type), Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (arg && !position && type == text && linked_->string_pool_call() && ins.il == 11 &&
                   valid_linked_internal(*linked_)) {
            push({linked_string_slot, Lifetime::Frame, Access::Writable, false, 1});
        } else if (arg && linked_->monitor_object_slot(position) && type == root_object && valid_linked_internal(*linked_)) {
            push({{Kind::ReadOnlyObjectAddress}, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (arg && ((linked_->rune_value_source() && !position) ||
                          (linked_->rune_instance_compare() && position == 1) ||
                          (linked_->rune_writer() && position == 1)) && valid_linked_internal(*linked_) &&
                   type == Type{position && linked_->rune_writer() ? linked_->rune_span_kind() : Kind::Rune}) {
            const auto address = position && linked_->rune_writer() ? span_address(type) : Type{Kind::RuneAddress};
            push({address, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (!arg && linked_->rune_last_utf8() && valid_linked_internal(*linked_) &&
                   position == arguments_ + 3 && type == Type{Kind::Rune}) {
            push({{Kind::RuneAddress}, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (!arg && linked_->rune_last_utf8() && valid_linked_internal(*linked_) &&
                   position == arguments_ + 4 && type == integer && !native_slot(position)) {
            push({{Kind::ByRef}, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (!arg && linked_->rune_encoder() && position == 2 && type == integer &&
                   linked_->slots.result == 8 && !native_slot(position) && valid_linked_internal(*linked_)) {
            push({{Kind::ByRef}, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (!arg && position == arguments_ + ins.operand && type == integer && !native_slot(position) &&
                   ((linked_->date_shift() && ins.operand < 3) ||
                    (linked_->clock_copy() && ins.operand >= 1 && ins.operand <= 4)) &&
                   valid_linked_internal(*linked_)) {
            // Only signed component locals may be out destinations. The first
            // clock local is the private receiver for the four-output overload.
            push({{Kind::ByRef}, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (linked_->reader_escape() && position == (arg ? 1u : arguments_) &&
                   type == Type{Kind::ReadOnlyByteSpan} && valid_linked_internal(*linked_)) {
            const auto& source = state_.variables.at(position);
            if (source.type != type || source.origin != (arg ? 2u : 1u) || source.json_slice != JsonSlice::Whole ||
                source.access != Access::ReadOnly ||
                source.lifetime != Lifetime::Frame || source.slot_address || source.current_this)
                reject("invalid escaped text source");
            push({{Kind::ByteSpanAddress}, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (arg && (linked_->utf8_parser() || linked_->json_parse_integer()) &&
                   position == (linked_->json_parse_integer() ? 1u : 0u) &&
                   type == Type{Kind::ReadOnlyByteSpan} && state_.variables.at(position).type == type &&
                   valid_linked_internal(*linked_)) {
            push({{Kind::ByteSpanAddress}, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (!arg && (linked_->reader_integer() || linked_->json_parse_integer()) &&
                   position == arguments_ && !native_slot(position) && valid_linked_internal(*linked_)) {
            const auto tag = linked_->reader_integer() ? linked_->reader_integer() : linked_->json_parse_integer();
            if (type != linked_integer_text::local(tag) || (tag >= 10 && wide_element(position) != tag))
                reject("invalid JSON integer local");
            push({linked_integer_text::output(tag), Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (arg && !position && linked_->rune_decoder() && type == Type{linked_->rune_span_kind()} &&
                   state_.variables.front().type == type && valid_linked_internal(*linked_)) {
            push({span_address(type), Lifetime::Frame, Access::ReadOnly, false, 1});
        } else if (arg && !position && !native_slot(position) && linked_->comparison_guard() &&
                   valid_linked_internal(*linked_)) {
            const auto tag = linked_->slots.parameters.front();
            if (type != Type{tag >= 10 ? Kind::I64 : Kind::I32}) reject("invalid comparison argument");
            push({linked_integer_text::output(tag), Lifetime::Frame, Access::ReadOnly, false, 1});
        } else if (!arg && integer_closure(*linked_) && !linked_core_module(module_)) {
            const auto address = linked_integer_closure_address(linked_->arguments);
            const Type expected = tagged_reference(address) ? Type{address.kind == Kind::ByRef ? Kind::I32 : Kind::I64}
                                                            : Type{Kind::I32, address.token};
            if (type != expected || (tagged_reference(address) && storage_tags_.at(position) != address.token) ||
                (!tagged_reference(address) && native_slot(position))) reject("linked local integer identity");
            push({address, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (type == Type{Kind::I64} && !function_.signature.instance && linked_->arguments.empty() &&
                   !linked_core_module(module_)) {
            // Preserve the declared I8/U8 element across a nested call. Native
            // integers and framework-only UInt64 destinations have other contracts.
            const Type address{Kind::NativeAddress, wide_element(position)};
            if (!linked_wide_address(address)) reject("invalid linked wide slot identity");
            push({address, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (floating(type) && !function_.signature.instance && linked_->arguments.empty() &&
                   !linked_core_module(module_) &&
                   (!arg || linked_->slots.parameters.at(position) == wide_element(position))) {
            push({wide_address(type), Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (type == integer && !native_slot(position) && !function_.signature.instance &&
            !linked_core_module(module_) && linked_->arguments.empty() &&
            (!arg || linked_->slots.parameters.at(position) == 0x08)) {
            push({{Kind::ByRef}, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (type == Type{Kind::Decimal} &&
                   (arg ? !function_.signature.instance || linked_->decimal_receiver()
                        : linked_->arguments.empty() && state_.variables.at(position).type == type &&
                          ((!function_.signature.instance && !linked_core_module(module_)) ||
                           (linked_->decimal_receiver() && valid_linked_internal(*linked_))))) {
            push({{Kind::DecimalAddress}, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (!arg && linked_->offset_tick_local() && position == arguments_ && type == Type{Kind::I64} &&
                   state_.variables.at(position).type == type && valid_linked_internal(*linked_)) {
            push({{Kind::NativeAddress, 10}, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (arg && linked_->local_comparer() && position == 1 &&
                   type == Type{Kind::Struct, local_comparer_owner(linked_->receiver)} &&
                   state_.variables.at(position).type == type && valid_linked_internal(*linked_)) {
            // The receiver is the wrapper's private by-value argument.
            push({{Kind::StructAddress, type.token}, Lifetime::Frame, Access::Writable, false, position + 1});
        } else if (!linked_->local_comparer() &&
                   (arg ? linked_->time_argument(position, type) : linked_->time_temporary(position, type)) &&
                   state_.variables.at(position).type == type && valid_linked_internal(*linked_)) {
            push({value_address(type), Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (type == linked_byte_span && linked_static_data(state_.variables[position])) {
            push({linked_byte_span_address, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (!arg && type.kind == Kind::LinkedU32Span && linked_static_data(state_.variables[position])) {
            push({{Kind::LinkedU32SpanAddress, type.token}, Lifetime::Frame, Access::ReadOnly, false, position + 1});
        } else if (!arg && type == Type{Kind::I64} && linked_core_module(module_) && internal_body(*linked_)) {
            push({{Kind::LinkedU64Address}, Lifetime::Frame, Access::Writable, false, position + 1});
        } else {
            reject("invalid linked variable address");
        }
        state_.stack.back().slot_address = true;
    }

    void linked_exponent_read(Type type) {
        const auto source = take(type);
        const bool direct = linked_->exponent_argument();
        if (type != linked_->exponent_address() || source.native || source.origin != 1 ||
            source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly ||
            source.slot_address != direct || source.current_this == direct ||
            (!direct && !linked_->exponent_reader()))
            reject("invalid exponent argument origin");
    }

    void linked_read(Type type) {
        const auto source = take(type);
        if (source.lifetime != Lifetime::Frame || !source.origin || source.access != Access::ReadOnly)
            reject("invalid borrowed linked reference");
        const auto origin = source.origin - 1;
        if (source.slot_address) {
            const bool decimal = type == Type{Kind::DecimalAddress} && declared_.at(origin) == Type{Kind::Decimal};
            const bool span = type.kind == Kind::LinkedU32SpanAddress &&
                declared_.at(origin) == Type{Kind::LinkedU32Span, type.token} &&
                linked_static_data(state_.variables.at(origin));
            const auto value = declared_.at(origin);
            const bool time = (origin < arguments_ ? linked_->time_argument(origin, value) :
                linked_->time_temporary(origin, value)) && value_address(value) == type &&
                state_.variables.at(origin).type == value;
            const bool rune = type == Type{Kind::RuneAddress} &&
                ((linked_->rune_value_source() && !origin) || (linked_->rune_instance_compare() && origin == 1)) &&
                declared_.at(origin) == Type{Kind::Rune};
            if ((!decimal && !span && !time && !rune) || source.current_this) reject("invalid linked address source");
        } else if (origin >= arguments_ || declared_[origin] != type) {
            reject("invalid readonly linked argument");
        }
    }

    bool linked_out_parameter(size_t i) const {
        if (!linked_ || i >= arguments_) return false;
        // Direction bits number explicit parameters. The receiver occupies
        // frame slot zero but has no Param row or direction bit.
        const size_t first = function_.signature.instance ? 1u : 0u;
        return i >= first && i - first < 32 && (linked_->slots.out_parameters & (uint32_t{1} << (i - first)));
    }

    // The caller's checked parameter keeps its declaration through a
    // forwarding call. An out write initializes the pointee, not the slot.
    bool forwarded_numeric(const Slot& ref, Type expected) const {
        return !linked_ && ref.numeric_argument && !ref.slot_address && !ref.origin &&
               ref.numeric_argument <= arguments_ && declared_.at(ref.numeric_argument - 1) == expected &&
               (ref.lifetime == Lifetime::External ||
                (ref.out_argument == ref.numeric_argument && ref.lifetime == Lifetime::Frame));
    }

    // Only an exact R4/R8 address can cross this edge. A field is already
    // initialized and its store must never credit a local out argument.
    size_t take_float_address(Type expected, bool write, bool initialize) {
        const auto ref = take_declared(expected, initialize);
        if (!linked_float_address(expected) || ref.type != expected || ref.native || ref.current_this ||
            ref.lifetime == Lifetime::None || ref.access == Access::Direct ||
            (write && ref.access != Access::Writable))
            reject("invalid linked floating reference");
        if (forwarded_numeric(ref, expected)) return ref.out_argument;
        const bool exact = !linked_ && ref.address_element == expected.token;
        if (exact && !ref.origin && !ref.out_argument) return 0;
        if (ref.lifetime != Lifetime::Frame || !ref.origin)
            reject("invalid linked floating reference");
        const auto i = ref.origin - 1;
        if (ref.slot_address || exact) {
            if (declared_.at(i) != Type{expected.token == 12 ? Kind::F32 : Kind::F64})
                reject("linked floating storage mismatch");
        } else if (!linked_ || i >= arguments_ || declared_.at(i) != expected ||
                   (!initialize && linked_out_parameter(i) && !state_.variables[i].out_written)) {
            reject("invalid linked floating parameter origin");
        }
        return ref.origin;
    }

    size_t take_integer_address(Type expected, bool write, bool initialize) {
        const bool wide = tagged_reference(expected);
        const auto ref = wide ? take_declared(expected, initialize) : take(expected, initialize);
        if (!linked_integer_parameter(expected) || (!wide && ref.type != expected) || ref.lifetime == Lifetime::None ||
            ref.access == Access::Direct || (write && ref.access != Access::Writable))
            reject("invalid linked integer reference access");
        if (!native_tag(expected.token) && native_tag(ref.address_element))
            reject("linked reference requires fixed-width storage");
        // A local static or delegate target can forward a previously verified
        // integer parameter. No span item, field, or array has this proof.
        if (forwarded_numeric(ref, expected)) return ref.out_argument;
        // Wide addresses on the stack carry the exact element in address_element.
        // take_declared also checks the owning declaration for an uninitialized out slot.
        if (wide && (ref.lifetime != Lifetime::Frame || !ref.origin || (!ref.slot_address && !linked_)))
            reject("invalid linked wide reference origin");
        // A ReadOnlySpan<uint> item also carries a U4 tag. Admit only a
        // frame slot or a previously checked forwarding parameter here.
        if ((expected == linked_u4_address || narrow_integer_reference(expected)) &&
            (ref.lifetime != Lifetime::Frame || (!ref.slot_address && !linked_)))
            reject("invalid linked integer origin");
        if (ref.out_argument) return ref.out_argument;
        if (!ref.origin) {
            if (linked_) reject("missing linked I4 reference origin");
            return 0; // Already initialized caller slot, field or array element.
        }
        const auto i = ref.origin - 1;
        if (linked_ && i < arguments_ && declared_.at(i) == expected) {
            if (ref.slot_address || (!initialize && linked_out_parameter(i) && !state_.variables[i].out_written))
                reject("read from unassigned linked out parameter");
        } else if (wide ? (!ref.slot_address || declared_.at(i) != Type{expected.kind == Kind::ByRef ? Kind::I32 : Kind::I64} ||
                           storage_tags_.at(i) != expected.token)
                        : (declared_.at(i) != Type{Kind::I32, expected.token} || native_slot(i))) {
            reject("linked reference requires matching integer storage");
        }
        return ref.origin;
    }

    void assign_integer_origin(size_t origin) {
        if (!origin) return;
        auto& slot = state_.variables.at(origin - 1);
        if (linked_out_parameter(origin - 1) || parameters_.output(origin - 1)) slot.out_written = true;
        else if (floating(declared_[origin - 1])) slot = {declared_[origin - 1]};
        else if (declared_[origin - 1] == Type{Kind::I64}) slot = {{Kind::I64}};
        else if (declared_[origin - 1] == integer || integral_local(declared_[origin - 1]))
            slot = {integer};
    }

    void apply_linked_signature(const Signature& sig, const LinkedFunction* target) {
        if (target && target->utf8_parser()) {
            if (linked_ || !valid_linked_internal(*target) || target->function.method->name != "TryParse" ||
                !indirect::equal(sig, target->function.signature)) reject("invalid UTF-8 parser root");
            take(integer);
            const auto consumed = take_integer_address({Kind::ByRef}, true, true);
            const auto value = take_integer_address(sig.parameters.at(1), true, true);
            take({Kind::ReadOnlyByteSpan});
            assign_integer_origin(value);
            assign_integer_origin(consumed);
            push({integer});
            return;
        }
        if (target && target->function.method && target->function.method->type == "System.Text.Rune" &&
            target->module && linked_core_module(*target->module)) {
            if (target->rune_ctor() || !valid_linked_internal(*target) ||
                !indirect::equal(sig, target->function.signature)) reject("invalid Rune call");
            size_t written = 0;
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                if (it->kind == Kind::RuneAddress) {
                    if (linked_) reject("unexpected forwarded Rune receiver");
                    value_receiver({Kind::Rune}, true);
                } else if (it->kind == Kind::ByRef) {
                    if (linked_ || (!target->rune_decoder() && !target->rune_encoder()))
                        reject("invalid Rune count output");
                    written = take_integer_address(*it, true, true);
                } else if (it->kind == Kind::CharSpan || it->kind == Kind::ByteSpan) {
                    if (linked_ || !target->rune_encoder() || target->rune_writer() ||
                        target->rune_span_kind() != it->kind || take(*it).access == Access::ReadOnly)
                        reject("invalid Rune destination");
                } else if (*it == root_object && !state_.stack.empty() &&
                           state_.stack.back().type == Type{Kind::BoxedDecimal}) {
                    pop();
                } else take(*it);
            }
            if (sig.instance) value_receiver({Kind::Rune}, false);
            if (written) assign_integer_origin(written);
            push({sig.result});
            return;
        }
        if (target && target->decimal_receiver()) {
            if (!valid_linked_internal(*target) || !indirect::equal(sig, target->function.signature))
                reject("invalid Decimal method");
            if (!sig.parameters.empty()) {
                const auto parameter = sig.parameters.front();
                if (parameter == root_object && !state_.stack.empty() &&
                    state_.stack.back().type == Type{Kind::BoxedDecimal}) pop();
                else take(parameter);
            }
            const auto receiver = state_.stack.empty() ? Type{} : state_.stack.back().type;
            if (receiver.kind == Kind::DecimalAddress && receiver.token) {
                if (!decimal_borrow(take(receiver))) reject("invalid Decimal borrow");
                push({sig.result});
                return;
            }
            if (!decimal_slot(take({Kind::DecimalAddress}), state_))
                reject("invalid Decimal receiver source");
            push({sig.result});
            return;
        }
        if (writes_u64(sig)) {
            if (linked_ || !target || target->slots.result != 11 || !valid_linked_internal(*target) ||
                !indirect::equal(sig, target->function.signature))
                reject("invalid linked UInt64 output contract");
            const Type reference{Kind::NativeAddress, static_cast<uint8_t>(metadata::ElementType::U8)};
            const auto dest = take_declared(reference, true);
            // ldloca and ldarga name this frame's storage. A forwarded ref/out
            // retains its exact element and borrows the caller's live cell.
            const bool direct = dest.slot_address && dest.origin && dest.lifetime == Lifetime::Frame &&
                                declared_.at(dest.origin - 1) == Type{Kind::I64};
            const bool forwarded = !dest.slot_address && !dest.origin && dest.address_element == reference.token &&
                (dest.lifetime == Lifetime::External ||
                 ((dest.out_argument || dest.array_u64) && dest.lifetime == Lifetime::Frame));
            if (dest.access != Access::Writable || (!direct && !forwarded))
                reject("expected writable UInt64 slot");
            for (auto it = sig.parameters.rbegin() + 1; it != sig.parameters.rend(); ++it)
                take(*it);
            assign_pointee(dest, {Kind::I64});
            push({sig.result});
            return;
        }
        const bool borrow = borrows_i4(sig, target);
        const bool exception = target && (sig.result.kind == Kind::Exception ||
            std::any_of(sig.parameters.begin(), sig.parameters.end(),
                        [](Type t) { return t.kind == Kind::Exception; }));
        if (!borrow && !exception) return apply_signature(sig);
        // The definition, including its Param attributes, is immutable
        // throughout one verifier run. Revisited edges still check every argument.
        if (borrow && (!target || sig.parameters.size() > 32 ||
            (checked_i4_.insert(target).second && !valid_i4_borrows(*target))))
            reject("invalid linked I4 parameter contract");
        // An earlier argument may alias an out parameter. Check every
        // input against the pre-call state, then publish normal writes.
        std::array<size_t, 32> assignments;
        size_t count = 0;
        for (size_t n = sig.parameters.size(); n;) {
            const size_t i = --n;
            const auto type = sig.parameters[i];
            if (type.kind == Kind::Exception) {
                // Never resolve a MethodDef's TypeRef RID in the caller's module.
                take(exception_element());
                continue;
            }
            if (!linked_integer_parameter(type) && !linked_float_address(type)) {
                take(type == Type{Kind::I32, 2} ? integer : type);
                continue;
            }
            const uint32_t mask = uint32_t{1} << i;
            const bool out = target->slots.out_parameters & mask;
            const bool write = !(target->slots.readonly_parameters & mask);
            const auto origin = linked_float_address(type) ? take_float_address(type, write, out) :
                                                             take_integer_address(type, write, out);
            if (out) assignments[count++] = origin;
        }
        for (size_t i = 0; i < count; ++i) assign_integer_origin(assignments[i]);
        if (sig.result.kind == Kind::Exception) push({exception_element()});
        else if (sig.result.kind != Kind::Void) push({sig.result});
    }

    // An out reference denotes either a local or an ancestor's live slot.
    // A normal return from a verified forwarding call also proves assignment.
    void linked_write() {
        const auto dest = take({Kind::LinkedU64Address}, true);
        if (!dest.origin || dest.current_this || dest.lifetime != Lifetime::Frame ||
            dest.access != Access::Writable) reject("invalid linked out destination");
        const auto origin = dest.origin - 1;
        auto& variable = state_.variables.at(origin);
        if (dest.slot_address && origin >= arguments_ && declared_[origin] == Type{Kind::I64}) {
            variable = {{Kind::I64}};
        } else if (!dest.slot_address && origin < arguments_ && declared_[origin] == dest.type) {
            variable.out_written = true;
        } else {
            reject("invalid linked out reference origin");
        }
    }

    void linked_record_self() {
        const auto dest = pop(Use::ConstructorReceiver);
        if (dest.type != linked_->receiver || !dest.current_this || dest.origin != 1 ||
            dest.lifetime != Lifetime::Frame || dest.access != Access::Writable ||
            !dest.uninitialized_this || !state_.needs_ctor)
            reject("invalid linked record destination");
    }

    void linked_new_value(const Instruction& ins, const LinkedEdge& binding) {
        const auto* target = binding.target;
        const bool forward = ins.op == 0x28 && linked_->time_ctor() && target && target->time_ctor();
        linked_operand(ins, forward ? 0x28 : 0x73);
        const auto& sig = binding.signature;
        if (linked_->string_pool_call()) {
            if (!target || !target->string_handle_ctor() || !valid_value_ctor(*target) ||
                !valid_linked_internal_call(*linked_, ins, binding)) reject("invalid string handle creation");
            auto slot = take(linked_string_slot);
            if (slot.type != linked_string_slot || slot.lifetime != Lifetime::Frame || slot.origin != 1 ||
                slot.access != Access::Writable || !slot.slot_address || slot.current_this)
                reject("invalid string handle source");
            slot.type = sig.result;
            slot.access = Access::ReadOnly;
            push(slot);
            return;
        }
        if (target && (target->time_receiver() || target->time_tuple_ctor())) {
            const auto value = target->time_tuple_ctor() ? function_.signature.result :
                forward ? Type{} : Type{target->time_kind()};
            if (!linked_time_constructor(*linked_, ins, *target) || !valid_value_ctor(*target) ||
                binding.service || binding.exception || binding.field != LinkedField::None || sig.instance ||
                sig.result != value || sig.parameters != target->function.signature.parameters)
                reject("invalid linked record constructor");
            apply_signature(sig);
            if (forward) {
                linked_record_self();
                state_.needs_ctor = false;
            }
            return;
        }
        if (linked_->borrowed_span_slice()) {
            if (!target || target->module != &module_ || target->borrow != linked_->borrow ||
                !valid_span_ctor(*target) || linked_span_ctor(*linked_, ins.operand) != target->function.method ||
                target->function.owner != function_.owner || binding.service || binding.exception ||
                binding.field != LinkedField::None || sig.instance || sig.result != Type{Kind::LinkedU32Span} ||
                sig.parameters != target->function.signature.parameters)
                reject("invalid linked span construction");
            take(integer);
            if (!linked_span_source(take({Kind::LinkedU32Reference}))) reject("invalid slice reference origin");
            push(linked_span_slot(sig.result));
            return;
        }
        if (!target || target->module != &module_ || target->function.origin != &module_.image ||
            target->function.method != &definition(ins.operand) || target->function.owner != function_.owner ||
            lookup(module_.owners, ins.operand) != function_.owner || !valid_value_ctor(*target) ||
            binding.service || binding.field != LinkedField::None || sig.instance ||
            sig.result != Type{target->rune_ctor() ? Kind::Rune : Kind::Decimal} ||
            sig.parameters != target->function.signature.parameters) {
            reject("invalid linked value constructor");
        }
        if (target->rune_ctor() || sig.parameters.size() == 5) {
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it)
                take(*it == Type{Kind::I32, 2} ? integer : *it);
            push({sig.result});
            return;
        }
        if (sig.parameters.size() == 1) {
            take(sig.parameters.front());
            push({sig.result});
            return;
        }
        take(integer);
        const auto source = take({Kind::DecimalAddress});
        if (source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly ||
            !source.slot_address || !source.origin ||
            source.current_this || declared_.at(source.origin - 1) != sig.result) {
            reject("linked constructor requires an initialized value slot");
        }
        push({sig.result});
    }

    // Keep the span constructor receiver uninitialized until both fields are assigned.
    bool span_reference_initialized_ = false;

    // An out store must name this activation's verified parameter, never the
    // constructor receiver or a writable alias of unrelated storage.
    void linked_rune_write() {
        const auto dest = take({Kind::RuneAddress}, true);
        if (!dest.origin || dest.origin > arguments_ || !linked_out_parameter(dest.origin - 1) ||
            dest.slot_address || dest.current_this || dest.lifetime != Lifetime::Frame ||
            dest.access != Access::Writable || declared_.at(dest.origin - 1) != dest.type)
            reject("invalid Rune output address");
        state_.variables.at(dest.origin - 1).out_written = true;
    }

    Slot rune_suffix() {
        const auto span = take({Kind::ReadOnlyByteSpan});
        if (span.lifetime != Lifetime::Frame || span.access != Access::ReadOnly || span.origin != 1 ||
            span.slot_address || span.current_this) reject("invalid UTF-8 suffix");
        return span;
    }

    // The backwards decoder either forwards both outputs, or decodes into
    // two temporaries until the suffix length has been compared.
    void rune_forward_decode() {
        const auto count = take_integer_address({Kind::ByRef}, true, true);
        if (count == 3) {
            linked_rune_write();
        } else {
            const auto dest = take({Kind::RuneAddress}, true);
            if (count != arguments_ + 5 || dest.origin != arguments_ + 4 || !dest.slot_address ||
                dest.lifetime != Lifetime::Frame || dest.access != Access::Writable || dest.current_this ||
                declared_.at(dest.origin - 1) != Type{Kind::Rune}) reject("invalid UTF-8 temporary outputs");
            state_.variables.at(dest.origin - 1) = {{Kind::Rune}};
        }
        rune_suffix();
        assign_integer_origin(count);
        push({integer});
    }

    void initialize_rune() {
        const auto dest = pop(Use::ConstructorReceiver);
        if (!linked_->rune_ctor() || dest.type != Type{Kind::RuneAddress} || !dest.current_this ||
            dest.origin != 1 || dest.lifetime != Lifetime::Frame || dest.access != Access::Writable ||
            !dest.uninitialized_this || !state_.needs_ctor) reject("invalid Rune constructor destination");
        state_.needs_ctor = false;
    }

    void linked_value_access(const Instruction& ins, const LinkedEdge& binding, uint32_t opcode) {
        linked_operand(ins, opcode);
        if (binding.service || binding.signature.instance || !valid_linked_value_edge(*linked_, ins, binding)) {
            reject("invalid linked value access");
        }
        const auto& sig = binding.signature;
        if (binding.field == LinkedField::SynchronizedStream && opcode == 0x7d) {
            const auto inner = take(io_record::stream_type);
            const auto self = pop(Use::ConstructorReceiver);
            if (!linked_->sync_initializer() || method_.type != "System.IO.Stream+SyncStream" ||
                binding.kind != LinkedKind::StoreField || !self.current_this || self.type != linked_->receiver ||
                self.uninitialized_this || state_.needs_ctor || inner.current_this ||
                inner.type != io_record::stream_type || state_.initialized_fields)
                reject("invalid synchronized stream field initialization");
            state_.initialized_fields = 1;
            return;
        }
        if (binding.field == LinkedField::StringHandlePointer) {
            const auto address = take({Kind::NativeAddress, function_.owner});
            const auto self = pop(Use::ConstructorReceiver);
            if (!linked_->string_handle_ctor() || !self.current_this || self.type != linked_->receiver ||
                !self.uninitialized_this || !state_.needs_ctor || self.origin != 1 || self.slot_address ||
                self.lifetime != Lifetime::Frame || self.access != Access::Writable ||
                address.origin != 2 || address.lifetime != Lifetime::Frame || address.slot_address ||
                address.current_this || address.access != Access::Writable)
                reject("invalid string handle field initialization");
            state_.needs_ctor = false;
            return;
        }
        if (binding.field == LinkedField::DecimalStatic) {
            if (opcode == 0x7e) push({sig.result});
            else if (opcode == 0x80) take({Kind::Decimal});
            else reject("invalid linked static value access");
            return;
        }
        if (binding.kind == LinkedKind::FieldToken) {
            const auto handle = ins.op == 0x7f ? linked_byte_handle :
                Type{Kind::FieldHandle, function_.signature.result.token};
            if (sig.result != handle || !sig.parameters.empty() || binding.data.empty())
                reject("invalid linked static field handle");
            push({sig.result, Lifetime::External, Access::ReadOnly});
            return;
        }
        if (binding.kind == LinkedKind::TypeToken || binding.kind == LinkedKind::HandleType) {
            if (binding.kind == LinkedKind::HandleType) {
                const auto source = take({Kind::ReadOnlyObjectAddress});
                if (source.lifetime != Lifetime::Frame || !source.slot_address || source.origin != 1 ||
                    source.access != Access::ReadOnly) reject("invalid type handle source");
            }
            push({sig.result});
            return;
        }
        if (binding.kind == LinkedKind::LittleEndian) {
            push({integer});
            return;
        }
        if (binding.kind == LinkedKind::ByteSpan) {
            take(integer);
            if (!linked_static_data(take(linked_byte_handle))) reject("invalid byte table origin");
            push(linked_span_slot(linked_byte_span));
            return;
        }
        if (binding.kind == LinkedKind::LoadField) {
            if (binding.field == LinkedField::StringEmpty || binding.field == LinkedField::TimeSpanMaximum) {
                const Type result{binding.field == LinkedField::StringEmpty ? Kind::String : Kind::TimeSpan};
                if (sig.result != result || !sig.parameters.empty()) reject("invalid linked static field load");
                push({sig.result});
                return;
            }
            if (sig.parameters.size() != 1) reject("invalid linked field receiver");
            const auto receiver = sig.parameters.front();
            const bool time_field = binding.field == LinkedField::TimeTicks ||
                binding.field == LinkedField::DateNumber || binding.field == LinkedField::ClockTicks;
            if (time_field && opcode == 0x7c) {
                const auto source = take(receiver);
                if (source.slot_address != linked_->time_static() || source.lifetime != Lifetime::Frame ||
                    source.access != Access::ReadOnly || !source.origin ||
                    !linked_integer_address(sig.result) || linked_->time_storage_address(source.origin - 1) != sig.result)
                    reject("invalid linked time field address");
                // Preserve the declaring slot as provenance, without giving
                // integer writes access to the containing value.
                push({sig.result, Lifetime::Frame, Access::ReadOnly, false, source.origin});
                return;
            }
            // ldfld can also consume a value argument or an unboxed local.
            // Only this instance's own checked field accepts that copy.
            if (time_field && opcode == 0x7b && linked_->time_copy_field() &&
                receiver == linked_->receiver && !state_.stack.empty() &&
                state_.stack.back().type == Type{linked_->time_kind()})
                take({linked_->time_kind()});
            else if (binding.field == LinkedField::OffsetMinutes && linked_->time_parameter() &&
                !state_.stack.empty() && state_.stack.back().type == Type{Kind::DateTimeOffset}) {
                // EqualsExact reads the right operand by value and the left through this.
                take({Kind::DateTimeOffset});
            } else if (receiver == linked_offset_date_address) {
                const auto source = take(receiver);
                if (binding.field != LinkedField::OffsetDateData || linked_->time_kind() != Kind::DateTimeOffset ||
                    source.origin != 1 || source.slot_address || source.lifetime != Lifetime::Frame ||
                    source.access != Access::ReadOnly)
                    reject("invalid borrowed offset date");
            } else if (receiver == Type{Kind::DecimalAddress} && method_.name == ".ctor") {
                // The parts constructor reads _flags only after it has
                // initialized every field of its own private destination.
                const auto self = take(receiver);
                if (binding.field != LinkedField::DecimalFlags || function_.signature.parameters.size() != 5 ||
                    state_.needs_ctor || state_.initialized_fields != 7 || !self.current_this || self.origin != 1 ||
                    self.lifetime != Lifetime::Frame || self.access != Access::Writable)
                    reject("invalid Decimal constructor read");
            } else if (binding.field == LinkedField::HalfValue && linked_->exponent_reader())
                linked_exponent_read(receiver);
            else if (linked_borrow(receiver)) linked_read(receiver);
            else take(receiver);
            if (binding.field == LinkedField::OffsetDate) {
                if (receiver != Type{Kind::DateTimeOffsetAddress}) reject("invalid offset date receiver");
                if (opcode == 0x7b && sig.result == Type{Kind::DateTime})
                    push({sig.result});
                else if (opcode == 0x7c && sig.result == linked_offset_date_address)
                    push({sig.result, Lifetime::Frame, Access::ReadOnly, false, 1});
                else reject("invalid offset date load");
            } else if (sig.result.kind == Kind::LinkedU32Reference) {
                push(linked_span_slot(sig.result));
            } else if (sig.result == Type{Kind::LinkedI32Array} || binding.field == LinkedField::StreamBuffer ||
                       sig.result == linked_builder_chars) {
                const bool writable = (sig.result == linked_builder_chars && linked_->builder_writer()) ||
                                      (binding.field == LinkedField::StreamBuffer && linked_->changes_length());
                push({sig.result, Lifetime::Frame, writable ? Access::Writable : Access::ReadOnly, false, 1});
            } else {
                push({sig.result});
            }
            return;
        }
        if (linked_->stream_receiver() && binding.kind == LinkedKind::StoreField) {
            if (binding.field == LinkedField::StreamBuffer && linked_->capacity_setter())
                linked_array(0, Access::Writable);
            else if (binding.field == LinkedField::StreamPosition ||
                     (binding.field == LinkedField::StreamLength && linked_->changes_length()) ||
                     (binding.field == LinkedField::StreamCapacity && linked_->capacity_setter()))
                take(integer);
            else reject("invalid linked stream store");
            take(linked_->receiver);
            return;
        }
        if (binding.kind == LinkedKind::StoreField && linked_->json_setter()) {
            take(integer);
            const auto receiver = take(linked_->receiver);
            if (receiver.lifetime != Lifetime::Frame || receiver.origin != 1 || receiver.slot_address ||
                receiver.access != Access::Writable || receiver.type != Type{Kind::JsonReadSettingsAddress})
                reject("invalid linked JSON settings destination");
            return;
        }
        if (linked_->date_pair() && binding.kind == LinkedKind::StoreValue) {
            const auto value = sig.parameters.at(1);
            const size_t index = value == Type{Kind::DateOnly} ? 1u : 2u;
            take(value);
            const auto dest = take(value_address(value), true);
            if (dest.origin != index + 1 || !linked_out_parameter(index) || dest.slot_address || dest.current_this ||
                dest.lifetime != Lifetime::Frame || dest.access != Access::Writable ||
                declared_.at(index) != dest.type || state_.variables.at(index).out_written)
                reject("invalid date component output");
            state_.variables.at(index).out_written = true;
            return;
        }
        if (linked_->stream_segment() &&
            (binding.kind == LinkedKind::InitializeValue || binding.kind == LinkedKind::StoreValue)) {
            if (binding.kind == LinkedKind::StoreValue) {
                const auto segment = take({Kind::ByteSegment});
                if (segment.lifetime != Lifetime::Frame || segment.origin != 1 || segment.slot_address ||
                    segment.access != Access::ReadOnly || segment.current_this)
                    reject("invalid stream segment origin");
            }
            const auto dest = take({Kind::ByteSegmentAddress}, true);
            if (dest.origin != 2 || !linked_out_parameter(1) || dest.slot_address || dest.current_this ||
                dest.lifetime != Lifetime::Frame || dest.access != Access::Writable ||
                declared_.at(1) != dest.type || state_.variables.at(1).out_written)
                reject("invalid stream segment output");
            state_.variables.at(1).out_written = true;
            return;
        }
        if (method_.type == "System.Text.Rune" &&
            (binding.kind == LinkedKind::InitializeValue || binding.kind == LinkedKind::StoreValue)) {
            if (binding.kind == LinkedKind::StoreValue) take({Kind::Rune});
            linked_rune_write();
            return;
        }
        if (binding.kind == LinkedKind::LoadValue &&
            (linked_->time_receiver() || linked_->rune_encoder() || linked_->rune_equals_typed())) {
            linked_read(linked_->receiver);
            push({sig.result});
            return;
        }
        if (linked_->exception_initializer()) {
            if (binding.kind != LinkedKind::StoreField) reject("invalid exception field operation");
            take(sig.parameters.at(1));
            const auto self = pop(Use::ConstructorReceiver);
            // Exception initializes its readonly code before calling Object.
            // Its message and HResult are written after chaining to a constructor.
            const bool early = binding.field == LinkedField::ExceptionCode;
            if (!self.current_this || self.type != linked_->receiver ||
                self.uninitialized_this != early || state_.needs_ctor != early)
                reject("invalid exception field receiver");
            const auto bit = early ? 1u : binding.field == LinkedField::ExceptionResult ? 2u : 4u;
            if (state_.initialized_fields & bit) reject("repeated exception field");
            state_.initialized_fields |= static_cast<uint8_t>(bit);
            return;
        }
        if (method_.name != ".ctor") reject("linked address outside value constructor");
        if (linked_->time_receiver() || linked_->time_tuple_ctor()) {
            if (binding.kind != LinkedKind::StoreField) reject("invalid linked record store");
            take(sig.parameters.at(1));
            linked_record_self();
            if (linked_->time_tuple_ctor() || linked_->time_kind() == Kind::DateTimeOffset ||
                linked_->receiver == linked_int128_address) {
                const auto bit = binding.field == LinkedField::TupleItem1 ||
                    binding.field == LinkedField::OffsetDate || binding.field == LinkedField::Int128Low
                    ? 1u : 2u;
                if (state_.initialized_fields & bit) reject("repeated linked record field");
                state_.initialized_fields |= static_cast<uint8_t>(bit);
                state_.needs_ctor = state_.initialized_fields != 3;
            } else {
                state_.needs_ctor = false;
            }
            return;
        }
        if (linked_->rune_ctor()) {
            take(integer);
            if (binding.kind != LinkedKind::StoreField || binding.field != LinkedField::RuneValue)
                reject("invalid Rune constructor store");
            initialize_rune();
            return;
        }
        if (linked_->borrowed_span_ctor()) {
            const bool reference = binding.field == LinkedField::SpanReference;
            if (binding.kind != LinkedKind::StoreField || (!reference && binding.field != LinkedField::SpanLength) ||
                reference == span_reference_initialized_) reject("invalid span field initialization order");
            if (reference) {
                const auto source = take({Kind::LinkedU32Reference});
                if (source.lifetime != Lifetime::Frame || source.origin != 2 || source.current_this ||
                    source.slot_address || source.access != Access::ReadOnly)
                    reject("invalid span constructor source");
            } else take(integer);
            const auto dest = pop(Use::ConstructorReceiver);
            if (dest.type != Type{Kind::LinkedU32SpanAddress} || !dest.current_this || dest.origin != 1 ||
                dest.lifetime != Lifetime::Frame || dest.access != Access::Writable ||
                !dest.uninitialized_this || !state_.needs_ctor)
                reject("invalid span constructor destination");
            span_reference_initialized_ = true;
            if (!reference) state_.needs_ctor = false;
            return;
        }
        if (binding.kind == LinkedKind::LoadValue) {
            const auto source = take({Kind::DecimalAddress});
            if (source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly ||
                source.current_this || source.origin != 2) reject("invalid linked value source");
            push({binding.signature.result});
            return;
        }
        const bool parts = function_.signature.parameters.size() == 5;
        const bool fields = function_.signature.parameters.size() == 1 || parts;
        const bool amend = parts && !state_.needs_ctor && state_.initialized_fields == 7 &&
                           binding.field == LinkedField::DecimalFlags;
        const bool initialize = (fields && !amend) || binding.kind == LinkedKind::StoreValue;
        take(binding.signature.parameters.at(1));
        const auto dest = pop(Use::ConstructorReceiver);
        if (dest.type != Type{Kind::DecimalAddress} || !dest.current_this || dest.origin != 1 ||
            dest.lifetime != Lifetime::Frame || dest.access != Access::Writable ||
            dest.uninitialized_this != initialize || state_.needs_ctor != initialize) {
            reject("invalid linked value destination");
        }
        if (fields) {
            // The integer constructors write the three physical fields on
            // each path. No partial receiver can escape or reach a return.
            switch (binding.field) {
            case LinkedField::DecimalFlags: state_.initialized_fields |= 1; break;
            case LinkedField::DecimalHigh: state_.initialized_fields |= 2; break;
            case LinkedField::DecimalLow64: state_.initialized_fields |= 4; break;
            default: reject("invalid linked constructor field");
            }
            state_.needs_ctor = state_.initialized_fields != 7;
        } else {
            state_.needs_ctor = false;
        }
    }

    void monitor_flag(const Slot& address) {
        if (address.type != boolean_address || address.access != Access::Writable ||
            address.lifetime == Lifetime::None) reject("invalid Monitor lockTaken address");
    }

    // A frame can name the receiver buffer, user argument or private
    // replacement. They retain separate provenance even when handles alias.
    void linked_array(uint32_t origin, Access access) {
        const auto value = take({Kind::ByteArray});
        if (value.lifetime != Lifetime::Frame || value.access != access || value.origin != origin ||
            value.slot_address || value.current_this) reject("invalid linked byte array origin");
    }

    // The writable element originates at the encoder's span argument or
    // at one of the two forwarded out characters in UnicodeUtility.
    void rune_element_destination(Type type, bool write) {
        const auto dest = take(type, true);
        if (dest.lifetime != Lifetime::Frame || dest.access != Access::Writable ||
            dest.slot_address || dest.current_this || !dest.origin) reject("invalid Rune element destination");
        if (linked_->rune_surrogates()) {
            if (!write || type != Type{Kind::CharAddress} || !linked_out_parameter(dest.origin - 1))
                reject("invalid surrogate output slot");
            state_.variables.at(dest.origin - 1).out_written = true;
        } else if (!linked_->rune_writer() || dest.origin != 2 ||
                   type != Type{linked_->rune_span_kind() == Kind::CharSpan ? Kind::CharAddress : Kind::ByteAddress}) {
            reject("invalid encoder element origin");
        }
    }

#include "vm/typed/linked_stream_task_verify.inc"
#include "vm/typed/linked_stream_memory_verify.inc"

    void linked_internal_call(const Instruction& ins, const LinkedEdge& binding) {
        const auto& sig = binding.signature;
        const auto* target = binding.target;
        if (binding.kind == LinkedKind::RangeComparer) {
            if (!valid_linked_internal_call(*linked_, ins, binding)) reject("invalid equality comparer reference");
            if (sig.instance) {
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                const auto type = TimeComparerRequest::integer_equality(binding.element);
                if (take(type).type != type) reject("invalid equality comparer receiver");
            }
            push({sig.result});
            return;
        }
        if (binding.kind == LinkedKind::ConstrainedValue) {
            if (!linked_->local_comparer() || !valid_linked_internal_call(*linked_, ins, binding))
                reject("invalid constrained application slot");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            const auto receiver = take({Kind::StructAddress, local_comparer_owner(linked_->receiver)});
            if (!receiver.slot_address || receiver.lifetime != Lifetime::Frame ||
                receiver.access != Access::Writable || receiver.origin != 2 || receiver.current_this)
                reject("invalid application comparer receiver");
            push({sig.result});
            return;
        }
        if (binding.field != LinkedField::None ||
            (binding.kind == LinkedKind::Call) != (target != nullptr) ||
            (target && (binding.service || !target->module ||
                        (target->module != &module_ && sig.result != linked_byte_reference &&
                         target->receiver != Type{Kind::String}) ||
                        target->function.origin != &target->module->image || !target->function.method ||
                        (target->function.method->name == ".ctor" && !target->rune_ctor()) ||
                        !indirect::equal(target->function.signature, sig))) ||
            (!target && !binding.service && binding.kind != LinkedKind::MonitorSlow) ||
            !valid_linked_internal_call(*linked_, ins, binding)) {
            reject("invalid linked internal call");
        }
        if (binding.kind == LinkedKind::StringPointer || binding.kind == LinkedKind::StringPoolCall) {
            const bool pointer = binding.kind == LinkedKind::StringPointer;
            auto value = take(sig.parameters.at(0));
            if (value.type != sig.parameters.front() || value.current_this || value.lifetime != Lifetime::Frame ||
                value.origin != (pointer ? 2u : 1u) || value.slot_address == pointer ||
                value.access != (pointer ? Access::Writable : Access::ReadOnly))
                reject("invalid string handle lifetime");
            if (pointer) {
                value.type = sig.result;
                push(value);
            }
            return;
        }
        if (linked_->string_pool_call() && target) {
            // The only managed call here is ThrowIfNull(object, string).
            take(text);
            take(text);
            return;
        }
        if (linked_->sync_stream_receiver() && target) {
            if (target->stream_route != linked_->stream_route) reject("synchronized stream graph mismatch");
            if (target->monitor()) {
                if (ins.op != 0x28 || sig.instance || sig.result.kind != Kind::Void)
                    reject("invalid synchronized stream monitor");
                if (target->function.method->name == "Enter") {
                    const auto flag = take(boolean_address);
                    monitor_flag(flag);
                    if (!flag.slot_address || flag.lifetime != Lifetime::Frame || flag.origin != arguments_ + 2)
                        reject("invalid synchronized stream lockTaken slot");
                } else if (target->function.method->name != "Exit") reject("invalid synchronized stream exit");
            } else if (target->stream_receiver()) {
                if (ins.op != 0x6f || !sig.instance || linked_->slots.parameters != target->slots.parameters ||
                    linked_->slots.result != target->slots.result)
                    reject("invalid synchronized stream slot");
                if (target->array_transfer()) {
                    take(integer);
                    take(integer);
                    linked_array(2, target->readonly_array() ? Access::ReadOnly : Access::Writable);
                } else if (target->stream_writer()) take(integer);
            } else reject("invalid synchronized stream call");
            if (take(io_record::stream_type).type != io_record::stream_type)
                reject("invalid synchronized stream reference");
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (target && target->task_helper()) return linked_task_call(*target);
        if (target && target->async_flush()) {
            if (!linked_->async_flush() || linked_->task_override() || !target->task_override() ||
                ins.op != 0x6f || linked_->receiver != target->receiver)
                reject("invalid stream flush task forwarding");
            take({Kind::CancelToken});
            take(target->receiver);
            push({sig.result});
            return;
        }
        if (target && target->async_copy()) {
            const bool direct = ins.op == 0x28 && !target->async_copy_override() &&
                linked_->slots.parameters.size() == 1 && target->slots.parameters.size() == 2 &&
                target->slots.parameters.back() == 8;
            const bool slot = ins.op == 0x6f && target->async_copy_override() &&
                              linked_->slots.parameters.size() == 2;
            if (!linked_->async_copy() || linked_->async_copy_override() ||
                (!direct && !slot) || linked_->receiver != target->receiver)
                reject("invalid stream copy task forwarding");
            if (slot) take({Kind::CancelToken});
            take(integer);
            take(io_record::stream_type);
            take(target->receiver);
            push({sig.result});
            return;
        }
        if (target && linked_->async_memory() && target->span_transfer()) {
            if (ins.op != 0x6f || !sig.instance || linked_->receiver != target->receiver ||
                linked_->readonly_array() != target->stream_writer()) reject("invalid memory span override");
            const auto view = take(sig.parameters.front());
            if (view.type != sig.parameters.front() || view.lifetime != Lifetime::Frame ||
                view.origin != 2 || view.slot_address || view.current_this ||
                view.access != (target->stream_writer() ? Access::ReadOnly : Access::Writable))
                reject("invalid memory span origin");
            take(target->receiver);
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (target && linked_->async_stream() && (target->async_override() || target->array_transfer())) {
            if (ins.op != 0x6f || !sig.instance || linked_->receiver != target->receiver ||
                linked_->readonly_array() != target->readonly_array() ||
                linked_->async_override() != target->array_transfer())
                reject("invalid stream task override");
            if (target->async_override()) take({Kind::CancelToken});
            take(integer);
            take(integer);
            linked_array(2, linked_->readonly_array() ? Access::ReadOnly : Access::Writable);
            take(target->receiver);
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (target && target->boxed_receiver()) {
            // A widened object or even another I4-backed box cannot supply
            // this explicit implementation. The provider is a null borrow.
            if (ins.op != 0x6f || sig.parameters.size() != 1 || sig.parameters.front() != number_provider ||
                pop().type != Type{Kind::Null} ||
                take(root_object).linked_box != target->function.owner)
                reject("invalid linked boxed interface receiver");
            push({sig.result});
            return;
        }
        if (target && target->rune_decoder()) return rune_forward_decode();
        if (target && target->rune_encoder()) {
            const auto written = take_integer_address({Kind::ByRef}, true, true);
            const auto span = take({target->rune_span_kind()});
            if (written != 3 || span.origin != 2 || span.lifetime != Lifetime::Frame ||
                span.access != Access::Writable || span.slot_address || span.current_this)
                reject("invalid forwarded Rune encoder arguments");
            if (target->rune_writer()) take({Kind::Rune});
            else linked_read({Kind::RuneAddress});
            assign_integer_origin(written);
            push({sig.result});
            return;
        }
        if (target && target->rune_surrogates()) {
            rune_element_destination({Kind::CharAddress}, false);
            rune_element_destination({Kind::CharAddress}, false);
            take(integer);
            return;
        }
        if (binding.kind == LinkedKind::EmptyBytes) {
            push({{Kind::ByteArray}, Lifetime::Frame, Access::Writable});
            return;
        }
        if (binding.kind == LinkedKind::ClearBytes) {
            take(integer);
            take(integer);
            linked_array(1, Access::Writable);
            return;
        }
        if (target && (target->stream_read_loop() || (target->span_transfer() && !target->stream_writer()))) {
            const bool loop = target->stream_read_loop();
            if (!sig.instance || linked_->receiver != target->receiver ||
                (loop ? !linked_->stream_read_entry() || ins.op != 0x28
                      : !linked_->stream_read_loop() || ins.op != 0x6f))
                reject("invalid linked Stream read path");
            if (loop) {
                take(integer);
                take(integer);
            }
            const auto view = take({Kind::ByteSpan});
            if (view.lifetime != Lifetime::Frame || view.access != Access::Writable ||
                view.origin != 2 || view.slot_address || view.current_this)
                reject("invalid linked read destination");
            take(target->receiver);
            push({integer});
            return;
        }
        if (linked_->stream_transfer() && target && target->readonly_array()) {
            const bool async = target->async_override();
            if (ins.op != 0x6f || (async ? !linked_->async_copy_override() || !target->null_stream_receiver() :
                                           !target->array_transfer()))
                reject("invalid linked destination override");
            if (async) take({Kind::CancelToken});
            take(integer);
            take(integer);
            linked_array(1, Access::ReadOnly);
            take(io_record::stream_type);
            if (async) push({sig.result});
            return;
        }
        if (linked_->string_guard() && target && target->function.method->type == "System.ArgumentNullException" &&
            target->function.method->name == "ThrowIfNull") {
            take(text);
            take(text);
            return;
        }
        if ((linked_->stream_transfer() || linked_->copy_validator()) && target &&
            target->function.method->type == "System.ArgumentNullException" &&
            target->function.method->name == "ThrowIfNull") {
            take({Kind::String});
            take(io_record::stream_type);
            return;
        }
        if (linked_->copy_validator() && target && target->stream_receiver()) {
            if (ins.op != 0x6f || !sig.instance || !sig.parameters.empty()) reject("invalid destination test");
            take(io_record::stream_type);
            push({sig.result});
            return;
        }
        if (target && target->buffer_validator()) {
            if (!linked_->array_argument()) reject("missing linked buffer owner");
            take(integer);
            take(integer);
            linked_array(2, linked_->readonly_array() ? Access::ReadOnly : Access::Writable);
            return;
        }
        if (binding.kind == LinkedKind::CopyBytes) {
            take(integer);
            take(integer);
            linked_array(linked_->capacity_setter() ? 0u : linked_->array_reader() ? 2u : 1u, Access::Writable);
            take(integer);
            linked_array(linked_->stream_writer() ? 2u : 1u, Access::ReadOnly);
            return;
        }
        std::array<size_t, 2> output_origins{};
        size_t output_count = 0;
        for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
            if (it->kind == Kind::ReadOnlyObjectAddress && binding.kind == LinkedKind::MonitorWait) {
                // Only ldarg.0 of the private Wait overload may forward this
                // token-qualified handle. Its owner is the suspended caller.
                const auto source = take(*it);
                if (!linked_->monitor_wait_bridge() || source.type != *it || source.origin != 1 ||
                    source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly || source.slot_address)
                    reject("invalid forwarded Monitor handle");
            } else if (it->kind == Kind::ReadOnlyObjectAddress &&
                       (linked_monitor_service(binding.kind) || (target && target->monitor_wait_bridge()))) {
                auto source = take(*it);
                if (source.type != *it || source.lifetime != Lifetime::Frame || !source.slot_address ||
                    !source.origin || !linked_->monitor_object_slot(source.origin - 1) ||
                    source.access != Access::ReadOnly) reject("invalid Monitor handle borrow");
                if (binding.kind == LinkedKind::MonitorHandle) {
                    // The QCall projection retains its precise source and scope.
                    // A bare ldarga cannot stand in for a checked handle.
                    source.type = sig.result;
                    push(source);
                    return;
                }
            } else if (*it == linked_trim_pointer) {
                const auto pointer = take(*it);
                const bool single = linked_->trim_char_entry();
                if (!target || !target->trim_char_helper() || (!single && !linked_->trim_array_entry()) ||
                    pointer.lifetime != Lifetime::Frame || pointer.access != Access::ReadOnly ||
                    pointer.slot_address != single || pointer.origin != 2 || pointer.current_this)
                    reject("invalid Trim character source");
            } else if (*it == Type{Kind::ByRef} && target && target->time_outputs()) {
                assign_integer_origin(take_integer_address(*it, true, true));
            } else if (*it == boolean_address && target && target->monitor() && linked_->monitor()) {
                monitor_flag(take(boolean_address));
            } else if (*it == Type{Kind::RuneAddress}) {
                linked_rune_write();
            } else if (*it == Type{Kind::LinkedU64Address}) {
                linked_write();
            } else if (*it == Type{Kind::DecimalAddress}) {
                linked_read(*it);
            } else if (binding.kind == LinkedKind::Trigonometric && it->kind == Kind::NativeAddress) {
                const auto address = take(*it, true);
                if (!address.slot_address || address.lifetime != Lifetime::Frame || !address.native ||
                    address.access != Access::Writable || address.origin <= arguments_ ||
                    address.origin > declared_.size() || output_count == output_origins.size() ||
                    output_origins.front() == address.origin)
                    reject("invalid paired floating output");
                output_origins[output_count++] = address.origin;
            } else if (binding.kind == LinkedKind::ModF && it->kind == Kind::NativeAddress) {
                const auto address = take(*it);
                if (!address.slot_address || address.lifetime != Lifetime::Frame || address.origin != 1 ||
                    !address.native || address.access != Access::Writable)
                    reject("invalid floating output origin");
            } else if (it->kind == Kind::FieldHandle || *it == linked_byte_span ||
                       it->kind == Kind::LinkedU32Reference) {
                if (!linked_span_source(take(*it))) reject("missing linked data origin");
            } else {
                const auto value = take(*it == Type{Kind::I32, 2} ? integer : *it);
                const bool native_local = value.declared_native && (binding.kind == LinkedKind::ByteOffset ||
                    binding.kind == LinkedKind::WordOffset ||
                    (binding.kind == LinkedKind::AddOffset && sig.result == linked_char_reference &&
                     linked_->string_char_test() && linked_->string_data_reader()));
                if ((binding.kind == LinkedKind::AddOffset || binding.kind == LinkedKind::ByteOffset ||
                     binding.kind == LinkedKind::WordOffset) &&
                    ((!value.native && !native_local) || value.type != native_width))
                    reject("invalid linked native offset");
            }
        }
        // SkipLocalsInit is valid here. Both pointers are outputs of the same verified service.
        for (size_t i = 0; i < output_count; ++i) assign_integer_origin(output_origins[i]);
        const bool span_receiver = sig.instance && target && target->receiver.kind == Kind::LinkedU32SpanAddress;
        const auto element = span_receiver ? linked_table_element(function_.locals) : 0u;
        if (sig.instance && target && target->rune_ctor()) {
            initialize_rune();
            return;
        }
        if (sig.instance && target && (linked_->rune_decoder() || linked_->rune_writer()) &&
            target->borrowed_span_receiver()) {
            const auto source = take(span_address({linked_->rune_span_kind()}));
            const auto origin = linked_->rune_decoder() ? 1u : 2u;
            if (!source.slot_address || source.origin != origin || source.access != Access::ReadOnly ||
                source.lifetime != Lifetime::Frame || source.current_this)
                reject("invalid Rune span receiver");
            if (target->borrowed_span_item())
                push({target->borrow->reference, Lifetime::Frame,
                      target->borrow->writable() ? Access::Writable : Access::ReadOnly, false, origin});
            else if (target->borrowed_span_slice())
                push({{Kind::ReadOnlyByteSpan}, Lifetime::Frame, Access::ReadOnly, false, origin});
            else push({sig.result});
            return;
        }
        if (sig.instance && target && target->exponent_reader()) {
            linked_exponent_read(target->receiver);
        } else if (sig.instance && target && target->comparison_receiver()) {
            if (ins.constraint) {
                if (!linked_->comparison_guard() ||
                    target->receiver != linked_integer_text::output(linked_->slots.parameters.front()))
                    reject("invalid constrained comparison receiver");
                if (target->receiver == linked_u4_address) {
                    // A closed UInt32 guard uses an I4 carrier. Its exact type
                    // comes from the method argument, not a tagged I4 local.
                    const auto ref = take(linked_u4_address);
                    if (ref.type != linked_u4_address || ref.lifetime != Lifetime::Frame ||
                        ref.access != Access::ReadOnly || !ref.slot_address || ref.origin != 1 ||
                        ref.numeric_argument || ref.out_argument || declared_.front() != integer)
                        reject("invalid unsigned comparison receiver");
                } else if (take_integer_address(target->receiver, false, false) != 1) {
                    reject("invalid constrained comparison receiver");
                }
            } else {
                // A comparison can borrow the checked read-only field of a
                // value receiver. It is not a caller's UInt32 slot. Validate
                // its exact tag and enclosing frame here, never as a writable ref.
                const auto address = target->receiver == linked_u4_address ?
                    take(target->receiver) : take_declared(target->receiver);
                if (target->receiver == linked_u4_address &&
                    (address.type != target->receiver || address.numeric_argument || address.out_argument))
                    reject("invalid linked comparison field");
                const bool local = address.slot_address && linked_->offset_tick_local() &&
                    address.origin == arguments_ + 1 && target->receiver == Type{Kind::NativeAddress, 10};
                const bool field = !address.slot_address && address.origin &&
                    linked_->time_storage_address(address.origin - 1) == target->receiver;
                if (ins.op != 0x28 ||
                    address.lifetime != Lifetime::Frame || address.access != Access::ReadOnly || (!local && !field))
                    reject("invalid linked time receiver");
            }
        } else if (sig.instance && target && (target->receiver == Type{Kind::String} || target->stream_receiver())) {
            // Only the checked external String call may cross an owner here.
            const bool external_string = target->receiver == Type{Kind::String} && target->module != &module_;
            const bool string_getter = ins.op == 0x6f && target->receiver == Type{Kind::String};
            const bool override_call = ins.op == 0x6f && linked_->stream_receiver() && target->stream_receiver();
            if (!external_string && ((!string_getter && !override_call && linked_->function.owner != target->function.owner) ||
                !valid_linked_internal(*linked_) ||
                (target->stream_receiver() && linked_->receiver != target->receiver)))
                reject("invalid linked instance receiver");
            take(target->receiver);
        } else if (sig.instance) {
            if (!target || !linked_borrow(target->receiver)) reject("invalid linked receiver");
            linked_read(span_receiver ? Type{Kind::LinkedU32SpanAddress, element} : target->receiver);
        }
        // A refused Monitor transition cannot publish a native handle or
        // a normal return value into the managed evaluation stack.
        if (binding.kind == LinkedKind::MonitorSlow) return;
        if (sig.result.kind == Kind::LinkedU32Span || sig.result.kind == Kind::LinkedU32Reference) {
            const auto type = element && sig.result.kind == Kind::LinkedU32Reference ?
                Type{Kind::LinkedU32Reference, element} : sig.result;
            push(linked_span_slot(type));
        } else if (sig.result.kind != Kind::Void) {
            push({sig.result});
        }
    }

#include "vm/typed/linked_utf8_verify.inc"
#include "vm/typed/linked_json_verify.inc"
#include "vm/typed/linked_json_reader_verify.inc"

    // In a reader text frame the two inputs have distinct provenance.
    // Neither a prefix nor a suffix can stand in for the complete token.
    enum JsonTextView : size_t { TokenText = 1, OtherText, TokenLocal };

    void take_json_view(JsonTextView origin, JsonSlice slice = JsonSlice::Whole) {
        const auto view = take({Kind::ReadOnlyByteSpan});
        if (view.origin != origin || view.json_slice != slice ||
            view.access != Access::ReadOnly || view.lifetime != Lifetime::Frame ||
            view.slot_address || view.current_this) reject("invalid JSON comparison span origin");
    }

    void reader_iteration_edge(const Instruction& ins, const LinkedEdge& edge) {
        const auto& sig = edge.signature;
        if (edge.kind == LinkedKind::JsonStringValue) {
            linked_operand(ins, 0x28);
            if (!valid_linked_internal_call(*linked_, ins, edge)) reject("invalid JSON string projection");
            take_json_view(TokenText);
            push({sig.result});
            return;
        }
        if (edge.kind == LinkedKind::JsonSpanCall || edge.kind == LinkedKind::JsonEscapedText) {
            linked_operand(ins, 0x28);
            if (!valid_linked_internal_call(*linked_, ins, edge)) reject("invalid JSON span comparison");
            if (edge.kind == LinkedKind::JsonEscapedText) {
                take_json_view(OtherText, JsonSlice::Suffix);
                take_json_view(TokenLocal, JsonSlice::Suffix);
            } else if (sig.parameters.at(1) == integer) {
                take(integer);
                take_json_view(TokenText);
            } else {
                if (linked_->reader_escape()) take_json_view(TokenLocal, JsonSlice::Prefix);
                else take_json_view(TokenText);
                take_json_view(OtherText);
            }
            push({integer});
            return;
        }
        if (edge.target || edge.service) {
            linked_operand(ins, 0x28);
            if (!valid_linked_internal_call(*linked_, ins, edge)) reject("invalid reader iteration call");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                if (linked_integer_address(*it) && edge.target &&
                    (edge.target->reader_try_integer() || edge.target->json_parse_integer())) {
                    const auto origin = take_integer_address(*it, true, true);
                    if (origin != 2 || !edge.target->slots.out_parameters)
                        reject("invalid JSON integer destination");
                    assign_integer_origin(origin);
                    continue;
                }
                const auto arg = take(*it);
                if (linked_->reader_copy() && (it->kind == Kind::ByteSpan || it->kind == Kind::CharSpan) &&
                    (edge.kind != LinkedKind::JsonCopyValue || arg.origin != 2 ||
                     arg.access != Access::Writable || arg.lifetime != Lifetime::Frame ||
                     arg.slot_address || arg.current_this)) reject("invalid JSON copy destination");
                if (linked_->reader_text() && it->kind == Kind::ReadOnlyByteSpan &&
                    (arg.origin != 2 || arg.access != Access::ReadOnly || arg.lifetime != Lifetime::Frame ||
                     arg.slot_address || arg.current_this)) reject("invalid JSON text argument");
                if (it->kind == Kind::JsonReaderAddress &&
                    (!linked_->reader_diagnostic() || !edge.target || !edge.target->reader_thrower() ||
                     !arg.current_this || arg.lifetime != Lifetime::Frame || arg.origin != 1 || arg.slot_address))
                    reject("invalid JSON diagnostic reader");
            }
            if (edge.target && edge.target->borrowed_span_receiver()) {
                const auto receiver = take({Kind::ByteSpanAddress});
                const auto origin = method_.name == "SkipWhiteSpace" ? 2u : 1u;
                const bool escape = linked_->reader_escape();
                if (!sig.instance || receiver.lifetime != Lifetime::Frame ||
                    (escape ? receiver.origin != 2 && receiver.origin != 3 :
                              !linked_->reader_scan() || receiver.origin != origin) ||
                    receiver.access != Access::ReadOnly || receiver.slot_address != escape ||
                    edge.target->borrow->view != Type{Kind::ReadOnlyByteSpan})
                    reject("invalid JSON input borrow");
                if (edge.target->borrowed_span_slice()) {
                    const bool prefix = sig.parameters.size() == 2;
                    if (!escape || (prefix && receiver.origin != 3)) reject("invalid JSON slice source");
                    push({{Kind::ReadOnlyByteSpan}, Lifetime::Frame, Access::ReadOnly, false, receiver.origin});
                    state_.stack.back().json_slice = prefix ? JsonSlice::Prefix : JsonSlice::Suffix;
                    return;
                }
                if (edge.target->borrowed_span_item())
                    push({{Kind::ByteAddress}, Lifetime::Frame, Access::ReadOnly, false, origin});
                else push({sig.result});
                return;
            }
            if (sig.instance) {
                const auto type = edge.target ? edge.target->receiver : Type{Kind::JsonReaderAddress};
                const auto receiver = take(type);
                const bool write = edge.kind == LinkedKind::JsonAdvance ||
                    (edge.target && (edge.target->reader_mutates() || edge.target->reader_writer()));
                if (receiver.lifetime != Lifetime::Frame || receiver.origin != 1 || receiver.slot_address ||
                    (write && receiver.access != Access::Writable) ||
                    (type.kind == Kind::JsonReaderAddress && !receiver.current_this) ||
                    ((type.kind == Kind::LinkedJsonStackAddress || type.kind == Kind::JsonReadSettingsAddress) &&
                     receiver.access != Access::ReadOnly))
                    reject("invalid reader iteration borrow");
            }
        } else {
            if (!linked_->reader_span_local(ins) || ins.op == 0xfe15) linked_operand(ins, ins.op);
            else if (ins.constraint || ins.tail || ins.implementation || ins.is_volatile || ins.alignment || ins.read_only)
                reject("invalid JSON reader local prefix");
            if (!valid_linked_value_edge(*linked_, ins, edge)) reject("invalid reader iteration slot");
            if (linked_->reader_span_local(ins)) {
                const auto origin = method_.name == "ReadSingleSegment" ? 4u : 2u;
                if (ins.op == 0x12) {
                    const auto mode = linked_->reader_diagnostic() ? Access::Writable : Access::ReadOnly;
                    push({sig.result, Lifetime::Frame, mode, false, origin});
                } else if (ins.op == 0xfe15) {
                    const auto address = take(sig.parameters.at(0));
                    if (address.lifetime != Lifetime::Frame || address.origin != origin ||
                        address.access != Access::Writable || address.slot_address)
                        reject("invalid JSON diagnostic span address");
                    state_.initialized_fields = 1;
                } else {
                    if (!state_.initialized_fields) reject("uninitialized JSON diagnostic span");
                    state_.initialized_fields = 0;
                    push({sig.result});
                }
                return;
            }
            const bool write = edge.kind == LinkedKind::StoreValue || edge.kind == LinkedKind::StoreField;
            if (write) take(sig.parameters.at(1));
            const auto self = take(sig.parameters.at(0));
            if (!self.current_this || self.lifetime != Lifetime::Frame || self.origin != 1 || self.slot_address ||
                (write && self.access != Access::Writable))
                reject("invalid reader iteration receiver");
            if (ins.op == 0x7c) {
                push({sig.result, Lifetime::Frame, Access::ReadOnly, false, 1});
                return;
            }
        }
        if ((linked_->reader_text_helper() || linked_->reader_escape() || linked_->reader_string()) &&
            sig.result == Type{Kind::ReadOnlyByteSpan})
            push({sig.result, Lifetime::Frame, Access::ReadOnly, false, 1});
        else if (sig.result != Type{}) push({sig.result});
    }

    void linked_stream_array(const Instruction& ins, const LinkedEdge& binding) {
        linked_operand(ins, 0x28);
        if (!valid_stream_array_edge(*linked_, ins, binding) || state_.snapshot != SnapshotState::None)
            reject("invalid stream array factory");
        if (binding.signature.parameters.empty()) {
            state_.snapshot = SnapshotState::Empty;
        } else {
            take(integer);
            take(integer);
            state_.snapshot = SnapshotState::Allocated;
        }
        push({binding.signature.result, Lifetime::Frame, Access::Writable, false, 2});
    }

    void linked_stream_span(const Instruction& ins, const LinkedEdge& binding) {
        linked_operand(ins, static_cast<uint8_t>(ins.op));
        if (!valid_stream_span_edge(*linked_, ins, binding)) reject("invalid stream span graph");
        const auto& sig = binding.signature;
        if (linked_->stream_snapshot()) {
            if (state_.snapshot != SnapshotState::Stored) reject("missing snapshot destination");
            if (sig.result == Type{Kind::ByteSpan}) {
                const bool source = sig.parameters.size() == 3;
                if (source) {
                    take(integer);
                    take(integer);
                }
                const auto access = source ? Access::ReadOnly : Access::Writable;
                const auto origin = source ? 1u : 2u;
                linked_array(origin, access);
                push({sig.result, Lifetime::Frame, access, false, origin});
                return;
            }
            state_.snapshot = SnapshotState::Copied;
        }
        const bool writing = linked_->stream_writer();
        if (linked_->exact_array()) {
            take(integer);
            take(integer);
            linked_array(2, Access::Writable);
            push({sig.result, Lifetime::Frame, Access::Writable, false, 2});
            return;
        }
        if (ins.op == 0x73) {
            take(integer);
            take(integer);
            linked_array(1, writing ? Access::Writable : Access::ReadOnly);
            push({sig.result, Lifetime::Frame, writing ? Access::Writable : Access::ReadOnly, false, 1});
            return;
        }
        const bool slice = linked_->stream_read_loop();
        if (slice) take(integer);
        const bool copy = sig.result.kind == Kind::Void;
        if (copy) {
            const auto destination = take({Kind::ByteSpan});
            if (destination.lifetime != Lifetime::Frame || destination.access != Access::Writable ||
                destination.origin != (writing ? 1u : 2u) || destination.slot_address)
                reject("invalid stream span destination");
        }
        const auto receiver = take(sig.parameters.front());
        if (!receiver.slot_address || receiver.lifetime != Lifetime::Frame ||
            receiver.access != Access::ReadOnly || !receiver.origin)
            reject("invalid stream span receiver");
        const auto& view = state_.variables.at(receiver.origin - 1);
        if (view.origin != (copy && !writing ? 1u : 2u) || (copy && view.access != Access::ReadOnly))
            reject("incorrect stream span origin");
        if (slice) {
            if (view.access != Access::Writable || receiver.origin != 2 || view.type != Type{Kind::ByteSpan})
                reject("invalid linked stream slice");
            push(view);
        } else if (!copy) push({integer});
    }

    void linked_thread_state_edge(const Instruction& ins, const LinkedEdge& edge) {
        const auto& sig = edge.signature;
        if (edge.field != LinkedField::None) {
            linked_operand(ins, ins.op);
            if (!valid_linked_value_edge(*linked_, ins, edge)) reject("invalid thread state field");
            if (edge.field == LinkedField::ThreadHandleValue) {
                const auto word = take(native_width);
                const auto self = pop(Use::ConstructorReceiver);
                if (!word.declared_native || !self.current_this || !self.uninitialized_this ||
                    !state_.needs_ctor || self.type != linked_->receiver || self.origin != 1 ||
                    self.slot_address || self.lifetime != Lifetime::Frame || self.access != Access::Writable)
                    reject("invalid ThreadHandle initialization");
                state_.needs_ctor = false;
                return;
            }
            const bool identity = edge.field == LinkedField::ThreadIdentity;
            if (identity && !take(linked_->receiver).current_this) reject("foreign thread field owner");
            push({native_width});
            state_.stack.back().declared_native = true;
            state_.stack.back().origin = identity ? 1 : 0;
            return;
        }
        linked_operand(ins, ins.op);
        if (!valid_linked_internal_call(*linked_, ins, edge)) reject("invalid thread state call");
        if (edge.kind == LinkedKind::ValueCtor) {
            const auto word = take(native_width);
            if (!valid_value_ctor(*edge.target) || !word.declared_native || word.origin != 1)
                reject("invalid native thread handle source");
        } else if (edge.kind == LinkedKind::ThreadStateQuery) {
            if (take(integer).origin != 1) reject("unbound thread state handle");
        } else if (edge.kind == LinkedKind::UnsupportedBranch) {
            if (!sig.parameters.empty()) take(text);
        } else if (sig.instance || edge.target->thread_keep_alive()) {
            if (!take(linked_->receiver).current_this) reject("foreign thread state argument");
        }
        if (sig.result.kind != Kind::Void) {
            push({sig.result});
            if (edge.target && edge.target->thread_native()) state_.stack.back().origin = 1;
        }
    }

#include "vm/typed/linked_stream_apm_verify.inc"

    void linked_edge(const Instruction& ins, const LinkedEdge& binding) {
        const auto kind = binding.kind;
        const auto& sig = binding.signature;
        charge(sig.parameters.size());
        if ((linked_->thread_schedule() && ins.op == 0x28) ||
            kind == LinkedKind::ThreadYield || kind == LinkedKind::ThreadSleep ||
            kind == LinkedKind::ThreadSpin) {
            linked_operand(ins, 0x28);
            return linked_internal_call(ins, binding);
        }
        if (linked_->thread_state_frame()) return linked_thread_state_edge(ins, binding);
        if (linked_->reader_text_helper() && kind == LinkedKind::UnsupportedBranch)
            return reader_iteration_edge(ins, binding);
        if (linked_->reader_value_buffer() && kind == LinkedKind::UnsupportedBranch) {
            linked_operand(ins, 0x28);
            if (!linked_json_sequence_gate(*linked_, ins) || binding.target || binding.service || binding.exception ||
                binding.element || !binding.text.empty() || !binding.data.empty() || binding.field != LinkedField::None ||
                !indirect::equal(sig, Signature{})) reject("invalid JSON sequence branch");
            const auto self = take({Kind::JsonReaderAddress});
            if (!self.current_this || self.origin != 1) reject("invalid JSON sequence receiver");
            return;
        }
        if (linked_->json_parse_integer() || linked_->utf8_parser() || linked_->utf8_helper())
            return parser_edge(ins, binding);
        if (kind == LinkedKind::StreamMemory) return linked_stream_memory(ins, binding);
        if (linked_->current_thread() || linked_->current_thread(true)) {
            if (binding.field == LinkedField::CurrentThread) {
                linked_operand(ins, linked_->current_thread() ? 0x7e : 0x80);
                if (!valid_linked_value_edge(*linked_, ins, binding)) reject("invalid Thread static field");
                if (kind == LinkedKind::LoadField) push({sig.result});
                else take(sig.parameters.front());
                return;
            }
            linked_operand(ins, 0x28);
            if (!valid_linked_internal_call(*linked_, ins, binding)) reject("invalid current Thread call");
            if (kind == LinkedKind::Call) {
                push({sig.result});
                return;
            }
            const auto slot = pop(Use::ClearReference);
            if (slot.type != sig.parameters.front() || slot.lifetime != Lifetime::Frame ||
                slot.access != Access::Writable || slot.origin != 1 ||
                slot.slot_address != (kind == LinkedKind::ThreadHandle))
                reject("invalid Thread handle origin");
            if (kind == LinkedKind::ThreadHandle)
                push({sig.result, Lifetime::Frame, Access::Writable, false, 1});
            return;
        }
        if (linked_->synchronized_buffer() && kind == LinkedKind::UnsupportedBranch) {
            linked_operand(ins, 0x28);
            if (!valid_stream_pool_entry(*linked_, ins) || binding.target || binding.service || binding.exception ||
                binding.element || !binding.text.empty() || !binding.data.empty() || binding.field != LinkedField::None ||
                !indirect::equal(sig, Signature{})) reject("invalid synchronized buffer fallback branch");
            return;
        }
        if (kind == LinkedKind::StreamApm) return linked_stream_apm(ins, binding);
        if (kind == LinkedKind::StreamWork) {
            linked_operand(ins, ins.op);
            if (!valid_stream_work_edge(*linked_, ins, binding)) reject("invalid synchronized flush task edge");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it)
                if (take(*it).type != *it) reject("invalid synchronized flush work operand");
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (kind == LinkedKind::TaskField || kind == LinkedKind::TaskService || kind == LinkedKind::TaskInitialize)
            return linked_stream_task(ins, binding);
        if (binding.target && binding.target->task_helper()) {
            linked_operand(ins, ins.op);
            return linked_internal_call(ins, binding);
        }
        if (kind == LinkedKind::StringSlice) {
            linked_operand(ins, 0x28);
            if (!valid_string_slice_edge(*linked_, ins, binding)) reject("invalid internal substring edge");
            take(integer);
            take(integer);
            take(text);
            push({text});
            return;
        }
        if (kind == LinkedKind::StreamArray) return linked_stream_array(ins, binding);
        if (kind == LinkedKind::StreamSpan) return linked_stream_span(ins, binding);
        if (kind == LinkedKind::TypeLiteral || kind == LinkedKind::TypeFromHandle ||
            kind == LinkedKind::ObjectType || kind == LinkedKind::RuntimeTypeCast ||
            kind == LinkedKind::StreamInstance ||
            (kind == LinkedKind::TypeName && !linked_->enum_error()) || kind == LinkedKind::UnsupportedBranch ||
            kind == LinkedKind::GlobalizationMode) {
            linked_operand(ins, static_cast<uint8_t>(ins.op));
            LinkedEdge expected;
            if ((!linked_casing_service(*linked_, ins, expected) &&
                 !linked_stream_service(*linked_, ins, expected)) || expected.kind != kind ||
                expected.service != binding.service || expected.data != binding.data ||
                binding.target || binding.exception || binding.element || !binding.text.empty() ||
                binding.field != LinkedField::None || !indirect::equal(expected.signature, sig))
                reject("invalid linked type service");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                if (kind == LinkedKind::UnsupportedBranch && linked_->async_copy_override() &&
                    it->kind == Kind::ByteArray) linked_array(1, Access::ReadOnly);
                else take(*it);
            }
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (kind == LinkedKind::ConstrainedValue) {
            linked_operand(ins, 0x6f, ins.operand, ins.constraint);
            return linked_internal_call(ins, binding);
        }
        if (kind == LinkedKind::RangeComparer) {
            linked_operand(ins, sig.instance ? 0x6f : 0x28);
            return linked_internal_call(ins, binding);
        }
        if (kind != LinkedKind::FieldToken && !binding.data.empty()) reject("unexpected linked field data");
        if (native_order_frame(*linked_)) {
            linked_operand(ins, 0x28, ins.operand, ins.constraint);
            if (!valid_native_order_call(*linked_, ins, binding)) reject("invalid linked comparison target");
            apply_linked_signature(sig, binding.target);
            return;
        }
        if (linked_->reader_iteration()) return reader_iteration_edge(ins, binding);
        if (linked_->reader_ctor() || linked_->reader_writer() || linked_->json_span_empty() ||
            (linked_->json_error_helper() && kind != LinkedKind::Literal && kind != LinkedKind::ExceptionService) ||
            (linked_->json_depth_setter() && binding.target)) return reader_edge(ins, binding);
        if ((linked_->sync_factory() || linked_->sync_initializer()) && binding.target) {
            linked_operand(ins, kind == LinkedKind::ValueCtor ? 0x73 : 0x28);
            if (!valid_linked_internal_call(*linked_, ins, binding)) reject("invalid synchronized stream edge");
            if (linked_->sync_initializer()) {
                const auto self = pop(Use::ConstructorReceiver);
                if (!self.current_this || self.type != linked_->receiver || !self.uninitialized_this ||
                    !state_.needs_ctor || !binding.target->sync_initializer())
                    reject("invalid synchronized stream base receiver");
                state_.needs_ctor = false;
            } else if (kind == LinkedKind::ValueCtor) {
                if (!valid_value_ctor(*binding.target)) reject("invalid synchronized stream constructor");
                apply_signature(sig);
            } else {
                take(text);
                take(io_record::stream_type);
            }
            return;
        }
        if (kind == LinkedKind::ExceptionCtor || (binding.target && binding.target->exception_initializer())) {
            const bool create = kind == LinkedKind::ExceptionCtor;
            linked_operand(ins, create ? 0x73 : 0x28);
            const auto* target = binding.target;
            if (!target || (!create && kind != LinkedKind::Call) || binding.field != LinkedField::None ||
                binding.service || binding.exception || binding.element || !binding.text.empty() ||
                !binding.data.empty() || !linked_exception_call(*linked_, ins, *target))
                reject("invalid exception initializer edge");
            auto expected = target->function.signature;
            if (create) {
                expected.instance = false;
                expected.result = {Kind::Exception};
            }
            if (!indirect::equal(sig, expected)) reject("invalid exception initializer signature");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (create) {
                auto value = sig.result;
                if (linked_->module != target->module) {
                    // linked_exception_call resolved this MemberRef to the exact
                    // CoreLib constructor. A returned or stored object needs the
                    // caller's concrete TypeRef for ordinary assignability checks.
                    const auto parent = module_.tables.get(10, ins.operand & 0xffffffu, 0);
                    value.token = 0x01000000u | (parent >> 3);
                    const auto* name = framework_exception_name(module_, value.token);
                    if ((parent & 7u) != 1 || !name || target->function.method->type != name)
                        reject("invalid application exception type");
                }
                push({value});
                return;
            }
            const bool ctor = target->function.method->name == ".ctor";
            const auto self = pop(Use::ConstructorReceiver);
            if (!self.current_this || self.type != linked_->receiver ||
                self.uninitialized_this != ctor || state_.needs_ctor != ctor)
                reject("invalid exception constructor chain");
            if (ctor) {
                state_.needs_ctor = false;
            } else {
                if (state_.initialized_fields & 2u) reject("repeated exception HResult");
                state_.initialized_fields |= 2u;
            }
            return;
        }
        if (linked_->json_ctor()) return json_write_field(ins, binding);
        if (linked_->json_capture() && binding.target) return json_snapshot_call(ins, binding);
        switch (kind) {
        case LinkedKind::ExceptionService: {
            linked_operand(ins, sig.instance ? 0x6f : 0x28);
            Call expected;
            const auto& call = lookup(plan_.calls, ins.operand);
            if (binding.target || binding.service || binding.field != LinkedField::None ||
                binding.element || binding.exception || !binding.text.empty() ||
                !linked_exception_call(*linked_, ins, expected) || expected.method != call.method ||
                expected.owner != call.owner || expected.builtin != call.builtin || expected.id != call.id ||
                call.specialization || !indirect::equal(sig, call.signature) ||
                !indirect::equal(expected.signature, sig)) reject("invalid linked exception service");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (sig.instance) take(call.owner);
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        case LinkedKind::NewBytes: {
            linked_operand(ins, 0x8d);
            const auto& t = module_.tables;
            const auto row = ins.operand & 0xffffffu;
            const Signature allocation{{Kind::ByteArray}, {{Kind::I32}}, false};
            if (!linked_->capacity_setter() || !valid_linked_internal(*linked_) || binding.target ||
                binding.service || binding.field != LinkedField::None || binding.element || binding.exception ||
                !binding.text.empty() || !indirect::equal(allocation, sig) || ins.operand >> 24 != 2 ||
                !row || row > t.count(2) || t.get(2, row, 0) != 0x102109 ||
                t.string(t.get(2, row, 1)) != "Byte" || t.string(t.get(2, row, 2)) != "System" ||
                lookup(module_.classes, ins.operand).generic || lookup(module_.classes, ins.operand).enclosing)
                reject("invalid linked byte allocation");
            take(integer);
            push({{Kind::ByteArray}, Lifetime::Frame, Access::Writable});
            return;
        }
        case LinkedKind::ValueCtor: return linked_new_value(ins, binding);
        case LinkedKind::LoadValue: return linked_value_access(ins, binding, 0x71);
        case LinkedKind::StoreValue: return linked_value_access(ins, binding, 0x81);
        case LinkedKind::InitializeValue: return linked_value_access(ins, binding, 0xfe15);
        case LinkedKind::LoadField:
            if (binding.field == LinkedField::StringEmpty || binding.field == LinkedField::TimeSpanMaximum ||
                binding.field == LinkedField::DecimalStatic)
                return linked_value_access(ins, binding, 0x7e);
            if ((binding.field == LinkedField::TimeTicks || binding.field == LinkedField::DateNumber ||
                 binding.field == LinkedField::ClockTicks) && linked_integer_address(sig.result))
                return linked_value_access(ins, binding, 0x7c);
            if (binding.field == LinkedField::StringData ||
                (binding.field == LinkedField::OffsetDate && sig.result == linked_offset_date_address))
                return linked_value_access(ins, binding, 0x7c);
            return linked_value_access(ins, binding, 0x7b);
        case LinkedKind::StoreField:
            return linked_value_access(ins, binding, binding.field == LinkedField::DecimalStatic ? 0x80 : 0x7d);
        case LinkedKind::LittleEndian: return linked_value_access(ins, binding, 0x7e);
        case LinkedKind::ByteSpan: return linked_value_access(ins, binding, 0x73);
        case LinkedKind::TypeToken: return linked_value_access(ins, binding, 0xd0);
        case LinkedKind::HandleType: return linked_value_access(ins, binding, 0x7b);
        case LinkedKind::FieldToken:
            return linked_value_access(ins, binding, sig.result == linked_byte_handle ? 0x7f : 0xd0);
        default: break;
        }
        if (ins.op == 0x6f) {
            linked_operand(ins, 0x6f, ins.operand, ins.constraint);
            return linked_internal_call(ins, binding);
        }
        if (ins.constraint) {
            linked_operand(ins, 0x28, ins.operand, ins.constraint);
            return linked_internal_call(ins, binding);
        }
        linked_operand(ins, kind == LinkedKind::Box ? 0x8c : kind == LinkedKind::Construct ? 0x73 :
                            kind == LinkedKind::Literal ? 0x72 : 0x28);
        const bool i4_call = kind == LinkedKind::Call && borrows_i4(sig, binding.target) &&
            !(binding.target && binding.target->time_outputs());
        // A public by-value Decimal operator can also be reached by an
        // application DLL inside this graph. Replay its foreign MemberRef
        // below, while retaining the strict CoreLib definition checks.
        const auto* target = binding.target;
        const auto* method = target ? target->function.method : nullptr;
        const bool public_value = method && target->module != linked_->module && (ins.operand >> 24) == 10 &&
            (linked_decimal_family(method->type, method->name, target->slots) ||
             linked_half_operator(method->type, method->name) ||
             linked_wrapped_result(method->type, method->name)) && valid_linked_internal(*target);
        const bool decimal = public_value && target->decimal_receiver();
        if (linked_->borrowed_element_ctor() && kind != LinkedKind::AsElementReference)
            reject("invalid span constructor call");
        if ((method && method->type == "System.ArgumentOutOfRangeException" &&
             method->calling_convention == 0x10 && linked_core_module(module_)) ||
            kind == LinkedKind::StringPointer || kind == LinkedKind::StringPoolCall ||
            (linked_->string_pool_call() && target) ||
            kind == LinkedKind::CurrentManagedThreadId || linked_monitor_service(kind) || (target && target->monitor()) ||
            (target && (target->rune_encoder() || target->rune_surrogates() || target->rune_decoder())) ||
            (linked_->boxed_receiver() && (kind == LinkedKind::Format || kind == LinkedKind::Construct || linked_->boxed_load())) ||
            kind == LinkedKind::AsElementReference || kind == LinkedKind::CopyBytes ||
            kind == LinkedKind::ClearBytes || kind == LinkedKind::EmptyBytes ||
            kind == LinkedKind::CreateSpan || kind == LinkedKind::AddOffset ||
            kind == LinkedKind::ReinterpretBytes || kind == LinkedKind::WordOffset ||
            kind == LinkedKind::ByteOffset || kind == LinkedKind::ByteElementOffset ||
            kind == LinkedKind::Trigonometric || kind == LinkedKind::ModF ||
            kind == LinkedKind::Ceiling || kind == LinkedKind::Floor ||
            kind == LinkedKind::ReadUnalignedU2 ||
                kind == LinkedKind::ReadUnalignedR8 ||
            (kind == LinkedKind::Call && !i4_call && !decimal &&
             ((method && method->type == "System.ArgumentNullException" && method->name == "ThrowIfNull" &&
               (linked_->stream_transfer() || linked_->copy_validator() || linked_->string_guard())) || !by_value(sig) ||
              (target && !public_value && internal_body(*target)))) ||
            (kind == LinkedKind::Capability && internal_body(*linked_)) ||
            (kind == LinkedKind::Construct && (sig.parameters.size() != 1 ||
             (binding.service && (binding.service->type == "System.ArgumentNullException" ||
                                  binding.service->type == "System.ArgumentOutOfRangeException"))))) {
            return linked_internal_call(ins, binding);
        }
        if ((!i4_call && !decimal && !by_value(sig)) || binding.field != LinkedField::None ||
            (kind == LinkedKind::Call) != (binding.target != nullptr)) {
            reject("invalid linked edge");
        }
        if (kind == LinkedKind::Box) {
            if (linked_->local_comparer()) {
                const auto owner = local_comparer_owner(linked_->receiver);
                if (ins.operand >> 24 != 27 || binding.service || binding.element != 0x11 ||
                    sig.result != Type{Kind::BoxedStruct, owner} ||
                    sig.parameters != std::vector<Type>{{Kind::Struct, owner}} ||
                    !Shape(module_, module_.tables.blob(module_.tables.get(27, ins.operand & 0xffffffu, 0)))
                         .end({0x13, 0}))
                    reject("invalid local comparer box");
                take({Kind::Struct, owner});
                push({sig.result});
                return;
            }
            if ((ins.operand >> 24) == 2) {
                if (!valid_linked_value_edge(*linked_, ins, binding)) reject("invalid linked value box");
                apply_signature(sig);
                if (binding.element) state_.stack.back().linked_box = ins.operand;
                return;
            }
            const size_t slot = linked_->range_thrower() ? 1u : 0u;
            if ((ins.operand >> 24) != 0x1b || binding.service || !binding.element ||
                sig.parameters.size() != 1 || sig.result != root_object || slot >= linked_->slots.parameters.size() ||
                binding.element != linked_->slots.parameters[slot] || slot >= function_.signature.parameters.size() ||
                sig.parameters.front() != function_.signature.parameters[slot]) reject("invalid linked box");
            if (linked_->range_thrower() &&
                !Shape(module_, module_.tables.blob(module_.tables.get(27, ins.operand & 0xffffffu, 0)))
                     .end({0x1e, 0}))
                reject("invalid boxed range type");
        } else if (kind == LinkedKind::Literal) {
            if ((ins.operand >> 24) != 0x70 || binding.service || !sig.parameters.empty() ||
                sig.result != text) reject("invalid linked literal");
        } else {
            const auto* callee = binding.service;
            if (binding.target) {
                if (callee || !indirect::equal(sig, binding.target->function.signature)) {
                    reject("invalid linked call signature");
                }
                callee = binding.target->function.method;
            }
            if (!callee) reject("missing linked target");
            if (binding.target && (!binding.target->arguments.empty() ||
                ((ins.operand >> 24) == 10 && binding.target->module != linked_->module))) {
                if (!valid_linked_closed_call(*linked_, ins, *binding.target))
                    reject("wrong linked call identity");
                apply_linked_signature(sig, binding.target);
                return;
            }
            uint32_t token = ins.operand;
            if ((token >> 24) == 0x2b) {
                const auto coded = module_.tables.get(43, token & 0xffffffu, 0);
                if (coded & 1u) reject("unsupported linked MethodSpec owner", 5);
                token = 0x06000000u | (coded >> 1);
            }
            if ((token >> 24) == 6) {
                if (callee != &definition(token)) reject("wrong linked MethodDef");
            } else if ((token >> 24) != 10 || !binding.target) {
                reject("invalid linked target token");
            }
            if (kind == LinkedKind::Capability && (sig.result != Type{} || !sig.parameters.empty())) {
                reject("invalid folded capability");
            }
        }
        apply_linked_signature(sig, binding.target);
    }

    void call(const Instruction& ins) {
        const auto& target = lookup(plan_.calls, ins.operand);
        const auto& sig = target.signature;
        charge(sig.parameters.size());
        if (target.builtin == Builtin::LinkedLinkedList) {
            const auto* ll = plan_.dependencies && !linked_ && !function_.origin
                ? plan_.dependencies->linked_list(module_.image, target.method, ins.constraint) : nullptr;
            const bool construct = ins.op == 0x73;
            if (!ll || ll->call.id != target.id || ll->call.owner != target.owner ||
                !indirect::equal(ll->call.signature, sig) ||
                (construct ? !ll->construct : ll->construct && ins.op != 0x28) ||
                (ins.constraint != 0) != ll->constrained ||
                (ins.constraint ? (ins.operand >> 24) != 0xfd : ins.operand != target.method) ||
                plan_.image != &module_.image || plan_.external.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.sequences.count(ins.operand))
                reject("invalid linked list call");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                if (*it == Type{Kind::IntEnumerable} && !state_.stack.empty() &&
                    (state_.stack.back().type == array || state_.stack.back().type == Type{Kind::IntList} ||
                     state_.stack.back().type == Type{Kind::LinkedList, 8} ||
                     state_.stack.back().type.kind == Kind::Null)) {
                    pop();
                    continue;
                }
                take(*it);
            }
            if (construct) {
                push({target.owner});
            } else if (LinkedLinkedList::is_enumerator_entry(ll->entry)) {
                value_receiver(target.owner, false, true);
                if (sig.result.kind != Kind::Void) push({sig.result});
            } else {
                take(target.owner);
                if (sig.result.kind != Kind::Void) push({sig.result});
            }
            return;
        }
        if (target.builtin == Builtin::LinkedNullable || target.owner.kind == Kind::NullableStruct) {
            const auto* graph = plan_.dependencies && !linked_ && !function_.origin
                ? plan_.dependencies->nullable(module_.image, target.method, function_, ins.constraint) : nullptr;
            const bool construct = ins.op == 0x73;
            const bool projected = ins.constraint || !function_.method_arguments.empty() ||
                                   !function_.declaring_arguments.empty();
            if (!graph || !graph->matches(target) || (construct && !graph->constructor()) ||
                (ins.constraint != 0) != graph->dispatch() ||
                (projected ? (ins.operand >> 24) != 0xfd : ins.operand != target.method) ||
                plan_.image != &module_.image || plan_.external.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.sequences.count(ins.operand))
                reject("invalid linked nullable call");
            if (!sig.instance) {
                if (ins.constraint || construct || ins.op != 0x28 || target.method >> 24 != 43 ||
                    target.specialization || graph->callback() || graph->inherited() ||
                    !graph->equality_default() || !graph->equality_operation() ||
                    !local_nullable_enum(target.owner) || target.owner.kind != Kind::NullableNumeric ||
                    &graph->equality_default()->image() != &graph->core().image ||
                    &graph->equality_operation()->image() != &graph->core().image ||
                    graph->equality_default()->scalar_operation() ||
                    !graph->equality_operation()->scalar_operation() ||
                    local_comparer_owner(graph->equality_default()->type()) != target.owner.token ||
                    graph->equality_default()->type() != graph->equality_operation()->type() ||
                    sig.result != Type{Kind::I32} ||
                    sig.parameters != std::vector<Type>{target.owner, target.owner})
                    reject("invalid static nullable equality call");
                linked_operand(ins, 0x28, target.method);
                root_layout(target.owner);
                take(sig.parameters[1]);
                take(sig.parameters[0]);
                push({sig.result});
                return;
            }
            if (ins.constraint) {
                linked_operand(ins, 0x6f, target.method, ins.constraint, true);
                if (closed_type(module_, ins.constraint, function_.method_arguments,
                                function_.declaring_arguments) != target.owner)
                    reject("invalid nullable override scope");
            } else {
                linked_operand(ins, construct ? 0x73 : 0x28, target.method);
            }
            if (const auto* enum_op = graph->equality_operation()) {
                if (!ins.constraint || graph->callback() || graph->inherited() || graph->equality_default() ||
                    target.specialization || !local_nullable_enum(target.owner) ||
                    target.owner.kind != Kind::NullableNumeric ||
                    &enum_op->image() != &graph->core().image || !enum_op->scalar_operation() ||
                    local_comparer_owner(enum_op->type()) != target.owner.token ||
                    sig.result != Type{Kind::I32} ||
                    (!sig.parameters.empty() &&
                     (sig.parameters.size() != 1 || sig.parameters.front() != Type{Kind::Object})))
                    reject("invalid nullable enum override");
            } else if (const auto* inherited = graph->inherited()) {
                const auto compare = inherited->entry() == LinkedTypeQuery::Entry::ValueEquals;
                const auto hash = inherited->entry() == LinkedTypeQuery::Entry::ValueHash;
                if (!ins.constraint || graph->callback() || target.specialization ||
                    &inherited->image() != &graph->core().image || inherited->result_type() != sig.result ||
                    ((compare || hash) && (graph->comparison_fields().empty() || target.owner.token >> 24 != 2)) ||
                    (compare ? sig.parameters.size() != 1 || sig.parameters.front() != Type{Kind::Object}
                             : (!hash && inherited->entry() != LinkedTypeQuery::Entry::ValueDisplay) ||
                               !sig.parameters.empty()))
                    reject("invalid inherited nullable slot");
            } else if (ins.constraint) {
                const auto body = target.specialization ? target.specialization : graph->callback();
                const auto& fn = lookup(plan_.methods, body);
                if (fn.origin || fn.method != &definition(graph->callback()) ||
                    fn.owner != lookup(module_.owners, graph->callback()) ||
                    !indirect::equal(fn.signature, sig))
                    reject("invalid nullable override");
                if (graph->closed_callback()) {
                    const auto expected = graph->close_callback(module_);
                    if (!fn.method_arguments.empty() || fn.declaring_arguments != expected.declaring_arguments ||
                        fn.storage != expected.storage || fn.locals != expected.locals ||
                        constrained_value_type(module_, fn.owner, fn.declaring_arguments) !=
                            Type{Kind::Struct, target.owner.token})
                        reject("invalid closed nullable override");
                    check_static_owner(fn.owner, fn.owner_instance, expected.declaring_arguments);
                } else if (fn.owner != target.owner.token || fn.owner_instance || !fn.declaring_arguments.empty() ||
                           !fn.method_arguments.empty()) {
                    reject("invalid nullable override scope");
                }
            }
            root_layout(target.owner);
            if (!sig.parameters.empty()) take(sig.parameters.front());
            if (construct) {
                push({target.owner});
            } else {
                value_receiver(target.owner, graph->constructor(), true);
                if (!graph->constructor()) push({sig.result});
            }
            return;
        }
        if (target.builtin == Builtin::LinkedKeyValuePair) {
            const auto* graph = plan_.dependencies && !linked_ && !function_.origin
                ? plan_.dependencies->kvp(module_.image, target.method, function_) : nullptr;
            const bool construct = ins.op == 0x73;
            const bool projected = !function_.method_arguments.empty() || !function_.declaring_arguments.empty();
            if (!graph || !graph->matches(target) || (construct && !graph->constructs()) ||
                (!construct && ins.op != 0x28) || ins.constraint || ins.tail ||
                (projected ? (ins.operand >> 24) != 0xfd : ins.operand != target.method) ||
                plan_.image != &module_.image || plan_.external.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.sequences.count(ins.operand))
                reject("invalid linked KeyValuePair call");
            linked_operand(ins, construct ? 0x73 : 0x28, target.method);
            const auto pair_t = graph->pair_type();
            if (pair_t.kind == Kind::ClosedPair) root_layout(pair_t);
            using Op = LinkedKeyValuePair::Op;
            switch (graph->op()) {
            case Op::Create:
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                push({sig.result});
                return;
            case Op::Ctor:
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                if (construct) {
                    push({target.owner});
                } else {
                    const auto recv = take(value_address(target.owner), true);
                    if (recv.access != Access::Writable || recv.lifetime == Lifetime::None)
                        reject("KeyValuePair constructor requires writable receiver");
                    assign_pointee(recv, target.owner);
                }
                return;
            case Op::Key:
            case Op::Value: {
                const auto recv = take(value_address(target.owner), false);
                if (recv.lifetime == Lifetime::None) reject("invalid KeyValuePair receiver");
                push({sig.result});
                return;
            }
            case Op::Deconstruct: {
                struct PendingOut {
                    Slot ref;
                    Type assign_type;
                };
                PendingOut outs[2]{};
                for (int i = 1; i >= 0; --i) {
                    const Type expected = sig.parameters.at(static_cast<size_t>(i));
                    const Type pointee = i == 0 ? graph->key_type() : graph->val_type();
                    if (expected.kind == Kind::ReferenceAddress) {
                        const auto dest = pop(Use::ClearReference);
                        if (dest.type != expected || dest.access != Access::Writable ||
                            dest.lifetime == Lifetime::None)
                            reject("invalid KeyValuePair reference output");
                        if (dest.origin && (dest.origin > declared_.size() || declared_[dest.origin - 1] != pointee))
                            reject("KeyValuePair reference output type mismatch");
                        outs[i] = {dest, pointee};
                    } else if ((expected.kind == Kind::ByRef || expected.kind == Kind::NativeAddress) &&
                               (expected.token >> 24) == 2u) {
                        const auto dest = take(expected, true);
                        if (dest.access != Access::Writable || dest.lifetime == Lifetime::None)
                            reject("invalid KeyValuePair enum output");
                        outs[i] = {dest, Type{pointee.kind}};
                    } else if (expected.kind == Kind::ByRef || expected.kind == Kind::NativeAddress) {
                        const auto dest = take_declared(expected, true);
                        if (dest.access != Access::Writable || dest.lifetime == Lifetime::None)
                            reject("invalid KeyValuePair scalar output");
                        outs[i] = {dest, Type{pointee.kind}};
                    } else {
                        const auto dest = take(expected, true);
                        if (dest.access != Access::Writable || dest.lifetime == Lifetime::None)
                            reject("invalid KeyValuePair value output");
                        outs[i] = {dest, pointee};
                    }
                }
                const auto recv = take(value_address(target.owner), false);
                if (recv.lifetime == Lifetime::None) reject("invalid KeyValuePair deconstruct receiver");
                for (const auto& out : outs) assign_pointee(out.ref, out.assign_type);
                return;
            }
            }
            return;
        }
        if (target.builtin == Builtin::LinkedArraySegment) {
            const auto* graph = plan_.dependencies && !linked_ && !function_.origin
                ? plan_.dependencies->array_segment(module_.image, target.method, function_, ins.constraint) : nullptr;
            const bool construct = ins.op == 0x73;
            const bool projected = ins.constraint || !function_.method_arguments.empty() ||
                                   !function_.declaring_arguments.empty();
            if (!graph || !graph->matches(target) || (construct && !graph->constructor()) ||
                (ins.constraint != 0) != graph->dispatch() ||
                (projected ? (ins.operand >> 24) != 0xfd : ins.operand != target.method) ||
                plan_.image != &module_.image || plan_.external.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.sequences.count(ins.operand))
                reject("invalid linked array segment call");
            if (ins.constraint) {
                linked_operand(ins, 0x6f, target.method, ins.constraint, true);
                if (closed_type(module_, ins.constraint, function_.method_arguments,
                                function_.declaring_arguments) != target.owner)
                    reject("invalid array segment override scope");
            } else {
                linked_operand(ins, construct ? 0x73 : 0x28, target.method);
            }
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (construct) {
                push({target.owner});
            } else {
                if (sig.instance) value_receiver(target.owner, graph->constructor(), true);
                if (sig.result.kind != Kind::Void) push({sig.result});
            }
            return;
        }
        if (target.builtin == Builtin::ModuleStatic) {
            linked_operand(ins, 0x28);
            if (linked_ || target.method != ins.operand || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                !valid_module_static(module_, plan_, target)) reject("invalid module static binding");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            push({sig.result});
            return;
        }
        const auto* pairs = !linked_ && plan_.dependencies && (ins.operand >> 24) == 10
            ? plan_.dependencies->pair_collection(module_.image, ins.operand) : nullptr;
        if (pairs || (target.builtin == Builtin::IntMap && target.id == PairCollection::id)) {
            linked_operand(ins, 0x6f);
            if (!pairs || target.method != ins.operand || target.specialization || target.builtin != Builtin::IntMap ||
                target.id != PairCollection::id || target.owner != PairCollection::contract ||
                plan_.image != &module_.image || plan_.external.count(ins.operand) || plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || !indirect::equal(sig, pairs->signature))
                reject("invalid dictionary pair collection binding");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (!state_.stack.empty() && !accepts(PairCollection::contract, state_.stack.back().type))
                reject("unsupported dictionary pair collection receiver", 5);
            take(PairCollection::contract);
            if (sig.result != Type{}) push({sig.result});
            return;
        }
        const auto* set_slot = !linked_ && plan_.dependencies && (ins.operand >> 24) == 10
            ? plan_.dependencies->set_slot(module_.image, ins.operand) : nullptr;
        const bool set_only = target.builtin == Builtin::IntList && target.id == SetSlot::id;
        const bool set_receiver = set_slot && state_.stack.size() > sig.parameters.size() &&
            state_.stack[state_.stack.size() - sig.parameters.size() - 1].type.kind == Kind::IntHashSet;
        if (set_only || set_receiver || (set_slot && !set_slot->shared())) {
            linked_operand(ins, 0x6f);
            if (!set_slot || target.method != ins.operand || target.specialization ||
                plan_.image != &module_.image || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand) || !indirect::equal(sig, set_slot->signature))
                reject("invalid set interface binding");
            const auto graph = plan_.linked_calls.find(ins.operand);
            if (set_slot->contract == set_interface::counted) {
                if (graph == plan_.linked_calls.end() || !graph->second || target.id ||
                    target.builtin != Builtin::None || target.owner != Type{} ||
                    !graph->second->matches(plan_.dependencies.get(), module_.image, ins.operand, function_) ||
                    !graph->second->root().list_receiver() || !valid_linked_internal(graph->second->root()))
                    reject("invalid shared read-only count binding");
            } else if (set_slot->contract == set_interface::collection) {
                const auto original = bind_call(module_, ins.operand, method_.token);
                if (graph != plan_.linked_calls.end() || target.builtin != Builtin::IntMap ||
                    target.owner != Type{Kind::IntMap, map_collection} || target.id != original.id ||
                    target.builtin != original.builtin || target.owner != original.owner)
                    reject("invalid shared mutable collection binding");
            } else if (!set_only || target.owner != set_slot->contract || graph != plan_.linked_calls.end()) {
                reject("wrong set interface operation");
            }
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (!state_.stack.empty() && state_.stack.back().type == Type{Kind::IntSortedSet})
                reject("unsupported set interface receiver", 5);
            take(set_slot->contract);
            if (sig.result != Type{}) push({sig.result});
            return;
        }
        const auto* list_collection = !linked_ && plan_.dependencies && (ins.operand >> 24) == 10
            ? plan_.dependencies->list_add(module_.image, ins.operand) : nullptr;
        const bool list_collection_receiver = list_collection && target.builtin == Builtin::IntMap &&
            target.owner == Type{Kind::IntMap, map_collection} &&
            state_.stack.size() > sig.parameters.size() &&
            state_.stack[state_.stack.size() - sig.parameters.size() - 1].type.kind == Kind::IntList;
        if (list_collection_receiver) {
            linked_operand(ins, 0x6f);
            const auto original = bind_call(module_, ins.operand, method_.token);
            if (target.method != ins.operand || target.specialization || plan_.image != &module_.image ||
                plan_.external.count(ins.operand) || plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || list_collection->constructs() ||
                list_collection->element() != 8 || !indirect::equal(sig, list_collection->signature()) ||
                target.id != original.id || target.builtin != original.builtin || target.owner != original.owner ||
                list_interface::receiver(module_, ins.operand) != list_interface::collection)
                reject("invalid shared list collection binding");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            take(list_interface::collection);
            if (sig.result != Type{}) push({sig.result});
            return;
        }
        // A changed operation tag must not redirect a verified MethodSpec
        // to the older integer-array path (or to another unrelated builtin).
        const bool array_projection = ins.operand >> 24 == 0xfc;
        const auto array_token = array_projection && ins.op == 0x28 && !ins.constraint && !ins.tail && !linked_
            ? source_token(ins) : ins.operand;
        const auto* array_scope = LinkedArrayEmpty::scope(function_);
        const auto* factory = plan_.dependencies && (array_token >> 24) == 43
            ? plan_.dependencies->array_empty(module_.image, array_token, array_scope) : nullptr;
        const auto* pool = plan_.dependencies && !linked_ && ins.operand >> 24 == 10
            ? plan_.dependencies->thread_pool(module_.image, ins.operand) : nullptr;
        if (pool || target.builtin == Builtin::LinkedThreadPool) {
            linked_operand(ins, 0x28);
            if (!pool || linked_ || plan_.image != &module_.image || target.method != ins.operand ||
                target.builtin != Builtin::LinkedThreadPool || target.id || target.specialization ||
                target.owner != Type{} || !indirect::equal(sig, pool->signature()) ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand)) reject("invalid ThreadPool call");
            const auto& callback = lookup(plan_.delegate_signatures, sig.parameters.front().token);
            if (!indirect::equal(callback, Signature{{}, {{Kind::Object}}, true}))
                reject("invalid WaitCallback signature");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedExitCode || target.builtin == Builtin::LinkedCurrentManagedThreadId) {
            linked_operand(ins, 0x28);
            if (linked_ || plan_.image != &module_.image || !plan_.dependencies ||
                !plan_.dependencies->matches_environment_service(module_.image, ins.operand, target) ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand)) reject("invalid Environment service site");
            if (sig.parameters.empty()) push({sig.result});
            else take(sig.parameters.front());
            return;
        }
        if (target.builtin == Builtin::LinkedJitInfo || target.builtin == Builtin::LinkedMarshalCleanup) {
            linked_operand(ins, 0x28);
            if (linked_ || plan_.image != &module_.image || !plan_.dependencies ||
                !plan_.dependencies->matches_runtime_service(module_.image, ins.operand, target) ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand)) reject("invalid runtime InternalCall service site");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (sig.result != Type{}) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedTimeDefault) {
            const auto* getter = plan_.dependencies
                ? plan_.dependencies->time_default(module_.image, ins.operand) : nullptr;
            TimeComparerRequest site;
            if (linked_ || !getter || !site.read(module_, ins.operand) ||
                site.receiver != getter->type() || target.method != ins.operand ||
                target.id || target.specialization || plan_.image != &module_.image ||
                plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand))
                reject("invalid closed comparer site");
            linked_operand(ins, site.getter() || site.factory() ? 0x28 : 0x6f);
            if (site.factory() != getter->factory()) reject("wrong comparison factory binding");
            if (site.factory()) {
                // A null-only call need not have a closed delegate TypeSpec.
                auto callback = int_delegate_spec(module_, "Comparison`1");
                if (callback == Type{}) callback = {Kind::Null};
                if (getter->scalar_operation() || sig.instance || target.owner != Type{} ||
                    sig.result != int_order_slot || sig.parameters != std::vector<Type>{callback} ||
                    !indirect::equal(sig, getter->call(ins.operand).signature))
                    reject("invalid comparison factory call");
                take(callback);
            } else if (getter->scalar_operation()) {
                const auto storage = site.enum_tag ? site.enum_tag : site.ordering_tag();
                const Type input = site.nullable_tag() ? nullable_order_argument(site.receiver) :
                                   Type{storage >= 10 ? Kind::I64 : Kind::I32};
                const auto& field_image = site.enum_tag ? module_.image : getter->image();
                if ((!storage && !site.nullable_tag()) || site.getter() || !sig.instance ||
                    &getter->field_image() != &field_image || target.owner != site.receiver ||
                    sig.parameters != std::vector<Type>(site.hash() ? 1u : 2u, input) ||
                    sig.result != integer || !indirect::equal(sig, getter->call(ins.operand).signature))
                    reject("invalid closed scalar comparer call");
                for (const auto parameter : sig.parameters) take(parameter);
                const bool view = order_interface(module_, site);
                if (view != (plan_.overrides.count(ins.operand) != 0)) reject("invalid ordering dispatch map");
                const auto concrete = site.ordering_tag() == 8 ? int_order_slot : site.receiver;
                take(view ? order_interface_type(site.receiver) : concrete);
            } else if (!site.getter() || sig.instance || target.owner != Type{} ||
                       !sig.parameters.empty() || sig.result != getter->type())
                reject("invalid comparer default site");
            push({sig.result});
            return;
        }
        if (factory || target.builtin == Builtin::LinkedArrayEmpty) {
            linked_operand(ins, 0x28, array_token);
            if (!factory || target.builtin != Builtin::LinkedArrayEmpty || linked_ ||
                plan_.image != &module_.image || target.method != array_token ||
                array_projection != (array_scope != nullptr) ||
                !plan_.reference_statics || plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != Type{} || target.id || target.specialization || sig.instance ||
                !sig.parameters.empty() || sig.result != factory->type())
                reject("invalid linked array factory");
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedSpanTransfer) {
            const bool create = ins.op == 0x73;
            linked_operand(ins, create ? 0x73 : ins.op == 0x6f ? 0x6f : 0x28, target.method);
            const auto* graph = plan_.dependencies ?
                plan_.dependencies->span_transfer(module_.image, target.method, target.id) : nullptr;
            SpanTransferRequest expected;
            if (!graph || linked_ || (ins.operand >> 24) != 0xfc || plan_.image != &module_.image ||
                !SpanTransferRequest::parse(module_, target.method, function_.method_arguments,
                                            function_.declaring_arguments, expected) ||
                !same_binding(target, expected.binding()) || !same_binding(target, graph->request().binding()) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand)) reject("invalid linked span transfer");
            if (create && expected.operation != SpanTransferRequest::Operation::MemoryCtor)
                reject("invalid memory constructor");
            if (expected.string_copy()) {
                // Destination storage is consumed synchronously and cannot escape.
                if (expected.string_to_span()) take({Kind::CharSpan});
                take({Kind::String});
                if (sig.result.kind != Kind::Void) push({sig.result});
                return;
            }
            if (ins.op == 0x6f) reject("invalid span transfer opcode");
            if (expected.subarray()) {
                if (!plan_.reference_statics) reject("missing subarray static scope");
                take({Kind::RangeValue});
                const auto source_array = take({expected.element.array});
                if (source_array.lifetime == Lifetime::Frame || source_array.slot_address || source_array.machine_field)
                    reject("invalid subarray storage lifetime");
                push({sig.result});
                return;
            }
            if (expected.interval()) {
                if (expected.arity) take({Kind::I32});
                if (expected.range_receiver() && !state_.stack.empty() &&
                    state_.stack.back().type == span_element_address(Kind::RangeValue)) {
                    const auto ref = pop();
                    if (ref.origin || ref.lifetime != Lifetime::Frame) reject("invalid range element receiver");
                } else {
                    value_receiver(target.owner, false);
                }
                push({sig.result});
                return;
            }
            if (expected.memory()) {
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                    const auto argument = take(*it);
                    if (argument.lifetime == Lifetime::Frame || argument.slot_address || argument.machine_field)
                        reject("invalid memory storage lifetime");
                }
                if (create) push({target.owner});
                else {
                    if (sig.instance) value_receiver(target.owner,
                        expected.operation == SpanTransferRequest::Operation::MemoryCtor);
                    // Only arrays, immutable strings and manager-owned values
                    // reach this projection. No borrowed frame address escapes.
                    if (sig.result.kind != Kind::Void) push({sig.result, Lifetime::External});
                }
                return;
            }
            auto backing = Lifetime::External;
            for (size_t n = sig.parameters.size(); n; --n) {
                const auto argument = take(sig.parameters[n - 1]);
                if (argument.lifetime == Lifetime::Frame) backing = Lifetime::Frame;
            }
            if (sig.instance) backing = span_receiver(target.owner, false);
            if (graph->request().view()) push({sig.result, backing});
            else if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        const auto* value_awaiter = plan_.dependencies && !linked_ && (ins.operand >> 24) == 10
            ? plan_.dependencies->value_awaiter(module_.image, ins.operand) : nullptr;
        if (value_awaiter || target.builtin == Builtin::LinkedValueAwaiter) {
            const bool construct_value = value_awaiter && value_awaiter->initializes();
            linked_operand(ins, construct_value && ins.op == 0x73 ? 0x73 : 0x28);
            if (!value_awaiter || linked_ || plan_.image != &module_.image ||
                !value_awaiter->matches(target, ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand))
                reject("invalid linked value awaiter site");
            if (value_awaiter->completed()) {
                push({sig.result});
                return;
            }
            if (construct_value) {
                take(value_awaiter->argument());
                if (ins.op == 0x73) push({target.owner});
                else value_receiver(target.owner, true);
                return;
            }
            if (async_result_value(target.owner) && !state_.stack.empty() &&
                state_.stack.back().access == Access::ReadOnly) {
                const auto ref = take(value_address(target.owner));
                if (ref.machine_field || ref.origin || ref.slot_address || ref.lifetime != Lifetime::External)
                    reject("invalid linked value task borrow");
            } else {
                value_receiver(target.owner, false);
            }
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedVectorIO) {
            linked_operand(ins, 0x28);
            const auto* graph = plan_.dependencies ? plan_.dependencies->vector_io(module_.image, ins.operand) : nullptr;
            if (!graph || plan_.image != &module_.image || !graph->matches(target, ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand)) reject("invalid linked vector memory site");
            if (graph->copy()) {
                take(sig.parameters.front());
                value_receiver(graph->vector(), false);
                if (graph->attempt()) push({sig.result});
                return;
            }
            if (graph->indexed()) take(sig.parameters.back());
            const bool frame = stack_pointer();
            const auto pointer = take({frame ? Kind::StackPtr : graph->address_kind()});
            if ((!frame && (graph->address_kind() == Kind::StackPtr || pointer.lifetime != Lifetime::External ||
                            pointer.slot_address || pointer.machine_field)) ||
                (frame && pointer.lifetime != Lifetime::Frame) ||
                (!graph->load() && pointer.access != Access::Writable))
                reject("invalid vector memory pointer");
            if (graph->load()) push({sig.result});
            else take(sig.parameters.front());
            return;
        }
        if (target.builtin == Builtin::LinkedBinaryPrimitives) {
            linked_operand(ins, 0x28);
            const auto* graph = plan_.dependencies
                ? plan_.dependencies->binary_primitive(module_.image, ins.operand) : nullptr;
            if (!graph || linked_ || plan_.image != &module_.image ||
                !same_binding(target, graph->call(ins.operand)) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand))
                reject("invalid linked binary primitive site");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                if (it->kind == Kind::NativeAddress) {
                    const auto address = take(*it, true);
                    if (!address.slot_address || !address.origin || address.access != Access::Writable)
                        reject("binary output requires a writable numeric slot");
                    state_.variables.at(address.origin - 1) = {declared_.at(address.origin - 1)};
                } else if (it->kind == Kind::ByRef) {
                    const auto address = take(*it, true);
                    if (address.access != Access::Writable) reject("readonly output parameter", 5);
                    if (it->token && !address.slot_address) reject("output requires a variable address");
                    if (address.origin) state_.variables.at(address.origin - 1) = {integer};
                    else if (address.out_argument) state_.variables.at(address.out_argument - 1).out_written = true;
                } else {
                    take(*it);
                }
            }
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedStopwatch) {
            const auto* sw = plan_.dependencies ? plan_.dependencies->stopwatch(module_.image, ins.operand) : nullptr;
            if (!sw || sw->is_field() || plan_.image != &module_.image || target.method != ins.operand || target.id ||
                target.specialization || plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand) || target.owner != sw->receiver() || !plan_.reference_statics ||
                !indirect::equal(sw->signature(), sig))
                reject("invalid linked Stopwatch site");
            linked_operand(ins, sw->constructs() ? 0x73 :
                           sw->instance() ? (ins.op == 0x28 ? 0x28 : 0x6f) : 0x28);
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (sw->instance()) take(target.owner);
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedEnvironment) {
            const auto* env = plan_.dependencies
                ? plan_.dependencies->environment_readonly(module_.image, ins.operand) : nullptr;
            if (!env || plan_.image != &module_.image || target.method != ins.operand || target.id ||
                target.specialization || target.owner != Type{} || sig.instance || !sig.parameters.empty() ||
                !plan_.reference_statics || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand) || plan_.sequences.count(ins.operand) ||
                !indirect::equal(env->signature(), sig))
                reject("invalid linked Environment site");
            linked_operand(ins, 0x28);
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedRecord) {
            const auto* record = plan_.dependencies ? plan_.dependencies->record(module_.image, ins.operand) : nullptr;
            if (!record || plan_.image != &module_.image || target.method != ins.operand || target.id ||
                target.specialization || plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand) || target.owner != record->receiver() ||
                (record->interface_call() ? !clone_contract(target.owner)
                                          : !record_reference(target.owner) && target.owner != text) ||
                !indirect::equal(record->signature(), sig))
                reject("invalid linked record site");
            linked_operand(ins, record->interface_call() ? 0x6f :
                           record->constructs() ? 0x73 : ins.op == 0x28 ? 0x28 : 0x6f);
            for (const auto& [type, method] : record->overrides()) {
                const auto& body = lookup(plan_.methods, method);
                if (!allowed_instance(module_, type) || !body.method || body.method->token != method ||
                    !body.signature.instance || !body.signature.parameters.empty() ||
                    !accepts(root_object, body.signature.result))
                    reject("invalid imported interface implementation");
            }
            if (!record->constructs()) take(target.owner);
            push({record->constructs() ? target.owner : sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedDecimalCalc) {
            linked_operand(ins, 0x28);
            const auto* calc = plan_.dependencies ? plan_.dependencies->decimal_calc(module_.image, ins.operand) : nullptr;
            if (!calc || linked_ || plan_.image != &module_.image || !calc->matches(target, ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand)) reject("invalid linked decimal calculation site");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedRandom) {
            const auto* random = plan_.dependencies ? plan_.dependencies->random_call(module_.image, ins.operand) : nullptr;
            if (!random || plan_.image != &module_.image || target.method != ins.operand || target.id ||
                target.specialization || plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand) || target.owner != Type{Kind::RandomValue} ||
                !indirect::equal(random->signature(), sig))
                reject("invalid linked random site");
            linked_operand(ins, random->constructs() ? 0x73 : ins.op == 0x28 ? 0x28 : 0x6f);
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (!random->constructs()) take(target.owner);
            if (random->constructs()) push({target.owner});
            else if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedTypeQuery) {
            const auto* query = plan_.dependencies ? plan_.dependencies->type_query(module_.image, ins.operand) : nullptr;
            if (!query || plan_.image != &module_.image || target.method != ins.operand || target.id ||
                target.specialization || plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                plan_.sequences.count(ins.operand)) reject("invalid linked type query site");
            const auto instance = query->instance();
            const auto type = query->operand_type();
            // Roslyn emits call for the nonvirtual overload on typeof(T)
            // and callvirt for an ordinary Type variable.
            const bool direct = query->allows_direct_call() && ins.op == 0x28;
            linked_operand(ins, instance && !direct ? 0x6f : 0x28);
            if (query->factory()) {
                std::vector<Type> parameters;
                Type result{Kind::Delegate};
                if (query->generic_factory()) {
                    result.token = LinkedTypeQuery::delegate_argument(module_, ins.operand);
                    const auto prepared = plan_.delegate_signatures.find(result.token);
                    if (prepared == plan_.delegate_signatures.end()) reject("unprepared delegate factory");
                    if (embedded_delegate(result.token)) {
                        Signature exact;
                        if (!reflective_delegate_signature(module_, result.token, exact) ||
                            !indirect::equal(exact, prepared->second))
                            reject("invalid embedded delegate signature");
                    }
                } else parameters.push_back(type);
                if (query->takes_target()) parameters.push_back(root_object);
                if (!sig.instance || target.owner != Type{Kind::MethodInfo} ||
                    sig.result != result || sig.parameters != parameters) reject("invalid delegate factory signature");
                if (query->takes_target()) take(root_object);
                if (!query->generic_factory()) take(type);
                take({Kind::MethodInfo});
                push({result});
                return;
            }
            if (query->searches()) {
                if (!sig.instance || target.owner != type || sig.result != query->result_type() ||
                    sig.parameters != query->search_parameters()) reject("invalid reflected overload signature");
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                take(type);
                push({sig.result});
                return;
            }
            if (query->takes_types()) {
                if (!sig.instance || target.owner != type || sig.result != type ||
                    sig.parameters != std::vector<Type>{query->type_array()})
                    reject("invalid generic construction signature");
                take(query->type_array());
                take(type);
                push({type});
                return;
            }
            if (sig.instance != instance || sig.result != query->result_type() ||
                target.owner != (instance ? type : Type{}) ||
                sig.parameters != (instance ? std::vector<Type>{} : std::vector<Type>{type}))
                reject("invalid linked type query signature");
            if (instance && !state_.stack.empty() && state_.stack.back().type == member_query::method &&
                query->accepts_receiver(Kind::MethodInfo)) take(member_query::method);
            else take(type);
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::ImageQuery && target.id == ParameterInvocation::operation) {
            linked_operand(ins, 0x6f);
            const auto* edge = plan_.dependencies ? plan_.dependencies->parameter_site(module_.image, ins.operand) : nullptr;
            if (!edge || linked_ || plan_.image != &module_.image || target.method != ins.operand ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand) || target.specialization)
                reject("invalid parameter query");
            const auto expected = edge->call(ins.operand);
            if (target.owner != expected.owner || !indirect::equal(sig, expected.signature))
                reject("invalid parameter signature");
            if (edge->method_parameters() && !state_.stack.empty() && state_.stack.back().type == member_query::ctor)
                take(member_query::ctor);
            else take(target.owner);
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::ImageQuery && target.id == PropertyInvocation::operation) {
            linked_operand(ins, 0x6f);
            const auto* edge = plan_.dependencies ? plan_.dependencies->property_site(module_.image, ins.operand) : nullptr;
            if (!edge || linked_ || plan_.image != &module_.image || target.method != ins.operand ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand) || target.owner != Type{Kind::ReflectedProperty} ||
                target.specialization || !indirect::equal(sig, edge->call(ins.operand).signature))
                reject("invalid reflected property invocation");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            take(target.owner);
            if (!edge->write()) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedManifest) {
            linked_operand(ins, 0x6f);
            const auto row = module_.tables.get(10, ins.operand & 0xffffffu, 0);
            const auto* graph = plan_.dependencies ? plan_.dependencies->manifest(module_.image, ins.operand) : nullptr;
            if (plan_.image != &module_.image || !plan_.dependencies || target.method != ins.operand ||
                !graph || plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                (row & 7u) != 1 || !runtime_type(module_, row >> 3, "Assembly", "System.Reflection") ||
                target.owner != Type{Kind::AssemblyContext, 0x01000000u | (row >> 3)} ||
                target.specialization || target.id || !sig.instance || sig.result != io_record::stream_type ||
                (graph->namespaced() ? sig.parameters != std::vector<Type>{{Kind::RuntimeType}, {Kind::String}}
                                     : sig.parameters != std::vector<Type>{{Kind::String}}))
                reject("invalid linked manifest call");
            take({Kind::String});
            if (graph->namespaced()) take({Kind::RuntimeType});
            take(target.owner);
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedPath) {
            linked_operand(ins, 0x28);
            const auto* graph = plan_.dependencies ? plan_.dependencies->path(module_.image, ins.operand) : nullptr;
            if (plan_.image != &module_.image || !plan_.dependencies || target.method != ins.operand ||
                !graph || plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != Type{} || target.specialization || target.id ||
                !indirect::equal(graph->signature(), sig))
                reject("invalid linked path call");
            Lifetime lifetime = Lifetime::None;
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                if (it->kind == Kind::ByRef) {
                    const auto address = take(*it, true);
                    if (address.access != Access::Writable) reject("readonly output parameter", 5);
                    if (address.origin) state_.variables.at(address.origin - 1) = {integer};
                    continue;
                }
                const auto actual = take(*it);
                if (actual.lifetime == Lifetime::Frame) lifetime = Lifetime::Frame;
            }
            push({sig.result, sig.result.kind == Kind::ReadOnlyCharSpan ? lifetime : Lifetime::None});
            return;
        }
        if (target.builtin == Builtin::LinkedCrypto) {
            linked_operand(ins, 0x28);
            const auto* graph = plan_.dependencies ? plan_.dependencies->crypto(module_.image, ins.operand) : nullptr;
            if (plan_.image != &module_.image || !plan_.dependencies || target.method != ins.operand ||
                !graph || plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != Type{} || target.specialization || target.id || sig.instance ||
                !indirect::equal(sig, graph->signature()))
                reject("invalid linked crypto call");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            if (sig.result != Type{}) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::LinkedTypeTest) {
            linked_operand(ins, 0x6f);
            if (plan_.image != &module_.image || !plan_.dependencies || target.method != ins.operand ||
                !plan_.dependencies->type_test(module_.image, ins.operand) || plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != Type{Kind::RuntimeType} || target.specialization || target.id ||
                !sig.instance || sig.result != integer || sig.parameters != std::vector<Type>{root_object})
                reject("invalid linked runtime type test");
            const auto actual = pop().type;
            if (actual.kind == Kind::StructArray) check_declared_type(actual);
            if (!reference(actual) && !typed_reference_vector(actual) && !struct_array_handle(actual) &&
                !rectangular_type(actual) && actual != Type{Kind::SystemArray} &&
                (actual.token || !array_identity(static_cast<uint32_t>(actual.kind))))
                reject("unsupported runtime type test object");
            take({Kind::RuntimeType});
            push({integer});
            return;
        }
        if (target.builtin == Builtin::Builder && target.id == LinkedBuilderAppend::id) {
            linked_operand(ins, ins.op == 0x28 ? 0x28 : 0x6f);
            const auto* append = plan_.dependencies ?
                plan_.dependencies->builder_append(module_.image, ins.operand) : nullptr;
            if (plan_.image != &module_.image || !append || target.method != ins.operand ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != Type{Kind::Builder} || target.specialization || !sig.instance ||
                !indirect::equal(sig, append->call_signature()))
                reject("invalid linked StringBuilder binding");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            take({Kind::Builder});
            if (sig.result.kind != Kind::Void) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::ImageQuery && target.id == MethodInvocation::operation) {
            linked_operand(ins, 0x6f);
            const auto* edge = plan_.dependencies ? plan_.dependencies->invocation(module_.image, ins.operand) : nullptr;
            if (!edge || linked_ || plan_.image != &module_.image || target.method != ins.operand ||
                plan_.sequences.count(ins.operand) || plan_.linked_calls.count(ins.operand) ||
                plan_.external.count(ins.operand) || target.owner != Type{Kind::MethodInfo} || target.specialization ||
                !indirect::equal(sig, edge->call(ins.operand).signature))
                reject("invalid reflected method invocation");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            take(target.owner);
            push({sig.result});
            return;
        }
        if (target.builtin == Builtin::IntList && target.id == static_cast<uint32_t>(ListOp::LinkedSpan)) {
            linked_operand(ins, 0x28);
            if (plan_.image != &module_.image || !plan_.dependencies || target.method != ins.operand ||
                !plan_.dependencies->list_span(module_.image, ins.operand) || plan_.sequences.count(ins.operand) ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != Type{} || target.specialization || sig.instance || sig.result != Type{Kind::Span} ||
                sig.parameters != std::vector<Type>{{Kind::IntList}})
                reject("invalid linked list span binding");
            take({Kind::IntList});
            push({sig.result, Lifetime::Frame});
            return;
        }
        if (target.builtin == Builtin::ArrayFill && target.id == 1) {
            linked_operand(ins, 0x28);
            const auto* fill = plan_.dependencies
                ? plan_.dependencies->array_fill(module_.image, ins.operand) : nullptr;
            if (!fill || !indirect::equal(fill->signature(), sig) ||
                plan_.image != &module_.image || target.method != ins.operand || (ins.operand >> 24) != 43 ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != Type{} || target.specialization || sig.instance ||
                sig.result != Type{} || sig.parameters.size() != 4)
                reject("invalid linked array fill");
            take(sig.parameters[3]);
            take(sig.parameters[2]);
            const auto expected_value = sig.parameters[1];
            if (expected_value == root_object && !state_.stack.empty() &&
                state_.stack.back().type.kind == Kind::WeakTarget &&
                root_bind::reference(state_.stack.back().type)) {
                pop();
            } else {
                const auto actual = take(expected_value).type;
                const bool local_box = !linked_ && actual.kind == Kind::BoxedStruct && (actual.token >> 24) == 2;
                const bool exception = !linked_ && actual.kind == Kind::Exception;
                if (expected_value == root_object && !local_box && actual.kind != Kind::Object &&
                    actual != text && actual != array && actual.kind != Kind::Null && !exception)
                    reject("unsupported object array fill element", 5);
            }
            take(sig.parameters[0]);
            return;
        }
        if (target.builtin == Builtin::IntList && target.id == static_cast<uint32_t>(ListOp::LinkedStack)) {
            const auto* stack = plan_.dependencies ? plan_.dependencies->stack_call(module_.image, ins.operand) : nullptr;
            const bool construct = stack && stack->constructs() && ins.op == 0x73;
            linked_operand(ins, construct ? 0x73 : ins.op == 0x28 ? 0x28 : 0x6f);
            if (plan_.image != &module_.image || !stack || target.method != ins.operand ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != stack->owner() || target.specialization || !sig.instance ||
                stack->constructs() != construct || !indirect::equal(stack->signature(), sig))
                reject("invalid linked stack binding");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                if (it->kind == Kind::ReferenceAddress) {
                    const Type cell_type = it->token ? root_object : text;
                    const auto address = pop(Use::ClearReference);
                    if (address.type != *it || address.access != Access::Writable || !address.origin ||
                        address.origin > declared_.size() || declared_[address.origin - 1] != cell_type)
                        reject("invalid linked stack out reference slot");
                    Slot written{cell_type};
                    if (cell_type == root_object) {
                        written.may_be_boxed = true;
                        written.may_be_exception = true;
                    }
                    auto& var = state_.variables.at(address.origin - 1);
                    if (var.type.kind == Kind::Void) var = written;
                    else join(var, written, il_);
                    if (address.out_argument) state_.variables.at(address.out_argument - 1).out_written = true;
                    else if (parameters_.output(address.origin - 1)) var.out_written = true;
                } else if (it->kind == Kind::ByRef || it->kind == Kind::NativeAddress) {
                    const auto address = take(*it, true);
                    if (address.access != Access::Writable) reject("linked stack out argument requires writable address");
                    if (address.origin && state_.variables.at(address.origin - 1).type.kind == Kind::Void) {
                        state_.variables.at(address.origin - 1) =
                            Slot{it->kind == Kind::ByRef ? integer : Type{Kind::I64}};
                    }
                    if (address.out_argument) state_.variables.at(address.out_argument - 1).out_written = true;
                    else if (address.origin && parameters_.output(address.origin - 1))
                        state_.variables.at(address.origin - 1).out_written = true;
                } else {
                    take(*it);
                }
            }
            if (construct) {
                push({stack->owner()});
                return;
            }
            take(stack->owner());
            if (sig.result != Type{}) {
                Slot res{sig.result};
                if (sig.result == root_object) {
                    res.may_be_boxed = true;
                    res.may_be_exception = true;
                }
                push(res);
            }
            return;
        }
        const bool sealed_item = target.id == static_cast<uint32_t>(ListOp::LinkedItem);
        if (target.builtin == Builtin::IntList && target.id == static_cast<uint32_t>(ListOp::LinkedQueue)) {
            const auto qel = queue_element(module_, ins.operand);
            const Type owner{queue_kind(qel)};
            const auto* q = plan_.dependencies ? plan_.dependencies->queue(module_.image, ins.operand) : nullptr;
            if (!q || !qel || q->element() != qel) reject("invalid linked queue binding");
            const bool construct = q->constructs();
            linked_operand(ins, construct ? 0x73 : ins.op == 0x28 ? 0x28 : 0x6f);
            if (plan_.image != &module_.image || target.method != ins.operand ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != owner || target.specialization || !sig.instance ||
                !indirect::equal(q->signature(), sig))
                reject("invalid linked queue signature");
            if (q->outputs_byref()) {
                const auto expected = sig.parameters.at(0);
                const auto dest = expected.kind == Kind::ReferenceAddress ? pop(Use::ClearReference) : take(expected, true);
                if (expected.kind == Kind::ReferenceAddress && dest.type != expected)
                    reject("operand type mismatch");
                if (dest.access != Access::Writable) reject("readonly queue output address");
                assign_pointee(dest, q->element_type());
            } else {
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            }
            if (construct) {
                push({owner});
                return;
            }
            take(owner);
            if (sig.result != Type{}) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::IntList && (sealed_item || target.id == static_cast<uint32_t>(ListOp::LinkedAdd))) {
            if (sealed_item && !sig.instance) {
                linked_operand(ins, 0x28);
                const auto* projection = plan_.dependencies
                    ? plan_.dependencies->list_item(module_.image, ins.operand) : nullptr;
                if (!projection || !projection->array_search() || !indirect::equal(projection->signature(), sig) ||
                    plan_.image != &module_.image || target.method != ins.operand || ins.operand >> 24 != 43 ||
                    plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                    target.owner != Type{} || target.specialization)
                    reject("invalid linked array search");
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                if (sig.result == integer) push({integer});
                else if (sig.result != Type{} || !projection->writes()) reject("invalid linked array result");
                return;
            }
            // C# can issue call on a known non-null receiver. Authenticate
            // both encodings against the original instruction, including when
            // a plan already bound the same MemberRef through callvirt.
            const auto closed = closed_list_element(module_, ins.operand);
            const Type owner{closed ? closed_list_kind(closed) : Kind::IntList};
            const bool construct = closed && !sealed_item && ins.op == 0x73;
            linked_operand(ins, construct ? 0x73 : ins.op == 0x28 ? 0x28 : 0x6f);
            if (plan_.image != &module_.image || !plan_.dependencies || target.method != ins.operand ||
                plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                target.owner != owner || target.specialization || !sig.instance)
                reject("invalid linked list binding");
            const auto receiver = closed ? owner : list_interface::receiver(module_, ins.operand);
            if (sealed_item) {
                const auto* list_entry = plan_.dependencies->list_item(module_.image, ins.operand);
                if (!list_entry || (!list_entry->search() && list_entry->element() != (closed ? closed : 8)) ||
                    (ins.op == 0x28 && (list_interface::view(receiver) ||
                                        !direct_list_entry(*list_entry))) ||
                    !indirect::equal(list_entry->signature(), sig)) reject("invalid linked list signature");
            } else {
                const auto* capacity = plan_.dependencies->list_add(module_.image, ins.operand);
                if (!capacity || capacity->constructs() != construct || capacity->element() != (closed ? closed : 8) ||
                    !indirect::equal(capacity->signature(), sig)) reject("invalid list capacity signature");
            }
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                if (sealed_item && !linked_ && *it == Type{Kind::IntEnumerable} && !state_.stack.empty() &&
                    state_.stack.back().type.kind == Kind::Object &&
                    (local_cursor::range_source(module_, plan_, state_.stack.back().type.token) ||
                     (bindings_ && bindings_->range_source(plan_, state_.stack.back().type.token)))) {
                    pop();
                    continue;
                }
                take(*it);
            }
            if (construct) {
                push({owner});
                return;
            }
            take(receiver);
            if (sig.result != Type{}) push({sig.result});
            return;
        }
        if (target.builtin == Builtin::IoRecord && plan_.dependencies) {
            if (const auto* sr = plan_.dependencies->string_reader(module_.image, ins.operand)) {
                if (plan_.image != &module_.image || target.method != ins.operand || (ins.operand >> 24) != 10 ||
                    ins.constraint || ins.tail || target.owner != sr->owner() || target.id != sr->legacy_op() ||
                    target.specialization || plan_.linked_calls.count(ins.operand) ||
                    plan_.external.count(ins.operand) || !indirect::equal(sr->signature(), sig) ||
                    (sr->is_ctor() ? ins.op != 0x73 : (ins.op != 0x28 && ins.op != 0x6f)))
                    reject("invalid linked StringReader binding");
            }
        }
        if (target.builtin == Builtin::IoRecord && plan_.dependencies) {
            if (const auto* sw = plan_.dependencies->string_writer(module_.image, ins.operand)) {
                const bool construct = sw->is_ctor();
                linked_operand(ins, construct ? 0x73 : ins.op == 0x28 ? 0x28 : 0x6f);
                if (plan_.image != &module_.image || target.method != ins.operand ||
                    ins.operand >> 24 != 10 || plan_.linked_calls.count(ins.operand) ||
                    plan_.external.count(ins.operand) || plan_.sequences.count(ins.operand) ||
                    target.owner != sw->owner() || target.id != sw->legacy_op() ||
                    target.specialization || !sig.instance || !indirect::equal(sig, sw->signature()))
                    reject("invalid linked StringWriter binding");
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                if (construct) {
                    push({sw->owner()});
                    return;
                }
                take(sw->owner());
                if (sig.result.kind != Kind::Void) push({sig.result});
                return;
            }
        }
        const auto foreign = plan_.linked_calls.find(ins.operand);
        if (const auto sequence = plan_.sequences.find(ins.operand); sequence != plan_.sequences.end()) {
            linked_operand(ins, 0x28);
            // The call map retains the MethodSpec key. The typed binding
            // retains the exact MemberRef and its projected delegate.
            check_extension(ins, target);
            if (!sequence->second || !sequence->second->matches(plan_.dependencies.get(), module_.image, ins.operand) ||
                (sequence->second->projects() ? !local_cursor::producer(target) : !local_cursor::consumer(target)) ||
                (sequence->second->uses_statics() && !plan_.reference_statics) ||
                (target.owner != Type{} && target.owner.kind != Kind::QueryNumbers) ||
                sequence->second->nullable() != (target.owner.kind == Kind::QueryNumbers &&
                                                 (target.owner.token & numeric_query::optional) != 0) ||
                sequence->second->floating_selector() != local_cursor::floating_selector(target) ||
                sequence->second->returns_double() != (sig.result == Type{Kind::F64} ||
                                                       sig.result == Type{Kind::NullableNumeric, 13}) ||
                sequence->second->wide() != (sig.result == Type{Kind::I64} ||
                                             (sig.result == Type{Kind::F64} &&
                                              target.owner == Type{Kind::QueryNumbers, 10}) ||
                                             (sig.result == Type{Kind::NullableNumeric, 13} &&
                                              target.owner == Type{Kind::QueryNumbers, numeric_query::optional | 10u}) ||
                                             sig.result == Type{Kind::QueryNumbers, 10} ||
                                             sig.result == Type{Kind::NullableNumeric, 10} ||
                                             sig.result == Type{Kind::QueryNumbers, numeric_query::optional | 10u}) ||
                sequence->second->entry().parameter_count != sig.parameters.size() ||
                sequence->second->has_selector() != (sig.parameters.size() >= 2 &&
                                                      !local_cursor::value_terminal(target.id) &&
                                                      !local_cursor::element_terminal(target.id) &&
                                                      !local_cursor::count_terminal(target.id)) ||
                sequence->second->counts() != local_cursor::count_terminal(target.id) ||
                sequence->second->checks_presence() != (target.id == static_cast<uint32_t>(LinqOp::Any)) ||
                sequence->second->long_count() != local_cursor::long_count_terminal(target.id) ||
                sequence->second->writes_count() !=
                    (target.id == static_cast<uint32_t>(LinqOp::TryGetNonEnumeratedCount)) ||
                sequence->second->index_kind() != (local_cursor::element_terminal(target.id)
                    ? sig.parameters.at(1).kind : Kind::Void) ||
                sequence->second->has_predicate() != (target.id == static_cast<uint32_t>(LinqOp::Where) ||
                                                       local_cursor::predicate_terminal(target.id)) ||
                foreign != plan_.linked_calls.end() || plan_.external.count(ins.operand))
                reject("invalid linked sequence call");
        } else if (target.builtin == Builtin::LinqArray &&
                   (target.id == static_cast<uint32_t>(LinqOp::NumericAverage) ||
                    local_cursor::floating_selector(target) != Kind::Void) &&
                   sig.parameters.size() == 2 && sig.parameters[1] == Type{Kind::Null}) {
            reject("unsupported Enumerable MethodSpec", 5);
        } else if (sig.result == Type{Kind::QueryNumbers, 10} && local_cursor::producer(target)) {
            reject("wide projection requires a linked producer", 5);
        }
        const bool item = foreign != plan_.linked_calls.end() && foreign->second &&
                          foreign->second->root().borrowed_span_receiver();
        if (!item) check_declared_type(sig.result);
        if (foreign != plan_.linked_calls.end()) {
            const auto& body = foreign->second;
            if (body && body->root().boxed_receiver()) {
                const bool address = ins.op == 0xfe07;
                linked_operand(ins, address ? 0xfe07 : 0x6f);
                if (linked_ || plan_.image != &module_.image || &definition(method_.token) != &method_ ||
                    lookup(module_.owners, method_.token) != function_.owner || target.builtin != Builtin::None ||
                    target.owner != Type{} || target.id || target.specialization || target.method != ins.operand ||
                    ins.operand >> 24 != 10 || body->scoped() || body->conversion_constraint() ||
                    plan_.external.count(ins.operand) || !body->matches(plan_.dependencies.get(), module_.image,
                                                                      target.method, function_) ||
                    !indirect::equal(sig, body->root().function.signature))
                    reject("invalid boxed interface binding");
                if (sig.parameters.size() != 1 || sig.parameters.front() != number_provider)
                    reject("invalid boxed interface parameter");
                if (!address) take(number_provider);
                // A literal null receiver faults at ldvirtftn, before newobj.
                const auto self = address && !state_.stack.empty() && state_.stack.back().type == Type{Kind::Null}
                    ? pop() : interface_box(false);
                for (const auto& primitive : linked_convertible::types) {
                    if (!(self.box_sources & primitive.bit())) continue;
                    const auto* selected = body->boxed_override(primitive.box);
                    if (!selected || !valid_linked_internal(*selected) ||
                        !indirect::equal(sig, selected->function.signature))
                        reject("wrong boxed interface implementation");
                }
                if (address) {
                    push({{Kind::Function, ins.operand}});
                    state_.stack.back().virtual_pointer = true;
                    state_.stack.back().box_sources = self.box_sources;
                } else push({sig.result});
                return;
            }
            if (body && body->root().rune_comparable()) {
                linked_operand(ins, 0x6f);
                const auto& root = body->root();
                const auto rid = target.method & 0xffffffu;
                const auto& tables = module_.tables;
                if (linked_ || plan_.image != &module_.image || &definition(method_.token) != &method_ ||
                    lookup(module_.owners, method_.token) != function_.owner || target.builtin != Builtin::None ||
                    target.owner != Type{} || target.id || target.specialization ||
                    target.method != ins.operand || ins.operand >> 24 != 10 || !rid || rid > tables.count(10) ||
                    (tables.get(10, rid, 0) & 7u) != 1 ||
                    !runtime_type(module_, tables.get(10, rid, 0) >> 3, "IComparable") ||
                    tables.string(tables.get(10, rid, 1)) != "CompareTo" ||
                    !Shape(module_, tables.blob(tables.get(10, rid, 2))).end({0x20, 1, 8, 0x1c}) ||
                    body->scoped() || body->conversion_constraint() || plan_.external.count(ins.operand) ||
                    !body->matches(plan_.dependencies.get(), module_.image, target.method, function_) ||
                    !valid_linked_internal(root) || !indirect::equal(sig, root.function.signature))
                    reject("invalid linked Rune comparable interface");
                if (!state_.stack.empty() && state_.stack.back().type == Type{Kind::BoxedDecimal}) pop();
                else take(root_object);
                take(root_object);
                push({sig.result});
                return;
            }
            if (body && body->root().rune_formatter()) {
                linked_operand(ins, 0x6f);
                check_extension(ins, target);
                const auto& root = body->root();
                const auto op = root.rune_span_kind() == Kind::ByteSpan ?
                    CompositeOp::TryFormatBytes : CompositeOp::TryFormatChars;
                if (linked_ || plan_.image != &module_.image || &definition(method_.token) != &method_ ||
                    lookup(module_.owners, method_.token) != function_.owner || target.builtin != Builtin::Composite ||
                    target.owner != root_object || target.id != static_cast<uint32_t>(op) || target.specialization ||
                    target.method != ins.operand || ins.operand >> 24 != 10 || body->scoped() ||
                    body->conversion_constraint() || plan_.external.count(ins.operand) ||
                    !body->matches(plan_.dependencies.get(), module_.image, target.method, function_) ||
                    !valid_linked_internal(root) || !indirect::equal(sig, root.function.signature))
                    reject("invalid linked Rune format interface");
                take({Kind::InvariantCulture});
                take({Kind::ReadOnlyCharSpan});
                const auto written = take_integer_address({Kind::ByRef}, true, true);
                if (take({root.rune_span_kind()}).access == Access::ReadOnly)
                    reject("Rune formatting requires a writable destination");
                take(root_object);
                assign_integer_origin(written);
                push({sig.result});
                return;
            }
            if (body && body->root().stream_receiver()) {
                linked_operand(ins, 0x6f);
                check_extension(ins, target);
                const auto& root = body->root();
                if (plan_.image != &module_.image || &definition(method_.token) != &method_ ||
                    lookup(module_.owners, method_.token) != function_.owner || target.builtin != Builtin::IoRecord ||
                    (target.owner != io_record::stream_type && target.owner != io_record::memory_stream) ||
                    target.specialization || target.method != ins.operand || ins.operand >> 24 != 10 ||
                    !body->matches(plan_.dependencies.get(), module_.image, target.method, function_) ||
                    body->scoped() || plan_.external.count(ins.operand) || !valid_linked_internal(root) ||
                    !indirect::equal(sig, root.function.signature))
                    reject("invalid linked stream override");
                if (root.stream_segment()) {
                    if (state_.stack.empty() || state_.stack.back().machine_field ||
                        state_.stack.back().lifetime != Lifetime::Frame)
                        reject("invalid stream output address");
                    value_receiver({Kind::ByteSegment}, true);
                } else {
                    for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                }
                take(target.owner);
                if (sig.result.kind != Kind::Void) push({sig.result});
                return;
            }
            const bool projected = ins.operand >> 24 == 0xfc;
            // A foreign method is verified before its MemberRefs become plan keys.
            // The sealed getter must still match this MethodDef's exact type arguments.
            const bool scoped_list = bindings_ && projected_owner_ && (ins.operand >> 24) == 10 &&
                body && body->root().list_receiver() &&
                ((method_.calling_convention == 0x10 && function_.method_arguments.size() == 1 &&
                  function_.method_arguments.front() == integer) ||
                 (function_.owner_instance && function_.declaring_arguments.size() == 1 &&
                  function_.declaring_arguments.front() == integer));
            const bool character = body && !projected && body->root().char_receiver();
            const bool monitor = body && !projected && body->root().monitor();
            const bool sync_factory = body && !projected && body->root().sync_factory();
            const bool json = body && !projected && body->root().json_receiver();
            const bool current_thread = body && !projected && body->root().current_thread();
            const bool accessor = body && (body->root().reference_accessor() || linked_thread_receiver(body->root()));
            const bool decimal = body && !projected && body->root().decimal_receiver();
            const bool rune = body && !projected && body->root().function.method &&
                body->root().function.method->type == "System.Text.Rune" && valid_linked_internal(body->root());
            const bool order = body && body->span_order();
            const bool guid = body && !projected && body->guid();
            const bool guid_override = guid && body->conversion_constraint();
            if (guid_override) {
                const auto& root = body->root();
                const auto& req = body->guid()->request();
                if (!req.constrained || ins.op != 0x6f || ins.constraint >> 24 != 1 ||
                    !runtime_type(module_, ins.constraint & 0xffffffu, "Guid") ||
                    ins.operand >> 24 != 0xfd || root.function.method->flags != 0xc6 ||
                    !indirect::equal(req.signature, sig))
                    reject("invalid constrained Guid override");
            }
            const bool time = body && !projected && body->root().time_call();
            const bool bit_conv = body && !projected && body->bit_converter();
            const bool time_override = time && body->conversion_constraint();
            if (time_override) {
                const auto& root = body->root();
                Call checked;
                const bool matched = root.time_kind() == Kind::TimeSpan
                    ? bind_linked_constrained_time(module_, target.method, ins.constraint, checked)
                    : (root.time_kind() == Kind::DateTime || root.time_kind() == Kind::DateTimeOffset ||
                          root.time_kind() == Kind::DateOnly ||
                       root.time_kind() == Kind::TimeOnly) &&
                      bind_constrained_date(module_, target.method, ins.constraint, checked);
                if (!matched || checked.owner != Type{root.time_kind()} ||
                    !indirect::equal(checked.signature, sig) || root.function.method->flags != 0xc6 ||
                    ins.operand >> 24 != 0xfd)
                    reject("invalid constrained time override");
            }
            const bool rune_override = rune && body->conversion_constraint();
            if (rune_override) {
                const auto& root = body->root();
                const auto rid = target.method & 0xffffffu;
                const auto type = ins.constraint & 0xffffffu;
                const auto& tables = module_.tables;
                if (target.method >> 24 != 10 || !rid || rid > tables.count(10) ||
                    ins.constraint >> 24 != 1 || !type || type > tables.count(1) ||
                    !runtime_type(module_, type, "Rune", "System.Text") ||
                    root.function.method->flags != 0xc6 || ins.operand >> 24 != 0xfd)
                    reject("invalid constrained Rune override");
                const auto parent = tables.get(10, rid, 0);
                const auto name = tables.string(tables.get(10, rid, 1));
                Shape shape(module_, tables.blob(tables.get(10, rid, 2)));
                const bool equals = root.rune_equals_object() && name == "Equals" &&
                                    shape.end({0x20, 1, 2, 0x1c});
                const bool hash = root.rune_hash_override() && name == "GetHashCode" &&
                                  shape.end({0x20, 0, 8});
                if ((parent & 7u) != 1 || !runtime_type(module_, parent >> 3, "Object") || (!equals && !hash))
                    reject("invalid constrained Rune override");
            }
            const bool object_override = time_override || rune_override || guid_override;
            const bool element = body && body->root().borrowed_element_ctor();
            const bool guid_ctor = guid && body->guid()->is_ctor();
            const bool time_ctor = time && body->root().time_ctor();
            const bool rune_ctor = rune && body->root().rune_ctor();
            const bool tuple_ctor = body && body->root().time_tuple_ctor();
            const bool construct = (element || guid_ctor || time_ctor || rune_ctor || tuple_ctor ||
                (json && (body->root().json_ctor() || body->root().reader_ctor()))) && ins.op == 0x73;
            linked_operand(ins, construct ? 0x73 : object_override || (accessor && ins.op == 0x6f) ? 0x6f : 0x28,
                           projected || object_override ? target.method : 0, body ? body->conversion_constraint() : 0);
            if (((target.method >> 24) != 10 && (target.method >> 24) != 43) ||
                (!projected && !object_override && target.method != ins.operand) || plan_.external.count(ins.operand) ||
                plan_.image != &module_.image || &definition(method_.token) != &method_ ||
                lookup(module_.owners, method_.token) != function_.owner ||
                target.builtin != Builtin::None || target.specialization ||
                target.id || target.owner != Type{} ||
                (!sync_factory && !order && !bit_conv && !guid && !item && !element && !accessor && !current_thread && !decimal && !character && !rune && !monitor && !json && !time && !tuple_ctor &&
                 !by_value(sig) && !borrows_i4(sig, body ? &body->root() : nullptr) && !writes_u64(sig)) || !body ||
                (ins.constraint && (target.method >> 24 == 43) != (body->conversion() != nullptr)) ||
                (projected || scoped_list) != body->scoped() ||
                !body->matches(plan_.dependencies.get(), module_.image, target.method, function_) ||
                !indirect::equal(sig, body->root().function.signature)) {
                reject("invalid linked scalar call");
            }
            if (bit_conv) {
                const auto* bc = body->bit_converter();
                BitConverterRequest checked;
                if (target.method >> 24 != 10 || ins.constraint ||
                    !linked_bit_converter_request(module_, target.method, checked) ||
                    !indirect::equal(checked.signature, bc->request().signature) ||
                    !indirect::equal(checked.signature, sig))
                    reject("invalid BitConverter call");
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                    const auto slot = take(*it);
                    if (it->kind == Kind::ByteSpan && slot.access == Access::ReadOnly)
                        reject("readonly BitConverter destination");
                }
                push({sig.result});
                return;
            }
            if (tuple_ctor) {
                const auto& root = body->root();
                uint32_t type_ref = 0;
                const auto shape = linked_integer_tuple_request(module_, target.method, &type_ref);
                if (!shape || shape != linked_integer_tuple_tag(root.arguments.declaring) ||
                    !valid_value_ctor(root) || ins.constraint)
                    reject("invalid public tuple constructor");
                for (const auto& origin : root.arguments.enum_types) {
                    if ((origin.image || origin.token) && (origin.image != &module_.image || origin.token != type_ref))
                        reject("foreign nested tuple definition");
                }
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                const auto value = linked_record_type(shape);
                if (construct) push({value});
                else value_receiver(value, true);
                return;
            }
            if (current_thread) {
                if (!plan_.reference_statics || target.method >> 24 != 10 || !valid_linked_internal(body->root()) ||
                    !linked_current_thread_result(module_, target.method, *body->root().module, *body->root().function.method))
                    reject("invalid Thread accessor");
                push({sig.result});
                return;
            }
            if (rune_ctor) {
                const auto& root = body->root();
                if (root.function.method->flags != 0x1886u || !valid_value_ctor(root))
                    reject("invalid public Rune constructor");
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                if (construct) push({{Kind::Rune}});
                else value_receiver({Kind::Rune}, true);
                return;
            }
            if (sync_factory) {
                if (target.method >> 24 != 10 || ins.constraint || !valid_linked_internal(body->root()))
                    reject("invalid public synchronized stream factory");
                take(io_record::stream_type);
                push({io_record::stream_type});
                return;
            }
            if (body->root().string_pool_call()) {
                if (!plan_.reference_statics || projected || !valid_linked_internal(body->root()))
                    reject("invalid public string pool definition");
                take(text);
                push({text});
                return;
            }
            if (monitor) {
                const auto& root = body->root();
                if (!valid_linked_internal(root) || root.function.method->flags != 0x96)
                    reject("invalid public Monitor definition");
                for (size_t i = sig.parameters.size(); i > 1; --i) {
                    const auto parameter = sig.parameters[i - 1];
                    if (parameter == boolean_address) monitor_flag(take(boolean_address));
                    else take(parameter);
                }
                // The object is only observed by identity, as on the standalone path.
                const auto& name = root.function.method->name;
                const bool stream_lock = sig.parameters.size() == 1 &&
                    (name == "Enter" || name == "Exit" || name == "IsEntered") &&
                    !state_.stack.empty() && (state_.stack.back().type == io_record::memory_stream ||
                                              state_.stack.back().type == io_record::stream_type);
                if (stream_lock || (!state_.stack.empty() &&
                    state_.stack.back().type == Type{Kind::SyncPrimitive, sync_primitive::ActiveThread})) pop();
                else take(root_object);
                if (sig.result.kind != Kind::Void) push({sig.result});
                return;
            }
            if (order) {
                if (target.method >> 24 == 10) {
                    const auto& root = body->root();
                    const auto* method = root.function.method;
                    if (!method || method->type != "System.String" ||
                        root.receiver != (sig.instance ? text : Type{}) || sig.result != integer ||
                        method->parameter_count != sig.parameters.size() ||
                        !indirect::equal(root.function.signature, sig))
                        reject("invalid String comparison call");
                    if (sig.instance && sig.parameters.size() > 1) {
                        if ((method->name != "IndexOf" && method->name != "LastIndexOf") ||
                            sig.parameters.size() > 3 ||
                            !std::all_of(sig.parameters.begin(), sig.parameters.end(),
                                         [&](Type type) { return type == integer; }))
                            reject("invalid String range search call");
                    } else if (sig.instance ? sig.parameters.size() != 1 ||
                               (sig.parameters[0] != text && sig.parameters[0] != integer) :
                               sig.parameters.size() != 2 || sig.parameters[0] != text || sig.parameters[1] != text) {
                        reject("invalid String comparison call");
                    }
                } else if (target.method >> 24 != 43 || sig.instance || sig.parameters.size() != 2 ||
                           sig.result != integer) {
                    reject("invalid span extension call");
                }
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                if (sig.instance) take(text);
                push({integer});
                return;
            }
            if (guid) {
                const auto& req = body->guid()->request();
                if (target.method >> 24 != 10 || (ins.constraint != 0) != guid_override ||
                    !indirect::equal(req.signature, sig))
                    reject("invalid System.Guid linked call");
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                    if (it->kind == Kind::ByRef) {
                        assign_integer_origin(take_integer_address({Kind::ByRef}, true, true));
                    } else if (it->kind == Kind::ByteSpan) {
                        if (take(*it).access == Access::ReadOnly) reject("Guid write target must be writable");
                    } else {
                        take(*it);
                    }
                }
                if (guid_ctor) {
                    if (construct) push({{Kind::GuidValue}});
                    else value_receiver({Kind::GuidValue}, true);
                } else {
                    if (sig.instance) take({Kind::GuidAddress});
                    if (sig.result.kind != Kind::Void) push({sig.result});
                }
                return;
            }
            if (element) {
                const auto& root = body->root();
                if (!valid_span_ctor(root)) reject("invalid linked element constructor");
                const auto& borrow = *root.borrow;
                const auto address = take(borrow.element_address());
                if (borrow.writable() && address.access != Access::Writable)
                    reject("writable span requires a writable element address", 5);
                if (address.type.kind == Kind::ByRef && address.lifetime != Lifetime::External)
                    reject("span requires an external element address", 5);
                const auto life = address.lifetime == Lifetime::Frame ? Lifetime::Frame : Lifetime::External;
                if (construct) push({borrow.view, life});
                else span_receiver(borrow.view, true, life);
                return;
            }
            if (json) {
                const auto& root = body->root();
                if (!valid_linked_internal(root)) reject("invalid linked JSON definition");
                if (root.reader_ctor()) {
                    if (!valid_value_ctor(root)) reject("invalid reader constructor");
                    for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                    if (construct) push({root.json_value()});
                    else value_receiver(root.json_value(), true);
                    return;
                }
                if (root.json_ctor()) {
                    if (!valid_value_ctor(root) || sig.parameters.size() != 1)
                        reject("invalid JSON state constructor");
                    take({Kind::JsonReadSettings});
                    if (construct) push({root.json_value()});
                    else value_receiver(root.json_value(), true);
                    return;
                }
                if (root.reader_text()) take({Kind::ReadOnlyByteSpan});
                if (root.reader_copy() && take(sig.parameters.at(0)).access == Access::ReadOnly)
                    reject("readonly JSON copy destination");
                if (root.reader_try_integer())
                    assign_integer_origin(take_integer_address(sig.parameters.at(0), true, true));
                if (root.json_setter()) take(integer);
                value_receiver(root.json_value(), false);
                if (sig.result != Type{}) push({sig.result});
                return;
            }
            if (time) {
                const auto& root = body->root();
                if (root.thread_schedule()) {
                    if (!valid_linked_internal(root) || !root.time_parameter() || sig.instance ||
                        sig.result != Type{} || !indirect::equal(sig, root.function.signature))
                        reject("invalid Thread.Sleep duration signature");
                    take({Kind::TimeSpan});
                    return;
                }
                if (time_ctor) {
                    if (!valid_value_ctor(root) || root.function.method->flags != 0x1886u ||
                        (root.time_kind() != Kind::TimeOnly && root.time_kind() != Kind::DateOnly &&
                         root.time_kind() != Kind::DateTime && root.time_kind() != Kind::TimeSpan &&
                         !root.offset_ticks_ctor()))
                        reject("invalid public time constructor");
                    for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                    const Type result{root.time_kind()};
                    if (construct) push({result});
                    else value_receiver(result, true);
                    return;
                }
                if (!valid_linked_internal(root) || (sig.result == Type{} && !root.date_parts()))
                    reject("invalid date or duration signature");
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                    if (root.date_pair())
                        value_receiver({it->kind == Kind::DateOnlyAddress ? Kind::DateOnly : Kind::TimeOnly}, true);
                    else if (root.time_outputs() && *it == Type{Kind::ByRef})
                        assign_integer_origin(take_integer_address(*it, true, true));
                    else take(*it);
                }
                if (!sig.instance) {
                    if (!root.time_conversion() && !root.time_static()) reject("invalid static time call");
                    push({sig.result});
                    return;
                }
                if (!root.time_receiver() || state_.stack.empty()) reject("missing date or duration receiver");
                const bool duration = root.receiver == Type{Kind::TimeSpanAddress};
                const auto& actual = state_.stack.back();
                if (duration && actual.type == Type{Kind::PauseItem}) {
                    if (pop().access != Access::ReadOnly) reject("invalid readonly duration item");
                } else if (duration && actual.type == span_element_address(Kind::TimeSpan)) {
                    const auto ref = pop();
                    if (ref.origin || ref.lifetime != Lifetime::Frame) reject("invalid duration span element");
                } else if (actual.access == Access::ReadOnly) {
                    const auto ref = take(root.receiver);
                    if (ref.slot_address || ref.origin || ref.lifetime != Lifetime::External)
                        reject("invalid readonly date or duration");
                } else {
                    value_receiver({root.time_kind()}, false);
                }
                if (sig.result != Type{}) push({sig.result});
                return;
            }
            if (character) {
                if (!valid_linked_internal(body->root()))
                    reject("invalid linked Char definition");
                take(integer);
                take({Kind::CharAddress});
                push({sig.result});
                return;
            }
            if (accessor) {
                const auto& root = body->root();
                if ((projected && !root.list_receiver()) || root.trim_helper() || !valid_linked_internal(root))
                    reject("invalid linked accessor definition");
                if (linked_thread_receiver(root) &&
                    (root.thread_alive() ? !plan_.reference_statics : root.function.method->name != "get_ManagedThreadId"))
                    reject("invalid public Thread reader");
                if (root.time_comparer()) {
                    TimeComparerRequest site;
                    if (ins.op != 0x6f || !site.read(module_, ins.operand) || site.getter() ||
                        site.name != root.function.method->name || site.receiver != root.receiver)
                        reject("invalid closed time comparer call");
                    if (root.local_comparer()) {
                        if (root.arguments.enum_types.front().image != &module_.image ||
                            local_comparer_owner(root.receiver) != site.argument)
                            reject("foreign application comparer");
                        for (const auto& mapping : root.edges) {
                            const auto& edge = mapping.second;
                            if (edge.kind != LinkedKind::ConstrainedValue) continue;
                            const auto token = edge.data.at(0);
                            const auto& callee = lookup(plan_.methods, token);
                            if (callee.origin || callee.owner != site.argument || callee.method != &definition(token) ||
                                !indirect::equal(edge.signature, callee.signature))
                                reject("wrong application comparer method");
                        }
                    }
                }
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
                take(root.list_receiver() ? list_interface::receiver(module_, ins.operand) : root.receiver);
                if (sig.result.kind != Kind::Void) push({sig.result});
                return;
            }
            if (item) {
                if (!valid_linked_internal(body->root())) reject("invalid linked span definition");
                const auto& borrow = *body->root().borrow;
                if (body->root().borrowed_span_slice()) {
                    for (const auto parameter : sig.parameters) take(parameter);
                    if (report_view(borrow.view.kind)) {
                        value_receiver(borrow.view, false);
                        push({borrow.view});
                        return;
                    }
                    const auto life = span_receiver(borrow.view, false);
                    push({borrow.view, life});
                    return;
                }
                if (!body->root().borrowed_span_item()) {
                    if (report_view(borrow.view.kind))
                        value_receiver(borrow.view, false);
                    else span_receiver(borrow.view, false);
                    push({integer});
                    return;
                }
                take(integer);
                if (report_view(borrow.view.kind)) {
                    value_receiver(borrow.view, false);
                    push({borrow.reference, Lifetime::Frame, Access::ReadOnly});
                    return;
                }
                const auto life = span_receiver(borrow.view, false);
                const bool local = life == Lifetime::Frame || borrow.view == Type{Kind::Span, 9} ||
                                   numeric_span_kind(borrow.view.kind) ||
                                   borrow.reference.kind == Kind::SpanElementAddress;
                push({borrow.reference, local ? Lifetime::Frame : Lifetime::External,
                      borrow.writable() ? Access::Writable : Access::ReadOnly});
                return;
            }
            apply_linked_signature(sig, &body->root());
            return;
        }
        const auto linked_call = plan_.external.find(ins.operand);
        if (linked_call != plan_.external.end()) {
            const auto& body = linked_call->second;
            if (ins.op != 0x28 || ins.tail || ins.implementation || ins.is_volatile || ins.alignment ||
                ins.read_only || target.builtin != Builtin::None || target.specialization || target.id ||
                target.owner != Type{} || sig.instance || sig.result != integer || !body ||
                body->program().functions.front().method->parameter_count != sig.parameters.size())
                reject("invalid external scalar call");
            if (ins.constraint) {
                Call original;
                if (ins.operand >> 24 != 0xfd || target.method >> 24 != 10 ||
                    plan_.image != &module_.image || &definition(method_.token) != &method_ ||
                    lookup(module_.owners, method_.token) != function_.owner ||
                    !body->matches_order(plan_.dependencies.get(), module_.image, target.method,
                                         function_, ins.constraint) ||
                    !generic_number::bind(module_, target.method, ins.constraint, function_.method_arguments, original) ||
                    !generic_number::integer_order_call(original) || !indirect::equal(original.signature, sig) ||
                    ins.il > method_.il_size || method_.il_size - ins.il < 11)
                    reject("invalid constrained order binding");
                const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
                const size_t at = method_.il_offset + ins.il;
                if (reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x16 ||
                    reader.read32(at + 2) != ins.constraint || reader.read8(at + 6) != 0x28 ||
                    reader.read32(at + 7) != target.method)
                    reject("constrained order does not match source IL");
            } else if (ins.operand >> 24 != 10 || target.method != ins.operand ||
                       !body->matches(plan_.dependencies.get(), module_.image, ins.operand)) {
                reject("invalid external scalar operand");
            }
            for (auto type : sig.parameters) {
                if (type != integer) reject("invalid external scalar argument");
                take(integer);
            }
            push({integer});
            return;
        }
        if (target.builtin == Builtin::AsyncOperation && target.id == static_cast<uint32_t>(AsyncOp::MachineCtor)) {
            Call original;
            if (ins.op != 0x73 || ins.constraint || ins.tail ||
                !bind_async_constructor(module_, ins.operand, original) || !same_binding(original, target))
                reject("invalid async class constructor");
            push({value_address(target.owner), Lifetime::Frame, Access::Writable});
            return;
        }
        if (target.builtin != Builtin::IsaUnsupported && target.builtin != Builtin::VectorOp &&
            (sig.result.kind == Kind::IsaValue || target.owner.kind == Kind::IsaValue ||
             std::any_of(sig.parameters.begin(), sig.parameters.end(),
                         [](Type type) { return type.kind == Kind::IsaValue; }))) {
            reject("ISA values require a direct intrinsic call", 5);
        }
        if (target.builtin == Builtin::CreateSpan && sig.result == Type{Kind::ReadOnlySpan, 9}) {
            linked_operand(ins, 0x28);
            Call original;
            if (!plan_.dependencies || !plan_.dependencies->bind_span_data(module_, ins.operand, original) ||
                !same_binding(target, original)) reject("invalid linked span data binding");
        } else {
            check_builtin(ins, target);
        }
        if (target.builtin == Builtin::RvaSpanCtor) {
            take(integer);
            const auto source = pop(Use::RvaSpan);
            const bool frame = source.type == Type{Kind::StackPtr} && source.lifetime == Lifetime::Frame;
            if (!frame && source.type != Type{Kind::RvaBytes}) reject("invalid readonly byte span source");
            const auto backing = frame ? Lifetime::Frame : Lifetime::External;
            if (ins.op == 0x73) push({target.owner, backing});
            else span_receiver(target.owner, true, backing);
            return;
        }
        if (target.builtin == Builtin::AsyncOperation &&
            (target.id == static_cast<uint32_t>(AsyncOp::Start) ||
             target.id == static_cast<uint32_t>(AsyncOp::AwaitUnsafeOnCompleted))) {
            async_transition(ins, target);
            return;
        }
        if (target.builtin == Builtin::CustomConstantValue && ins.op != 0x6f &&
            custom_constant_type(module_, target.owner.token)) {
            reject("abstract constant getter requires virtual dispatch");
        }
        if (target.builtin == Builtin::ValueBaseConstructor) {
            if (ins.op != 0x28 || ins.tail || ins.constraint || target.id > 1 ||
                lookup(module_.owners, method_.token) != function_.owner) reject("invalid value base call");
            const auto receiver = pop();
            const bool is_enum = target.id == 1;
            const auto token = is_enum ? receiver.boxed_enum :
                receiver.type.kind == Kind::BoxedStruct ? receiver.type.token : 0u;
            if (!token || !value_base_access(module_, method_.token, token, is_enum)) {
                reject("inaccessible value base receiver");
            }
            return;
        }
        const bool tuple_rest = target.owner.kind == Kind::Tuple && target.owner.token >= 8 &&
                                target.owner.token <= 21;
        const bool binder_override = target.builtin == Builtin::None &&
            (sig.result == dynamic_detail::meta || sig.result == dynamic_detail::expression) &&
            dynamic_override(module_, target.method, sig) &&
            target.owner == Type{Kind::Object, lookup(module_.owners, target.method)};
        // Delegate.BeginInvoke keeps its platform rejection. Only local
        // methods and verified APM operations may carry live task results.
        const bool apm = target.builtin == Builtin::DelegateAsync || target.builtin == Builtin::None ||
                         target.builtin == Builtin::DelegateInvoke || target.builtin == Builtin::TaskValue;
        const auto version_handle = [&](Type value) {
            return value.kind == Kind::AppDomain && valid_handle(value) &&
                   runtime_type(module_, value.token & 0xffffffu, "Version");
        };
        const auto http_version = [&](Type value) {
            return target.builtin == Builtin::Uri && sig.instance &&
                   (target.owner == Type{Kind::IoRecord, network_option::Request} ||
                    target.owner == Type{Kind::IoRecord, network_option::Reply}) && version_handle(value);
        };
        // The extension binding rechecks the complete MemberRef. Only the
        // AssemblyName.Version getter introduces this handle into the frame.
        const bool name_version = target.builtin == Builtin::AssemblyContext && sig.instance &&
            sig.parameters.empty() && target.owner.kind == Kind::AssemblyContext &&
            runtime_type(module_, target.owner.token & 0xffffffu, "AssemblyName", "System.Reflection") &&
            version_handle(sig.result);
        const bool direct_call = !linked_ && target.builtin == Builtin::None && !target.specialization &&
            ins.op == 0x28 && !sig.instance && !ins.constraint && ins.operand == target.method &&
            (ins.operand >> 24) == 6;
        const auto order_slot = [](Type type) {
            return type == int_order_slot || nullable_order_tag(type) || order_interface_receiver(type) != Type{};
        };
        if ((order_slot(sig.result) || std::any_of(sig.parameters.begin(), sig.parameters.end(), order_slot)) &&
            (!direct_call || ins.tail || !indirect::equal(sig, module_.signature(target.method))))
            reject("invalid ordering interface transfer");
        const auto local_type_array = [&](Type type) {
            return direct_call && type == member_query::array(member_query::type) &&
                indirect::equal(sig, module_.signature(target.method));
        };
        if (local_handle(sig.result) && !local_type_array(sig.result) &&
            !binder_override && target.builtin != Builtin::TupleCreate &&
            !http_version(sig.result) && !name_version &&
            !(apm && sig.result == apm_result) &&
            !(target.builtin == Builtin::Dynamic && sig.result.kind == Kind::DynamicHandle) &&
            !(target.builtin == Builtin::TypeGetField && sig.result.kind == Kind::FieldInfo) &&
            !(target.builtin == Builtin::Validation &&
              target.id == static_cast<uint32_t>(annotations::Op::DisplayFormat) &&
              annotations::rule(module_, target.owner) == annotations::Rule::DataType &&
              sig.result.kind == Kind::Attribute && (sig.result.token >> 24) == 1 &&
              annotations::reference(module_, sig.result.token & 0xffffff, "DisplayFormatAttribute")) &&
            !(target.builtin == Builtin::ImageQuery && member_query::accepts(target.id) && valid_handle(sig.result)) &&
            !((target.builtin == Builtin::AppDomain || target.builtin == Builtin::TimeValue) &&
              sig.result.kind == Kind::AppDomain && valid_handle(sig.result)) &&
            !(target.builtin == Builtin::AttributeGet && sig.result.kind == Kind::Attribute && valid_handle(sig.result)) &&
            !(target.builtin == Builtin::ValueTuple && sig.result.kind == Kind::Tuple) &&
            !(tuple_rest && target.builtin == Builtin::TupleItem && target.id == 7)) {
            reject("local handle escapes via call result", 5);
        }
        if (carries_pointer(sig) &&
            (ins.op != 0x28 || ins.constraint || target.specialization || target.builtin != Builtin::None ||
             (ins.operand >> 24) != 6 || target.method != ins.operand ||
             !pointer_method(definition(target.method), sig))) {
            reject("unsupported function pointer transfer", 5);
        }
        for (const auto type : sig.parameters) {
            check_declared_type(type);
            // Only rechecked metadata bindings may consume invocation-owned handles.
            if (local_handle(type) && !binder_override &&
                !local_type_array(type) &&
                !http_version(type) &&
                !(apm && type == apm_result) &&
                !(target.builtin == Builtin::TupleObject && type.kind == Kind::Tuple) &&
                !((target.builtin == Builtin::Dynamic || target.builtin == Builtin::DynamicCtor) &&
                  type.kind == Kind::DynamicHandle) &&
                // Query plans only retain a compiled scalar program. The
                // expression handle is consumed before returning to the caller.
                !(target.builtin == Builtin::LinqArray && (target.id & queryable::operation) &&
                  type == dynamic_detail::lambda_expr) &&
                !(target.builtin == Builtin::MakeTypedReference && type.kind == Kind::FieldInfoArray) &&
                !(target.builtin == Builtin::ImageQuery && member_query::accepts(target.id) && valid_handle(type)) &&
                !((target.builtin == Builtin::AppDomain || target.builtin == Builtin::AppDomainCtor ||
                   target.builtin == Builtin::TimeValue) && type.kind == Kind::AppDomain && valid_handle(type)) &&
                !(target.builtin == Builtin::ValueTuple && type.kind == Kind::Tuple) &&
                !(target.builtin == Builtin::TupleDeconstruct && type == Type{Kind::Tuple, target.id}) &&
                !(tuple_rest && target.builtin == Builtin::TupleCtor && type == Type{Kind::Tuple, target.owner.token - 7})) {
                reject("local handle escapes via call parameter", 5);
            }
            if ((type.kind == Kind::ArgumentHandle || type.kind == Kind::ArgIterator) &&
                target.builtin != Builtin::VarArgs) reject("escaping argument frame", 5);
        }
        if ((sig.result.kind == Kind::DelegateArray && target.builtin != Builtin::DelegateGetInvocationList) ||
            (target.builtin != Builtin::DelegateCombineArray && target.builtin != Builtin::DelegateArraySpan &&
             std::find(sig.parameters.begin(), sig.parameters.end(), delegate_array) != sig.parameters.end())) {
            reject("delegate array escapes supported operations", 5);
        }
        bool reference_copy_to = false;
        if (array_copy_to(target) && state_.stack.size() >= 3) {
            const auto source = state_.stack[state_.stack.size() - 3].type;
            const auto destination = state_.stack[state_.stack.size() - 2].type;
            const auto vector = [](Type type) {
                return type == Type{Kind::ObjectArray} || closed_vector(type) ||
                       (type.kind == Kind::ObjectArray && local_vector_element(type.token));
            };
            const bool matrix = source.kind == Kind::SystemArray;
            if (vector(source) || vector(destination) ||
                (matrix && (destination.kind == Kind::SystemArray || destination.kind == Kind::Null))) {
                const auto* image = function_.origin ? function_.origin : plan_.image;
                if ((!vector(source) && !matrix) ||
                    (!vector(destination) && destination.kind != Kind::SystemArray && destination.kind != Kind::Null) ||
                    !image || ins.constraint || ins.tail ||
                    !plan_.dependencies || !plan_.dependencies->value_array(*image, ins.operand))
                    reject("reference CopyTo needs verified arrays and CoreLib", 5);
                reference_copy_to = true;
            }
        }
        const bool pointer_ctor = target.builtin == Builtin::SpanPointerCtor;
        if (pointer_ctor && (sig.parameters.size() != 2 || sig.parameters[0] != Type{Kind::StackPtr} ||
                             sig.parameters[1] != integer)) {
            reject("invalid span pointer signature");
        }
        const bool stack_call = transient_call(target);
        if (target.builtin == Builtin::None &&
            (sig.result == Type{Kind::RuntimeModule} ||
             std::find(sig.parameters.begin(), sig.parameters.end(), Type{Kind::RuntimeModule}) != sig.parameters.end()) &&
            (!direct_call || !indirect::equal(sig, module_.signature(target.method))))
            reject("module transfer requires a direct local method", 5);
        // System.Object[,]::Address returns Object& as a checked CLI
        // array interior. Keep the direct-call rule for ordinary fields.
        const bool matrix_slot = target.builtin == Builtin::ArrayExtension && object_matrix(target.owner) &&
            target.id == static_cast<uint32_t>(ArrayOp::MatrixAddress) && ins.op == 0x28 &&
            target.method == ins.operand && !ins.constraint && !ins.tail;
        if (sig.result == object_field_address && !matrix_slot &&
            (!direct_call || !indirect::equal(sig, module_.signature(target.method))))
            reject("invalid object field return target");
        const bool wide_pointer = ins.op == 0xfe06 && target.builtin == Builtin::None &&
            !target.specialization && (ins.operand >> 24) == 6 && ins.operand == target.method &&
            std::any_of(sig.parameters.begin(), sig.parameters.end(), tagged_reference) &&
            pointer_method(definition(target.method), sig);
        // Only a verified local, nonvirtual method address or its exact
        // Invoke slot may relay a wide address through a delegate.
        const bool wide_delegate = !linked_ && sig.instance && !ins.constraint && !ins.tail &&
            (ins.operand >> 24) == 6 && target.method == ins.operand && !target.specialization &&
            ((ins.op == 0xfe06 && target.builtin == Builtin::None) ||
             (ins.op == 0x6f && target.builtin == Builtin::DelegateInvoke)) &&
            tagged_integer_parameters(sig) && integer_instance_method(module_, definition(target.method)) &&
            indirect::equal(sig, module_.signature(target.method));
        const auto unsupported = [&](Type type) {
            if ((wide_pointer || wide_delegate) && tagged_reference(type) && sig.result != type) return false;
            if (struct_field_borrow::projected(type) && direct_call) return false;
            if (interpolation_reference(type) && type != sig.result && direct_call && !ins.tail &&
                !ins.implementation && indirect::equal(sig, module_.signature(target.method))) return false;
            if (type == Type{Kind::RuntimeType} && type == sig.result && !linked_ && !sig.instance &&
                target.builtin == Builtin::None && target.specialization && ins.op == 0x28 && !ins.constraint &&
                std::find(sig.parameters.begin(), sig.parameters.end(), type) == sig.parameters.end()) return false;
            if (direct_call && type == member_query::type &&
                indirect::equal(sig, module_.signature(target.method))) return false;
            if (kvp_reference_param(type) && type != sig.result && !linked_ && !sig.instance &&
                target.builtin == Builtin::None && ins.op == 0x28 && !ins.constraint && !ins.tail &&
                !ins.implementation) return false;
            return transient(type) && !(target.builtin == Builtin::None && ins.op == 0x28 && wide_reference(type));
        };
        if (sig.result.kind == Kind::Function ||
            (!stack_call && (unsupported(sig.result) ||
             (!pointer_ctor && std::any_of(sig.parameters.begin(), sig.parameters.end(), unsupported))))) {
            reject("transient value in call signature", 5);
        }
        const bool create = ins.op == 0x73;
        // A failed foreign dispatch keeps its closed signature. There is
        // no local MethodDef. check_constraint re-resolves the fault itself.
        const bool remote_fault = !target.method && target.owner.token >> 24 == 1 && ins.op == 0x28 &&
                                  ins.constraint && dispatch_fault(ins.implementation);
        const bool local = target.builtin == Builtin::None && !remote_fault;
        uint32_t constructed_receiver = 0;
        bool interface_self_generic = false;
        const bool remote_default = local && remote_default_key(target.method);
        const Method* imported = remote_default ? lookup(plan_.methods, target.method).method
                                 : local && bindings_ ? bindings_->method(target.method) : nullptr;
        const bool boxed_slot = local && !imported && target.owner.kind == Kind::BoxedStruct;
        const bool value_slot = local && !imported && ins.op == 0x6f && ins.constraint &&
                                target.owner.kind == Kind::Struct && (ins.operand >> 24) == 0xfd &&
                                ((target.id >> 24) == 6 || (target.id >> 24) == 10 || (target.id >> 24) == 43);
        const bool generic_address = imported && !remote_default && ins.op == 0xfe06 && ins.operand >> 24 == 0xe4 &&
            imported_closed_method(target.method) && imported->calling_convention == 0x10;
        const bool reference_call = imported && !remote_default && ins.op == 0x28 &&
            ins.operand == target.method && (ins.operand >> 24) == 0xe4 && imported->calling_convention == 0x10;
        if (remote_default) {
            if (!imported || !ins.constraint || ins.op != 0x28 || ins.tail || target.specialization ||
                sig.instance || target.id || target.method != ins.implementation)
                reject("invalid imported static call");
        } else if (imported && ((imported->flags & 0x0400u) || bindings_->abstract_declaration(target.method))) {
            // The imported interface declaration remains a virtual call site
            // even when its MethodDef also supplies an executable default.
            const auto* declaration = bindings_->abstract_declaration(target.method);
            const bool derived = declaration && derived_definition(target.owner.token) &&
                target.owner.kind == Kind::Object && imported->calling_convention == 0x30 &&
                (ins.op == 0x6f || ins.op == 0xfe07) && module_.assignable(declaration->owner, target.owner);
            if (!declaration || (!derived && declaration->owner != target.owner) ||
                !indirect::equal(sig, declaration->signature) || !sig.instance ||
                target.specialization || ins.constraint || ins.tail || (ins.op != 0x6f && ins.op != 0xfe07) ||
                plan_.methods.count(target.method) || !plan_.overrides.count(ins.operand))
                reject("invalid imported abstract declaration");
        } else if (imported) {
            const auto& original = lookup(plan_.methods, target.method);
            const bool address = ins.op == 0xfe06 || ins.op == 0xfe07;
            const bool callback = ins.op == 0x28 && (ins.operand >> 24) == 10 &&
                std::any_of(sig.parameters.begin(), sig.parameters.end(),
                            [](Type type) { return type.kind == Kind::Delegate && type.token >> 24 == 0x1b; });
            const bool exception_call = ins.op == 0x28 && (ins.operand >> 24) == 10 &&
                (target.method >> 24) == 0xe2 && (imported->flags & 0x10u) &&
                std::any_of(original.code.begin(), original.code.end(), [&](const Instruction& step) {
                    if (step.op != 0x73) return false;
                    const auto& ctor = lookup(plan_.calls, step.operand);
                    return ctor.builtin == Builtin::ExceptionCtor && plan_.exception_bases.count(ctor.owner.token);
                });
            Signature slots;
            const bool closed_owner = (target.method >> 24) == 0xe7 &&
                (original.owner & 0xff000000u) == imported_instance_tag &&
                original.declaring_arguments.size() == 1 && original.declaring_arguments.front() == integer;
            const bool list = ins.op == 0x28 &&
                (closed_owner || ((target.method >> 24) == 0xe2 && original.declaring_arguments.empty())) &&
                (((ins.operand >> 24) == 10 && !imported->calling_convention && original.method_arguments.empty()) ||
                 ((ins.operand >> 24) == 43 && imported->calling_convention == 0x10 &&
                  original.method_arguments.size() == 1 && original.method_arguments.front() == integer)) &&
                imported_list_signature(module_, ins.operand, slots, false, closed_owner ? original.owner : 0) &&
                indirect::equal(sig, slots) &&
                original.origin == &bindings_->image(target.method);
            if (list) linked_operand(ins, 0x28);
            if (sig.instance && (sig.result == Type{Kind::IntList} ||
                std::find(sig.parameters.begin(), sig.parameters.end(), Type{Kind::IntList}) != sig.parameters.end())) {
                // Check the caller's original TypeRef/TypeSpec and argument
                // slots even when the MethodDef has a cached projection.
                if ((ins.op != 0x28 && ins.op != 0x6f) || (ins.operand >> 24) != 10 ||
                    (!closed_owner && ((target.method >> 24) != 0xe2 || !original.declaring_arguments.empty())) ||
                    !original.method_arguments.empty() || imported->calling_convention != 0x20 ||
                    original.origin != &bindings_->image(target.method) ||
                    !imported_list_instance(module_, ins.operand, closed_owner ? integer : Type{}, slots,
                                            original.owner) || !indirect::equal(sig, slots))
                    reject("invalid imported list receiver");
                linked_operand(ins, static_cast<uint8_t>(ins.op));
            }
            const bool derived = derived_definition(target.owner.token) && target.owner.kind == Kind::Object &&
                imported->calling_convention == 0x30 && (ins.op == 0x6f || ins.op == 0xfe07) &&
                module_.assignable({Kind::Object, original.owner}, target.owner);
            const bool imported_value_owner = target.owner == Type{Kind::Struct, original.owner} &&
                imported_static_value::imported_value_type(plan_, original.owner);
            const auto has_imported_value = [&](Type t) {
                return (t.kind == Kind::Struct || t.kind == Kind::StructAddress || t.kind == Kind::StructArray) &&
                       imported_static_value::imported_value_type(plan_, t.token);
            };
            const bool imported_value_call = (ins.op == 0x28 || ins.op == 0x73) && (ins.operand >> 24) == 10 &&
                (target.method >> 24) == 0xe2 &&
                (imported_value_owner || has_imported_value(sig.result) ||
                 std::any_of(sig.parameters.begin(), sig.parameters.end(), has_imported_value));
            if (imported_value_call) {
                if (imported_value_owner) root_layout(target.owner);
                if (has_imported_value(sig.result)) root_layout({Kind::Struct, sig.result.token});
                for (const auto p : sig.parameters)
                    if (has_imported_value(p)) root_layout({Kind::Struct, p.token});
            }
            if (!original.origin || original.method != imported || !original.frame_map ||
                (!derived && !imported_value_owner && target.owner != Type{Kind::Object, original.owner}) ||
                !indirect::equal(sig, original.signature) ||
                target.specialization || ins.constraint || ins.tail ||
                (!sig.instance && !callback && !list && !exception_call && !generic_address && !reference_call &&
                 !imported_value_call &&
                 (ins.op != 0xfe06 || ins.operand >> 24 != 0xe5 || target.method >> 24 != 0xe2)) ||
                (!address && ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73))
                reject("invalid imported instance method");
        } else if (local) check_vararg_call(ins, target);
        const auto& callee = imported ? *imported : local ? definition(target.method) : method_;
        if (generic_address || reference_call) {
            const auto* spec = bindings_->specification(ins.operand);
            const auto& original = lookup(plan_.methods, target.method);
            if (!spec || sig.instance || !same_binding(*spec, target) || ins.implementation ||
                target.id >> 24 != 43 || source_token(ins) != target.id ||
                original.origin != &bindings_->image(target.method) || original.method_arguments.size() != 1 ||
                !original.declaring_arguments.empty() || !linked_static_body(*imported) || (imported->flags & 7u) != 6)
                reject("invalid imported static MethodSpec");
            if (reference_call && (!plan_.dependencies || !imported_reference_body(original) ||
                !valid_imported_reference(module_, function_, target, original, *plan_.dependencies)))
                reject("invalid imported class argument");
        } else if (imported && !remote_default && imported->calling_convention == 0x30) {
            const auto* spec = bindings_->specification(ins.operand);
            const bool base = ins.op == 0x28 && (target.id >> 24) == 43 && (ins.operand >> 24) == 0xe4 &&
                derived_base(module_, function_, 0x0a000000u |
                    (module_.tables.get(43, target.id & 0xffffffu, 0) >> 1)) == target.owner.token;
            const auto argument = single_method_argument(target.method);
            bool scoped = false;
            if ((ins.operand >> 24) == 0xe4 && (target.id >> 24) == 43 && source_token(ins) == target.id &&
                target.owner.kind == Kind::Object) {
                if (imported_closed_method(target.method) &&
                    (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0xfe06 || ins.op == 0xfe07)) {
                    scoped = argument != Type{} &&
                        imported_virtual_argument(module_, function_, target.id, target.owner.token) == argument;
                } else if (constructed_instance_method(target.method) &&
                           (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0xfe06 || ins.op == 0xfe07)) {
                    const auto coded = module_.tables.get(43, target.id & 0xffffffu, 0);
                    const auto parent = (coded & 1u) ? module_.tables.get(10, coded >> 1, 0) : 0u;
                    const auto parent_token = (parent & 7u) == 4u ? (0x1b000000u | (parent >> 3)) : 0u;
                    const auto args = parent_token
                        ? imported_virtual_arguments(module_, function_, target.id, parent_token)
                        : std::vector<Type>{};
                    if (!args.empty()) {
                        if (plan_.methods.count(target.method))
                            scoped = args == lookup(plan_.methods, target.method).method_arguments;
                        else
                            scoped = argument != Type{} ? (args.size() == 1 && args.front() == argument) : true;
                    }
                } else if ((target.method >> 24) == 0xee && (target.owner.token >> 24) == 27 &&
                           (ins.op == 0x6f || ins.op == 0xfe07)) {
                    scoped = !imported_virtual_arguments(module_, function_, target.id, target.owner.token).empty();
                }
            }
            if (!spec || (!base && !scoped && target.id != ins.operand) || (target.id >> 24) != 43 ||
                source_token(ins) != target.id || !same_binding(*spec, target) || ins.implementation ||
                (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0xfe06 && ins.op != 0xfe07) ||
                ((ins.op == 0x6f || ins.op == 0xfe07) && !plan_.overrides.count(ins.operand)))
                reject("invalid imported generic virtual binding");
        } else if (local && derived_override(target.specialization) && (target.id >> 24) == 43) {
            const auto* spec = bindings_ ? bindings_->specification(ins.operand) : nullptr;
            const auto& body = lookup(plan_.methods, target.specialization);
            const auto coded = module_.tables.get(43, target.id & 0xffffffu, 0);
            const auto member = 0x0a000000u | (coded >> 1);
            if (!spec || !same_binding(*spec, target) || ins.op != 0x28 || (ins.operand >> 24) != 0xe4 ||
                source_token(ins) != target.id || ins.implementation || ins.tail || ins.constraint || !(coded & 1u) ||
                target.owner != derived_receiver(module_, body) || !target.owner.token ||
                derived_base(module_, function_, member) != target.owner.token || body.method != &callee ||
                // The caller can reorder, repeat or close arguments at this edge.
                // The preceding receiver check proves the exact projected parent.
                body.method_arguments.empty() ||
                target.specialization != derived_method_key(target.method, body.declaring_arguments,
                                                            body.method_arguments) ||
                !sig.instance || !indirect::equal(body.signature, sig)) reject("invalid local base call");
        } else if (local && projected_owner_ && !function_.owner_instance && target.specialization &&
                   (target.id >> 24) == 43 && sig.result.kind == Kind::Object) {
            const auto& body = lookup(plan_.methods, target.specialization);
            if (!bindings_ || ins.op != 0x28 || ins.constraint || ins.implementation || ins.tail ||
                target.id != source_token(ins) || body.method != &callee ||
                !bindings_->cursor_forward(module_, function_, body, target))
                reject("invalid imported iterator forwarder");
        } else if (local && (projected_owner_ & 0xff000000u) == imported_instance_tag &&
                   function_.owner_instance && target.specialization && (target.id >> 24) == 43) {
            const auto& body = lookup(plan_.methods, target.specialization);
            const auto original = source_token(ins);
            const auto helper = imported_helper(module_, function_, original);
            const bool sealed = lookup(module_.classes, function_.owner).sealed;
            if (!bindings_ || !helper.method || helper.method != &callee || ins.op != (sealed ? 0x28u : 0x6fu) ||
                ins.constraint || ins.implementation || ins.tail || target.id != original ||
                bindings_->method(target.specialization) != &callee || body.method != &callee ||
                body.owner != function_.owner || body.owner_instance != function_.owner_instance ||
                body.declaring_arguments != function_.declaring_arguments ||
                body.method_arguments != helper.arguments ||
                !sig.instance || !indirect::equal(body.signature, sig) ||
                target.owner != imported_instance_receiver(module_, body.owner, body.declaring_arguments))
                reject("invalid imported helper binding");
        } else if (boxed_slot) {
            if (linked_ || remote_owner_ || !valid_value_dispatch(module_, plan_, function_, ins, target))
                reject("invalid boxed interface binding");
            root_layout({Kind::Struct, target.owner.token});
        } else if (value_slot) {
            if (linked_ || remote_owner_ || !valid_value_dispatch(module_, plan_, function_, ins, target))
                reject("invalid constrained value binding");
            if (!dispatch_fault(ins.implementation) && closed_static_receiver(target.owner) &&
                nullable_receiver(lookup(plan_.methods, ins.implementation), target.owner))
                reject("nullable callback used for a constrained interface");
            if (!dispatch_fault(ins.implementation) &&
                boxed_callback(lookup(plan_.methods, ins.implementation), target.owner))
                reject("boxed callback used for a constrained interface");
            root_layout(target.owner);
        } else if (local && ((target.id >> 24) == 43 ||
                             ((target.method >> 24) == 6 && definition(target.method).calling_convention == 0x30))) {
            // Prove the exact closed interface before consuming the arguments.
            // A TypeDef alone only names the open interface, not its !n.
            if (target.owner.kind == Kind::Object && (target.owner.token >> 24) == 2 &&
                lookup(module_.classes, target.owner.token).generic) {
                if (ins.op != 0x6f || state_.stack.size() <= sig.parameters.size())
                    reject("invalid closed generic receiver");
                const auto& object = state_.stack[state_.stack.size() - 1 - sig.parameters.size()];
                if (object.type.kind != Kind::Object || object.may_be_boxed)
                    reject("invalid closed generic receiver");
                if (object.current_this && object.type == declared_.front() && !function_.origin &&
                    lookup(module_.classes, function_.owner).is_interface) {
                    interface_self_generic = true;
                } else if ((object.type.token >> 24) == 2) {
                    constructed_receiver = object.type.token;
                } else {
                    reject("invalid closed generic receiver");
                }
            }
            if (!valid_virtual_instantiation(module_, plan_, function_, ins, target, constructed_receiver,
                                             interface_self_generic))
                reject("invalid closed generic virtual binding");
        } else if (local && target.specialization &&
                   (create || (ins.op == 0x28 && callee.name == ".ctor" &&
                    (closed_static_receiver(target.owner) ||
                     derived_definition(derived_base(module_, function_, target.id)))))) {
            if (linked_ || (target.id >> 24) != 10) reject("invalid closed constructor token");
            linked_operand(ins, create ? 0x73 : 0x28, target.id);
            const auto& body = lookup(plan_.methods, target.specialization);
            const auto& owner = check_owner(body.owner, body.owner_instance);
            const auto expected = bindings_ && projected_owner_ &&
                (function_.owner_instance || !function_.method_arguments.empty())
                ? bindings_->cursor_constructor(module_, function_, bindings_->project(module_.image, target.owner.token),
                                                target.id, plan_.dependencies.get())
                : close_local_constructor(module_, target.id, function_.method_arguments,
                    function_.declaring_arguments, plan_.dependencies.get(),
                    !create && method_.name == ".ctor" ? derived_base(module_, function_, target.id) : 0);
            if (!owner.generic || !sig.instance || sig.result != Type{} || body.method != &definition(target.method) ||
                body.owner != lookup(module_.owners, target.method) || expected.method != target.method ||
                !indirect::equal(expected.signature, sig) || !indirect::equal(body.signature, sig) ||
                body.declaring_arguments != expected.declaring_arguments || !body.method_arguments.empty() ||
                body.storage != expected.storage || body.locals != expected.locals ||
                target.owner != constructor_receiver(body))
                reject("invalid closed constructor binding");
        } else if (local && target.specialization && sig.instance && !create && !ins.constraint &&
                   (target.id >> 24) == 10 && callee.name != ".ctor" &&
                   (ins.op == 0x28 || (ins.op == 0x6f && target.owner.kind == Kind::Object))) {
            if (linked_ || (ins.operand >> 24) != 0xfd) reject("invalid closed instance call token");
            linked_operand(ins, ins.op, target.id);
            const auto& body = lookup(plan_.methods, target.specialization);
            const auto& owner = check_owner(body.owner, body.owner_instance);
            const auto expected = close_local_instance_method(module_, target.id, function_.method_arguments,
                function_.declaring_arguments, plan_.dependencies.get(), function_.owner);
            const auto expected_owner = closed_constructor_type(module_, body.owner, expected.declaring_arguments);
            if (!owner.generic || !owner.sealed || owner.abstract || owner.is_interface ||
                body.method != &definition(target.method) ||
                body.owner != lookup(module_.owners, target.method) || expected.method != target.method ||
                !indirect::equal(expected.signature, sig) || !indirect::equal(body.signature, sig) ||
                body.declaring_arguments != expected.declaring_arguments || !body.method_arguments.empty() ||
                body.storage != expected.storage || body.locals != expected.locals ||
                expected_owner == Type{} || target.owner != expected_owner ||
                (ins.op == 0x6f && (target.owner.kind != Kind::Object || !lookup(plan_.overrides, ins.operand).empty())) ||
                (closed_static_receiver(target.owner) && ins.op != 0x28))
                reject("invalid closed instance method binding");
            if (closed_static_receiver(target.owner)) root_layout(target.owner);
        } else if (target.specialization) {
            const auto& body = lookup(plan_.methods, target.specialization);
            const auto& method = definition(target.method);
            const auto& owner = check_owner(body.owner, body.owner_instance);
            // A closed static call on a generic class has no instance. Its
            // declaration TypeDef identifies the owner, never an open object.
            const Type declaring = owner.generic ? Type{Kind::Object, body.owner} : module_.type(body.owner);
            if (!local || ins.op != 0x28 || sig.instance || body.signature.instance ||
                !(method.flags & 0x10u) ||
                (method.calling_convention != 0x10u && (!owner.generic || method.calling_convention != 0)) ||
                body.method != &method || body.owner != lookup(module_.owners, target.method) ||
                target.owner != declaring || body.signature.result != sig.result ||
                body.signature.parameters != sig.parameters) {
                reject("invalid closed static method binding");
            }
            if (sig.result == Type{Kind::RuntimeType}) {
                const auto original = closed_static_source(source_token(ins));
                if (original.method != target.method || original.signature.result != sig.result ||
                    original.signature.parameters != sig.parameters || original.arguments != body.method_arguments ||
                    original.declaring_arguments != body.declaring_arguments)
                    reject("invalid projected type return");
            }
            if (!ins.constraint) check_closed_static(ins, target, body);
        }
        if (ins.constraint && !value_slot) {
            check_constraint(ins, target);
        }
        const auto encoding_base_type = target.builtin == Builtin::TextCodec && target.owner == Type{Kind::Encoding}
            ? encoding_member_base(module_, target.method) : 0u;
        const bool inherited_codec = encoding_base_type && ins.op == 0x28;
        if (encoding_base_type && !create) {
            const auto& caller = lookup(module_.classes, function_.owner);
            if (!inherited_codec || !caller.sealed || caller.abstract || caller.base != encoding_base_type ||
                lookup(module_.owners, method_.token) != function_.owner || !sig.instance || ins.constraint ||
                (sig.result.kind == Kind::Void && method_.name != ".ctor")) {
                reject("encoding base call requires a sealed direct subclass");
            }
        }
        const bool metadata_ctor = sig.instance && (target.method >> 24) == 0x0a &&
            (slot_value(target.owner) || target.builtin == Builtin::Builder || span(target.owner) ||
             target.builtin == Builtin::BitCollections ||
             target.builtin == Builtin::IntMap ||
             target.builtin == Builtin::LegacyList ||
             target.builtin == Builtin::LegacyMap ||
             (target.builtin == Builtin::TextCodec &&
              (target.owner == Type{Kind::Encoding} || target.owner == Type{Kind::UnicodeRange} ||
               target.owner == Type{Kind::EncoderBuffer} || target.owner == Type{Kind::DecoderBuffer} ||
               target.owner == Type{Kind::EncoderFallback} || target.owner == Type{Kind::DecoderFallback}))) &&
            module_.tables.string(module_.tables.get(10, target.method & 0xffffffu, 1)) == ".ctor";
        const bool span_ctor = target.builtin == Builtin::SpanArrayCtor || pointer_ctor ||
                               (metadata_ctor && span(target.owner));
        const bool extension_ctor = metadata_ctor && !span_ctor;
        if ((target.builtin == Builtin::TimeValue && time_constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::Complex && complex_number::constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::TraceValue && trace_value::constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::BigInteger && big_integer::constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::Geometry && geometry_ctor(target) != extension_ctor) ||
            (target.builtin == Builtin::InteropMethod && interop_record::constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::SymbolData && target.owner.kind == Kind::SymbolValue &&
             symbols::ctor(target) != extension_ctor) ||
            (target.builtin == Builtin::MetadataQuery && metadata_handle::constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::GuidValue && guid_constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::SqlScalar && sql::constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::JsonReader && json_scan::constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::DateValue && date_constructor(target) != extension_ctor) ||
            (target.builtin == Builtin::TaskValueCtor &&
             (!extension_ctor || (target.owner != Type{Kind::ValueTaskInt, 1} &&
                                  !async_result_value(target.owner))))) {
            reject("invalid projected value constructor");
        }
        const bool manager = target.builtin == Builtin::MemoryManager;
        const auto manager_op = static_cast<ManagerOp>(target.id);
        const bool manager_ctor = manager && manager_op == ManagerOp::Construct;
        const bool protected_manager = manager && (manager_ctor || manager_op == ManagerOp::Create ||
            manager_op == ManagerOp::Array || manager_op == ManagerOp::Dispose);
        if (protected_manager) {
            const auto& caller = lookup(module_.classes, function_.owner);
            const bool direct = ins.op == 0x28 || (manager_op == ManagerOp::Dispose && ins.op == 0x6f);
            if (!direct || target.owner != manager_type || !caller.sealed || caller.abstract ||
                !memory_manager_base(module_, caller.base) || lookup(module_.owners, method_.token) != function_.owner ||
                (manager_ctor && method_.name != ".ctor")) {
                reject("protected MemoryManager access requires direct subclass");
            }
        }
        const bool named_base = ins.op == 0x28 && named_context_constructor(target);
        const bool protected_loader = named_base || (target.builtin == Builtin::AssemblyContext &&
            target.owner.kind == Kind::Object && sig.instance);
        if (protected_loader) {
            const auto base = lookup(module_.classes, function_.owner).base;
            // C# may bind base.Load or a destructor's base.Finalize to
            // the framework through local ancestors. Constructors still
            // initialize only the direct base of the declaring type.
            const bool virtual_base = context_base_load(target) ||
                (target.id == context_finalizer && !plan_.finalizers.count(base));
            const bool inherited = virtual_base &&
                module_.assignable(target.owner, {Kind::Object, function_.owner});
            if (ins.op != 0x28 || (target.owner.token >> 24) != 1 ||
                !loader_context_ref(module_, target.owner.token & 0xffffffu) ||
                (base != target.owner.token && !inherited) ||
                lookup(module_.owners, method_.token) != function_.owner) {
                reject("assembly loader requires direct subclass access");
            }
        }
        const bool base_ctor = (target.builtin == Builtin::Dynamic || protected_loader) && sig.instance &&
            (target.owner.kind == Kind::Object || named_base) && sig.result == Type{} &&
            (target.method >> 24) == 0x0a &&
            module_.tables.string(module_.tables.get(10, target.method & 0xffffffu, 1)) == ".ctor";
        if (base_ctor && (ins.op != 0x28 || method_.name != ".ctor" ||
            (!protected_loader && !dynamic_binder_base(module_, target.owner.token)) ||
            lookup(module_.classes, function_.owner).base != target.owner.token)) {
            reject("external constructor requires immediate base");
        }
        const bool listener_ctor = target.builtin == Builtin::TraceListenerCtor;
        const bool handle_call = target.builtin == Builtin::HandleLifetime;
        const auto handle_op = static_cast<HandleOp>(target.id);
        const bool handle_ctor = handle_call && handle_op == HandleOp::Construct;
        const bool wrap = handle_call && handle_op == HandleOp::Wrap;
        const bool direct_invalid = handle_call && handle_op == HandleOp::Invalid && ins.op == 0x28;
        if (direct_invalid) {
            const auto base = handle_base(module_, target.owner.token);
            if (base == HandleBase::None || base == HandleBase::Safe || base == HandleBase::Critical)
                reject("invalid direct handle getter");
        }
        if (handle_call && (ins.constraint || ins.tail || ((ins.op == 0x73) != wrap) ||
            (handle_op == HandleOp::Invalid && ins.op != 0x6f && !direct_invalid))) reject("invalid handle call");
        const bool protected_ctor = handle_ctor || listener_ctor || target.builtin == Builtin::CustomConstantCtor;
        if (protected_ctor) {
            const auto& caller = lookup(module_.classes, function_.owner);
            const bool allowed = handle_ctor ? caller.handle_base != HandleBase::None : listener_ctor ?
                caller.sealed && !caller.abstract && trace_listener_type(module_, caller.base) :
                custom_constant_type(module_, caller.base);
            if (!allowed || ins.op != 0x28 || ins.constraint || ins.tail || method_.name != ".ctor" ||
                target.owner != Type{Kind::Object, caller.base} ||
                lookup(module_.owners, method_.token) != function_.owner) {
                reject("protected constructor requires direct subclass");
            }
        }
        if (target.builtin == Builtin::ArrayExtension &&
            (struct_matrix_rank(target.owner) || reference_matrix(target.owner))) {
            if (reference_matrix(target.owner) && (ins.operand != source_token(ins) || ins.constraint || ins.tail))
                reject("invalid reference matrix call");
            check_declared_type(target.owner);
        }
        const bool new_only = wrap || rectangular_ctor(target) ||
                              (extension_ctor && target.builtin == Builtin::Builder) ||
                              (extension_ctor && target.builtin == Builtin::BitCollections && !slot_value(target.owner)) ||
                              (target.builtin == Builtin::LinqArray && target.id == queryable::construct) ||
                              (extension_ctor && target.builtin == Builtin::IntMap && target.owner.kind == Kind::IntMap) ||
                              (extension_ctor && target.builtin == Builtin::LegacyList) ||
                              (extension_ctor && target.builtin == Builtin::LegacyMap && target.owner.kind == Kind::LegacyMap) ||
                              (extension_ctor && target.builtin == Builtin::TextCodec && !inherited_codec) ||
                              (target.builtin == Builtin::GlobalText && target.id == 0) ||
                              (target.builtin == Builtin::WebCodec && target.id == 0) ||
                              io_record::record_constructor(target) ||
                              (target.builtin == Builtin::BufferOwner && target.id == 0) ||
                              (target.builtin == Builtin::RegexMember && target.id == 0) ||
                              (target.builtin == Builtin::JsonNode && target.id == 0) ||
                              (target.builtin == Builtin::JsonWriter && target.id == 0) ||
                              (target.builtin == Builtin::LinkedJsonWriter && target.id == 1) ||
                              (target.builtin == Builtin::CalendarInstance && target.id == 0) ||
                              (target.builtin == Builtin::Claims && target.id == 0) ||
                              (target.builtin == Builtin::Ambient && target.id == 0) ||
                              (target.builtin == Builtin::DesignService && target.id == 0) ||
                              (target.builtin == Builtin::Validation && target.id == 0) ||
                              (target.builtin == Builtin::RuleData && target.id == 0) ||
                              (target.builtin == Builtin::CertificateData && target.id == 0) ||
                              (target.builtin == Builtin::SyncPrimitive && sync_primitive::constructor(target.id)) ||
                              (target.builtin == Builtin::XmlSettings && target.id == 0) ||
                              (target.builtin == Builtin::SqlBuffer && target.id == 0) ||
                              (symbols::ctor(target) && (target.owner == symbols::builder ||
                                                        target.owner == symbols::stream_reader)) ||
                              (target.builtin == Builtin::MaskedText && target.id == 0) ||
                              (target.builtin == Builtin::TypeConverter && target.id == 0) ||
                              (target.builtin == Builtin::DataContainer && target.id == 0) ||
                              (target.builtin == Builtin::DbCommon && target.id == 0) ||
                              (target.builtin == Builtin::VbCollection && target.id == 0) ||
                              (target.builtin == Builtin::Command && target.id == 0) ||
                              wrapper::constructor(target) ||
                              (target.builtin == Builtin::ProcessStart && target.id == 0) ||
                              target.builtin == Builtin::IPAddressCtor ||
                              (target.builtin == Builtin::TaskValue &&
                               (target.id == static_cast<uint32_t>(TaskOp::FactoryCtor) ||
                                target.id == static_cast<uint32_t>(TaskOp::PairCtor) ||
                                target.id == static_cast<uint32_t>(TaskOp::EventCtor))) ||
                              (target.builtin == Builtin::TaskValue &&
                               target.id == static_cast<uint32_t>(TaskOp::WorkCtor)) ||
                              target.builtin == Builtin::AsyncSourceCtor || target.builtin == Builtin::UriBuilderCtor ||
                              target.builtin == Builtin::UriCtor || target.builtin == Builtin::AppDomainCtor ||
                              (target.builtin == Builtin::IntList &&
                              (target.owner.kind == Kind::IntList || target.owner.kind == Kind::ReadOnlyBuilder ||
                               list_container(target.owner.kind) || target.owner == string_hash_set_type) &&
                               sig.instance && (target.method >> 24) == 0x0a &&
                               module_.tables.string(module_.tables.get(10, target.method & 0xffffffu, 1)) == ".ctor") ||
                              target.builtin == Builtin::StrongBoxCtor || target.builtin == Builtin::EventArgsCtor ||
                              root_bind::reference_ctor(target) ||
                              target.builtin == Builtin::ComponentEventCtor ||
                              target.builtin == Builtin::StringExtraCtor || target.builtin == Builtin::DynamicCtor ||
                              (target.builtin == Builtin::AssemblyContextCtor && !named_base) ||
                              target.builtin == Builtin::ExceptionEventCtor ||
                              target.builtin == Builtin::ExceptionCtor || target.builtin == Builtin::AttributeCtor ||
                              target.builtin == Builtin::TupleCtor || target.builtin == Builtin::StringRepeatCtor;
        if (LinkedHashSet::is_string_call(target) && (!plan_.dependencies || !plan_.dependencies->hash_set())) {
            reject("HashSet<string> requires linked CoreLib", 5);
        }
        const bool ctor = manager_ctor || base_ctor || protected_ctor || target.builtin == Builtin::ObjectCtor ||
                          target.builtin == Builtin::DelegateBaseCtor ||
                          target.builtin == Builtin::DelegateCtor ||
                          span_ctor || extension_ctor || new_only || target.builtin == Builtin::NativeIntegerCtor ||
                          (local && callee.name == ".ctor");
        if (local && callee.name == ".cctor") {
            reject("explicit class initializer call", 5);
        }
        const bool virtual_dispatch = ins.op == 0x6f || ins.op == 0xfe07;
        if ((target.builtin == Builtin::StringToString || target.builtin == Builtin::DelegateEquals ||
             target.builtin == Builtin::ObjectEquals || target.builtin == Builtin::DelegateHashCode ||
             target.builtin == Builtin::DelegateFamily || target.builtin == Builtin::DelegateAsync ||
             target.builtin == Builtin::DelegateSerialize) &&
            ins.op != 0x6f) {
            reject("object builtin requires virtual dispatch", 5);
        }
        // check_constraint already proved this declaration has no callable body.
        const bool static_fault = ins.op == 0x28 && ins.constraint && dispatch_fault(ins.implementation);
        if (local && (callee.flags & 0x0400u) && !virtual_dispatch && !static_fault) {
            reject("abstract method requires virtual dispatch");
        }
        if (virtual_dispatch && (!sig.instance || ctor)) {
            reject("invalid virtual method target");
        }
        if (ins.op == 0xfe06 || ins.op == 0xfe07) {
            // Keep value-type method addresses local to direct, unbound
            // construction. Invoke supplies the managed receiver at call time.
            const bool value_instance = target.owner.kind == Kind::Struct && sig.instance;
            if (!local || ctor || (value_instance &&
                (virtual_dispatch || (callee.flags & 0x0040u) || target.method != ins.operand ||
                 target.specialization || (target.owner.token >> 24) != 2 ||
                 lookup(module_.classes, target.owner.token).generic ||
                 state_.stack.empty() || state_.stack.back().type.kind != Kind::Null))) {
                reject("unsupported function pointer", 5);
            }
            // Keep the declaration token for signature verification. The
            // runtime checks receiver identity and chooses the actual override.
            if (ins.op == 0xfe07) {
                if (take(target.owner).may_be_boxed) {
                    reject("unsupported boxed virtual function pointer", 5);
                }
            }
            push({{Kind::Function, ins.operand}});
            state_.stack.back().virtual_pointer = ins.op == 0xfe07;
            return;
        }
        if ((create && !ctor) || (new_only && !create) || (ctor && (!sig.instance || sig.result.kind != Kind::Void))) {
            reject("invalid call or constructor form");
        }
        if (target.builtin == Builtin::LinkedJsonWriter) {
            const auto* writer = plan_.dependencies ? plan_.dependencies->json_writer(module_.image, ins.operand) : nullptr;
            if (plan_.image != &module_.image || !writer || target.method != ins.operand ||
                ins.constraint || ins.tail || writer->is_ctor() != create ||
                (writer->is_options() && ins.op != 0x28))
                reject("invalid linked JSON writer call");
        }
        if (target.builtin == Builtin::DelegateCtor) {
            if (!create) {
                reject("delegate constructor requires newobj");
            }
            create_delegate(target);
            return;
        }
        if (target.builtin == Builtin::SyncPrimitive &&
            target.id >= static_cast<uint32_t>(sync_primitive::Op::EnsureObject) &&
            target.id <= static_cast<uint32_t>(sync_primitive::Op::EnsureFlagFactory)) {
#include "vm/typed/sync_ensure_verify.inc"
        }
        if (target.builtin == Builtin::Atomic && !sig.parameters.empty() &&
            sig.parameters.front().kind == Kind::ReferenceAddress) {
            const bool delegate_slot = sig.result.kind == Kind::Delegate;
            const Type type = delegate_slot ? sig.result : (target.id >> 8) == 0x0e ? text : root_object;
            const auto count = sig.parameters.size();
            if (ins.op != 0x28 || ins.constraint || sig.instance || count > 3 ||
                (sig.result == Type{} ? count != 2 : sig.result != type))
                reject("invalid atomic reference call");
            if (count == 3) take(type);
            Slot replacement{};
            if (count > 1) {
                replacement = take(type);
                replacement.type = type;
                replacement.zero = false;
                replacement.native = false;
                replacement.slot_address = false;
            }
            const auto address = pop(Use::ClearReference);
            if (delegate_slot && !address.origin) {
                // A field address carries its FieldDef, while a frame address
                // carries the exact type and the identity of the variable.
                const auto& field = lookup(plan_.fields, address.type.token);
                const auto kind = field.is_static ? Kind::StaticReferenceAddress : Kind::ReferenceAddress;
                if (address.type.kind != kind || address.access != Access::Writable || field.read_only ||
                    field.type != type || sig.parameters.front().token != type.token)
                    reject("invalid atomic delegate field");
                push({type});
                return;
            }
            if (address.type != sig.parameters.front() || address.access != Access::Writable || !address.origin ||
                address.origin > declared_.size() || declared_[address.origin - 1] != type)
                reject("invalid atomic reference slot");
            auto& slot = state_.variables.at(address.origin - 1);
            if (sig.result != Type{}) {
                if (slot.type != type) reject("uninitialized atomic reference slot");
                push(slot);
            }
            // CompareExchange may leave either reference in the variable. Keep
            // both paths' restrictions on boxed values and exception handles.
            if (count == 3) join(slot, replacement, il_);
            else if (count == 2) slot = replacement;
            return;
        }
        Lifetime lifetime = Lifetime::External;
        if (checked_reference::layout(target)) {
            const auto selector = target.id & 0xff000000u;
            if (selector == checked_reference::unbox_struct) {
                if (target.owner.kind != Kind::Struct || sig.parameters.size() != 1 ||
                    sig.parameters[0] != root_object || sig.result != address_of(target.owner))
                    reject("invalid struct unbox call");
                take(root_object);
                root_layout(target.owner);
                push({sig.result, Lifetime::External, Access::Writable});
                return;
            }
            if ((selector == checked_reference::managed_size || selector == checked_reference::has_references) &&
                target.owner.kind == Kind::Struct) {
                root_layout(target.owner);
            }
        }
        if (checked_reference::matches(target)) {
            using Op = checked_reference::Op;
            const auto op = checked_reference::operation(target.id);
            auto access = Access::Writable;
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
                // These array handles stay local to the invocation. Accept them
                // as direct buffers without widening arbitrary object slots.
                if (*it == root_object && (op == Op::ReadCarrier || op == Op::WriteCarrier) &&
                    !state_.stack.empty() && (state_.stack.back().type == Type{Kind::ByteArray} ||
                    state_.stack.back().type == Type{Kind::LongArray})) {
                    pop();
                    continue;
                }
                const auto actual = take(*it);
                if (actual.lifetime == Lifetime::Frame) lifetime = Lifetime::Frame;
                if (actual.access == Access::ReadOnly) {
                    if (it + 1 == sig.parameters.rend() &&
                        (op == Op::Write || op == Op::CopyBlock || op == Op::FillBlock))
                        reject("readonly managed destination");
                    access = Access::ReadOnly;
                }
            }
            if (sig.result.kind == Kind::ByRef || sig.result.kind == Kind::ByteAddress) {
                push({sig.result, lifetime, access});
            } else if (sig.result.kind != Kind::Void) {
                push({sig.result});
            }
            return;
        }
        const bool integer_format = integer_try_format::linked(target);
        const bool local_invoke = target.builtin == Builtin::DelegateInvoke && (target.method >> 24) == 6 &&
                                  tagged_integer_parameters(sig);
        const auto* closed_borrow = local && !imported && !ins.constraint && target.specialization &&
            !sig.instance && callee.calling_convention == 0x10 ? &lookup(plan_.methods, target.specialization) : nullptr;
        const auto parameters = local_invoke ? directions(definition(target.method), sig) :
            local && !imported && (!target.specialization || closed_borrow)
                ? directions(callee, sig, closed_borrow) : Directions{};
        std::vector<size_t> out_arguments;
        for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
            if (it->kind == Kind::FunctionLocal) {
                compatible_pointer(*it, pop().type, il_);
                continue;
            }
            // Local calls and context enumeration project the managed
            // object to a loader ID. Do not admit other handle types.
            if ((local || target.builtin == Builtin::AssemblyContext) &&
                it->kind == Kind::AssemblyContext && (it->token >> 24) == 1 &&
                loader_context_ref(module_, it->token & 0xffffffu) && !state_.stack.empty() &&
                state_.stack.back().type.kind == Kind::Object) {
                take({Kind::Object, it->token});
                continue;
            }
            // Only the checked Object overloads consume these references.
            // Typed weak targets and their out slots still require exact types.
            if (*it == root_object && !state_.stack.empty() &&
                gc_object_argument(target, state_.stack.back().type)) {
                pop();
                continue;
            }
            if (*it == root_object && !state_.stack.empty() && root_bind::reference(state_.stack.back().type) &&
                (target.builtin == Builtin::GCKeepAlive ||
                 (target.builtin == Builtin::GCGetGeneration && state_.stack.back().type.kind == Kind::WeakTarget))) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::VectorOp && it->kind == Kind::IsaAddress) {
                value_receiver({Kind::IsaValue, it->token}, true);
                continue;
            }
            if (target.builtin == Builtin::VectorOp && (it->kind == Kind::ByRef ||
                it->kind == Kind::ByteAddress || it->kind == Kind::SingleAddress)) {
                const auto address = take(*it);
                if (address.lifetime != Lifetime::External || address.slot_address || address.machine_field ||
                    (sig.result.kind != Kind::IsaValue && address.access != Access::Writable))
                    reject("expected an array-backed vector address", 5);
                continue;
            }
            if (*it == array && target.builtin == Builtin::RuntimeHelper &&
                target.id == static_cast<uint32_t>(RuntimeHelperOp::InitializeArray) &&
                !state_.stack.empty() && state_.stack.back().type == Type{Kind::SingleArray}) {
                take({Kind::SingleArray});
                continue;
            }
            if (target.builtin == Builtin::SingleBuffer && it->kind == Kind::SingleAddress) {
                const auto address = take(*it);
                if (address.lifetime != Lifetime::External || address.slot_address || address.machine_field ||
                    (sig.result.kind == Kind::Void && address.access != Access::Writable))
                    reject("expected an array-backed Single address", 5);
                continue;
            }
            if (target.builtin == Builtin::IsaUnsupported &&
                (target.id & (1u << (sig.parameters.rend() - it - 1)))) {
                const auto pointer = take(*it);
                if (!pointer.native || !pointer.zero) reject("expected null native ISA pointer", 5);
                continue;
            }
            // GetInstance can return its DateTimeFormatInfo argument unchanged.
            if (target.builtin == Builtin::CalendarInstance && sig.result == Type{Kind::DateFormatInfo} &&
                *it == Type{Kind::InvariantCulture} && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::DateFormatInfo}) {
                take({Kind::DateFormatInfo});
                continue;
            }
            if (date_only_format_call(target) && *it == Type{Kind::InvariantCulture} && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::DateFormatInfo} && plan_.dependencies &&
                plan_.dependencies->date_format(module_.image, ins.constraint ? target.method : ins.operand,
                                                ins.constraint)) {
                take({Kind::DateFormatInfo});
                continue;
            }
            if (target.builtin == Builtin::Geometry && it->kind == Kind::GeometryAddress) {
                value_receiver({Kind::GeometryValue, it->token}, true);
                continue;
            }
            if (target.builtin == Builtin::MemoryView && static_cast<MemoryOp>(target.id) == MemoryOp::TryGetArray &&
                (it->kind == Kind::SegmentAddress || it->kind == Kind::ByteSegmentAddress)) {
                value_receiver({it->kind == Kind::SegmentAddress ? Kind::Segment : Kind::ByteSegment}, true);
                continue;
            }
            if (manager && manager_op == ManagerOp::Array && *it == Type{Kind::SegmentAddress}) {
                value_receiver({Kind::Segment}, true);
                continue;
            }
            if (target.builtin == Builtin::TraceValue && *it == value_address(trace_value::context)) {
                if (target.id != static_cast<uint32_t>(trace_value::Op::TryParse) || it != sig.parameters.rbegin())
                    reject("invalid activity context output");
                value_receiver(trace_value::context, true);
                continue;
            }
            if (target.builtin == Builtin::SymbolData && it->kind == Kind::SymbolAddress) {
                const auto operation = static_cast<symbols::Op>(target.id);
                if (operation != symbols::Op::ParameterList && operation != symbols::Op::WriteCursor)
                    reject("invalid symbol address");
                value_receiver({Kind::SymbolValue, it->token}, operation == symbols::Op::ParameterList);
                continue;
            }
            if ((target.builtin == Builtin::JsonReader || target.builtin == Builtin::JsonDocument) &&
                (it->kind == Kind::DateTimeAddress || it->kind == Kind::DateTimeOffsetAddress)) {
                value_receiver({it->kind == Kind::DateTimeAddress ? Kind::DateTime : Kind::DateTimeOffset}, true);
                continue;
            }
            if (target.builtin == Builtin::JsonSerializer && *it == Type{Kind::JsonReaderAddress}) {
                value_receiver({Kind::JsonReader}, false);
                continue;
            }
            if (target.builtin == Builtin::JsonReader && (*it == Type{Kind::JsonReaderAddress} ||
                *it == Type{Kind::GuidAddress} || *it == Type{Kind::DecimalAddress})) {
                if (it->kind == Kind::JsonReaderAddress) value_receiver({Kind::JsonReader}, false);
                else value_receiver({it->kind == Kind::GuidAddress ? Kind::GuidValue : Kind::Decimal}, true);
                continue;
            }
            if (target.builtin == Builtin::JsonDocument && *it == Type{Kind::JsonElementAddress}) {
                value_receiver({Kind::JsonElement}, true);
                continue;
            }
            if (target.builtin == Builtin::JsonDocument && *it == Type{Kind::DecimalAddress}) {
                value_receiver({Kind::Decimal}, true);
                continue;
            }
            if (target.builtin == Builtin::JsonDocument && *it == Type{Kind::GuidAddress}) {
                value_receiver({Kind::GuidValue}, true);
                continue;
            }
            if ((target.builtin == Builtin::TimeValue && *it == Type{Kind::TimeSpanAddress}) ||
                (target.builtin == Builtin::GuidValue && *it == Type{Kind::GuidAddress}) ||
                (target.builtin == Builtin::Uri && *it == Type{Kind::IPNetworkAddress}) ||
                (target.builtin == Builtin::DateValue && (*it == Type{Kind::DateTimeAddress} ||
                 (*it == Type{Kind::TimeSpanAddress} && date_deconstruct(target)) ||
                 *it == Type{Kind::DateTimeOffsetAddress} ||
                 *it == Type{Kind::DateOnlyAddress} || *it == Type{Kind::TimeOnlyAddress})) ||
                (target.builtin == Builtin::Decimal && *it == Type{Kind::DecimalAddress})) {
                const bool deconstruct = target.builtin == Builtin::DateValue && date_deconstruct(target) &&
                    sig.instance && sig.result == Type{} && target.owner == Type{Kind::DateTimeOffset} &&
                    sig.parameters.size() == 3 && sig.parameters[2] == Type{Kind::TimeSpanAddress} &&
                    sig.parameters[0] == Type{Kind::DateOnlyAddress} &&
                    sig.parameters[1] == Type{Kind::TimeOnlyAddress};
                if (!deconstruct && (sig.instance || sig.result != integer || it != sig.parameters.rbegin())) {
                    reject("invalid parsing output parameter");
                }
                value_receiver({it->kind == Kind::TimeSpanAddress ? Kind::TimeSpan :
                                it->kind == Kind::GuidAddress ? Kind::GuidValue :
                                it->kind == Kind::IPNetworkAddress ? Kind::IPNetwork :
                                it->kind == Kind::DateOnlyAddress ? Kind::DateOnly :
                                it->kind == Kind::TimeOnlyAddress ? Kind::TimeOnly :
                                it->kind == Kind::DateTimeOffsetAddress ? Kind::DateTimeOffset :
                                it->kind == Kind::DateTimeAddress ? Kind::DateTime : Kind::Decimal}, true);
                continue;
            }
            if (target.builtin == Builtin::TaskSpan && it->kind == Kind::TaskInlineAddress) {
                if (!task_inline_type(module_, it->token)) reject("invalid inline task owner");
                value_receiver({Kind::TaskInline, it->token}, false);
                lifetime = Lifetime::Frame;
                continue;
            }
            if ((local && projected_parameter(*it)) || (target.builtin == Builtin::ProcessStart &&
                (target.owner == managed_stack::frame || target.owner == managed_stack::trace) &&
                *it == Type{Kind::I32, 2})) {
                take({it->kind});
                continue;
            }
            if (annotations::name_count(target) && !state_.stack.empty() &&
                state_.stack.back().type == annotations::names) {
                take(annotations::names);
                continue;
            }
            if (target.builtin == Builtin::ObjectEquals && *it == root_object && state_.stack.size() >= 2 &&
                access_model::value_type(state_.stack.back().type) &&
                access_model::value_type(state_.stack[state_.stack.size() - 2].type)) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::ComponentEvent && sig.instance && *it == root_object &&
                it + 1 == sig.parameters.rend() && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::StrongBox}) {
                const auto operation = static_cast<ComponentEventOp>(target.id);
                if (operation != ComponentEventOp::Add && operation != ComponentEventOp::Remove &&
                    operation != ComponentEventOp::Read && operation != ComponentEventOp::Write) {
                    reject("unsupported event key");
                }
                pop();
                continue;
            }
            if (target.builtin == Builtin::MemoryView && *it == Type{Kind::PinPointer}) {
                const auto pointer = pop();
                if (pointer.type != *it && !(pointer.native && pointer.zero)) reject("unsupported pin pointer source", 5);
                continue;
            }
            if (target.builtin == Builtin::SpanOperation && sig.instance && *it == root_object &&
                (target.owner == Type{Kind::IndexValue} || target.owner == Type{Kind::RangeValue}) &&
                !state_.stack.empty() && state_.stack.back().type == Type{Kind::BoxedInterval}) {
                pop();
                continue;
            }
            if (!state_.stack.empty() &&
                (((target.builtin == Builtin::ArrayCopy || constrained_array_copy(target) || reference_copy_to) &&
                  *it == array) ||
                 ((target.builtin == Builtin::ArrayClear || local) && *it == Type{Kind::SystemArray}))) {
                // Keep the concrete array kind for GC and runtime element
                // identity checks. Do not widen int[] or other array APIs.
                const auto value = state_.stack.back().type;
                if (reference_copy_to || value == Type{Kind::ObjectArray} || closed_vector(value) ||
                    (value.kind == Kind::ObjectArray && local_vector_element(value.token))) {
                    pop();
                    continue;
                }
            }
            if (*it == array && !state_.stack.empty() &&
                (target.builtin == Builtin::ArrayCopy ||
                 (target.builtin == Builtin::ArrayExtension && target.id == static_cast<uint32_t>(ArrayOp::Copy))) &&
                (state_.stack.back().type.kind == Kind::StructArray ||
                 state_.stack.back().type.kind == Kind::SystemArray)) {
                // Copy validates both ranks and element identities at runtime.
                pop();
                continue;
            }
            // A captured Object[] is a Storage reference. The MethodInfo overload
            // checks its actual element type against the static first parameter.
            if (target.builtin == Builtin::DelegateCreate && (target.id & HasFirstArgument) &&
                !(target.id & ByMethodName) && *it == root_object && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::ObjectArray}) {
                take({Kind::ObjectArray});
                continue;
            }
            if (target.builtin == Builtin::ObjectReferenceEquals && *it == root_object &&
                !state_.stack.empty() && (persistent::container(state_.stack.back().type.kind) ||
                                         app_domain_reference(state_.stack.back().type) ||
                                         state_.stack.back().type == Type{Kind::ObjectArray} ||
                                         record_reference(state_.stack.back().type) ||
                                         state_.stack.back().type.kind == Kind::SystemArray ||
                                         state_.stack.back().type.kind == Kind::StructArray)) {
                pop();
                continue;
            }
            if ((target.builtin == Builtin::ObjectEquals || target.builtin == Builtin::AttributeEquals) &&
                *it == root_object && state_.stack.size() >= 2 && default_event(state_.stack.back().type) &&
                default_event(state_.stack[state_.stack.size() - 2].type)) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::BitCollections && !state_.stack.empty()) {
                const auto actual = state_.stack.back().type;
                const bool common = actual == Type{Kind::Null} || actual == Type{Kind::ObjectArray} ||
                    actual == Type{Kind::Array} || actual == Type{Kind::BooleanArray};
                if ((*it == Type{Kind::BoxSource} && (common || actual == Type{Kind::BoxStack} ||
                    actual == Type{Kind::BoxQueue} || actual == Type{Kind::PackedBits})) ||
                    (*it == Type{Kind::SystemArray} && (common || actual == Type{Kind::ByteArray}))) {
                    pop();
                    continue;
                }
            }
            if (target.builtin == Builtin::LegacyList && *it == Type{Kind::ObjectArray} &&
                !state_.stack.empty() && state_.stack.back().type == array) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::LegacyList && *it == Type{Kind::LegacyCollection} &&
                !state_.stack.empty() && state_.stack.back().type == Type{Kind::ObjectArray}) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::LateBinding && *it == Type{Kind::SystemArray} &&
                !state_.stack.empty()) {
                const auto value = state_.stack.back().type;
                if (value == array || value == Type{Kind::ObjectArray} || value == Type{Kind::StringArray} ||
                    value == Type{Kind::CharArray} || value == Type{Kind::ByteArray}) {
                    pop();
                    continue;
                }
            }
            // The wide Sum overload accepts IEnumerable<Int64>. Only this
            // authenticated call may consume a projected sequence in place
            // of the existing concrete array. It never gains array access.
            if (!linked_ && *it == Type{Kind::LongArray} && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::QueryNumbers, 10} &&
                plan_.sequences.count(ins.operand) && local_cursor::consumer(target) &&
                sig.parameters.size() == 1 && sig.result == Type{Kind::I64}) {
                pop();
                continue;
            }
            if (!linked_ && it->kind == Kind::QueryNumbers && !state_.stack.empty() &&
                state_.stack.back().type.kind == Kind::NullableIntegerArray &&
                plan_.sequences.count(ins.operand) && local_cursor::consumer(target) &&
                sig.parameters.size() == 1 && numeric_query::nullable_array(sig.result) == state_.stack.back().type) {
                pop();
                continue;
            }
            if (!linked_ && !state_.stack.empty() && state_.stack.back().type.kind == Kind::Object &&
                plan_.sequences.count(ins.operand) && local_cursor::consumer(target) &&
                *it == sig.parameters.front() && it->kind != Kind::QueryNumbers &&
                ((local_cursor::single_value(target.id) &&
                  local_cursor::single_source(module_, plan_, state_.stack.back().type.token)) ||
                 ((local_cursor::enumeration_terminal(target.id) || local_cursor::single_predicate(target.id) ||
                   (local_cursor::count_terminal(target.id) &&
                    local_cursor::range_interfaces(module_, state_.stack.back().type.token))) &&
                  local_cursor::enumeration_source(module_, plan_, state_.stack.back().type.token)) ||
                 (local_cursor::count_terminal(target.id) &&
                  local_cursor::counted_source(module_, plan_, state_.stack.back().type.token)) ||
                 (local_cursor::element_terminal(target.id) &&
                  local_cursor::collection_source(module_, plan_, state_.stack.back().type.token)) ||
                 (!local_cursor::single_value(target.id) && !local_cursor::single_predicate(target.id) &&
                  (local_cursor::value_terminal(target.id) || local_cursor::last_predicate(target.id) ||
                   local_cursor::element_terminal(target.id) || local_cursor::count_terminal(target.id)
                       ? local_cursor::range_source(module_, plan_, state_.stack.back().type.token)
                       : !local_cursor::enumeration_terminal(target.id) &&
                         local_cursor::verified(module_, plan_, state_.stack.back().type.token,
                                                local_cursor::source_tag(target)))) ||
                 (bindings_ && target.id == static_cast<uint32_t>(LinqOp::Sum) &&
                  bindings_->range_source(plan_, state_.stack.back().type.token)))) {
                pop();
                continue;
            }
            if (LinkedHashSet::is_string_call(target) && *it == Type{Kind::StringList} && !state_.stack.empty()) {
                const auto actual = state_.stack.back().type;
                if (actual == Type{Kind::Null} || actual == Type{Kind::StringArray} ||
                    actual == Type{Kind::StringList} || actual == string_hash_set_type) {
                    pop();
                    continue;
                }
            }
            if (*it == Type{Kind::IntEnumerable}) {
                // A verified list local can be widened to the enumerable
                // argument at this linked terminal call. Never turn it
                // back into a concrete receiver for other operations.
                if (!linked_ && plan_.sequences.count(ins.operand) && local_cursor::consumer(target) &&
                    (local_cursor::value_terminal(target.id) || local_cursor::predicate_terminal(target.id) ||
                     local_cursor::element_terminal(target.id) || local_cursor::count_terminal(target.id) ||
                     local_cursor::long_count_terminal(target.id) || local_cursor::numeric_selector(target)) &&
                    !state_.stack.empty() &&
                    (state_.stack.back().type == list_interface::writable ||
                     state_.stack.back().type == list_interface::readable)) {
                    pop();
                    continue;
                }
                if (local && !sig.instance && ins.op == 0x28) {
                    take(*it);
                    continue;
                }
                if (target.builtin == Builtin::IntList && immutable_kind(target.owner.kind)) {
                    if (!state_.stack.empty() && linear_int_container(state_.stack.back().type)) pop();
                    else take(*it);
                    continue;
                }
                if (target.builtin == Builtin::IntList && persistent::operation(target.id) && !state_.stack.empty() &&
                    (persistent::container(state_.stack.back().type.kind) || linear_int_container(state_.stack.back().type))) {
                    pop();
                    continue;
                }
                if (target.builtin == Builtin::IntImmutableArray) {
                    if (!state_.stack.empty() && linear_int_container(state_.stack.back().type)) pop();
                    else take(*it);
                    continue;
                }
                if (!state_.stack.empty() && state_.stack.back().type == Type{Kind::ReadOnlyBuilder} &&
                    (target.builtin == Builtin::LinqArray ||
                     (target.builtin == Builtin::IntList && list_accepts_array(target.id)))) {
                    pop();
                    continue;
                }
                if (target.builtin == Builtin::IntMap) {
                    if (!state_.stack.empty() && (state_.stack.back().type == Type{Kind::IntMap, map_frozen_set} ||
                        state_.stack.back().type == Type{Kind::IntMap, map_generic_sequence} ||
                        state_.stack.back().type == Type{Kind::IntMap, map_collection} ||
                        linear_int_container(state_.stack.back().type))) pop();
                    else take(*it);
                    continue;
                }
                const bool contract = target.builtin == Builtin::ArrayCallback &&
                    (target.id == static_cast<uint32_t>(ArrayCallbackOp::ContractAny) ||
                     target.id == static_cast<uint32_t>(ArrayCallbackOp::ContractAll));
                if ((contract || target.builtin == Builtin::LinqArray || (target.builtin == Builtin::IntList &&
                    linear_container(target.owner.kind) && (target.id == static_cast<uint32_t>(ListOp::SourceCtor) ||
                    set_sequence_op(static_cast<ListOp>(target.id))))) &&
                    !state_.stack.empty() && linear_int_container(state_.stack.back().type)) {
                    pop();
                    continue;
                }
                if (target.builtin == Builtin::IntList && set_sequence_op(static_cast<ListOp>(target.id))) {
                    // Defer lazy sources until their short-circuit and callback semantics are modeled.
                    if (!state_.stack.empty() && state_.stack.back().type.kind == Kind::IntEnumerable)
                        reject("deferred set operand", 5);
                    take(*it);
                    continue;
                }
                if (target.builtin == Builtin::WebCodec) {
                    take(*it);
                    continue;
                }
                if (!contract && target.builtin != Builtin::LinqArray &&
                    (target.builtin != Builtin::IntList || !list_accepts_array(target.id))) {
                    reject("unsupported enumerable consumer", 5);
                }
                take(*it);
                continue;
            }
            if (target.builtin == Builtin::AppDomain && target.owner.kind == Kind::AppDomain &&
                sig.instance && sig.result == integer && sig.parameters.size() == 1 && *it == root_object &&
                !state_.stack.empty() && state_.stack.back().type == target.owner &&
                runtime_type(module_, target.owner.token & 0xffffffu, "Version")) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::AppDomain && target.owner == Type{Kind::OSPlatform} &&
                sig.instance && *it == root_object && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::BoxedOSPlatform}) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::InteropWrapper && target.id == wrapper::NewObject &&
                target.owner.token == wrapper::Currency && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::BoxedDecimal}) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::Decimal && target.owner == Type{Kind::Decimal} &&
                sig.instance && *it == root_object && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::BoxedDecimal}) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::ObjectEquals && *it == root_object && state_.stack.size() >= 2 &&
                (state_.stack.back().type == Type{Kind::StringInfo} ||
                 state_.stack.back().type == Type{Kind::IdnMapping}) &&
                state_.stack[state_.stack.size() - 2].type == state_.stack.back().type) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::ObjectEquals && *it == root_object && state_.stack.size() >= 2) {
                const auto header = [](Type t) {
                    return t.kind == Kind::IoRecord && network_option::header_text(t.token);
                };
                if (header(state_.stack[state_.stack.size() - 2].type) && header(state_.stack.back().type)) {
                    pop();
                    continue;
                }
            }
            if (target.builtin == Builtin::ObjectEquals && *it == root_object && state_.stack.size() >= 2 &&
                (state_.stack.back().type == Type{Kind::Uri} || state_.stack.back().type == Type{Kind::UriBuilder} ||
                 state_.stack.back().type == Type{Kind::ZoneRule} ||
                 state_.stack.back().type == Type{Kind::DateZoneInfo} ||
                 state_.stack.back().type == Type{Kind::IPAddress} || state_.stack.back().type == Type{Kind::HttpMethod} ||
                 state_.stack.back().type == Type{Kind::SocketAddress} ||
                 state_.stack.back().type == Type{Kind::PhysicalAddress} ||
                 state_.stack.back().type == Type{Kind::DesignCommand} ||
                 state_.stack.back().type == Type{Kind::IoRecord, network_option::CookieValue} ||
                 endpoint_kind(state_.stack.back().type.kind)) &&
                state_.stack[state_.stack.size() - 2].type == state_.stack.back().type) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::ObjectStaticEquals && *it == root_object && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::Uri}) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::ObjectEquals && *it == root_object && state_.stack.size() >= 2 &&
                state_.stack[state_.stack.size() - 2].type == Type{Kind::Uri} &&
                (state_.stack.back().type == Type{Kind::String} || state_.stack.back().type == Type{Kind::Null} ||
                 state_.stack.back().type == root_object)) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::ObjectEquals && *it == root_object && state_.stack.size() >= 2 &&
                state_.stack[state_.stack.size() - 2].type == dynamic_detail::call_info) {
                take(dynamic_detail::call_info);
                continue;
            }
            if (*it == root_object && !state_.stack.empty() && tuple_handle(state_.stack.back().type) &&
                (target.builtin == Builtin::TupleObject || target.builtin == Builtin::ObjectEquals)) {
                check_extension(ins, target);
                pop();
                continue;
            }
            // Both helpers accept System.Array, but only these primitive
            // representations have a checked byte view in the interpreter.
            if ((*it == array && target.builtin == Builtin::RuntimeHelper &&
                 target.id == static_cast<uint32_t>(RuntimeHelperOp::InitializeArray)) ||
                (*it == Type{Kind::PrimitiveArray} && target.builtin == Builtin::Buffer)) {
                const auto source = pop().type;
                if (source == Type{Kind::SingleArray}) continue;
                if (target.builtin == Builtin::RuntimeHelper &&
                    (source == Type{Kind::I8Array} || source == Type{Kind::BooleanArray} ||
                     source == Type{Kind::I16Array} || source == Type{Kind::U16Array} ||
                     source == Type{Kind::U32Array} || source == Type{Kind::ULongArray} ||
                     source == Type{Kind::DoubleArray})) continue;
                if (source != array && source != Type{Kind::ByteArray} && source != Type{Kind::LongArray} &&
                    source != Type{Kind::CharArray} && source != Type{Kind::Null}) reject("expected primitive array");
                continue;
            }
            if (it->kind == Kind::ReferenceAddress && target.builtin == Builtin::RegexMember &&
                target.id == static_cast<uint32_t>(regex_bcl::Op::TryGroup)) {
                const auto output = pop(Use::ClearReference);
                constexpr Type group{Kind::RegexReference, regex_bcl::Group};
                if (!stack_call || output.type != *it || output.access != Access::Writable || !output.origin ||
                    output.origin > declared_.size() || declared_[output.origin - 1] != group)
                    reject("invalid regular expression group output");
                state_.variables.at(output.origin - 1) = {group};
                continue;
            }
            if (it->kind == Kind::ReferenceAddress) {
                if (local && !sig.instance && !linked_ && !function_.origin) {
                    const auto index = static_cast<size_t>(sig.parameters.rend() - it - 1);
                    const bool out = parameters.output(index);
                    const bool reads_only = parameters.reads_only(index);
                    const auto address = pop(Use::ClearReference);
                    if (address.type != *it || address.lifetime == Lifetime::None)
                        reject("invalid local reference address argument");
                    if (!out && address.origin && state_.variables.at(address.origin - 1).type.kind == Kind::Void)
                        reject("read through uninitialized reference address");
                    if (!out && address.out_argument &&
                        !state_.variables.at(address.out_argument - 1).out_written)
                        reject("read from unassigned out parameter");
                    if (address.access != Access::Writable && !reads_only)
                        reject("readonly reference address argument");
                    if (out) {
                        if (const auto origin = address.out_argument ? address.out_argument : address.origin)
                            out_arguments.push_back(origin - 1);
                    }
                    if (address.lifetime == Lifetime::Frame) lifetime = Lifetime::Frame;
                    continue;
                }
                if (target.builtin == Builtin::IoRecord && target.owner == io_record::resources::reader &&
                    target.id == static_cast<uint32_t>(io_record::resources::Op::ReadData)) {
                    const Type slot{it->token ? Kind::ByteArray : Kind::String};
                    const auto address = pop(Use::ClearReference);
                    if (address.type != *it || address.access != Access::Writable || !address.origin ||
                        address.origin > declared_.size() || declared_[address.origin - 1] != slot)
                        reject("invalid resource output");
                    state_.variables.at(address.origin - 1) = {slot};
                    continue;
                }
                if (target.builtin == Builtin::JsonReader || target.builtin == Builtin::JsonDocument) {
                    const Type out = it->token == static_cast<uint32_t>(Kind::JsonDoc) ? json_dom::doc : Type{Kind::ByteArray};
                    const auto dest = pop(Use::ClearReference);
                    if (dest.type != *it || dest.access != Access::Writable || dest.origin <= arguments_ ||
                        dest.origin > declared_.size() || declared_[dest.origin - 1] != out)
                        reject("invalid JSON reference output");
                    state_.variables.at(dest.origin - 1) = {out};
                    continue;
                }
                if (target.builtin == Builtin::JsonNode) {
                    const auto dest = pop(Use::ClearReference);
                    if (dest.type != *it || dest.access != Access::Writable || dest.origin <= arguments_ ||
                        dest.origin > declared_.size() || declared_[dest.origin - 1] != json_tree::node)
                        reject("invalid JSON node output");
                    state_.variables.at(dest.origin - 1) = {json_tree::node};
                    continue;
                }
                if (target.builtin == Builtin::LegacyMap) {
                    const auto address = pop(Use::ClearReference);
                    if (address.type != *it || address.access != Access::Writable || !address.origin ||
                        address.origin > declared_.size() || declared_[address.origin - 1] != root_object)
                        reject("invalid DictionaryEntry deconstruction destination");
                    state_.variables.at(address.origin - 1) = {root_object};
                    continue;
                }
                if ((target.builtin == Builtin::BasicSpecial && !it->token) ||
                    (target.builtin == Builtin::MemoryView &&
                     static_cast<MemoryOp>(target.id) == MemoryOp::TryGetString) ||
                    (LinkedHashSet::is_string_call(target) &&
                     target.id == static_cast<uint32_t>(ListOp::TryGetValue) && !it->token)) {
                    const auto address = pop(Use::ClearReference);
                    if (address.type != *it || address.access != Access::Writable || !address.origin ||
                        address.origin > declared_.size() || declared_[address.origin - 1] != Type{Kind::String})
                        reject("invalid string memory output");
                    state_.variables.at(address.origin - 1) = {{Kind::String}};
                    continue;
                }
                if (target.builtin == Builtin::RootOperation) {
                    const auto output = root_bind::element(target.owner);
                    const auto address = pop(Use::ClearReference);
                    if (address.type != *it || address.access != Access::Writable || !address.origin ||
                        declared_.at(address.origin - 1) != output) reject("invalid weak target output");
                    state_.variables.at(address.origin - 1) = {output};
                    continue;
                }
                if (target.builtin == Builtin::AppDomain) {
                    const Type version{Kind::AppDomain, it->token};
                    const auto address = pop(Use::ClearReference);
                    if (sig.instance || sig.result != integer || it != sig.parameters.rbegin() ||
                        !valid_handle(version) || !runtime_type(module_, it->token & 0xffffffu, "Version") ||
                        address.type != *it || address.access != Access::Writable || address.origin <= arguments_ ||
                        address.origin > declared_.size() || declared_[address.origin - 1] != version) {
                        reject("expected writable Version output");
                    }
                    state_.variables.at(address.origin - 1) = {version};
                    continue;
                }
                if (target.builtin == Builtin::GCCollect && target.owner == array_handle::weak &&
                    target.id == static_cast<uint32_t>(array_handle::Op::TryGet)) {
                    const auto address = pop(Use::ClearReference);
                    if (address.type != *it || address.access != Access::Writable || !address.origin ||
                        declared_.at(address.origin - 1) != array) reject("invalid weak array output");
                    state_.variables.at(address.origin - 1) = {array};
                    continue;
                }
                const bool resize = target.builtin == Builtin::ArrayCallback;
                const Type type = resize ? array : root_object;
                const auto address = pop(Use::ClearReference);
                const bool data_out = target.builtin == Builtin::DbCommon &&
                    target.id == static_cast<uint32_t>(db_common::Op::TryGet);
                if ((!resize && !data_out && target.builtin != Builtin::BasicSpecial &&
                     target.builtin != Builtin::EnumOperation && target.builtin != Builtin::Dynamic &&
                     !activity_tags::lookup(target)) ||
                    *it != Type{Kind::ReferenceAddress, static_cast<uint32_t>(type.kind)} ||
                    address.type != *it || address.access != Access::Writable || !address.origin ||
                    declared_.at(address.origin - 1) != type) reject("invalid reference output slot");
                auto& slot = state_.variables.at(address.origin - 1);
                if (resize && slot.type != type) reject("uninitialized array reference");
                slot = {type};
                continue;
            }
            if (target.builtin == Builtin::CalendarInstance && *it == Type{Kind::DateZoneInfoAddress}) {
                const auto address = take(*it, true);
                if (it != sig.parameters.rbegin() || !address.slot_address || address.origin <= arguments_ ||
                    address.access != Access::Writable || declared_.at(address.origin - 1) != Type{Kind::DateZoneInfo})
                    reject("invalid time zone output");
                state_.variables.at(address.origin - 1) = {{Kind::DateZoneInfo}};
                continue;
            }
            if (target.builtin == Builtin::Uri &&
                (*it == Type{Kind::UriAddress} || *it == Type{Kind::IPAddressAddress} ||
                 *it == Type{Kind::PhysicalAddressRef} ||
                 *it == Type{Kind::IPEndPointAddress})) {
                const auto address = take(*it, true);
                const Type output{it->kind == Kind::UriAddress ? Kind::Uri :
                    it->kind == Kind::PhysicalAddressRef ? Kind::PhysicalAddress :
                    it->kind == Kind::IPAddressAddress ? Kind::IPAddress : Kind::IPEndPoint};
                if (sig.instance || sig.result != integer || it != sig.parameters.rbegin() ||
                    !address.slot_address || address.origin <= arguments_ || address.access != Access::Writable ||
                    declared_.at(address.origin - 1) != output) reject("invalid reference output");
                state_.variables.at(address.origin - 1) = {output};
                continue;
            }
            if (target.builtin == Builtin::Uri && it->kind == Kind::HttpRecordRef) {
                const auto address = take(*it, true);
                const Type output{Kind::IoRecord, it->token};
                if (sig.instance != (it->token == network_option::header_values) ||
                    sig.result != integer || it != sig.parameters.rbegin() ||
                    !address.slot_address || address.origin <= arguments_ || address.access != Access::Writable ||
                    declared_.at(address.origin - 1) != output) reject("invalid HTTP header destination");
                state_.variables.at(address.origin - 1) = {output};
                continue;
            }
            if (target.builtin == Builtin::StringComparer && *it == Type{Kind::CompareInfoAddress}) {
                const auto address = take(*it, true);
                if (!address.slot_address || !address.origin || address.access != Access::Writable ||
                    declared_.at(address.origin - 1) != Type{Kind::CompareInfo}) reject("invalid CompareInfo output");
                state_.variables.at(address.origin - 1) = {{Kind::CompareInfo}};
                continue;
            }
            if (target.builtin == Builtin::Binary && it->kind == Kind::ByteAddress) {
                const auto address = take(*it);
                if (binary_operation_kind(target.id) != BinaryOp::CreateSpan || !byte_span(sig.result) ||
                    (sig.result.kind == Kind::ByteSpan && address.access != Access::Writable))
                    reject("invalid byte span source", 5);
                if (address.lifetime == Lifetime::Frame) lifetime = Lifetime::Frame;
                continue;
            }
            if (target.builtin == Builtin::Binary &&
                (it->kind == Kind::NativeAddress || it->kind == Kind::ByRef) &&
                (binary_operation_kind(target.id) == BinaryOp::WriteReference ||
                 binary_operation_kind(target.id) == BinaryOp::TryWriteReference)) {
                // An in T argument reads an initialized slot and cannot make
                // an otherwise uninitialized variable available to later IL.
                if (!take(*it).slot_address) reject("marshal write requires a numeric slot", 5);
                continue;
            }
            if (target.builtin == Builtin::ByteSequence) {
                if (it->kind == Kind::BufferCursorAddress) {
                    // ref reader, ref position and in sequence must be initialized.
                    const bool output = sig.instance && it->token == 0 && sig.result.kind == Kind::I32;
                    value_receiver({Kind::BufferCursor, it->token}, output);
                    continue;
                }
                if (it->kind == Kind::ReadOnlyByteMemoryAddress) {
                    value_receiver({Kind::ReadOnlyByteMemory}, true);
                    continue;
                }
                if (it->kind == Kind::ByteSpanAddress) {
                    span_receiver({Kind::ReadOnlyByteSpan}, true);
                    continue;
                }
                if (it->kind == Kind::ByRef || it->kind == Kind::NativeAddress) {
                    const auto address = take(*it, true);
                    if (!address.slot_address || address.access != Access::Writable)
                        reject("reader output requires a writable numeric slot");
                    if (address.origin) state_.variables.at(address.origin - 1) = {
                        it->kind == Kind::ByRef ? integer : Type{Kind::I64}};
                    continue;
                }
            }
            if (target.builtin == Builtin::SyncPrimitive && *it == Type{Kind::LockCookieAddress}) {
                const auto address = take(*it);
                if (!address.slot_address || address.access != Access::Writable)
                    reject("lock cookie requires a writable local", 5);
                continue;
            }
            if (target.builtin == Builtin::SyncPrimitive && *it == Type{Kind::ByRef, 2}) {
                if (target.owner.kind == Kind::SpinValue) {
                    const auto flag = take(*it);
                    if (flag.access != Access::Writable || !flag.slot_address)
                        reject("spin lock requires writable Boolean slot");
                    continue;
                }
                const auto output = take(*it, true);
                if (!output.slot_address || output.access != Access::Writable || !output.origin || target.id)
                    reject("handle creation requires a writable Boolean slot");
                // Boolean locals have a narrow address but load as I4.
                state_.variables.at(output.origin - 1) = {integer};
                continue;
            }
            // Monitor observes reference identity only. Do not permit a
            // Thread to escape into arbitrary System.Object locations.
            if (target.builtin == Builtin::Atomic && target.id >= static_cast<uint32_t>(AtomicOp::Enter) &&
                target.id <= static_cast<uint32_t>(AtomicOp::Wait) && *it == root_object &&
                !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::SyncPrimitive, sync_primitive::ActiveThread}) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::Atomic &&
                (it->kind == Kind::ByRef || it->kind == Kind::NativeAddress || it->kind == Kind::CharAddress)) {
                const auto address = take(*it);
                // Monitor reads lockTaken before publishing success. A Boolean&
                // can point into a field or arrive through a caller's ref slot.
                // take() also rejects uninitialized locals and unassigned out.
                if (*it == boolean_address && (target.id == static_cast<uint32_t>(AtomicOp::Enter) ||
                    target.id == static_cast<uint32_t>(AtomicOp::TryEnter))) {
                    monitor_flag(address);
                    continue;
                }
                if (address.access != Access::Writable ||
                    ((it->kind != Kind::ByRef || it->token) && !address.slot_address)) {
                    reject("atomic call requires a writable managed location");
                }
                continue;
            }
            if (target.builtin == Builtin::Utf8Text && *it == utf8_text::address) {
                value_receiver(utf8_text::standard, true);
                continue;
            }
            if (target.builtin == Builtin::Utf8Text && (target.id & 255) == utf8_text::Read &&
                (target.id >> 8) >= 14 && *it == utf8_text::scalar(target.id >> 8, true)) {
                value_receiver(utf8_text::scalar(target.id >> 8, false), true);
                continue;
            }
            if (target.builtin == Builtin::Utf8Text &&
                (it->kind == Kind::ByRef || it->kind == Kind::NativeAddress)) {
                const auto pointer = take(*it, true);
                if (pointer.access != Access::Writable ||
                    ((it->kind == Kind::NativeAddress || it->token) && !pointer.slot_address))
                    reject("expected writable UTF-8 output", 5);
                if (pointer.origin) state_.variables.at(pointer.origin - 1) =
                    {it->kind == Kind::NativeAddress ? declared_.at(pointer.origin - 1) : integer};
                continue;
            }
            if ((target.builtin == Builtin::Binary || target.builtin == Builtin::MathScalar ||
                 target.builtin == Builtin::JsonDocument || target.builtin == Builtin::JsonReader ||
                 target.builtin == Builtin::GenericNumber) && it->kind == Kind::NativeAddress) {
                const auto address = take(*it, true);
                if (!address.slot_address || !address.origin || address.access != Access::Writable) {
                    reject("binary output requires a writable numeric slot");
                }
                state_.variables.at(address.origin - 1) = {declared_.at(address.origin - 1)};
                continue;
            }
            if (target.builtin == Builtin::WideMember && it->kind == Kind::NativeAddress) {
                const bool sign = (target.id & 0x100u) != 0;
                if (*it != wide_members::address(sign)) reject("invalid wide integer output type");
                value_receiver(wide_members::value(sign), true);
                continue;
            }
            if (target.builtin == Builtin::BigInteger && *it == big_integer::address_type) {
                value_receiver(big_integer::value_type, true);
                continue;
            }
            if (target.builtin == Builtin::Complex && *it == complex_number::address_type) {
                value_receiver(complex_number::value_type, true);
                continue;
            }
            if (target.builtin == Builtin::Char && *it == Type{Kind::CharAddress}) {
                const auto address = take(*it, true);
                if (address.access != Access::Writable) reject("readonly character output", 5);
                if (address.origin) state_.variables.at(address.origin - 1) = {integer};
                continue;
            }
            if (it->kind == Kind::InterpolatedAddress || it->kind == Kind::AppendHandlerAddress ||
                it->kind == Kind::WriteHandlerAddress) {
                const auto handler = it->kind == Kind::WriteHandlerAddress ? Kind::WriteHandler :
                                     it->kind == Kind::AppendHandlerAddress ? Kind::AppendHandler : Kind::Interpolated;
                value_receiver({handler}, false);
                continue;
            }
            if (target.builtin == Builtin::Rune && *it == Type{Kind::RuneAddress}) {
                value_receiver({Kind::Rune}, true);
                continue;
            }
            if ((target.builtin == Builtin::NativeTryParse || target.builtin == Builtin::NativeBigMul) &&
                it == sig.parameters.rbegin()) {
                native_destination();
                continue;
            }
            if ((target.builtin == Builtin::Binary || target.builtin == Builtin::TupleDeconstruct ||
                 (target.builtin == Builtin::IntList && list_container(target.owner.kind)) ||
                 (target.builtin == Builtin::ArrayCallback &&
                  target.id == static_cast<uint32_t>(ArrayCallbackOp::ContractReturn)) ||
                 target.builtin == Builtin::IntMap ||
                 target.builtin == Builtin::LinqArray ||
                 target.builtin == Builtin::Rune || target.builtin == Builtin::EnumOperation ||
                 target.builtin == Builtin::Composite || target.builtin == Builtin::StringComparer ||
                 target.builtin == Builtin::TimeValue || target.builtin == Builtin::AppDomain ||
                 target.builtin == Builtin::WebCodec ||
                 target.builtin == Builtin::DateValue || target.builtin == Builtin::TextCodec ||
                 target.builtin == Builtin::Complex ||
                 target.builtin == Builtin::GenericNumber ||
                 target.builtin == Builtin::WideMember ||
                 target.builtin == Builtin::BigInteger ||
                 target.builtin == Builtin::Geometry || target.builtin == Builtin::ColorValue ||
                 (target.builtin == Builtin::SymbolData && target.owner == symbols::value(symbols::Reader)) ||
                 target.builtin == Builtin::JsonReader ||
                 target.builtin == Builtin::JsonNode ||
                 target.builtin == Builtin::JsonDocument ||
                 target.builtin == Builtin::GuidValue || target.builtin == Builtin::MathScalar ||
                 (target.builtin == Builtin::Uri && sig.parameters.front() != Type{Kind::String}) ||
                 target.builtin == Builtin::Decimal || target.builtin == Builtin::ConvertValue ||
                 target.builtin == Builtin::Interpolated ||
                 target.builtin == Builtin::MetadataQuery ||
                 target.builtin == Builtin::MaskedText ||
                 handle_call || target.builtin == Builtin::PathValue ||
                 target.builtin == Builtin::NativeTryFormat) && it->kind == Kind::ByRef) {
                const auto address = take(*it, true);
                if (address.access != Access::Writable) reject("readonly output parameter", 5);
                if ((target.builtin == Builtin::NativeTryFormat || it->token) &&
                    !address.slot_address) reject("output requires a variable address");
                if (integer_format) {
                    if (const auto origin = address.out_argument ? address.out_argument : address.origin)
                        out_arguments.push_back(origin - 1);
                } else if (address.origin) state_.variables.at(address.origin - 1) = {integer};
                continue;
            }
            // The constructor itself rejects arrays containing managed references.
            // Preserve that exception without broadening ObjectArray assignability.
            if (target.builtin == Builtin::InteropMethod && target.id == interop_record::OffsetCtor &&
                *it == root_object && !state_.stack.empty() && state_.stack.back().type == Type{Kind::ObjectArray}) {
                pop();
                continue;
            }
            if (target.builtin == Builtin::ExceptionExtra && *it == Type{Kind::ExceptionMethod} &&
                (target.id == static_cast<uint32_t>(ExceptionOp::MethodEqual) ||
                 target.id == static_cast<uint32_t>(ExceptionOp::MethodUnequal)) &&
                !state_.stack.empty() && state_.stack.back().type == member_query::method) {
                take(member_query::method);
                continue;
            }
            if (target.builtin == Builtin::TypeProperty && properties::member_comparison(target.id) &&
                *it == Type{Kind::RuntimeType} && !state_.stack.empty() &&
                (state_.stack.back().type == Type{Kind::ExceptionMethod} || member_query::member(state_.stack.back().type))) {
                // MemberInfo equality accepts both admitted metadata projections.
                take(state_.stack.back().type);
                continue;
            }
            if (target.builtin != Builtin::None && *it == Type{Kind::IntComparer} &&
                !state_.stack.empty() && state_.stack.back().default_order) {
                take(order_interface_type(*it));
                continue;
            }
            const auto index = static_cast<size_t>(sig.parameters.rend() - it - 1);
            const bool out = parameters.output(index);
            const auto actual = local || local_invoke ? take_declared(*it, out) : take(*it);
            if (nullable_integer_address(*it) && !actual.slot_address)
                reject("unsupported nullable element argument", 5);
            if (sig.result == object_field_address && (*it == object_field_address || it->kind == Kind::StructAddress) &&
                (actual.lifetime == Lifetime::None || actual.access == Access::Direct))
                reject("unproven object field borrow");
            if (local && actual.access == Access::ReadOnly && !parameters.reads_only(index) &&
                (directional_reference(*it) || kvp_reference_param(*it)))
                reject("readonly managed reference argument");
            if (out) {
                if (actual.access != Access::Writable || actual.lifetime == Lifetime::None)
                    reject("invalid out parameter address");
                if (const auto origin = actual.out_argument ? actual.out_argument : actual.origin)
                    out_arguments.push_back(origin - 1);
            }
            const bool reads_only = parameters.reads_only(index) ||
                target.builtin == Builtin::TypedReferenceToObject ||
                target.builtin == Builtin::TypedReferenceGetTargetType ||
                target.builtin == Builtin::TypedReferenceTargetTypeToken;
            if (actual.access == Access::ReadOnly && !reads_only) {
                reject("unproven readonly byref parameter", 5);
            }
            if (actual.lifetime == Lifetime::Frame) {
                lifetime = Lifetime::Frame;
            }
        }
        if (!integer_format) write_outputs(out_arguments);
        if (inherited_codec) {
            if (ctor) {
                const auto receiver = pop(Use::ConstructorReceiver);
                if (!state_.needs_ctor || !receiver.uninitialized_this ||
                    receiver.type != Type{Kind::Object, function_.owner})
                    reject("base encoding constructor requires uninitialized this");
                state_.needs_ctor = false;
            } else {
                take({Kind::Object, function_.owner});
                if (sig.result.kind != Kind::Void) push({sig.result});
            }
            return;
        }
        if (span_ctor) {
            if (target.owner == Type{Kind::PauseView} && target.builtin == Builtin::SpanArrayCtor) {
                if (create) push({target.owner});
                else value_receiver(target.owner, true);
                return;
            }
            if (!span(target.owner)) {
                reject("invalid span constructor owner");
            }
            if (create) {
                push({target.owner, lifetime});
            } else {
                span_receiver(target.owner, true, lifetime);
            }
            return;
        }
        if (create) {
            if (local && !target.specialization && lookup(module_.classes, target.owner.token).abstract) {
                reject("allocation of abstract class");
            }
            push({target.owner});
            if (target.builtin == Builtin::NativeIntegerCtor) state_.stack.back().declared_native = true;
            return;
        }
        if (ctor) {
            if (target.builtin == Builtin::DelegateBaseCtor) {
                // Family access is checked against the actual delegate at execution.
                take({Kind::Delegate});
                return;
            }
            if (extension_ctor) {
                value_receiver(target.owner, true);
                return;
            }
            if (target.builtin == Builtin::NativeIntegerCtor) {
                native_destination();
                return;
            }
            if (target.owner.kind == Kind::Struct) {
                assign_address(target.owner);
                return;
            }
            const auto receiver = pop(Use::ConstructorReceiver);
            if (!state_.needs_ctor || !receiver.uninitialized_this) {
                reject("constructor requires uninitialized this");
            }
            const auto base = lookup(module_.classes, function_.owner).base;
            const bool external = (target.builtin == Builtin::ObjectCtor || base_ctor || protected_ctor) &&
                                  (base >> 24) == 1 &&
                                  (named_base || target.owner == Type{Kind::Object, base});
            const auto parent = derived_base(module_, function_, target.id);
            const bool derived_parent = parent && target.owner == Type{Kind::Object, parent} &&
                source_token(ins) == target.id && (imported || (target.specialization && derived_definition(parent)));
            const bool projected_base = derived_parent || (imported && (base & 0xff000000u) == imported_instance_tag &&
                                        target.owner == Type{Kind::Object, base});
            if (!manager_ctor && !external && !projected_base && target.owner.token != function_.owner &&
                (!base || module_.type(base) != target.owner)) {
                reject("constructor does not initialize direct base");
            }
            state_.needs_ctor = false;
            return;
        }
        if (sig.instance) {
            if (base_finalizer(target)) {
                if (method_.name != "Finalize" || !function_.signature.instance)
                    reject("finalizer requires a direct call on this");
                const auto owner = function_.owner_instance ? declared_.front() : Type{Kind::Object, function_.owner};
                const auto receiver = take(owner);
                const auto job = function_.owner_instance ? owner.token : method_.token;
                if (ins.op != 0x28 || !receiver.current_this || lookup(plan_.finalizers, owner.token) != job) {
                    reject("finalizer requires a direct call on this");
                }
            } else if (target.builtin == Builtin::GenericNumber) {
                const auto address = target.owner == integer ? Type{Kind::ByRef} :
                                     Type{Kind::NativeAddress, target.id >> 24};
                if (!ins.constraint || ins.op != 0x6f || !take(address).slot_address)
                    reject("expected generic numeric slot");
            } else if (target.builtin == Builtin::ExceptionExtra &&
                       target.id == static_cast<uint32_t>(ExceptionOp::DataCount) &&
                       !state_.stack.empty() && db_common::view(state_.stack.back().type)) {
                take(state_.stack.back().type);
            } else if (integer_format) {
                const auto address = take(scalar_address(scalar_member_tag(target)));
                if (!address.slot_address ||
                    (ins.constraint && !integer_receiver(address.integer_variable, ins.constraint)))
                    reject("invalid integer formatting receiver");
                // TryFormat assigns charsWritten on both true and false,
                // but the receiver must be initialized before that write.
                write_outputs(out_arguments);
            } else if (scalar_member(target) != ScalarMember::None) {
                if ((ins.op != 0x28 && !ins.constraint) ||
                    !take(scalar_address(scalar_member_tag(target))).slot_address)
                    reject("numeric member needs an initialized variable address");
            } else if (target.builtin == Builtin::CharInstance) {
                if (ins.op != 0x28 && !ins.constraint) reject("char instance requires direct or constrained call");
                take({Kind::CharAddress});
            } else if (((target.builtin == Builtin::ExceptionExtra && sig.result == text &&
                         target.id == static_cast<uint32_t>(ExceptionOp::MethodName)) ||
                        (target.builtin == Builtin::TypeProperty && properties::member_property(target.id))) &&
                       target.owner == Type{Kind::ExceptionMethod} && ins.op == 0x6f && !ins.constraint &&
                       (sig.parameters.empty() || (target.builtin == Builtin::TypeProperty &&
                        target.id == static_cast<uint32_t>(properties::Id::SameDefinition))) &&
                       !state_.stack.empty() && (state_.stack.back().type == Type{Kind::RuntimeType} ||
                       member_query::member(state_.stack.back().type))) {
                take(state_.stack.back().type);
            } else if (target.builtin == Builtin::TypeProperty && target.owner == Type{Kind::ExceptionMethod} &&
                       ins.op == 0x6f && !ins.constraint && sig.parameters.empty() && !state_.stack.empty() &&
                       (state_.stack.back().type == member_query::method || state_.stack.back().type == member_query::ctor)) {
                take(state_.stack.back().type);
            } else if (!state_.stack.empty() &&
                       ((target.builtin == Builtin::MemoryStatistics && target.owner.kind == Kind::GenerationRecord &&
                         state_.stack.back().type == Type{Kind::GenerationItem}) ||
                        (target.builtin == Builtin::TimeValue && target.owner.kind == Kind::TimeSpan &&
                         state_.stack.back().type == Type{Kind::PauseItem} && !time_constructor(target)))) {
                if (ins.op != 0x28 || ins.constraint || pop().access != Access::ReadOnly)
                    reject("invalid read-only GC information receiver");
            } else if (((target.builtin == Builtin::DateValue &&
                         (target.owner == Type{Kind::DateTime} || target.owner == Type{Kind::DateTimeOffset})) ||
                        (target.builtin == Builtin::Complex && !complex_number::constructor(target)) ||
                        (target.builtin == Builtin::Geometry && geometry_readonly(target)) ||
                        (target.builtin == Builtin::ColorValue && target.owner == Type{Kind::ColorValue}) ||
                        (target.builtin == Builtin::GuidValue && target.owner == Type{Kind::GuidValue}) ||
                        (target.builtin == Builtin::IntImmutableArray && target.owner == Type{Kind::IntImmutableArray}) ||
                        (target.builtin == Builtin::SqlScalar && !sql::constructor(target)) ||
                        (target.builtin == Builtin::MetadataQuery && target.owner.kind == Kind::MetadataValue) ||
                        (target.builtin == Builtin::EmitQuery && target.owner == Type{Kind::EmitCode}) ||
                        (target.builtin == Builtin::TimeValue && target.owner == Type{Kind::TimeSpan})) &&
                       !state_.stack.empty() && state_.stack.back().type == value_address(target.owner) &&
                       state_.stack.back().access == Access::ReadOnly) {
                // An init-only static field can supply a non-mutating date, duration or GUID receiver.
                // A constructor or initobj still requires a writable slot with an origin.
                const auto receiver = take(value_address(target.owner));
                if ((ins.op != 0x28 && !ins.constraint) || receiver.origin || receiver.slot_address ||
                    receiver.lifetime != Lifetime::External) reject("invalid readonly date or duration receiver");
            } else if (target.builtin == Builtin::WideMember && !state_.stack.empty() &&
                       state_.stack.back().access == Access::ReadOnly) {
                const auto receiver = take(value_address(target.owner));
                if ((ins.op != 0x28 && !ins.constraint) || !receiver.origin || !receiver.slot_address ||
                    receiver.lifetime != Lifetime::Frame ||
                    declared_.at(receiver.origin - 1) != wide_members::pair(target.owner.kind == Kind::Int128Bits))
                    reject("invalid readonly 128-bit tuple receiver");
            } else if (target.builtin == Builtin::IntMap && target.owner == Type{Kind::IntPair} &&
                       !state_.stack.empty() && state_.stack.back().type == Type{Kind::IntPairAddress} &&
                       !state_.stack.back().slot_address) {
                if ((ins.op != 0x28 && !ins.constraint) || extension_ctor ||
                    state_.stack.back().access != Access::ReadOnly) reject("invalid pair array receiver");
                pop();
            } else if (!state_.stack.empty() && state_.stack.back().type == span_element_address(target.owner.kind) &&
                       ((target.owner == Type{Kind::TimeSpan} && target.builtin == Builtin::TimeValue) ||
                        (target.owner == Type{Kind::RangeValue} && target.builtin == Builtin::SpanOperation))) {
                const auto ref = pop();
                if (ins.op != 0x28 || extension_ctor || ref.origin || ref.lifetime != Lifetime::Frame)
                    reject("invalid span value receiver");
            } else if (slot_value(target.owner)) {
                if (ins.op != 0x28 && !ins.constraint) {
                    reject("value receiver requires direct call");
                }
                if (async_result_value(target.owner) && !state_.stack.empty() &&
                    state_.stack.back().access == Access::ReadOnly) {
                    // A static ValueTask is borrowed only by the existing
                    // non-mutating task operations. It is never a local slot.
                    const auto ref = take(value_address(target.owner));
                    if (linked_ || ins.op != 0x28 || extension_ctor || ref.machine_field ||
                        ref.origin || ref.slot_address || ref.lifetime != Lifetime::External ||
                        (target.builtin != Builtin::TaskValue && target.builtin != Builtin::AsyncOperation))
                        reject("invalid deferred task receiver");
                } else if (target.builtin == Builtin::VectorOp && target.owner.kind == Kind::IsaValue &&
                    !state_.stack.empty() && state_.stack.back().access == Access::ReadOnly) {
                    const auto pointer = take(value_address(target.owner));
                    if (pointer.slot_address || pointer.origin || pointer.lifetime != Lifetime::Frame ||
                        target.id == static_cast<uint32_t>(VectorOp::BroadcastCtor) ||
                        target.id == static_cast<uint32_t>(VectorOp::FromBuffer))
                        reject("invalid readonly vector receiver");
                } else {
                    value_receiver(target.owner, false);
                }
            } else if (target.builtin == Builtin::Dynamic && target.id == DynamicObjects::cache_target) {
                // A correctly bound MethodSpec still needs a permitted protected receiver.
                const auto& caller = lookup(module_.classes, function_.owner);
                if (ins.op != 0x28 || ins.constraint || target.owner != dynamic_detail::site_binder ||
                    lookup(module_.owners, method_.token) != function_.owner ||
                    dynamic_type(module_, caller.base) != dynamic_detail::site_binder ||
                    !take({Kind::Object, function_.owner}).current_this) {
                    reject("CacheTarget requires direct binder subclass access");
                }
            } else if (const auto cursor_method = !linked_ && bindings_ && !state_.stack.empty() &&
                       state_.stack.back().type.kind == Kind::Object ?
                       local_cursor::imported_target(plan_, target, state_.stack.back().type.token) : 0u) {
                if (ins.op != 0x6f || ins.constraint || ins.tail) reject("invalid imported cursor dispatch");
                pop();
                const auto result = plan_.methods.at(cursor_method).signature.result;
                if (result.kind != Kind::Void) push({result});
                return;
            } else if (target.builtin == Builtin::Observer && target.owner == subscription &&
                       !state_.stack.empty() && state_.stack.back().type.kind == Kind::DataContainer &&
                       relational::reader_type(state_.stack.back().type.token) &&
                       state_.stack.back().type.token != relational::RecordInterface) {
                take(state_.stack.back().type);
            } else if (target.builtin == Builtin::Observer && target.owner == subscription &&
                       !state_.stack.empty() &&
                       ((io_record::resources::valid(state_.stack.back().type) &&
                         state_.stack.back().type != io_record::resources::manager) ||
                        state_.stack.back().type == io_record::buffered_stream ||
                        state_.stack.back().type == io_record::stream_reader ||
                        state_.stack.back().type == io_record::stream_writer ||
                        state_.stack.back().type == io_record::zip_archive ||
                        state_.stack.back().type == io_record::tar::reader_type ||
                        state_.stack.back().type == io_record::tar::writer_type ||
                        io_record::compression_type(state_.stack.back().type) ||
                        state_.stack.back().type == io_record::binary_reader ||
                        state_.stack.back().type == io_record::binary_writer ||
                        state_.stack.back().type == io_record::writer ||
                        state_.stack.back().type == io_record::string_writer ||
                        state_.stack.back().type == io_record::reader ||
                        state_.stack.back().type == io_record::string_reader ||
                        state_.stack.back().type == Type{Kind::JsonDoc} ||
                        state_.stack.back().type == io_record::stream_type ||
                        state_.stack.back().type == Type{Kind::JsonWriter} ||
                        state_.stack.back().type == io_record::memory_stream)) {
                // Other IoRecord projections do not implement this disposal slot.
                const Type disposable = state_.stack.back().type;
                take(disposable);
            } else if (target.builtin == Builtin::Observer && target.owner == subscription &&
                       !state_.stack.empty() && xml_disposable(state_.stack.back().type)) {
                take(state_.stack.back().type);
            } else if (target.builtin == Builtin::Observer && target.owner == subscription &&
                       !state_.stack.empty() && state_.stack.back().type == Type{Kind::CancelSource}) {
                // IDisposable.Dispose can consume a source without widening it to Object.
                take({Kind::CancelSource});
            } else if (target.builtin == Builtin::Observer && target.owner == subscription &&
                       !state_.stack.empty() && state_.stack.back().type == Type{Kind::CharEnumerator}) {
                take({Kind::CharEnumerator});
            } else if (target.builtin == Builtin::Observer && target.owner == subscription &&
                       !state_.stack.empty() && (state_.stack.back().type == ambient::local ||
                                                 state_.stack.back().type == ambient::context)) {
                take(state_.stack.back().type);
            } else if (target.builtin == Builtin::Observer && target.owner == subscription &&
                       !state_.stack.empty() && sync_primitive::disposable(state_.stack.back().type)) {
                take(state_.stack.back().type);
            } else if (target.builtin == Builtin::CustomConstantValue && !state_.stack.empty() &&
                       state_.stack.back().type.kind == Kind::Attribute &&
                       date_constant_type(module_, state_.stack.back().type.token)) {
                pop();
            } else if (handle_call &&
                       (handle_op == HandleOp::Set || handle_op == HandleOp::DisposeCore || direct_invalid)) {
                if (ins.op != 0x28 || !handle_assignable(module_, target.owner, {Kind::Object, function_.owner}) ||
                    !take({Kind::Object, function_.owner}).current_this)
                    reject("protected handle member requires direct subclass");
            } else if (target.builtin == Builtin::Observer && target.owner == subscription &&
                       !state_.stack.empty() && state_.stack.back().type.kind == Kind::Object &&
                       (handle_base(module_, state_.stack.back().type.token) != HandleBase::None ||
                        wrapper_kind(module_, state_.stack.back().type.token) != WrapperKind::None ||
                        plan_.handles.count(state_.stack.back().type.token))) {
                pop();
            } else if (protected_manager || protected_loader) {
                take({Kind::Object, function_.owner});
            } else if (target.builtin == Builtin::AssemblyContext &&
                       target.owner.kind == Kind::AssemblyContext &&
                       loader_context_ref(module_, target.owner.token & 0xffffffu) &&
                       !state_.stack.empty() && state_.stack.back().type.kind == Kind::Object) {
                take({Kind::Object, target.owner.token});
            } else if (formattable_base(ins, target)) {
                take({Kind::Object, function_.owner});
            } else if (comparer_override(ins, target)) {
                pop();
            } else if (target.builtin == Builtin::Composite && target.owner == Type{Kind::InvariantCulture} &&
                       sig.result == Type{Kind::DateFormatInfo} && sig.parameters.size() == 1 &&
                       sig.parameters[0] == Type{Kind::RuntimeType} && !state_.stack.empty() &&
                       state_.stack.back().type == Type{Kind::DateFormatInfo} &&
                       (target.method >> 24) == 0x0a &&
                       runtime_type(module_, module_.tables.get(10, target.method & 0xffffffu, 0) >> 3, "IFormatProvider")) {
                take({Kind::DateFormatInfo});
            } else if (target.builtin == Builtin::Composite && target.owner == root_object &&
                       !state_.stack.empty() && state_.stack.back().type == Type{Kind::Formattable}) {
                take({Kind::Formattable});
            } else if (target.builtin == Builtin::AttributeGet &&
                       target.id == attribute_detail::validation_context) {
                const auto receiver = pop().type;
                const auto* info = receiver.kind == Kind::Attribute
                    ? attribute_detail::lookup(module_, receiver.token) : nullptr;
                if (ins.op != 0x6f || !info || !attribute_detail::validation_receiver(info->family))
                    reject("unsupported validation context receiver", 5);
            } else if (!state_.stack.empty() && map_iterator_type(state_.stack.back().type) &&
                       ((target.builtin == Builtin::Observer && target.owner == subscription) ||
                        (target.builtin == Builtin::ArrayView && target.owner == Type{Kind::ArrayEnumerator} &&
                         (target.id == static_cast<uint32_t>(ArrayOp::MoveNext) ||
                          target.id == static_cast<uint32_t>(ArrayOp::Reset))))) {
                if (ins.op != 0x6f || ins.constraint) reject("invalid dictionary cursor interface");
                pop();
            } else if (target.builtin == Builtin::ExceptionExtra &&
                       target.id == static_cast<uint32_t>(ExceptionOp::DataCount) &&
                       !state_.stack.empty() && accepts({Kind::LegacyCollection}, state_.stack.back().type)) {
                take({Kind::LegacyCollection});
            } else if (!ins.constraint && !state_.stack.empty() &&
                       task_each_dispose(module_, target, state_.stack.back().type)) {
                pop();
            } else if (!ins.constraint && ins.op == 0x6f && async_dispose_slot(target) &&
                       !state_.stack.empty() && (state_.stack.back().type.kind == Kind::Object ||
                                                  state_.stack.back().type.kind == Kind::Null)) {
                const auto receiver = take(async_disposable);
                if (receiver.type.kind != Kind::Null) {
                    if (!plan_.overrides.count(ins.operand) && !linked_ && !projected_owner_)
                        throw AsyncDisposeTargetsRequired{method_.token, ins.il};
                    if (lookup(plan_.overrides, ins.operand) != observer_targets(module_, target))
                        reject("invalid async disposal dispatch table");
                }
            } else if (projected_virtual(ins, target)) {
                pop();
            } else if (reference_copy_to) {
                pop();
            } else if (target.builtin == Builtin::ArrayExtension &&
                       target.id == static_cast<uint32_t>(ArrayOp::Clone) &&
                       target.owner == array && sig.result == Type{Kind::SystemArray} &&
                       !state_.stack.empty() && (state_.stack.back().type == array ||
                                                state_.stack.back().type.kind == Kind::StructArray)) {
                // Preserve Int32[] comparisons and the struct element token.
                // A clone has a fresh identity, never a borrow of the receiver.
                const auto shape = pop().type;
                push({shape});
                return;
            } else if (target.builtin == Builtin::ArrayView && target.owner == array &&
                       target.id == static_cast<uint32_t>(ArrayOp::Enumerate) &&
                       !state_.stack.empty() && state_.stack.back().type.kind == Kind::StructArray) {
                pop();
            } else if (target.builtin == Builtin::ArrayExtension && target.owner == array &&
                       matrix_dimension(static_cast<ArrayOp>(target.id)) && !state_.stack.empty() &&
                       state_.stack.back().type.kind == Kind::StructArray) {
                pop();
            } else if ((target.builtin == Builtin::ArrayExtension || target.builtin == Builtin::ArrayView) &&
                       target.owner == array && !state_.stack.empty() &&
                       state_.stack.back().type.kind == Kind::SystemArray) {
                take({Kind::SystemArray});
            } else if (target.builtin == Builtin::ObjectGetType && !ins.constraint && !state_.stack.empty() &&
                       (state_.stack.back().type == io_record::stream_type ||
                        state_.stack.back().type == io_record::memory_stream ||
                        state_.stack.back().type == Type{Kind::RuntimeType} ||
                        state_.stack.back().type == Type{Kind::IntList} ||
                        floating_list(state_.stack.back().type) ||
                        state_.stack.back().type == Type{Kind::BoxedDecimal} ||
                        state_.stack.back().type == Type{Kind::DoubleArray} ||
                        state_.stack.back().type == Type{Kind::DecimalArray} ||
                        state_.stack.back().type == Type{Kind::TimeSpanArray} ||
                        state_.stack.back().type == Type{Kind::RangeArray} ||
                        state_.stack.back().type == Type{Kind::Builder} ||
                        typed_reference_vector(state_.stack.back().type) ||
                        struct_array_handle(state_.stack.back().type) ||
                        rectangular_type(state_.stack.back().type) ||
                        state_.stack.back().type == Type{Kind::SystemArray} ||
                        (!state_.stack.back().type.token &&
                         array_identity(static_cast<uint32_t>(state_.stack.back().type.kind))))) {
                // Consume an exact receiver here without widening Object assignments.
                if (state_.stack.back().type.kind == Kind::StructArray) {
                    check_declared_type(state_.stack.back().type);
                }
                pop();
            } else if (target.builtin == Builtin::ObjectMemberwiseClone) {
                clone_receiver();
            } else if (target.builtin == Builtin::TypedReferenceEquals ||
                       target.builtin == Builtin::TypedReferenceHashCode) {
                if (ins.op != 0x28 || !take({Kind::TypedRefAddress}).slot_address) {
                    reject("typed reference instance requires a local address");
                }
            } else if (target.builtin == Builtin::NativeInteger || target.builtin == Builtin::NativeTryFormat) {
                if (target.owner != native_width || ins.op != 0x28 ||
                    !take(native_address).slot_address) {
                    reject("native integer instance requires a variable address");
                }
            } else if (ins.constraint && target.builtin == Builtin::CharSpan) {
                // ToString copies the view. Only the receiver, not the result, shares the span lifetime.
                span_receiver(target.owner, false);
            } else if (boxed_slot) {
                const auto receiver = pop();
                if (!receiver.current_this || receiver.type != declared_.front())
                    reject("boxed interface callback requires this");
            } else if (target.owner.kind == Kind::Struct || ins.constraint) {
                const auto owner = ins.constraint && !value_slot ? lookup(plan_.types, ins.constraint) : target.owner;
                if (owner.kind != Kind::Struct || (virtual_dispatch && !ins.constraint)) {
                    reject("unsupported value type dispatch", 5);
                }
                if (target.owner.kind == Kind::Struct && owner != target.owner) {
                    reject("constrained receiver type mismatch");
                }
                const auto receiver = take(address_of(owner));
                // The exact closed body is verified read-only above. A
                // default instead receives an independently boxed copy.
                if (receiver.access != Access::Writable && !(value_slot && closed_static_receiver(owner))) {
                    reject("unproven readonly struct receiver", 5);
                }
                if (receiver.lifetime == Lifetime::Frame) {
                    lifetime = Lifetime::Frame;
                }
            } else if (span(target.owner)) {
                if (virtual_dispatch) {
                    reject("virtual call requires object receiver");
                }
                if (span_receiver(target.owner, false) == Lifetime::Frame) {
                    lifetime = Lifetime::Frame;
                }
            } else if (interface_self_generic) {
                const auto receiver = pop();
                if (!receiver.current_this || receiver.type != declared_.front())
                    reject("invalid closed generic receiver");
            } else if (constructed_receiver) {
                if (pop().type != Type{Kind::Object, constructed_receiver}) reject("invalid closed generic receiver");
            } else if (local && bindings_ && projected_owner_ && !function_.owner_instance &&
                       ins.op == 0x6f && target.owner.kind == Kind::Object && closed_identity(target.owner.token)) {
                // The physical MemberRef is IEnumerable<!!0>.GetEnumerator.
                // Its checked receiver carries the private closed class identity.
                const auto receiver = pop();
                if (ins.constraint || ins.tail || ins.implementation || ins.operand != source_token(ins) ||
                    receiver.type != target.owner || receiver.may_be_boxed ||
                    !bindings_->cursor_open(module_, plan_, function_, target, ins.operand))
                    reject("invalid forwarded iterator receiver");
            } else if (local && ins.op == 0x6f &&
                       ((ins.operand >> 24) == 10 || ((ins.operand >> 24) == 0xfd && (target.id >> 24) == 10)) &&
                       target.owner.kind == Kind::Object && (target.owner.token >> 24) == 2 &&
                       lookup(module_.classes, target.owner.token).generic) {
                // An open TypeDef cannot prove membership in this closed slot.
                const auto receiver = pop();
                const bool interface_self = receiver.current_this && receiver.type == declared_.front() &&
                    !function_.origin && lookup(module_.classes, function_.owner).is_interface;
                if (receiver.type.kind != Kind::Object || receiver.may_be_boxed ||
                    !valid_closed_dispatch(module_, plan_, function_, ins, target, receiver.type.token,
                                           interface_self)) {
                    reject("invalid closed interface receiver");
                }
            } else if (local && ins.op == 0x6f && !ins.constraint && !function_.origin &&
                       target.owner.kind == Kind::Object && (target.owner.token >> 24) == 2 &&
                       lookup(module_.classes, target.owner.token).is_interface &&
                       lookup(module_.classes, function_.owner).is_interface &&
                       lookup(module_.classes, function_.owner).generic && !state_.stack.empty() &&
                       state_.stack.back().current_this && state_.stack.back().type == declared_.front() &&
                       interface_implies(module_, function_.owner, function_.declaring_arguments,
                                         target.owner.token, {})) {
                pop();
            } else if (target.builtin == Builtin::IntList && target.owner == Type{Kind::IntComparer} &&
                       !state_.stack.empty() && state_.stack.back().default_order) {
                // The unregistered adapter also serves the concrete slot.
                // Do not allow a downcast from an interface local.
                TimeComparerRequest site;
                if (!site.read(module_, ins.operand) || site.name != "Compare" || site.receiver != target.owner)
                    reject("invalid integer ordering interface");
                take(order_interface(module_, site) ? order_interface_type(target.owner) : int_order_slot);
            } else {
                take(target.owner);
            }
        }
        if (target.builtin == Builtin::MakeTypedReference) {
            // The address refers to invocation-owned field storage. A local
            // may read and write the field, but it must not return the address.
            push({sig.result, Lifetime::Frame, Access::Writable});
        } else if (target.builtin == Builtin::VarArgs && sig.result == Type{Kind::TypedRef}) {
            // GetNextArg addresses the current frame's optional I4 slots.
            push({sig.result, Lifetime::Frame, Access::Writable});
        } else if (target.builtin == Builtin::SingleBuffer && sig.result == Type{Kind::SingleAddress}) {
            push({sig.result, lifetime, target.owner.kind == Kind::SingleSpan ? Access::Writable : Access::ReadOnly});
        } else if (target.builtin == Builtin::Binary && sig.result == Type{Kind::ByteAddress}) {
            const auto op = binary_operation_kind(target.id);
            if (!sig.instance && op == BinaryOp::ArrayReference && sig.parameters.size() == 1 &&
                sig.parameters.front() == Type{Kind::ByteArray}) {
                push({sig.result, lifetime, Access::Writable});
            } else {
                const bool from_span = !sig.instance && sig.parameters.size() == 1 &&
                                       (op == BinaryOp::AsRef || op == BinaryOp::FirstReference);
                const auto source = from_span ? sig.parameters.front() : target.owner;
                if ((!from_span && (!sig.instance || op != BinaryOp::Item)) || !byte_span(source))
                    reject("invalid byte element address");
                push({sig.result, lifetime, source.kind == Kind::ReadOnlyByteSpan ?
                      Access::ReadOnly : Access::Writable});
            }
        } else if (target.builtin == Builtin::MemoryStatistics &&
                   (sig.result.kind == Kind::GenerationItem || sig.result.kind == Kind::PauseItem)) {
            push({sig.result, Lifetime::Frame, Access::ReadOnly});
        } else if (target.builtin == Builtin::TaskSpan && sig.result.kind == Kind::TaskElementAddress) {
            if (sig.result.token > 1) reject("invalid task element identity");
            const bool writable = static_cast<TaskSpanOp>(target.id & 0xffu) == TaskSpanOp::InlineRef;
            push({sig.result, lifetime, writable ? Access::Writable : Access::ReadOnly});
        } else if (readonly_element(sig.result)) {
            push({sig.result, lifetime, Access::ReadOnly});
        } else if (writable_reference_element(sig.result)) {
            push({sig.result, lifetime, Access::Writable});
        } else if (target.builtin == Builtin::ArrayExtension && reference_matrix(target.owner) &&
                   target.id == static_cast<uint32_t>(ArrayOp::MatrixAddress)) {
            push({sig.result, Lifetime::External, Access::Writable});
        } else if (sig.result == object_field_address) {
            // Any frame-bound argument can be the returned location. Keep
            // that shorter lifetime through subsequent calls and local spills.
            push({sig.result, lifetime, Access::Writable});
        } else if (managed(sig.result)) {
            if (target.owner.kind == Kind::SpanEnumerator || target.owner.kind == Kind::ReadOnlySpanEnumerator) {
                lifetime = Lifetime::Frame;
            }
            if (imported) reject("unsupported imported managed reference return", 5);
            const auto* body = local && target.specialization ? &lookup(plan_.methods, target.specialization) : nullptr;
            const bool readonly = (local && readonly_result(callee, sig, body)) ||
                                  target.owner.kind == Kind::ReadOnlySpanEnumerator ||
                                  target.builtin == Builtin::IntImmutableArray ||
                                  target.builtin == Builtin::IntMap ||
                                  target.builtin == Builtin::Nullable || target.builtin == Builtin::StringExtra ||
                                  target.owner.kind == Kind::ReadOnlyCharSpan ||
                                  target.owner.kind == Kind::ReadOnlySpan;
            push({sig.result, lifetime, readonly ? Access::ReadOnly : Access::Writable});
        } else if (span(sig.result) || sig.result.kind == Kind::BinarySpan ||
                   sig.result.kind == Kind::BinaryReadOnlySpan) {
            // Intermediate MemoryMarshal.Cast views preserve their lifetime
            // even if immediately converted back to a byte span.
            push({sig.result, lifetime});
        } else if ((local && projected_parameter(sig.result)) ||
                   (target.builtin == Builtin::DelegateInvoke && sig.result.kind == Kind::I32 &&
                    sig.result.token >= 3 && sig.result.token <= 7 &&
                    provider_invoke(module_, target.method, static_cast<uint8_t>(sig.result.token)))) {
            push({{sig.result.kind}});
        } else if (sig.result.kind != Kind::Void) {
            push({sig.result});
            if (target.builtin == Builtin::DataContainer && sig.result == root_object)
                state_.stack.back().database_value = true;
        }
    }

    // Interior fields can only serve their matching indirect operation.
    // Whole-tuple borrows keep the actual shape and never use these tags.
    static constexpr Type tuple_item_address{Kind::ValueTupleAddress, UINT32_MAX};
    static constexpr Type tuple_long_address{Kind::ValueTupleAddress, UINT32_MAX - 1};

    void tuple_field(const Instruction& ins, const Call& field) {
        Call original;
        const bool generic_pair = (ins.operand >> 24) == 0xfd && source_token(ins) == field.method &&
            generic_number::pair_field(module_, field.method, function_.method_arguments, original);
        if ((!generic_pair && !bind_value_tuple_field(module_, ins.operand, original)) ||
            !same_binding(original, field) || !field.signature.instance || !field.signature.parameters.empty() ||
            ins.op > 0x7d || ins.is_volatile || ins.alignment) {
            reject("invalid value tuple field");
        }
        if (ins.op == 0x7d) take(field.signature.result);
        const auto receiver = pop();
        if (ins.op == 0x7b && receiver.type == field.owner) {
            push({field.signature.result});
            return;
        }
        if (receiver.type != value_address(field.owner) ||
            (receiver.origin && state_.variables.at(receiver.origin - 1).type != field.owner)) {
            reject("invalid value tuple receiver");
        }
        if (ins.op == 0x7c) {
            if (field.owner.kind == Kind::IsaValue && receiver.slot_address && field.id <= 1) {
                // Borrow the component for a readonly instance call. This
                // projection is neither a writable slot nor an escapable ref.
                push({value_address(field.signature.result), Lifetime::Frame, Access::ReadOnly});
                return;
            }
            if (field.owner.kind == Kind::ValueTuple && metadata::record_shape::is_tuple(field.owner.token)) {
                if (!receiver.slot_address && receiver.access != Access::ReadOnly)
                    reject("invalid mixed tuple address");
                const auto result = field.signature.result;
                const auto access = receiver.writable_rest ? Access::Writable : receiver.access;
                if (result == integer || result == Type{Kind::I64}) {
                    push({result == integer ? tuple_item_address : tuple_long_address, Lifetime::Frame, access});
                } else {
                    if (result.kind != Kind::ValueTuple || !receiver.slot_address)
                        reject("invalid nested tuple address");
                    push({value_address(result), Lifetime::Frame, Access::ReadOnly});
                    state_.stack.back().writable_rest = access == Access::Writable;
                }
                return;
            }
            if (field.owner.kind == Kind::ValueTuple && field.owner.token <= 21 &&
                field.id < 7 && field.signature.result == integer &&
                (receiver.slot_address || receiver.access == Access::ReadOnly)) {
                const auto access = receiver.writable_rest ? Access::Writable : receiver.access;
                push({tuple_item_address, Lifetime::Frame, access});
                return;
            }
            if (field.id != 7 || (!receiver.slot_address && receiver.access != Access::ReadOnly)) {
                reject("unsupported tuple field address", 5);
            }
            // Not a standalone variable. Whole-slot stores and initobj must stay forbidden.
            push({value_address(field.signature.result), Lifetime::Frame, Access::ReadOnly});
            state_.stack.back().writable_rest = receiver.writable_rest || receiver.access == Access::Writable;
        } else if (ins.op == 0x7d) {
            if (receiver.writable_rest) return;
            if (receiver.access != Access::Writable || !receiver.slot_address) reject("readonly tuple field");
        } else {
            push({field.signature.result});
        }
    }

    void projected_instance_field(const Instruction& ins, const Call& field) {
        const bool strong = field.builtin == Builtin::StrongField;
        const auto bind = strong ? bind_strong_field : bind_missing_field;
        Call original;
        if (!bind(module_, ins.operand, original) || !same_binding(field, original) ||
            ins.is_volatile || ins.alignment ||
            (ins.op != 0x7b && ins.op != 0x7d && !(strong && ins.op == 0x7c))) {
            reject("invalid projected instance field");
        }
        if (ins.op == 0x7d) take(field.signature.result);
        if (strong) {
            take(field.owner);
        } else {
            const auto receiver = pop();
            if (lookup(module_.owners, method_.token) != function_.owner ||
                field.owner.kind != Kind::Exception ||
                !exception_assignable(module_, field.owner.token, function_.owner) ||
                (receiver.type.kind != Kind::Null && (receiver.type.kind != Kind::Exception ||
                 !exception_assignable(module_, function_.owner, receiver.type.token)))) {
                reject("protected exception field requires an accessible receiver");
            }
        }
        if (ins.op == 0x7b) push({field.signature.result});
        if (ins.op == 0x7c) push({{Kind::ByRef}, Lifetime::External, Access::Writable});
    }

    void literal_load(const Instruction& ins, const Call& field) {
        LiteralKind kind{};
        Call original;
        const bool imported = !bind_literal_access(module_, ins, original, kind);
        if (imported && (source_token(ins) != ins.operand ||
            !bind_imported_literal_access(module_, ins, plan_.dependencies.get(), original))) {
            reject("invalid literal field access");
        }
        const Type result = original.signature.result;
        if (!same_binding(field, original)) reject("invalid literal field binding");
        // Validate the nominal stack effect. Resolution always throws before
        // the execution engine can obtain an address or commit a store.
        if (ins.op == 0xd0) {
            push({{Kind::FieldHandle}});
            return;
        }
        if (ins.op == 0x7f) {
            // Track the declared width and signedness even though resolution
            // fails. No writable slot or managed reference ever escapes.
            Type address;
            switch (result.kind) {
            case Kind::Character: address = {Kind::CharAddress}; break;
            case Kind::String: address = {Kind::ReferenceAddress}; break;
            case Kind::Boolean: address = {Kind::ByRef, 2}; break;
            case Kind::I8: address = {Kind::ByRef, 4}; break;
            case Kind::U8: address = {Kind::ByRef, 5}; break;
            case Kind::I16: address = {Kind::ByRef, 6}; break;
            case Kind::U16: address = {Kind::ByRef, 7}; break;
            case Kind::I32: address = imported ? address_of(integer) : Type{Kind::ByRef, 8}; break;
            case Kind::U32: address = {Kind::ByRef, 9}; break;
            case Kind::I64: case Kind::U64: address = {Kind::NativeAddress}; break;
            case Kind::F32: address = {Kind::NativeAddress, 12}; break;
            case Kind::F64: address = {Kind::NativeAddress, 13}; break;
            default: reject("unsupported literal field address");
            }
            push({address, Lifetime::External, Access::ReadOnly});
            return;
        }
        // Character and narrow integral literals all use I4 on the stack.
        // Preserve the reference type for both string and null constants.
        const auto stack_type = (result == text || result.kind == Kind::F32 || result.kind == Kind::F64)
            ? result : (result.kind == Kind::I64 || result.kind == Kind::U64) ? Type{Kind::I64} : integer;
        if (ins.op == 0x80) {
            if (!imported && kind != LiteralKind::Int32Enum && result.kind != Kind::Character)
                reject("unsupported literal field store");
            take(stack_type);
            return;
        }
        push({stack_type});
    }

    void machine_field(const Instruction& ins, const Call& field) {
        Call original;
        bool input = false;
        if (ins.op < 0x7b || ins.op > 0x7d || ins.is_volatile || ins.alignment ||
            !(ins.operand >> 24 == 4 ? bind_async_field(module_, ins.operand, original, input) :
              closed_async::bind_field(module_, function_, source_token(ins), original, input)) ||
            !same_binding(original, field) ||
            field.owner.kind != Kind::AsyncMachine) reject("invalid async field");
        const auto type = field.signature.result;
        const bool spill = type == root_object;
        const auto owner = closed_async::owner(function_);
        const bool numeric = type.kind == Kind::I64 || type.kind == Kind::F64;
        const bool parameter = input && (type.kind == Kind::I32 || type.kind == Kind::TaskValue ||
                                         type.kind == Kind::TaskSource);
        if ((numeric || async_result_value(type) || parameter) &&
            (owner != field.owner.token ||
             closed_async::body(owner, method_.token) != lookup(plan_.async_targets, field.owner.token))) {
            // Only the authenticated kickoff may initialize a by-value
            // parameter. Private spills and all borrows stay in MoveNext.
            if (!input || ins.op != 0x7d || linked_ || function_.origin ||
                method_.token != async_machine_kickoff(module_, field.owner.token))
                reject(parameter ? "invalid async parameter capture" :
                       numeric ? "numeric spill outside MoveNext" : "value task spill outside MoveNext");
        }
        // Type discovery cannot recursively project a class while scanning
        // machine fields. Recheck its actual representation before use.
        const bool local_class = type.kind == Kind::Object && type.token && type != async_disposable;
        const bool capture_this = local_class && ins.op == 0x7d && field.id == static_cast<uint32_t>(AsyncField::Input);
        if (local_class || type == async_disposable) {
            if (local_class && module_.type(type.token) != type) reject("invalid async class type");
            if (capture_this) {
                if (!function_.signature.instance || function_.owner != type.token ||
                    method_.token != async_machine_kickoff(module_, field.owner.token))
                    reject("invalid async receiver capture");
            } else if (type == async_disposable && input && ins.op == 0x7d && function_.owner != field.owner.token) {
                // Only the verified static kickoff may seed a public
                // interface argument. Private aliases belong to MoveNext.
                if (function_.signature.instance || method_.token != async_machine_kickoff(module_, field.owner.token))
                    reject("invalid async resource capture");
            } else if (function_.owner != field.owner.token ||
                       method_.token != lookup(plan_.async_targets, field.owner.token)) {
                reject("invalid async class spill");
            }
        }
        if ((spill || type.kind == Kind::Exception) &&
            (owner != field.owner.token ||
             closed_async::body(owner, method_.token) != lookup(plan_.async_targets, field.owner.token)))
            reject("exception spill outside MoveNext");
        if (ins.op == 0x7d) {
            const auto value = take(type);
            if (capture_this && !value.current_this) reject("async receiver requires this");
            if (spill && value.type.kind != Kind::Null && value.type.kind != Kind::Exception &&
                !(value.type == root_object && value.suspended != SuspendedException::None))
                reject("invalid async exception spill");
        }
        const auto receiver = machine_address(field.owner);
        if (ins.op == 0x7b) {
            if (spill) {
                auto value = exception_slot(type);
                value.suspended = SuspendedException::Reloaded;
                push(value);
            } else {
                push({type});
            }
        } else if (ins.op == 0x7c) {
            if ((type.kind != Kind::AsyncBuilder || (type.token > 6 && !async_scalar(type))) &&
                !machine_temporary(type)) {
                reject("unsupported machine field address", 5);
            }
            push({value_address(type), Lifetime::Frame, Access::Writable, false, receiver.origin});
            state_.stack.back().machine_field = ins.operand;
        }
    }

    void borrow_static_number(const Field& field) {
        using Element = metadata::ElementType;
        const auto tag = static_cast<Element>(field.storage_element);
        const auto access = field.read_only ? Access::ReadOnly : Access::Writable;
        if (field.type != integer) {
            push({wide_address(field.type), Lifetime::External, access});
            state_.stack.back().address_element = field.storage_element;
            return;
        }
        if (tag == Element::I4) {
            push({address_of(integer), Lifetime::External, access});
            return;
        }
        if (tag != Element::Boolean && tag != Element::Char && !narrow_integer_element(field.storage_element))
            reject("unsupported closed integral static field address", 5);
        const auto borrow = tag == Element::Char ? Type{Kind::CharAddress} : Type{Kind::ByRef, field.storage_element};
        push({borrow, Lifetime::External, access});
    }

    // Only a canonical field signature can be forwarded to a typed
    // byref parameter. The closed owner and original FieldDef are checked
    // before this projection. A bare !0 can supply the exact object or
    // string slot, but the current contents never determine its identity.
    Type struct_reference_borrow(uint32_t definition, Type type, bool closed) const {
        Shape sig(module_, module_.tables.blob(module_.tables.get(4, definition & 0xffffffu, 2)));
        if (!sig.take({0x06})) return {};
        if (closed && sig.end({0x13, 0})) {
            if (type == root_object) return struct_field_borrow::object;
            if (type == text) return struct_field_borrow::text;
            return {};
        }
        const auto borrow = struct_field_borrow::read(sig);
        return sig.end() && struct_field_borrow::pointee(borrow) == type ? borrow : Type{};
    }

    void field(const Instruction& ins) {
        if (plan_.byte_data.count(ins.operand)) {
            if (ins.op != 0x7f || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4) {
                reject("invalid static byte data operation");
            }
            push({{Kind::RvaBytes}});
            return;
        }
        if ((ins.operand >> 24) == 4 || (ins.operand & 0xfe000000u) == closed_async::field_base) {
            const auto member = plan_.calls.find(ins.operand);
            if (member != plan_.calls.end() && member->second.builtin == Builtin::AsyncField) {
                machine_field(ins, member->second);
                return;
            }
        }
        // Projected fields are MemberRefs. Closed generic fields and calls
        // use independent plan-local 0xff indices and may share a number.
        // A pair whose element type is a method parameter has a closed
        // binding per specialization. Its Call retains the original MemberRef.
        const auto call = (ins.operand >> 24) == 0x0a || (ins.operand >> 24) == 0xfd
            ? plan_.calls.find(ins.operand) : plan_.calls.end();
        if (call != plan_.calls.end() && call->second.builtin != Builtin::ValueTupleField) {
            const auto& bound = call->second;
            const auto op = bound.builtin;
            if (op == Builtin::LiteralLoad) {
                literal_load(ins, bound);
                return;
            }
            if (op == Builtin::HandleField) {
                Call original;
                if ((ins.op != 0x7b && ins.op != 0x7d) || ins.is_volatile || ins.alignment ||
                    !bind_handle_field(module_, ins.operand, original) || !same_binding(bound, original) ||
                    !handle_assignable(module_, bound.owner, {Kind::Object, function_.owner}))
                    reject("invalid handle field access");
                if (ins.op == 0x7d) take(handle_word);
                if (!take({Kind::Object, function_.owner}).current_this) reject("handle field requires this");
                if (ins.op == 0x7b) push({handle_word});
                return;
            }
            if (op == Builtin::InteropField) {
                Call original;
                if ((ins.op != 0x7b && ins.op != 0x7c && ins.op != 0x7d) || ins.is_volatile || ins.alignment ||
                    !interop_record::bind(module_, ins.operand, original) || !same_binding(bound, original)) {
                    reject("invalid interop record field");
                }
                if (ins.op == 0x7d) take(bound.signature.result);
                const auto receiver = pop();
                const bool direct = receiver.type == value_address(bound.owner) && receiver.slot_address &&
                    (!receiver.origin || state_.variables.at(receiver.origin - 1).type == bound.owner);
                const bool part = receiver.type == Type{Kind::InteropPartAddress, bound.owner.token};
                if (!direct && !part && !(ins.op == 0x7b && receiver.type == bound.owner))
                    reject("invalid interop record receiver");
                if (ins.op == 0x7d && receiver.access != Access::Writable) reject("readonly interop field");
                if (ins.op == 0x7c) {
                    if (receiver.access == Access::Writable &&
                        interop_record::fields[bound.id].value == interop_record::Int32) {
                        push({{Kind::InteropIntegerAddress}, Lifetime::Frame, receiver.access});
                        return;
                    }
                    if (bound.signature.result.kind != Kind::InteropValue) reject("unsupported interop field address", 5);
                    // A subrecord view cannot be passed as a standalone variable address.
                    push({{Kind::InteropPartAddress, bound.signature.result.token}, Lifetime::Frame, receiver.access});
                }
                if (ins.op == 0x7b) push({bound.signature.result});
                return;
            }
            if (op == Builtin::GeometryField && bound.signature.instance) {
                Call original;
                const bool nested = ins.op == 0x7c && bound.signature.result.kind == Kind::GeometryValue;
                const bool component = ins.op == 0x7c && bound.signature.result == Type{Kind::F32};
                if ((!nested && !component && ins.op != 0x7b && ins.op != 0x7d) || ins.is_volatile || ins.alignment ||
                    !bind_geometry_field(module_, ins.operand, original) || !same_binding(bound, original))
                    reject("invalid geometry field");
                if (ins.op == 0x7d) take(bound.signature.result);
                const auto receiver = pop();
                if (receiver.type != bound.owner || ins.op != 0x7b) {
                    if (receiver.type != value_address(bound.owner) || !receiver.slot_address ||
                        (receiver.origin && state_.variables.at(receiver.origin - 1).type != bound.owner) ||
                        (ins.op == 0x7d && receiver.access != Access::Writable))
                        reject("invalid geometry field receiver");
                }
                if (nested) {
                    push({value_address(bound.signature.result), Lifetime::Frame, receiver.access});
                    state_.stack.back().slot_address = true;
                } else if (component) {
                    push({{Kind::NativeAddress, 12}, Lifetime::Frame, receiver.access});
                } else if (ins.op == 0x7b) push({bound.signature.result});
                return;
            }
            if (op == Builtin::DynamicField && bound.signature.instance) {
                Call original;
                if ((ins.op != 0x7b && ins.op != 0x7d) || ins.is_volatile || ins.alignment ||
                    !dynamic_site(bound.owner) || !dynamic_target(bound.signature.result) ||
                    !bind_dynamic_field(module_, ins.operand, original) || !same_binding(bound, original)) {
                    reject("invalid dynamic target field");
                }
                if (ins.op == 0x7d) take(bound.signature.result);
                take(bound.owner);
                if (ins.op == 0x7b) push({bound.signature.result});
                return;
            }
            if (op == Builtin::StrongField || op == Builtin::MissingField) {
                projected_instance_field(ins, bound);
                return;
            }
            if (op == Builtin::LinkedStopwatch) {
                const auto* sw = plan_.dependencies
                    ? plan_.dependencies->stopwatch_field(module_.image, ins.operand) : nullptr;
                if (!sw || !sw->is_field() || plan_.image != &module_.image || ins.op != 0x7e ||
                    ins.is_volatile || ins.alignment || bound.method != ins.operand || bound.id ||
                    bound.specialization || bound.owner != Type{} || bound.signature.instance ||
                    !bound.signature.parameters.empty() || !plan_.reference_statics ||
                    plan_.linked_calls.count(ins.operand) || plan_.external.count(ins.operand) ||
                    plan_.sequences.count(ins.operand) || !indirect::equal(sw->signature(), bound.signature))
                    reject("invalid linked Stopwatch field");
                push({bound.signature.result});
                return;
            }
            const auto bind = op == Builtin::NativeZero || op == Builtin::NativePairField ? bind_native_field :
                              op == Builtin::AttributeField || op == Builtin::AttributeStatic ? bind_attribute_field :
                              op == Builtin::UriField ? bind_uri_field :
                              op == Builtin::DecimalField ? bind_decimal_field :
                              op == Builtin::TimeField ? bind_time_field :
                              op == Builtin::DateField ? bind_date_field :
                              op == Builtin::ComplexField ? complex_number::field :
                              op == Builtin::GeometryField ? bind_geometry_field :
                              op == Builtin::ColorField ? bind_color_field :
                              op == Builtin::GuidField ? bind_guid_field :
                              op == Builtin::IntImmutableArray ? bind_immutable_empty :
                              op == Builtin::SqlField ? sql::field :
                              op == Builtin::IntMap ? bind_persistent_empty :
                              op == Builtin::DataStringField ? bind_data_string_field :
                              op == Builtin::CommandField ? design::field :
                              op == Builtin::ValidationSuccess ? annotations::field :
                              op == Builtin::SidLength ? access_model::field :
                              op == Builtin::DbNullField ? db_null::field :
                              op == Builtin::EmitField ? emit::field :
                              op == Builtin::MetadataField ? metadata_handle::field :
                              op == Builtin::BitConverterEndian ? bind_bit_converter_endian :
                              op == Builtin::PathValue ? bind_path_field :
                              op == Builtin::IoRecord ? io_record::resources::field :
                              op == Builtin::StringEmpty ? bind_string_empty :
                              op == Builtin::DynamicField ? bind_dynamic_field : nullptr;
            Call original;
            const bool instance = op == Builtin::NativePairField || op == Builtin::AttributeField;
            if (ins.op == 0x7c && op == Builtin::NativePairField && wide_members::is_pair(bound.owner)) {
                if (!bind || !bind(module_, ins.operand, original) || !same_binding(bound, original) ||
                    ins.is_volatile || ins.alignment) reject("invalid 128-bit tuple field address");
                const auto source = take(wide_members::pair_address(bound.owner));
                if (!source.slot_address || !source.origin || source.origin > declared_.size() ||
                    source.lifetime != Lifetime::Frame || declared_[source.origin - 1] != bound.owner)
                    reject("invalid 128-bit tuple slot");
                push({value_address(bound.signature.result), Lifetime::Frame, Access::ReadOnly,
                      false, source.origin});
                state_.stack.back().slot_address = true;
                return;
            }
            const bool attribute_store = ins.op == 0x7d && op == Builtin::AttributeField &&
                                         writable_attribute_field(module_, bound);
            const bool constant_address = (op == Builtin::DateField || op == Builtin::TimeField ||
                                           op == Builtin::ComplexField ||
                                           op == Builtin::IntImmutableArray ||
                                           op == Builtin::GeometryField || op == Builtin::ColorField || op == Builtin::GuidField ||
                                           (op == Builtin::SqlField && bound.signature.result.kind == Kind::SqlScalar) ||
                                           (op == Builtin::MetadataField && bound.signature.result.kind == Kind::MetadataValue) ||
                                           op == Builtin::EmitField) &&
                                          ins.op == 0x7f;
            const bool generic_pair = op == Builtin::NativePairField && (ins.operand >> 24) == 0xfd &&
                generic_number::pair_field(module_, bound.method, function_.method_arguments, original);
            if ((!generic_pair && (!bind || !bind(module_, ins.operand, original))) ||
                !same_binding(bound, original) ||
                (!constant_address && !attribute_store && ins.op != (instance ? 0x7bu : 0x7eu)) || ins.is_volatile || ins.alignment) {
                reject("invalid projected field");
            }
            if (constant_address) {
                if (op == Builtin::DateField && original.signature.result.kind == Kind::I32)
                    reject("unsupported calendar era field address", 5);
                push({value_address(original.signature.result), Lifetime::External, Access::ReadOnly});
                return;
            }
            if (attribute_store) take(bound.signature.result);
            if (instance) take(bound.owner);
            if (!attribute_store) push({bound.signature.result});
            if (op == Builtin::NativeZero || (op == Builtin::NativePairField &&
                bound.owner.kind == Kind::NativePair && native_tag(bound.owner.token))) {
                state_.stack.back().declared_native = true;
            }
            if (op == Builtin::DbNullField && !bound.id) state_.stack.back().database_value = true;
            return;
        }
        if (call != plan_.calls.end() && call->second.builtin == Builtin::ValueTupleField) {
            tuple_field(ins, call->second);
            return;
        }
        const auto& field_info = lookup(plan_.fields, ins.operand);
        const bool is_static = ins.op >= 0x7e;
        const bool store = ins.op == 0x7d || ins.op == 0x80;
        const bool address = ins.op == 0x7c || ins.op == 0x7f;
        if (field_info.is_static != is_static) {
            reject("field access kind mismatch");
        }
        if (is_static && field_info.owner_instance &&
            lookup(plan_.closed_owners, field_info.owner_instance).defining_image) {
            // Foreign TypeDef and FieldDef tokens have no meaning in module_.
            const auto type = field_info.type;
            const bool reference = type == text || (type.kind == Kind::Object && type.token >> 24 == 1);
            const bool value = imported_static_value::projected(type);
            if ((type != integer && type != Type{Kind::I64} && !floating(type) &&
                 !((reference || value) && plan_.reference_statics)) || ins.alignment || ins.is_volatile || linked_)
                reject("invalid imported static field access");
            check_closed_static_field(ins, field_info);
            if (value) root_layout(type);
            if (store) {
                if (field_info.read_only) reject("store to readonly field");
                take(type);
            } else if (address && value) {
                push({address_of(type), Lifetime::External,
                      field_info.read_only ? Access::ReadOnly : Access::Writable});
            } else if (address && reference) {
                push({{Kind::StaticReferenceAddress, ins.operand}, Lifetime::External,
                      field_info.read_only ? Access::ReadOnly : Access::Writable});
            } else if (address) {
                borrow_static_number(field_info);
            } else {
                push({type});
            }
            return;
        }
        auto type = field_info.type;
        const Type value_owner{Kind::Struct, field_info.owner};
        if (imported_static_value::member(ins.operand)) {
            if (imported_static_value::imported_value_type(plan_, field_info.owner)) {
                if (linked_ || function_.origin || is_static || ins.alignment || ins.is_volatile ||
                    field_info.owner_instance || !plan_.dependencies)
                    reject("invalid imported value member access");
                const auto id = imported_static_value::resolve_imported(module_, plan_, field_info.owner);
                if (field_info.definition >> 24 != 4 ||
                    ins.operand != (id.prefix | (field_info.definition & 0xffffu)) ||
                    (id.source->tables.get(4, field_info.definition & 0xffffffu, 0) & 7u) != 6)
                    reject("incorrect imported value member binding");
                const auto source_ref = source_token(ins);
                if ((source_ref >> 24) != 10 ||
                    module_.tables.string(module_.tables.get(10, source_ref & 0xffffffu, 1)) !=
                    id.source->tables.string(id.source->tables.get(4, field_info.definition & 0xffffffu, 1)))
                    reject("incorrect imported value member binding");
                root_layout(value_owner);
                const bool nested = type.kind == Kind::Struct;
                if (nested) root_layout(type);
                const bool narrow = type.kind == Kind::I32 && type.token >= 2 && type.token <= 9;
                if (narrow) {
                    if (address && type != Type{Kind::I32, static_cast<uint32_t>(metadata::ElementType::Boolean)})
                        reject("unsupported integral value field access", 5);
                    type = integer;
                }
                const bool reference = type == text || type.kind == Kind::Object || type.kind == Kind::Array ||
                                       type.kind == Kind::ObjectArray || type.kind == Kind::Delegate ||
                                       type.kind == Kind::WeakTarget;
                if (store) {
                    const auto value = take(type);
                    if (reference && ((value.may_be_boxed && type != root_object) || value.may_be_exception))
                        reject("invocation-local reference in struct field", 5);
                }
                if (!store && !address && !state_.stack.empty() && state_.stack.back().type == value_owner) {
                    take(value_owner);
                    push({type});
                    if (type == root_object) state_.stack.back().may_be_boxed = true;
                    return;
                }
                const auto receiver = take(address_of(value_owner));
                const bool readonly = field_info.read_only || receiver.access != Access::Writable;
                if (store && readonly) reject("store through readonly imported value");
                if (address) {
                    const bool wide = type == Type{Kind::I64} || floating(type);
                    if (!reference && !wide && !nested && field_info.storage_element != 8)
                        reject("unsupported imported value field address", 5);
                    const Type borrow = reference ? Type{Kind::StructReferenceAddress, ins.operand} :
                                        wide ? wide_address(type) : address_of(type);
                    push({borrow, receiver.lifetime, readonly ? Access::ReadOnly : Access::Writable});
                    if (wide) state_.stack.back().address_element = field_info.storage_element;
                } else if (!store) {
                    push({type});
                    if (type == root_object) state_.stack.back().may_be_boxed = true;
                }
                return;
            }
            if (linked_ || function_.origin || is_static || ins.alignment || ins.is_volatile ||
                field_info.owner_instance || !plan_.dependencies || !imported_static_value::projected(value_owner))
                reject("invalid imported value member access");
            const auto expected = imported_static_value::bind(module_, source_token(ins), *plan_.dependencies);
            const auto& original = expected.second;
            if (expected.first != ins.operand || original.owner != field_info.owner ||
                original.definition != field_info.definition || original.type != type ||
                original.read_only != field_info.read_only || original.storage_element != field_info.storage_element)
                reject("incorrect imported value member binding");
            root_layout(value_owner);
            const bool nested = imported_static_value::projected(type);
            if (nested) root_layout(type);
            if (store) {
                const auto value = take(type);
                if (value.may_be_boxed || value.may_be_exception)
                    reject("invocation-local imported value reference", 5);
            }
            if (!store && !address && !state_.stack.empty() && state_.stack.back().type == value_owner) {
                take(value_owner);
                push({type});
                return;
            }
            const auto receiver = take(address_of(value_owner));
            const bool readonly = field_info.read_only || receiver.access != Access::Writable;
            if (store && readonly) reject("store through readonly imported value");
            if (address) {
                const bool reference = type == text || type.kind == Kind::Object;
                const bool wide = type == Type{Kind::I64} || floating(type);
                if (!reference && !wide && !nested && field_info.storage_element != 8)
                    reject("unsupported imported value field address", 5);
                const Type borrow = reference ? Type{Kind::StructReferenceAddress, ins.operand} :
                                    wide ? wide_address(type) : address_of(type);
                push({borrow, receiver.lifetime, readonly ? Access::ReadOnly : Access::Writable});
                if (wide) state_.stack.back().address_element = field_info.storage_element;
            } else if (!store) {
                push({type});
            }
            return;
        }
        if (closed_static_receiver(value_owner)) {
            if (linked_ || is_static || ins.is_volatile || ins.alignment || field_info.owner_instance)
                reject("unsupported closed value field access", 5);
            const auto original = close_instance_field(module_, source_token(ins), function_.method_arguments,
                function_.declaring_arguments, method_.token, plan_.dependencies.get());
            if (closed_value_receiver(module_, original) != value_owner ||
                !lookup(plan_.classes, field_info.owner).value_type ||
                original.definition != field_info.definition || original.field.type != type ||
                original.field.read_only != field_info.read_only ||
                original.field.storage_element != field_info.storage_element ||
                ins.operand != closed_instance_field(field_info.owner, original.definition))
                reject("invalid closed value field binding");
            root_layout(value_owner);
            if (store) {
                const auto value = take(type);
                if ((value.may_be_boxed && type != root_object) || value.may_be_exception)
                    reject("invocation-local reference in struct field", 5);
            }
            if (address) {
                const auto receiver = take(address_of(value_owner));
                const bool readonly = field_info.read_only || receiver.access == Access::ReadOnly;
                if (type.kind == Kind::Object || type.kind == Kind::String || type.kind == Kind::Array ||
                    type.kind == Kind::ObjectArray) {
                    const auto borrow = struct_reference_borrow(original.definition, type, true);
                    if (borrow == Type{}) reject("unsupported closed reference field address", 5);
                    push({borrow, receiver.lifetime, readonly ? Access::ReadOnly : Access::Writable});
                    return;
                }
                const bool wide = type == Type{Kind::I64} || floating(type);
                // A narrow field also projects to I4, but its address cannot
                // be handed out as Int32&. Preserve wide element signedness.
                if (!wide && type.kind != Kind::Struct &&
                    field_info.storage_element != static_cast<uint8_t>(metadata::ElementType::I4))
                    reject("unsupported closed value field address", 5);
                push({wide ? wide_address(type) : address_of(type), receiver.lifetime,
                      readonly ? Access::ReadOnly : Access::Writable});
                if (wide) state_.stack.back().address_element = field_info.storage_element;
                return;
            }
            if (!store && !state_.stack.empty() && state_.stack.back().type == value_owner) {
                take(value_owner);
            } else {
                const auto receiver = take(address_of(value_owner));
                if (store && receiver.access != Access::Writable)
                    reject("store through readonly closed value receiver");
                if (store && field_info.read_only &&
                    (!receiver.current_this || method_.name != ".ctor" || function_.owner != original.field.owner ||
                     !function_.owner_instance || function_.declaring_arguments != original.declaring_arguments))
                    reject("store to readonly closed value field");
            }
            if (!store) {
                push({type});
                if (type == root_object) state_.stack.back().may_be_boxed = true;
            }
            return;
        }
        const auto& owner = check_owner(field_info.owner, field_info.owner_instance);
        const Field* imported = bindings_ ? bindings_->field(ins.operand) : nullptr;
        if (is_static && type.kind == Kind::Struct) {
            if (linked_ || imported || function_.origin ||
                (!owner.generic && (owner.is_interface || owner.value_type)) ||
                ins.is_volatile || ins.alignment) reject("unsupported static value field", 5);
            if (!plan_.reference_statics) reject("missing static value image state");
            if (owner.generic) {
                check_closed_static_field(ins, field_info);
            } else {
                if (ins.operand >> 24 != 4 || type.token >> 24 != 2 || ins.operand != source_token(ins) ||
                    lookup(module_.owners, ins.operand) != field_info.owner)
                    reject("invalid static value field");
                const auto original = module_.field(ins.operand);
                if (!original.is_static || original.owner != field_info.owner || original.type != type ||
                    original.read_only != field_info.read_only || field_info.definition || field_info.storage_element)
                    reject("inconsistent static value field");
                check_declared_type(type);
            }
            if (!thread_fields_) {
                charge(module_.tables.count(12));
                thread_fields_ = thread_static_fields(module_.tables, module_.image.bytes);
            }
            if (imported_static_value::projected(type)) root_layout(type);
            else check_static_value(type.token);
            if (store) {
                const bool initializing = function_.owner == field_info.owner &&
                    function_.owner_instance == field_info.owner_instance &&
                    owner.initializer == method_.token && method_.name == ".cctor";
                if (field_info.read_only && !initializing) reject("store to readonly field");
                take(type);
            } else if (address) {
                push({address_of(type), Lifetime::External,
                      field_info.read_only ? Access::ReadOnly : Access::Writable});
            } else {
                push({type});
            }
            return;
        }
        if (!is_static && imported_static_value::projected(type)) {
            if (linked_ || imported || !plan_.dependencies || function_.origin || owner.generic || !owner.value_type ||
                field_info.owner_instance || field_info.definition || ins.operand >> 24 != 4 ||
                ins.operand != source_token(ins) || ins.alignment || ins.is_volatile)
                reject("invalid external nested value");
            const auto original = imported_static_value::declared_member(module_, ins.operand, plan_.dependencies.get());
            if (original.owner != field_info.owner || original.type != type || original.is_static ||
                original.read_only != field_info.read_only || original.storage_element != field_info.storage_element)
                reject("incorrect external nested field");
            root_layout(value_owner);
            root_layout(type);
        }
        if (!is_static && exception_base(module_, field_info.owner)) {
            if (address || ins.alignment || ins.is_volatile || linked_ || field_info.owner_instance ||
                field_info.read_only || field_info.storage_element != 8 || type != integer)
                reject("unsupported exception field", 5);
            if (!imported && ((ins.operand >> 24) != 4 || lookup(module_.owners, ins.operand) != field_info.owner ||
                module_.tables.get(4, ins.operand & 0xffffffu, 0) != 6))
                reject("invalid local exception field");
            const auto original = imported ? *imported : module_.field(ins.operand);
            const auto expected = imported && projected_owner_ ? bindings_->project(module_.image, field_info.owner)
                                                               : field_info.owner;
            if (!expected || original.owner != expected || original.is_static || original.read_only ||
                original.type != type || original.storage_element != 8 || original.definition != field_info.definition)
                reject("invalid exception field definition");
            if (store) take(integer);
            take({Kind::Exception, field_info.owner});
            if (!store) push({integer});
            return;
        }
        if (imported) {
            if (is_static || imported->is_static || imported->owner != field_info.owner ||
                imported->type != type || imported->read_only != field_info.read_only ||
                imported->storage_element != field_info.storage_element || field_info.owner_instance ||
                imported->definition != field_info.definition ||
                !owner.instance_supported || ins.alignment || ins.is_volatile)
                reject("invalid imported instance field");
            if (integral_local(type)) {
                // Boolean already has an exact managed-address kind. Other
                // narrow scalar borrows must not silently become Int32&.
                if (address && type != Type{Kind::I32, boolean_address.token})
                    reject("unsupported imported narrow field address", 5);
                type = integer;
            }
        }
        // Re-read the exact System.Threading.Thread or System.Diagnostics.Stopwatch declaration.
        // Its tagged identity can be retained, but can never supply an interior address.
        const bool thread_field = type == Type{Kind::SyncPrimitive, sync_primitive::ActiveThread} ||
                                  type == Type{Kind::Stopwatch};
        if (thread_field) {
            if (linked_ || imported || owner.generic || owner.value_type || address ||
                ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner ||
                (!is_static && !owner.instance_supported) ||
                (is_static && !plan_.reference_statics)) reject("unsupported managed thread or stopwatch field", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static != is_static || original.type != type ||
                original.read_only != field_info.read_only || original.definition != field_info.definition ||
                original.storage_element != field_info.storage_element ||
                original.owner_instance != field_info.owner_instance) reject("invalid managed thread field");
        }
        // Untyped Object can hold invocation-local values. Only concrete
        // reference types may be used as thread roots.
        const bool method_root = is_static && type == Type{Kind::MethodInfo};
        const bool object_vector = is_static && !owner.generic && type == Type{Kind::ObjectArray};
        if (method_root || object_vector) {
            if (!plan_.reference_statics || linked_ || owner.generic || owner.is_interface || address ||
                thread_field || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject(object_vector ? "unsupported static object vector" : "unsupported static method reference", 5);
            const auto declared = module_.field(ins.operand);
            if (!declared.is_static || declared.type != type || declared.read_only != field_info.read_only)
                reject(object_vector ? "invalid static object vector" : "invalid static method reference");
        }
        const bool static_constructed = is_static && !owner.generic &&
            (type == Type{Kind::StringArray} || typed_reference_vector(type) ||
             (type.kind == Kind::Object && closed_identity(type.token)));
        if (static_constructed) {
            if (!plan_.reference_statics || linked_ || imported || function_.origin ||
                owner.is_interface || owner.value_type || ins.is_volatile || ins.alignment ||
                (ins.operand >> 24) != 4 || ins.operand != source_token(ins) ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported static reference field", 5);
            const auto declared = module_.field(ins.operand);
            if (!declared.is_static || declared.owner != field_info.owner || declared.type != type ||
                declared.read_only != field_info.read_only || field_info.owner_instance || field_info.definition)
                reject("invalid static reference field");
        }
        const bool static_reference = is_static && (method_root || thread_field || type == text || type == array ||
            type == Type{Kind::ObjectArray} || type == Type{Kind::StringArray} || typed_reference_vector(type) ||
            (type.kind == Kind::Object && closed_identity(type.token)) ||
            ((type.kind == Kind::Object || type.kind == Kind::Delegate) && (type.token >> 24) == 2));
        if (is_static) {
            if (!thread_fields_) {
                charge(module_.tables.count(12));
                thread_fields_ = thread_static_fields(module_.tables, module_.image.bytes);
            }
            const auto definition = field_info.owner_instance ? field_info.definition : ins.operand;
            if (thread_fields_->count(definition)) {
                if (type != integer && type != Type{Kind::I64} && !floating(type) && !static_reference)
                    reject("unsupported thread static reference", 5);
                if (!plan_.reference_statics) reject("missing thread static image state");
            }
        }
        if (type == Type{Kind::I32, static_cast<uint32_t>(metadata::ElementType::Boolean)}) {
            // Direct loads and stores use I4, but an interior reference must
            // keep its exact pointee through locals and nested managed calls.
            if (is_static || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported Boolean instance field access", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid Boolean field declaration");
            type = integer;
        } else if (integral_local(type)) {
            // Both packed values and auto-layout classes project to I4. Use
            // the declaring owner even when a subclass hides this field.
            if ((!owner.value_type && !owner.instance_supported) || owner.generic || is_static || address ||
                ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported integral value field access", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid integral value field declaration");
            type = integer;
        }
        bool narrow_static = false;
        if (is_static && !owner.generic && !imported && !field_info.owner_instance &&
            ins.operand >> 24 == 4 && type == integer &&
            (field_info.read_only || (module_.tables.get(4, ins.operand & 0xffffffu, 0) & 0x20u))) {
            // Derive the width and initonly privilege from the FieldDef.
            // A forged I4 plan slot must not grant an Int32& to a Char.
            const auto original = module_.field(ins.operand);
            if (!original.is_static || original.type != type || original.owner != field_info.owner ||
                original.read_only != field_info.read_only || original.storage_element != field_info.storage_element)
                reject("invalid scalar static field");
            const auto element = original.storage_element;
            narrow_static = (element >= 2 && element <= 7) || element == 9;
            if (narrow_static && (linked_ || !original.read_only || ins.is_volatile || ins.alignment ||
                                  source_token(ins) != ins.operand))
                reject("unsupported narrow readonly static access", 5);
        }
        const bool native_field = native_tag(field_info.storage_element);
        if (native_field) {
            if (type != native_width || owner.generic || is_static || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("inconsistent native field storage");
            // Width alone cannot distinguish an I/U field from an I4 or I8.
            const auto original = module_.field(ins.operand);
            // A plan may restrict a writable field to readonly access, but
            // cannot grant writes that the declaration forbids.
            if (original.is_static || original.type != type || (original.read_only && !field_info.read_only) ||
                original.storage_element != field_info.storage_element)
                reject("invalid native field declaration");
        }
        // Erasing a wrapper into a heap slot preserves its own GC identity.
        // Keep exact receiver and declaration checks for every such store.
        const bool wrapper_store = store && !linked_ && !imported && !is_static && !owner.value_type &&
            type == root_object && !state_.stack.empty() && state_.stack.back().type.kind == Kind::WeakTarget &&
            root_bind::reference(state_.stack.back().type);
        if (owner.generic && !is_static) {
            if (linked_ || address || ins.is_volatile || ins.alignment || ins.il > method_.il_size ||
                method_.il_size - ins.il < 5) reject("unsupported closed instance field access", 5);
            const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
            const size_t at = method_.il_offset + ins.il;
            if (reader.read8(at) != ins.op) reject("invalid closed field instruction");
            const auto original = close_instance_field(module_, reader.read32(at + 1), function_.method_arguments,
                                                       function_.declaring_arguments, method_.token);
            const auto& identity = lookup(plan_.closed_owners, field_info.owner_instance).identity;
            if (!matches_closed_owner(identity, field_info.owner, original.declaring_arguments) ||
                original.field.owner != field_info.owner || original.field.type != type ||
                original.definition != field_info.definition ||
                original.field.storage_element != field_info.storage_element ||
                original.field.read_only != field_info.read_only)
                reject("invalid closed instance field binding");
            const auto& types = original.declaring_arguments;
            const auto derived = derived_type(module_, field_info.owner, types);
            const bool source = bindings_ && (projected_owner_ & 0xff000000u) == imported_instance_tag &&
                field_info.owner == function_.owner && field_info.owner_instance == function_.owner_instance;
            const auto expected = source ? imported_instance_receiver(module_, field_info.owner, types)
                : derived.token ? derived : types.size() == 1
                ? closed_instance_type(module_, field_info.owner, types.front()) : Type{};
            if (expected == Type{} || ins.operand != (derived.token
                    ? derived_field_key(module_, field_info.owner, types, original.definition)
                    : imported_field_key(expected.token, types, original.definition)))
                reject("invalid closed instance field binding");
            const bool initializing = function_.owner_instance == field_info.owner_instance &&
                                      method_.name == ".ctor";
            if (store) {
                if (field_info.read_only && !initializing) reject("store to readonly closed field");
                if (wrapper_store) pop();
                else take(type);
            }
            const auto receiver = pop(initializing && store ? Use::ConstructorReceiver : Use::Value);
            if (!accepts(expected, receiver.type)) reject("wrong closed field receiver");
            if (derived.token) {
                if (store && field_info.read_only && !receiver.current_this)
                    reject("readonly derived field requires this");
                const auto access = module_.tables.get(4, original.definition & 0xffffffu, 0) & 7u;
                if ((access == 2 || access == 4) && field_info.owner != function_.owner) {
                    const auto caller = derived_receiver(module_, function_);
                    if (!caller.token || !accepts(caller, receiver.type)) reject("wrong family field receiver");
                }
            }
            if (!store) push({type});
            return;
        }
        if (owner.generic) {
            const bool image_reference = type == text || type == array || type == Type{Kind::ObjectArray} ||
                                         type == Type{Kind::StringArray} || typed_reference_vector(type) ||
                                         type.kind == Kind::Object || type.kind == Kind::Delegate;
            if (!is_static || (type != integer && type != Type{Kind::I64} &&
                type != Type{Kind::F32} && type != Type{Kind::F64} && !image_reference)) {
                reject("unsupported field of a closed generic class", 5);
            }
            if (floating(type)) {
                const auto tag = type.kind == Kind::F32 ? metadata::ElementType::R4 : metadata::ElementType::R8;
                if (field_info.storage_element != static_cast<uint8_t>(tag)) {
                    reject("inconsistent floating field storage");
                }
            }
            const auto token = field_info.definition;
            if ((token >> 24) != 4 || lookup(module_.owners, token) != field_info.owner) {
                reject("wrong generic field declaration");
            }
            const auto flags = module_.tables.get(4, token & 0xffffffu, 0);
            if (!(flags & 0x10u) || field_info.read_only != ((flags & 0x20u) != 0)) {
                reject("inconsistent generic field flags");
            }
            if (image_reference) check_closed_reference(field_info);
            check_closed_static_field(ins, field_info);
        }
        const bool ordinary_class = owner.instance_supported && !owner.delegate &&
                                    !owner.is_interface && !(owner.abstract && owner.sealed);
        if (type.kind == Kind::AmbientReference) {
            if (!ambient::flow_reference(type) || !ordinary_class || is_static || owner.value_type ||
                owner.generic || address || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported execution context field", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid execution context field");
        }
        // The imported declaration and projected slot were matched above.
        // A T[] field and an erased T bound to an array are both references
        // here, but neither grants a managed address to a vector slot.
        const auto element = type.kind == Kind::ObjectArray ? named_vector_element(type.token) : 0;
        const bool projected_vector = element >> 24 == 1 && field_info.owner >> 24 == 1 &&
            static_class_graph::supported(lookup(module_.classes, element));
        const bool imported_array = imported && !linked_ && ordinary_class && !owner.generic &&
            !is_static && !address && (projected_vector ||
                ((field_info.owner & 0xff000000u) == imported_instance_tag &&
                 (type == Type{Kind::ObjectArray} || type == Type{Kind::StringArray})));
        const bool constructed = !owner.generic && !is_static &&
            (closed_vector(type) || (type.kind == Kind::Object && closed_identity(type.token)));
        const bool local_vector = !imported && !owner.generic && !is_static &&
                                  struct_field_borrow::reference_vector(type);
        const bool value_vector = local_vector && owner.value_type;
        if (constructed || local_vector || wrapper_store) {
            if ((!value_vector && (!ordinary_class || owner.value_type || address)) ||
                is_static || linked_ || field_info.owner_instance ||
                ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                ins.il > method_.il_size || method_.il_size - ins.il < 5 ||
                lookup(module_.owners, ins.operand) != field_info.owner) {
                reject("unsupported constructed instance field", 5);
            }
            const metadata::ByteReader bytes(module_.image.bytes, {method_.il_offset, method_.il_size});
            const size_t at = method_.il_offset + ins.il;
            const auto original = module_.field(ins.operand);
            if (bytes.read8(at) != ins.op || bytes.read32(at + 1) != ins.operand || original.is_static ||
                original.type != type || original.read_only != field_info.read_only) {
                reject("invalid constructed field declaration");
            }
        }
        const bool deferred = is_static && deferred_task_field(type);
        if (deferred) {
            if (linked_ || imported || owner.generic || owner.value_type || owner.is_interface ||
                (address && !async_result_value(type)) ||
                ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                !plan_.reference_statics || field_info.owner_instance ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported deferred task field", 5);
            const auto original = module_.field(ins.operand);
            if (!original.is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid deferred task declaration");
        } else if (type.kind == Kind::TaskSource) {
            if (!ordinary_class || is_static || owner.value_type || owner.generic || address ||
                ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported task source field", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid task source field");
        }
        if (type == Type{Kind::Decimal}) {
            if (!ordinary_class || is_static || owner.value_type || owner.generic ||
                ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported Decimal instance field", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid Decimal field declaration");
        }
        const bool wide = (is_static || (!owner.generic && (owner.value_type || ordinary_class))) &&
                          (type.kind == Kind::I64 || floating(type));
        // A CallSite cache belongs to this execution. Re-read its FieldDef
        // rather than permitting all dynamic handles in heap storage.
        if (dynamic_site(type)) {
            if (!is_static || address || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner) reject("invalid dynamic site field");
            const auto original = module_.field(ins.operand);
            if (!original.is_static || original.type != type || original.read_only != field_info.read_only) {
                reject("invalid dynamic site declaration");
            }
        } else if (is_static && type.kind == Kind::StructArray) {
            if (!plan_.reference_statics || linked_ || imported || function_.origin || address ||
                owner.generic || owner.value_type || owner.is_interface || field_info.owner_instance ||
                ins.is_volatile || ins.alignment || ins.operand >> 24 != 4 || type.token >> 24 != 2 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported static struct array", 5);
            const auto original = module_.field(ins.operand);
            if (!original.is_static || original.owner != field_info.owner || original.type != type ||
                original.read_only != field_info.read_only) reject("invalid static struct array declaration");
            check_declared_type(type);
            check_static_value(type.token);
        } else if (type.kind == Kind::StructArray || (type.kind == Kind::Struct && !owner.value_type)) {
            // ValuePool identities last for one invocation. An object may hold
            // one only when its heap cannot outlive the invocation and there
            // are no embedded references that would require tracing.
            if (linked_ || imported || is_static || (address && type.kind == Kind::StructArray) ||
                !ordinary_class || owner.generic || owner.value_type || field_info.owner_instance ||
                ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 || (type.token >> 24) != 2)
                reject("unsupported instance value field", 5);
            if (plan_.reference_statics) reject("instance value field requires invocation heap", 5);
            const auto original = module_.field(ins.operand);
            if (original.owner != field_info.owner || original.is_static || original.type != type ||
                original.read_only != field_info.read_only) reject("invalid instance value field declaration");
            check_declared_type(type);
            if (root_layout({Kind::Struct, type.token})) reject("instance value field requires tracing", 5);
        } else if (type.kind == Kind::WeakTarget) {
            if (linked_ || owner.generic || (!is_static && !ordinary_class && !owner.value_type) ||
                address || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                (is_static && !plan_.reference_statics) || lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported weak reference field", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static != is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid weak reference declaration");
        } else if (type.kind == Kind::WeakTable) {
            if (!is_static || address || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner) reject("invalid static weak table");
            const auto original = module_.field(ins.operand);
            if (!original.is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid weak table declaration");
        } else if (linked_list_reference_type(type)) {
            if (linked_ || owner.generic || (!is_static && !ordinary_class) || owner.value_type ||
                address || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                (is_static && !plan_.reference_statics) || lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported LinkedList field", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static != is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid LinkedList field declaration");
        } else if (type == Type{Kind::IntList}) {
            if (is_static || !ordinary_class || owner.value_type || owner.generic ||
                address || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 4 ||
                lookup(module_.owners, ins.operand) != field_info.owner)
                reject("unsupported List<Int32> field", 5);
            const auto original = module_.field(ins.operand);
            if (original.is_static || original.type != type || original.read_only != field_info.read_only)
                reject("invalid List<Int32> field declaration");
        } else if (!constructed && !local_vector && !imported_array && !deferred && type != integer && !reference(type) &&
                   !static_reference && !thread_field && type.kind != Kind::TaskSource &&
                   !ambient::flow_reference(type) &&
                   type.kind != Kind::Struct && type != Type{Kind::Decimal} && !wide) {
            reject("unsupported heap field", 5);
        }
        const bool struct_ref = !is_static && owner.value_type &&
                                (reference(type) || type.kind == Kind::WeakTarget || value_vector);
        if (struct_ref) {
            const auto flags = module_.tables.get(2, field_info.owner & 0xffffffu, 0);
            const auto layout = flags & 0x18u;
            if (owner.generic || (layout != 0x08u && layout != 0x10u) ||
                (type.kind != Kind::Object && type.kind != Kind::String &&
                 type.kind != Kind::Array && type.kind != Kind::Delegate && type.kind != Kind::WeakTarget &&
                 !value_vector)) {
                reject("unsupported struct reference field", 5);
            }
        }
        // Different instantiations of the same TypeDef have distinct readonly
        // privileges, even when their initializers share a MethodDef token.
        const bool initializing = function_.owner == field_info.owner &&
                                  function_.owner_instance == field_info.owner_instance &&
                                  (is_static ? owner.initializer == method_.token && method_.name == ".cctor"
                                             : method_.name == ".ctor");
        if (store) {
            if (field_info.read_only && !initializing) {
                reject("store to readonly field");
            }
            const auto value = wrapper_store ? pop() : take(type);
            if (owner.generic && is_static && type == root_object &&
                (value.may_be_boxed || value.may_be_exception))
                reject("invocation-local static reference", 5);
            if (struct_ref && ((value.may_be_boxed && type != root_object) || value.may_be_exception)) {
                reject("invocation-local reference in struct field", 5);
            }
        }
        Lifetime lifetime = Lifetime::External;
        bool readonly = field_info.read_only;
        if (!is_static && owner.value_type) {
            const Type value_type{Kind::Struct, field_info.owner};
            // A value copy supports a field read but cannot supply a writable
            // location. Interior addresses inherit lifetime and permissions.
            if (!address && !store && !state_.stack.empty() && state_.stack.back().type == value_type) {
                take(value_type);
            } else {
                const auto receiver = take(address_of(value_type));
                if (store && receiver.access != Access::Writable) {
                    reject("store through readonly struct receiver");
                }
                lifetime = receiver.lifetime;
                readonly |= receiver.access == Access::ReadOnly;
            }
        } else if (!is_static) {
            const auto receiver = pop(initializing && store ? Use::ConstructorReceiver : Use::Value);
            if (!accepts({Kind::Object, field_info.owner}, receiver.type)) {
                reject("invalid field receiver");
            }
            if (imported && bindings_->family_field(ins.operand)) {
                const auto caller = derived_receiver(module_, function_);
                if (!caller.token || !accepts(caller, receiver.type)) reject("wrong imported family field receiver");
            }
        }
        if (address) {
            if (deferred) {
                push({value_address(type), Lifetime::External, Access::ReadOnly});
                return;
            }
            if (!static_reference && !struct_ref && type.kind == Kind::Delegate && type.token) {
                if (linked_ || imported || owner.generic || owner.value_type || ins.is_volatile || ins.alignment ||
                    (is_static ? !plan_.reference_statics : !ordinary_class) ||
                    (ins.operand >> 24) != 4 || lookup(module_.owners, ins.operand) != field_info.owner)
                    reject("unsupported delegate field address", 5);
                const auto original = module_.field(ins.operand);
                if (original.is_static != is_static || original.type != type ||
                    original.read_only != field_info.read_only)
                    reject("inconsistent delegate field");
                const auto kind = is_static ? Kind::StaticReferenceAddress : Kind::ReferenceAddress;
                push({{kind, ins.operand}, Lifetime::External, readonly ? Access::ReadOnly : Access::Writable});
                return;
            }
            if (static_reference) {
                if (!plan_.reference_statics || ins.is_volatile || ins.alignment || linked_)
                    reject("unsupported static reference address", 5);
                // A closed owner has already gone through check_closed_reference.
                if (!owner.generic) {
                    if ((ins.operand >> 24) != 4 || lookup(module_.owners, ins.operand) != field_info.owner)
                        reject("invalid static reference field owner");
                    const auto original = module_.field(ins.operand);
                    if (!original.is_static || original.type != type || original.read_only != field_info.read_only)
                        reject("inconsistent static reference field");
                    if ((type.kind == Kind::Object || type.kind == Kind::Delegate) && !closed_identity(type.token) &&
                        (module_.type(type.token) != type || lookup(module_.classes, type.token).is_interface))
                        reject("invalid static reference type");
                }
                push({{Kind::StaticReferenceAddress, ins.operand}, Lifetime::External,
                      readonly ? Access::ReadOnly : Access::Writable});
                return;
            }
            if (struct_ref) {
                if ((ins.operand >> 24) != 4) reject("unsupported struct reference field token", 5);
                if (lookup(module_.owners, ins.operand) != field_info.owner)
                    reject("invalid struct reference field owner");
                const auto original = module_.field(ins.operand);
                if (original.is_static || original.type != type || original.read_only != field_info.read_only)
                    reject("inconsistent struct reference field");
                // Unrecognized signatures retain a FieldDef witness. They
                // cannot be spilled in a typed borrow or passed to a callee.
                auto borrow = struct_reference_borrow(ins.operand, type, false);
                if (borrow == Type{}) borrow = {Kind::StructReferenceAddress, ins.operand};
                push({borrow, lifetime, readonly ? Access::ReadOnly : Access::Writable});
                return;
            }
            if (type == Type{Kind::Decimal}) {
                // Keep the FieldDef distinct from a frame address. Only the
                // checked readonly instance comparison can consume this borrow.
                push({{Kind::DecimalAddress, ins.operand}, Lifetime::External, Access::ReadOnly});
                return;
            }
            if ((owner.generic || narrow_static) && is_static && (type == integer || wide)) {
                borrow_static_number(field_info);
                return;
            }
            if (field_info.type == Type{Kind::I32, boolean_address.token}) {
                push({boolean_address, lifetime, readonly ? Access::ReadOnly : Access::Writable});
                return;
            }
            if (!wide && type != integer && type.kind != Kind::Struct) {
                reject("unsupported field address", 5);
            }
            // Constructor privileges apply to direct stores, not to an
            // address that could outlive initialization through a call.
            push({wide ? wide_address(type) : address_of(type), lifetime,
                  readonly ? Access::ReadOnly : Access::Writable});
            // Ordinary Int32 has the implicit ByRef element used for
            // argument, local and array addresses.
            if (wide || native_field) state_.stack.back().address_element = field_info.storage_element;
        } else if (!store) {
            push({type});
            if (struct_ref && type == root_object) state_.stack.back().may_be_boxed = true;
            state_.stack.back().declared_native = native_field;
        }
    }

    void check_return() {
        if (linked_) {
            if (linked_->sync_initializer()) {
                const auto expected = method_.type == "System.IO.Stream+SyncStream" ? 1u : 0u;
                if (state_.initialized_fields != expected) reject("incomplete synchronized stream initialization");
            }
            if (linked_->exception_initializer()) {
                const auto expected = method_.type == "System.Object" ? 0u :
                    method_.type == "System.Exception" && method_.name == ".ctor" ?
                    (method_.parameter_count ? 4u : 3u) : 2u;
                if (state_.initialized_fields != expected) reject("incomplete exception initialization");
            }
            for (size_t i = 0; i < arguments_; ++i) {
                if ((declared_[i].kind == Kind::LinkedU64Address || linked_out_parameter(i)) &&
                    !state_.variables[i].out_written)
                    reject("unassigned linked out parameter");
            }
        } else if (parameters_.out_mask) {
            for (size_t i = 0; i < arguments_; ++i) {
                if (parameters_.output(i) && !state_.variables[i].out_written)
                    reject("unassigned out parameter");
            }
        }
        if (function_.signature.result.kind == Kind::FunctionLocal) {
            compatible_pointer(function_.signature.result, pop().type, il_);
        } else if (function_.signature.result.kind != Kind::Void) {
            const auto declared = function_.signature.result;
            const auto result = take_declared(projected_parameter(declared) ? Type{declared.kind} : declared);
            if (declared == object_field_address &&
                (result.lifetime != Lifetime::External || result.access != Access::Writable))
                reject("escaping frame or readonly address");
            if (linked_ && linked_->stream_snapshot()) {
                if (result.type != Type{Kind::ByteArray} || result.lifetime != Lifetime::Frame ||
                    result.access != Access::Writable || result.origin != 2 || result.slot_address || result.current_this ||
                    (state_.snapshot != SnapshotState::Empty && state_.snapshot != SnapshotState::Copied))
                    reject("unpublished stream snapshot");
            } else if (linked_ && linked_->exposes_buffer()) {
                if (result.type != Type{Kind::ByteArray} || result.lifetime != Lifetime::Frame ||
                    result.access != Access::ReadOnly || result.origin != 1 || result.slot_address || result.current_this)
                    reject("invalid stream buffer publication");
            } else if (linked_ && (result.type.kind == Kind::LinkedU32Span ||
                            result.type == linked_byte_reference || result.type == Type{Kind::LinkedU32Reference})) {
                if (!linked_span_source(result)) reject("escaping nonstatic linked data");
            } else if (result.lifetime == Lifetime::Frame ||
                       (result.access == Access::ReadOnly && !readonly_result(method_, function_.signature, &function_))) {
                reject("escaping frame or readonly address");
            }
        }
        if (!state_.stack.empty() || state_.needs_ctor) {
            reject("invalid return stack or uninitialized this");
        }
    }

    void compare(uint32_t op) {
        const auto rhs = pop();
        const auto lhs = pop();
        const auto right = rhs.type;
        const auto left = lhs.type;
        if (left == Type{Kind::PinPointer} || right == Type{Kind::PinPointer}) {
            if (op == 0xfe03 && left == Type{Kind::PinPointer} && rhs.native && rhs.zero) return;
            if ((op == 0xfe01 || op == 0x2e || op == 0x33 || op == 0x3b || op == 0x40) &&
                (left == right || (lhs.native && lhs.zero) || (rhs.native && rhs.zero))) return;
            reject("unsupported pin pointer comparison", 5);
        }
        if ((integral(left) && left == right) || (floating(left) && floating(right)) ||
            (op == 0xfe01 && left.kind == Kind::TypeHandle && right == left)) {
            return;
        }
        if (reference(left) && reference(right) &&
            (op == 0x2e || op == 0x33 || op == 0x3b || op == 0x40 || op == 0xfe01 || op == 0xfe03)) {
            return;
        }
        // Distinct vector kinds may be compared by identity. This grants
        // no covariance for storing through either array.
        const auto vector = [](Type t) { return LinkedArrayEmpty::supported(t) || typed_reference_vector(t); };
        if (((vector(left) && (vector(right) || right == root_object)) ||
             (vector(right) && left == root_object)) &&
            (op == 0x2e || op == 0x33 || op == 0x3b || op == 0x40 || op == 0xfe01)) return;
        // Comparing closed references by identity does not permit assignment
        // across instantiations or downcasts from IComparer<T> to Comparer<T>.
        if (comparer_slot(left) && comparer_slot(right) &&
            (op == 0x2e || op == 0x33 || op == 0x3b || op == 0x40 || op == 0xfe01)) return;
        if ((exact_reference(left) || exact_reference(right)) &&
            (left == right || left.kind == Kind::Null || right.kind == Kind::Null ||
             (op != 0xfe03 && ((left.kind == Kind::SystemArray &&
                               (right.kind == Kind::SystemArray || right == array || right == root_object ||
                                right.kind == Kind::StructArray)) ||
                              (right.kind == Kind::SystemArray &&
                               (left == array || left == root_object || left.kind == Kind::StructArray)))) ||
             (op != 0xfe03 && ((left == root_object && right.kind == Kind::WeakTarget) ||
                               (right == root_object && left.kind == Kind::WeakTarget))) ||
             (op != 0xfe03 && ((left == root_object && linked_list_reference_type(right)) ||
                               (right == root_object && linked_list_reference_type(left)))) ||
             (op != 0xfe03 && ((left == root_object && (app_domain_reference(right) || record_reference(right) || right == Type{Kind::ObjectArray} || right == Type{Kind::Stopwatch} || right == Type{Kind::RandomValue})) ||
                               (right == root_object && (app_domain_reference(left) || record_reference(left) || left == Type{Kind::ObjectArray} || left == Type{Kind::Stopwatch} || left == Type{Kind::RandomValue})))) ||
             (bit_reference(left) && right == root_object) || (bit_reference(right) && left == root_object) ||
             (left.kind == Kind::AssemblyEnumerable && right.kind == Kind::AssemblyArray && accepts(left, right)) ||
             (right.kind == Kind::AssemblyEnumerable && left.kind == Kind::AssemblyArray && accepts(right, left)) ||
             grouping::accepts(left, right) || grouping::accepts(right, left) ||
             (left.kind == Kind::XmlSettings && right.kind == Kind::XmlSettings &&
              (module_.assignable(left, right) || module_.assignable(right, left))) ||
             (left.kind == Kind::IntEnumerable && left.token >= 5 && left.token <= 7 && accepts(Type{Kind::IntEnumerable}, right)) ||
             (right.kind == Kind::IntEnumerable && right.token >= 5 && right.token <= 7 && accepts(Type{Kind::IntEnumerable}, left)) ||
             (json_tree::valid(left) && json_tree::valid(right) &&
              (module_.assignable(left, right) || module_.assignable(right, left))) ||
             (left.kind == Kind::SyncPrimitive && right.kind == Kind::SyncPrimitive &&
              (sync_primitive::accepts(left.token, right.token) || sync_primitive::accepts(right.token, left.token))) ||
             (left.kind == Kind::IoRecord && right.kind == Kind::IoRecord &&
              (module_.assignable(left, right) || module_.assignable(right, left))) ||
             (claims::valid(left) && claims::valid(right) &&
              (claims::assignable(left, right) || claims::assignable(right, left))) ||
             (left.kind == Kind::TaskValue && right.kind == Kind::TaskValue && (!left.token || !right.token)) ||
             persistent::converts(left.kind, right.kind) || persistent::converts(right.kind, left.kind) ||
             (left == apm_result && right.kind == Kind::TaskValue) ||
             (right == apm_result && left.kind == Kind::TaskValue) ||
             dynamic_assignable(left, right) || dynamic_assignable(right, left) ||
             dynamic_binder_accepts(module_, left, right) || dynamic_binder_accepts(module_, right, left)) &&
            (op == 0x2e || op == 0x33 || op == 0x3b || op == 0x40 || op == 0xfe01 || op == 0xfe03)) {
            return;
        }
        reject("invalid comparison operands");
    }

    void binary(uint32_t op) {
        const auto rhs = pop();
        const auto right = rhs.type;
        const auto value = pop();
        const auto left = value.type;
        if (left.kind == Kind::PinPointer || right.kind == Kind::PinPointer) {
            reject("unsupported pin pointer arithmetic", 5);
        }
        if (op == 0x58 && left == linked_trim_pointer && linked_ && linked_->trim_char_helper()) {
            // conv.i and mul produce a native byte offset. Addition must
            // preserve the original one-element borrow and its bounds.
            if (right != native_width || !rhs.native || value.lifetime != Lifetime::Frame ||
                value.access != Access::ReadOnly || value.slot_address || value.origin != 2)
                reject("invalid Trim character offset");
            push(value);
            return;
        }
        if (left.kind == Kind::StackPtr && (right == integer || rhs.native) && (op == 0x58 || op == 0x59)) {
            push(value);
            return;
        }
        if (op == 0x5f && (left.kind == Kind::StackPtr || right.kind == Kind::StackPtr)) {
            // The result is still a frame borrow. A native-width mask supplies
            // no pointer provenance and is checked again against its actual bits.
            const auto& pointer = left.kind == Kind::StackPtr ? value : rhs;
            const auto& mask = left.kind == Kind::StackPtr ? rhs : value;
            if (pointer.lifetime != Lifetime::Frame ||
                mask.type != Type{sizeof(void*) == 8 ? Kind::I64 : Kind::I32} ||
                !(mask.native || mask.declared_native))
                reject("unsupported frame pointer mask", 5);
            push(pointer);
            return;
        }
        if (native_additive(op) && left == native_width && (value.native || value.declared_native) &&
            right == integer) {
            // The result is a native integer. Arithmetic does not establish
            // pointer provenance or preserve a known zero.
            push({native_width});
            state_.stack.back().declared_native = true;
            return;
        }
        // C# scales native stackalloc lengths and pointer indices with I4
        // element sizes. Plain I8 mixed with I4 remains a width mismatch.
        if ((op == 0x5a || op == 0xd9) && value.native && right == integer) {
            push(value);
            return;
        }
        if (integral(left)) {
            const bool shift = op >= 0x62 && op <= 0x64;
            if (right != (shift ? integer : left)) {
                reject("integer binary operand width mismatch");
            }
            push({left});
            state_.stack.back().declared_native = (value.native || value.declared_native) &&
                                                   (shift || rhs.native || rhs.declared_native);
            return;
        }
        if (!floating(left) || !floating(right) || (op > 0x5b && op != 0x5d)) {
            reject("invalid arithmetic operands");
        }
        push({left == right ? left : Type{Kind::F64}});
    }

    void unary(uint32_t op) {
        const auto operand = pop();
        const auto source = operand.type;
        if (source.kind == Kind::PinPointer) reject("unsupported pin pointer conversion", 5);
        if (!integral(source) && !floating(source)) {
            reject("numeric operand required");
        }
        if (op == 0x65 || op == 0x66 || op == 0xc3) {
            if ((op == 0x66 && !integral(source)) || (op == 0xc3 && !floating(source))) {
                reject("invalid unary operand");
            }
            push({source});
            state_.stack.back().declared_native = operand.native || operand.declared_native;
            return;
        }
        if ((op == 0x76 || (op >= 0x82 && op <= 0x8b)) && !integral(source)) {
            reject("unsigned conversion requires integer input");
        }
        switch (op) {
        case 0x8a: case 0x8b: case 0xd3: case 0xd4: case 0xd5: case 0xe0:
            // Like the executing numeric adapter, resolve to the target width.
            push({{sizeof(void*) == 4 ? Kind::I32 : Kind::I64}});
            state_.stack.back().native = true;
            state_.stack.back().zero = operand.zero && (op == 0xd3 || op == 0xe0);
            break;
        case 0x6a: case 0x6e: case 0x85: case 0x89: case 0xb9: case 0xba:
            push({{Kind::I64}});
            break;
        case 0x6b:
            push({{Kind::F32}});
            break;
        case 0x6c: case 0x76:
            push({{Kind::F64}});
            break;
        default:
            push({integer});
            break;
        }
    }

    bool stack_pointer() const {
        return !state_.stack.empty() && state_.stack.back().type.kind == Kind::StackPtr;
    }

    void memory_address(bool write, bool allow_byref) {
        // A partial block write cannot establish definite assignment for
        // the entire managed slot. Require initialized storage on both sides.
        const auto address = take({allow_byref && !stack_pointer() ? Kind::ByRef : Kind::StackPtr});
        if (write && address.access != Access::Writable) {
            reject("write through readonly memory address");
        }
    }

    void typed_reference(const Instruction& ins) {
        if (ins.op == 0xfe1d) {
            take({Kind::TypedRef});
            push({{Kind::TypeHandle}});
            return;
        }
        const auto type = lookup(plan_.types, ins.operand);
        const bool create = ins.op == 0xc6;
        if (type != integer && (create || (!boxable(type.kind) && type.kind != Kind::I64))) {
            reject("unsupported typed reference target", 5);
        }
        // A mismatching extraction raises InvalidCastException at runtime.
        // On the normal edge keep both the lifetime and write permissions.
        auto value = take({create ? Kind::ByRef : Kind::TypedRef});
        value.type = {create ? Kind::TypedRef : Kind::ByRef};
        push(value);
    }

    Type exception_element() {
        if (!exception_ref_) {
            const auto count = module_.tables.count(1);
            charge(count);
            for (uint32_t rid = 1; rid <= count; ++rid) {
                if (runtime_type(module_, rid, "Exception")) {
                    exception_ref_ = 0x01000000u | rid;
                    break;
                }
            }
            if (!exception_ref_) reject("missing exception element");
        }
        return {Kind::Exception, exception_ref_};
    }

    Type checked_reference_vector(uint32_t token) const {
        lookup(module_.classes, token);
        return local_reference_vector(module_.classes, token);
    }

    void verify_typed_operand(const Instruction& ins, Type type) {
        if (linked_ || ins.il > method_.il_size || method_.il_size - ins.il < 5 ||
            ins.alignment || ins.is_volatile) reject("unsupported typed operand", 5);
        const metadata::ByteReader bytes(module_.image.bytes, {method_.il_offset, method_.il_size});
        size_t at = method_.il_offset + ins.il;
        if (ins.read_only) {
            if (ins.op != 0x8f || method_.il_size - ins.il < 7 ||
                bytes.read8(at) != 0xfe || bytes.read8(at + 1) != 0x1e)
                reject("invalid readonly array instruction");
            at += 2;
        }
        const auto token = bytes.read32(at + 1);
        if (bytes.read8(at) != ins.op) reject("invalid array instruction");
        if ((ins.operand >> 24) == 0xff) {
            if ((token >> 24) != 27 || closed_type(module_, token, function_.method_arguments,
                                                  function_.declaring_arguments) != type)
                reject("incorrect operand specialization");
        } else if (ins.op == 0x8f && type == root_object) {
            if (token != ins.operand || (token >> 24) != 1 || !runtime_type(module_, token & 0xffffffu, "Object"))
                reject("incorrect Object element address");
        } else if (token != ins.operand || (token >> 24) != 2 || module_.type(token) != type) {
            reject("incorrect local reference element");
        }
    }

    void check_value_operand(const Instruction& ins, Type type) {
        if (type.kind == Kind::Struct && imported_static_value::imported_value_type(plan_, type.token)) {
            const auto op = ins.op;
            const bool allowed = op == 0x70 || op == 0x71 || op == 0x74 || op == 0x75 || op == 0x79 ||
                                 op == 0x81 || op == 0x8c || op == 0x8d || op == 0x8f || op == 0xa3 ||
                                 op == 0xa4 || op == 0xa5 || op == 0xfe15 || op == 0xfe1c;
            auto source = ins;
            if (ins.read_only) {
                const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
                const auto at = method_.il_offset + ins.il;
                if (op != 0x8f || ins.il > method_.il_size || method_.il_size - ins.il < 7 ||
                    reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x1e)
                    reject("invalid readonly element prefix");
                source.il += 2;
            }
            if (linked_ || function_.origin || ins.is_volatile || ins.alignment || !allowed ||
                ins.operand != type.token || source_token(source) != type.token)
                reject("invalid imported value operand");
            root_layout(type);
            return;
        }
        if (imported_static_value::projected(type)) {
            if (linked_ || function_.origin || ins.is_volatile || ins.alignment ||
                (ins.op != 0x70 && ins.op != 0x71 && ins.op != 0x81 && ins.op != 0xfe15) ||
                ins.operand != type.token || source_token(ins) != type.token)
                reject("invalid imported value operand");
            root_layout(type);
            return;
        }
        const bool optional = type.kind == Kind::NullableStruct;
        if (!optional && !closed_static_receiver(type)) return;
        const auto op = ins.op;
        // A nullable box contains T. Only unbox T can expose its address.
        const bool boxing = op == 0x8c || op == 0xa5 || (!optional && op == 0x79);
        const bool copy = op == 0x71 || op == 0x81 || op == 0xfe15;
        const bool other = optional ? op == 0x74 || op == 0x75 :
            op == 0x70 || op == 0x8d || op == 0x8f || op == 0xa3 || op == 0xa4 || op == 0xfe1c;
        if (linked_ || (boxing && function_.origin) || (!copy && !boxing && !other))
            reject("unsupported closed value operation", 5);
        auto source = ins;
        if (ins.read_only) {
            const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
            const auto at = method_.il_offset + ins.il;
            if (op != 0x8f || ins.il > method_.il_size || method_.il_size - ins.il < 7 ||
                reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x1e)
                reject("invalid readonly element prefix");
            source.il += 2;
        }
        const auto token = source_token(source);
        if ((token >> 24) != 27 ||
            closed_type(module_, token, function_.method_arguments, function_.declaring_arguments) != type)
            reject("inconsistent closed value operand");
        root_layout(type);
    }

    void memory(const Instruction& ins) {
        const auto op = ins.op;
        if (!linked_ && boxed_address::access(op)) {
            const auto write = boxed_address::store(op);
            const auto count = write ? 2u : 1u;
            if (state_.stack.size() >= count &&
                state_.stack[state_.stack.size() - count].type.kind == Kind::BoxAddress) {
                const auto payload = state_.stack[state_.stack.size() - count].type.token;
                const auto kind = static_cast<Kind>(payload);
                const Type operand = op == 0x71 || op == 0x81 ? lookup(plan_.types, ins.operand) : Type{};
                if (payload > UINT16_MAX || ins.alignment || ins.is_volatile ||
                    !boxed_address::matches(kind, op, operand)) reject("mismatched box access");
                const Type value{boxed_address::stack(kind)};
                if (write) take(value);
                const auto addr = pop();
                if (addr.lifetime != Lifetime::Frame || addr.origin || addr.slot_address ||
                    addr.access != Access::Writable) reject("invalid box lifetime");
                if (!write) push({value});
                return;
            }
        }
        if (!linked_ && ((op >= 0x90 && op <= 0x96) || (op >= 0x9c && op <= 0x9f))) {
            const bool store = op >= 0x9c;
            const size_t depth = store ? 3u : 2u;
            if (state_.stack.size() >= depth) {
                const auto array_type = state_.stack[state_.stack.size() - depth].type;
                if (local_enum_array(array_type)) {
                    const auto* storage = enum_array_storage(module_, array_type.token);
                    if (!storage || array_type.kind != storage->kind) reject("invalid enum array storage");
                    if (!enum_element_opcode(storage->element, op, store))
                        reject(narrow_integer_element(storage->element) ? "wrong narrow enum element opcode"
                                                                       : "wrong wide enum element opcode");
                    const Type value{storage->element >= 10 ? Kind::I64 : Kind::I32};
                    if (store) take(value);
                    take(integer);
                    take(array_type);
                    if (!store) push({value});
                    return;
                }
            }
        }
        Type type = integer;
        if (op == 0x70 || op == 0x71 || op == 0x79 || op == 0x81 || op == 0x8c || op == 0x8d ||
            op == 0x8f || op == 0xa3 || op == 0xa4 || op == 0xa5 || op == 0xfe15) {
            type = lookup(plan_.types, ins.operand);
            if ((op == 0x8d || op == 0x8f || op == 0xa3 || op == 0xa4) && local_enum_array(type)) {
                if (linked_ || (ins.operand >> 24) != 0xff || function_.method_arguments.empty() ||
                    function_.origin || function_.owner_instance || !function_.declaring_arguments.empty() ||
                    ins.is_volatile || ins.alignment || ins.tail || ins.constraint || (ins.read_only && op != 0x8f))
                    reject("unsupported closed enum vector operand", 5);
                const auto token = source_token(ins);
                if ((token >> 24) != 27) reject("missing enum element TypeSpec");
                const auto element = closed_type(module_, token, function_.method_arguments, {});
                const auto* storage = enum_array_storage(module_, type.token);
                if (!storage || type.kind != storage->kind || element.token != type.token ||
                    enum_slot_storage(module_, element) != storage->element)
                    reject("incorrect closed enum vector operand");
                const Type value{element.kind};
                if (op == 0xa4) take(value);
                take(integer);
                if (op != 0x8d) take(type);
                if (op == 0x8f) {
                    push({enum_element_address(storage->element, type.token), Lifetime::Frame,
                          ins.read_only ? Access::ReadOnly : Access::Writable});
                } else if (op != 0xa4) push({op == 0x8d ? type : value});
                return;
            }
            if (!linked_ && !function_.method_arguments.empty() && (ins.operand >> 24) == 0xff &&
                (op == 0x71 || op == 0x81 || op == 0xfe15)) {
                const auto depth = op == 0x81 ? 2u : 1u;
                if (state_.stack.size() >= depth) {
                    const auto address = state_.stack[state_.stack.size() - depth].type;
                    if (const auto* shape = enum_array_storage(module_, address.token);
                        shape && address == enum_element_address(shape->element, address.token)) {
                        const auto token = source_token(ins);
                        if ((token >> 24) != 27 || ins.is_volatile || ins.alignment || ins.tail ||
                            ins.constraint || ins.read_only) reject("invalid enum element memory operand");
                        const auto argument = closed_type(module_, token, function_.method_arguments, {});
                        const auto scalar = enum_scalar_storage(shape->element);
                        if (argument.token != address.token || enum_slot_storage(module_, argument) != shape->element ||
                            type != (op == 0xfe15 ? scalar : closed_box_operand(scalar)))
                            reject("incorrect closed enum element identity");
                        if (op == 0x81) take({scalar.kind});
                        const auto ref = take(address, op != 0x71);
                        if (ref.lifetime != Lifetime::Frame || ref.origin || ref.access == Access::Direct ||
                            (op != 0x71 && ref.access != Access::Writable))
                            reject("invalid closed enum element address");
                        if (op == 0x71) push({{scalar.kind}});
                        return;
                    }
                }
            }
            if (type.kind == Kind::SymbolValue) {
                if ((ins.operand >> 24) != 1 || symbols::projected(module_, ins.operand & 0xffffffu) != type)
                    reject("invalid blob operand");
                if (op != 0xfe15) reject("unsupported blob storage operation", 5);
            }
            if (type.kind == Kind::MetadataValue) {
                if ((ins.operand >> 24) != 1 ||
                    metadata_handle::projected(module_, ins.operand & 0xffffffu) != type)
                    reject("invalid metadata handle token");
                if (op != 0xfe15 && op != 0x8c && op != 0xa5)
                    reject("unsupported metadata handle storage operation", 5);
            }
            if (type.kind == Kind::IsaValue) {
                if (op != 0xfe15) reject("unsupported ISA storage operation", 5);
                if (isa_operand_type(module_, ins.operand) != type) reject("inconsistent ISA type token");
            }
            if (type.kind == Kind::Struct && (ins.operand >> 24) == 2 && ins.operand != type.token) {
                reject("inconsistent struct type token");
            }
            check_value_operand(ins, type);
            if (type.kind == Kind::NullableStruct) {
                if (op == 0x8c) {
                    take(type);
                    push({{Kind::BoxedStruct, type.token}});
                } else if (op == 0xa5) {
                    take(root_object);
                    push({type});
                } else {
                    if (op == 0x81) take(type);
                    value_receiver(type, op != 0x71);
                    if (op == 0x71) push({type});
                }
                return;
            }
            if (!linked_ && (type.kind == Kind::ClosedPair ||
                             (type.kind == Kind::IntPair && (op == 0x8c || op == 0xa5 || op == 0x71 || op == 0x81)))) {
                if (type.kind == Kind::ClosedPair) {
                    check_declared_type(type);
                    root_layout(type);
                }
                if (op == 0x8c) {
                    take(type);
                    push({root_object});
                    return;
                }
                if (op == 0xa5) {
                    take(root_object);
                    push({type});
                    return;
                }
                if (op == 0x71 || op == 0x81 || op == 0xfe15) {
                    if (op == 0x81) take(type);
                    const auto addr = take(value_address(type), op != 0x71);
                    if (addr.lifetime == Lifetime::None || (op != 0x71 && addr.access != Access::Writable))
                        reject("invalid KeyValuePair memory address");
                    if (op == 0x71) push({type});
                    else assign_pointee(addr, type);
                    return;
                }
            }
            if (!linked_ && !function_.method_arguments.empty() && (ins.operand >> 24) == 0xff &&
                (op == 0x71 || op == 0x81 || op == 0xfe15) && closed_integer_borrow(type) != Type{}) {
                if (ins.is_volatile || ins.alignment || ins.tail || ins.constraint || ins.read_only)
                    reject("unsupported closed integer prefix", 5);
                const auto original = source_token(ins);
                if ((original >> 24) != 27) reject("missing integer TypeSpec");
                auto argument = closed_type(module_, original, function_.method_arguments,
                                            function_.declaring_arguments);
                if (const auto tag = enum_slot_storage(module_, argument)) argument = enum_scalar_storage(tag);
                const auto pointer = closed_integer_borrow(argument);
                if (pointer == Type{} || pointer != closed_integer_borrow(type) ||
                    (op == 0xfe15 ? argument : closed_box_operand(argument)) != type)
                    reject("incorrect closed integer operand");
                const Type value{argument.kind};
                if (op == 0x81) take(value);
                const auto address = take_declared(pointer, op != 0x71);
                if (address.integer_variable && !integer_receiver(address.integer_variable, original))
                    reject("incorrect closed integer variable");
                if (address.lifetime == Lifetime::None || address.access == Access::Direct ||
                    (op != 0x71 && address.access != Access::Writable)) reject("invalid closed integer borrow");
                if (op == 0x71) {
                    push({value});
                    state_.stack.back().declared_native = native_tag(pointer.token);
                } else assign_pointee(address, value);
                return;
            }
            // Roslyn may initialize a generic temporary and load a copy
            // before a constrained call with side effects in its arguments.
            // Only ldobj uses a box tag in the plan.
            if (!linked_ && function_.method_arguments.empty() && !function_.declaring_arguments.empty() &&
                generic_integer_operand(ins)) {
                const auto token = source_token(ins);
                if (token >> 24 != 27 || ins.alignment || ins.is_volatile || ins.read_only)
                    reject("invalid generic integer operand");
                const auto closed = closed_type(module_, token, function_.method_arguments,
                                                function_.declaring_arguments);
                if (type != (op == 0x71 ? closed_box_operand(closed) : closed))
                    reject("inconsistent generic integer operand");
                const auto pointer = closed.kind == Kind::I64 ? Type{Kind::NativeAddress} : Type{Kind::ByRef, 9};
                const auto address = take(pointer, op == 0xfe15);
                if (!address.slot_address || !integer_receiver(address.integer_variable, token))
                    reject("invalid generic integer address");
                if (op == 0x71) push({{closed.kind}});
                else {
                    if (address.access != Access::Writable) reject("readonly generic integer address");
                    assign_pointee(address, {closed.kind});
                }
                return;
            }
            if (!linked_ && (op == 0x71 || op == 0x81 || op == 0xfe15) &&
                (type == Type{Kind::Decimal} || type == Type{Kind::TimeSpan} || type == Type{Kind::RangeValue}) &&
                state_.stack.size() > (op == 0x81 ? 1u : 0u) &&
                state_.stack[state_.stack.size() - (op == 0x81 ? 2 : 1)].type.kind == Kind::SpanElementAddress) {
                if (ins.is_volatile || ins.alignment || ins.operand >> 24 != 1 || module_.type(ins.operand) != type)
                    reject("invalid span value type token");
                if (op == 0x81) take(type);
                const auto ref = take(span_element_address(type.kind));
                if (ref.lifetime != Lifetime::Frame || ref.origin || (op != 0x71 && ref.access != Access::Writable))
                    reject("invalid span value address");
                if (op == 0x71) push({type});
                return;
            }
            if (op == 0x71 && type == Type{Kind::Decimal}) {
                if (linked_ || ins.is_volatile || ins.alignment || (ins.operand >> 24) != 1 ||
                    !runtime_type(module_, ins.operand & 0xffffffu, "Decimal"))
                    reject("unsupported Decimal load operand", 5);
                const auto source = pop();
                if (!decimal_slot(source, state_) && !decimal_borrow(source))
                    reject("invalid Decimal copy source");
                // ldobj produces an independent value, with no address permissions.
                push({type});
                return;
            }
            if (!linked_ && (op == 0x71 || op == 0x81 ||
                             (op == 0xfe15 && (state_.stack.empty() || !state_.stack.back().origin))) &&
                nullable_integer_array(type) != Type{}) {
                if (ins.is_volatile || ins.alignment || ins.read_only || ins.operand >> 24 != 27 ||
                    source_token(ins) != ins.operand || module_.type(ins.operand) != type)
                    reject("invalid nullable integer memory operand");
                if (op == 0x81) take(type);
                value_receiver(type, op != 0x71, true);
                if (op == 0x71) push({type});
                return;
            }
            if (!linked_ && (op == 0x71 || op == 0x81) && nullable_local_alias(value_address(type))) {
                if ((ins.operand >> 24) != 0x1b || module_.type(ins.operand) != type)
                    reject("invalid nullable memory operand");
                if (op == 0x81) take(type);
                value_receiver(type, op == 0x81);
                if (op == 0x71) push({type});
                return;
            }
            // A readonly receiver can require a defensive copy before slicing.
            // Copy the descriptor, retaining the original backing lifetime.
            if (op == 0x71 && char_span(type) && (ins.operand >> 24) == 0x1b) {
                if (module_.type(ins.operand) != type) reject("invalid character span operand");
                push({type, span_receiver(type, false)});
                return;
            }
            if (op == 0x71 && !state_.stack.empty() &&
                ((type == Type{Kind::GenerationRecord} && state_.stack.back().type == Type{Kind::GenerationItem}) ||
                 (type == Type{Kind::TimeSpan} && state_.stack.back().type == Type{Kind::PauseItem}))) {
                if (pop().access != Access::ReadOnly) reject("invalid GC statistics element");
                push({type});
                return;
            }
            if (op == 0xfe15 && !state_.stack.empty() &&
                state_.stack.back().type.kind == Kind::StructReferenceAddress) {
                const auto slot = pop(Use::ClearReference);
                if (slot.access != Access::Writable || reference_pointee(slot.type) != type) {
                    reject("invalid struct reference field initialization");
                }
                return;
            }
            if (op == 0xfe15 && (type.kind == Kind::String ||
                (!state_.stack.empty() && state_.stack.back().type.kind == Kind::ReferenceAddress))) {
                const auto slot = pop(Use::ClearReference);
                if (slot.type.kind != Kind::ReferenceAddress || slot.access != Access::Writable ||
                    !slot.origin || slot.origin > declared_.size() || declared_[slot.origin - 1] != type) {
                    reject("invalid reference initialization");
                }
                if (closed_vector(type) || (type.kind == Kind::Object && closed_identity(type.token))) {
                    const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
                    const size_t at = method_.il_offset + ins.il;
                    if (linked_ || (ins.operand >> 24) != 0xff || ins.il > method_.il_size ||
                        method_.il_size - ins.il < 6 || reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x15)
                        reject("invalid closed reference initialization");
                    const auto source = reader.read32(at + 2);
                    if ((source >> 24) != 27 ||
                        closed_type(module_, source, function_.method_arguments, function_.declaring_arguments) != type)
                        reject("incorrect closed initobj projection");
                }
                state_.variables[slot.origin - 1] = {type};
                return;
            }
            if (op == 0xfe15 && type.kind == Kind::AsyncMachine) {
                reject("cannot replace async machine", 5);
            }
            if (op == 0xfe15 && slot_value(type)) {
                value_receiver(type, true);
                return;
            }
            if (op == 0xfe15 && span(type)) {
                span_receiver(type, true);
                return;
            }
            if ((ins.operand >> 24) == 0xff && !linked_ && LinkedArrayEmpty::scope(function_) &&
                (op == 0x8d || op == 0x8f || op == 0xa3 || op == 0xa4) &&
                ((type.kind == Kind::I32 && type.token && type.token < 10) ||
                 type == Type{Kind::I64} || type == Type{Kind::I64, 11} || type == Type{Kind::F64})) {
                // The CLI argument still distinguishes signedness and width.
                // Check it before reducing an array load to its stack kind.
                const auto element = closed_box_operand(type);
                for (const auto& shape : LinkedArrayEmpty::forms) {
                    if (element != Type{shape.element}) continue;
                    verify_typed_operand(ins, type);
                    const Type value{type.kind};
                    if (op == 0xa4) take(value);
                    take(integer);
                    if (op != 0x8d) take({shape.vector});
                    if (op == 0x8d) push({{shape.vector}});
                    else if (op == 0xa3) push({value});
                    else if (op == 0x8f) {
                        const auto access = ins.read_only ? Access::ReadOnly : Access::Writable;
                        if (element.kind == Kind::Character)
                            push({{Kind::CharAddress}, Lifetime::External, access});
                        else if (element.kind == Kind::U8)
                            push({{Kind::ByteAddress}, Lifetime::External, access});
                        else if (element.kind == Kind::U32)
                            push({linked_u4_address, Lifetime::Frame, access});
                        else if (value == integer)
                            push({{Kind::NarrowElementAddress, shape.tag()}, Lifetime::Frame, access});
                        else {
                            push({{Kind::NativeAddress, shape.tag()}, Lifetime::Frame, access});
                            state_.stack.back().array_u64 = element.kind == Kind::U64;
                        }
                    }
                    return;
                }
            }
            if (op == 0x8d && type.kind == Kind::TypeHandle) {
                const auto vector = closed_reference_vector(module_, type);
                if (vector == Type{} || linked_) reject("invalid closed array element", 5);
                if ((ins.operand >> 24) == 0xff) {
                    // One newarr TypeSpec can be shared by several method
                    // specializations. Verify this site against its own scopes.
                    const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
                    const size_t at = method_.il_offset + ins.il;
                    const auto source = reader.read32(at + 1);
                    if (reader.read8(at) != op || (source >> 24) != 27 ||
                        closed_type(module_, source, function_.method_arguments, function_.declaring_arguments) !=
                            Type{Kind::Object, type.token})
                        reject("incorrect closed newarr projection");
                } else if (array_type_spec(module_, ins.operand) != type) {
                    reject("invalid closed array element", 5);
                }
                take(integer);
                push({vector});
                return;
            }
            if (op == 0x8d && (ins.operand >> 24) == 0xff && !type.token) {
                const auto token = source_token(ins);
                if ((token >> 24) == 2) {
                    const auto* storage = enum_array_storage(module_, token);
                    if (linked_ || !storage || type != Type{storage->element_kind})
                        reject("invalid enum array allocation");
                    take(integer);
                    push({{storage->kind, token}});
                    return;
                }
            }
            if (op == 0x8d && type.kind != Kind::Struct && type != integer) {
                if ((ins.operand >> 24) == 0xff && (type == root_object || type == text))
                    verify_typed_operand(ins, type);
                take(integer);
                if (type == Type{Kind::I8}) push({{Kind::I8Array}});
                else if (type == Type{Kind::U32}) push({{Kind::U32Array}});
                else if (type == Type{Kind::U8}) push({{Kind::ByteArray}});
                else if (type == Type{Kind::I16}) push({{Kind::I16Array}});
                else if (type == Type{Kind::U16}) push({{Kind::U16Array}});
                else if (type == Type{Kind::Boolean}) push({{Kind::BooleanArray}});
                else if (type == Type{Kind::I64}) push({{Kind::LongArray}});
                else if (type == Type{Kind::U64}) push({{Kind::ULongArray}});
                else if (type == Type{Kind::F32}) push({{Kind::SingleArray}});
                else if (type == Type{Kind::F64}) push({{Kind::DoubleArray}});
                else if (type == Type{Kind::UnicodeRange}) push({{Kind::UnicodeRangeArray}});
                else if (type == Type{Kind::RangeValue}) push({{Kind::RangeArray}});
                else if (annotations::rule(module_, type) == annotations::Rule::Base)
                    push({{Kind::ValidationRules, type.token}});
                else if (type == access_model::identity) push({{Kind::IdentityArray}});
                else if (cert_data::can_array(type)) push({{Kind::CertificateArray, type.token}});
                else if (type == Type{Kind::IntPair}) push({{Kind::IntPairArray}});
                else if (const auto optional = nullable_integer_array(type); optional != Type{})
                    push({optional});
                else if (type == Type{Kind::Decimal}) push({{Kind::DecimalArray}});
                else if (type == Type{Kind::TimeSpan}) push({{Kind::TimeSpanArray}});
                else if (dynamic_array(type) != Type{}) push({dynamic_array(type)});
                else if (type == Type{Kind::Character}) push({{Kind::CharArray}});
                else if (type == root_object) push({{Kind::ObjectArray}});
                else if (type.kind == Kind::WeakTarget) {
                    const auto vector = root_bind::wrapper_vector(type);
                    const auto token = source_token(ins);
                    const auto original = (token >> 24) == 1 ? module_.type(token) :
                        (token >> 24) == 0x1b ? closed_type(module_, token, function_.method_arguments,
                                                            function_.declaring_arguments) : Type{};
                    if (linked_ || vector == Type{} || type != original) reject("invalid weak array element");
                    push({vector});
                }
                else if (type.kind == Kind::Object && (type.token >> 24) == 1) {
                    uint32_t definition = 0;
                    const auto* source = plan_.dependencies
                        ? plan_.dependencies->instance_class(module_, type.token, definition) : nullptr;
                    if (linked_ || !source || !bindings_ || source_token(ins) != type.token ||
                        ins.operand != type.token || bindings_->project(source->image, definition) != type.token ||
                        !static_class_graph::supported(lookup(source->classes, definition)))
                        reject("invalid imported reference array element");
                    push({imported_vector(type.token)});
                }
                else if (type.kind == Kind::Object && (type.token >> 24) == 2) {
                    const auto vector = checked_reference_vector(type.token);
                    if (vector == Type{}) reject("unsupported local reference array", 5);
                    verify_typed_operand(ins, type);
                    push({vector});
                }
                else if (type == text) push({{Kind::StringArray}});
                else if (type == member_query::type && !linked_ && (ins.operand >> 24) == 1 &&
                         runtime_type(module_, ins.operand & 0xffffffu, "Type"))
                    push({member_query::array(member_query::type)});
                else if (type == Type{Kind::Delegate}) push({delegate_array});
                else if (type == member_query::type) {
                    const auto token = source_token(ins);
                    if (linked_ || token != ins.operand || token >> 24 != 1 ||
                        !bcl::net10::is_runtime_ref(module_.tables, token & 0xffffffu,
                                                    module_.image.bytes, "System", "Type"))
                        reject("invalid reflected type array element");
                    push({member_query::array(type)});
                }
                else if (type == Type{Kind::FieldInfo}) push({{Kind::FieldInfoArray}});
                else if (type == Type{Kind::TaskValue, 1}) push({{Kind::TaskArray}});
                else if (type == Type{Kind::ZoneRule}) push({{Kind::ZoneRuleArray}});
                else if (type == Type{Kind::TaskValue}) push({{Kind::TaskArray, 1}});
                else if (type == Type{Kind::SyncPrimitive, sync_primitive::Handle}) push({{Kind::SyncArray}});
                else if (base_exception(type)) push({{Kind::ExceptionArray}});
                else if (enum_value(type)) push({{Kind::Array, type.token}});
                else reject("unsupported array element", 5);
                return;
            }
            if (op == 0x8c && (ins.operand >> 24) == 0xff && (type == text || type.kind == Kind::Object)) {
                // box !n / !!n does not copy a reference. Preserve its exact
                // stack type, provenance and root representation across box.
                verify_typed_operand(ins, type);
                push(take(type));
                return;
            }
            if ((op == 0x8f || op == 0xa3 || op == 0xa4) && (type == text || type.kind == Kind::Object)) {
                verify_typed_operand(ins, type);
                Type vector;
                if (type == text) vector = {Kind::StringArray};
                else if (type == root_object) vector = {Kind::ObjectArray};
                else if ((type.token >> 24) == 2)
                    vector = checked_reference_vector(type.token);
                else vector = closed_reference_vector(module_, {Kind::TypeHandle, type.token});
                if (vector == Type{}) reject("unsupported reference array operand", 5);
                if (op == 0xa4) {
                    const auto item = take(type).type;
                    if (type == root_object && item.kind != Kind::Object && item != text &&
                        item != array && item.kind != Kind::Null) reject("unsupported Object element", 5);
                }
                take(integer);
                take(vector);
                if (op == 0xa3) push({type});
                if (op == 0x8f) {
                    if (type == text) {
                        if (!ins.read_only) reject("unsupported writable string array address", 5);
                        push({{Kind::ReadOnlyStringAddress}, Lifetime::External, Access::ReadOnly});
                    } else {
                        // The byref is invariant even through a covariant
                        // view. Check the actual allocation before a write.
                        push({{Kind::StructReferenceAddress, type.token}, Lifetime::External,
                              ins.read_only ? Access::ReadOnly : Access::Writable});
                    }
                }
                return;
            }
            if (const auto optional = nullable_integer_array(type);
                optional != Type{} && (op == 0x8f || op == 0xa3 || op == 0xa4)) {
                if (op == 0x8f) {
                    if (linked_ || function_.origin || ins.is_volatile || ins.alignment || ins.read_only ||
                        ins.operand >> 24 != 27 || source_token(ins) != ins.operand || module_.type(ins.operand) != type)
                        reject("invalid nullable integer element address");
                }
                if (op == 0xa4) take(type);
                take(integer);
                take(optional);
                if (op == 0x8f) push({value_address(type), Lifetime::Frame, Access::Writable});
                if (op == 0xa3) push({type});
                return;
            }
            if (type == Type{Kind::IntPair} && (op == 0xa3 || op == 0xa4 || op == 0x8f)) {
                if (op == 0xa4) take(type);
                take(integer);
                take({Kind::IntPairArray});
                if (op == 0x8f) push({{Kind::IntPairAddress}, Lifetime::External, Access::ReadOnly});
                else if (op == 0xa3) push({type});
                return;
            }
            if ((op == 0x8f || op == 0xa3 || op == 0xa4) && type == Type{Kind::Decimal}) {
                if (op == 0xa4) take(type);
                take(integer);
                take({Kind::DecimalArray});
                if (op == 0x8f)
                    push({{Kind::DecimalAddress, decimal_element_borrow}, Lifetime::External, Access::ReadOnly});
                if (op == 0xa3) push({type});
                return;
            }
            if ((op == 0x8f || op == 0xa3 || op == 0xa4) && type == Type{Kind::TimeSpan}) {
                if (op == 0xa4) take(type);
                take(integer);
                take({Kind::TimeSpanArray});
                if (op == 0x8f) push({{Kind::TimeSpanAddress}, Lifetime::External, Access::ReadOnly});
                if (op == 0xa3) push({type});
                return;
            }
            if ((op == 0xa3 || op == 0xa4) && type == Type{Kind::RangeValue}) {
                if (op == 0xa4) take(type);
                take(integer);
                take({Kind::RangeArray});
                if (op == 0xa3) push({type});
                return;
            }
            if ((op == 0x8f || op == 0xa3 || op == 0xa4) && type == Type{Kind::F32}) {
                if (op == 0xa4) take(type);
                take(integer);
                take({Kind::SingleArray});
                if (op == 0xa3) push({type});
                if (op == 0x8f) {
                    push({{Kind::SingleAddress}, Lifetime::External,
                          ins.read_only ? Access::ReadOnly : Access::Writable});
                    state_.stack.back().address_element = 12;
                }
                return;
            }
            if (op == 0x8f && type == Type{Kind::F64}) {
                take(integer);
                take({Kind::DoubleArray});
                push({wide_address(type), Lifetime::Frame, ins.read_only ? Access::ReadOnly : Access::Writable});
                state_.stack.back().address_element = 13;
                return;
            }
            if (op == 0x8f && (type == Type{Kind::I64} || type == Type{Kind::U64})) {
                const bool sign = type.kind == Kind::I64;
                const auto tag = sign ? metadata::ElementType::I8 : metadata::ElementType::U8;
                take(integer);
                take({sign ? Kind::LongArray : Kind::ULongArray});
                // Borrow only for this activation and its callees. In
                // particular the address must not leave through a ref return.
                push({{Kind::NativeAddress, static_cast<uint8_t>(tag)},
                      Lifetime::Frame, ins.read_only ? Access::ReadOnly : Access::Writable});
                state_.stack.back().array_u64 = !sign;
                return;
            }
            if (op == 0x8f && type == Type{Kind::U8}) {
                take(integer);
                take({Kind::ByteArray});
                push({{Kind::ByteAddress}, Lifetime::External,
                      ins.read_only ? Access::ReadOnly : Access::Writable});
                return;
            }
            if (op == 0x8f && type == Type{Kind::Character}) {
                take(integer);
                take({Kind::CharArray});
                push({{Kind::CharAddress}, Lifetime::External,
                      ins.read_only ? Access::ReadOnly : Access::Writable});
                return;
            }
            if (op == 0x8c && (type == Type{Kind::IndexValue} || type == Type{Kind::RangeValue})) {
                take(type);
                push({{Kind::BoxedInterval}});
                return;
            }
            if (op == 0x8c && type.kind == Kind::ValueTuple && type.token <= 21) {
                take(type);
                push({{Kind::ITuple}});
                return;
            }
            if (op == 0x8c && type == Type{Kind::OSPlatform}) {
                take(type);
                push({{Kind::BoxedOSPlatform}});
                return;
            }
            if (op == 0xa5 && type == Type{Kind::Decimal}) {
                if (!state_.stack.empty() && state_.stack.back().type == Type{Kind::BoxedDecimal}) pop();
                else take(root_object);
                push({type});
                return;
            }
            if (op == 0x8c && type == Type{Kind::Decimal}) {
                take(type);
                push({{Kind::BoxedDecimal}});
                return;
            }
            if ((op == 0x8c || op == 0xa5) && type == Type{Kind::LegacyEntry}) {
                take(op == 0x8c ? type : root_object);
                push({op == 0x8c ? root_object : type});
                return;
            }
            if (!linked_ && op == 0x79 && boxed_address::supports(type)) {
                take(root_object);
                push({boxed_address::address(type), Lifetime::Frame, Access::Writable});
                return;
            }
            if (op == 0x79 && type.kind == Kind::InteropValue) {
                take(root_object);
                push({{Kind::InteropPartAddress, type.token}, Lifetime::Frame, Access::ReadOnly});
                return;
            }
            if (op == 0x79 && type.kind == Kind::GeometryValue) {
                take(root_object);
                push({value_address(type), Lifetime::Frame, Access::ReadOnly});
                state_.stack.back().slot_address = true;
                return;
            }
            if (!linked_ && op == 0x8c && ins.operand >> 24 == 1 && !type.token &&
                source_token(ins) == ins.operand) {
                for (const auto& primitive : linked_convertible::types) {
                    if (type.kind != primitive.box ||
                        !runtime_type(module_, ins.operand & 0xffffffu, primitive.type.substr(7)))
                        continue;
                    linked_operand(ins, 0x8c);
                    take({boxed_address::stack(type.kind)});
                    push({root_object});
                    state_.stack.back().box_sources = primitive.bit();
                    return;
                }
            }
            if ((op == 0x8c || op == 0xa5) && enum_box_operand(ins, type)) {
                const Type stack_type = type.kind == Kind::NullableNumeric ? type :
                                        Type{boxed_address::stack(type.kind)};
                take(op == 0x8c ? stack_type : root_object);
                push({op == 0x8c ? root_object : stack_type});
                if (op == 0x8c && type.kind != Kind::NullableNumeric)
                    state_.stack.back().boxed_enum = type.token;
                return;
            }
            if ((op == 0x8c || op == 0xa5) && wide_box(type)) {
                const Type stack_type{wide_box_stack(type.kind)};
                take(op == 0x8c ? stack_type : root_object);
                push({op == 0x8c ? root_object : stack_type});
                return;
            }
            if ((op == 0x8c || op == 0xa5) && type == utf8_text::standard) {
                take(op == 0x8c ? type : root_object);
                push({op == 0x8c ? root_object : type});
                return;
            }
            if ((op == 0x8c || op == 0xa5) &&
                (type.kind == Kind::MetadataValue ||
                 type == Type{Kind::NullableInt} || numeric_query::nullable_box(type) != Type{} ||
                 type == Type{Kind::Segment} || type == Type{Kind::ByteSegment} || type == Type{Kind::StringSegment} ||
                 type == Type{Kind::Rune} ||
                 type == complex_number::value_type ||
                 type == Type{Kind::BitVector} || type == Type{Kind::BitSection} ||
                 type == Type{Kind::GCHandle} ||
                 (type.kind == Kind::TraceValue && type != trace_value::options) ||
                 type == wide_members::value(true) || type == wide_members::value(false) ||
                 total_order::valid(type) ||
                 type == Type{Kind::HalfBits} ||
                 type == big_integer::value_type ||
                 type.kind == Kind::GeometryValue || type == Type{Kind::ColorValue} ||
                 type.kind == Kind::InteropValue ||
                 type == Type{Kind::TimeSpan} || type == Type{Kind::DateTime} || type == Type{Kind::GuidValue} ||
                 type == Type{Kind::ZoneTransition} ||
                 type == Type{Kind::DateTimeOffset} || type == Type{Kind::DateOnly} || type == Type{Kind::TimeOnly})) {
                take(op == 0x8c ? type : root_object);
                push({op == 0x8c ? root_object : type});
                if (op == 0x8c && type.kind == Kind::GeometryValue) state_.stack.back().boxed_geometry = true;
                if (!linked_ && op == 0x8c && type == Type{Kind::Rune} && ins.operand >> 24 == 1 &&
                    source_token(ins) == ins.operand && runtime_type(module_, ins.operand & 0xffffffu, "Rune", "System.Text")) {
                    linked_operand(ins, 0x8c);
                    state_.stack.back().box_sources = Slot::rune_box;
                }
                return;
            }
            if (op == 0x8c && projected_owner_ && imported_reference_body(function_)) {
                const auto token = source_token(ins);
                if (linked_ || function_.origin || !bindings_ || (ins.operand >> 24) != 0xe4 ||
                    type != function_.method_arguments.front() || token >> 24 != 27 ||
                    !bindings_->project(module_.image, type.token) ||
                    ins.alignment || ins.is_volatile || ins.tail || ins.constraint || ins.read_only)
                    reject("invalid imported class box");
                const auto spec = metadata::read_type_spec(module_.pe, module_.tables, token, {0, 1});
                if (spec.type.kind != metadata::ElementType::MethodVar || spec.type.variable)
                    reject("incorrect imported class variable");
                push(take(type));
                return;
            }
            if (op == 0x8c && projected_owner_ && function_.signature.instance && !function_.method_arguments.empty()) {
                const auto token = source_token(ins);
                if (linked_ || function_.origin || !bindings_ || (ins.operand >> 24) != 0xe4 ||
                    token >> 24 != 27 || (type != Type{Kind::String} && type != Type{Kind::Object}) ||
                    ins.alignment || ins.is_volatile || ins.tail || ins.constraint || ins.read_only)
                    reject("invalid imported generic box");
                const auto spec = metadata::read_type_spec(module_.pe, module_.tables, token,
                    {static_cast<uint32_t>(function_.declaring_arguments.size()),
                     static_cast<uint32_t>(function_.method_arguments.size())});
                if (spec.type.kind != metadata::ElementType::MethodVar ||
                    spec.type.variable >= function_.method_arguments.size() ||
                    function_.method_arguments[spec.type.variable] != type)
                    reject("incorrect imported generic box variable");
                push(take(type));
                return;
            }
            // Roslyn emits box !T or !!T before callvirt even when a class
            // constraint rules out value types. Rebind the original TypeSpec
            // in this closure and keep the verified reference, including null.
            if (op == 0x8c && (type == Type{Kind::String} || type == Type{Kind::Object} ||
                (type.kind == Kind::Object && ((type.token >> 24) == 2 || (type.token >> 24) == 1)))) {
                if (linked_ || function_.origin || (ins.operand >> 24) != 0xff ||
                    ins.alignment || ins.is_volatile || ins.tail || ins.constraint || ins.read_only)
                    reject("unsupported reference box operand", 5);
                const auto token = source_token(ins);
                if ((token >> 24) != 27 ||
                    closed_type(module_, token, function_.method_arguments, function_.declaring_arguments) != type)
                    reject("incorrect reference box specialization");
                if ((type.token >> 24) == 1) {
                    // A TypeRef from an array-only import cannot authorize
                    // instance dispatch. Require the canonical class projection.
                    uint32_t definition = 0;
                    const auto* source = plan_.dependencies
                        ? plan_.dependencies->instance_class(module_, type.token, definition) : nullptr;
                    if (!source || !bindings_ || bindings_->project(source->image, definition) != type.token ||
                        module_.type(type.token) != type)
                        reject("invalid imported reference box");
                }
                push(take(type));
                return;
            }
            if (op == 0x8c && enum_value(type) && type.token == ins.operand) {
                take(integer);
                push({root_object});
                state_.stack.back().boxed_enum = type.token;
                return;
            }
            if ((op == 0x8c || op == 0xa5) && boxable(type.kind)) {
                type = integer;
            }
            if (type != integer && type.kind != Kind::Struct) {
                reject("unsupported memory operand type", 5);
            }
        }
        if ((op >= 0x46 && op <= 0x49) || op == 0x52 || op == 0x53) {
            const bool store = op >= 0x52;
            const auto depth = store ? 2u : 1u;
            const auto pointer = state_.stack.size() >= depth ? state_.stack[state_.stack.size() - depth].type : Type{};
            if (narrow_integer_reference(pointer)) {
                if (store) take(integer);
                const auto address = take(pointer, store);
                if (!narrow_integer_access(pointer.token, op) || address.lifetime == Lifetime::None ||
                    (store && address.access != Access::Writable))
                    reject("invalid narrow integer address");
                if (store) assign_pointee(address, integer);
                else push({integer});
                return;
            }
            if (pointer.kind == Kind::NarrowElementAddress) {
                if (store) take(integer);
                const auto address = pop();
                if (!narrow_access(address.type.token, op) || address.lifetime != Lifetime::Frame ||
                    address.origin || (store && address.access != Access::Writable))
                    reject("invalid narrow element access");
                if (!store) push({integer});
                return;
            }
        }
        switch (op) {
        case 0x70:
            take(address_of(type));
            assign_address(type);
            break;
        case 0xfe17: case 0xfe18:
            if (!integral(pop().type)) {
                reject("invalid block length");
            }
            if (op == 0xfe17) {
                memory_address(false, true);
            } else {
                take(integer);
            }
            memory_address(true, true);
            break;
        case 0x50: {
            const auto address = pop();
            if (address.type.kind == Kind::StaticReferenceAddress) {
                push({lookup(plan_.fields, address.type.token).type});
                break;
            }
            if (address.type.kind == Kind::StructReferenceAddress) {
                if (address.out_argument && !state_.variables.at(address.out_argument - 1).out_written)
                    reject("read from unassigned out parameter");
                const auto field_type = reference_pointee(address.type);
                push({field_type});
                if (field_type == root_object) state_.stack.back().may_be_boxed = true;
                break;
            }
            if (address.type.kind == Kind::TaskElementAddress && address.type.token <= 1) {
                push({{Kind::TaskValue, address.type.token ? 0u : 1u}});
                break;
            }
            if (writable_reference_element(address.type)) {
                if (address.access == Access::Direct) {
                    reject("ldind.ref requires a span element address");
                }
                push({address.type.kind == Kind::ObjectElementAddress ? root_object : text});
                if (address.type.kind == Kind::ObjectElementAddress) state_.stack.back().may_be_boxed = true;
                break;
            }
            if (!readonly_element(address.type) || address.access != Access::ReadOnly) {
                reject("ldind.ref requires a readonly span element");
            }
            push({address.type.kind == Kind::ReadOnlyObjectAddress ? root_object : text});
            break;
        }
        case 0x51: {
            if (state_.stack.size() < 2) reject("missing task element operands");
            const auto element = state_.stack[state_.stack.size() - 2].type;
            if (writable_reference_element(element)) {
                const Type pointee = element.kind == Kind::ObjectElementAddress ? root_object : text;
                const auto value = take(pointee);
                if (value.may_be_exception) reject("invocation-local exception in span element", 5);
                const auto destination = take(element, true);
                if (destination.access != Access::Writable) reject("readonly reference span element");
                break;
            }
            if (element.kind == Kind::StaticReferenceAddress) {
                const auto value = take(lookup(plan_.fields, element.token).type);
                if (value.may_be_boxed || value.may_be_exception)
                    reject("invocation-local static reference", 5);
                if (take(element, true).access != Access::Writable) reject("readonly static reference field");
                break;
            }
            if (element.kind == Kind::StructReferenceAddress) {
                const auto field_type = reference_pointee(element);
                const auto value = take(field_type);
                if ((value.may_be_boxed && field_type != root_object) || value.may_be_exception)
                    reject("invocation-local reference in struct field", 5);
                const auto destination = take(element, true);
                if (destination.access != Access::Writable) reject("readonly struct reference field");
                assign_pointee(destination, field_type);
                break;
            }
            if (element.kind != Kind::TaskElementAddress || element.token > 1) reject("invalid task element address");
            take({Kind::TaskValue, element.token ? 0u : 1u});
            const auto address = take(element);
            if (address.access != Access::Writable) reject("readonly task element", 5);
            break;
        }
        case 0x4d: case 0xdf: {
            const bool write = op == 0xdf;
            if (write) take(native_width);
            const auto address = take(native_address, write);
            // ldind.i and stind.i require a managed native-integer location.
            // The physical width cannot distinguish IntPtr from Int32/Int64.
            if (!native_tag(address.address_element) &&
                !(address.slot_address && address.origin && native_slot(address.origin - 1)))
                reject("native integer address required");
            if (write) {
                if (address.access != Access::Writable) reject("readonly native integer address");
                assign_pointee(address, native_width);
            } else {
                push({native_width});
                state_.stack.back().declared_native = true;
            }
            break;
        }
        case 0x4c: case 0x4e: case 0x4f:
        case 0x55: case 0x56: case 0x57: {
            const bool write = op >= 0x55;
            type = {op == 0x4c || op == 0x55 ? Kind::I64 :
                    op == 0x4e || op == 0x56 ? Kind::F32 : Kind::F64};
            if (write) take(type);
            if (type.kind == Kind::I64 && !state_.stack.empty() && state_.stack.back().type == tuple_long_address) {
                const auto destination = pop();
                if (write && destination.access != Access::Writable) reject("readonly tuple item");
                if (!write) push({type});
                break;
            }
            if (type.kind == Kind::F32 && stack_pointer()) {
                const auto address = take({Kind::StackPtr});
                if (address.lifetime != Lifetime::Frame || (write && address.access != Access::Writable))
                    reject("invalid Single frame address");
                if (!write) push({type});
                break;
            }
            if (type.kind == Kind::F32 && !state_.stack.empty() &&
                state_.stack.back().type == Type{Kind::SingleAddress}) {
                const auto ref = take({Kind::SingleAddress});
                if (write && ref.access != Access::Writable) reject("readonly Single address", 5);
                if (!write) push({type});
                break;
            }
            const auto address = take(wide_address(type), write);
            if (write) {
                if (address.access != Access::Writable) reject("readonly numeric address");
                assign_pointee(address, type);
            } else push({type});
            break;
        }
        case 0x49:
            take({Kind::CharAddress});
            push({integer});
            break;
        case 0x53: {
            take(integer);
            const auto address = take({Kind::CharAddress}, true);
            if (address.access != Access::Writable) reject("readonly character address");
            assign_pointee(address, integer);
            break;
        }
        case 0x47: case 0x4a: case 0x4b:
            if (op == 0x4b && !state_.stack.empty() && state_.stack.back().type == linked_u4_address &&
                state_.stack.back().numeric_argument) {
                take_declared(linked_u4_address);
                push({integer});
                break;
            }
            if (op == 0x4b && !state_.stack.empty() && state_.stack.back().type == Type{Kind::ByRef, 9}) {
                const auto address = pop();
                if (address.access != Access::ReadOnly &&
                    (address.access != Access::Writable || address.origin || address.lifetime != Lifetime::Frame))
                    reject("invalid UInt32 span address");
                push({integer});
                break;
            }
            if (op != 0x47 && !state_.stack.empty() &&
                (state_.stack.back().type == tuple_item_address ||
                 state_.stack.back().type == Type{Kind::InteropIntegerAddress})) {
                pop();
                push({integer});
                break;
            }
            if (op == 0x47 && !state_.stack.empty() && state_.stack.back().type == boolean_address) {
                take(boolean_address);
            } else if (op == 0x47 && !state_.stack.empty() && state_.stack.back().type == Type{Kind::ByteAddress}) {
                pop();
            } else {
                memory_address(false, op != 0x47);
            }
            push({integer});
            break;
        case 0x71:
            take(address_of(type));
            push({type});
            break;
        case 0x8c:
            take(type);
            push({type.kind == Kind::Struct ? Type{Kind::BoxedStruct, type.token} : Type{Kind::Object}});
            break;
        case 0x79: case 0xa5:
            take({Kind::Object});
            if (op == 0x79) {
                push({address_of(type), Lifetime::External, Access::Writable});
            } else {
                push({type});
            }
            break;
        case 0x52: case 0x54:
            take(integer);
            if (op == 0x54 && !state_.stack.empty() && state_.stack.back().type == tuple_item_address) {
                if (pop().access != Access::Writable) reject("readonly tuple item");
                break;
            }
            if (op == 0x54 && !state_.stack.empty() && state_.stack.back().type == linked_u4_address &&
                state_.stack.back().numeric_argument) {
                const auto address = take_declared(linked_u4_address, true);
                if (address.access != Access::Writable) reject("readonly UInt32 argument");
                assign_pointee(address, integer);
                break;
            }
            if (op == 0x54 && !state_.stack.empty() && state_.stack.back().type == Type{Kind::ByRef, 9}) {
                const auto address = pop();
                if (address.access != Access::Writable || address.origin || address.lifetime != Lifetime::Frame)
                    reject("readonly UInt32 span address");
                break;
            }
            if (op == 0x54 && !state_.stack.empty() && state_.stack.back().type == Type{Kind::InteropIntegerAddress}) {
                if (pop().access != Access::Writable) reject("readonly interop integer");
                break;
            }
            if (op == 0x52 && !state_.stack.empty() && state_.stack.back().type == boolean_address) {
                const auto destination = take(boolean_address, true);
                if (destination.access != Access::Writable) reject("write through readonly Boolean address");
                assign_pointee(destination, integer);
            } else if (op == 0x52 && !state_.stack.empty() && state_.stack.back().type == Type{Kind::ByteAddress}) {
                if (pop().access != Access::Writable) reject("readonly byte address", 5);
            } else if (op == 0x54 && !stack_pointer()) {
                assign_address(integer);
            } else {
                memory_address(true, false);
            }
            break;
        case 0x81: case 0xfe15:
            if (op != 0xfe15) {
                take(type);
            }
            assign_address(type);
            break;
        case 0x8d:
            take(integer);
            push({array_of(type)});
            break;
        case 0x8e: {
            if (linked_ && !linked_->arguments.empty() && !linked_->list_receiver()) {
                const auto source = pop();
                if (!linked_vector_type(source.type) || source.slot_address || ins.operand ||
                    ins.il >= method_.il_size || module_.image.bytes.at(method_.il_offset + ins.il) != op ||
                    !valid_linked_closure(*linked_)) reject("invalid closed vector length");
                push({integer});
                break;
            }
            if (linked_ && linked_->buffer_validator()) {
                const auto source = take({Kind::ByteArray});
                if (source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly ||
                    source.origin != 1 || source.slot_address || ins.il >= method_.il_size || ins.operand ||
                    module_.image.bytes.at(method_.il_offset + ins.il) != op)
                    reject("invalid linked buffer length");
                push({integer});
                break;
            }
            if (linked_ && linked_->trim_array_entry()) {
                const auto source = take({Kind::CharArray});
                if (source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly ||
                    source.origin != 2 || source.slot_address || ins.il >= method_.il_size || ins.operand ||
                    module_.image.bytes.at(method_.il_offset + ins.il) != op)
                    reject("invalid Trim array length");
                push({integer});
                break;
            }
            if (linked_) {
                const auto borrow = take({Kind::LinkedI32Array});
                if (!linked_->list_receiver() || ins.il < 5 || borrow.lifetime != Lifetime::Frame ||
                    borrow.access != Access::ReadOnly || borrow.origin != 1 || borrow.slot_address ||
                    !linked_list_load(module_, method_, ins.il - 5, LinkedField::ListItems))
                    reject("invalid linked array length");
                push({integer});
                break;
            }
            const auto source = pop().type;
            if (source.kind == Kind::ValidationRules) {
                check_declared_type(source);
                push({integer});
                break;
            }
            if (source == Type{Kind::IdentityArray}) { push({integer}); break; }
            if (source != array && !exact_array(source) && source.kind != Kind::Null) {
                if (source.kind == Kind::CertificateArray) {
                    check_declared_type(source);
                    push({integer});
                    break;
                }
                reject("ldlen requires an array");
            }
            push({integer});
            break;
        }
        case 0x99: case 0xa1:
            if (op == 0xa1) take({Kind::F64});
            take(integer);
            take({Kind::DoubleArray});
            if (op == 0x99) push({{Kind::F64}});
            break;
        case 0x98: case 0xa0:
            if (op == 0xa0) take({Kind::F32});
            take(integer);
            take({Kind::SingleArray});
            if (op == 0x98) push({{Kind::F32}});
            break;
        case 0x96: case 0x9f:
            if (op == 0x9f) take({Kind::I64});
            take(integer);
            if (!state_.stack.empty() && state_.stack.back().type == Type{Kind::ULongArray}) pop();
            else take({Kind::LongArray});
            if (op == 0x96) push({{Kind::I64}});
            break;
        case 0x90:
            take(integer);
            take({Kind::I8Array});
            push({integer});
            break;
        case 0x91: case 0x92: case 0x93:
            take(integer);
            if (linked_ && op == 0x91) {
                const auto borrow = take({Kind::ByteArray});
                if (!linked_->stream_receiver() || (method_.name != "ReadByte" && !linked_->array_transfer()) ||
                    borrow.lifetime != Lifetime::Frame || borrow.access != Access::ReadOnly ||
                    borrow.origin != (linked_->stream_writer() ? 2u : 1u) || borrow.slot_address ||
                    ins.il >= method_.il_size || ins.operand ||
                    module_.image.bytes.at(method_.il_offset + ins.il) != op)
                    reject("invalid linked stream byte load");
                push({integer});
                break;
            }
            if (op == 0x91 && !state_.stack.empty() && state_.stack.back().type == Type{Kind::BooleanArray}) pop();
            else if (op == 0x92) take({Kind::I16Array});
            else if (op == 0x93 && !state_.stack.empty() && state_.stack.back().type == Type{Kind::U16Array}) pop();
            else take({op == 0x91 ? Kind::ByteArray : Kind::CharArray});
            push({integer});
            break;
        case 0x9c: case 0x9d:
            take(integer);
            take(integer);
            if (linked_) {
                const auto dest = take({Kind::ByteArray});
                if (op != 0x9c || linked_->span_transfer() || (!linked_->array_reader() && !linked_->stream_writer()) ||
                    dest.lifetime != Lifetime::Frame || dest.access != Access::Writable ||
                    dest.origin != (linked_->stream_writer() ? 1u : 2u) || dest.slot_address ||
                    ins.il >= method_.il_size || ins.operand || module_.image.bytes.at(method_.il_offset + ins.il) != op)
                    reject("invalid linked buffer store");
                break;
            }
            if (op == 0x9c && !state_.stack.empty() &&
                (state_.stack.back().type == Type{Kind::BooleanArray} ||
                 state_.stack.back().type == Type{Kind::I8Array})) pop();
            else if (op == 0x9d && !state_.stack.empty() &&
                     (state_.stack.back().type == Type{Kind::I16Array} ||
                      state_.stack.back().type == Type{Kind::U16Array})) pop();
            else take({op == 0x9c ? Kind::ByteArray : Kind::CharArray});
            break;
        case 0x9a: case 0xa2: {
            const bool store = op == 0xa2;
            const size_t depth = store ? 3u : 2u;
            if (state_.stack.size() < depth) reject("missing array operands");
            const auto source = state_.stack[state_.stack.size() - depth].type;
            Type element;
            if (source == Type{Kind::FieldInfoArray}) element = {Kind::FieldInfo};
            else if (source.kind == Kind::ValidationRules) {
                check_declared_type(source);
                element = {Kind::Attribute, source.token};
            }
            else if (source == Type{Kind::IdentityArray}) element = access_model::identity;
            else if (source.kind == Kind::CertificateArray) {
                check_declared_type(source);
                element = {Kind::CertificateData, source.token};
            }
            else if (source.kind == Kind::MemberArray) {
                element = member_query::element(source);
                if (store && element != member_query::type && element != member_query::parameter_info)
                    reject("reflected member array is readonly", 5);
                if (element.kind == Kind::Void) reject("invalid reflected array element");
            }
            else if (source.kind == Kind::AssemblyArray) {
                check_declared_type(source);
                if (store) reject("assembly array is readonly", 5);
                element = {Kind::AssemblyContext, source.token};
            }
            else if (dynamic_element(source) != Type{}) element = dynamic_element(source);
            else if (const auto weak = root_bind::wrapper_element(source); weak != Type{}) element = weak;
            else if (typed_reference_vector(source)) element = {Kind::Object, reference_element(source.token)};
            else if (source == Type{Kind::ObjectArray}) element = root_object;
            else if (source == Type{Kind::UnicodeRangeArray}) element = {Kind::UnicodeRange};
            else if (source == Type{Kind::StringArray}) element = text;
            else if (source == Type{Kind::ZoneRuleArray}) element = {Kind::ZoneRule};
            else if (source == Type{Kind::TaskArray}) element = {Kind::TaskValue, 1};
            else if (source == Type{Kind::TaskArray, 1}) element = {Kind::TaskValue};
            else if (source == Type{Kind::SyncArray}) element = {Kind::SyncPrimitive, sync_primitive::Handle};
            else if (source == Type{Kind::ExceptionArray}) element = exception_element();
            else if (source == delegate_array || source.kind == Kind::Null) element = {Kind::Delegate};
            else reject("reference array required");
            if (store && !linked_ && element == root_object && state_.stack.back().type.kind == Kind::WeakTarget &&
                root_bind::reference(state_.stack.back().type)) {
                pop();
            } else if (store) {
                const auto actual = take(element).type;
                const bool local_box = !linked_ && actual.kind == Kind::BoxedStruct &&
                    (actual.token >> 24 == 2 || imported_static_value::imported_value_type(plan_, actual.token));
                const bool exception = !linked_ && source == Type{Kind::ObjectArray} && actual.kind == Kind::Exception;
                if (element == root_object && !local_box && actual.kind != Kind::Object && actual != text &&
                    actual != array && actual.kind != Kind::Null && actual.kind != Kind::Stopwatch && !exception &&
                    !linked_list_reference_type(actual))
                    reject("unsupported object array element", 5);
            }
            take(integer);
            take(source);
            if (!store) push({element});
            break;
        }
        case 0x8f: case 0x94: case 0x95: case 0xa3:
            take(integer);
            if (op == 0x95 && !state_.stack.empty() && state_.stack.back().type == Type{Kind::U32Array}) {
                pop();
            } else {
                take(array_of(type));
            }
            if (op == 0x8f) {
                // Array elements outlive the producing frame. Struct aliases
                // retain the owning array through ValuePool::root_owner, even
                // when a subsequent ldflda selects a nested field.
                push({address_of(type), Lifetime::External,
                      ins.read_only ? Access::ReadOnly : Access::Writable});
            } else {
                push({type});
            }
            break;
        case 0x9e: case 0xa4:
            take(type);
            take(integer);
            if (op == 0x9e && !state_.stack.empty() && state_.stack.back().type == Type{Kind::U32Array}) {
                pop();
            } else {
                take(array_of(type));
            }
            break;
        default:
            reject("unsupported memory opcode", 5);
        }
    }

    bool tail_method(const Method& method, const Signature& sig) {
        charge(sig.parameters.size());
        return (method.flags & 0x10u) && !method.calling_convention &&
               method.name != ".ctor" && method.name != ".cctor" && tail_signature(sig);
    }

    void check_tail(uint32_t pc, const Instruction& ins) {
        if (pc + 1 >= function_.code.size() || function_.code[pc + 1].op != 0x2a) {
            reject("tail call must be followed by ret");
        }
        // ret remains an ordinary control-flow node. Other paths reaching
        // it must pass the same stack-merge and return checks.
        const bool indirect = ins.op == 0x29;
        if ((!indirect && (ins.op != 0x28 || (ins.operand >> 24) != 6)) ||
            !function_.handlers.empty() || !tail_method(method_, function_.signature)) {
            reject("unsupported tail call", 5);
        }
        const auto& bound = lookup(plan_.calls, ins.operand);
        if (!indirect && (bound.builtin != Builtin::None || bound.specialization ||
            bound.method != ins.operand || !tail_method(definition(bound.method), bound.signature))) {
            reject("unsupported tail target", 5);
        }
        if (indirect) {
            charge(bound.signature.parameters.size());
            if (!tail_signature(bound.signature)) reject("unsupported indirect tail target", 5);
        }
        if (bound.signature.result != function_.signature.result ||
            state_.stack.size() != bound.signature.parameters.size() + (indirect ? 1u : 0u)) {
            reject("tail call return or stack mismatch");
        }
        // indirect_call also requires a local managed static method and an exact signature.
    }

    void transfer(uint32_t pc, const Instruction& ins) {
        const auto op = ins.op;
        if (linked_ && (ins.tail || (ins.constraint && op != 0x28 && op != 0x6f) || ins.implementation || ins.read_only ||
                        ins.alignment || (ins.is_volatile && !(op == 0x7b && linked_->task_helper() &&
                        linked_->receiver == Type{Kind::CancelSource})))) reject("invalid linked prefix");
        if (ins.tail) {
            check_tail(pc, ins);
        }
        if ((ins.constraint && op != 0x6f && op != 0x28) || (ins.implementation && !ins.constraint) ||
            (ins.read_only && op != 0x8f)) {
            reject("invalid instruction prefix");
        }
        const bool indirect = (op >= 0x46 && op <= 0x57) || op == 0xdf || op == 0x71 ||
                              op == 0x81 || op == 0x7b || op == 0x7d || op == 0xfe17 || op == 0xfe18;
        if (ins.alignment && (!indirect || (ins.alignment != 1 && ins.alignment != 2 && ins.alignment != 4))) {
            reject("invalid unaligned access");
        }
        if (ins.is_volatile && !indirect && op != 0x7e && op != 0x80) {
            reject("invalid volatile access");
        }
        const Handler* filter = nullptr;
        const auto handler = exceptions(pc, op, filter);
        if (linked_) {
            const auto binding = linked_->edges.find(ins.il);
            if (binding != linked_->edges.end()) {
                linked_edge(ins, binding->second);
                if (binding->second.kind == LinkedKind::MonitorSlow ||
                    ((linked_->reader_value_buffer() || linked_->synchronized_buffer()) &&
                     binding->second.kind == LinkedKind::UnsupportedBranch)) return;
                if (linked_->utf8_helper() && binding->second.target && binding->second.target->utf8_formats()) {
                    const auto& code = binding->second.target->function.code;
                    if (std::any_of(code.begin(), code.end(), [](const Instruction& op) { return op.op == 0x2a; }))
                        reject("parser throw helper may return without assigning its outputs");
                    return;
                }
                // Linked methods do not pass through the ordinary call
                // transfer below. Preserve the exact return tag of this
                // closure even when the physical width equals I4 or I8.
                const auto* target = binding->second.target;
                if (op == 0x28 && target && binding->second.signature.result == native_width &&
                    native_tag(target->slots.result)) {
                    state_.stack.back().declared_native = true;
                }
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if (linked_integer_operand(*linked_, ins)) {
                if (source_token(ins) != ins.operand || linked_core_module(module_))
                    reject("wrong linked integer operand");
                const auto address = linked_integer_closure_address(linked_->arguments);
                const Type value{address.kind == Kind::ByRef ? Kind::I32 : Kind::I64};
                if (op == 0x81) take(value);
                const auto origin = take_integer_address(address, op != 0x71, op != 0x71);
                if (op == 0x71) {
                    push({value});
                    state_.stack.back().declared_native = native_tag(address.token);
                } else assign_integer_origin(origin);
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if (op == 0x28 || op == 0x6f || op == 0x71 || op == 0x72 || op == 0x73 || op == 0x7b ||
                op == 0x7d || op == 0x7e || op == 0x7f || op == 0x80 || op == 0x81 ||
                op == 0x8c || op == 0x8d || op == 0xd0)
                reject("missing linked edge");
            if (linked_->boxed_receiver()) {
                // A value-type instance method sees a readonly address into
                // the exact heap box, rooted by both the argument and loan.
                const auto load = linked_->boxed_load();
                if (load && (op == 0x02 || op == load)) {
                    if (ins.operand || ins.il >= method_.il_size ||
                        module_.image.bytes.at(method_.il_offset + ins.il) != op)
                        reject("invalid boxed payload instruction");
                    const auto kind = linked_->boxed_kind();
                    const Type address{Kind::BoxAddress, static_cast<uint32_t>(kind)};
                    if (op == 0x02) {
                        push({address, Lifetime::Frame, Access::ReadOnly, false, 1});
                    } else {
                        const auto self = take(address);
                        if (self.type != address || self.origin != 1 || self.lifetime != Lifetime::Frame ||
                            self.access != Access::ReadOnly || self.slot_address)
                            reject("invalid boxed payload address");
                        push({{boxed_address::stack(kind)}});
                    }
                    edge(pc, pc + 1, Edge::Fallthrough);
                    return;
                }
                if ((op >= 0x02 && op <= 0x05) || (op >= 0x0e && op <= 0x10) ||
                    (op >= 0xfe09 && op <= 0xfe0b) || boxed_address::access(op))
                    reject("unsupported boxed interface access");
            }
            if (linked_->builder_receiver() && (op == 0x8e || op == 0x93 || op == 0x9d)) {
                const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
                const bool write = op == 0x9d;
                if (ins.il >= method_.il_size || reader.read8(method_.il_offset + ins.il) != op || ins.operand ||
                    method_.name != (op == 0x8e ? "get_Capacity" : write ? "set_Chars" : "get_Chars"))
                    reject("invalid builder array instruction");
                if (write) take(integer);
                if (op != 0x8e) take(integer);
                const auto chars = take(linked_builder_chars);
                if (chars.type != linked_builder_chars || chars.lifetime != Lifetime::Frame ||
                    chars.access != (write ? Access::Writable : Access::ReadOnly) || chars.origin != 1 || chars.slot_address)
                    reject("invalid builder chunk borrow");
                if (!write) push({integer});
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if ((op == 0xa5 || op == 0x75) && linked_->time_object_argument()) {
                linked_operand(ins, static_cast<uint8_t>(op));
                const Type value{linked_->time_kind()};
                if (ins.operand != function_.owner || lookup(plan_.types, ins.operand) != value ||
                    !valid_linked_internal(*linked_)) reject("invalid linked time type test");
                take(root_object);
                push({op == 0xa5 ? value : root_object});
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if ((op == 0xa5 || op == 0x75) && linked_->rune_object_argument()) {
                linked_operand(ins, static_cast<uint8_t>(op));
                if (ins.operand != function_.owner || lookup(plan_.types, ins.operand) != Type{Kind::Rune} ||
                    !valid_linked_internal(*linked_)) reject("invalid linked Rune type test");
                take(root_object);
                push({op == 0xa5 ? Type{Kind::Rune} : root_object});
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if (op == 0xa5 || (op == 0x75 && linked_->decimal_receiver())) {
                linked_operand(ins, static_cast<uint8_t>(op));
                if (!linked_->decimal_receiver() || linked_->slots.parameters != std::vector<uint8_t>{0x1c} ||
                    ins.operand != function_.owner || lookup(plan_.types, ins.operand) != Type{Kind::Decimal} ||
                    !valid_linked_internal(*linked_)) reject("invalid linked Decimal type test");
                take(root_object);
                push({op == 0xa5 ? Type{Kind::Decimal} : root_object});
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if (op == 0x75) {
                linked_operand(ins, 0x75);
                const auto target = lookup(plan_.types, ins.operand);
                if (catch_all(module_, ins.operand)) {
                    if (target != root_object) reject("invalid linked object test");
                } else {
                    const auto* name = framework_exception_name(module_, ins.operand);
                    if (!name || target != Type{Kind::Exception, ins.operand} ||
                        lookup(plan_.exceptions, ins.operand) != std::string_view{name})
                        reject("invalid linked exception test");
                }
            }
            if (op == 0x8f && linked_->trim_array_entry()) {
                linked_operand(ins, 0x8f);
                if (lookup(plan_.types, ins.operand) != Type{Kind::Character} ||
                    !valid_linked_internal(*linked_))
                    reject("invalid Trim array element address");
                take(integer);
                const auto source = take({Kind::CharArray});
                if (source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly ||
                    source.origin != 2 || source.slot_address)
                    reject("invalid Trim array borrow");
                push({{Kind::CharAddress}, Lifetime::Frame, Access::ReadOnly, false, 2});
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if (op == 0xe0 && (linked_->trim_char_entry() || linked_->trim_array_entry())) {
                const bool single = linked_->trim_char_entry();
                auto source = take({Kind::CharAddress});
                if (source.slot_address != single || source.origin != 2 || source.lifetime != Lifetime::Frame ||
                    source.access != Access::ReadOnly || source.current_this)
                    reject("invalid Trim character address");
                source.type = linked_trim_pointer;
                push(source);
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if (op == 0xe0 && (linked_->truncation() || linked_->sincos_pair())) {
                // Only the verified InternalCall consumes these conversions.
                // A pair may form its other output immediately before the call.
                const bool pair = linked_->sincos_pair();
                const auto tag = pair ? linked_->slots.parameters.front() : linked_->slots.result;
                const auto address = take({Kind::NativeAddress, tag}, pair);
                const auto& code = function_.code;
                auto next = pc + 1;
                if (pair && next + 1 < code.size() && code[next + 1].op == 0xe0 &&
                    (code[next].op == 0x12 || code[next].op == 0xfe0d)) next += 2;
                if (address.native || !address.slot_address ||
                    (pair ? address.origin <= arguments_ : address.origin != 1) ||
                    address.lifetime != Lifetime::Frame || address.access != Access::Writable ||
                    next >= code.size() || code[next].op != 0x28 ||
                    lookup(linked_->edges, code[next].il).kind !=
                        (pair ? LinkedKind::Trigonometric : LinkedKind::ModF))
                    reject("invalid floating output conversion");
                push(address);
                state_.stack.back().native = true;
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
            if ((op >= 0x46 && op <= 0x57) || op == 0xdf) {
                const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
                if (ins.il >= method_.il_size || reader.read8(method_.il_offset + ins.il) != op || ins.operand)
                    reject("linked indirect access does not match source IL");
                if ((op == 0x52 || op == 0x53) && (linked_->rune_writer() || linked_->rune_surrogates())) {
                    take(integer);
                    rune_element_destination({op == 0x53 ? Kind::CharAddress : Kind::ByteAddress}, true);
                } else if ((op == 0x47 || op == 0x52) && linked_->monitor()) {
                    if (op == 0x52) take(integer);
                    monitor_flag(take(boolean_address));
                    if (op == 0x47) push({integer});
                } else if ((op == 0x47 && linked_->utf8_parser() && !state_.stack.empty() &&
                            state_.stack.back().type == Type{Kind::ByteAddress}) ||
                           (op == 0x47 && linked_->rune_span_kind() == Kind::ReadOnlyByteSpan) ||
                           (op == 0x49 && linked_->rune_span_kind() == Kind::ReadOnlyCharSpan)) {
                    const auto source = take({op == 0x47 ? Kind::ByteAddress : Kind::CharAddress});
                    if (source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly ||
                        source.origin != 1 || source.slot_address || source.current_this)
                        reject("invalid decoder element source");
                    push({integer});
                } else if (op == 0x47 && linked_->reader_scan()) {
                    const auto address = take({Kind::ByteAddress});
                    if (address.access != Access::ReadOnly || address.lifetime != Lifetime::Frame ||
                        address.origin != (method_.name == "SkipWhiteSpace" ? 2u : 1u) || address.slot_address)
                        reject("invalid JSON input byte");
                    push({integer});
                } else if (op == 0x47) {
                    if (!linked_static_data(take(linked_byte_reference))) reject("expected static byte reference");
                    push({integer});
                } else if ((op == 0x48 || op == 0x49) && method_.type == "System.Globalization.CharUnicodeInfo") {
                    const auto source = op == 0x48 ? linked_i2_reference : linked_u2_reference;
                    if (!linked_static_data(take(source))) reject("expected readonly static word reference");
                    push({integer});
                } else if (op == 0x49) {
                    if (linked_->trim_char_helper()) linked_read(linked_trim_pointer);
                    else if (linked_->char_receiver()) linked_read({Kind::CharAddress});
                    else if (!linked_->string_data_reader() || !linked_span_source(take(linked_char_reference)))
                        reject("linked character load requires a readonly string borrow");
                    push({integer});
                } else if (op == 0x4a || (op == 0x4b && !state_.stack.empty() &&
                                   state_.stack.back().type == linked_u4_address)) {
                    take_integer_address(op == 0x4a ? Type{Kind::ByRef} : linked_u4_address, false, false);
                    push({integer});
                } else if (op == 0x54) {
                    take(integer);
                    // stind.i4 writes the same 32 bits for I4 and U4.
                    const auto type = state_.stack.empty() ? Type{} : state_.stack.back().type;
                    if (type.kind != Kind::ByRef) reject("invalid linked I4 destination");
                    assign_integer_origin(take_integer_address(type, true, true));
                } else if (op == 0x4c || (op == 0x55 && state_.stack.size() >= 2 &&
                                          state_.stack[state_.stack.size() - 2].type.kind == Kind::NativeAddress)) {
                    const bool write = op == 0x55;
                    if (write) take({Kind::I64});
                    if (state_.stack.empty()) reject("missing linked wide address");
                    const Type address{Kind::NativeAddress, state_.stack.back().address_element};
                    if (!linked_wide_address(address)) reject("invalid linked wide address");
                    const auto origin = take_integer_address(address, write, write);
                    if (write) assign_integer_origin(origin);
                    else push({{Kind::I64}});
                } else if ((op == 0x56 || op == 0x57 || op == 0x4e || op == 0x4f) &&
                           !linked_core_module(module_)) {
                    const bool write = op == 0x56 || op == 0x57;
                    const Type type{op == 0x56 || op == 0x4e ? Kind::F32 : Kind::F64};
                    if (write) take(type);
                    const auto origin = take_float_address(wide_address(type), write, write);
                    if (write) assign_integer_origin(origin);
                    else push({type});
                } else if (op == 0x4e || op == 0x4f) {
                    const bool wide = op == 0x4f;
                    if (linked_->exponent_reader())
                        linked_exponent_read({Kind::NativeAddress, wide ? 13u : 12u});
                    else if (!linked_static_data(take({Kind::LinkedU32Reference, wide ? 13u : 12u})))
                        reject("expected static floating element");
                    push({{wide ? Kind::F64 : Kind::F32}});
                } else if (op == 0x4b) {
                    if (!linked_static_data(take({Kind::LinkedU32Reference})))
                        reject("linked load requires a readonly static element");
                    push({integer});
                } else if (op == 0x55) {
                    take({Kind::I64});
                    linked_write();
                } else {
                    reject("unsupported linked indirect access");
                }
                edge(pc, pc + 1, Edge::Fallthrough);
                return;
            }
        }
        if (op == 0xfe11) {
            if (!filter || pc + 1 != filter->handler || state_.stack.size() != 1 ||
                state_.stack.back().type != integer) {
                reject("endfilter requires exactly one i32 at filter end");
            }
            // The accepted handler receives the original exception, not the
            // predicate result. Preserve local assignments made by the filter.
            state_.stack.back() = exception_slot({Kind::Object});
            schedule({filter->handler, continuation_}, state_);
            return;
        }
        if (op == 0x7a) {
            // The object fallback in a lowered awaited finally is
            // safe only for a value proven to come from the exception spill.
            const auto value = pop();
            const auto thrown = value.type.kind;
            if (thrown != Kind::Null && thrown != Kind::Exception &&
                !(value.type == root_object && value.suspended == SuspendedException::Reloaded)) {
                reject("throw requires exception or null");
            }
            return;
        }
        if (op == 0xfe1a) {
            if (!handler || !catch_handler(*handler) || !state_.stack.empty()) {
                reject("rethrow requires empty stack inside catch");
            }
            return;
        }
        if (op == 0xdc) {
            if (!continuation_ || handler != continuations_[continuation_].cleanup ||
                !state_.stack.empty()) {
                reject("endfinally requires empty stack at finally scope");
            }
            const auto next = continuations_[continuation_].next;
            if (next.first != unwinding) {
                schedule(next, state_);
            }
            return;
        }
        if (op == 0x2a) {
            check_return();
            return;
        }
        if (op == 0xdd || op == 0xde) {
            state_.stack.clear();
            edge(pc, ins.target, Edge::Leave);
            return;
        }
        if (op >= 0x2b && op <= 0x44) {
            if (op == 0x2b || op == 0x38) {
                edge(pc, ins.target, Edge::Branch);
                return;
            }
            if (op == 0x2c || op == 0x2d || op == 0x39 || op == 0x3a) {
                const auto condition = pop().type;
                if (!integral(condition) && !reference(condition) && condition.kind != Kind::StackPtr &&
                    condition.kind != Kind::PinPointer && !exact_reference(condition)) {
                    reject("unsupported branch operand", 5);
                }
            } else {
                compare(op);
            }
            edge(pc, ins.target, Edge::Branch);
        } else if (op == 0x45) {
            take(integer);
            for (const auto target : ins.targets) {
                edge(pc, target, Edge::Branch);
            }
        } else if ((op >= 0x02 && op <= 0x13) || (op >= 0xfe09 && op <= 0xfe0e)) {
            variable(op, ins.operand, pc);
        } else if (op >= 0x15 && op <= 0x20) {
            push({integer});
            state_.stack.back().zero = op == 0x16;
        } else if (op >= 0x21 && op <= 0x23) {
            constexpr Kind constants[]{Kind::I64, Kind::F32, Kind::F64};
            push({{constants[op - 0x21]}});
        } else if ((op >= 0x58 && op <= 0x64) || (op >= 0xd6 && op <= 0xdb)) {
            binary(op);
        } else if (op >= 0xfe01 && op <= 0xfe05) {
            compare(op);
            push({integer});
        } else if ((op >= 0x65 && op <= 0x6e) || op == 0x76 || op == 0xc3 || op == 0xe0 ||
                   (op >= 0xd1 && op <= 0xd5) || (op >= 0x82 && op <= 0x8b) ||
                   (op >= 0xb3 && op <= 0xba)) {
            unary(op);
        } else {
            switch (op) {
            case 0x00: break;
            case 0x14: push({{Kind::Null}}); break;
            case 0x25: {
                const auto value = pop();
                push(value);
                push(value);
                break;
            }
            case 0x26: pop(Use::Discard); break;
            case 0x29:
                indirect_call(ins.operand);
                break;
            case 0xfe00:
                if (method_.calling_convention != 5) reject("arglist outside a vararg method");
                push({{Kind::ArgumentHandle}, Lifetime::Frame});
                break;
            case 0xfe0f:
                if (handler || filter || state_.stack.size() != 1 || !integral(pop().type)) {
                    reject("invalid localloc region or stack");
                }
                push({{Kind::StackPtr}, Lifetime::Frame, Access::Writable});
                break;
            case 0xc6: case 0xc2: case 0xfe1d:
                typed_reference(ins);
                break;
            case 0x28: case 0x6f: case 0x73: case 0xfe06: case 0xfe07:
                if (base_finalizer(lookup(plan_.calls, ins.operand)) &&
                    (!handler || catch_handler(*handler) || handler->fault)) {
                    reject("base finalizer requires finally");
                }
                call(ins);
                if ((ins.op == 0x28 || ins.op == 0x6f) && !state_.stack.empty() &&
                    state_.stack.back().type == native_width) {
                    const auto& target = lookup(plan_.calls, ins.operand);
                    const auto edge = plan_.linked_calls.find(ins.operand);
                    if (edge != plan_.linked_calls.end() && target.signature.result == native_width) {
                        state_.stack.back().declared_native = native_tag(edge->second->root().slots.result);
                    } else if (native_return(target)) {
                        state_.stack.back().declared_native = true;
                    }
                }
                break;
            case 0x72:
                lookup(plan_.literals, ins.operand);
                push({{Kind::String}});
                break;
            case 0x74: case 0x75: {
                const auto target = lookup(plan_.types, ins.operand);
                auto object = pop();
                const bool external = target.kind == Kind::TypeHandle && registered_rank(target.token);
                const bool projected = target.kind == Kind::TypeHandle && variable_rank(target.token) &&
                                       array_identity(target.token);
                const bool matrix = external || projected || struct_matrix_rank(target) || rectangular_type(target);
                if (matrix || (ins.operand >> 24) == 0x1b || (ins.operand >> 24) == 0xff) {
                    const auto token = source_token(ins);
                    if ((token >> 24) != 0x1b || (token != ins.operand && (ins.operand >> 24) != 0xff))
                        reject("invalid cast source token");
                    const auto other = registered_spec(module_, plan_, token);
                    if (other.handle || external) {
                        if (token != ins.operand || !other.matches(plan_, target))
                            reject("invalid external matrix cast token");
                    } else {
                        const auto original = matrix_cast_spec(module_, token, function_.method_arguments,
                                                               function_.declaring_arguments);
                        if ((matrix || original != Type{}) && original != target) reject("invalid matrix cast token");
                    }
                }
                if (projected || external) {
                    // A successful cast supplies only proven Array operations.
                    // Its element storage cannot be reinterpreted by this projection.
                    if (!reference(object.type) && !exact_reference(object.type))
                        reject("matrix cast requires reference");
                    push({{Kind::SystemArray}});
                    break;
                }
                if (root_bind::wrapper_element(target) != Type{}) {
                    const auto token = source_token(ins);
                    if (linked_ || (token >> 24) != 0x1b ||
                        (object.type.kind != Kind::ObjectArray && object.type != root_object &&
                         object.type.kind != Kind::Null) ||
                        closed_type(module_, token, function_.method_arguments, function_.declaring_arguments) != target)
                        reject("invalid weak reference array cast");
                    push({target});
                    break;
                }
                if ((typed_reference_vector(target) || target == Type{Kind::ObjectArray}) &&
                    (object.type.kind == Kind::ObjectArray || object.type == root_object ||
                     object.type.kind == Kind::Null)) {
                    push({target});
                    break;
                }
                if (clone_contract(target) && (reference(object.type) || record_reference(object.type) ||
                                               object.type.kind == Kind::SystemArray || object.type.kind == Kind::StructArray)) {
                    if (target.token != ins.operand) reject("invalid clone contract cast");
                    push({target});
                    break;
                }
                if (target == Type{Kind::Stopwatch} && (object.type == root_object ||
                    object.type == Type{Kind::Stopwatch} || object.type.kind == Kind::Null)) {
                    push({target});
                    break;
                }
                if (object.type == Type{Kind::Stopwatch} && reference(target)) {
                    push({target});
                    break;
                }
                if (record_reference(target) && (object.type == root_object || clone_contract(object.type) ||
                                                  record_reference(object.type) ||
                                                  object.type.kind == Kind::Null)) {
                    if (target.token != ins.operand) reject("invalid record cast type");
                    push({target});
                    break;
                }
                if (target.kind == Kind::WeakTarget) {
                    const auto token = source_token(ins);
                    const auto original = (token >> 24) == 1 ? module_.type(token) :
                        (token >> 24) == 0x1b ? closed_type(module_, token, function_.method_arguments,
                                                            function_.declaring_arguments) : Type{};
                    if (!root_bind::reference(target) || target != original ||
                        (!reference(object.type) && object.type.kind != Kind::WeakTarget))
                        reject("invalid weak wrapper cast");
                    push({target});
                    break;
                }
                if (linked_list_reference_type(target) &&
                    (object.type == root_object || object.type.kind == Kind::Null ||
                     linked_list_reference_type(object.type))) {
                    push({target});
                    break;
                }
                if (bit_reference(target) && object.type == root_object) {
                    push({target});
                    break;
                }
                if (target == Type{Kind::ByteArray} &&
                    (object.type == root_object || object.type.kind == Kind::Null)) {
                    push({target});
                    break;
                }
                if (target.kind == Kind::CalendarReference && target.token < calendars::Count &&
                    (object.type.kind == Kind::CalendarReference || object.type.kind == Kind::Null)) {
                    push({target});
                    break;
                }
                if (target == Type{Kind::DateFormatInfo} &&
                    (object.type == target || object.type.kind == Kind::Null)) {
                    push({target});
                    break;
                }
                if (op == 0x75 && target == subscription && (object.type == Type{Kind::ArrayEnumerator} ||
                    object.type == Type{Kind::LegacyMapCursor} || object.type == Type{Kind::LegacyMap, 8})) {
                    // Array and ArrayList use non-disposable IEnumerator instances.
                    push({target});
                    break;
                }
                if ((object.type == root_object || object.type.kind == Kind::StructArray ||
                     object.type.kind == Kind::SystemArray) && target.kind == Kind::StructArray) {
                    check_declared_type(target);
                    push({target});
                    break;
                }
                if (target == Type{Kind::SystemArray} &&
                    (object.type == root_object || object.type == array || object.type.kind == Kind::SystemArray ||
                     object.type.kind == Kind::StructArray)) {
                    // Array.Clone returns Object in metadata. The checked plan
                    // preserves its array shape, including a possible vector.
                    push({target});
                    break;
                }
                if (target.kind == Kind::LegacyMap && (object.type == root_object || object.type.kind == Kind::LegacyMap ||
                    object.type == Type{Kind::ExceptionData})) {
                    push({target});
                    break;
                }
                if ((target == Type{Kind::LegacyList} || target == Type{Kind::LegacyView} ||
                     target == Type{Kind::LegacyCollection}) &&
                    (object.type == root_object || accepts({Kind::LegacyCollection}, object.type))) {
                    push({target});
                    break;
                }
                if ((dynamic_handle(target) && (dynamic_handle(object.type) || object.type.kind == Kind::Null)) ||
                    (target == Type{Kind::MaskedText} && (object.type == root_object || object.type == target ||
                                                         object.type.kind == Kind::Null)) ||
                    (target == Type{Kind::CharEnumerator} && accepts(target, object.type))) {
                    push({target});
                    break;
                }
                // Array.CreateInstance may return either a vector or a matrix.
                // The executor checks the actual runtime kind for both cast forms.
                if ((object.type.kind == Kind::SystemArray || object.type == root_object) &&
                    (target == array || rectangular_type(target))) {
                    push({target});
                    break;
                }
                if (!reference(object.type)) {
                    reject("cast requires object reference");
                }
                if (op == 0x75 && (target == Type{Kind::Decimal} ||
                                   target == Type{Kind::Segment} || target == Type{Kind::ByteSegment} ||
                                   target == Type{Kind::StringSegment} ||
                                   target == Type{Kind::Rune} || target == Type{Kind::TimeSpan} ||
                                   target == complex_number::value_type ||
                                   target == Type{Kind::BitVector} || target == Type{Kind::BitSection} ||
                                   (target.kind == Kind::TraceValue && target != trace_value::options) ||
                                   target == wide_members::value(true) || target == wide_members::value(false) ||
                                   total_order::valid(target) ||
                                   target == Type{Kind::HalfBits} ||
                                   target == big_integer::value_type ||
                                   target.kind == Kind::GeometryValue || target == Type{Kind::ColorValue} ||
                                   target.kind == Kind::InteropValue ||
                                   target.kind == Kind::MetadataValue || target == Type{Kind::GuidValue})) {
                    push({root_object});
                    break;
                }
                if (target.kind == Kind::NullableStruct) {
                    check_value_operand(ins, target);
                    push({{Kind::BoxedStruct, target.token}});
                    break;
                }
                if (!linked_ && (target.kind == Kind::ClosedPair || target.kind == Kind::IntPair)) {
                    if (target.kind == Kind::ClosedPair) check_declared_type(target);
                    push({root_object});
                    break;
                }
                if (enum_box_operand(ins, target) || boxable(target.kind) || target.kind == Kind::Struct ||
                    wide_box(target) ||
                    (date_type(target.kind) && !target.token) || target == Type{Kind::NullableInt} ||
                    numeric_query::nullable_box(target) != Type{}) {
                    // A successful type test still leaves a boxed reference.
                    push({target.kind == Kind::Struct ? Type{Kind::BoxedStruct, target.token}
                                                       : Type{Kind::Object}});
                    break;
                }
                if (!reference(target)) {
                    reject("unsupported cast target", 5);
                }
                object.type = target;
                push(object);
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80:
                field(ins);
                break;
            case 0xd0:
                if (ins.target) {
                    check_initializer_handle(ins);
                    push({{Kind::TypeHandle}});
                    break;
                }
                if ((ins.operand >> 24) == 0xff) {
                    const auto type = lookup(plan_.types, ins.operand);
                    const auto raw = source_token(ins);
                    if (native_box(type.kind) && !type.token) {
                        const auto name = type.kind == Kind::BoxIntPtr ? "IntPtr" : "UIntPtr";
                        if ((raw >> 24) != 1 || !runtime_type(module_, raw & 0xffffffu, name))
                            reject("invalid native integer type token");
                        push({{Kind::TypeHandle}});
                        break;
                    }
                    if (type.kind == Kind::RuntimeType && (type.token == 1 || type.token == 2)) {
                        const auto name = type.token == 1 ? "TypeInfo" : "MemberInfo";
                        if ((raw >> 24) != 1 || !runtime_type(module_, raw & 0xffffffu, name, "System.Reflection"))
                            reject("invalid reflection class type token");
                        push({{Kind::TypeHandle}});
                        break;
                    }
                    if (type == Type{} || type != scoped_matrix(module_, raw,
                        function_.method_arguments, function_.declaring_arguments)) reject("invalid scoped matrix token");
                    if (struct_matrix_rank(type)) check_declared_type(type);
                    push({{Kind::TypeHandle}});
                    break;
                }
                if ((ins.operand >> 24) == 10) {
                    literal_load(ins, lookup(plan_.calls, ins.operand));
                    break;
                }
                if ((ins.operand >> 24) == 1 || (ins.operand >> 24) == 0x1b || (ins.operand >> 24) == 2) {
                    const Type type = lookup(plan_.types, ins.operand);
                    const bool literal = (ins.operand >> 24) == 1 && literal_type(module_, ins.operand);
                    if (literal != (plan_.literal_types.count(ins.operand) != 0)) {
                        reject("invalid literal type token");
                    }
                    const auto other = literal ? RegisteredType{} : registered_spec(module_, plan_, ins.operand);
                    const auto* generic = plan_.dependencies
                        ? plan_.dependencies->reflected_generic(module_.image, ins.operand) : nullptr;
                    if (generic) {
                        if (literal || source_token(ins) != ins.operand || type != Type{Kind::TypeHandle, generic->handle})
                            reject("invalid reflected generic token");
                    } else if ((ins.operand >> 24) == 2 && lookup(module_.classes, ins.operand).generic) {
                        if (type != Type{Kind::TypeHandle, ins.operand} || source_token(ins) != ins.operand)
                            reject("invalid open generic definition");
                    } else if (type == Type{Kind::TypeHandle, nullable_definition_id}) {
                        if (literal || source_token(ins) != ins.operand || ins.operand >> 24 != 1 ||
                            !runtime_type(module_, ins.operand & 0xffffffu, "Nullable`1"))
                            reject("invalid open Nullable definition");
                    } else if (other.handle || (type.kind == Kind::TypeHandle && registered_type(type.token))) {
                        if (source_token(ins) != ins.operand || !other.matches(plan_, type))
                            reject("invalid external type token");
                    } else if (!literal && type.kind == Kind::Delegate) {
                        if (type.token != ins.operand || !plan_.delegate_signatures.count(type.token)) {
                            reject("unprepared delegate token");
                        }
                    } else if ((ins.operand >> 24) == 2) {
                        if (type == Type{Kind::TypeHandle, ins.operand}) {
                            // A metadata identity is not evidence of an executable object layout.
                            const auto spec = member_query::inherited_spec(module_.classes, ins.operand);
                            if ((!spec || !initializer_handle(module_, spec, method_.token, {}, {},
                                                                plan_.dependencies.get()).owner) &&
                                !member_query::registered_handle(module_, plan_, ins.operand))
                                reject("invalid constructed base type handle");
                        } else if (type.token != ins.operand || (!enum_box_operand(ins, type) && !enum_value(type) &&
                            ((type.kind != Kind::Object && type.kind != Kind::Struct &&
                              !(type.kind == Kind::Exception && exception_base(module_, ins.operand) &&
                                plan_.exception_bases.count(ins.operand))) ||
                             type != module_.type(ins.operand)))) reject("invalid ldtoken type");
                    } else if (literal) {
                        const auto identity = plan_.literal_type_names.find(ins.operand);
                        if (identity == plan_.literal_type_names.end() ||
                            identity->second != literal_type_identity(module_, ins.operand)) {
                            reject("invalid literal type identity");
                        }
                        // An operand shared with box/unbox.any keeps the exact primitive type.
                        const auto rid = ins.operand & 0xffffffu;
                        Type expected{Kind::LiteralOwner, ins.operand};
                        if (runtime_type(module_, rid, "Char")) expected = {Kind::Character};
                        else if (runtime_type(module_, rid, "SByte")) expected = {Kind::I8};
                        else if (runtime_type(module_, rid, "Byte")) expected = {Kind::U8};
                        else if (runtime_type(module_, rid, "Int16")) expected = {Kind::I16};
                        else if (runtime_type(module_, rid, "UInt16")) expected = {Kind::U16};
                        else if (runtime_type(module_, rid, "Single")) expected = {Kind::F32};
                        else if (runtime_type(module_, rid, "Double")) expected = {Kind::F64};
                        else if (runtime_type(module_, rid, "Int32")) expected = integer;
                        else if (runtime_type(module_, rid, "UInt32")) expected = {Kind::U32};
                        else if (runtime_type(module_, rid, "Int64")) expected = {Kind::I64};
                        else if (runtime_type(module_, rid, "UInt64")) expected = {Kind::U64};
                        else if (runtime_type(module_, rid, "TimeSpan")) expected = {Kind::TimeSpan};
                        if (type != expected) reject("invalid literal type projection");
                    } else if (type == Type{Kind::TypeHandle, ins.operand}) {
                        if (!member_query::registered_handle(module_, plan_, ins.operand))
                            reject("invalid registered type handle");
                    } else if (dynamic_target(type)) {
                        if ((ins.operand >> 24) != 0x1b || dynamic_site_spec(module_, ins.operand) != type) {
                            reject("invalid dynamic target token");
                        }
                    } else if (access_model::target(type)) {
                        if ((ins.operand >> 24) != 1 || access_model::local(module_, ins.operand & 0xffffff) != type)
                            reject("invalid identity type token");
                    } else if (io_record::stream_handle(type)) {
                        if (io_record::stream_handle(module_, ins.operand) != type) reject("invalid stream type token");
                    } else if ((type.kind == Kind::TypeHandle && closed_identity(type.token)) ||
                               (type.kind == Kind::ObjectArray && named_vector_element(type.token)) ||
                               struct_array_handle(type) || matrix_handle(type) ||
                               array_identity(static_cast<uint32_t>(type.kind))) {
                        if (type.kind == Kind::StructArray) check_declared_type(type);
                        if (reference_matrix(type) && source_token(ins) != ins.operand)
                            reject("invalid reference matrix type token");
                        if (array_type_spec(module_, ins.operand) != type)
                            reject("invalid array type token");
                    } else if (type.kind == Kind::Exception) {
                        const auto* name = framework_exception_name(module_, ins.operand);
                        if (ins.operand >> 24 != 1 || source_token(ins) != ins.operand ||
                            type.token != ins.operand || !name ||
                            lookup(plan_.exceptions, ins.operand) != std::string_view{name})
                            reject("invalid exception type token");
                    } else if (type == Type{Kind::SystemArray}) {
                        if ((ins.operand >> 24) != 1 || !runtime_type(module_, ins.operand & 0xffffffu, "Array")) {
                            reject("invalid System.Array type token");
                        }
                    } else if (type == Type{Kind::DecimalArray} || type == Type{Kind::TimeSpanArray} ||
                               type == Type{Kind::RangeArray}) {
                        const auto name = type.kind == Kind::DecimalArray ? "Decimal" :
                                          type.kind == Kind::TimeSpanArray ? "TimeSpan" : "Range";
                        if (ins.operand >> 24 != 0x1b || source_token(ins) != ins.operand)
                            reject("invalid value array type token");
                        Shape shape(module_, module_.tables.blob(module_.tables.get(27, ins.operand & 0xffffffu, 0)));
                        if (!shape.take({0x1d, 0x11}) || !shape.runtime(name) || !shape.end())
                            reject("invalid value array type token");
                    } else if (type == Type{Kind::IntList} || floating_list(type)) {
                        if (ins.operand >> 24 != 0x1b || source_token(ins) != ins.operand)
                            reject("invalid list type token");
                        Shape shape(module_, module_.tables.blob(module_.tables.get(27, ins.operand & 0xffffffu, 0)));
                        uint32_t ref = 0;
                        const uint8_t tag = type.kind == Kind::IntList ? 8 :
                                            type.kind == Kind::SingleList ? 12 : 13;
                        if (!shape.take({0x15, 0x12}) || !shape.type_ref(ref) ||
                            !list_type_ref(module_, ref, false) || !shape.end({1, tag}))
                            reject("invalid list type token");
                    } else if (type == Type{Kind::RuntimeType}) {
                        if ((ins.operand >> 24) != 1 || !runtime_type(module_, ins.operand & 0xffffffu, "Type"))
                            reject("invalid System.Type token");
                    } else if (type == Type{Kind::Builder}) {
                        if ((ins.operand >> 24) != 1 ||
                            !runtime_type(module_, ins.operand & 0xffffffu, "StringBuilder", "System.Text"))
                            reject("invalid StringBuilder type token");
                    } else if (type == Type{Kind::DateTime} || type == Type{Kind::Decimal} ||
                               type == Type{Kind::DateTimeOffset} || type == Type{Kind::DateOnly} ||
                               type == Type{Kind::TimeOnly} || type == Type{Kind::GuidValue}) {
                        const auto name = type.kind == Kind::Decimal ? "Decimal" :
                                          type.kind == Kind::DateTime ? "DateTime" :
                                          type.kind == Kind::DateTimeOffset ? "DateTimeOffset" :
                                          type.kind == Kind::DateOnly ? "DateOnly" :
                                          type.kind == Kind::TimeOnly ? "TimeOnly" : "Guid";
                        if (ins.operand >> 24 != 1 || !runtime_type(module_, ins.operand & 0xffffffu, name))
                            reject("invalid framework value type token");
                    } else if (type == Type{Kind::DateFormatInfo}) {
                        if ((ins.operand >> 24) != 1 ||
                            !runtime_type(module_, ins.operand & 0xffffffu, "DateTimeFormatInfo", "System.Globalization"))
                            reject("invalid date format type token");
                    } else if (type == Type{Kind::VoidType} || type == text || type == root_object ||
                               type == Type{Kind::Boolean}) {
                        const auto name = type == text ? "String" : type == root_object ? "Object" :
                                          type.kind == Kind::Boolean ? "Boolean" : "Void";
                        if ((ins.operand >> 24) != 1 || !runtime_type(module_, ins.operand & 0xffffffu, name)) {
                            reject("invalid primitive type token");
                        }
                    } else if (type == Type{Kind::NullableInt} || numeric_query::nullable_box(type) != Type{}) {
                        if (ins.operand >> 24 != 0x1b || source_token(ins) != ins.operand ||
                            module_.type(ins.operand) != type) reject("invalid nullable type handle");
                    } else if (type != integer) {
                        reject("invalid external type token");
                    }
                    push({{Kind::TypeHandle}});
                } else {
                    if (!plan_.data.count(ins.operand)) {
                        lookup(plan_.byte_data, ins.operand);
                        if (pc + 1 >= function_.code.size() || function_.code[pc + 1].op != 0x28)
                            reject("expected array initializer");
                        const auto& target = lookup(plan_.calls, function_.code[pc + 1].operand);
                        if (target.builtin != Builtin::RuntimeHelper ||
                            target.id != static_cast<uint32_t>(RuntimeHelperOp::InitializeArray))
                            reject("invalid array initializer");
                    }
                    push({{Kind::FieldHandle}});
                }
                break;
            case 0xfe1c: {
                const auto type = lookup(plan_.types, ins.operand);
                check_value_operand(ins, type);
                if (!boxable(type.kind) && !wide_box(type) &&
                    type.kind != Kind::Struct) {
                    reject("unsupported sizeof operand", 5);
                }
                push({integer});
                break;
            }
            default:
                memory(ins);
                break;
            }
        }
        edge(pc, pc + 1, Edge::Fallthrough);
    }

    const Module& module_;
    const Plan& plan_;
    const Function& function_;
    const Method& method_;
    const LinkedFunction* linked_;
    const InstanceBindings* bindings_;
    uint32_t projected_owner_;
    const Class* remote_owner_ = nullptr;
    uint32_t il_ = 0;
    std::set<uint32_t> addressed_locals_;
    uint32_t exception_ref_ = 0;
    size_t arguments_ = 0;
    std::vector<uint8_t> storage_tags_;
    std::vector<uint8_t> integer_variables_;
    bool native_result_ = false;
    std::map<uint32_t, bool> native_returns_;
    std::map<uint32_t, uint32_t> closed_calls_;
    std::map<uint32_t, uint32_t> closed_fields_;
    Directions parameters_;
    std::map<uint32_t, Directions> directions_;
    std::map<const Function*, Directions> closed_directions_;
    mutable std::map<uint32_t, uint32_t> struct_roots_;
    std::set<uint32_t> static_value_types_;
    size_t remaining_ = 2 * 1024 * 1024;
    std::vector<Type> declared_;
    std::set<uint32_t> checked_extensions_;
    std::optional<std::set<uint32_t>> thread_fields_;
    std::optional<bool> handle_only_;
    std::optional<bool> transfers_interpolation_;
    std::set<const LinkedFunction*> checked_i4_;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> constrained_;
    uint32_t continuation_ = 0;
    std::vector<Continuation> continuations_{{nullptr, {0, 0}}};
    std::map<std::pair<uint32_t, Path>, uint32_t> cleanup_ids_;
    std::map<Path, Entry> entries_;
    std::deque<Path> queue_;
    State state_;
};

std::shared_ptr<const FrameMap> verify_body(const Module& module, const Plan& plan,
                                            const Function& function, const LinkedFunction* linked,
                                            const InstanceBindings* bindings = nullptr, uint32_t projection = 0) {
    if (!function.method) {
        fail(0, 0, 3, "missing typed method");
    }
    Verifier verifier(module, plan, function, linked, bindings, projection);
    try {
        verifier.run();
        return verifier.frame_map();
    } catch (const metadata::ParseError& error) {
        fail(function.method->token, verifier.offset(), error.status, error.reason);
    } catch (const std::out_of_range&) {
        fail(function.method->token, verifier.offset(), 3, "invalid typed metadata index");
    }
}

}  // namespace

std::shared_ptr<const FrameMap> verify_instance_frame(const Module& module, const Plan& plan,
                                                      const Function& function,
                                                      const InstanceBindings& bindings,
                                                      uint32_t projected_owner) {
    return verify_body(module, plan, function, nullptr, &bindings, projected_owner);
}

void verify(const Module& module, const Plan& plan, const Function& function) {
    verify_frame(module, plan, function);
}

void verify_linked(const LinkedFunction& linked) {
    verify_linked_frame(linked);
}

std::shared_ptr<const FrameMap> verify_frame(const Module& module, const Plan& plan,
                                             const Function& function) {
    return verify_body(module, plan, function, nullptr);
}

std::shared_ptr<const FrameMap> verify_linked_frame(const LinkedFunction& linked) {
    if (!linked.module) fail(0, 0, 3, "missing linked module");
    try {
        return verify_body(*linked.module, linked.scope, linked.function, &linked);
    } catch (ir::Error& error) {
        if (!error.image) error.image = &linked.module->image;
        throw;
    }
}

}  // namespace novaclr::vm::typed
