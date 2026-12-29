#include "vm/typed/basic_runtime.h"
#include "vm/typed/atomic_access.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/ambient.h"
#include "vm/typed/array_handle.h"
#include "vm/typed/sync_primitive.h"
#include "vm/typed/plan.h"
#include "vm/typed/finalization.h"
#include "vm/typed/memory_statistics.h"
#include "vm/typed/handle_lifetime.h"

#include "vm/typed/root_bind.h"
#include "bcl/net10/calendar.h"
#include "bcl/net10/corelib.h"
#include "ir/intrinsic.h"
#include "vm/typed/hardware.h"
#include "vm/typed/isa_bind.h"
#include "vm/typed/vector_bind.h"
#include "vm/typed/single_buffer.h"
#include "metadata/assembly_refs.h"
#include "metadata/generic_constraints.h"
#include "metadata/member_ref.h"
#include "metadata/type_spec.h"
#include "vm/typed/appdomain.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/bit_collections.h"
#include "vm/typed/legacy_list.h"
#include "vm/typed/legacy_map.h"
#include "vm/typed/async_bind.h"
#include "vm/typed/array_callback.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/member_query.h"
#include "vm/typed/image_query.h"
#include "vm/typed/attribute_bind.h"
#include "vm/typed/io_record.h"
#include "vm/typed/json_bind.h"
#include "vm/typed/managed_stack.h"
#include "vm/typed/data_container.h"
#include "vm/typed/db_common.h"
#include "vm/typed/process_start.h"
#include "vm/typed/claims.h"
#include "vm/typed/design_services.h"
#include "vm/typed/annotation_bind.h"
#include "vm/typed/access_bind.h"
#include "vm/typed/certificate_bind.h"
#include "vm/typed/binary.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/bit_converter.h"
#include "vm/typed/composite.h"
#include "vm/typed/convert_value.h"
#include "vm/typed/split_span.h"
#include "vm/typed/path_value.h"
#include "vm/typed/string_join.h"
#include "vm/typed/reference_span.h"
#include "vm/typed/span_element.h"
#include "vm/typed/builder.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/char_span.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/color_value.h"
#include "vm/typed/complex_bind.h"
#include "vm/typed/trace_value.h"
#include "vm/typed/total_order.h"
#include "vm/typed/wide_members.h"
#include "vm/typed/big_integer_bind.h"
#include "vm/typed/json_document_bind.h"
#include "vm/typed/json_node_bind.h"
#include "vm/typed/json_stream_bind.h"
#include "vm/typed/json_serialize_bind.h"
#include "vm/typed/geometry.h"
#include "vm/typed/interop_methods.h"
#include "vm/typed/utf8_text.h"
#include "vm/typed/date_value.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/dependency_resolver.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/field_ref.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/component_convert.h"
#include "vm/typed/masked_text.h"
#include "vm/typed/design_command.h"
#include "vm/typed/interop_wrapper.h"
#include "vm/typed/db_null.h"
#include "vm/typed/emit_opcode.h"
#include "vm/typed/symbol_bind.h"
#include "vm/typed/table_bind.h"
#include "vm/typed/metadata_stream_bind.h"
#include "vm/typed/metadata_handle.h"
#include "vm/typed/interpolated.h"
#include "vm/typed/late_binding.h"
#include "vm/typed/linq.h"
#include "vm/typed/grouping.h"
#include "vm/typed/linked_linq_setops.h"
#include "vm/typed/list_value.h"
#include "vm/typed/int_map.h"
#include "vm/typed/math_scalar.h"
#include "vm/typed/sql_scalar.h"
#include "vm/typed/sql_instance.h"
#include "vm/typed/memory_manager.h"
#include "vm/typed/memory_view.h"
#include "vm/typed/native_integer.h"
#include "vm/typed/nullable.h"
#include "vm/typed/observer.h"
#include "vm/typed/regex_bind.h"
#include "vm/typed/global_text.h"
#include "vm/typed/web_encoder.h"
#include "vm/typed/rune.h"
#include "vm/typed/runtime_helper.h"
#include "vm/typed/checked_reference.h"
#include "vm/typed/segment.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/string_bind.h"
#include "vm/typed/strong_box.h"
#include "vm/typed/buffer_owner.h"
#include "vm/typed/byte_sequence.h"
#include "vm/typed/task_span.h"
#include "vm/typed/task_value.h"
#include "vm/typed/reflection_property.h"
#include "vm/typed/throw_bind.h"
#include "vm/typed/time_value.h"
#include "vm/typed/tuple_bind.h"
#include "vm/typed/uri_value.h"
#include "vm/typed/value_base.h"
#include "vm/typed/value_tuple.h"
#include "vm/typed/varargs.h"

#include <initializer_list>
#include <set>
#include <string_view>

namespace novaclr::vm::typed {
namespace {

constexpr uint32_t row_mask = 0x00ffffff;
constexpr uint32_t method_def = 0x06, member_ref = 0x0a, method_spec = 0x2b;
constexpr Type i32{Kind::I32}, object{Kind::Object}, array{Kind::Array}, string_type{Kind::String};
constexpr Type delegate{Kind::Delegate}, function{Kind::Function}, byref{Kind::ByRef};

Call span_call(const Module& module, uint32_t token, bool int_method_argument, uint32_t type_rid,
               std::string_view name, Shape shape) {
    // Only admit !!0 when it denotes Int32. A concrete Span<int> does not
    // depend on the calling method's generic arguments.
    const auto spec = metadata::read_type_spec(module.pe, module.tables, 0x1b000000 | type_rid,
                                               {0, int_method_argument ? 1u : 0u});
    using Element = metadata::ElementType;
    const auto& parts = spec.type.children;
    if (name == ".ctor" &&
        spec.type.kind == Element::GenericInst && parts.size() == 2 &&
        parts[0].kind == Element::ValueType && (parts[0].type_token >> 24) == 1 &&
        parts[1].kind == Element::U1) {
        const auto owner = parts[0].type_token & row_mask;
        const bool mutable_bytes = runtime_type(module, owner, "Span`1");
        const bool readonly_bytes = runtime_type(module, owner, "ReadOnlySpan`1");
        if (mutable_bytes || readonly_bytes) {
            const Type view{mutable_bytes ? Kind::ByteSpan : Kind::ReadOnlyByteSpan};
            if (shape.end({0x20, 1, 1, 0x1d, 0x13, 0}))
                return {{{}, {{Kind::ByteArray}}, true}, view, token, Builtin::SpanArrayCtor};
            if (shape.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8}))
                return {{{}, {{Kind::ByteArray}, i32, i32}, true}, view, token, Builtin::SpanArrayCtor};
        }
        if (mutable_bytes && shape.end({0x20, 2, 1, 0x0f, 1, 8})) {
            return {{{}, {{Kind::StackPtr}, i32}, true}, {Kind::ByteSpan}, token, Builtin::SpanPointerCtor};
        }
        if (readonly_bytes && shape.end({0x20, 2, 1, 0x0f, 1, 8})) {
            return {{{}, {{Kind::RvaBytes}, i32}, true}, {Kind::ReadOnlyByteSpan}, token, Builtin::RvaSpanCtor};
        }
    }
    if (spec.type.kind != Element::GenericInst || parts.size() != 2 ||
        parts[0].kind != Element::ValueType || (parts[0].type_token >> 24) != 1 ||
        (parts[1].kind != Element::I4 && parts[1].kind != Element::U4 &&
         parts[1].kind != Element::MethodVar && parts[1].kind != Element::ValueType &&
         numeric_span_array(static_cast<uint8_t>(parts[1].kind)) == Kind::Void)) {
        fail(token, 0, 5, "unsupported constructed receiver");
    }
    const uint32_t rid = parts[0].type_token & row_mask;
    const bool readonly = runtime_type(module, rid, "ReadOnlySpan`1");
    const auto span_name = readonly ? "ReadOnlySpan`1" : "Span`1";
    if (!readonly && !runtime_type(module, rid, span_name)) {
        fail(token, 0, 5, "unknown span identity");
    }
    if (readonly && name == ".ctor" &&
        (parts[1].kind == Element::I1 || parts[1].kind == Element::Boolean) &&
        shape.end({0x20, 2, 1, 0x0f, 1, 8})) {
        const auto elem = static_cast<uint32_t>(parts[1].kind);
        return {{{}, {{Kind::RvaBytes}, i32}, true}, {Kind::ReadOnlyNumericSpan, elem}, token,
                Builtin::RvaSpanCtor, elem};
    }
    const auto tag = static_cast<uint8_t>(parts[1].kind);
    Type cells{numeric_span_array(tag)};
    const bool numeric = cells.kind != Kind::Void;
    const bool unsigned_word = parts[1].kind == Element::U4;
    Type receiver = numeric ? Type{readonly ? Kind::ReadOnlyNumericSpan : Kind::NumericSpan, tag} :
                              Type{readonly ? Kind::ReadOnlySpan : Kind::Span, unsigned_word ? 9u : 0u};
    if (unsigned_word) cells = {Kind::U32Array};
    const bool named = parts[1].kind == Element::ValueType;
    if (named) {
        const auto id = parts[1].type_token & row_mask;
        if (parts[1].type_token >> 24 != 1 || !id ||
            module.tables.get(1, id, 0) != module.tables.get(1, rid, 0))
            fail(token, 0, 5, "invalid span element owner");
        const auto element = runtime_type(module, id, "Decimal") ? Kind::Decimal :
                             runtime_type(module, id, "Range") ? Kind::RangeValue :
                             runtime_type(module, id, "TimeSpan") ? Kind::TimeSpan : Kind::Void;
        receiver = value_span_type(element, readonly);
        cells = {value_span_array(receiver)};
        if (cells.kind == Kind::Void) fail(token, 0, 5, "unsupported span element");
    }
    // These views use the existing storage adapters only. Indexing, bounds,
    // length and slicing require a resolved CoreLib definition.
    if ((numeric || named || unsigned_word) && name != ".ctor" && name != "op_Implicit")
        fail(token, 0, 5, "unbound closed span member");
    const Type backing = cells.kind == Kind::Void ? array : cells;
    if (name == "get_Length" && shape.end({0x20, 0, 8})) {
        return {{i32, {}, true}, receiver, token, Builtin::SpanLength};
    }
    if (name == "get_IsEmpty" && shape.end({0x20, 0, 2})) {
        return {{i32, {}, true}, receiver, token, Builtin::SpanIsEmpty};
    }
    if (name == ".ctor") {
        if (!named && shape.end({0x20, 2, 1, 0x0f, 1, 8})) {
            return {{{}, {{Kind::StackPtr}, i32}, true}, receiver, token, Builtin::SpanPointerCtor};
        }
        if (shape.end({0x20, 1, 1, 0x1d, 0x13, 0})) {
            return {{{}, {backing}, true}, receiver, token, Builtin::SpanArrayCtor};
        }
        if (shape.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) {
            return {{{}, {backing, i32, i32}, true}, receiver, token, Builtin::SpanArrayCtor};
        }
    }
    if (name == "Slice") {
        // Require the result to retain the exact receiver's mutability and !0.
        for (uint8_t arity : {uint8_t{1}, uint8_t{2}}) {
            auto candidate = shape;
            if (candidate.take({0x20, arity, 0x15, 0x11}) && candidate.runtime(span_name) &&
                candidate.take({1, 0x13, 0, 8}) && (arity == 1 ? candidate.end() : candidate.end({8}))) {
                return {{receiver, std::vector<Type>(arity, i32), true}, receiver, token, Builtin::SpanSlice};
            }
        }
    }
    if (name == "get_Item" && shape.take({0x20, 1}) &&
        (!readonly || (shape.take({0x1f}) && shape.runtime("InAttribute", "System.Runtime.InteropServices"))) &&
        shape.end({0x10, 0x13, 0, 8})) {
        return {{byref, {i32}, true}, receiver, token, Builtin::SpanItem};
    }
    if (name == "op_Implicit" && shape.take({0, 1, 0x15, 0x11})) {
        auto from_array = shape;
        if (from_array.runtime(span_name) && from_array.end({1, 0x13, 0, 0x1d, 0x13, 0})) {
            return {{receiver, {backing}, false}, receiver, token,
                    readonly ? Builtin::ArrayToReadOnlySpan : Builtin::ArrayToSpan};
        }
        // This conversion is declared on Span<T> and is one-way.
        if (!readonly && shape.runtime("ReadOnlySpan`1") && shape.take({1, 0x13, 0, 0x15, 0x11}) &&
            shape.runtime("Span`1") && shape.end({1, 0x13, 0})) {
            const Type result = named ? value_span_type(receiver.kind == Kind::RangeSpan ? Kind::RangeValue :
                                                         static_cast<Kind>(receiver.token), true) :
                                numeric ? Type{Kind::ReadOnlyNumericSpan, tag} :
                                          Type{Kind::ReadOnlySpan, unsigned_word ? 9u : 0u};
            if (result.kind == Kind::Void) fail(token, 0, 5, "unavailable readonly span projection");
            return {{result, {receiver}, false}, receiver, token, Builtin::SpanToReadOnlySpan};
        }
    }
    fail(token, 0, 5, "unbound span signature");
}

