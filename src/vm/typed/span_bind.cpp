#include "vm/typed/span_bind.h"

#include "metadata/assembly_refs.h"
#include "metadata/type_spec.h"
#include "vm/typed/bind_extension.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr Type i32{Kind::I32}, span{Kind::Span}, readonly{Kind::ReadOnlySpan}, array{Kind::Array};
constexpr Type index_type{Kind::IndexValue}, range_type{Kind::RangeValue};

bool range_type_ref(Shape& sig, Type type) {
    return sig.take({0x11}) && sig.runtime(type == index_type ? "Index" : "Range");
}

bool range_member(const BindingRequest& request, Call& result) {
    const bool index = request.runtime_owner("Index");
    if (!index && !request.runtime_owner("Range")) return false;
    const auto name = request.name;
    const Type owner = index ? index_type : range_type;
    auto sig = request.shape;
    const auto bind = [&](SpanOp op, Type output, std::initializer_list<Type> args, bool instance) {
        result = {{output, args, instance}, owner, request.token, Builtin::SpanOperation, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        return bind(SpanOp::ValueObjectEquals, i32, {{Kind::Object}}, true);
    }
    if (!index && name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        return bind(SpanOp::RangeHash, i32, {}, true);
    }
    if (name == "Equals" && sig.take({0x20, 1, 2}) && range_type_ref(sig, owner) && sig.end()) {
        return bind(SpanOp::ValueEquals, i32, {owner}, true);
    }
    if (name == "ToString" && sig.end({0x20, 0, 0x0e})) {
        return bind(SpanOp::ValueText, {Kind::String}, {}, true);
    }
    if (index) {
        if (name == ".ctor" && sig.end({0x20, 2, 1, 8, 2})) {
            return bind(SpanOp::IndexCtor, {}, {i32, i32}, true);
        }
        if ((name == "get_Start" || name == "get_End") && sig.take({0, 0}) &&
            range_type_ref(sig, index_type) && sig.end()) {
            return bind(name == "get_Start" ? SpanOp::IndexStart : SpanOp::IndexEnd, owner, {}, false);
        }
        if ((name == "FromStart" || name == "FromEnd" || name == "op_Implicit") &&
            sig.take({0, 1}) && range_type_ref(sig, index_type) && sig.end({8})) {
            return bind(name == "FromEnd" ? SpanOp::FromEnd : SpanOp::FromStart, owner, {i32}, false);
        }
        if (name == "get_Value" && sig.end({0x20, 0, 8})) return bind(SpanOp::IndexValue, i32, {}, true);
        if (name == "get_IsFromEnd" && sig.end({0x20, 0, 2})) return bind(SpanOp::IsFromEnd, i32, {}, true);
        if (name == "GetOffset" && sig.end({0x20, 1, 8, 8})) return bind(SpanOp::GetOffset, i32, {i32}, true);
        if (name == "GetHashCode" && sig.end({0x20, 0, 8})) return bind(SpanOp::IndexHash, i32, {}, true);
        return false;
    }
    if (name == ".ctor" && sig.take({0x20, 2, 1}) && range_type_ref(sig, index_type) &&
        range_type_ref(sig, index_type) && sig.end()) {
        return bind(SpanOp::RangeCtor, {}, {index_type, index_type}, true);
    }
    if (name == "get_All" && sig.take({0, 0}) && range_type_ref(sig, range_type) && sig.end()) {
        return bind(SpanOp::RangeAll, owner, {}, false);
    }
    if (name == "GetOffsetAndLength" && sig.take({0x20, 1, 0x15, 0x11}) &&
        sig.runtime("ValueTuple`2") && sig.end({2, 8, 8, 8})) {
        return bind(SpanOp::OffsetAndLength, {Kind::ValueTuple, 2}, {i32}, true);
    }
    if ((name == "StartAt" || name == "EndAt") && sig.take({0, 1}) &&
        range_type_ref(sig, range_type) && range_type_ref(sig, index_type) && sig.end()) {
        return bind(name == "StartAt" ? SpanOp::StartAt : SpanOp::EndAt, owner, {index_type}, false);
    }
    if ((name == "get_Start" || name == "get_End") && sig.take({0x20, 0}) &&
        range_type_ref(sig, index_type) && sig.end()) {
        return bind(name == "get_Start" ? SpanOp::RangeStart : SpanOp::RangeEnd, index_type, {}, true);
    }
    return false;
}

bool span_type(Shape& signature, Type type, uint8_t parameter, uint8_t index = 0) {
    return signature.take({0x15, 0x11}) &&
           signature.runtime(type == span ? "Span`1" : "ReadOnlySpan`1") &&
           signature.take({1, parameter, index});
}

bool default_comparer(const BindingRequest& request, Call& result) {
    constexpr std::string_view identity =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const auto& tables = request.module.tables;
    const auto rid = request.parent >> 3;
    if (!rid || rid > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, rid, 0)));
    auto sig = request.shape;
    uint32_t open = 0, returned = 0;
    if (!owner.take({0x15, 0x12}) || !owner.type_ref(open) || !owner.end({1, 8}) ||
        !assembly_type_ref(request.module, open & 0xffffffu, "Comparer`1", "System.Collections.Generic", identity) ||
        !sig.take({0, 0, 0x15, 0x12}) || !sig.type_ref(returned) || returned != open ||
        !sig.end({1, 0x13, 0})) return false;
    result = {{{Kind::IntComparer}, {}, false}, {}, request.token, Builtin::SpanOperation,
              static_cast<uint32_t>(SpanOp::DefaultComparer)};
    return true;
}

