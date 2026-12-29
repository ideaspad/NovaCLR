// Included by managed_calls.cpp. The call-site projection and its backing
// plan have exactly the lifetime of the module catalog.
#include "vm/typed/linked_span_transfer.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/storage.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/linked_span.h"
#include "vm/typed/linked_resource.h"
#include "metadata/user_string.h"

#include <array>
#include <limits>

namespace novaclr::vm::typed {
namespace span_transfer_detail {

using Op = SpanTransferRequest::Operation;

inline bool span_type(const Module& core, uint32_t type, bool readonly) {
    if (type >> 24 != 2) return false;
    const auto& t = core.tables;
    const auto row = type & 0xffffffu;
    return row && row <= t.count(2) && t.string(t.get(2, row, 2)) == "System" &&
           t.string(t.get(2, row, 1)) == (readonly ? "ReadOnlySpan`1" : "Span`1");
}

inline bool span(Shape& sig, bool core, bool readonly, uint8_t variable) {
    uint32_t type = 0;
    return sig.take({0x15, 0x11}) && (core ? sig.type_def(type) && span_type(sig.module(), type, readonly)
                                         : sig.runtime(readonly ? "ReadOnlySpan`1" : "Span`1")) &&
           sig.take({1, variable, 0});
}

// Char uses a separate owner pool. A writable span is backed only by a
// char array, while read-only views can also borrow UTF-16 string storage.
constexpr SpanElement string_element{3, {Kind::I32, 3}, Kind::CharArray};
// Single uses a distinct span address kind but shares the four-byte
// storage projection. Only the checked snapshot graph is enabled here.
constexpr SpanElement single_element{12, {Kind::F32}, Kind::SingleArray};

inline bool system(Shape& sig, bool core, std::string_view name) {
    if (!core) return sig.runtime(name);
    uint32_t token = 0;
    if (!sig.type_def(token)) return false;
    const auto& t = sig.module().tables;
    const auto row = token & 0xffffffu;
    return row && row <= t.count(2) && t.string(t.get(2, row, 2)) == "System" &&
           t.string(t.get(2, row, 1)) == name;
}

inline bool chars(Shape& sig, bool core) {
    return sig.take({0x15, 0x11}) && system(sig, core, "ReadOnlySpan`1") && sig.take({1, 3});
}

// Parameter and return types are checked in their own module. A TypeRef in
// the caller cannot be compared numerically with a TypeDef in CoreLib.
inline bool signature(Shape sig, std::string_view name, bool core, bool readonly, Op op, uint8_t arity) {
    switch (op) {
    case Op::SubArray:
        return !readonly && arity == 2 && name == "GetSubArray" &&
               sig.take({0x10, 1, 2, 0x1d, 0x1e, 0, 0x1d, 0x1e, 0, 0x11}) &&
               system(sig, core, "Range") && sig.end();
    case Op::IndexOffset:
        return readonly && arity == 1 && name == "GetOffset" && sig.end({0x20, 1, 8, 8});
    case Op::RangeOffsets:
        return readonly && arity == 1 && name == "GetOffsetAndLength" &&
               sig.take({0x20, 1, 0x15, 0x11}) && system(sig, core, "ValueTuple`2") &&
               sig.end({2, 8, 8, 8});
    case Op::RangeStart: case Op::RangeEnd:
        return readonly && !arity && name == (op == Op::RangeStart ? "get_Start" : "get_End") &&
               sig.take({0x20, 0, 0x11}) && system(sig, core, "Index") && sig.end();
    case Op::IndexValue:
        return readonly && !arity && name == "get_Value" && sig.end({0x20, 0, 8});
    case Op::IndexFromEnd:
        return readonly && !arity && name == "get_IsFromEnd" && sig.end({0x20, 0, 2});
    case Op::String: case Op::StringIndex: case Op::StringRange:
        if (name != "AsSpan" || !readonly || !sig.take({0, arity}) ||
            !chars(sig, core) || !sig.take({0x0e})) return false;
        if (op == Op::String)
            return arity == 1 ? sig.end() : arity == 2 ? sig.end({8}) : arity == 3 && sig.end({8, 8});
        return arity == 2 && sig.take({0x11}) &&
               system(sig, core, op == Op::StringIndex ? "Index" : "Range") && sig.end();
    case Op::Array:
        return name == "AsSpan" && !readonly && sig.take({0x10, 1, arity}) &&
               span(sig, core, false, 0x1e) && sig.take({0x1d, 0x1e, 0}) &&
               (arity == 1 ? sig.end() : arity == 2 ? sig.end({8}) : arity == 3 && sig.end({8, 8}));
    case Op::ImplicitArray:
        return name == "op_Implicit" && arity == 1 && sig.take({0, 1}) &&
               span(sig, core, readonly, 0x13) && sig.end({0x1d, 0x13, 0});
    case Op::SegmentCtor:
        return core && !readonly && arity == 3 && name == ".ctor" &&
               sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8});
    case Op::ArrayCtor:
        return name == ".ctor" && sig.take({0x20, arity, 1, 0x1d, 0x13, 0}) &&
               (arity == 1 ? sig.end() : arity == 3 && sig.end({8, 8}));
    case Op::ReadOnly:
        return name == "op_Implicit" && !readonly && arity == 1 && sig.take({0, 1}) &&
               span(sig, core, true, 0x13) && span(sig, core, false, 0x13) && sig.end();
    case Op::Slice:
        return name == "Slice" && sig.take({0x20, arity}) && span(sig, core, readonly, 0x13) &&
               (arity == 1 ? sig.end({8}) : arity == 2 && sig.end({8, 8}));
    case Op::StringCopy:
    case Op::StringTryCopy:
        return readonly && arity == 1 && name == (op == Op::StringCopy ? "CopyTo" : "TryCopyTo") &&
               sig.take({0x20, 1, static_cast<uint8_t>(op == Op::StringCopy ? 1 : 2), 0x15, 0x11}) &&
               system(sig, core, "Span`1") && sig.end({1, 3});
    case Op::StringToArray:
        return name == "ToCharArray" && !arity && sig.end({0x20, 0, 0x1d, 3});
    case Op::MemoryCtor:
    case Op::MemorySlice:
    case Op::MemorySpan:
    case Op::MemoryLength:
    case Op::MemoryIsEmpty:
    case Op::MemoryEmpty:
    case Op::MemoryArray:
    case Op::MemoryReadOnly:
    case Op::MemorySegment:
    case Op::SegmentArray:
    case Op::SegmentOffset:
    case Op::SegmentCount:
        // Memory and segment operations have their own signature checks.
        return false;
    case Op::SpanToArray:
    case Op::MemoryToArray:
        return name == "ToArray" && !arity && sig.end({0x20, 0, 0x1d, 0x13, 0});
    case Op::Length:
        return name == "get_Length" && !arity && sig.end({0x20, 0, 8});
    case Op::Copy:
    case Op::TryCopy:
        return name == (op == Op::Copy ? "CopyTo" : "TryCopyTo") && arity == 1 &&
               sig.take({0x20, 1, static_cast<uint8_t>(op == Op::Copy ? 1 : 2)}) &&
               span(sig, core, false, 0x13) && sig.end();
    }
    return false;
}