// Check the exact enum in metadata. Its supported value, Ordinal, is checked
// at invocation because a StringComparison argument need not be a constant.
bool comparison(Shape shape, std::initializer_list<uint8_t> prefix) {
    return shape.take(prefix) && shape.take({0x11}) && shape.runtime("StringComparison") && shape.end();
}

Call string_call(uint32_t token, std::string_view name, Shape shape) {
    if (name == "get_Length" && shape.end({0x20, 0, 8})) {
        return {{i32, {}, true}, string_type, token, Builtin::StringLength};
    }
    if (name == "get_Chars" && shape.end({0x20, 1, 3, 8})) {
        return {{i32, {i32}, true}, string_type, token, Builtin::StringChar};
    }
    if ((name == "op_Equality" || name == "op_Inequality" || name == "Equals") &&
        shape.end({0, 2, 2, 0x0e, 0x0e})) {
        const auto op = name == "Equals" ? Builtin::StringEquals :
                        name == "op_Equality" ? Builtin::StringEqual : Builtin::StringNotEqual;
        return {{i32, {string_type, string_type}, false}, string_type, token, op};
    }
    if (name == "Substring" || name == "Remove") {
        const auto op = name == "Substring" ? Builtin::StringSubstring : Builtin::StringRemove;
        if (shape.end({0x20, 1, 0x0e, 8})) {
            return {{string_type, {i32}, true}, string_type, token, op};
        }
        if (shape.end({0x20, 2, 0x0e, 8, 8})) {
            return {{string_type, {i32, i32}, true}, string_type, token, op};
        }
    }
    if (name == "Insert" && shape.end({0x20, 2, 0x0e, 8, 0x0e})) {
        return {{string_type, {i32, string_type}, true}, string_type, token, Builtin::StringInsert};
    }
    if (name == "PadLeft" || name == "PadRight") {
        const auto op = name == "PadLeft" ? Builtin::StringPadLeft : Builtin::StringPadRight;
        if (shape.end({0x20, 1, 0x0e, 8})) {
            return {{string_type, {i32}, true}, string_type, token, op};
        }
        if (shape.end({0x20, 2, 0x0e, 8, 3})) {
            return {{string_type, {i32, i32}, true}, string_type, token, op};
        }
    }
    if (name == "Trim" || name == "TrimStart" || name == "TrimEnd") {
        const auto op = name == "Trim" ? Builtin::StringTrim :
                        name == "TrimStart" ? Builtin::StringTrimStart : Builtin::StringTrimEnd;
        if (shape.end({0x20, 0, 0x0e})) {
            return {{string_type, {}, true}, string_type, token, op};
        }
        if (shape.end({0x20, 1, 0x0e, 3})) {
            return {{string_type, {i32}, true}, string_type, token, op};
        }
    }
    if (name == "CompareOrdinal") {
        // The two-String overload requires its linked CoreLib body.
        if (shape.end({0, 5, 8, 0x0e, 8, 0x0e, 8, 8})) {
            return {{i32, {string_type, i32, string_type, i32, i32}, false},
                    string_type, token, Builtin::StringCompareOrdinal};
        }
    }
    if (name == "Compare") {
        if (comparison(shape, {0, 3, 8, 0x0e, 0x0e})) {
            return {{i32, {string_type, string_type, i32}, false}, string_type, token, Builtin::StringCompare};
        }
        if (comparison(shape, {0, 6, 8, 0x0e, 8, 0x0e, 8, 8})) {
            return {{i32, {string_type, i32, string_type, i32, i32, i32}, false},
                    string_type, token, Builtin::StringCompare};
        }
    }
    if (name == "IndexOf" || name == "LastIndexOf") {
        const auto op = name == "IndexOf" ? Builtin::StringIndexOf : Builtin::StringLastIndexOf;
        if (shape.end({0x20, 1, 8, 3})) {
            return {{i32, {i32}, true}, string_type, token, op};
        }
        // The Char overloads with explicit bounds require the linked CoreLib body.
        const auto text_op = name == "IndexOf" ? Builtin::StringIndexOfString : Builtin::StringLastIndexOfString;
        if (comparison(shape, {0x20, 2, 8, 0x0e})) {
            return {{i32, {string_type, i32}, true}, string_type, token, text_op};
        }
        if (comparison(shape, {0x20, 3, 8, 0x0e, 8})) {
            return {{i32, {string_type, i32, i32}, true}, string_type, token, text_op};
        }
        if (comparison(shape, {0x20, 4, 8, 0x0e, 8, 8})) {
            return {{i32, {string_type, i32, i32, i32}, true}, string_type, token, text_op};
        }
    }
    if (name == "Concat") {
        if (shape.end({0, 2, 0x0e, 0x0e, 0x0e})) {
            return {{string_type, {string_type, string_type}, false}, string_type, token, Builtin::StringConcat};
        }
        if (shape.end({0, 3, 0x0e, 0x0e, 0x0e, 0x0e})) {
            return {{string_type, std::vector<Type>(3, string_type), false}, string_type, token, Builtin::StringConcat};
        }
        if (shape.end({0, 4, 0x0e, 0x0e, 0x0e, 0x0e, 0x0e})) {
            return {{string_type, std::vector<Type>(4, string_type), false}, string_type, token, Builtin::StringConcat};
        }
    }
    if (name == "Equals") {
        if (shape.end({0x20, 1, 2, 0x0e})) {
            return {{i32, {string_type}, true}, string_type, token, Builtin::StringInstanceEquals};
        }
        if (comparison(shape, {0x20, 2, 2, 0x0e})) {
            return {{i32, {string_type, i32}, true}, string_type, token, Builtin::StringEqualsOrdinal};
        }
        if (comparison(shape, {0, 3, 2, 0x0e, 0x0e})) {
            return {{i32, {string_type, string_type, i32}, false}, string_type, token, Builtin::StringEqualsOrdinal};
        }
    }
    if ((name == "StartsWith" || name == "EndsWith") && shape.end({0x20, 1, 2, 3})) {
        return {{i32, {i32}, true}, string_type, token,
                name == "StartsWith" ? Builtin::StringStartsWithChar : Builtin::StringEndsWithChar};
    }
    if ((name == "StartsWith" || name == "EndsWith") && comparison(shape, {0x20, 2, 2, 0x0e})) {
        return {{i32, {string_type, i32}, true}, string_type, token,
                name == "StartsWith" ? Builtin::StringStartsWith : Builtin::StringEndsWith};
    }
    if (name == "Contains") {
        // Contains(String) is owned by the typed IL binder.
        if (shape.end({0x20, 1, 2, 3})) {
            return {{i32, {i32}, true}, string_type, token, Builtin::StringContainsChar};
        }
        if (comparison(shape, {0x20, 2, 2, 0x0e})) {
            return {{i32, {string_type, i32}, true}, string_type, token, Builtin::StringContainsOrdinal};
        }
        if (comparison(shape, {0x20, 2, 2, 3})) {
            return {{i32, {i32, i32}, true}, string_type, token, Builtin::StringContainsCharOrdinal};
        }
    }
    if (name == "Replace") {
        if (shape.end({0x20, 2, 0x0e, 0x0e, 0x0e})) {
            return {{string_type, {string_type, string_type}, true}, string_type, token, Builtin::StringReplace};
        }
        if (shape.end({0x20, 2, 0x0e, 3, 3})) {
            return {{string_type, {i32, i32}, true}, string_type, token, Builtin::StringReplaceChar};
        }
    }
    if (name == "ToString" && shape.end({0x20, 0, 0x0e})) {
        return {{string_type, {}, true}, string_type, token, Builtin::StringToString};
    }
    fail(token, 0, 5, "unbound string signature");
}

Call array_call(uint32_t token, std::string_view name, Shape shape) {
    // Match every System.Array reference, including its assembly scope.
    // Only Clear accepts an erased System.Array here. Copy and Reverse require vectors.
    if (name == "Copy") {
        auto simple = shape;
        if (simple.take({0, 3, 1, 0x12}) && simple.runtime("Array") &&
            simple.take({0x12}) && simple.runtime("Array") && simple.end({8})) {
            return {{{}, {array, array, i32}, false}, array, token, Builtin::ArrayCopy};
        }
        if (shape.take({0, 5, 1, 0x12}) && shape.runtime("Array") &&
            shape.take({8, 0x12}) && shape.runtime("Array") && shape.end({8, 8})) {
            return {{{}, {array, i32, array, i32, i32}, false}, array, token, Builtin::ArrayCopy};
        }
    }
    if (name == "Clear" || name == "Reverse") {
        const auto op = name == "Clear" ? Builtin::ArrayClear : Builtin::ArrayReverse;
        const auto target = op == Builtin::ArrayClear ? Type{Kind::SystemArray} : array;
        auto simple = shape;
        if (simple.take({0, 1, 1, 0x12}) && simple.runtime("Array") && simple.end()) {
            return {{{}, {target}, false}, array, token, op};
        }
        if (shape.take({0, 3, 1, 0x12}) && shape.runtime("Array") && shape.end({8, 8})) {
            return {{{}, {target, i32, i32}, false}, array, token, op};
        }
    }
    fail(token, 0, 5, "unbound array signature");
}

#include "vm/typed/numeric_query_bind.inc"

