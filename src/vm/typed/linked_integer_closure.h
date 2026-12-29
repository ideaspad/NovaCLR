#ifndef NOVACLR_VM_TYPED_LINKED_INTEGER_CLOSURE_H
#define NOVACLR_VM_TYPED_LINKED_INTEGER_CLOSURE_H

#include "vm/typed/closed_integer_borrow.h"
#include "vm/typed/linked_scalar.h"

namespace novaclr::vm::typed {

// A closed argument is an element, not a stack kind. Preserve signedness
// through the call boundary, even on machines where IntPtr shares I4.
inline Type linked_integer_closure_address(const LinkedArguments& args) {
    if (!args.declaring.empty() || !args.enum_types.empty() || args.method.size() != 1) return {};
    const auto tag = args.method.front();
    if (tag == 0x08) return {Kind::ByRef};
    if (tag == 0x0a) return {Kind::NativeAddress, tag};
    if (tag == 0x0b || tag == 0x18 || tag == 0x19)
        return closed_integer_borrow({tag != 0x0b && sizeof(void*) == 4 ? Kind::I32 : Kind::I64, tag});
    return closed_integer_borrow({Kind::I32, tag});
}

inline bool integer_closure(const LinkedFunction& body) {
    return body.module && body.function.origin == &body.module->image && body.function.method &&
           body.function.method->calling_convention == 0x10 && !body.function.signature.instance &&
           body.receiver == Type{} && linked_integer_closure_address(body.arguments) != Type{};
}

inline bool linked_integer_parameter(Type type) {
    return linked_integer_address(type) || narrow_integer_reference(type) || tagged_reference(type);
}

// Resolve the TypeSpec in the callee image. The binder and stack verifier
// independently recover !!0, so the executor can use the checked frame tag.
inline bool linked_integer_operand(const LinkedFunction& body, const Instruction& ins) {
    if ((ins.op != 0x71 && ins.op != 0x81 && ins.op != 0xfe15) ||
        (ins.operand >> 24) != 0x1b || !integer_closure(body)) return false;
    const auto& module = *body.module;
    const auto spec = metadata::read_type_spec(module.pe, module.tables, ins.operand, {0, 1});
    return spec.type.kind == metadata::ElementType::MethodVar && !spec.type.variable && spec.type.children.empty();
}

bool linked_integer_method(const Module& module, const Method& method, const LinkedArguments& args,
                           LinkedSignature& signature);

}  // namespace novaclr::vm::typed

#endif
