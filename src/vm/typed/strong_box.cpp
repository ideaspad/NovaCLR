#include "vm/typed/strong_box.h"

namespace novaclr::vm::typed {
namespace {

constexpr Type owner{Kind::StrongBox};
constexpr Type integer{Kind::I32};
constexpr Type object{Kind::Object};
constexpr std::string_view services = "System.Runtime.CompilerServices";

bool closed_strong_box(const Module& module, uint32_t parent) {
    // MemberRefParent must refer to CLASS StrongBox<Int32>. The field and
    // constructor signatures still use the declaring type variable !0.
    const auto row = parent >> 3;
    if ((parent & 7u) != 4 || !row || row > module.tables.count(27)) return false;
    Shape signature(module, module.tables.blob(module.tables.get(27, row, 0)));
    return signature.take({0x15, 0x12}) && signature.runtime("StrongBox`1", services) &&
           signature.end({1, 8});
}

}  // namespace

bool bind_strong_box(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    if (request.name == ".ctor" && closed_strong_box(request.module, request.parent)) {
        if (request.shape.end({0x20, 0, 1})) {
            result = {{{}, {}, true}, owner, request.token, Builtin::StrongBoxCtor};
        } else if (request.shape.end({0x20, 1, 1, 0x13, 0})) {
            result = {{{}, {integer}, true}, owner, request.token, Builtin::StrongBoxCtor};
        } else {
            return false;
        }
        return true;
    }
    if (!request.runtime_owner("IStrongBox", services)) return false;
    if (request.name == "get_Value" && request.shape.end({0x20, 0, 0x1c})) {
        result = {{object, {}, true}, owner, request.token, Builtin::StrongBox};
        return true;
    }
    if (request.name == "set_Value" && request.shape.end({0x20, 1, 1, 0x1c})) {
        result = {{{}, {object}, true}, owner, request.token, Builtin::StrongBox};
        return true;
    }
    return false;
}

bool bind_strong_field(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) ||
        tables.string(tables.get(10, row, 1)) != "Value" ||
        !closed_strong_box(module, tables.get(10, row, 0))) return false;
    const Shape field(module, tables.blob(tables.get(10, row, 2)));
    if (!field.end({6, 0x13, 0})) return false;
    result = {{integer, {}, true}, owner, token, Builtin::StrongField};
    return true;
}

}  // namespace novaclr::vm::typed