Call linq_call(const Module& module, uint32_t token, uint32_t type, std::string_view name,
               Shape shape, bool instantiated) {
    constexpr std::string_view assembly =
        "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (!assembly_type_ref(module, type, "Enumerable", "System.Linq", assembly)) {
        fail(token, 0, 5, "unexpected Enumerable assembly");
    }
    // Keep the enumerable parameter distinct from an array result.
    const auto bind = [token](LinqOp op, bool extra = false) -> Call {
        if (extra) {
            return {{i32, {{Kind::IntEnumerable}, i32}, false}, {}, token, Builtin::LinqArray, static_cast<uint32_t>(op)};
        }
        return {{i32, {{Kind::IntEnumerable}}, false}, {}, token, Builtin::LinqArray, static_cast<uint32_t>(op)};
    };
    constexpr auto ns = "System.Collections.Generic";
    if (!instantiated) {
        // This signature keeps the original contiguous array profile. A
        // linked Sum call can also receive an exact deferred Int64 query.
        // Verification handles that narrow case without making it an array.
        auto wide = shape;
        const bool average = name == "Average";
        const uint8_t result = average ? 0x0d : 0x0a;
        if ((average || name == "Sum" || name == "Min" || name == "Max") &&
            wide.take({0, 1, result, 0x15, 0x12}) && wide.runtime("IEnumerable`1", ns) &&
            wide.end({1, 0x0a})) {
            const auto op = average ? LinqOp::LongAverage : name == "Sum" ? LinqOp::LongSum :
                name == "Min" ? LinqOp::LongMin : LinqOp::LongMax;
            return {{{average ? Kind::F64 : Kind::I64}, {{Kind::LongArray}}, false}, {}, token,
                    Builtin::LinqArray, static_cast<uint32_t>(op)};
        }
        if (name == "Average" && shape.take({0, 1, 0x0d, 0x15, 0x12}) &&
            shape.runtime("IEnumerable`1", ns) && shape.end({1, 8})) {
            return {{{Kind::F64}, {{Kind::IntEnumerable}}, false}, {}, token, Builtin::LinqArray,
                    static_cast<uint32_t>(LinqOp::Average)};
        }
        // The non-generic overloads reference I4 directly. Min and Max
        // also have separately checked generic definitions.
        if (shape.take({0, 1, 8, 0x15, 0x12}) &&
            shape.runtime("IEnumerable`1", ns) && shape.end({1, 8})) {
            if (name == "Sum") return bind(LinqOp::Sum);
            if (name == "Min") return bind(LinqOp::Min);
            if (name == "Max") return bind(LinqOp::Max);
        }
        fail(token, 0, 5, "unsupported or open Enumerable call");
    }
    // bind_call has checked the single MethodSpec argument is exactly I4.
    if (name == "Cast" || name == "OfType" || name == "Take") {
        const auto sequence = [&]() {
            return shape.take({0x15, 0x12}) && shape.runtime("IEnumerable`1", ns) &&
                   shape.take({1, 0x1e, 0});
        };
        constexpr Type input{Kind::IntEnumerable};
        if (name != "Take" && shape.take({0x10, 1, 1}) && sequence() && shape.take({0x12}) &&
            shape.runtime("IEnumerable", "System.Collections") && shape.end()) {
            // Accept only sources already verified as IEnumerable<int>. Both
            // operators preserve that instance for the non-nullable element.
            return {{input, {input}, false}, {}, token, Builtin::LinqArray,
                    static_cast<uint32_t>(LinqOp::CheckedEnumerable)};
        }
        if (name == "Take" && shape.take({0x10, 1, 2}) && sequence() && sequence() &&
            shape.take({0x11}) && shape.runtime("Range") && shape.end()) {
            return {{input, {input, {Kind::RangeValue}}, false}, {}, token, Builtin::LinqArray,
                    static_cast<uint32_t>(LinqOp::TakeRange)};
        }
        fail(token, 0, 5, "unsupported Enumerable conversion or slice");
    }
    // The second parameter can be a literal I4 index or a generic !!0
    // value. Matching the raw declaration keeps System.Index, predicates,
    // comparers and selectors out even when their arity happens to agree.
    if (name == "LongCount" || name == "ToArray" || name == "SequenceEqual" ||
        name == "TryGetNonEnumeratedCount") {
        const auto sequence = [&]() {
            return shape.take({0x15, 0x12}) && shape.runtime("IEnumerable`1", ns) &&
                   shape.take({1, 0x1e, 0});
        };
        if (name == "LongCount" && shape.take({0x10, 1, 1, 0x0a}) && sequence() && shape.end()) {
            return {{{Kind::I64}, {{Kind::IntEnumerable}}, false}, {}, token, Builtin::LinqArray,
                    static_cast<uint32_t>(LinqOp::LongCount)};
        }
        if (name == "ToArray" && shape.take({0x10, 1, 1, 0x1d, 0x1e, 0}) && sequence() && shape.end()) {
            return {{array, {{Kind::IntEnumerable}}, false}, {}, token, Builtin::LinqArray,
                    static_cast<uint32_t>(LinqOp::ToArray)};
        }
        if (shape.take({0x10, 1, 2, 2}) && sequence()) {
            if (name == "SequenceEqual" && sequence() && shape.end()) {
                return {{i32, {{Kind::IntEnumerable}, {Kind::IntEnumerable}}, false}, {}, token, Builtin::LinqArray,
                        static_cast<uint32_t>(LinqOp::SequenceEqual)};
            }
            if (name == "TryGetNonEnumeratedCount" && shape.end({0x10, 8})) {
                return {{i32, {{Kind::IntEnumerable}, {Kind::ByRef}}, false}, {}, token, Builtin::LinqArray,
                        static_cast<uint32_t>(LinqOp::TryGetNonEnumeratedCount)};
            }
        }
        fail(token, 0, 5, "unsupported Enumerable signature");
    }
    enum class Extra { None, Value, Index };
    static constexpr struct {
        std::string_view name;
        LinqOp op;
        Extra extra = Extra::None;
    } methods[] = {
        {"First", LinqOp::First}, {"Last", LinqOp::Last}, {"Single", LinqOp::Single},
        {"Count", LinqOp::Count}, {"Any", LinqOp::Any},
        {"FirstOrDefault", LinqOp::FirstOrDefault}, {"LastOrDefault", LinqOp::LastOrDefault},
        {"SingleOrDefault", LinqOp::SingleOrDefault},
        {"FirstOrDefault", LinqOp::FirstOrDefault, Extra::Value},
        {"LastOrDefault", LinqOp::LastOrDefault, Extra::Value},
        {"SingleOrDefault", LinqOp::SingleOrDefault, Extra::Value},
        {"Contains", LinqOp::Contains, Extra::Value},
        {"ElementAt", LinqOp::ElementAt, Extra::Index},
        {"ElementAtOrDefault", LinqOp::ElementAtOrDefault, Extra::Index},
        {"Min", LinqOp::Min}, {"Max", LinqOp::Max}
    };
    for (const auto& method : methods) {
        if (name != method.name) continue;
        auto candidate = shape;
        const uint8_t count = method.extra == Extra::None ? 1 : 2;
        if (!candidate.take({0x10, 1, count})) continue;
        const bool boolean = method.op == LinqOp::Any || method.op == LinqOp::Contains;
        const bool result = boolean ? candidate.take({2}) :
                            method.op == LinqOp::Count ? candidate.take({8}) : candidate.take({0x1e, 0});
        if (!result || !candidate.take({0x15, 0x12}) || !candidate.runtime("IEnumerable`1", ns) ||
            !candidate.take({1, 0x1e, 0})) {
            break;
        }
        if ((method.extra == Extra::None && candidate.end()) ||
            (method.extra == Extra::Value && candidate.end({0x1e, 0})) ||
            (method.extra == Extra::Index && candidate.end({8}))) {
            return bind(method.op, count == 2);
        }
        break;
    }
    fail(token, 0, 5, "unsupported Enumerable MethodSpec");
}

Call generic_array_call(uint32_t token, std::string_view name, Shape shape) {
    if (name == "Empty" && shape.end({0x10, 1, 0, 0x1d, 0x1e, 0})) {
        return {{array, {}, false}, array, token, Builtin::ArrayEmpty};
    }
    if (name == "Reverse") {
        if (shape.end({0x10, 1, 1, 1, 0x1d, 0x1e, 0})) {
            return {{{}, {array}, false}, array, token, Builtin::ArrayReverse};
        }
        if (shape.end({0x10, 1, 3, 1, 0x1d, 0x1e, 0, 8, 8})) {
            return {{{}, {array, i32, i32}, false}, array, token, Builtin::ArrayReverse};
        }
    }
    if (name == "Fill" || name == "IndexOf" || name == "LastIndexOf") {
        const bool fill = name == "Fill";
        const uint8_t result = fill ? 1 : 8;
        const auto op = fill ? Builtin::ArrayFill :
                        name == "IndexOf" ? Builtin::ArrayIndexOf : Builtin::ArrayLastIndexOf;
        const Type output = fill ? Type{} : i32;
        if (shape.end({0x10, 1, 2, result, 0x1d, 0x1e, 0, 0x1e, 0})) {
            return {{output, {array, i32}, false}, array, token, op};
        }
        if (!fill && shape.end({0x10, 1, 3, result, 0x1d, 0x1e, 0, 0x1e, 0, 8})) {
            return {{output, {array, i32, i32}, false}, array, token, op};
        }
        if (shape.end({0x10, 1, 4, result, 0x1d, 0x1e, 0, 0x1e, 0, 8, 8})) {
            return {{output, {array, i32, i32, i32}, false}, array, token, op};
        }
    }
    fail(token, 0, 5, "unsupported Array MethodSpec");
}

bool int_comparer_argument(const Module& module, const metadata::TypeNode& argument) {
    using Element = metadata::ElementType;
    if (argument.kind != Element::GenericInst || argument.children.size() != 2) return false;
    const auto& open = argument.children[0];
    return open.kind == Element::Class && (open.type_token >> 24) == 1 &&
           argument.children[1].kind == Element::I4 &&
           runtime_type(module, open.type_token & row_mask, "IComparer`1", "System.Collections.Generic");
}