// The binder has already checked the MethodSpec substitutions. Here the
// open MemberRef must retain the distinct key, item and comparer positions.
bool comparer_extension(const BindingRequest& request, Call& result) {
    if (!request.instantiated || !memory_extensions_owner(request)) return false;
    constexpr Type comparer{Kind::IntComparer};
    if (request.name == "BinarySearch" && request.method_arity == 2) {
        for (auto type : {span, readonly}) {
            auto sig = request.shape;
            if (sig.take({0x10, 2, 3, 8}) && span_type(sig, type, 0x1e) &&
                sig.end({0x1e, 0, 0x1e, 1})) {
                result = {{i32, {type, i32, comparer}, false}, {}, request.token, Builtin::SpanOperation,
                          static_cast<uint32_t>(SpanOp::BinarySearch)};
                return true;
            }
        }
    }
    if (request.name != "Sort" || (request.method_arity != 2 && request.method_arity != 3)) return false;
    const bool pairs = request.method_arity == 3;
    const auto arity = static_cast<uint8_t>(request.method_arity);
    auto sig = request.shape;
    if (!sig.take({0x10, arity, arity, 1}) || !span_type(sig, span, 0x1e) ||
        (pairs && !span_type(sig, span, 0x1e, 1)) ||
        !sig.end({0x1e, static_cast<uint8_t>(arity - 1)})) return false;
    result = {{{}, {span}, false}, {}, request.token, Builtin::SpanOperation,
              static_cast<uint32_t>(pairs ? SpanOp::SortPairs : SpanOp::Sort)};
    if (pairs) result.signature.parameters.push_back(span);
    result.signature.parameters.push_back(comparer);
    return true;
}

// Enumerator has no namespace of its own. Check its enclosing TypeRef
// before interpreting the element tag or the mutability of Current.
bool nested_enumerator(Shape& shape, const Module& module, bool writable) {
    uint32_t token = 0;
    if (!shape.take({0x15, 0x11}) || !shape.type_ref(token)) return false;
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    const auto scope = tables.get(1, row, 0);
    return (scope & 3u) == 3 && tables.string(tables.get(1, row, 1)) == "Enumerator" &&
           tables.string(tables.get(1, row, 2)).empty() &&
           runtime_type(module, scope >> 2, writable ? "Span`1" : "ReadOnlySpan`1");
}

bool view_member(const BindingRequest& request, Call& result) {
    const auto& module = request.module;
    const auto rid = request.parent >> 3;
    if (!rid || rid > module.tables.count(27)) return false;
    const auto name = request.name;
    const auto bind = [&](SpanOp op, Type owner, Type output, std::initializer_list<Type> args = {}) {
        result = {{output, args, true}, owner, request.token, Builtin::SpanOperation, static_cast<uint32_t>(op)};
        return true;
    };
    for (bool writable : {true, false}) {
        Shape parent(module, module.tables.blob(module.tables.get(27, rid, 0)));
        auto sig = request.shape;
        Type iterator{writable ? Kind::SpanEnumerator : Kind::ReadOnlySpanEnumerator};
        if (name == "GetEnumerator") {
            if (!parent.take({0x15, 0x11}) || !parent.runtime(writable ? "Span`1" : "ReadOnlySpan`1") ||
                !parent.end({1, 8})) continue;
            const auto view = writable ? span : readonly;
            return sig.take({0x20, 0}) && nested_enumerator(sig, module, writable) && sig.end({1, 0x13, 0}) &&
                   bind(SpanOp::GetEnumerator, view, iterator);
        }
        if (!nested_enumerator(parent, module, writable) || !parent.end({1, 8})) continue;
        if (name == "MoveNext") {
            return sig.end({0x20, 0, 2}) && bind(SpanOp::EnumeratorMoveNext, iterator, i32);
        }
        if (name == "get_Current" && sig.take({0x20, 0}) &&
            (writable || (sig.take({0x1f}) && sig.runtime("InAttribute", "System.Runtime.InteropServices"))) &&
            sig.end({0x10, 0x13, 0})) {
            return bind(SpanOp::EnumeratorCurrent, iterator, {Kind::ByRef});
        }
    }
    return false;
}

// Only project after verifying the complete generic member signature. A
// byte element is carried on the evaluation stack as an Int32, but its
// storage and span types must never alias their Int32 counterparts.
void byte_projection(Call& call) {
    const auto project = [](Type& type) {
        switch (type.kind) {
        case Kind::Array: type = {Kind::ByteArray}; break;
        case Kind::Span: type = {Kind::ByteSpan}; break;
        case Kind::ReadOnlySpan: type = {Kind::ReadOnlyByteSpan}; break;
        case Kind::Segment: type = {Kind::ByteSegment}; break;
        default: break;
        }
    };
    project(call.owner);
    project(call.signature.result);
    for (auto& type : call.signature.parameters) project(type);
}

