#ifndef NOVACLR_VM_TYPED_CHECKED_REFERENCE_H
#define NOVACLR_VM_TYPED_CHECKED_REFERENCE_H

#include "vm/typed/bind_extension.h"
#include "metadata/type_spec.h"

namespace novaclr::vm::typed::checked_reference {

// Managed references only. None of these bindings accept a native pointer.
enum class Op : uint32_t {
    Size, Cast, Unbox, AsRef, As, Add, Subtract, AddBytes, SubtractBytes,
    Same, Distance, Greater, GreaterEqual, Less, LessEqual, Null, IsNull,
    Read, Write, CopyBlock, FillBlock, ObjectAs, ReadCarrier, WriteCarrier,
    ReadBox, WriteBox
};

constexpr uint32_t family = 0x4e000000u;
constexpr uint32_t has_references = 0x49000000u;
constexpr uint32_t managed_size = 0x4a000000u;
constexpr uint32_t unmanaged_size = 0x4b000000u;
constexpr uint32_t field_offset = 0x4c000000u;
constexpr uint32_t object_size = 0x4d000000u;
constexpr uint32_t unbox_struct = 0x4f000000u;
inline bool layout(const Call& call) {
    const auto selector = call.id & 0xff000000u;
    return call.builtin == Builtin::RuntimeHelper &&
           ((selector >= has_references && selector <= object_size) || selector == unbox_struct);
}
inline bool matches(const Call& call) {
    return call.builtin == Builtin::RuntimeHelper && (call.id & 0xff000000u) == family;
}
inline Op operation(uint32_t id) { return static_cast<Op>((id >> 16) & 0xff); }
inline uint32_t width(uint32_t tag) {
    switch (tag) {
    case 2: case 4: case 5: return 1;
    case 3: case 6: case 7: return 2;
    case 8: case 9: case 12: return 4;
    case 10: case 11: case 13: return 8;
    case 0x18: case 0x19: return sizeof(void*);
    default: return 0;
    }
}
inline Type scalar(uint32_t tag) {
    if (tag == 12) return {Kind::F32};
    if (tag == 13) return {Kind::F64};
    return {width(tag) == 8 ? Kind::I64 : Kind::I32};
}

// Called only after validating the Marshal facade and assembly identity.
inline bool bind_carrier(const BindingRequest& req, Call& result) {
    if (req.instantiated || req.method_arity) return false;
    constexpr Type object{Kind::Object}, integer{Kind::I32};
    const auto native = scalar(0x18);
    const auto emit = [&](Op op, uint32_t tag, Type ret, std::initializer_list<Type> args) {
        const auto code = family | (static_cast<uint32_t>(op) << 16) | (tag << 8);
        result = {{ret, args, false}, {}, req.token, Builtin::RuntimeHelper, code};
        return true;
    };
    auto sig = req.shape;
    if (req.name == "StructureToPtr")
        return sig.end({0, 3, 1, 0x1c, 0x18, 2}) && emit(Op::WriteBox, 0, {}, {object, native, integer});
    if (req.name == "PtrToStructure")
        return sig.take({0, 2, 0x1c, 0x18, 0x12}) && sig.runtime("Type") && sig.end() &&
               emit(Op::ReadBox, 0, object, {native, {Kind::RuntimeType}});
    const auto read = [&](uint8_t tag) {
        return sig.end({0, 2, tag, 0x1c, 8}) &&
            emit(Op::ReadCarrier, tag, scalar(tag), {object, integer});
    };
    const auto write = [&](uint8_t tag) {
        auto probe = sig;
        return probe.end({0, 3, 1, 0x1c, 8, tag}) &&
            emit(Op::WriteCarrier, tag, {}, {object, integer, scalar(tag)});
    };
    if (req.name == "ReadByte") return read(5);
    if (req.name == "ReadInt16") return read(6);
    if (req.name == "ReadInt32") return read(8);
    if (req.name == "ReadInt64") return read(10);
    if (req.name == "ReadIntPtr") return read(0x18);
    if (req.name == "WriteByte") return write(5);
    if (req.name == "WriteInt16") return write(6) || write(3);
    if (req.name == "WriteInt32") return write(8);
    if (req.name == "WriteInt64") return write(10);
    if (req.name == "WriteIntPtr") return write(0x18);
    return false;
}

inline bool bind_layout(const BindingRequest& req, Call& result, uint32_t type = 0) {
    const auto name = req.name;
    if (name != "SizeOf" && name != "OffsetOf" && name != "Unbox" &&
        name != "IsReferenceOrContainsReferences") return false;
    auto sig = req.shape;
    constexpr Type integer{Kind::I32}, runtime{Kind::RuntimeType}, text{Kind::String};
    const auto native = scalar(0x18);
    const auto emit = [&](uint32_t selector, Type output, std::initializer_list<Type> args, Type owner = {}) {
        result = {{output, args, false}, owner, req.token, Builtin::RuntimeHelper, selector | (type & 0xffffff)};
        return true;
    };
    const bool local_value = (type >> 24) == 2 && (type & 0xffffff);
    const bool imported_value = (type >> 24) == 1 && (type & 0xffffff) &&
        req.module.classes.count(type) && req.module.classes.at(type).value_type;
    if (req.instantiated && (req.method_arity != 1 || req.method_argument_tag != 0x11 ||
        (!local_value && !imported_value))) return false;
    if (req.instantiated && req.runtime_owner("RuntimeHelpers", "System.Runtime.CompilerServices")) {
        if (!imported_value || name != "IsReferenceOrContainsReferences") return false;
        return sig.end({0x10, 1, 0, 2}) && emit(has_references, integer, {}, {Kind::Struct, type});
    }
    if (req.runtime_owner("Unsafe", "System.Runtime.CompilerServices")) {
        if (!req.instantiated) return false;
        if (name == "SizeOf" && sig.end({0x10, 1, 0, 8}))
            return emit(managed_size, integer, {}, {Kind::Struct, type});
        if (name == "Unbox" && sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x1c}))
            return emit(unbox_struct, {Kind::StructAddress, type}, {{Kind::Object}}, {Kind::Struct, type});
        return false;
    }
    if (!local_value && req.instantiated) return false;
    if ((req.parent & 7u) != 1 || !assembly_type_ref(req.module, req.parent >> 3, "Marshal",
        "System.Runtime.InteropServices", "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, "
        "PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) return false;
    if (name == "Unbox" || name == "IsReferenceOrContainsReferences") return false;
    if (req.instantiated) {
        if (name == "OffsetOf")
            return sig.end({0x10, 1, 1, 0x18, 14}) && emit(field_offset, native, {text});
        auto value = sig;
        if (sig.end({0x10, 1, 0, 8})) return emit(unmanaged_size, integer, {});
        return value.end({0x10, 1, 1, 8, 0x1e, 0}) && emit(unmanaged_size, integer, {{Kind::Struct, type}});
    }
    if (name == "OffsetOf")
        return sig.take({0, 2, 0x18, 0x12}) && sig.runtime("Type") && sig.end({14}) &&
               emit(field_offset, native, {runtime, text});
    auto object = sig;
    if (sig.take({0, 1, 8, 0x12}) && sig.runtime("Type") && sig.end())
        return emit(unmanaged_size, integer, {runtime});
    return object.end({0, 1, 8, 0x1c}) && emit(object_size, integer, {{Kind::Object}});
}

inline bool bind(const BindingRequest& req, Call& result, uint32_t second = 0, Type target_type = {}) {
    if (!req.runtime_owner("Unsafe", "System.Runtime.CompilerServices")) return false;
    const auto name = req.name;
    auto sig = req.shape;
    const uint32_t tag = req.method_argument_tag;
    constexpr Type integer{Kind::I32}, byte_ref{Kind::ByteAddress};
    const auto native = scalar(0x18);
    const auto emit = [&](Op op, Type ret, std::initializer_list<Type> args) {
        const auto code = family | (static_cast<uint32_t>(op) << 16) | (tag << 8) | second;
        result = {{ret, args, false}, {}, req.token, Builtin::RuntimeHelper, code};
        return true;
    };
    if (!req.instantiated && !req.method_arity) {
        if ((name == "CopyBlock" || name == "CopyBlockUnaligned") &&
            sig.end({0, 3, 1, 0x10, 5, 0x10, 5, 9}))
            return emit(Op::CopyBlock, {}, {byte_ref, byte_ref, integer});
        if ((name == "InitBlock" || name == "InitBlockUnaligned") &&
            sig.end({0, 3, 1, 0x10, 5, 5, 9}))
            return emit(Op::FillBlock, {}, {byte_ref, integer, integer});
        return false;
    }
    if (req.instantiated && req.method_arity == 1 && (tag == 0x0e || tag == 0x1c)) {
        if (name == "SizeOf" && sig.end({0x10, 1, 0, 8})) return emit(Op::Size, integer, {});
        if (name == "As" && sig.end({0x10, 1, 1, 0x1e, 0, 0x1c}))
            return emit(Op::ObjectAs, {tag == 0x0e ? Kind::String : Kind::Object}, {{Kind::Object}});
        const Type ref_addr{Kind::ReferenceAddress, tag == 0x0e ? 0u : static_cast<uint32_t>(Kind::Object)};
        if (name == "NullRef" && sig.end({0x10, 1, 0, 0x10, 0x1e, 0}))
            return emit(Op::Null, ref_addr, {});
        if (name == "IsNullRef" && sig.end({0x10, 1, 1, 2, 0x10, 0x1e, 0}))
            return emit(Op::IsNull, integer, {ref_addr});
    }
    if (req.instantiated && req.method_arity == 1 && target_type.kind == Kind::Object && target_type.token) {
        const Type ref_addr{Kind::ReferenceAddress, target_type.token};
        if (name == "NullRef" && sig.end({0x10, 1, 0, 0x10, 0x1e, 0}))
            return emit(Op::Null, ref_addr, {});
        if (name == "IsNullRef" && sig.end({0x10, 1, 1, 2, 0x10, 0x1e, 0}))
            return emit(Op::IsNull, integer, {ref_addr});
    }
    if (!req.instantiated || !width(tag)) return false;
    const Type address{tag == 5 ? Kind::ByteAddress : Kind::ByRef};
    const bool numeric_ref = tag == 5 || tag == 8;
    const Type any_address = [&]() -> Type {
        if (tag == 5) return {Kind::ByteAddress};
        if (tag == 3) return {Kind::CharAddress};
        if (tag == 8) return {Kind::ByRef};
        if (tag == 2 || tag == 4 || tag == 6 || tag == 7 || tag == 9) return {Kind::ByRef, tag};
        if (tag == 12) return {Kind::NativeAddress, 12u};
        if (tag == 13) return {Kind::NativeAddress, 13u};
        return {Kind::NativeAddress, 0u};
    }();
    if (req.method_arity == 2) {
        if (!width(second)) return false;
        if (name == "BitCast" && sig.end({0x10, 2, 1, 0x1e, 1, 0x1e, 0}))
            return emit(Op::Cast, scalar(second), {scalar(tag)});
        if (name == "As" && numeric_ref && (second == tag || (tag == 8 && second == 9)) &&
            sig.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}))
            return emit(Op::As, address, {address});
        return false;
    }
    if (req.method_arity != 1) return false;
    if (name == "SizeOf" && sig.end({0x10, 1, 0, 8}))
        return emit(Op::Size, integer, {});
    if (name == "ReadUnaligned" && sig.end({0x10, 1, 1, 0x1e, 0, 0x10, 5}))
        return emit(Op::Read, scalar(tag), {byte_ref});
    if (name == "WriteUnaligned" && sig.end({0x10, 1, 2, 1, 0x10, 5, 0x1e, 0}))
        return emit(Op::Write, {}, {byte_ref, scalar(tag)});
    if (name == "NullRef" && sig.end({0x10, 1, 0, 0x10, 0x1e, 0}))
        return emit(Op::Null, any_address, {});
    if (name == "IsNullRef" && sig.end({0x10, 1, 1, 2, 0x10, 0x1e, 0}))
        return emit(Op::IsNull, integer, {any_address});
    if (!numeric_ref) return false;
    if (name == "Unbox" && tag == 8 && sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x1c}))
        return emit(Op::Unbox, address, {{Kind::Object}});
    if (name == "AsRef" && sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0}))
        return emit(Op::AsRef, address, {address});
    if (!sig.take({0x10, 1, 2})) return false;
    if (name == "Add" || name == "Subtract" || name == "AddByteOffset" || name == "SubtractByteOffset") {
        const auto op = name == "Add" ? Op::Add : name == "Subtract" ? Op::Subtract :
            name == "AddByteOffset" ? Op::AddBytes : Op::SubtractBytes;
        if (!sig.take({0x10, 0x1e, 0, 0x10, 0x1e, 0})) return false;
        auto native_unsigned = sig;
        auto signed_int = sig;
        if (sig.end({0x18})) return emit(op, address, {address, native});
        if (native_unsigned.end({0x19})) {
            second = 0x19;
            return emit(op, address, {address, native});
        }
        return (op == Op::Add || op == Op::Subtract) && signed_int.end({8}) &&
               emit(op, address, {address, integer});
    }
    if (name == "ByteOffset" && sig.end({0x18, 0x10, 0x1e, 0, 0x10, 0x1e, 0}))
        return emit(Op::Distance, native, {address, address});
    if (!sig.end({2, 0x10, 0x1e, 0, 0x10, 0x1e, 0})) return false;
    if (name == "AreSame") return emit(Op::Same, integer, {address, address});
    if (name == "IsAddressGreaterThan") return emit(Op::Greater, integer, {address, address});
    if (name == "IsAddressGreaterThanOrEqualTo") return emit(Op::GreaterEqual, integer, {address, address});
    if (name == "IsAddressLessThan") return emit(Op::Less, integer, {address, address});
    if (name == "IsAddressLessThanOrEqualTo") return emit(Op::LessEqual, integer, {address, address});
    return false;
}
}  // namespace novaclr::vm::typed::checked_reference
#endif
