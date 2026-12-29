#include "vm/typed/memory_view.h"

#include "vm/typed/bind_extension.h"
#include "vm/typed/span_bind.h"

namespace novaclr::vm::typed {
namespace {

constexpr Type memory{Kind::Memory}, readonly{Kind::ReadOnlyMemory};
constexpr Type array{Kind::Array}, segment{Kind::Segment}, i32{Kind::I32};
constexpr Type characters{Kind::CharMemory}, text{Kind::ReadOnlyCharMemory}, chars{Kind::CharArray};
constexpr Type bytes{Kind::ByteMemory}, read_bytes{Kind::ReadOnlyByteMemory}, byte_array{Kind::ByteArray};
constexpr Type byte_segment{Kind::ByteSegment};
constexpr Type objects{Kind::ObjectMemory}, read_objects{Kind::ReadOnlyObjectMemory}, object_array{Kind::ObjectArray};

// Memory<T> and ReadOnlyMemory<T> close over Int32, Byte, Char or Object. The MemberRef
// signature still uses !0, whereas MemoryExtensions uses !!0.
bool owner(const Module& module, uint32_t row, Type& type) {
    const auto& tables = module.tables;
    if (!row || row > tables.count(27)) return false;
    Shape shape(module, tables.blob(tables.get(27, row, 0)));
    if (!shape.take({0x15, 0x11})) return false;
    for (const bool mutable_view : {true, false}) {
        auto candidate = shape;
        if (!candidate.runtime(mutable_view ? "Memory`1" : "ReadOnlyMemory`1")) continue;
        if (candidate.end({1, 8})) type = mutable_view ? memory : readonly;
        else if (candidate.end({1, 3})) type = mutable_view ? characters : text;
        else if (candidate.end({1, 5})) type = mutable_view ? bytes : read_bytes;
        else if (candidate.end({1, 0x1c})) type = mutable_view ? objects : read_objects;
        else return false;
        return true;
    }
    return false;
}

bool generic(Shape& shape, Type type, uint8_t parameter) {
    if (type == array || type == chars || type == byte_array || type == object_array)
        return shape.take({0x1d, parameter, 0});
    const char* name = type == memory || type == characters || type == bytes || type == objects ? "Memory`1" :
                       type == readonly || type == text || type == read_bytes || type == read_objects ? "ReadOnlyMemory`1" :
                       type == segment || type == byte_segment ? "ArraySegment`1" :
                       type.kind == Kind::Span || type.kind == Kind::CharSpan ||
                       type.kind == Kind::ByteSpan || type.kind == Kind::ObjectSpan ?
                           "Span`1" : "ReadOnlySpan`1";
    return shape.take({0x15, 0x11}) && shape.runtime(name) && shape.take({1, parameter, 0});
}

// Direct calls on the closed value type share the same contract as
// constrained calls through Object. Validate the declaring type first.
bool object_override(Type type, std::string_view name, const Shape& sig, uint32_t token, Call& result) {
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        result = {{i32, {{Kind::Object}}, true}, type, token, Builtin::MemoryView,
                  static_cast<uint32_t>(MemoryOp::EqualsNull)};
        return true;
    }
    const bool hash = name == "GetHashCode";
    if ((!hash && name != "ToString") || !sig.end({0x20, 0, static_cast<uint8_t>(hash ? 8 : 0x0e)})) {
        return false;
    }
    result = {{{hash ? Kind::I32 : Kind::String}, {}, true}, type, token, Builtin::MemoryView,
              static_cast<uint32_t>(hash ? MemoryOp::Hash : MemoryOp::Text)};
    return true;
}

constexpr Type handle{Kind::MemoryHandle};
constexpr Type pointer{Kind::PinPointer};
constexpr std::string_view buffers = "System.Buffers";

bool handle_member(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 || !runtime_type(request.module, request.parent >> 3,
                                                   "MemoryHandle", buffers)) return false;
    const auto bind = [&](MemoryOp op, Type output, std::initializer_list<Type> args = {}) {
        result = {{output, args, true}, handle, request.token, Builtin::MemoryView, static_cast<uint32_t>(op)};
        return true;
    };
    auto sig = request.shape;
    if (request.name == "get_Pointer" && sig.end({0x20, 0, 0x0f, 1})) {
        return bind(MemoryOp::HandlePointer, pointer);
    }
    if (request.name == "Dispose" && sig.end({0x20, 0, 1})) return bind(MemoryOp::Dispose, {});
    if (request.name != ".ctor" || !sig.take({0x20, 3, 1, 0x0f, 1, 0x11}) ||
        !sig.runtime("GCHandle", "System.Runtime.InteropServices") || !sig.take({0x12}) ||
        !sig.runtime("IPinnable", buffers) || !sig.end()) return false;
    // External GC handles and callbacks cannot be projected into the VM.
    return bind(MemoryOp::HandleConstruct, {}, {pointer, {Kind::GCHandle}, {Kind::Null}});
}