inline const SpanElement* element(Shape sig, const std::vector<Type>& method,
                                  const std::vector<Type>& declaring, bool allow_char = false) {
    if (allow_char && sig.end({3})) return &string_element;
    for (const auto& item : span_elements) if (sig.end({item.tag})) return &item;
    const bool instance = sig.take({0x13});
    if (!instance && !sig.take({0x1e})) return nullptr;
    const auto& arguments = instance ? declaring : method;
    for (size_t i = 0; i < arguments.size() && i < 128; ++i) {
        if (!sig.end({static_cast<uint8_t>(i)})) continue;
        if (allow_char && arguments[i] == string_element.scalar) return &string_element;
        for (const auto& item : span_elements) if (arguments[i] == item.scalar) return &item;
    }
    return nullptr;
}

#include "vm/typed/linked_memory_view.inc"

}  // namespace span_transfer_detail

bool SpanTransferRequest::parse(const Module& source, uint32_t token, const std::vector<Type>& method,
                                const std::vector<Type>& declaring, SpanTransferRequest& request) {
    const auto& t = source.tables;
    uint32_t row = token & 0xffffffu;
    if (!row) return false;
    const bool array = token >> 24 == 43;
    if (array) {
        if (row > t.count(43)) return false;
        const auto member = t.get(43, row, 0);
        if (!(member & 1u)) return false;
        row = member >> 1;
    } else if (token >> 24 != 10) return false;
    if (!row || row > t.count(10)) return false;
    const auto name = t.string(t.get(10, row, 1));
    const auto parent = t.get(10, row, 0);
    const auto owner = parent >> 3;
    if (!owner) return false;
    bool readonly = false;
    const SpanElement* item = nullptr;
    if (!array && span_transfer_detail::memory_request(source, token, name, row, method, declaring, request))
        return true;
    if (!array && (parent & 7u) == 1 && owner <= t.count(1) &&
        (name == "GetOffset" || name == "GetOffsetAndLength" || name == "get_Start" ||
         name == "get_End" || name == "get_Value" || name == "get_IsFromEnd")) {
        const auto op = name == "GetOffset" ? Operation::IndexOffset :
                        name == "GetOffsetAndLength" ? Operation::RangeOffsets :
                        name == "get_Start" ? Operation::RangeStart : name == "get_End" ? Operation::RangeEnd :
                        name == "get_Value" ? Operation::IndexValue : Operation::IndexFromEnd;
        const uint8_t arity = op == Operation::IndexOffset || op == Operation::RangeOffsets ? 1 : 0;
        // A direct instance call has no generic element. An empty descriptor
        // keeps these receiver values out of the array and span adapters.
        const SpanTransferRequest candidate{token, {}, op, true, arity};
        Shape sig(source, t.blob(t.get(10, row, 2)));
        if (!runtime_type(source, owner, candidate.range_receiver() ? "Range" : "Index") ||
            !span_transfer_detail::signature(sig, name, false, true, op, arity)) return false;
        request = candidate;
        return true;
    }
    if (!array && (name == "ToCharArray" || name == "CopyTo" || name == "TryCopyTo") &&
        (parent & 7u) == 1 && runtime_type(source, owner, "String")) {
        Shape sig(source, t.blob(t.get(10, row, 2)));
        const auto op = name == "ToCharArray" ? Operation::StringToArray :
                        name == "CopyTo" ? Operation::StringCopy : Operation::StringTryCopy;
        const uint8_t arity = op == Operation::StringToArray ? 0 : 1;
        if (!span_transfer_detail::signature(sig, name, false, true, op, arity)) return false;
        request = {token, span_transfer_detail::string_element, op, true, arity};
        return true;
    }
    if (!array && name == "AsSpan") {
        Shape sig(source, t.blob(t.get(10, row, 2)));
        if (!memory_extensions_owner({source, token, 0, parent, name, sig, false, false})) return false;
        for (auto op : {Operation::String, Operation::StringIndex, Operation::StringRange}) {
            for (uint8_t arity = 1; arity <= 3; ++arity) {
                if (!span_transfer_detail::signature(sig, name, false, true, op, arity)) continue;
                request = {token, span_transfer_detail::string_element, op, true, arity};
                return true;
            }
        }
        return false;
    }
    if (array && name == "GetSubArray") {
        if ((parent & 7u) != 1 || owner > t.count(1) ||
            !runtime_type(source, owner, "RuntimeHelpers", "System.Runtime.CompilerServices")) return false;
        Shape sig(source, t.blob(t.get(10, row, 2)));
        Shape spec(source, t.blob(t.get(43, token & 0xffffffu, 1)));
        if (!span_transfer_detail::signature(sig, name, false, false, Operation::SubArray, 2) ||
            !spec.take({10, 1})) return false;
        item = span_transfer_detail::element(spec, method, declaring, true);
        if (!item) return false;
        request = {token, *item, Operation::SubArray, false, 2};
        return true;
    }
    if (array) {
        if (name != "AsSpan" || (parent & 7u) != 1 || owner > t.count(1) ||
            !memory_extensions_owner({source, token, 0, parent, name,
                                      Shape(source, t.blob(t.get(10, row, 2))), true, false})) return false;
        Shape spec(source, t.blob(t.get(43, token & 0xffffffu, 1)));
        if (!spec.take({10, 1})) return false;
        item = span_transfer_detail::element(spec, method, declaring, true);
    } else {
        if ((parent & 7u) != 4 || owner > t.count(27) ||
            (name != "op_Implicit" && name != "get_Length" && name != "Slice" &&
             name != "CopyTo" && name != "TryCopyTo" && name != "ToArray")) return false;
        Shape spec(source, t.blob(t.get(27, owner, 0)));
        if (!spec.take({0x15, 0x11})) return false;
        readonly = spec.runtime("ReadOnlySpan`1");
        if ((!readonly && !spec.runtime("Span`1")) || !spec.take({1})) return false;
        if (name == "ToArray" && spec.end({span_transfer_detail::single_element.tag}))
            item = &span_transfer_detail::single_element;
        else item = span_transfer_detail::element(spec, method, declaring, true);
    }
    if (!item) return false;
    if (name == "Slice" || name == "get_Length") {
        // Keep the existing checked projection for concrete span receivers.
        // This graph closes the missing caller variables on the same overloads.
        uint32_t assembly = 0;
        uint8_t count = 0;
        if (linked_span_request(source, token, assembly, count)) return false;
    }
    if ((item->tag == 3 && name == "op_Implicit") ||
        ((item->tag == 3 || item == &span_transfer_detail::single_element) && name == "ToArray")) {
        Shape sig(source, t.blob(t.get(10, row, 2)));
        const auto op = name == "ToArray" ? Operation::SpanToArray : Operation::ImplicitArray;
        const uint8_t arity = op == Operation::SpanToArray ? 0 : 1;
        if (span_transfer_detail::signature(sig, name, false, readonly, op, arity)) {
            request = {token, *item, op, readonly, arity};
            return true;
        }
    }
    if (name == "ToArray") return false;
    const auto op = array ? Operation::Array : name == "Slice" ? Operation::Slice :
                    name == "get_Length" ? Operation::Length : name == "op_Implicit" ? Operation::ReadOnly :
                    name == "CopyTo" ? Operation::Copy : Operation::TryCopy;
    Shape sig(source, t.blob(t.get(10, row, 2)));
    for (uint8_t arity = 0; arity <= 3; ++arity) {
        if (!span_transfer_detail::signature(sig, name, false, readonly, op, arity)) continue;
        request = {token, *item, op, readonly, arity};
        return true;
    }
    return false;
}