bool member(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    if (name != "ToString" && name != "Equals" && name != "GetHashCode" &&
        name != "get_Empty" && name != "ToArray" && name != "CopyTo" && name != "TryCopyTo" &&
        name != "Clear" && name != "Fill" && name != "op_Equality" && name != "op_Inequality" &&
        name != "GetPinnableReference" && name != "op_Implicit") {
        return false;
    }
    const auto& module = request.module;
    const auto generic = request.int_context && generic_caller(module, request.caller);
    const auto spec = metadata::read_type_spec(module.pe, module.tables, 0x1b000000u | (request.parent >> 3),
                                               {0, generic ? 1u : 0u});
    using Element = metadata::ElementType;
    const auto& parts = spec.type.children;
    if (spec.type.kind != Element::GenericInst || parts.size() != 2 ||
        parts[0].kind != Element::ValueType || (parts[0].type_token >> 24) != 1 ||
        !(parts[1].kind == Element::I4 || parts[1].kind == Element::U1 ||
          (generic && parts[1].kind == Element::MethodVar &&
                                          parts[1].variable == 0))) {
        return false;
    }
    const auto row = parts[0].type_token & 0xffffffu;
    const bool writable = runtime_type(module, row, "Span`1");
    if (!writable && !runtime_type(module, row, "ReadOnlySpan`1")) {
        return false;
    }
    const Type owner = writable ? span : readonly;
    auto sig = request.shape;
    const auto bind = [&](SpanOp op, Signature signature) {
        Call call{std::move(signature), owner, request.token, Builtin::SpanOperation, static_cast<uint32_t>(op)};
        if (parts[1].kind == Element::U1) {
            if (op == SpanOp::Pinnable) return false;
            byte_projection(call);
        }
        result = std::move(call);
        return true;
    };
    if (name == "ToString" && sig.end({0x20, 0, 0x0e})) {
        return bind(SpanOp::SpanText, {{Kind::String}, {}, true});
    }
    // Byref-like spans cannot be boxed. Both public overrides always
    // throw, including Equals(null), unlike the typed equality operators.
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        return bind(SpanOp::UnsupportedObjectMethod, {i32, {{Kind::Object}}, true});
    }
    if (name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        return bind(SpanOp::UnsupportedObjectMethod, {i32, {}, true});
    }
    if (name == "get_Empty" && sig.take({0, 0}) && span_type(sig, owner, 0x13) && sig.end()) {
        return bind(SpanOp::Empty, {owner, {}, false});
    }
    if (name == "op_Implicit" && sig.take({0, 1}) && span_type(sig, owner, 0x13) &&
        sig.take({0x15, 0x11}) && sig.runtime("ArraySegment`1") && sig.end({1, 0x13, 0})) {
        return bind(SpanOp::AsSpan, {owner, {{Kind::Segment}}, false});
    }
    if (name == "ToArray" && sig.end({0x20, 0, 0x1d, 0x13, 0})) {
        return bind(SpanOp::ToArray, {array, {}, true});
    }
    if (name == "GetPinnableReference" && sig.take({0x20, 0}) &&
        (writable || (sig.take({0x1f}) && sig.runtime("InAttribute", "System.Runtime.InteropServices"))) &&
        sig.end({0x10, 0x13, 0})) {
        return bind(SpanOp::Pinnable, {{Kind::ByRef}, {}, true});
    }
    if (writable && name == "Clear" && sig.end({0x20, 0, 1})) {
        return bind(SpanOp::Clear, {{}, {}, true});
    }
    if (writable && name == "Fill" && sig.end({0x20, 1, 1, 0x13, 0})) {
        return bind(SpanOp::Fill, {{}, {i32}, true});
    }
    if ((name == "CopyTo" || name == "TryCopyTo") && sig.take({0x20, 1})) {
        const bool attempt = name == "TryCopyTo";
        if (sig.take({static_cast<uint8_t>(attempt ? 2 : 1)}) && span_type(sig, span, 0x13) && sig.end()) {
            return bind(attempt ? SpanOp::TryCopyTo : SpanOp::CopyTo, {attempt ? i32 : Type{}, {span}, true});
        }
    }
    if ((name == "op_Equality" || name == "op_Inequality") && sig.take({0, 2, 2}) &&
        span_type(sig, owner, 0x13) && span_type(sig, owner, 0x13) && sig.end()) {
        return bind(name == "op_Equality" ? SpanOp::Equal : SpanOp::NotEqual, {i32, {owner, owner}, false});
    }
    return false;
}

// !!0 is an element, Int32 a slice index. They must remain distinct until
// the entire signature matches, even though both occupy an I32 stack slot.
enum class Part {
    Element, Index, Offset, Array, Writable, ReadOnly, Boolean, Void, FromIndex, Range, SearchValues, Segment
};
bool match(Shape& sig, Part part) {
    switch (part) {
    case Part::Element: return sig.take({0x1e, 0});
    case Part::Index: return sig.take({8});
    case Part::Offset: return sig.take({0x10, 8});
    case Part::Array: return sig.take({0x1d, 0x1e, 0});
    case Part::Writable: return span_type(sig, span, 0x1e);
    case Part::ReadOnly: return span_type(sig, readonly, 0x1e);
    case Part::Boolean: return sig.take({2});
    case Part::Void: return sig.take({1});
    case Part::FromIndex: return range_type_ref(sig, index_type);
    case Part::Range: return range_type_ref(sig, range_type);
    case Part::Segment:
        return sig.take({0x15, 0x11}) && sig.runtime("ArraySegment`1") && sig.take({1, 0x1e, 0});
    case Part::SearchValues:
        return sig.take({0x15, 0x12}) && sig.runtime("SearchValues`1", "System.Buffers") &&
               sig.take({1, 0x1e, 0});
    }
    return false;
}

