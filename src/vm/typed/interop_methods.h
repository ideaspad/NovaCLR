#ifndef NOVACLR_VM_TYPED_INTEROP_METHODS_H
#define NOVACLR_VM_TYPED_INTEROP_METHODS_H

#include "vm/typed/interop_record.h"

namespace novaclr::vm::typed::interop_record {

enum Op : uint32_t {
    From32 = 1, FromNative, HandleCtor, OffsetCtor,
    GetValue, GetWrapper, GetHandle, ConvertHandle, GetArray, GetOffset,
    EqualTyped, EqualBox, Hash, Format, Equal, Unequal,
};

inline bool constructor(const Call& call) { return call.id >= From32 && call.id <= OffsetCtor; }

inline bool member(Type owner, uint32_t token, std::string_view name, Shape shape, bool constrained, Call& call) {
    if (owner.kind != Kind::InteropValue || owner.token < CLong) return false;
    const auto tag = static_cast<Tag>(owner.token);
    const bool scalar = tag == CLong || tag == CULong;
    const auto native = stack_type(IntPtr);
    const Type integer{Kind::I32}, object{Kind::Object};
    const auto instance = [&](Op op, Type result, std::vector<Type> args = {}) {
        call = {{result, std::move(args), true}, owner, token, Builtin::InteropMethod, op};
        return true;
    };
    const auto self = [&]() {
        uint32_t ref;
        return shape.take({0x11}) && shape.type_ref(ref) && matches(shape.module(), ref & 0xffffff, layouts[tag]);
    };
    if (tag == HandleRef) {
        if (constrained) return false;
        if (name == ".ctor" && shape.end({0x20, 2, 1, 0x1c, 0x18})) return instance(HandleCtor, {}, {object, native});
        if (name == "get_Handle" && shape.end({0x20, 0, 0x18})) return instance(GetHandle, native);
        if (name == "get_Wrapper" && shape.end({0x20, 0, 0x1c})) return instance(GetWrapper, object);
        if ((name == "ToIntPtr" || name == "op_Explicit") && shape.take({0, 1, 0x18}) && self() && shape.end()) {
            call = {{native, {owner}, false}, {}, token, Builtin::InteropMethod, ConvertHandle};
            return true;
        }
        return false;
    }
    if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return instance(Hash, integer);
    if (name == "ToString" && scalar && shape.end({0x20, 0, 14})) return instance(Format, {Kind::String});
    if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) return instance(EqualBox, integer, {object});
    if (constrained) return false;
    if (name == "Equals" && shape.take({0x20, 1, 2}) && self() && shape.end())
        return instance(EqualTyped, integer, {owner});
    if (tag == ArrayWithOffset) {
        if (name == ".ctor" && shape.end({0x20, 2, 1, 0x1c, 8})) return instance(OffsetCtor, {}, {object, integer});
        if (name == "GetOffset" && shape.end({0x20, 0, 8})) return instance(GetOffset, integer);
        if (name == "GetArray" && shape.end({0x20, 0, 0x1c})) return instance(GetArray, object);
        if ((name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2}) && self() && self() && shape.end()) {
            const auto op = name == "op_Equality" ? Equal : Unequal;
            call = {{integer, {owner, owner}, false}, {}, token, Builtin::InteropMethod, op};
            return true;
        }
        return false;
    }
    if (!scalar) return false;
    const uint8_t narrow = tag == CLong ? 8 : 9;
    const uint8_t wide = tag == CLong ? 0x18 : 0x19;
    if (name == ".ctor" && shape.end({0x20, 1, 1, narrow})) return instance(From32, {}, {integer});
    if (name == ".ctor" && shape.end({0x20, 1, 1, wide})) return instance(FromNative, {}, {native});
    return name == "get_Value" && shape.end({0x20, 0, wide}) && instance(GetValue, native);
}

inline bool method(const BindingRequest& req, Call& call) {
    if ((req.parent & 7) != 1 || req.instantiated || req.method_arity ||
        req.int_comparer || req.forwarding_exception) return false;
    return member(type(req.module, req.parent >> 3), req.token, req.name, req.shape, false, call);
}

inline bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffff;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    return member(type(module, constraint & 0xffffff), token, t.string(t.get(10, row, 1)),
                  Shape(module, t.blob(t.get(10, row, 2))), true, result);
}

}  // namespace novaclr::vm::typed::interop_record
#endif