Call SpanTransferRequest::binding() const {
    if (memory()) return span_transfer_detail::memory_binding(*this);
    if (operation == Operation::SegmentCtor || extract() || segment_getter())
        throw metadata::ParseError{5, 0, "internal segment constructor is not a span binding"};
    Call bound{};
    bound.builtin = Builtin::LinkedSpanTransfer;
    bound.id = element.tag;
    bound.method = token;
    auto& sig = bound.signature;
    if (subarray()) {
        sig.parameters = {{element.array}, {Kind::RangeValue}};
        sig.result = {element.array};
        return bound;
    }
    if (interval()) {
        bound.owner = {range_receiver() ? Kind::RangeValue : Kind::IndexValue};
        sig.instance = true;
        if (arity) sig.parameters.push_back({Kind::I32});
        sig.result = operation == Operation::RangeOffsets ? Type{Kind::ValueTuple, 2} :
                     range_receiver() ? Type{Kind::IndexValue} : Type{Kind::I32};
        return bound;
    }
    if (string_copy()) {
        bound.owner = {Kind::String};
        sig.instance = true;
        if (string_to_span()) {
            sig.parameters.push_back({Kind::CharSpan});
            if (operation == Operation::StringTryCopy) sig.result = {Kind::I32};
        } else sig.result = {Kind::CharArray};
        return bound;
    }
    if (text()) {
        sig.result = {Kind::ReadOnlyCharSpan};
        sig.parameters.push_back({Kind::String});
        if (operation == Operation::StringIndex) sig.parameters.push_back({Kind::IndexValue});
        else if (operation == Operation::StringRange) sig.parameters.push_back({Kind::RangeValue});
        else while (sig.parameters.size() < arity) sig.parameters.push_back({Kind::I32});
        return bound;
    }
    sig.instance = !array() && operation != Operation::ReadOnly;
    if (sig.instance) bound.owner = span_type(readonly);
    if (view()) sig.result = span_type(readonly || operation == Operation::ReadOnly);
    else if (span_snapshot()) sig.result = {element.array};
    else if (operation != Operation::Copy) sig.result = {Kind::I32};
    if (array() || operation == Operation::ArrayCtor) sig.parameters.push_back({element.array});
    if (copy() || operation == Operation::ReadOnly) sig.parameters.push_back(span_type(false));
    while (sig.parameters.size() < arity) sig.parameters.push_back({Kind::I32});
    return bound;
}

struct LinkedSpanTransfer::Builder {
    using Op = SpanTransferRequest::Operation;
    LinkedSpanTransfer& graph;
    const Module& core;

    static void check(bool ok, size_t at = 0) {
        if (!ok) throw metadata::ParseError{5, at, "unsupported span transfer IL"};
    }