Type stack_type(Part part) {
    switch (part) {
    case Part::Offset: return {Kind::ByRef};
    case Part::Array: return array;
    case Part::Writable: return span;
    case Part::ReadOnly: return readonly;
    case Part::Void: return {};
    case Part::FromIndex: return index_type;
    case Part::Range: return range_type;
    case Part::Segment: return {Kind::Segment};
    case Part::SearchValues: return {Kind::Null};
    default: return i32;
    }
}

bool supports_default_comparer(SpanOp op, Part first) {
    if (op == SpanOp::Replace || op == SpanOp::SequenceEqual || op == SpanOp::CommonPrefixLength) {
        return true;
    }
    if (first != Part::ReadOnly) return false;
    switch (op) {
    case SpanOp::SequenceCompareTo:
    case SpanOp::StartsWith:
    case SpanOp::EndsWith:
    case SpanOp::Count:
    case SpanOp::CountAny:
    case SpanOp::Contains:
    case SpanOp::IndexOf:
    case SpanOp::LastIndexOf:
    case SpanOp::ContainsAny:
    case SpanOp::IndexOfAny:
    case SpanOp::LastIndexOfAny:
    case SpanOp::ContainsAnyExcept:
    case SpanOp::IndexOfAnyExcept:
    case SpanOp::LastIndexOfAnyExcept:
        return true;
    default: return false;
    }
}

// The second generic argument is either an Int32 comparable or the paired
// value type. Do not accept the IComparer<T> form with an Int32 argument.
bool ordered(const BindingRequest& request, Call& result) {
    auto sig = request.shape;
    const bool pair = request.method_arity == 2;
    constexpr Type null{Kind::Null};
    if (request.name == "BinarySearch") {
        if (!sig.take({0x10, static_cast<uint8_t>(request.method_arity), 2, 8})) return false;
        auto read = sig;
        const bool writable = span_type(sig, span, 0x1e);
        if (!writable && !span_type(read, readonly, 0x1e)) return false;
        auto tail = writable ? sig : read;
        if (pair) {
            if (!tail.end({0x1e, 1})) return false;
        } else if (!tail.take({0x15, 0x12}) || !tail.runtime("IComparable`1") || !tail.end({1, 0x1e, 0})) {
            return false;
        }
        result = {{i32, {writable ? span : readonly, pair ? i32 : null}, false}, {}, request.token,
                  Builtin::SpanOperation, static_cast<uint32_t>(pair ? SpanOp::BinarySearch : SpanOp::NullComparison)};
        return true;
    }
    if (!sig.take({0x10, static_cast<uint8_t>(request.method_arity)})) return false;
    const auto count = static_cast<uint8_t>(request.method_arity);
    auto with_comparison = sig;
    const bool comparison = !sig.take({count, 1});
    if (comparison && !with_comparison.take({static_cast<uint8_t>(count + 1), 1})) return false;
    auto tail = comparison ? with_comparison : sig;
    if (!span_type(tail, span, 0x1e) || (pair && !span_type(tail, span, 0x1e, 1))) return false;
    if (comparison && (!tail.take({0x15, 0x12}) || !tail.runtime("Comparison`1") ||
                       !tail.take({1, 0x1e, 0}))) return false;
    if (!tail.end()) return false;
    const auto op = comparison ? SpanOp::NullComparison : pair ? SpanOp::SortPairs : SpanOp::Sort;
    result = {{{}, {span}, false}, {}, request.token, Builtin::SpanOperation, static_cast<uint32_t>(op)};
    if (pair) result.signature.parameters.push_back(span);
    if (comparison) result.signature.parameters.push_back(null);
    return true;
}

}  // namespace

bool memory_extensions_owner(const BindingRequest& request) {
    if ((request.parent & 7) != 1) return false;
    const auto& tables = request.module.tables;
    const auto rid = request.parent >> 3;
    if (!rid || rid > tables.count(1) || tables.string(tables.get(1, rid, 1)) != "MemoryExtensions" ||
        tables.string(tables.get(1, rid, 2)) != "System") {
        return false;
    }
    const auto scope = tables.get(1, rid, 0);
    constexpr std::string_view identity =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    return (scope & 3) == 2 && metadata::read_assembly_ref(request.module.pe, tables, scope >> 2) == identity;
}