bool member(const BindingRequest& request, Call& result) {
    Type type;
    if (!owner(request.module, request.parent >> 3, type)) return false;
    const bool utf16 = type == characters || type == text;
    const bool octets = type == bytes || type == read_bytes;
    const bool refs = type == objects || type == read_objects;
    const Type backing = utf16 ? chars : octets ? byte_array : refs ? object_array : array;
    const Type writable = utf16 ? characters : octets ? bytes : refs ? objects : memory;
    const Type immutable = utf16 ? text : octets ? read_bytes : refs ? read_objects : readonly;
    const auto name = request.name;
    auto sig = request.shape;
    const auto bind = [&](MemoryOp op, Type output, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{output, args, instance}, type, request.token, Builtin::MemoryView, static_cast<uint32_t>(op)};
        return true;
    };
    if (object_override(type, name, sig, request.token, result)) return true;
    if (name == ".ctor") {
        if (sig.end({0x20, 1, 1, 0x1d, 0x13, 0})) return bind(MemoryOp::Construct, {}, {backing});
        if (sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) {
            return bind(MemoryOp::Construct, {}, {backing, i32, i32});
        }
    } else if (name == "op_Implicit" && sig.take({0, 1})) {
        auto conversion = sig;
        if (type == writable && generic(conversion, immutable, 0x13) &&
            generic(conversion, writable, 0x13) && conversion.end()) {
            return bind(MemoryOp::Convert, immutable, {writable}, false);
        }
        if (!generic(sig, type, 0x13)) return false;
        for (auto input : {backing, octets ? byte_segment : segment}) {
            if ((utf16 || refs) && input == segment) continue;
            auto argument = sig;
            if (generic(argument, input, 0x13) && argument.end()) {
                return bind(MemoryOp::AsMemory, type, {input}, false);
            }
        }
    } else if (name == "get_Empty" && sig.take({0, 0}) && generic(sig, type, 0x13) && sig.end()) {
        return bind(MemoryOp::Empty, type, {}, false);
    } else if (name == "get_Length" && sig.end({0x20, 0, 8})) {
        return bind(MemoryOp::Length, i32);
    } else if (name == "get_IsEmpty" && sig.end({0x20, 0, 2})) {
        return bind(MemoryOp::IsEmpty, i32);
    } else if (!refs && name == "Pin" && sig.take({0x20, 0, 0x11}) &&
               sig.runtime("MemoryHandle", buffers) && sig.end()) {
        return bind(MemoryOp::Pin, handle);
    } else if (name == "get_Span") {
        const Type span{utf16 ? (type == writable ? Kind::CharSpan : Kind::ReadOnlyCharSpan) :
                        octets ? (type == writable ? Kind::ByteSpan : Kind::ReadOnlyByteSpan) :
                        refs ? (type == writable ? Kind::ObjectSpan : Kind::ReadOnlyObjectSpan) :
                               (type == writable ? Kind::Span : Kind::ReadOnlySpan)};
        if (sig.take({0x20, 0}) && generic(sig, span, 0x13) && sig.end()) return bind(MemoryOp::Span, span);
    } else if (name == "Slice") {
        auto one = sig;
        if (one.take({0x20, 1}) && generic(one, type, 0x13) && one.end({8})) {
            return bind(MemoryOp::Slice, type, {i32});
        }
        if (sig.take({0x20, 2}) && generic(sig, type, 0x13) && sig.end({8, 8})) {
            return bind(MemoryOp::Slice, type, {i32, i32});
        }
    } else if (name == "CopyTo" || name == "TryCopyTo") {
        const bool attempt = name == "TryCopyTo";
        if (sig.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1)}) &&
            generic(sig, writable, 0x13) && sig.end()) {
            return bind(attempt ? MemoryOp::TryCopyTo : MemoryOp::CopyTo, attempt ? i32 : Type{}, {writable});
        }
    } else if (name == "ToArray" && sig.end({0x20, 0, 0x1d, 0x13, 0})) {
        return bind(MemoryOp::ToArray, backing);
    } else if (name == "Equals" && sig.take({0x20, 1, 2}) && generic(sig, type, 0x13) && sig.end()) {
        return bind(MemoryOp::Equals, i32, {type});
    }
    return false;
}

