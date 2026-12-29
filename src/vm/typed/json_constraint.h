#ifndef NOVACLR_VM_TYPED_JSON_CONSTRAINT_H
#define NOVACLR_VM_TYPED_JSON_CONSTRAINT_H

#include "vm/typed/json_bind.h"

namespace novaclr::vm::typed::json_write {

inline bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) || constraint >> 24 != 1 ||
        identity(module, constraint & 0xffffffu) != text) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    if (tables.string(tables.get(10, row, 1)) != "ToString" ||
        !Shape(module, tables.blob(tables.get(10, row, 2))).end({32, 0, 14})) return false;
    result = {{{Kind::String}, {}, true}, text, token, Builtin::JsonWriter, static_cast<uint32_t>(Op::Value)};
    return true;
}

}  // namespace novaclr::vm::typed::json_write
#endif