namespace {

bool extension(const BindingRequest& request, Call& result) {
    if (!memory_extensions_owner(request)) return false;
    if (request.name == "BinarySearch" || request.name == "Sort") return ordered(request, result);
    if (request.method_arity != 1) return false;
    const auto bind = [&](SpanOp op, Part output, std::initializer_list<Part> arguments) {
        const auto count = static_cast<uint8_t>(arguments.size());
        auto exact = request.shape;
        const bool comparer = !exact.take({0x10, 1, count});
        auto sig = comparer ? request.shape : exact;
        if (comparer && (!supports_default_comparer(op, *arguments.begin()) ||
            !sig.take({0x10, 1, static_cast<uint8_t>(count + 1)}))) return false;
        if (!match(sig, output)) return false;
        for (auto part : arguments) {
            if (!match(sig, part)) return false;
        }
        if (comparer) {
            const auto type = op == SpanOp::SequenceCompareTo ? "IComparer`1" : "IEqualityComparer`1";
            if (!sig.take({0x15, 0x12}) || !sig.runtime(type, "System.Collections.Generic") ||
                !sig.take({1, 0x1e, 0})) return false;
        }
        if (!sig.end()) return false;
        result = {{stack_type(output), {}, false}, {}, request.token,
                  Builtin::SpanOperation, static_cast<uint32_t>(op)};
        for (auto part : arguments) {
            result.signature.parameters.push_back(stack_type(part));
        }
        // Only a proven null comparer selects the built-in Int32 semantics.
        // Do not project arbitrary comparer objects to the default comparer.
        if (comparer) result.signature.parameters.push_back({Kind::Null});
        return true;
    };
    constexpr auto value = Part::Element, index = Part::Index, write = Part::Writable, read = Part::ReadOnly;
    const auto name = request.name;
    if (name == "AsSpan") {
        for (auto source : {Part::Array, Part::Segment}) {
            if (bind(SpanOp::AsSpan, write, {source}) ||
                bind(SpanOp::AsSpan, write, {source, index}) ||
                bind(SpanOp::AsSpan, write, {source, index, index}) ||
                bind(SpanOp::SliceFromIndex, write, {source, Part::FromIndex}) ||
                bind(SpanOp::SliceFromRange, write, {source, Part::Range})) return true;
        }
        return false;
    }
    if (name == "CopyTo") return bind(SpanOp::CopyTo, Part::Void, {Part::Array, write});
    if (name == "Reverse") return bind(SpanOp::Reverse, Part::Void, {write});
    if (name == "Replace") {
        return bind(SpanOp::Replace, Part::Void, {write, value, value}) ||
               bind(SpanOp::Replace, Part::Void, {read, write, value, value});
    }
    if (name == "ReplaceAny" || name == "ReplaceAnyExcept") {
        // Part::SearchValues maps only to a statically known null. No
        // successful replacement is implied by this argument check.
        return bind(SpanOp::NullReplaceValues, Part::Void, {write, Part::SearchValues, value}) ||
               bind(SpanOp::NullReplaceValues, Part::Void, {read, write, Part::SearchValues, value});
    }
    if (name == "CountAny") {
        return bind(SpanOp::CountAny, index, {read, read}) ||
               bind(SpanOp::NullSearchValues, index, {read, Part::SearchValues});
    }
    for (const auto first : {write, read}) {
        if (name == "Overlaps" && (bind(SpanOp::Overlaps, Part::Boolean, {first, read}) ||
            bind(SpanOp::OverlapOffset, Part::Boolean, {first, read, Part::Offset}))) {
            return true;
        }
        if (name == "Trim" || name == "TrimStart" || name == "TrimEnd") {
            const auto op = name == "Trim" ? SpanOp::Trim : name == "TrimStart" ? SpanOp::TrimStart : SpanOp::TrimEnd;
            if (bind(op, first, {first, read}) || bind(op, first, {first, value})) return true;
        }
        enum Form { Single = 1, Pair = 2, Triple = 4, Sequence = 8 };
        constexpr unsigned any = Pair | Triple | Sequence;
        struct Rule { std::string_view name; SpanOp op; Part output; unsigned forms; };
        static constexpr Rule rules[] = {
            {"Contains", SpanOp::Contains, Part::Boolean, Single},
            {"IndexOf", SpanOp::IndexOf, index, Single | Sequence},
            {"LastIndexOf", SpanOp::LastIndexOf, index, Single | Sequence},
            {"Count", SpanOp::Count, index, Single | Sequence},
            {"CommonPrefixLength", SpanOp::CommonPrefixLength, index, Sequence},
            {"SequenceEqual", SpanOp::SequenceEqual, Part::Boolean, Sequence},
            {"SequenceCompareTo", SpanOp::SequenceCompareTo, index, Sequence},
            {"StartsWith", SpanOp::StartsWith, Part::Boolean, Sequence},
            {"EndsWith", SpanOp::EndsWith, Part::Boolean, Sequence},
            {"ContainsAny", SpanOp::ContainsAny, Part::Boolean, any},
            {"IndexOfAny", SpanOp::IndexOfAny, index, any},
            {"LastIndexOfAny", SpanOp::LastIndexOfAny, index, any},
            {"ContainsAnyExcept", SpanOp::ContainsAnyExcept, Part::Boolean, any | Single},
            {"IndexOfAnyExcept", SpanOp::IndexOfAnyExcept, index, any | Single},
            {"LastIndexOfAnyExcept", SpanOp::LastIndexOfAnyExcept, index, any | Single},
            {"ContainsAnyInRange", SpanOp::ContainsAnyInRange, Part::Boolean, Pair},
            {"IndexOfAnyInRange", SpanOp::IndexOfAnyInRange, index, Pair},
            {"LastIndexOfAnyInRange", SpanOp::LastIndexOfAnyInRange, index, Pair},
            {"ContainsAnyExceptInRange", SpanOp::ContainsAnyExceptInRange, Part::Boolean, Pair},
            {"IndexOfAnyExceptInRange", SpanOp::IndexOfAnyExceptInRange, index, Pair},
            {"LastIndexOfAnyExceptInRange", SpanOp::LastIndexOfAnyExceptInRange, index, Pair},
        };
        for (const auto& rule : rules) {
            if (name != rule.name) continue;
            if ((rule.forms & Triple) &&
                bind(SpanOp::NullSearchValues, rule.output, {first, Part::SearchValues})) return true;
            const bool endpoint = first == read && (rule.op == SpanOp::StartsWith || rule.op == SpanOp::EndsWith);
            if (((endpoint || (rule.forms & Single)) && bind(rule.op, rule.output, {first, value})) ||
                ((rule.forms & Pair) && bind(rule.op, rule.output, {first, value, value})) ||
                ((rule.forms & Triple) && bind(rule.op, rule.output, {first, value, value, value})) ||
                ((rule.forms & Sequence) && bind(rule.op, rule.output, {first, read}))) {
                return true;
            }
        }
    }
    return false;
}

bool byte_extension(const BindingRequest& request, Call& result) {
    if (!request.instantiated || request.int_comparer || (request.method_arity != 1 &&
        !(request.method_arity == 2 && (request.name == "Sort" || request.name == "BinarySearch")))) return false;
    Call call;
    if (!extension(request, call)) return false;
    byte_projection(call);
    result = std::move(call);
    return true;
}

bool overlaps(const SpanView& a, const SpanView& b) {
    return a.storage == b.storage && a.length && b.length &&
           a.byte_offset < b.byte_offset + uint64_t{b.element_size} * b.length &&
           b.byte_offset < a.byte_offset + uint64_t{a.element_size} * a.length;
}

std::vector<int32_t> sorted_values(const SpanView& view) {
    std::vector<int32_t> values;
    values.reserve(view.length);
    for (uint32_t i = 0; i < view.length; ++i) values.push_back(view.get(i));
    std::sort(values.begin(), values.end());
    return values;
}

// .NET's key/value overload is unstable. Carry both elements together and
// match its median-of-three partitions, including the cutover at 16 keys.
using Item = std::pair<int32_t, int32_t>;
void sort_pairs(Item* data, uint32_t size, unsigned depth) {
    const auto less = [](const Item& x, const Item& y) { return x.first < y.first; };
    while (size > 16) {
        if (!depth) {
            std::make_heap(data, data + size, less);
            std::sort_heap(data, data + size, less);
            return;
        }
        --depth;
        const auto middle = (size - 1) / 2;
        const auto last = size - 1;
        if (less(data[middle], data[0])) std::swap(data[middle], data[0]);
        if (less(data[last], data[0])) std::swap(data[last], data[0]);
        if (less(data[last], data[middle])) std::swap(data[last], data[middle]);
        std::swap(data[middle], data[last - 1]);
        const int32_t pivot = data[last - 1].first;
        uint32_t left = 0, right = last - 1;
        for (;;) {
            while (data[++left].first < pivot) {}
            while (data[--right].first > pivot) {}
            if (left >= right) break;
            std::swap(data[left], data[right]);
        }
        std::swap(data[left], data[last - 1]);
        sort_pairs(data + left + 1, size - left - 1, depth);
        size = left;
    }
    if (size == 3) {
        if (less(data[1], data[0])) std::swap(data[1], data[0]);
        if (less(data[2], data[0])) std::swap(data[2], data[0]);
        if (less(data[2], data[1])) std::swap(data[2], data[1]);
        return;
    }
    for (uint32_t i = 1; i < size; ++i) {
        const auto next = data[i];
        uint32_t position = i;
        while (position && less(next, data[position - 1])) {
            data[position] = data[position - 1];
            --position;
        }
        data[position] = next;
    }
}

// A failure table keeps repeated-prefix searches linear. Count skips
// overlaps, whereas LastIndexOf must retain the longest matching suffix.
int32_t sequence_search(SpanOp op, const SpanView& source, const SpanView& pattern) {
    if (!pattern.length) return op == SpanOp::LastIndexOf ? static_cast<int32_t>(source.length) : 0;
    int32_t result = op == SpanOp::Count ? 0 : -1;
    if (pattern.length > source.length) return result;
    std::vector<uint32_t> prefix(pattern.length);
    const auto advance = [&](uint32_t length, int32_t value) {
        while (length && value != pattern.get(length)) length = prefix[length - 1];
        return length + (value == pattern.get(length) ? 1u : 0u);
    };
    for (uint32_t i = 1; i < pattern.length; ++i) prefix[i] = advance(prefix[i - 1], pattern.get(i));
    uint32_t matched = 0;
    for (uint32_t i = 0; i < source.length; ++i) {
        matched = advance(matched, source.get(i));
        if (matched != pattern.length) continue;
        if (op == SpanOp::Count) {
            ++result;
            matched = 0;
        } else {
            result = static_cast<int32_t>(i + 1 - matched);
            if (op == SpanOp::IndexOf) break;
            matched = prefix[matched - 1];
        }
    }
    return result;
}

SpanResult search(SpanOp op, const SpanView& a, const SpanView& b, const std::vector<int32_t>& values) {
    if (b.get && (op == SpanOp::Count || op == SpanOp::IndexOf || op == SpanOp::LastIndexOf)) {
        return {sequence_search(op, a, b)};
    }
    const bool range = op == SpanOp::ContainsAnyInRange || op == SpanOp::IndexOfAnyInRange ||
        op == SpanOp::LastIndexOfAnyInRange || op == SpanOp::ContainsAnyExceptInRange ||
        op == SpanOp::IndexOfAnyExceptInRange || op == SpanOp::LastIndexOfAnyExceptInRange;
    const bool except = op == SpanOp::ContainsAnyExcept || op == SpanOp::IndexOfAnyExcept ||
        op == SpanOp::LastIndexOfAnyExcept || op == SpanOp::ContainsAnyExceptInRange ||
        op == SpanOp::IndexOfAnyExceptInRange || op == SpanOp::LastIndexOfAnyExceptInRange;
    const auto set = b.get ? sorted_values(b) : std::vector<int32_t>{};
    const auto matches = [&](uint32_t i) {
        const auto value = a.get(i);
        if (range) {
            // .NET 10 specializes Int32 ranges to unsigned offsets. An
            // inverted interval wraps through Int32.MaxValue and MinValue.
            const auto lower = static_cast<uint32_t>(values.at(0));
            return static_cast<uint32_t>(value) - lower <= static_cast<uint32_t>(values.at(1)) - lower;
        }
        if (b.get) return std::binary_search(set.begin(), set.end(), value);
        return std::find(values.begin(), values.end(), value) != values.end();
    };
    if (op == SpanOp::Trim || op == SpanOp::TrimStart || op == SpanOp::TrimEnd) {
        uint32_t start = 0, end = a.length;
        if (op != SpanOp::TrimEnd) while (start < end && matches(start)) ++start;
        if (op != SpanOp::TrimStart) while (start < end && matches(end - 1)) --end;
        return {0, start, end - start};
    }
    const bool last = op == SpanOp::LastIndexOf || op == SpanOp::LastIndexOfAny ||
        op == SpanOp::LastIndexOfAnyExcept || op == SpanOp::LastIndexOfAnyInRange ||
        op == SpanOp::LastIndexOfAnyExceptInRange;
    const bool contains = op == SpanOp::Contains || op == SpanOp::ContainsAny ||
        op == SpanOp::ContainsAnyExcept || op == SpanOp::ContainsAnyInRange ||
        op == SpanOp::ContainsAnyExceptInRange;
    const bool count = op == SpanOp::Count || op == SpanOp::CountAny;
    int32_t total = 0;
    for (uint32_t i = 0; i < a.length; ++i) {
        const auto index = last ? a.length - i - 1 : i;
        if (matches(index) == except) continue;
        if (contains) return {1};
        if (!count) return {static_cast<int32_t>(index)};
        ++total;
    }
    return {count || contains ? total : -1};
}

}  // namespace