    const Method& find(uint32_t owner, Op op, bool readonly, uint8_t arity, bool byref = false) const {
        const auto& t = core.tables;
        check(owner && owner <= t.count(2));
        const auto end = owner < t.count(2) ? t.get(2, owner + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (auto row = t.get(2, owner, 5); row < end; ++row) {
            const auto& m = core.image.methods.at(row - 1);
            Shape sig(core, {m.signature_offset, m.signature_size});
            if (byref ? m.name != ".ctor" || !sig.end({0x20, 2, 1, 0x10, 0x13, 0, 8})
                      : !span_transfer_detail::signature(sig, m.name, true, readonly, op, arity)) continue;
            if (op == Op::SubArray) {
                check(!found && m.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                      m.flags == 0x96 && !m.impl_flags && m.calling_convention == 0x10);
                found = &m;
                continue;
            }
            const auto extension = op == Op::Array || op == Op::String ||
                                   op == Op::StringIndex || op == Op::StringRange;
            const bool segment = op == Op::SegmentCtor;
            const bool interval = graph.request_.interval();
            const bool getter = interval && !arity;
            const auto owner_name = interval ? (graph.request_.range_receiver() ? "System.Range" : "System.Index") :
                                    extension ? "System.MemoryExtensions" :
                                    op == Op::StringToArray || op == Op::StringCopy || op == Op::StringTryCopy ?
                                        "System.String" :
                                    segment ? "System.ArraySegment`1" :
                                    readonly ? "System.ReadOnlySpan`1" : "System.Span`1";
            const bool conversion = op == Op::ReadOnly || op == Op::ImplicitArray;
            const auto flags = byref ? 0x1883 : segment || op == Op::ArrayCtor ? 0x1886 : extension ? 0x96 :
                               op == Op::Length || getter ? 0x886 : conversion ? 0x896 : 0x86;
            const auto inline_hint = !getter && !segment && !conversion && op != Op::Length &&
                                     op != Op::TryCopy && op != Op::StringToArray &&
                                     ((op != Op::MemoryToArray && op != Op::SpanToArray) || !readonly);
            check(!found && m.type == owner_name && m.flags == flags && m.impl_flags == (inline_hint ? 0x100 : 0));
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    bool reference(uint32_t token, uint8_t variable, uint32_t& type, bool& readonly) const {
        const auto& t = core.tables;
        const auto row = token & 0xffffffu;
        if (token >> 24 != 27 || !row || row > t.count(27)) return false;
        Shape sig(core, t.blob(t.get(27, row, 0)));
        if (!sig.take({0x15, 0x11}) || !sig.type_def(type)) return false;
        if (variable == 3 || (graph.request_.text() && variable == 0x1e)) {
            readonly = variable != 3;
            return span_transfer_detail::span_type(core, type, readonly) && sig.end({1, 3});
        }
        if (!sig.end({1, variable, 0})) return false;
        readonly = span_transfer_detail::span_type(core, type, true);
        return readonly || span_transfer_detail::span_type(core, type, false);
    }

#include "vm/typed/linked_span_string.inc"
#include "vm/typed/linked_memory_view_bind.inc"
#include "vm/typed/linked_memory_segment_bind.inc"
#include "vm/typed/linked_subarray_bind.inc"

    // ArraySegment<T> stores a managed array and two scalars. The generic
    // field MemberRef is relative to the declaring type, never the caller.
    Edge segment_field(const Method& caller, const Instruction& ins, uint32_t parent,
                       std::string_view name, Shape ref) const {
        const auto& t = core.tables;
        const auto row = parent >> 3;
        const bool store = ins.op == 0x7d && caller.name == ".ctor";
        const bool read = ins.op == 0x7b &&
            ((caller.name == "get_Array" && name == "_array") ||
             (caller.name == "get_Offset" && name == "_offset") ||
             (caller.name == "get_Count" && name == "_count"));
        check((store || read) && caller.type == "System.ArraySegment`1" &&
              (parent & 7u) == 4 && row && row <= t.count(27), ins.il);
        Shape sig(core, t.blob(t.get(27, row, 0)));
        uint32_t owner = 0;
        check(sig.take({0x15, 0x11}) && sig.type_def(owner) && sig.end({1, 0x13, 0}) &&
              core.owners.at(caller.token) == owner && named(owner, "ArraySegment`1"), ins.il);
        const auto rid = owner & 0xffffffu;
        const auto end = rid < t.count(2) ? t.get(2, rid + 1, 4) : t.count(4) + 1;
        Action action = Action::None;
        for (auto field = t.get(2, rid, 4); field < end; ++field) {
            if (t.string(t.get(4, field, 1)) != name) continue;
            check(action == Action::None && t.get(4, field, 0) == 0x21, ins.il);
            Shape definition(core, t.blob(t.get(4, field, 2)));
            if (name == "_array") {
                check(ref.end({6, 0x1d, 0x13, 0}) && definition.end({6, 0x1d, 0x13, 0}), ins.il);
                action = Action::SegmentArray;
            } else {
                check((name == "_offset" || name == "_count") && ref.end({6, 8}) && definition.end({6, 8}), ins.il);
                action = name == "_offset" ? Action::SegmentOffset : Action::Length;
            }
        }
        check(action != Action::None, ins.il);
        return {action};
    }

    Edge member(const Method& caller, const Instruction& ins) {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check(ins.operand >> 24 == 10 && row && row <= t.count(10), ins.il);
        const auto parent = t.get(10, row, 0);
        const auto name = t.string(t.get(10, row, 1));
        const bool reference_getter = graph.request_.memory() &&
            caller.type == "System.Runtime.InteropServices.MemoryMarshal" && caller.name == "GetReference";
        // Only the String root names Span<char> directly. Its nested Span<T>
        // methods continue to use !0, including the backing field MemberRef.
        const bool destination_char = graph.request_.string_to_span() && caller.token == graph.target().token;
        const uint8_t variable = destination_char ? 3 :
                                 caller.type == "System.MemoryExtensions" || reference_getter ? 0x1e : 0x13;
        Shape sig(core, t.blob(t.get(10, row, 2)));
        if ((graph.request_.text() || graph.request_.interval() || graph.request_.subarray()) &&
            (caller.type == "System.ValueTuple`2" || caller.type == "System.Range" ||
             name == "Item1" || name == "Item2"))
            return pair_member(caller, ins, parent, name, sig);
        uint32_t type = 0;
        bool readonly = false;
        if (memory_owner(caller) && (ins.op == 0x7b || ins.op == 0x7d || ins.op == 0x6f ||
            (ins.op == 0x73 && caller.name != "get_Span") || (ins.op == 0x28 && name == "get_Span")))
            return memory_member(caller, ins, parent, name, sig);
        if (graph.request_.extract() && (caller.name == "TryGetArray" || ins.op == 0x7e ||
            ins.op == 0x80 || (caller.name == ".cctor" && ins.op == 0x73)))
            return segment_member(caller, ins, parent, name, sig);
        if (graph.request_.operation == Op::SegmentCtor || graph.request_.segment_getter() ||
            (graph.request_.extract() && caller.type == "System.ArraySegment`1"))
            return segment_field(caller, ins, parent, name, sig);
        check((parent & 7u) == 4 && reference(0x1b000000u | (parent >> 3), variable, type, readonly), ins.il);
        if (ins.op == 0x7b || ins.op == 0x7d) {
            // A readonly source also reads the writable destination's reference.
            const bool destination = !readonly && name == "_reference" && ins.op == 0x7b &&
                                     (caller.name == "CopyTo" || caller.name == "TryCopyTo" || reference_getter);
            check(destination || caller.type == (readonly ? "System.ReadOnlySpan`1" : "System.Span`1"), ins.il);
            if (name == "_reference" && sig.end({6, 0x10, 0x13, 0})) return {Action::Reference};
            check(name == "_length" && sig.end({6, 8}), ins.il);
            return {Action::Length};
        }
        if (ins.op == 0x28 && name == "ToArray") {
            check(memory_owner(caller) && caller.name == "ToArray" && readonly == graph.request_.readonly &&
                  sig.end({0x20, 0, 0x1d, 0x13, 0}), ins.il);
            return nested(find(type & 0xffffffu, Op::MemoryToArray, readonly, 0));
        }
        if (ins.op == 0x28 && name == "get_Length" && !readonly && sig.end({0x20, 0, 8}))
            return nested(find(type & 0xffffffu, Op::Length, false, 0));
        check(ins.op == 0x73 && name == ".ctor", ins.il);
        const bool byref = sig.end({0x20, 2, 1, 0x10, 0x13, 0, 8});
        const auto arity = byref ? 2u : sig.end({0x20, 1, 1, 0x1d, 0x13, 0}) ? 1u : 3u;
        check(arity != 3 || sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8}), ins.il);
        return nested(find(type & 0xffffffu, Op::ArrayCtor, readonly, static_cast<uint8_t>(arity), byref), true);
    }

    Edge nested(const Method& callee, bool construct = false) {
        const auto id = bind(callee);
        return {construct ? Action::Construct : Action::Call, id, &callee};
    }

    Edge generic(const Method& caller, const Instruction& ins) {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check(row && row <= t.count(43), ins.il);
        const auto method = t.get(43, row, 0);
        check(!(method & 1u) && method && (method >> 1) <= core.image.methods.size(), ins.il);
        const auto& m = core.image.methods.at((method >> 1) - 1);
        Shape args(core, t.blob(t.get(43, row, 1)));
        Shape sig(core, {m.signature_offset, m.signature_size});
        if (graph.request_.extract() && caller.name == "TryGetArray") {
            check(m.type == "System.Runtime.CompilerServices.Unsafe" && m.name == "As" &&
                  m.flags == 0x96 && m.impl_flags == 0x100 && sig.end({0x10, 1, 1, 0x1e, 0, 0x1c}), ins.il);
            if (args.end({10, 1, 0x1d, 0x1e, 0})) return {Action::ArrayCast, 0, &m};
            uint32_t manager = 0;
            check(args.take({10, 1, 0x15, 0x12}) && args.type_def(manager) &&
                  named(manager, "MemoryManager`1", "System.Buffers") && args.end({1, 0x1e, 0}), ins.il);
            return {Action::Unreachable, 0, &m};
        }
        if (memory_owner(caller) && caller.name == "get_Span")
            return memory_generic(m, args, sig, ins);
        const bool subarray = graph.request_.subarray() && caller.name == "GetSubArray";
        if ((subarray && m.type == "System.Runtime.CompilerServices.Unsafe") ||
            (graph.request_.subarray() && caller.name == "get_ExposedClassObject"))
            return subarray_generic(caller, m, args, sig, ins);
        const uint8_t variable = subarray || caller.type == "System.MemoryExtensions" ||
                                 caller.type == "System.Buffer" ? 0x1e : 0x13;
        if (m.type == "System.Runtime.CompilerServices.Unsafe" && m.flags == 0x96 && m.impl_flags == 0x100) {
            if (m.name == "As" && args.end({10, 2, 0x1e, 0, 5}) &&
                sig.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0})) return {Action::As, 0, &m};
            if (m.name == "Add" && (graph.request_.text() ? args.end({10, 1, 3})
                                                         : args.end({10, 1, variable, 0})) &&
                sig.end({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18})) return {Action::Add, 0, &m};
        }
        const bool chars = graph.request_.string_copy() && caller.type == "System.String";
        check(chars ? args.end({10, 1, 3}) : args.end({10, 1, variable, 0}), ins.il);
        if (m.type == "System.Array" && m.name == "Empty") {
            check(graph.request_.snapshot() &&
                  caller.name == (subarray ? "GetSubArray" : chars ? "ToCharArray" : "ToArray") &&
                  !graph.empty_ &&
                  sig.end({0x10, 1, 0, 0x1d, 0x1e, 0}), ins.il);
            graph.empty_ = std::make_shared<LinkedArrayEmpty>(core, m.token, core.owners.at(m.token),
                                                              graph.request_.element.array);
            graph.bytes_ += graph.empty_->bytes();
            return {Action::ArrayEmpty, 0, &m};
        }
        if (m.type == "System.Buffer" && m.name == "Memmove" && m.flags == 0x93 && m.impl_flags == 0x100 &&
            sig.end({0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19})) return nested(m);
        if (m.type == "System.Runtime.InteropServices.MemoryMarshal" && m.name == "GetArrayDataReference" &&
            m.flags == 0x96 && !m.impl_flags && sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}))
            return {Action::ArrayReference, 0, &m};
        check(m.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
              m.name == "IsReferenceOrContainsReferences" && m.flags == 0x96 && !m.impl_flags &&
              sig.end({0x10, 1, 0, 2}), ins.il);
        return {Action::ContainsReferences, 0, &m};
    }

    bool named(uint32_t type, std::string_view name, std::string_view space = "System") const {
        if (type >> 24 != 2) return false;
        const auto row = type & 0xffffffu;
        const auto& t = core.tables;
        return row && row <= t.count(2) && t.string(t.get(2, row, 1)) == name &&
               t.string(t.get(2, row, 2)) == space;
    }

    uint32_t system_type(std::string_view name) const {
        uint32_t found = 0;
        for (const auto& c : core.classes) {
            if (c.second.enclosing || c.second.generic || !named(c.first, name)) continue;
            check(!found);
            found = c.first;
        }
        check(found != 0);
        return found;
    }

    uint32_t scalar_type() const {
        // The tag selects a primitive TypeDef, never a host address or a
        // precomputed result for a particular application.
        constexpr const char* names[] = {"", "", "Boolean", "Char", "SByte", "Byte", "Int16",
                                         "UInt16", "Int32", "UInt32", "Int64", "UInt64", "Single", "Double"};
        const auto tag = graph.request_.element.tag;
        check(tag >= 2 && tag < std::size(names));
        const auto token = system_type(names[tag]);
        check(named(core.classes.at(token).base, "ValueType"));
        return (token & 0xffffffu) << 2;
    }

    const Method& value_override(const Method& slot) const {
        const auto owner = system_type("RuntimeType");
        const auto info = core.classes.at(owner).base;
        check(named(info, "TypeInfo", "System.Reflection") && core.classes.at(info).base == core.owners.at(slot.token));
        const auto& t = core.tables;
        const Method* result = nullptr;
        for (const auto type : {info, owner}) {
            const auto rid = type & 0xffffffu;
            const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
            for (auto row = t.get(2, rid, 5); row < end; ++row) {
                const auto& m = core.image.methods.at(row - 1);
                if (m.name != slot.name || !Shape(core, {m.signature_offset, m.signature_size}).end({0x20, 0, 2}))
                    continue;
                check(!result && type == owner && m.flags == 0xc4 && !m.impl_flags);
                result = &m;
            }
        }
        check(result != nullptr);
        return *result;
    }

    Edge type_field(const Method& caller, const Instruction& ins) const {
        constexpr auto ns = "System.Runtime.CompilerServices";
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check(row && row <= t.count(4), ins.il);
        const auto owner = core.owners.at(ins.operand);
        const auto flags = t.get(4, row, 0);
        const auto name = t.string(t.get(4, row, 1));
        Shape sig(core, t.blob(t.get(4, row, 2)));
        uint32_t type = 0;
        if (graph.request_.subarray()) {
            if (ins.op == 0x7b && caller.name == "GetRuntimeType" && named(owner, "MethodTable", ns) &&
                name == "AuxiliaryData" && flags == 6 && sig.take({6, 0x0f, 0x11}) && sig.type_def(type) &&
                named(type, "MethodTableAuxiliaryData", ns) && sig.end()) return {Action::AuxiliaryData};
            if (ins.op == 0x7c && caller.name == "get_ExposedClassObject" && owner == core.owners.at(caller.token) &&
                name == "ExposedClassObjectRaw" && flags == 1 && sig.end({6, 0x18})) return {Action::ExposedClass};
        }
        if (name == "m_type" && flags == 3 && named(owner, "RuntimeTypeHandle") &&
            sig.take({6, 0x12}) && sig.type_def(type) && named(type, "RuntimeType") && sig.end() &&
            ins.op == 0x7b && caller.name == "GetTypeFromHandle") return {Action::TypeField};
        if (name == "m_handle" && flags == 3 && named(owner, "RuntimeType") && sig.end({6, 0x18}) &&
            ins.op == 0x7b && caller.name == "GetNativeTypeHandle") return {Action::NativeField};
        if (name == "m_asTAddr" && flags == 0x21 && named(owner, "TypeHandle", ns) &&
            sig.end({6, 0x0f, 1}) && owner == core.owners.at(caller.token)) return {Action::AddressField};
        if ((graph.request_.memory() || graph.request_.extract()) && caller.name == "get_HasComponentSize") {
            check(name == "Flags" && flags == 1 && named(owner, "MethodTable", ns) &&
                  owner == core.owners.at(caller.token) && sig.end({6, 9}) && ins.op == 0x7b, ins.il);
            return {Action::ComponentFlags};
        }
        check(name == "Flags" && flags == 1 && named(owner, "MethodTable", ns) &&
              sig.end({6, 9}) && ins.op == 0x7b && caller.name == "get_IsValueType", ins.il);
        return {Action::TableFlags};
    }

    Edge method(const Method& caller, const Instruction& ins) {
        if (ins.operand >> 24 == 10) return member(caller, ins);
        if (ins.operand >> 24 == 43 && ins.op == 0x28) return generic(caller, ins);
        const auto row = ins.operand & 0xffffffu;
        check(ins.operand >> 24 == 6 && row && row <= core.image.methods.size(), ins.il);
        const auto& m = core.image.methods.at(row - 1);
        if (graph.request_.subarray()) {
            const auto edge = subarray_call(caller, m, ins);
            if (edge.action != Action::None) return edge;
        }
        if (graph.request_.memory() || (graph.request_.extract() && caller.type != "System.ArraySegment`1")) {
            const auto edge = memory_call(caller, m, ins);
            if (edge.action != Action::None) return edge;
        }
        if (graph.request_.interval() || graph.request_.text() || (graph.request_.string_copy() && caller.type == "System.String" &&
            m.type == "System.String")) return text_method(m, ins);
        Shape sig(core, {m.signature_offset, m.signature_size});
        const auto service = [&](Action action) -> Edge { return {action, 0, &m}; };
        if (graph.request_.operation == Op::SegmentCtor ||
            (graph.request_.extract() && caller.type == "System.ArraySegment`1" && caller.name == ".ctor")) {
            if (caller.parameter_count == 1) {
                uint32_t type = 0;
                check(ins.op == 0x28 && m.type == "System.ThrowHelper" && m.name == "ThrowArgumentNullException" &&
                      m.flags == 0x93 && !m.impl_flags && sig.take({0, 1, 1, 0x11}) && sig.type_def(type) &&
                      named(type, "ExceptionArgument") && sig.end(), ins.il);
                return service(Action::Unreachable);
            }
            // Only a live, bounds-checked MemoryStream window may enter this
            // constructor. No fallback synthesizes a validation exception.
            uint32_t type = 0;
            check(ins.op == 0x28 && caller.type == "System.ArraySegment`1" &&
                  m.type == "System.ThrowHelper" && m.name == "ThrowArraySegmentCtorValidationFailedExceptions" &&
                  m.flags == 0x93 && !m.impl_flags && sig.take({0, 3, 1, 0x12}) && sig.type_def(type) &&
                  named(type, "Array") && sig.end({8, 8}), ins.il);
            return service(Action::Unreachable);
        }
        if (m.type == "System.ThrowHelper" && m.flags == 0x93 && !m.impl_flags &&
            (m.name == "ThrowArgumentOutOfRangeException" || m.name == "ThrowArrayTypeMismatchException" ||
             m.name == "ThrowArgumentException_DestinationTooShort") && sig.end({0, 0, 1})) return nested(m);
        if (m.type == "System.SpanHelpers" && m.name == "Memmove" && caller.type == "System.Buffer") {
            check(!graph.move_, ins.il);
            graph.move_ = std::make_unique<LinkedByteMove>(core, m);
            graph.bytes_ += graph.move_->bytes();
            return service(Action::Move);
        }
        constexpr auto ns = "System.Runtime.CompilerServices";
        uint32_t type = 0;
        if (m.type == "System.Type" && m.name == "GetTypeFromHandle" && m.flags == 0x96 && !m.impl_flags &&
            sig.take({0, 1, 0x12}) && sig.type_def(type) && named(type, "Type") && sig.take({0x11}) &&
            sig.type_def(type) && named(type, "RuntimeTypeHandle") && sig.end()) {
            if (!graph.type_id_) graph.type_id_ = scalar_type() | (graph.request_.subarray() ? 1u : 0u);
            return nested(m);
        }
        if ((m.type == "System.Type" || m.type == "System.Runtime.CompilerServices.MethodTable") &&
            m.name == "get_IsValueType" && m.flags == 0x886 && !m.impl_flags &&
            sig.end({0x20, 0, 2})) return nested(m);
        if (ins.op == 0x6f && m.type == "System.Type" && m.name == "IsValueTypeImpl" &&
            m.flags == 0x1c4 && !m.impl_flags && sig.end({0x20, 0, 2}))
            return nested(value_override(m));
        if (m.type == "System.RuntimeType" && m.name == "GetNativeTypeHandle" && m.flags == 0x83 &&
            !m.impl_flags && sig.take({0x20, 0, 0x11}) && sig.type_def(type) &&
            named(type, "TypeHandle", ns) && sig.end()) return nested(m);
        if (m.type == "System.Runtime.CompilerServices.TypeHandle" && m.impl_flags == 0x100) {
            if (m.name == ".ctor" && m.flags == 0x1886 && sig.end({0x20, 1, 1, 0x0f, 1})) return nested(m, true);
            if (m.name == "get_IsTypeDesc" && m.flags == 0x886 && sig.end({0x20, 0, 2})) return nested(m);
            if (m.name == "AsMethodTable" && m.flags == 0x86 && sig.take({0x20, 0, 0x0f, 0x11}) &&
                sig.type_def(type) && named(type, "MethodTable", ns) && sig.end()) return nested(m);
        }
        if (m.type == "System.GC" && m.name == "KeepAlive" && m.flags == 0x96 && m.impl_flags == 8 &&
            sig.end({0, 1, 1, 0x1c})) return nested(m);
        if (m.type == "System.SR" && m.name == "get_Argument_DestinationTooShort" &&
            m.flags == 0x893 && !m.impl_flags && sig.end({0, 0, 0x0e})) return nested(m);
        if (m.type == "System.SR" && m.name == "GetResourceString" && m.flags == 0x93 && !m.impl_flags &&
            sig.end({0, 1, 0x0e, 0x0e}) && caller.type == "System.SR") return service(Action::Message);
        if (ins.op == 0x73 && m.name == ".ctor" && caller.type == "System.ThrowHelper") {
            if (m.type == "System.ArgumentException" && sig.end({0x20, 2, 1, 0x0e, 0x0e}))
                return service(Action::ShortException);
            if (m.type == "System.ArgumentOutOfRangeException" && sig.end({0x20, 0, 1}))
                return service(Action::RangeException);
            if (m.type == "System.ArrayTypeMismatchException" && sig.end({0x20, 0, 1}))
                return service(Action::MismatchException);
        }
        // Reference-element checks and barrier copies are unreachable for
        // the exact closed scalar arguments accepted above. Never execute them.
        check((m.type == "System.Buffer" && m.name == "BulkMoveWithWriteBarrier" &&
               sig.end({0, 3, 1, 0x10, 5, 0x10, 5, 0x19})) ||
              (m.type == "System.Object" && m.name == "GetType" && ins.op == 0x6f) ||
              (m.type == "System.Type" && m.name == "IsSubclassOf" && m.parameter_count == 1) ||
              (m.type == "System.Type" && m.name == "op_Inequality" && m.parameter_count == 2), ins.il);
        return service(Action::Unreachable);
    }

    size_t bind(const Method& m) {
        for (size_t i = 0; i < graph.nodes_.size(); ++i)
            if (graph.nodes_[i].body.method == &m) return i;
        const size_t index = graph.nodes_.size();
        const bool text = graph.request_.text();
        const bool subarray = graph.request_.subarray();
        const bool slice = subarray && m.name == "GetSubArray";
        const bool interval = graph.request_.interval() ||
                              (subarray && (m.type == "System.Range" || m.type == "System.Index"));
        const bool extract = graph.request_.extract();
        const bool marshal = extract && m.name == "TryGetArray";
        const bool memory = graph.request_.memory() || extract;
        const bool chars = graph.request_.string_copy() && m.type == "System.String";
        const bool window = memory && memory_owner(m);
        const bool projection = window && m.name == "get_Span";
        const bool selector = (text || memory || subarray) && m.type == "System.ThrowHelper" && m.name == "GetArgumentName";
        check(index < 20 && m.il_size && m.il_size <= (selector ? 1024u : projection || marshal ? 256u : 128u) &&
              m.max_stack <= 8 && !m.has_sections);
        graph.nodes_.emplace_back();
        auto& node = graph.nodes_.back();
        auto& body = node.body;
        body.method = &m;
        body.owner = core.owners.at(m.token);
        body.origin = &core.image;
        graph.bytes_ += m.il_size;
        const auto& t = core.tables;
        if (m.local_signature) {
            check(m.local_count && m.local_count <= (projection ? 6u : text ? 5u : marshal ? 4u : interval || slice ? 3u : 1u) &&
                  m.local_signature >> 24 == 17);
            Shape locals(core, t.blob(t.get(17, m.local_signature & 0xffffffu, 0)));
            if (slice) {
                check(m.local_count == 3 && locals.end({7, 3, 8, 8, 0x1d, 0x1e, 0}));
            } else if (marshal) {
                check(m.local_count == 4 && locals.take({7, 4, 0x1c, 8, 8}) &&
                      segment_signature(locals, 0x1e) && locals.end());
            } else if (window) {
                memory_locals(m, locals);
            } else if (text || interval) {
                check(text_locals(m, locals));
            } else if (m.name == "IsValueTypeImpl") {
                uint32_t type = 0;
                check(locals.take({7, 1, 0x11}) && locals.type_def(type) &&
                      named(type, "TypeHandle", "System.Runtime.CompilerServices") && locals.end());
            } else {
                check(m.name == "TryCopyTo" ? locals.end({7, 1, 2}) :
                      m.name == "AsSpan" && locals.take({7, 1}) &&
                      span_transfer_detail::span(locals, true, false, 0x1e) && locals.end());
            }
        }
        decode(core, body);
        node.edges.resize(body.code.size());
        for (size_t i = 0; i < body.code.size(); ++i) {
            const auto& ins = body.code[i];
            auto& edge = node.edges[i];
            check(!ins.constraint && !ins.is_volatile && !ins.alignment && !ins.read_only && !ins.tail, ins.il);
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0f:
            case 0x16: case 0x17: case 0x18: case 0x20: case 0x5f: case 0xfe01: case 0xfe03:
            case 0x2a: case 0x58: case 0x59: case 0x5a:
            case 0x69: case 0x6e: case 0x7a: case 0x8e: case 0xd3: case 0xe0: break;
            case 0x72:
                metadata::UserStringHeap(core.pe).payload(ins.operand, m.il_offset + ins.il + 1, 1024);
                break;
            case 0x08: case 0x09: case 0x13:
                check((projection || marshal || (slice && ins.op == 8)) && ins.operand < m.local_count, ins.il);
                break;
            case 0x74:
                check(projection && named(ins.operand, "String"), ins.il);
                edge.action = Action::StringCast;
                break;
            case 0x75:
                check((memory || subarray) && m.name == "op_Equality" && named(ins.operand, "RuntimeType"), ins.il);
                edge.action = Action::RuntimeType;
                break;
            case 0x33: case 0x39: case 0x2b:
                check(((memory && (projection || marshal || m.name == "op_Equality")) ||
                       (subarray && m.name == "op_Equality") || (slice && ins.op == 0x2b)) &&
                      ins.target > i && ins.target < body.code.size(), ins.il);
                break;
            case 0x06: case 0x07: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x11: case 0x12:
                check(ins.operand < m.local_count, ins.il);
                break;
            case 0x2f: case 0x66:
                check(interval && m.type == "System.Index" && m.name == "get_Value" &&
                      (ins.op == 0x66 || (ins.target > i && ins.target < body.code.size())), ins.il);
                break;
            case 0xfe04:
                check(text || (interval && m.type == "System.Index" && m.name == "get_IsFromEnd"), ins.il);
                break;
            case 0x1b: case 0x1e: case 0x1f: case 0x25:
                check(text || (window && ins.op == 0x1f) || (chars && ins.op == 0x25) ||
                      (graph.request_.snapshot() && m.name == "ToArray" && ins.op == 0x25) ||
                      (subarray && (slice || m.name == "GetRuntimeType") && ins.op == 0x25), ins.il);
                break;
            case 0x26:
                check(subarray && m.name == "GetRuntimeType", ins.il);
                break;
            case 0x50:
                check(subarray && m.name == "get_ExposedClassObject", ins.il);
                break;
            case 0x54:
                check(extract && m.name == "GetObjectStartLength", ins.il);
                break;
            case 0x81:
                check(marshal && segment_spec(ins.operand), ins.il);
                break;
            case 0x7e: case 0x80:
                check(extract && m.type == "System.ArraySegment`1", ins.il);
                edge = member(m, ins);
                break;
            case 0x8d: {
                if (chars) {
                    check(m.name == "ToCharArray" && named(ins.operand, "Char"), ins.il);
                    break;
                }
                const auto row = ins.operand & 0xffffffu;
                if (slice) {
                    check(ins.operand >> 24 == 27 && row && row <= t.count(27) &&
                          Shape(core, t.blob(t.get(27, row, 0))).end({0x1e, 0}), ins.il);
                    break;
                }
                check(!window && ((graph.request_.snapshot() && m.name == "ToArray") ||
                      (extract && m.name == ".cctor")) &&
                      ins.operand >> 24 == 27 &&
                      row && row <= t.count(27) && Shape(core, t.blob(t.get(27, row, 0))).end({0x13, 0}), ins.il);
                break;
            }
            case 0x45:
                check(selector && !ins.targets.empty(), ins.il);
                for (const auto target : ins.targets) check(target > i && target < body.code.size(), ins.il);
                break;
            case 0x38:
                check(selector && ins.target > i && ins.target < body.code.size(), ins.il);
                break;
            case 0x2c: case 0x2d: case 0x35: case 0x36:
                check(ins.target > i && ins.target < body.code.size(), ins.il);
                break;
            case 0x7b: case 0x7c: case 0x7d:
                check(ins.op != 0x7c || ((text || chars || (memory && m.type == "System.String") ||
                      (subarray && m.name == "get_ExposedClassObject")) &&
                      ins.operand >> 24 == 4), ins.il);
                if ((ins.operand >> 24) == 4)
                    edge = text || interval || m.type == "System.String" ? text_field(m, ins) : type_field(m, ins);
                else edge = member(m, ins);
                break;
            case 0x28: case 0x6f: case 0x73: edge = method(m, ins); break;
            case 0xfe15: {
                if (marshal) {
                    check(segment_spec(ins.operand), ins.il);
                    break;
                }
                if (window) {
                    check((m.name == ".ctor" || m.name == "get_Empty") &&
                          memory_spec(ins.operand, body.owner), ins.il);
                    break;
                }
                bool readonly = false;
                uint32_t type = 0;
                check(reference(ins.operand, m.type == "System.MemoryExtensions" ? 0x1e : 0x13,
                                type, readonly) && readonly == (text || m.type == "System.ReadOnlySpan`1"), ins.il);
                break;
            }
            case 0xfe1c: case 0xd0: {
                if (marshal && ins.op == 0xd0 && (named(ins.operand, "Char") || named(ins.operand, "String"))) {
                    edge = {Action::TypeLiteral, (ins.operand & 0xffffffu) << 2};
                    break;
                }
                if (window) {
                    check(ins.op == 0xd0, ins.il);
                    if (projection && (named(ins.operand, "Char") || named(ins.operand, "String"))) {
                        edge = {Action::TypeLiteral, (ins.operand & 0xffffffu) << 2};
                        break;
                    }
                    const auto rid = ins.operand & 0xffffffu;
                    check(ins.operand >> 24 == 27 && rid && rid <= t.count(27), ins.il);
                    Shape spec(core, t.blob(t.get(27, rid, 0)));
                    if (spec.take({0x1d})) edge.action = Action::Unreachable;
                    check(spec.end({0x13, 0}), ins.il);
                    break;
                }
                const auto row = ins.operand & 0xffffffu;
                if (ins.op == 0xd0 && m.type == "System.RuntimeType" && named(ins.operand, "ValueType")) {
                    edge.action = Action::Unreachable;
                    break;
                }
                check(ins.operand >> 24 == 27 && row && row <= t.count(27), ins.il);
                Shape type(core, t.blob(t.get(27, row, 0)));
                const uint8_t variable = m.type == "System.Span`1" ? 0x13 : 0x1e;
                if (slice) {
                    check(ins.op == 0xd0 && type.end({0x1d, 0x1e, 0}), ins.il);
                    break;
                }
                if (ins.op == 0xd0 && type.take({0x1d})) edge.action = Action::Unreachable;
                check(type.end({variable, 0}), ins.il);
                break;
            }
            default: check(false, ins.il);
            }
        }
        return index;
    }
};