Call external_call(const Module& module, uint32_t token, uint32_t caller, uint32_t method_arity,
                   bool int_context, uint8_t argument_tag = 0, uint32_t argument_token = 0,
                   bool int_comparer = false, bool forwarding_exception = false) {
    const auto& tables = module.tables;
    const uint32_t rid = token & row_mask;
    const uint32_t parent = tables.get(member_ref, rid, 0);
    const auto name = tables.string(tables.get(member_ref, rid, 1));
    const auto blob = tables.blob(tables.get(member_ref, rid, 2));
    Shape shape(module, blob);
    const bool instantiated = method_arity != 0;
    const BindingRequest request{module, token, caller, parent, name, shape, instantiated,
                                 int_context, method_arity, argument_tag, argument_token, int_comparer,
                                 forwarding_exception};
    Call result;
    if (int_comparer) {
        if ((name == "Sort" || name == "BinarySearch") && bind_spans(request, result)) return result;
        fail(token, 0, 5, "unsupported comparer method");
    }
    if (metric::bind(request, result)) return result;
    if (bind_memory_statistics(request, result)) return result;
    if (bind_handle_lifetime(request, result)) return result;
    if (bind_hardware(request, result)) return result;
    if (numeric_terminal(request, result)) return result;
    if (bind_isa(request, result)) return result;
    if (json_ser::bind(request, result)) return result;
    if (json_tree::bind(request, result)) return result;
    if (json_scan::bind(request, result)) return result;
    if (bind_vector(request, result)) return result;
    if (buffer_owner::bind(request, result)) return result;
    if (byte_sequence::bind(request, result)) return result;
    if (GeometryBridge::bind(request, result)) return result;
    if (SingleBuffer::bind(request, result)) return result;
    if (masked_text::bind(request, result)) return result;
    if (component_convert::bind(request, result)) return result;
    if (utf8_text::bind(request, result)) return result;
    if (design::bind(request, result)) return result;
    if (wrapper::bind(request, result)) return result;
    if (emit::bind(request, result)) return result;
    if (complex_number::bind(request, result)) return result;
    if (table_types::bind(request, result)) return result;
    if (symbols::bind(request, result)) return result;
    if (symbols::bind_stream(request, result)) return result;
    if (metadata_handle::bind(request, result)) return result;
    if (total_order::bind(request, result)) return result;
    if (wide_members::bind(request, result)) return result;
    if (big_integer::bind(request, result)) return result;
    if (instantiated && bind_math_scalar(request, result)) return result;
    if (instantiated && relational::bind_field_access(request, result)) return result;
    if (bind_atomic_access(request, result)) return result;
    if (ambient::bind(request, result)) return result;
    if (sync_primitive::bind(request, result)) return result;
    // Keep primitive and named substitutions separate from the Int32-only
    // binders below. A miss must never fall through to their normalized types.
    using Element = metadata::ElementType;
    const auto element = static_cast<Element>(argument_tag);
    if (method_arity <= 1 && (!instantiated ||
        (element >= Element::Boolean && element <= Element::String) || element == Element::Object ||
        element == Element::NativeInt || element == Element::NativeUInt) &&
        bind_runtime_helper(request, result)) return result;
    if (method_arity <= 1 && basic_runtime::bind(request, result)) return result;
    if (instantiated && element != Element::I4) {
        if (element == Element::U1 && method_arity == 1 && bind_memory_view(request, result)) return result;
        if (element == Element::U1 &&
            (method_arity == 1 || (method_arity == 2 && (name == "Sort" || name == "BinarySearch"))) &&
            bind_spans(request, result)) return result;
        if (method_arity == 1) {
            if (name == "CreateSpan" && element != Element::U4 && (parent & 7) == 1 &&
                runtime_type(module, parent >> 3, "RuntimeHelpers", "System.Runtime.CompilerServices")) {
                auto create_shape = shape;
                if (create_shape.take({0x10, 1, 1, 0x15, 0x11}) && create_shape.runtime("ReadOnlySpan`1") &&
                    create_shape.take({1, 0x1e, 0, 0x11}) && create_shape.runtime("RuntimeFieldHandle") &&
                    create_shape.end()) {
                    const auto span_result = inline_buffer_span(argument_tag, true);
                    if (span_result != Type{} && argument_tag != 14 && argument_tag != 28)
                        return {{span_result, {{Kind::FieldHandle}}, false}, {}, token, Builtin::CreateSpan, argument_tag};
                }
            }
            if (element >= Element::Char && element <= Element::R8 && bind_decimal(request, result)) return result;
            if (element == Element::GenericInst && bind_grouping(request, result)) return result;
            if (element == Element::GenericInst &&
                (name == "BindDelegate" || name == "CacheTarget" || name == "Lambda") &&
                bind_dynamic(request, result)) return result;
            if (element == Element::ValueType && bind_enum(request, result)) return result;
            if (element == Element::Char && bind_span_split(request, result)) return result;
            if (element == Element::Char && (bind_char_span(request, result) || bind_memory_view(request, result))) {
                return result;
            }
            if (element == Element::Object && bind_memory_view(request, result)) {
                return result;
            }
            if (element == Element::String && name == "CastUp" && bind_reference_span(request, result)) {
                return result;
            }
            if (element == Element::String && annotations::bind_names(request, result)) return result;
            if (element == Element::String && (name == "Join" || name == "Concat") &&
                bind_uri_value(request, result)) return result;
            if (element == Element::String && (bind_strings(request, result) || bind_dynamic(request, result))) {
                return result;
            }
            if (element >= Element::Boolean && element <= Element::String && bind_interpolated(request, result)) {
                return result;
            }
        }
        fail(token, 0, 5, "unsupported MethodSpec substitution");
    }
    // Each multi-argument binding must match the MethodSpec arity to the
    // MemberRef signature before substituting the verified Int32 arguments.
    if (method_arity > 8) {
        if (request.runtime_owner("TupleExtensions") &&
            (name == "ToTuple" || name == "ToValueTuple" || name == "Deconstruct") &&
            (bind_value_tuple(request, result) || bind_tuple(request, result))) {
            return result;
        }
        fail(token, 0, 5, "unsupported long tuple projection");
    }
    if (array_handle::bind(request, result)) return result;
    if (bind_value_tuple(request, result) || bind_tuple(request, result) ||
        bind_array_callback(request, result) || bind_array_extension(request, result) ||
        bind_spans(request, result) || bind_linq_value(request, result) ||
        linq_setops::bind_interface_call(request, result)) {
        return result;
    }
    if (bind_bit_collections(request, result)) return result;
    if (root_bind::bind(request, result)) return result;
    if (bind_int_map(request, result)) return result;
    if (bind_legacy_list(request, result)) return result;
    if (bind_legacy_map(request, result)) return result;
    if (method_arity <= 3 && bind_composite(request, result)) return result;
    if (name == "FromAsync" && method_arity <= 4 && bind_task_value(request, result)) return result;
    if (method_arity > 1) fail(token, 0, 5, "unsupported external method arity");
    if (bind_span_split(request, result) || bind_path_value(request, result) || bind_string_join(request, result) ||
        bind_task_value(request, result) || bind_list_value(request, result) ||
        bind_decimal(request, result)) return result;
    if (!instantiated &&
        (bind_reference_span(request, result) || bind_strong_box(request, result) ||
         bind_memory_manager(request, result) || bind_observer(request, result) ||
         db_common::bind(request, result) ||
         db_null::bind(request, result) ||
         bind_convert_value(request, result) || bind_uri_value(request, result) ||
         bind_async_operation(request, result) || bind_time_value(request, result) ||
         trace_value::bind(request, result) ||
         bind_guid_value(request, result) ||
         sql::bind(request, result) ||
         sql::bind_instance(request, result) ||
         bind_color(request, result) || bind_geometry(request, result) || bind_date_value(request, result) || bind_task_span(request, result) ||
         interop_record::method(request, result) ||
         bind_dependency_resolver(request, result) ||
         member_query::bind(request, result) || image_query::bind(request, result) ||
         bind_appdomain(request, result) || bind_assembly_context(request, result) ||
         bind_late_binding(request, result) || bind_varargs(request, result) ||
         bind_dynamic(request, result) || bind_field_ref(request, result) || bind_value_base(request, result) ||
         bind_char_span(request, result) || bind_enum(request, result) ||
         regex_bcl::bind(request, result) ||
         global_text::bind(request, result) ||
         web_encoder::bind(request, result) ||
         bind_bit_converter(request, result) || bind_buffer(request, result) || bind_rune(request, result) ||
         bind_binary(request, result) || bind_segment(request, result))) {
        return result;
    }
    if (bind_builder(request, result) || bind_array_view(request, result) ||
        bind_memory_view(request, result) || bind_nullable(request, result) ||
        bind_interpolated(request, result) || bind_strings(request, result) || bind_char(request, result) ||
        bind_delegate(request, result) || bind_attribute(request, result) ||
        io_record::bind(request, result) ||
        json_dom::bind(request, result) ||
        json_write::bind(request, result) ||
        managed_stack::bind(request, result) ||
        relational::bind(request, result) ||
        process_start::bind(request, result) ||
        claims::bind(request, result) ||
        component_model::bind(request, result) ||
        annotations::bind(request, result) ||
        access_model::bind(request, result) ||
        cert_data::bind(request, result) ||
        bind_native_integer(request, result) || bind_throw_helper(request, result)) {
        return result;
    }
    if (!instantiated && (parent & 7) == 4) {
        return span_call(module, token, int_context && generic_caller(module, caller), parent >> 3, name, shape);
    }
    if ((parent & 7) != 1) {
        fail(token, 0, 5, "unsupported MemberRef parent");
    }
    const uint32_t type = parent >> 3;
    if (tables.string(tables.get(1, type, 1)) == "Enumerable" &&
        tables.string(tables.get(1, type, 2)) == "System.Linq") {
        return linq_call(module, token, type, name, shape, instantiated);
    }
    if (instantiated) {
        // Only bind after MethodSpec has supplied the single Int32 argument.
        if (runtime_type(module, type, "Array")) {
            return generic_array_call(token, name, shape);
        }
        if (name == "CreateSpan" && runtime_type(module, type, "RuntimeHelpers", "System.Runtime.CompilerServices") &&
            shape.take({0x10, 1, 1, 0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") &&
            shape.take({1, 0x1e, 0, 0x11}) && shape.runtime("RuntimeFieldHandle") && shape.end()) {
            return {{{Kind::ReadOnlySpan}, {{Kind::FieldHandle}}, false}, {}, token, Builtin::CreateSpan};
        }
        fail(token, 0, 5, "unsupported external MethodSpec");
    }
    if (runtime_type(module, type, "GCHandle", "System.Runtime.InteropServices")) {
        const auto handle = bind_gc_handle(token, name, shape);
        if (handle.builtin != Builtin::None) return handle;
    }
    if (runtime_type(module, type, "GC")) {
        const auto extended = bind_gc_operation(token, name, shape);
        if (extended.builtin != Builtin::None) return extended;
        if ((name == "Collect" || name == "WaitForPendingFinalizers") && shape.end({0, 0, 1})) {
            return {{{}, {}, false}, {}, token,
                    name == "Collect" ? Builtin::GCCollect : Builtin::GCWaitForPendingFinalizers};
        }
        if (name == "Collect" && shape.end({0, 1, 1, 8})) {
            return {{{}, {i32}, false}, {}, token, Builtin::GCCollect};
        }
        if (name == "get_MaxGeneration" && shape.end({0, 0, 8})) {
            return {{i32, {}, false}, {}, token, Builtin::GCMaxGeneration};
        }
        if (name == "GetGeneration" && shape.end({0, 1, 8, 0x1c})) {
            return {{i32, {object}, false}, {}, token, Builtin::GCGetGeneration};
        }
        if (name == "CollectionCount" && shape.end({0, 1, 8, 8})) {
            return {{i32, {i32}, false}, {}, token, Builtin::GCCollectionCount};
        }
        if ((name == "SuppressFinalize" || name == "ReRegisterForFinalize" || name == "KeepAlive") &&
            shape.end({0, 1, 1, 0x1c})) {
            const auto op = name == "KeepAlive" ? Builtin::GCKeepAlive :
                            name == "SuppressFinalize" ? Builtin::GCSuppressFinalize :
                            Builtin::GCReRegisterForFinalize;
            return {{{}, {object}, false}, {}, token, op};
        }
    }
    if (runtime_type(module, type, "Object")) {
        if (name == "Finalize" && shape.end({0x20, 0, 1})) {
            return {{{}, {}, true}, object, token, Builtin::ObjectFinalize};
        }
        if (name == ".ctor" && shape.end({0x20, 0, 1})) {
            return {{{}, {}, true}, object, token, Builtin::ObjectCtor};
        }
        if ((name == "ReferenceEquals" || name == "Equals") && shape.end({0, 2, 2, 0x1c, 0x1c})) {
            return {{i32, {object, object}, false}, object, token,
                    name == "ReferenceEquals" ? Builtin::ObjectReferenceEquals : Builtin::ObjectStaticEquals};
        }
        if (name == "MemberwiseClone" && shape.end({0x20, 0, 0x1c})) {
            return {{object, {}, true}, object, token, Builtin::ObjectMemberwiseClone};
        }
        if (name == "GetType" && shape.take({0x20, 0, 0x12}) && shape.runtime("Type") && shape.end()) {
            return {{{Kind::RuntimeType}, {}, true}, object, token, Builtin::ObjectGetType};
        }
        // The same virtual Equals slot is used by delegates and ordinary
        // objects. The receiver's actual type selects the implementation.
        if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
            return {{i32, {object}, true}, object, token, Builtin::ObjectEquals};
        }
        // The verifier narrows this base ToString slot to string receivers.
        if (name == "ToString" && shape.end({0x20, 0, 0x0e})) {
            return {{string_type, {}, true}, string_type, token, Builtin::StringToString};
        }
    }
    if (runtime_type(module, type, "TypedReference")) {
        constexpr Type reference{Kind::TypedRef};
        if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
            return {{i32, {object}, true}, reference, token, Builtin::TypedReferenceEquals};
        }
        if (name == "GetHashCode" && shape.end({0x20, 0, 8})) {
            return {{i32, {}, true}, reference, token, Builtin::TypedReferenceHashCode};
        }
        if (name == "ToObject" && shape.end({0, 1, 0x1c, 0x16})) {
            return {{object, {reference}, false}, {}, token, Builtin::TypedReferenceToObject};
        }
        if (name == "GetTargetType" && shape.take({0, 1, 0x12}) &&
            shape.runtime("Type") && shape.end({0x16})) {
            return {{{Kind::RuntimeType}, {reference}, false}, {}, token, Builtin::TypedReferenceGetTargetType};
        }
        if (name == "TargetTypeToken" && shape.take({0, 1, 0x11}) &&
            shape.runtime("RuntimeTypeHandle") && shape.end({0x16})) {
            return {{{Kind::TypeHandle}, {reference}, false}, {}, token, Builtin::TypedReferenceTargetTypeToken};
        }
        if (name == "SetTypedReference" && shape.end({0, 2, 1, 0x16, 0x1c})) {
            return {{{}, {reference, object}, false}, {}, token, Builtin::TypedReferenceSet};
        }
    }
    if (name == "GetTypeFromHandle" && runtime_type(module, type, "Type") &&
        shape.take({0, 1, 0x12}) && shape.runtime("Type") &&
        shape.take({0x11}) && shape.runtime("RuntimeTypeHandle") && shape.end()) {
        return {{{Kind::RuntimeType}, {{Kind::TypeHandle}}, false}, {}, token, Builtin::TypeGetTypeFromHandle};
    }
    // MemberInfo.get_Name uses the shared MethodName slot in bind_throw_helper.
    if (runtime_type(module, type, "Type")) {
        constexpr Type reflected{Kind::RuntimeType};
        for (const auto& entry : properties::type_results) {
            if (name == entry.name && shape.take({0x20, 0, 0x12}) && shape.runtime("Type") && shape.end()) {
                return {{reflected, {}, true}, reflected, token, Builtin::TypeProperty,
                        static_cast<uint32_t>(entry.id)};
            }
        }
        if (name == "GetTypeCode" && shape.take({0, 1, 0x11}) && shape.runtime("TypeCode") &&
            shape.take({0x12}) && shape.runtime("Type") && shape.end()) {
            return {{i32, {reflected}, false}, {}, token, Builtin::TypeProperty,
                    static_cast<uint32_t>(properties::Id::TypeCode)};
        }
        for (const auto& entry : properties::relations) {
            if (entry.name == name && shape.take({0x20, 1, 2, 0x12}) && shape.runtime("Type") && shape.end()) {
                return {{i32, {reflected}, true}, reflected, token, Builtin::TypeProperty,
                        static_cast<uint32_t>(entry.id)};
            }
        }
        for (const auto& entry : properties::type_entries) {
            if (entry.name != name) continue;
            const bool text = entry.id <= properties::Id::Namespace;
            auto exact = shape;
            if (entry.result_enum.empty() ? shape.end({0x20, 0, static_cast<uint8_t>(text ? 0x0e : 2)}) :
                (exact.take({0x20, 0, 0x11}) && exact.runtime(entry.result_enum, "System.Reflection") && exact.end())) {
                return {{text ? string_type : i32, {}, true}, {Kind::RuntimeType}, token,
                        Builtin::TypeProperty, static_cast<uint32_t>(entry.id)};
            }
        }
    }
    if (runtime_type(module, type, "MethodBase", "System.Reflection")) {
        for (const auto& entry : properties::method_entries) {
            if (entry.name != name) continue;
            auto exact = shape;
            if (entry.result_enum.empty() ? shape.end({0x20, 0, 2}) :
                (exact.take({0x20, 0, 0x11}) && exact.runtime(entry.result_enum, "System.Reflection") && exact.end())) {
                return {{i32, {}, true}, {Kind::ExceptionMethod}, token,
                        Builtin::TypeProperty, static_cast<uint32_t>(entry.id)};
            }
        }
    }
    if (runtime_type(module, type, "Exception")) {
        const Type owner{Kind::Exception, 0x01000000 | type};
        if (name == "get_Message" && shape.end({0x20, 0, 0x0e})) {
            return {{string_type, {}, true}, owner, token, Builtin::ExceptionMessage};
        }
        if (name == "get_HResult" && shape.end({0x20, 0, 8})) {
            return {{i32, {}, true}, owner, token, Builtin::ExceptionHResult};
        }
        if ((name == "get_InnerException" || name == "GetBaseException") &&
            shape.take({0x20, 0, 0x12}) && shape.runtime("Exception") && shape.end()) {
            return {{owner, {}, true}, owner, token,
                    name == "get_InnerException" ? Builtin::ExceptionInner : Builtin::ExceptionBase};
        }
    }
    if (name == ".ctor") {
        // The exception catalog also verifies the assembly and distinguishes
        // message parameters from overloads taking a parameter or type name.
        const Type owner{Kind::Exception, 0x01000000 | type};
        if (shape.end({0x20, 0, 1}) && supports_exception_ctor(module, owner.token, 0)) {
            return {{{}, {}, true}, owner, token, Builtin::ExceptionCtor};
        }
        if (shape.end({0x20, 1, 1, 0x0e}) && supports_exception_ctor(module, owner.token, 1)) {
            return {{{}, {string_type}, true}, owner, token, Builtin::ExceptionCtor};
        }
        uint32_t inner = 0;
        auto candidate = shape;
        if (candidate.take({0x20, 2, 1, 0x0e, 0x12}) && candidate.runtime("Exception", "System", &inner) &&
            candidate.end() && supports_exception_ctor(module, owner.token, 2)) {
            return {{{}, {string_type, {Kind::Exception, inner}}, true}, owner, token, Builtin::ExceptionCtor};
        }
    }
    if (runtime_type(module, type, "AsyncCallback") && name == ".ctor" && shape.end({0x20, 2, 1, 0x1c, 0x18})) {
        const Type callback{Kind::Delegate, 0x01000000u | type};
        return {{{}, {object, function}, true}, callback, token, Builtin::DelegateCtor};
    }
    if (runtime_type(module, type, "Action")) {
        const Type action{Kind::Delegate, 0x01000000 | type};
        if (name == ".ctor" && shape.end({0x20, 2, 1, 0x1c, 0x18})) {
            return {{{}, {object, function}, true}, action, token, Builtin::DelegateCtor};
        }
        if (name == "Invoke" && shape.end({0x20, 0, 1})) {
            return {{{}, {}, true}, action, token, Builtin::DelegateInvoke};
        }
    }
    if (runtime_type(module, type, "Delegate")) {
        if (name == "GetInvocationList" && shape.take({0x20, 0, 0x1d, 0x12}) &&
            shape.runtime("Delegate") && shape.end()) {
            return {{{Kind::DelegateArray}, {}, true}, delegate, token, Builtin::DelegateGetInvocationList};
        }
        if (name == "Combine") {
            auto list = shape;
            if (list.take({0, 1, 0x12}) && list.runtime("Delegate") &&
                list.take({0x1d, 0x12}) && list.runtime("Delegate") && list.end()) {
                return {{delegate, {{Kind::DelegateArray}}, false}, delegate, token, Builtin::DelegateCombineArray};
            }
        }
        if (name == "Clone" && shape.end({0x20, 0, 0x1c})) {
            return {{object, {}, true}, delegate, token, Builtin::DelegateClone};
        }
        if (name == "get_Target" && shape.end({0x20, 0, 0x1c})) {
            return {{object, {}, true}, delegate, token, Builtin::DelegateTarget};
        }
        if (name == "get_HasSingleTarget" && shape.end({0x20, 0, 2})) {
            return {{i32, {}, true}, delegate, token, Builtin::DelegateHasSingleTarget};
        }
        if ((name == "Combine" || name == "Remove" || name == "RemoveAll") &&
            shape.take({0, 2, 0x12}) && shape.runtime("Delegate") &&
            shape.take({0x12}) && shape.runtime("Delegate") &&
            shape.take({0x12}) && shape.runtime("Delegate") && shape.end()) {
            const auto op = name == "Combine" ? Builtin::Combine :
                            name == "Remove" ? Builtin::Remove : Builtin::RemoveAll;
            return {{delegate, {delegate, delegate}, false}, delegate, token, op};
        }
        if ((name == "op_Equality" || name == "op_Inequality") &&
            shape.take({0, 2, 2, 0x12}) && shape.runtime("Delegate") &&
            shape.take({0x12}) && shape.runtime("Delegate") && shape.end()) {
            return {{i32, {delegate, delegate}, false}, delegate, token,
                    name == "op_Equality" ? Builtin::DelegateEqual : Builtin::DelegateNotEqual};
        }
    }
    if (runtime_type(module, type, "String")) return string_call(token, name, shape);
    if (runtime_type(module, type, "Array")) return array_call(token, name, shape);
    if (runtime_type(module, type, "DateTime")) {
        if (name == "IsLeapYear" && shape.end({0, 1, 2, 8})) {
            return {{i32, {i32}, false}, {}, token, Builtin::Calendar,
                    static_cast<uint32_t>(bcl::CalendarOp::IsLeapYear)};
        }
        if (name == "DaysInMonth" && shape.end({0, 2, 8, 8, 8})) {
            return {{i32, {i32, i32}, false}, {}, token, Builtin::Calendar,
                    static_cast<uint32_t>(bcl::CalendarOp::DaysInMonth)};
        }
    }
    if (name == "GetWeeksInYear" && runtime_type(module, type, "ISOWeek", "System.Globalization") &&
        shape.end({0, 1, 8, 8})) {
        return {{i32, {i32}, false}, {}, token, Builtin::Calendar,
                static_cast<uint32_t>(bcl::CalendarOp::GetWeeksInYear)};
    }
    // Managed calls have already been selected. Remaining integer intrinsics have
    // at most three single-byte arguments, so never copy a larger blob.
    if (blob.size <= 6) {
        metadata::MemberIdentity identity;
        uint32_t id = 0, count = 0;
        const int32_t status = metadata::read_member_identity(module.pe, tables, token, identity);
        if (status != 0) fail(token, 0, status, "unbound external method");
        if (ir::resolve_intrinsic(identity, id, count) == 0) {
            return {{i32, std::vector<Type>(count, i32), false}, {}, token, Builtin::Integer, id};
        }
    }
    if (bind_math_scalar(request, result)) return result;
    fail(token, 0, 5, "unbound external method");
}