bool bind_constrained_interval(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > t.count(10) || (constraint >> 24) != 1) return false;
    const auto owner = t.get(10, rid, 0);
    if ((owner & 7u) != 1 || !runtime_type(module, owner >> 3, "Object")) return false;
    const auto name = t.string(t.get(10, rid, 1));
    if (name != "Equals" && name != "GetHashCode" && name != "ToString") return false;
    const auto parent = ((constraint & 0xffffffu) << 3) | 1u;
    const Shape shape(module, t.blob(t.get(10, rid, 2)));
    if (name == "Equals" && !shape.end({0x20, 1, 2, 0x1c})) return false;
    return range_member({module, token, 0, parent, name, shape, false, false}, result);
}

bool bind_spans(const BindingRequest& request, Call& result) {
    if (request.method_argument_tag == 5) return byte_extension(request, result);
    if (request.int_comparer) return comparer_extension(request, result);
    if (!request.instantiated && request.method_arity == 0 && (request.parent & 7) == 1) {
        return range_member(request, result);
    }
    if (!request.instantiated && request.method_arity == 0 && (request.parent & 7) == 4) {
        if (request.name == "get_Default") return default_comparer(request, result);
        if (request.name == "GetEnumerator" || request.name == "MoveNext" ||
            request.name == "get_Current" || request.name == ".ctor") return view_member(request, result);
        return member(request, result);
    }
    return request.instantiated && (request.method_arity == 1 || request.method_arity == 2) &&
           (request.parent & 7) == 1 && extension(request, result);
}