LinkedSpanTransfer::LinkedSpanTransfer(const Module& core, uint32_t owner, const SpanTransferRequest& request)
    : request_(request) {
    // Only the inspected CoreLib has these field layouts and intrinsic contracts.
    constexpr std::string_view digest = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr char digits[] = "0123456789abcdef";
    size_t pos = 0;
    for (const auto byte : core.image.sha256)
        Builder::check(digest[pos++] == digits[byte >> 4] && digest[pos++] == digits[byte & 15]);
    const auto chars = span_transfer_detail::string_element;
    const bool character_view = ((request.text() || request.string_copy()) && request.readonly) ||
                                request.memory() || request.char_transfer() || request.subarray();
    bool valid = character_view && request.element.tag == chars.tag && request.element.scalar == chars.scalar &&
                 request.element.array == chars.array;
    const auto single = span_transfer_detail::single_element;
    if (request.span_snapshot() && request.element.tag == single.tag && request.element.scalar == single.scalar &&
        request.element.array == single.array) valid = true;
    for (const auto& item : span_elements)
        if (!request.text() && request.element.tag == item.tag && request.element.array == item.array &&
            request.element.scalar == item.scalar) valid = true;
    if (request.interval()) {
        Builder::check(request.readonly && !request.element.tag && request.element.scalar == Type{} &&
                       request.element.array == Kind::Void);
    } else {
        Builder::check(valid);
    }
    nodes_.reserve(20); // Nested binding keeps references to the parent node.
    Builder builder{*this, core};
    if (request.extract() || request.segment_getter()) {
        using Op = SpanTransferRequest::Operation;
        const auto op = request.operation;
        Builder::check(request.element.tag == 5 && request.arity == (request.extract() ? 2 : 0));
        builder.bind(builder.segment_method(owner, request.extract() ? "TryGetArray" :
            op == Op::SegmentArray ? "get_Array" : op == Op::SegmentOffset ? "get_Offset" : "get_Count"));
    } else if (request.memory()) {
        Builder::check(request.element.tag == 3 || request.element.tag == 5 || request.element.tag == 8);
        builder.bind(builder.memory_find(owner, request.operation, request.readonly, request.arity));
    } else {
        builder.bind(builder.find(owner, request.operation, request.readonly, request.arity));
    }
    if (request.snapshot()) Builder::check(empty_ && move_);
    if (request.string_to_span()) Builder::check(move_ && request.readonly && request.element.tag == 3);
}

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_span_transfer_run.inc"