// Visibility of a nested type is independent of its member's access.
// The image reader has already checked NestedClass parent links and cycles.
bool visible_local_type(const Module& module, uint32_t type, uint32_t from,
                        std::vector<uint32_t>& enclosing) {
    const auto& tables = module.tables;
    if ((tables.get(2, type & row_mask, 0) & 7u) < 2) return true;
    if (enclosing.empty()) {
        enclosing.resize(tables.count(2) + 1);
        for (uint32_t row = 1; row <= tables.count(41); ++row) {
            enclosing[tables.get(41, row, 0)] = 0x02000000 | tables.get(41, row, 1);
        }
    }
    for (uint32_t depth = 0; depth < 64; ++depth) {
        const auto access = tables.get(2, type & row_mask, 0) & 7u;
        if (access < 2 || from == type) return true;
        type = enclosing[type & row_mask];
        if (access == 2 || access == 5 || access == 7) continue; // public or assembly-visible
        auto context = from;
        bool allowed = false;
        for (uint32_t level = 0; context && level < 64 && !allowed; ++level) {
            // NestedPrivate requires containment. Family and FamilyAndAssembly
            // also admit a derived class within this module.
            auto candidate = context;
            while ((candidate >> 24) == 2) {
                if (candidate == type) {
                    allowed = true;
                    break;
                }
                if (access == 3) break;
                candidate = module.classes.at(candidate).base;
            }
            context = enclosing[context & row_mask];
        }
        if (!allowed) return false;
    }
    return false;
}

