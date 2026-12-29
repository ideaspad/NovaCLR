#ifndef NOVACLR_VM_TYPED_DB_NULL_H
#define NOVACLR_VM_TYPED_DB_NULL_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::db_null {

// Type.Missing aliases the same runtime singleton as Missing.Value.
inline constexpr uint32_t missing = 1;

inline bool field(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto name = t.string(t.get(10, row, 1));
    Shape sig(module, t.blob(t.get(10, row, 2)));
    const bool reflection = name == "Value" && runtime_type(module, parent >> 3, "Missing", "System.Reflection");
    const bool alias = name == "Missing" && runtime_type(module, parent >> 3, "Type");
    if (alias) {
        if (!sig.end({6, 0x1c})) return false;
    } else if (reflection || (name == "Value" && runtime_type(module, parent >> 3, "DBNull"))) {
        uint32_t owner = 0;
        if (!sig.take({6, 0x12}) || !sig.type_ref(owner) ||
            owner != (0x01000000u | (parent >> 3)) || !sig.end()) return false;
    } else if (name != "DBNull" || !runtime_type(module, parent >> 3, "Convert") ||
               !sig.end({6, 0x1c})) return false;
    result = {{{Kind::Object}, {}, false}, {}, token, Builtin::DbNullField, (reflection || alias) ? missing : 0u};
    return true;
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || !request.runtime_owner("DBNull")) return false;
    if (request.name == "GetTypeCode") {
        auto sig = request.shape;
        if (!sig.take({0x20, 0, 0x11}) || !sig.runtime("TypeCode") || !sig.end()) return false;
        result = {{{Kind::I32}, {}, true}, {Kind::Object}, request.token, Builtin::DbNullValue};
        return true;
    }
    if (request.name != "ToString") return false;
    auto sig = request.shape;
    Signature method{{Kind::String}, {}, true};
    if (!sig.end({0x20, 0, 14})) {
        if (!sig.take({0x20, 1, 14, 0x12}) || !sig.runtime("IFormatProvider") || !sig.end()) return false;
        method.parameters.push_back({Kind::Null});
    }
    result = {std::move(method), {Kind::Object}, request.token, Builtin::DbNullValue};
    return true;
}

}  // namespace novaclr::vm::typed::db_null

#endif