bool character_extension(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    if (name != "AsMemory" && name != "Trim" && name != "TrimStart" && name != "TrimEnd") return false;
    if (!memory_extensions_owner(request)) return false;
    const auto memory_type = [](Shape& shape, Type view) {
        return shape.take({0x15, 0x11}) && shape.runtime(view == text ? "ReadOnlyMemory`1" : "Memory`1") &&
               shape.take({1, 3});
    };
    const auto bind = [&](MemoryOp op, Type output, std::initializer_list<Type> args) {
        result = {{output, args, false}, {}, request.token, Builtin::MemoryView, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "AsMemory") {
        constexpr Type str{Kind::String};
        for (uint8_t n = 1; n <= 3; ++n) {
            auto sig = request.shape;
            if (!sig.take({0, n}) || !memory_type(sig, text) || !sig.take({0x0e})) continue;
            if (n == 1 && sig.end()) return bind(MemoryOp::AsMemory, text, {str});
            if (n == 3 && sig.end({8, 8})) return bind(MemoryOp::AsMemory, text, {str, i32, i32});
            if (n != 2) continue;
            if (sig.end({8})) return bind(MemoryOp::AsMemory, text, {str, i32});
            if (!sig.take({0x11})) continue;
            auto index = sig;
            if (index.runtime("Index") && index.end()) {
                return bind(MemoryOp::AsMemory, text, {str, {Kind::IndexValue}});
            }
            if (sig.runtime("Range") && sig.end()) {
                return bind(MemoryOp::AsMemory, text, {str, {Kind::RangeValue}});
            }
        }
        return false;
    }
    const auto op = name == "Trim" ? MemoryOp::Trim : name == "TrimStart" ? MemoryOp::TrimStart : MemoryOp::TrimEnd;
    for (auto type : {characters, text}) {
        auto sig = request.shape;
        if (sig.take({0, 1}) && memory_type(sig, type) && memory_type(sig, type) && sig.end()) {
            return bind(op, type, {type});
        }
    }
    return false;
}

bool extension(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    const bool utf16 = request.method_argument_tag == 3;
    const bool octets = request.method_argument_tag == 5;
    const bool refs = request.method_argument_tag == 0x1c;
    if (!utf16 && !octets && !refs && request.method_argument_tag != 8) return false;
    const Type backing = utf16 ? chars : octets ? byte_array : refs ? object_array : array;
    const Type writable = utf16 ? characters : octets ? bytes : refs ? objects : memory;
    if (name != "AsMemory" && name != "CopyTo" && name != "Trim" &&
        name != "TrimStart" && name != "TrimEnd") return false;
    if (!memory_extensions_owner(request)) return false;
    const auto bind = [&](MemoryOp op, Type output, std::initializer_list<Type> args) {
        result = {{output, args, false}, {}, request.token, Builtin::MemoryView, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "AsMemory") {
        for (const auto input : {backing, octets ? byte_segment : segment}) {
            if ((utf16 || refs) && input == segment) continue;
            for (uint8_t n = 1; n <= 3; ++n) {
                auto sig = request.shape;
                if (!sig.take({0x10, 1, n}) || !generic(sig, memory, 0x1e) ||
                    !generic(sig, input, 0x1e)) continue;
                if (n == 1 && sig.end()) return bind(MemoryOp::AsMemory, writable, {input});
                if (n == 3 && sig.end({8, 8})) return bind(MemoryOp::AsMemory, writable, {input, i32, i32});
                if (n != 2) continue;
                if (sig.end({8})) return bind(MemoryOp::AsMemory, writable, {input, i32});
                if (input != backing || !sig.take({0x11})) continue;
                auto index = sig;
                if (index.runtime("Index") && index.end()) {
                    return bind(MemoryOp::AsMemory, writable, {input, {Kind::IndexValue}});
                }
                if (sig.runtime("Range") && sig.end()) {
                    return bind(MemoryOp::AsMemory, writable, {input, {Kind::RangeValue}});
                }
            }
        }
        return false;
    }
    auto sig = request.shape;
    if (!sig.take({0x10, 1, 2})) return false;
    if (name == "CopyTo") {
        return sig.take({1}) && generic(sig, array, 0x1e) && generic(sig, memory, 0x1e) &&
               sig.end() && bind(MemoryOp::CopyTo, {}, {backing, writable});
    }
    if (utf16 || refs) return false;
    const auto op = name == "Trim" ? MemoryOp::Trim : name == "TrimStart" ? MemoryOp::TrimStart : MemoryOp::TrimEnd;
    for (const auto type : {writable, octets ? read_bytes : readonly}) {
        auto shape = sig;
        if (!generic(shape, type, 0x1e) || !generic(shape, type, 0x1e)) continue;
        if (shape.end({0x1e, 0})) return bind(op, type, {type, i32});
        const Type set{octets ? Kind::ReadOnlyByteSpan : Kind::ReadOnlySpan};
        if (generic(shape, set, 0x1e) && shape.end()) {
            return bind(op, type, {type, set});
        }
    }
    return false;
}

}  // namespace

bool bind_memory_view(const BindingRequest& request, Call& result) {
    if (!request.instantiated && request.method_arity == 0) {
        if ((request.parent & 7) == 4) return member(request, result);
        if (request.name == "TryGetString" &&
            request.runtime_owner("MemoryMarshal", "System.Runtime.InteropServices")) {
            auto sig = request.shape;
            if (!sig.take({0, 4, 2, 0x15, 0x11}) || !sig.runtime("ReadOnlyMemory`1") ||
                !sig.end({1, 3, 0x10, 0x0e, 0x10, 8, 0x10, 8})) return false;
            result = {{i32, {text, {Kind::ReferenceAddress}, {Kind::ByRef}, {Kind::ByRef}}, false},
                      {}, request.token, Builtin::MemoryView, static_cast<uint32_t>(MemoryOp::TryGetString)};
            return true;
        }
        return handle_member(request, result) || character_extension(request, result);
    }
    return request.instantiated && request.method_arity == 1 && extension(request, result);
}

bool bind_constrained_memory(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto rid = token & 0xffffffu;
    const auto& tables = module.tables;
    Type type;
    if (token >> 24 != 0x0a || !rid || rid > tables.count(10)) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1) return false;
    const auto name = tables.string(tables.get(10, rid, 1));
    Shape sig(module, tables.blob(tables.get(10, rid, 2)));
    if (constraint >> 24 == 1 && runtime_type(module, constraint & 0xffffffu, "MemoryHandle", buffers) &&
        runtime_type(module, parent >> 3, "IDisposable") && name == "Dispose" && sig.end({0x20, 0, 1})) {
        result = {{{}, {}, true}, handle, token, Builtin::MemoryView, static_cast<uint32_t>(MemoryOp::Dispose)};
        return true;
    }
    if (constraint >> 24 != 0x1b || !owner(module, constraint & 0xffffffu, type) ||
        !runtime_type(module, parent >> 3, "Object")) return false;
    return object_override(type, name, sig, token, result);
}

}  // namespace novaclr::vm::typed
