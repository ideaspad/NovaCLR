#ifndef NOVACLR_VM_TYPED_EMIT_OPCODE_H
#define NOVACLR_VM_TYPED_EMIT_OPCODE_H

#include "vm/typed/bind_extension.h"

#include <algorithm>
#include <iterator>

namespace novaclr::vm::typed {
namespace emit {

struct Code {
    std::string_view field;
    std::string_view mnemonic;
    int value, size, flow, type, operand, pop, push;
    bool single;
    int delta;
};

// The slot holds a one-based index. A zero-initialized OpCode is distinct
// from Nop for metadata queries, even though Equals compares only Value.
inline constexpr Code codes[] = {
#include "vm/typed/opcode_data.inc"
};

inline const Code* lookup(uint64_t index) {
    static constexpr Code zero{};
    if (!index) return &zero;
    return index <= std::size(codes) ? &codes[index - 1] : nullptr;
}

enum class Query : uint32_t {
    Value, Size, Name, Flow, Type, Operand, Pop, Push, Delta, Hash, Text,
    Equals, Equal, NotEqual, SingleByte
};

inline bool reference(const Module& module, uint32_t row, std::string_view name) {
    return assembly_type_ref(module, row, name, "System.Reflection.Emit",
        "System.Reflection.Primitives, Version=10.0.0.0, Culture=neutral, "
        "PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline bool value_type(Shape& shape, std::string_view name) {
    uint32_t type = 0;
    return shape.take({0x11}) && shape.type_ref(type) && reference(shape.module(), type & 0xffffff, name);
}

inline bool field(const Module& module, uint32_t token, Call& result) {
    const auto row = token & 0xffffff;
    const auto& t = module.tables;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !reference(module, parent >> 3, "OpCodes")) return false;
    Shape sig(module, t.blob(t.get(10, row, 2)));
    if (!sig.take({6}) || !value_type(sig, "OpCode") || !sig.end()) return false;
    const auto name = t.string(t.get(10, row, 1));
    const auto found = std::lower_bound(std::begin(codes), std::end(codes), name,
        [](const Code& code, std::string_view key) { return code.field < key; });
    if (found == std::end(codes) || found->field != name) return false;
    result = {{{Kind::EmitCode}, {}, false}, {}, token, Builtin::EmitField,
              static_cast<uint32_t>(found - codes + 1)};
    return true;
}

inline bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 || request.instantiated || request.forwarding_exception ||
        request.int_comparer) return false;
    const auto row = request.parent >> 3;
    const auto name = request.name;
    auto shape = request.shape;
    constexpr Type code{Kind::EmitCode}, integer{Kind::I32}, text{Kind::String};
    const auto accept = [&](Query query, Type returns, bool instance, std::initializer_list<Type> args) {
        result = {{returns, args, instance}, instance ? code : Type{}, request.token,
                  Builtin::EmitQuery, static_cast<uint32_t>(query)};
        return true;
    };
    if (name == "TakesSingleByteArgument" && reference(request.module, row, "OpCodes") &&
        shape.take({0, 1, 2}) && value_type(shape, "OpCode") && shape.end()) {
        return accept(Query::SingleByte, integer, false, {code});
    }
    if (!reference(request.module, row, "OpCode")) return false;
    if ((name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2}) &&
        value_type(shape, "OpCode") && value_type(shape, "OpCode") && shape.end()) {
        return accept(name == "op_Equality" ? Query::Equal : Query::NotEqual, integer, false, {code, code});
    }
    if (name == "Equals" && shape.take({0x20, 1, 2}) && value_type(shape, "OpCode") && shape.end()) {
        return accept(Query::Equals, integer, true, {code});
    }
    if (!shape.take({0x20, 0})) return false;
    if (shape.end({6}) && name == "get_Value") return accept(Query::Value, integer, true, {});
    if (shape.end({8})) {
        if (name == "get_Size") return accept(Query::Size, integer, true, {});
        if (name == "get_EvaluationStackDelta") return accept(Query::Delta, integer, true, {});
        if (name == "GetHashCode") return accept(Query::Hash, integer, true, {});
    }
    if (shape.end({14})) {
        if (name == "get_Name") return accept(Query::Name, text, true, {});
        if (name == "ToString") return accept(Query::Text, text, true, {});
    }
    struct Property { std::string_view name, type; Query query; };
    static constexpr Property properties[] = {
        {"get_OperandType", "OperandType", Query::Operand}, {"get_FlowControl", "FlowControl", Query::Flow},
        {"get_OpCodeType", "OpCodeType", Query::Type}, {"get_StackBehaviourPop", "StackBehaviour", Query::Pop},
        {"get_StackBehaviourPush", "StackBehaviour", Query::Push}
    };
    for (const auto& property : properties) {
        if (name == property.name && value_type(shape, property.type) && shape.end()) {
            return accept(property.query, integer, true, {});
        }
    }
    return false;
}

}  // namespace emit
}  // namespace novaclr::vm::typed

#endif