// The exception carries zero-initialized scalar fields. The application
// still executes all stores. Eliding the constructor requires every local
// step to forward this to its immediate base without side effects.
Call exception_ctor(const Module& module, uint32_t token, Type owner, uint32_t caller,
                    const ExceptionBaseConstructor* parent = nullptr, uint32_t start = 0,
                    uint32_t remaining_fields = 64) {
    const auto& t = module.tables;
    const uint32_t root = exception_base(module, owner.token);
    if (!root) fail(token, 0, 5, "unresolved exception base");
    const auto context = module.owners.find(caller);
    auto caller_type = (caller >> 24) == method_def && context != module.owners.end() ? context->second : 0;
    uint32_t type = owner.token;
    uint32_t target = token;
    const auto& initial = module.image.methods[(token & row_mask) - 1];
    const auto arity = initial.parameter_count;
    if (arity > 2) fail(token, 0, 5, "unsupported local exception arity");
    const auto serialization = [](Shape shape) {
        constexpr auto ns = "System.Runtime.Serialization";
        return shape.take({0x20, 2, 1, 0x12}) && shape.runtime("SerializationInfo", ns) &&
               shape.take({0x11}) && shape.runtime("StreamingContext", ns) && shape.end();
    };
    const bool deserialize = arity == 2 &&
        serialization(Shape(module, {initial.signature_offset, initial.signature_size}));
    if (deserialize && module.classes.at(type).base != root) {
        fail(token, 0, 5, "deserialization requires a direct framework base");
    }
    const auto forwarding_shape = [&](Shape shape) {
        if (deserialize) return serialization(shape);
        if (!arity) return shape.end({0x20, 0, 1});
        if (arity == 1) return shape.end({0x20, 1, 1, 0x0e});
        return shape.take({0x20, 2, 1, 0x0e, 0x12}) && shape.runtime("Exception") && shape.end();
    };
    std::vector<uint32_t> enclosing;
    for (uint32_t depth = start; depth < 64; ++depth) {
        const auto found = module.owners.find(target);
        if ((target >> 24) != method_def || found == module.owners.end() || found->second != type) {
            fail(token, 0, 5, "exception constructor must call its immediate base");
        }
        const auto& cls = module.classes.at(type);
        if (!visible_local_type(module, type, caller_type, enclosing)) {
            fail(token, 0, 5, "inaccessible local exception type");
        }
        const auto rid = type & row_mask;
        const auto flags = t.get(2, rid, 0);
        const auto end = [&](size_t column, size_t table) {
            return rid == t.count(2) ? t.count(table) + 1 : t.get(2, rid + 1, column);
        };
        if (cls.initializer || cls.generic || cls.is_interface || (depth == 0 && cls.abstract) ||
            (flags & 0x1018u)) {
            fail(token, 0, 5, "unsupported local exception layout or initializer");
        }
        const auto field_end = end(4, 4);
        for (uint32_t row = t.get(2, rid, 4); row < field_end; ++row) {
            if (!remaining_fields || deserialize || t.get(4, row, 0) != 6 ||
                !Shape(module, t.blob(t.get(4, row, 2))).end({6, 8}))
                fail(token, 0, 5, "unsupported exception field layout");
            --remaining_fields;
        }
        const auto finish = end(5, 6);
        for (uint32_t row = t.get(2, rid, 5); row < finish; ++row) {
            if (module.image.methods[row - 1].name == "Finalize") {
                fail(token, 0, 5, "unsupported exception finalizer");
            }
        }
        const auto& ctor = module.image.methods[(target & row_mask) - 1];
        const auto access = ctor.flags & 7u;
        // This module can call public, assembly and family-or-assembly.
        // A direct base call additionally has family access.
        // A cross-assembly base edge permits family, family-or-assembly
        // and public access. It grants neither assembly nor private access.
        const bool accessible = start && depth == start
            ? access == 4 || access == 5 || access == 6
            : access == 3 || access == 5 || access == 6 ||
              ((access == 2 || access == 4) && (depth || caller_type == type)) ||
              (access == 1 && caller_type == type);
        if (!accessible || ctor.name != ".ctor" || (ctor.flags & ~0x0087u) != 0x1800u ||
            ctor.impl_flags || !ctor.rva || ctor.has_sections || ctor.local_signature ||
            ctor.max_stack < arity + 1 || ctor.il_size != 7 + arity ||
            !forwarding_shape(Shape(module, {ctor.signature_offset, ctor.signature_size}))) {
            fail(token, 0, 5, "unsupported or inaccessible local exception constructor");
        }
        const auto at = ctor.il_offset;
        const metadata::ByteReader body(module.image.bytes, {at, ctor.il_size});
        for (uint32_t i = 0; i <= arity; ++i) {
            if (body.read8(at + i) != 0x02 + i) fail(token, 0, 5, "exception arguments not forwarded");
        }
        if (body.read8(at + arity + 1) != 0x28 || body.read8(at + arity + 6) != 0x2a) {
            fail(token, 0, 5, "exception constructor has additional behavior");
        }
        target = body.read32(at + arity + 2);
        caller_type = type; // the next call originates in this constructor
        type = cls.base;
        if (parent && type == parent->reference) {
            const auto row = target & row_mask;
            if (deserialize || type == root || (type >> 24) != 1 || (target >> 24) != member_ref ||
                !row || row > t.count(member_ref) || t.get(member_ref, row, 0) != (((type & row_mask) << 3) | 1u) ||
                t.string(t.get(member_ref, row, 1)) != ".ctor" ||
                !forwarding_shape(Shape(module, t.blob(t.get(member_ref, row, 2))))) {
                fail(token, 0, 5, "invalid imported base constructor call");
            }
            // Do not restart the depth or the scalar field allowance at
            // the image boundary. Attribute a failed parent to its own PE.
            Call base;
            try {
                base = exception_ctor(parent->module, parent->method, {Kind::Exception, parent->definition},
                                      0, nullptr, depth + 1, remaining_fields);
            } catch (ir::Error& error) {
                if (!error.image) error.image = &parent->module.image;
                throw;
            } catch (const metadata::ParseError& error) {
                throw ir::Error{error.status, parent->method, 0, error.reason, &parent->module.image};
            }
            if (base.id || base.builtin != Builtin::ExceptionCtor || base.signature.parameters.size() != arity)
                fail(token, 0, 5, "invalid imported base constructor signature");
            if (arity == 2) {
                uint32_t inner = 0;
                Shape signature(module, {initial.signature_offset, initial.signature_size});
                if (!signature.take({0x20, 2, 1, 0x0e, 0x12}) ||
                    !signature.runtime("Exception", "System", &inner) || !signature.end())
                    fail(token, 0, 5, "invalid derived exception signature");
                base.signature.parameters[1] = {Kind::Exception, inner};
            }
            return {std::move(base.signature), owner, token, Builtin::ExceptionCtor};
        }
        if (type == root) {
            if ((target >> 24) != member_ref || !(target & row_mask) ||
                (target & row_mask) > t.count(member_ref) ||
                t.get(member_ref, target & row_mask, 0) != (((root & row_mask) << 3) | 1u) ||
                !forwarding_shape(Shape(module, t.blob(t.get(member_ref, target & row_mask, 2))))) {
                fail(token, 0, 5, "invalid framework exception constructor");
            }
            const auto base = external_call(module, target, ctor.token, 0, false, 0, 0, false, true);
            // A local forwarding constructor preserves message/inner semantics.
            // Identically shaped parameter-name or other overloads do not.
            const auto expected = deserialize ? static_cast<uint32_t>(ExceptionOp::Deserialize) : 0u;
            const bool aggregate_base = !deserialize && arity == 2 &&
                base.id == static_cast<uint32_t>(ExceptionOp::Aggregate) &&
                runtime_type(module, root & row_mask, "AggregateException");
            if (base.builtin != Builtin::ExceptionCtor || (base.id != expected && !aggregate_base)) {
                fail(token, 0, 5, "unsupported base constructor");
            }
            return {base.signature, owner, token, Builtin::ExceptionCtor, base.id};
        }
    }
    fail(token, 0, 7, "exception constructor chain depth limit");
}

// A direct MethodDef calls the fixed prefix alone. With an optional tail,
// a MemberRef identifies both the target MethodDef and the full argument
// list. Keep the call-site token as the plan key, not the body token.
Call vararg_call(const Module& module, uint32_t token, uint32_t row, uint32_t caller) {
    if (!row || row > module.image.methods.size()) fail(token, 0, 3, "invalid vararg target");
    const auto& method = module.image.methods[row - 1];
    const auto owner = module.owners.find(method.token);
    if (owner == module.owners.end()) fail(token, 0, 3, "missing vararg owner");
    const auto& info = module.classes.at(owner->second);
    const auto& t = module.tables;
    constexpr uint16_t forbidden = 0x0040 | 0x0400 | 0x2000; // virtual, abstract, P/Invoke
    if (method.calling_convention != 5 || !(method.flags & 0x10) || (method.flags & forbidden) ||
        !method.il_size || (method.impl_flags & 0x27) || info.generic || info.delegate || info.is_interface ||
        method.name == ".ctor" || method.name == ".cctor" ||
        (token != method.token && method.name != t.string(t.get(member_ref, token & row_mask, 1)))) {
        fail(token, 0, 5, "unsupported vararg target");
    }
    const auto context = module.owners.find(caller);
    const auto from = (caller >> 24) == method_def && context != module.owners.end() ? context->second : 0;
    const auto access = method.flags & 7u;
    std::vector<uint32_t> enclosing;
    if (!access || access == 7 || (from != owner->second && access != 3 && access != 5 && access != 6) ||
        !visible_local_type(module, owner->second, from, enclosing)) {
        fail(token, 0, 5, "inaccessible vararg target");
    }
    // Module::signature checks the sentinel and raw types before projecting
    // the fixed and optional arguments onto the evaluation stack.
    return {module.signature(token), module.type(owner->second), method.token, Builtin::None,
            method.parameter_count};
}