SpanResult run_span(SpanOp op, const SpanView& a, const SpanView& b, const std::vector<int32_t>& values,
                    uint32_t method, uint32_t il) {
    switch (op) {
    case SpanOp::AsSpan: {
        const auto start = values.empty() ? 0u : static_cast<uint32_t>(values[0]);
        const auto count = values.size() < 2 ? a.length - start : static_cast<uint32_t>(values[1]);
        if (start > a.length || count > a.length - start) fail(method, il, 6, "System.ArgumentOutOfRangeException");
        return {0, start, count};
    }
    case SpanOp::Equal:
    case SpanOp::NotEqual: {
        const bool same = a.storage == b.storage && a.byte_offset == b.byte_offset && a.length == b.length;
        return {same == (op == SpanOp::Equal)};
    }
    case SpanOp::Overlaps:
    case SpanOp::OverlapOffset: {
        if (!overlaps(a, b)) return {};
        if (op == SpanOp::Overlaps) return {1};
        const auto bytes = static_cast<int64_t>(b.byte_offset) - static_cast<int64_t>(a.byte_offset);
        if (bytes % a.element_size) fail(method, il, 6, "System.ArgumentException");
        return {1, 0, 0, static_cast<int32_t>(bytes / a.element_size)};
    }
    case SpanOp::Clear:
    case SpanOp::Fill: {
        const auto value = op == SpanOp::Clear ? 0 : values.at(0);
        for (uint32_t i = 0; i < a.length; ++i) a.set(i, value);
        return {};
    }
    case SpanOp::CopyTo:
    case SpanOp::TryCopyTo: {
        if (a.length > b.length) {
            if (op == SpanOp::TryCopyTo) return {};
            fail(method, il, 6, "System.ArgumentException");
        }
        const bool backwards = overlaps(a, b) && b.byte_offset > a.byte_offset;
        for (uint32_t i = 0; i < a.length; ++i) {
            const auto index = backwards ? a.length - i - 1 : i;
            b.set(index, a.get(index));
        }
        return {1};
    }
    case SpanOp::NullReplaceValues:
    case SpanOp::Replace: {
        const auto& target = b.get ? b : a;
        if (a.length > target.length || (overlaps(a, target) && a.byte_offset != target.byte_offset)) {
            fail(method, il, 6, "System.ArgumentException");
        }
        if (op == SpanOp::NullReplaceValues) {
            // The destination overload copies the source before the in-place
            // operation validates the set. This write survives the exception.
            if (b.get) {
                for (uint32_t i = 0; i < a.length; ++i) b.set(i, a.get(i));
            }
            fail(method, il, 6, "System.ArgumentNullException");
        }
        for (uint32_t i = 0; i < a.length; ++i) {
            const auto value = a.get(i);
            target.set(i, value == values.at(0) ? values.at(1) : value);
        }
        return {};
    }
    case SpanOp::Reverse:
        for (uint32_t i = 0; i < a.length / 2; ++i) {
            const auto other = a.length - i - 1;
            const auto left = a.get(i);
            a.set(i, a.get(other));
            a.set(other, left);
        }
        return {};
    case SpanOp::NullComparison:
        fail(method, il, 6, "System.ArgumentNullException");
    case SpanOp::BinarySearch: {
        const auto key = values.at(0);
        uint32_t low = 0, high = a.length;
        while (low < high) {
            const auto mid = low + (high - low - 1) / 2;
            const auto element = a.get(mid);
            if (element == key) return {static_cast<int32_t>(mid)};
            if (element < key) low = mid + 1;
            else high = mid;
        }
        return {~static_cast<int32_t>(low)};
    }
    case SpanOp::SortPairs: {
        if (a.length != b.length) fail(method, il, 6, "System.ArgumentException");
        if (overlaps(a, b)) fail(method, il, 5, "overlapping sort keys and items");
        std::vector<Item> pairs;
        pairs.reserve(a.length);
        for (uint32_t i = 0; i < a.length; ++i) pairs.emplace_back(a.get(i), b.get(i));
        unsigned depth = 0;
        for (auto n = a.length; n; n >>= 1) depth += 2;
        sort_pairs(pairs.data(), a.length, depth);
        for (uint32_t i = 0; i < a.length; ++i) {
            a.set(i, pairs[i].first);
            b.set(i, pairs[i].second);
        }
        return {};
    }
    case SpanOp::Sort: {
        const auto sorted = sorted_values(a);
        for (uint32_t i = 0; i < a.length; ++i) a.set(i, sorted[i]);
        return {};
    }
    case SpanOp::StartsWith:
    case SpanOp::EndsWith: {
        const uint32_t count = b.get ? b.length : 1;
        if (a.length < count) return {};
        const auto start = op == SpanOp::StartsWith ? 0 : a.length - count;
        for (uint32_t i = 0; i < count; ++i) {
            if (a.get(start + i) != (b.get ? b.get(i) : values.at(0))) return {};
        }
        return {1};
    }
    case SpanOp::CommonPrefixLength:
    case SpanOp::SequenceCompareTo:
    case SpanOp::SequenceEqual: {
        const auto length = std::min(a.length, b.length);
        uint32_t i = 0;
        while (i < length && a.get(i) == b.get(i)) ++i;
        if (op == SpanOp::CommonPrefixLength) return {static_cast<int32_t>(i)};
        if (op == SpanOp::SequenceEqual) return {i == a.length && i == b.length};
        if (a.element_size == 1) {
            if (i < length) return {a.get(i) - b.get(i)};
            return {static_cast<int32_t>(a.length) - static_cast<int32_t>(b.length)};
        }
        if (i < length) return {a.get(i) < b.get(i) ? -1 : 1};
        return {(a.length > b.length) - (a.length < b.length)};
    }
    default:
        if (op >= SpanOp::Trim && op <= SpanOp::LastIndexOfAnyExceptInRange) {
            return search(op, a, b, values);
        }
        fail(method, il, 5, "unsupported span operation");
    }
}

}  // namespace novaclr::vm::typed
