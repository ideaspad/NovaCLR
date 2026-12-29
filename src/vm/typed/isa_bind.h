#ifndef NOVACLR_VM_TYPED_ISA_BIND_H
#define NOVACLR_VM_TYPED_ISA_BIND_H

#include "vm/typed/isa_catalog.h"
#include "vm/typed/isa_shape.h"

#include <string>
#include <utility>

namespace novaclr::vm::typed {
namespace isa_detail {

// Validate each nested TypeRef and the outer assembly before spelling the
// declaration. Flattened names are never accepted in place of nested rows.
inline bool owner_name(const Module& module, uint32_t row, std::string& name) {
    if (!hardware_detail::isa_owner(module, row)) return false;
    const auto& tables = module.tables;
    name = tables.string(tables.get(1, row, 1));
    for (size_t depth = 0; depth < 3; ++depth) {
        const auto scope = tables.get(1, row, 0);
        if ((scope & 3u) == 2) {
            name.insert(0, ".").insert(0, tables.string(tables.get(1, row, 2)));
            return true;
        }
        row = scope >> 2;
        name.insert(0, "+").insert(0, tables.string(tables.get(1, row, 1)));
    }
    return false;
}

inline void append_vector(std::string& text, uint32_t token) {
    const auto vector = (token - 1) % vector_count;
    const auto arity = (token - 1) / vector_count + 1;
    const auto family = vector / element_count;
    if (arity > 1) {
        text += "valuetype [System.Runtime]System.ValueTuple`";
        text += static_cast<char>('0' + arity);
        text += '<';
    }
    for (uint32_t i = 0; i < arity; ++i) {
        if (i) text += ',';
        text += family == family_count - 1 ? "valuetype [System.Numerics.Vectors]System.Numerics."
                                           : "valuetype [System.Runtime.Intrinsics]System.Runtime.Intrinsics.";
        text += families[family];
        text += '<';
        text += elements[vector % element_count].name;
        text += '>';
    }
    if (arity > 1) text += '>';
}

inline bool enum_parameter(Shape& shape, std::string& text) {
    uint32_t ref = 0;
    if (!shape.take({0x11}) || !shape.type_ref(ref)) return false;
    struct EnumName { std::string_view space, name; };
    constexpr EnumName enums[] = {
        {"System.Runtime.Intrinsics.Arm", "SveMaskPattern"},
        {"System.Runtime.Intrinsics.Arm", "SvePrefetchType"},
        {"System.Runtime.Intrinsics.X86", "FloatComparisonMode"},
        {"System.Runtime.Intrinsics.X86", "FloatRoundingMode"}
    };
    for (const auto& item : enums) {
        if (assembly_type_ref(shape.module(), ref & 0xffffff, item.name, item.space,
                              hardware_detail::assembly)) {
            text += "valuetype [System.Runtime.Intrinsics]";
            text += item.space;
            text += '.';
            text += item.name;
            return true;
        }
    }
    return false;
}

// DivRem uses the runtime's existing scalar pair representation. Other
// scalar tuple forms are outside the unavailable-instruction contract.
inline bool scalar_pair(Shape& shape, Type& type, std::string& text) {
    if (tuple_prefix(shape) != 2) return false;
    for (const auto& item : elements) {
        if (!shape.take({item.tag, item.tag})) continue;
        text += "valuetype [System.Runtime]System.ValueTuple`2<";
        text += item.name;
        text += ',';
        text += item.name;
        text += '>';
        type = item.tag == 8 ? Type{Kind::ValueTuple, 2} : Type{Kind::NativePair, item.tag};
        return true;
    }
    return false;
}

// Keep signedness and width in the lookup key, even when the evaluation
// stack uses the same integer kind for several distinct overloads.
inline bool slot(Shape& shape, bool result, Type& type, std::string& text) {
    if (result && shape.take({1})) {
        type = {};
        text += "Void";
        return true;
    }
    if (shape.take({2})) {
        type = {Kind::I32};
        text += "Boolean";
        return true;
    }
    for (const auto& item : elements) {
        if (!shape.take({item.tag})) continue;
        text += item.name;
        if (item.tag == 12) type = {Kind::F32};
        else if (item.tag == 13) type = {Kind::F64};
        else if (item.tag == 10 || item.tag == 11 || (item.tag >= 0x18 && sizeof(void*) == 8)) {
            type = {Kind::I64};
        } else type = {Kind::I32};
        return true;
    }
    if (isa_value(shape, type)) {
        append_vector(text, type.token);
        return true;
    }
    if (result) return scalar_pair(shape, type, text);
    if (!enum_parameter(shape, text)) return false;
    type = {Kind::I32};
    return true;
}

}  // namespace isa_detail

inline bool bind_isa(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 || request.instantiated || request.int_comparer ||
        request.forwarding_exception) return false;
    auto shape = request.shape;
    if (!shape.take({0})) return false;
    std::string owner;
    if (!isa_detail::owner_name(request.module, request.parent >> 3, owner)) return false;
    uint8_t count = 0;
    while (count <= 5 && !shape.take({count})) ++count;
    if (count > 5) return false;

    Signature signature;
    std::string output;
    if (!isa_detail::slot(shape, true, signature.result, output)) return false;
    std::string key = "cc=00 arity=0 required=";
    key += static_cast<char>('0' + count);
    key += " (";
    uint32_t flags = 0;
    signature.parameters.resize(count);
    for (uint8_t i = 0; i < count; ++i) {
        if (i) key += ',';
        if (shape.take({0x0f})) {
            // Only primitive and void pointers occur in this signature set.
            if (shape.take({1})) {
                key += "Void";
            } else {
                bool matched = false;
                for (const auto& item : isa_detail::elements) {
                    if (shape.take({item.tag})) {
                        key += item.name;
                        matched = true;
                        break;
                    }
                }
                if (!matched) return false;
            }
            key += '*';
            flags |= 1u << i;
            signature.parameters[i] = {sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
        } else if (!isa_detail::slot(shape, false, signature.parameters[i], key)) {
            return false;
        }
    }
    key += ")->";
    key += output;
    if (!shape.end() || !isa_declared(owner, request.name, key)) return false;
    if (flags && owner == "System.Runtime.Intrinsics.X86.Avx2" &&
        request.name.substr(0, 6) == "Gather") {
        flags |= isa_gather_scale;
    }
    result = {std::move(signature), {}, request.token, Builtin::IsaUnsupported, flags};
    return true;
}

}  // namespace novaclr::vm::typed

#endif