Call local_call(const Module& module, uint32_t token, bool instantiated, uint32_t caller) {
    const auto& method = module.image.methods[(token & row_mask) - 1];
    if ((method.calling_convention & 0x0f) == 5) {
        if (instantiated) fail(token, 0, 5, "generic vararg call");
        return vararg_call(module, token, token & row_mask, caller);
    }
    const auto owner = module.owners.find(token);
    if (owner == module.owners.end()) {
        fail(token, 0, 3, "missing method owner");
    }
    if (((method.calling_convention & 0x10) != 0) != instantiated) {
        fail(token, 0, 5, "open generic method");
    }
    const auto& info = module.classes.at(owner->second);
    const bool static_call = (method.flags & 0x10u) != 0 && !(method.calling_convention & 0x20u);
    // Static methods have no instance receiver, so a non-generic class with an
    // external base class does not require a local instance layout to be called.
    const auto type = static_call && !info.generic && !info.value_type && !info.is_interface &&
                      !info.delegate && !info.instance_supported && info.base &&
                      !exception_base(module, owner->second)
        ? Type{Kind::Object, owner->second}
        : module.type(owner->second);
    if (type.kind == Kind::Exception && method.name == ".ctor") {
        return exception_ctor(module, token, type, caller);
    }
    if (info.delegate) {
        const uint32_t base = module.tables.get(2, owner->second & row_mask, 3);
        if ((base & 3) != 1 || !runtime_type(module, base >> 2, "MulticastDelegate") ||
            type.kind != Kind::Delegate || !info.sealed || info.abstract || instantiated ||
            method.impl_flags != 3 || (method.flags & 0x17) != 6 || method.calling_convention != 0x20) {
            fail(token, 0, 5, "invalid delegate declaration");
        }
        if (method.name == ".ctor" && (method.flags & 0x1800) == 0x1800 &&
            Shape(module, {method.signature_offset, method.signature_size}).end({0x20, 2, 1, 0x1c, 0x18})) {
            return {{{}, {object, function}, true}, type, token, Builtin::DelegateCtor};
        }
        if (method.name == "Invoke" && (method.flags & 0x40)) {
            return {module.signature(token), type, token, Builtin::DelegateInvoke};
        }
        fail(token, 0, 5, "unsupported delegate method");
    }
    if (method.flags & 0x0400) {
        // This descriptor supplies a slot signature only. The plan must use
        // callvirt and dispatch to a separately verified concrete body.
        constexpr uint16_t forbidden = 0x0010 | 0x0020 | 0x2000; // static, final, P/Invoke
        if (!info.abstract || !(method.flags & 0x0040) || (method.flags & forbidden) ||
            method.rva || method.impl_flags || method.calling_convention != 0x20 ||
            method.name == ".ctor" || method.name == ".cctor") {
            fail(token, 0, 5, "unsupported abstract declaration");
        }
        return {module.signature(token), type, token};
    }
    if (method.name == ".cctor" || !method.il_size || (method.impl_flags & 0x20)) {
        fail(token, 0, 5, "unsupported managed call target");
    }
    return {module.signature(token), type, token};
}

}  // namespace

Call bind_derived_exception(const Module& source, uint32_t token, uint32_t caller,
                            const ExceptionBaseConstructor& parent) {
    const auto owner = source.owners.find(token);
    if ((token >> 24) != method_def || owner == source.owners.end() ||
        (parent.method >> 24) != method_def || !parent.module.owners.count(parent.method) ||
        parent.module.owners.at(parent.method) != parent.definition)
        fail(token, 0, 3, "invalid derived exception definition");
    return exception_ctor(source, token, {Kind::Exception, owner->second}, caller, &parent);
}

std::map<uint32_t, uint32_t> trace_listener_targets(const Module& module, bool direct) {
    const auto& tables = module.tables;
    // An explicit MethodImpl can redirect a virtual slot independently of the
    // name on its body. Do not fall back to a same-name method in that case.
    std::set<uint32_t> remapped;
    for (uint32_t row = 1; row <= tables.count(25); ++row) {
        remapped.insert(0x02000000u | tables.get(25, row, 0));
    }
    std::map<uint32_t, uint32_t> result;
    for (const auto& [type, cls] : module.classes) {
        if (!cls.instance_supported || cls.generic || !cls.sealed || cls.abstract || cls.value_type ||
            cls.is_interface || !trace_listener_type(module, cls.base) || remapped.count(type)) continue;
        const auto rid = type & row_mask;
        const auto end = rid == tables.count(2) ? tables.count(6) + 1 : tables.get(2, rid + 1, 5);
        uint32_t write = 0, line = 0, flush = 0, close = 0, dispose = 0;
        for (auto row = tables.get(2, rid, 5); row < end; ++row) {
            const auto& method = module.image.methods.at(row - 1);
            const Shape signature(module, {method.signature_offset, method.signature_size});
            // Listener collection searches rely on reference equality.
            if (method.name == "Equals" && (method.flags & 0x40) && signature.end({0x20, 1, 2, 0x1c})) {
                line = 0;
                break;
            }
            // Direct calls may also reach a protected Dispose(bool) override.
            // Decline other custom base implementations until their slots are projected.
            if (direct && (method.flags & 0x40)) {
                if (method.name == "Fail" || method.name == "TraceData" || method.name == "TraceEvent" ||
                    method.name == "TraceTransfer" || method.name == "WriteIndent") {
                    line = 0;
                    break;
                }
                if (method.name == "Dispose") {
                    if (dispose || (method.flags & ~0xa0u) != 0x44 || !method.il_size ||
                        (method.impl_flags & ~0x0348u) || module.owners.at(method.token) != type ||
                        !signature.end({0x20, 1, 1, 2})) {
                        line = 0;
                        break;
                    }
                    dispose = method.token;
                    continue;
                }
            }
            const bool message = method.name == "Write" || method.name == "WriteLine";
            if (!message && method.name != "Flush" && method.name != "Close") continue;
            auto& slot = method.name == "Write" ? write : method.name == "WriteLine" ? line :
                         method.name == "Flush" ? flush : close;
            // Both abstract slots must be concrete public instance overrides,
            // with no newslot, static, runtime or native implementation.
            constexpr uint16_t optional = 0x20 | 0x80; // final, hidebysig
            if (slot || (method.flags & ~optional) != 0x46 || !method.il_size ||
                (method.impl_flags & ~0x0348u) || module.owners.at(method.token) != type ||
                !(message ? signature.end({0x20, 1, 1, 0x0e}) : signature.end({0x20, 0, 1}))) {
                line = 0;
                break;
            }
            slot = method.token;
        }
        if (write && line) {
            result.emplace(type, line);
            result.emplace(type | 0x40000000u, write);
            if (dispose) result.emplace(type | 0x20000000u, dispose);
            if (flush) result.emplace(type | 0x80000000u, flush);
            if (close) result.emplace(type | 0xc0000000u, close);
        }
    }
    return result;
}

Call bind_call(const Module& module, uint32_t token, uint32_t caller, bool int_context) try {
    const bool instantiated = (token >> 24) == method_spec;
    uint32_t method_arity = 0;
    uint8_t argument_tag = 0;
    uint32_t argument_token = 0;
    bool int_comparer = false;
    if (instantiated) {
        const auto spec = metadata::read_method_spec(module.pe, module.tables, token);
        if (spec.arguments.empty() || spec.arguments.size() > 21) {
            fail(token, 0, 5, "unsupported method arity");
        }
        method_arity = static_cast<uint32_t>(spec.arguments.size());
        const auto& first = spec.arguments.front();
        const bool external = (spec.method_token >> 24) == member_ref;
        if (external && method_arity == 2) {
            Call selected;
            if (numeric_select(module, spec.method_token, token, selected)) return selected;
        }
        using Element = metadata::ElementType;
        if (external && method_arity <= 2) {
            const auto row = spec.method_token & row_mask;
            const auto& tables = module.tables;
            if (row && row <= tables.count(member_ref)) {
                const auto parent = tables.get(member_ref, row, 0);
                const auto method = tables.string(tables.get(member_ref, row, 1));
                if (method_arity == 1 && (parent & 7u) == 1 &&
                    (((method == "CompareExchange" || method == "Exchange") &&
                      assembly_type_ref(module, parent >> 3, "Interlocked", "System.Threading", atomic_threading_assembly)) ||
                     ((method == "Read" || method == "Write") &&
                      assembly_type_ref(module, parent >> 3, "Volatile", "System.Threading", atomic_threading_assembly))) &&
                    (first.kind == Element::Class || first.kind == Element::GenericInst ||
                     first.kind == Element::ValueType || first.kind == Element::SzArray)) {
                    // Match the complete MethodSpec argument to the same identity
                    // used by the field, local signature, enum, struct, array, or delegate.
                    Type type;
                    uint8_t enum_tag = 0;
                    if (first.kind == Element::Class) {
                        type = module.type(first.type_token);
                    } else if (first.kind == Element::ValueType) {
                        enum_tag = enum_storage_tag(module, first.type_token);
                        if (enum_tag) type = {enum_tag >= 10u ? Kind::I64 : Kind::I32, first.type_token};
                        else type = module.type(first.type_token);
                    } else if (first.kind == Element::SzArray) {
                        const auto blob = spec.origin.signature;
                        Shape arr_shape(module, {first.file_offset, blob.offset + blob.size - first.file_offset});
                        if (arr_shape.take({0x1d})) {
                            if (arr_shape.end({8})) type = {Kind::Array};
                            else if (arr_shape.end({0x0e})) type = {Kind::StringArray};
                            else if (arr_shape.end({0x1c})) type = {Kind::ObjectArray};
                            else if (arr_shape.end({5})) type = {Kind::ByteArray};
                            else if (arr_shape.end({3})) type = {Kind::CharArray};
                            else if (arr_shape.end({10})) type = {Kind::LongArray};
                            else if (arr_shape.end({11})) type = {Kind::ULongArray};
                            else if (arr_shape.end({12})) type = {Kind::SingleArray};
                            else if (arr_shape.end({13})) type = {Kind::DoubleArray};
                            else if (arr_shape.end({9})) type = {Kind::U32Array};
                        }
                    } else {
                        const auto blob = spec.origin.signature;
                        type = delegate_spec(module, first.file_offset, blob.offset + blob.size);
                        Signature invocation;
                        if (!delegate_invocation(module, type.token, invocation)) type = {};
                    }
                    const BindingRequest request{module, spec.method_token, caller, parent, method,
                        Shape(module, tables.blob(tables.get(member_ref, row, 2))),
                        true, int_context, method_arity, static_cast<uint8_t>(first.kind)};
                    Call projected;
                    if (bind_atomic_access(request, projected, type, enum_tag)) return projected;
                }
                if ((parent & 7u) == 1 && (method == "SizeOf" || method == "OffsetOf" ||
                    method == "IsReferenceOrContainsReferences" ||
                    runtime_type(module, parent >> 3, "Unsafe", "System.Runtime.CompilerServices"))) {
                    const BindingRequest request{module, spec.method_token, caller, parent,
                        method,
                        Shape(module, tables.blob(tables.get(member_ref, row, 2))),
                        true, int_context, method_arity, static_cast<uint8_t>(first.kind)};
                    Call projected;
                    if (checked_reference::bind_layout(request, projected, first.type_token)) return projected;
                    const auto second = method_arity == 2 ? static_cast<uint8_t>(spec.arguments[1].kind) : 0;
                    Type target_type;
                    if (method_arity == 1 && first.kind == Element::Class && (first.type_token >> 24) == 2)
                        target_type = module.type(first.type_token);
                    if (checked_reference::bind(request, projected, second, target_type)) return projected;
                }
            }
        }
        // ContinueWhenAny/All<TAntecedentResult,TResult>. Keep both
        // substitutions exact; do not widen the generic fallback.
        if (external && method_arity == 2 && first.kind == Element::I4 &&
            spec.arguments[1].kind == Element::I4) {
            const auto row = spec.method_token & row_mask;
            const auto& tables = module.tables;
            if (row && row <= tables.count(member_ref)) {
                const auto name = tables.string(tables.get(member_ref, row, 1));
                if (name == "ContinueWhenAll" || name == "ContinueWhenAny") {
                    const BindingRequest request{module, spec.method_token, caller, tables.get(member_ref, row, 0),
                        name, Shape(module, tables.blob(tables.get(member_ref, row, 2))),
                        true, int_context, 2, static_cast<uint8_t>(first.kind)};
                    Call projected;
                    if (bind_task_value(request, projected)) return projected;
                }
            }
        }
        if (external && !spec.arguments.empty()) {
            Call projected;
            if (linq_setops::bind_method_spec(module, token, spec.method_token, spec.arguments, projected))
                return projected;
        }
        // VectorN.As<TFrom,TTo> preserves both substitutions. Do not relax
        // the general two-argument MethodSpec rules for unrelated methods.
        if (external && method_arity == 2) {
            const auto row = spec.method_token & row_mask;
            const auto& tables = module.tables;
            if (row && row <= tables.count(member_ref) && tables.string(tables.get(member_ref, row, 1)) == "As") {
                const BindingRequest request{module, spec.method_token, caller, tables.get(member_ref, row, 0),
                                             "As", Shape(module, tables.blob(tables.get(member_ref, row, 2))),
                                             true, int_context, 2, static_cast<uint8_t>(first.kind)};
                Call projected;
                if (bind_vector(request, projected, static_cast<uint8_t>(spec.arguments[1].kind))) return projected;
            }
        }
        if (external && method_arity == 1 &&
            (first.kind == Element::ValueType || first.kind == Element::Class ||
             first.kind == Element::GenericInst || first.kind == Element::SzArray)) {
            Call projected;
            if (bind_reference_query(module, spec, projected)) return projected;
        }
        if (external && method_arity <= 2 &&
            (spec.arguments.back().kind == Element::ValueType || spec.arguments.back().kind == Element::Class)) {
            Call projected;
            if (bind_async_call(module, token, projected)) return projected;
        }
        if (!external && method_arity == 2 && first.kind == Element::GenericInst) {
            Call projected;
            if (bind_task_inline(module, token, projected) || bind_inline_array(module, token, projected))
                return projected;
            if (spec.arguments[1].kind == Element::GenericInst || spec.arguments[1].kind == Element::Class)
                fail(token, 0, 5, "unsupported inline task array");
        }
        if (!external && method_arity == 2 &&
            (first.kind == Element::ValueType || first.kind == Element::GenericInst)) {
            Call projected;
            if (bind_user_inline_array(module, token, projected)) return projected;
        }
        if (external && method_arity == 1 && (first.kind == Element::I4 || first.kind == Element::String ||
            first.kind == Element::Object || first.kind == Element::Class) &&
            module.tables.string(module.tables.get(member_ref, spec.method_token & row_mask, 1)) == "Create") {
            Call projected;
            if (bind_string_create_span(module, token, projected)) return projected;
        }
        if (external && method_arity == 1 && first.kind == metadata::ElementType::Class) {
            const auto row = spec.method_token & row_mask;
            const auto& tables = module.tables;
            if (row && row <= tables.count(member_ref) && tables.string(tables.get(member_ref, row, 1)) == "Empty") {
                const auto parent = tables.get(member_ref, row, 0);
                const auto element = dynamic_type(module, first.type_token);
                const auto empty_type = dynamic_array(element);
                if (dynamic_handle(empty_type) && (parent & 7u) == 1 && runtime_type(module, parent >> 3, "Array") &&
                    Shape(module, tables.blob(tables.get(member_ref, row, 2))).end({0x10, 1, 0, 0x1d, 0x1e, 0}))
                    return {{empty_type, {}, false}, {}, spec.method_token, Builtin::Dynamic,
                            DynamicObjects::empty_array + element.token};
            }
            Call projected;
            if (json_tree::bind_reference(module, spec.method_token, first.type_token, projected)) return projected;
            if (web_encoder::empty_ranges(module, first.type_token, spec.method_token, projected)) return projected;
            if (bind_delegate_enumerate(module, token, projected) ||
                bind_assembly_enumeration(module, token, projected)) return projected;
            fail(token, 0, 5, "unsupported class method argument");
        }
        const bool byte_pair = external && method_arity == 2 && first.kind == Element::U1 &&
                               spec.arguments[1].kind == Element::U1;
        if (external && method_arity == 2 &&
            (first.kind == Element::U1 || spec.arguments[1].kind == Element::U1)) {
            Call cast;
            if (try_bind_binary_cast(module, spec, cast)) return cast;
            if (!byte_pair && first.kind == Element::U1) fail(token, 0, 5, "unsupported byte span cast");
        }
        if (external && method_arity == 1 && first.kind == Element::GenericInst) {
            Call iteration;
            if (bind_delegate_enumerate(module, token, iteration)) return iteration;
            argument_token = token;
        } else if (external && method_arity == 1 && first.kind == metadata::ElementType::ValueType &&
            (first.type_token >> 24) == 2) {
            argument_token = first.type_token;
        } else if (!byte_pair && (!external || method_arity != 1)) {
            for (size_t index = 0; index < spec.arguments.size(); ++index) {
                const auto& argument = spec.arguments[index];
                if (external && (method_arity == 2 || method_arity == 3) && index + 1 == method_arity &&
                    int_comparer_argument(module, argument)) {
                    int_comparer = true;
                    continue;
                }
                if (argument.kind != metadata::ElementType::I4) {
                    fail(token, 0, 5, "only Int32 instantiations supported");
                }
            }
        } else if ((first.kind < Element::Boolean || first.kind > Element::String) &&
                   first.kind != Element::NativeInt && first.kind != Element::NativeUInt &&
                   first.kind != Element::Object) {
            fail(token, 0, 5, "unsupported method argument");
        }
        argument_tag = static_cast<uint8_t>(first.kind);
        if ((spec.method_token >> 24) == method_def) {
            if (method_arity != 1) fail(token, 0, 5, "unsupported local method arity");
            metadata::validate_generic_constraints(module.pe, module.tables, spec.method_token, spec.arguments);
        }
        token = spec.method_token;
    }
    const uint32_t rid = token & row_mask;
    if ((token >> 24) == method_def && rid && rid <= module.image.methods.size()) {
        return local_call(module, token, instantiated, caller);
    }
    if ((token >> 24) == member_ref && rid && rid <= module.tables.count(member_ref)) {
        const auto parent = module.tables.get(member_ref, rid, 0);
        if ((parent & 7u) == 3) {
            if (instantiated) fail(token, 0, 5, "generic vararg call");
            return vararg_call(module, token, parent >> 3, caller);
        }
        return external_call(module, token, caller, method_arity, int_context, argument_tag, argument_token,
                             int_comparer);
    }
    fail(token, 0, 3, "invalid call token");
} catch (const metadata::ParseError& error) {
    fail(token, 0, error.status, error.reason);
}

bool bind_scoped_scalar_span(const Module& module, uint32_t token, const Function& caller, Call& result) {
    if (caller.method_arguments.empty() && caller.declaring_arguments.empty()) return false;
    const auto& tables = module.tables;
    const uint32_t rid = token & row_mask;
    if ((token >> 24) != member_ref || !rid || rid > tables.count(member_ref)) return false;
    const uint32_t parent = tables.get(member_ref, rid, 0);
    if ((parent & 7u) != 4) return false;
    const uint32_t spec_rid = parent >> 3;
    if (!spec_rid || spec_rid > tables.count(27)) return false;
    Shape type_spec(module, tables.blob(tables.get(27, spec_rid, 0)));
    if (!type_spec.take({0x15, 0x11})) return false;
    const bool readonly = type_spec.runtime("ReadOnlySpan`1");
    if ((!readonly && !type_spec.runtime("Span`1")) || !type_spec.take({1})) return false;
    const bool type_var = type_spec.take({0x13});
    if (!type_var && !type_spec.take({0x1e})) return false;
    const auto& args = type_var ? caller.declaring_arguments : caller.method_arguments;
    Type scalar{};
    bool found = false;
    for (size_t i = 0; i < args.size() && i < 128; ++i) {
        if (type_spec.end({static_cast<uint8_t>(i)})) {
            scalar = args[i];
            found = true;
            break;
        }
    }
    if (!found) return false;
    Type receiver{};
    Type ro_receiver{};
    Type backing{};
    if (scalar == Type{Kind::I32, 3}) {
        receiver = {readonly ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
        ro_receiver = {Kind::ReadOnlyCharSpan};
        backing = {Kind::CharArray};
    } else {
        bool matched = false;
        for (const auto& item : span_elements) {
            if (scalar == item.scalar) {
                receiver = item.span(readonly);
                ro_receiver = item.span(true);
                backing = {item.array};
                matched = true;
                break;
            }
        }
        if (!matched) return false;
    }
    const auto name = tables.string(tables.get(member_ref, rid, 1));
    Shape shape(module, tables.blob(tables.get(member_ref, rid, 2)));
    if (name == ".ctor") {
        if (shape.end({0x20, 1, 1, 0x1d, 0x13, 0})) {
            result = {{{}, {backing}, true}, receiver, token, Builtin::SpanArrayCtor};
            return true;
        }
        if (shape.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) {
            result = {{{}, {backing, i32, i32}, true}, receiver, token, Builtin::SpanArrayCtor};
            return true;
        }
        return false;
    }
    if (name == "op_Implicit" && shape.take({0, 1, 0x15, 0x11})) {
        auto from_array = shape;
        if (from_array.runtime(readonly ? "ReadOnlySpan`1" : "Span`1") &&
            from_array.end({1, 0x13, 0, 0x1d, 0x13, 0})) {
            result = {{receiver, {backing}, false}, receiver, token,
                      readonly ? Builtin::ArrayToReadOnlySpan : Builtin::ArrayToSpan};
            return true;
        }
        if (!readonly && shape.runtime("ReadOnlySpan`1") && shape.take({1, 0x13, 0, 0x15, 0x11}) &&
            shape.runtime("Span`1") && shape.end({1, 0x13, 0})) {
            result = {{ro_receiver, {receiver}, false}, receiver, token, Builtin::SpanToReadOnlySpan};
            return true;
        }
    }
    return false;
}

}  // namespace novaclr::vm::typed
