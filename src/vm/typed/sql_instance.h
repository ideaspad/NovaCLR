#ifndef NOVACLR_VM_TYPED_SQL_INSTANCE_H
#define NOVACLR_VM_TYPED_SQL_INSTANCE_H

#include "vm/typed/sql_scalar.h"

namespace novaclr::vm::typed::sql {

inline constexpr uint32_t money = 17;
inline constexpr Type money_type{Kind::SqlScalar, money};
inline constexpr Scalar money_identity{static_cast<Code>(money), "SqlMoney"};
inline constexpr uint32_t text_code = 18;
inline constexpr Type text_type{Kind::SqlScalar, text_code};
inline constexpr Scalar text_identity{static_cast<Code>(text_code), "SqlString"};
inline constexpr uint32_t fixed_code = 19;
inline constexpr Type fixed_type{Kind::SqlScalar, fixed_code};
inline constexpr Scalar fixed_identity{static_cast<Code>(fixed_code), "SqlDecimal"};
inline constexpr Type binary_type{Kind::SqlScalar, 20}, guid_type{Kind::SqlScalar, 21};
inline constexpr Type stamp_type{Kind::SqlScalar, 22};
inline constexpr Scalar extras[] = {
    {static_cast<Code>(binary_type.token), "SqlBinary"},
    {static_cast<Code>(guid_type.token), "SqlGuid"},
    {static_cast<Code>(stamp_type.token), "SqlDateTime"}
};
inline bool extra_type(Type type) { return type == binary_type || type == guid_type || type == stamp_type; }

inline bool valid(uint32_t code) {
    if (extra_type({Kind::SqlScalar, code})) return true;
    if (code == money || code == text_code || code == fixed_code) return true;
    for (auto scalar : scalars) if (scalar.code == code) return true;
    return false;
}

inline uint32_t identity(const Module& module, uint32_t row) {
    for (const auto extra : extras) if (reference(module, row, extra)) return extra.code;
    if (reference(module, row, money_identity)) return money;
    if (reference(module, row, text_identity)) return text_code;
    if (reference(module, row, fixed_identity)) return fixed_code;
    for (auto scalar : scalars) if (reference(module, row, scalar)) return scalar.code;
    return 0;
}

enum class FieldId : uint32_t { Null, Zero, One, Minimum, Maximum };

inline bool value_signature(Shape& shape, Type type) {
    if (extra_type(type)) {
        uint32_t token = 0;
        const auto& extra = extras[type.token - binary_type.token];
        return shape.take({0x11}) && shape.type_ref(token) &&
               reference(shape.module(), token & 0xffffffu, extra);
    }
    if (type.kind == Kind::Decimal) return shape.take({0x11}) && shape.runtime("Decimal");
    if (type != money_type && type != text_type && type != fixed_type) return match(shape, type);
    uint32_t token = 0;
    return shape.take({0x11}) && shape.type_ref(token) &&
           reference(shape.module(), token & 0xffffffu, type == text_type ? text_identity :
                     type == fixed_type ? fixed_identity : money_identity);
}

inline bool field(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffff;
    if (token >> 24 != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto code = identity(module, parent >> 3);
    if (!code) return false;
    const Type type{Kind::SqlScalar, code};
    Shape shape(module, tables.blob(tables.get(10, row, 2)));
    if (type == stamp_type && shape.end({6, 8})) {
        const auto name = tables.string(tables.get(10, row, 1));
        const uint32_t ticks = name == "SQLTicksPerSecond" ? 300 : name == "SQLTicksPerMinute" ? 18000 :
                               name == "SQLTicksPerHour" ? 1080000 : 0;
        if (!ticks) return false;
        result = {{{Kind::I32}, {}, false}, {}, token, Builtin::SqlField, ticks};
        return true;
    }
    if (code == fixed_code && shape.end({6, 5})) {
        const auto key = tables.string(tables.get(10, row, 1));
        if (key != "MaxPrecision" && key != "MaxScale") return false;
        result = {{{Kind::I32}, {}, false}, {}, token, Builtin::SqlField, 38};
        return true;
    }
    if (code == text_code && shape.end({6, 8})) {
        const auto key = tables.string(tables.get(10, row, 1));
        const uint32_t flags = key == "IgnoreCase" ? 1 : key == "IgnoreNonSpace" ? 2 :
                               key == "IgnoreKanaType" ? 8 : key == "IgnoreWidth" ? 16 :
                               key == "BinarySort2" ? 16384 : key == "BinarySort" ? 32768 : 0;
        if (!flags) return false;
        result = {{{Kind::I32}, {}, false}, {}, token, Builtin::SqlField, flags};
        return true;
    }
    if (!shape.take({6}) || !value_signature(shape, type) || !shape.end()) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    FieldId value;
    if (name == "Null") value = FieldId::Null;
    else if (code == text_code || type == binary_type || type == guid_type) return false;
    else if ((code != fixed_code && type != stamp_type && name == "Zero") ||
             (code == Boolean && name == "False")) value = FieldId::Zero;
    else if (code == Boolean && (name == "True" || name == "One")) value = FieldId::One;
    else if (code != Boolean && name == "MinValue") value = FieldId::Minimum;
    else if (code != Boolean && name == "MaxValue") value = FieldId::Maximum;
    else return false;
    result = {{type, {}, false}, {}, token, Builtin::SqlField, static_cast<uint32_t>(value)};
    return true;
}

enum class Member : uint32_t {
    Constructor = 256, IsNull, IsTrue, IsFalse, Value, ToScalar, Compare, Equals, Parse,
    ToMoney, FromMoney, TdsValue, FromTdsValue, MoneyConvert,
    TextInput, ToText, ReadText, Clone, Lcid, Options, OptionMap, Concat, Format, Hash
};

inline bool bind_constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu, type = constraint & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) ||
        constraint >> 24 != 1 || !type || type > tables.count(1)) return false;
    const auto owner = identity(module, type);
    if (!owner) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    const bool hash = name == "GetHashCode" && extra_type({Kind::SqlScalar, owner});
    if (!hash && name != "ToString") return false;
    const auto parent = tables.get(10, row, 0);
    Shape method(module, tables.blob(tables.get(10, row, 2)));
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object") ||
        !method.end({0x20, 0, static_cast<uint8_t>(hash ? 8 : 14)})) return false;
    result = {{{hash ? Kind::I32 : Kind::String}, {}, true}, {Kind::SqlScalar, owner}, token,
              Builtin::SqlScalar, static_cast<uint32_t>(hash ? Member::Hash : Member::Format)};
    return true;
}

inline bool constructor(const Call& call) {
    return call.builtin == Builtin::SqlScalar && call.id == static_cast<uint32_t>(Member::Constructor);
}
inline Type native_type(uint32_t code) {
    return {code == Long ? Kind::I64 : code == Single ? Kind::F32 :
            code == Double ? Kind::F64 : Kind::I32, code};
}

// Only string constructors are bound. Byte decoding requires the encoding
// and culture state of a separately verified code page.
inline bool bind_text(const BindingRequest& request, Type owner, Call& result) {
    const auto name = request.name;
    const Type native{Kind::String, 14}, empty{Kind::Void, 1}, i32{Kind::I32, Int};
    constexpr Type options{Kind::I32, 0x101}, compare_options{Kind::I32, 0x102};
    const auto accept = [&](Member member, bool instance, Type out, std::initializer_list<Type> parameters) {
        auto shape = request.shape;
        const auto take = [&](Type type) {
            if (type == compare_options) return shape.take({0x11}) &&
                shape.runtime("CompareOptions", "System.Globalization");
            if (type == options) {
                uint32_t token = 0;
                return shape.take({0x11}) && shape.type_ref(token) &&
                       reference(shape.module(), token & 0xffffff, {static_cast<Code>(text_code), "SqlCompareOptions"});
            }
            return value_signature(shape, type);
        };
        if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0), static_cast<uint8_t>(parameters.size())}) ||
            !take(out)) return false;
        if (out.kind != Kind::SqlScalar) out.token = 0;
        Signature sig{out, {}, instance};
        for (auto p : parameters) {
            if (!take(p)) return false;
            if (p.kind != Kind::SqlScalar) p.token = 0;
            sig.parameters.push_back(p);
        }
        if (!shape.end()) return false;
        result = {std::move(sig), instance ? owner : Type{}, request.token, Builtin::SqlScalar,
                  static_cast<uint32_t>(member)};
        return true;
    };
    if (owner != text_type) {
        if (name == "ToSqlString") return accept(Member::ToText, true, text_type, {});
        if (name == "op_Explicit") return accept(Member::ReadText, false, owner, {text_type});
        return false;
    }
    if (name == ".ctor")
        return accept(Member::Constructor, true, empty, {native}) ||
               accept(Member::Constructor, true, empty, {native, i32}) ||
               accept(Member::Constructor, true, empty, {native, i32, options});
    if (name == "op_Implicit") return accept(Member::TextInput, false, owner, {native});
    if (name == "op_Explicit") {
        if (accept(Member::Value, false, native, {owner}) ||
            accept(Member::ToText, false, owner, {money_type})) return true;
        for (const auto type : scalars)
            if (accept(Member::ToText, false, owner, {{Kind::SqlScalar, type.code}})) return true;
        return false;
    }
    if (name == "Clone") return accept(Member::Clone, true, owner, {});
    if (name == "get_Value") return accept(Member::Value, true, native, {});
    if (name == "get_LCID") return accept(Member::Lcid, true, i32, {});
    if (name == "get_SqlCompareOptions") return accept(Member::Options, true, options, {});
    if (name == "CompareOptionsFromSqlCompareOptions")
        return accept(Member::OptionMap, false, compare_options, {options});
    if (name == "Concat" || name == "Add" || name == "op_Addition")
        return accept(Member::Concat, false, owner, {owner, owner});
    for (const auto& function : functions) {
        if (function.name == name && function.integral &&
            function.op >= Op::Equal && function.op <= Op::GreaterEqual)
            return accept(static_cast<Member>(function.op), false, {Kind::SqlScalar, Boolean}, {owner, owner});
    }
    return false;
}

#include "vm/typed/sql_decimal_bind.inc"
#include "vm/typed/sql_extra_bind.inc"
#include "vm/typed/sql_buffer_bind.inc"

inline bool bind_instance(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || request.int_comparer ||
        request.forwarding_exception || (request.parent & 7u) != 1) return false;
    const auto buffer = buffer_type(request.module, request.parent >> 3);
    if (buffer.kind != Kind::Void) return bind_buffer(request, buffer, result);
    const auto code = identity(request.module, request.parent >> 3);
    if (!code) return false;
    const Type owner{Kind::SqlScalar, code};
    if (bind_extra(request, owner, result)) return true;
    if (extra_type(owner)) return false;
    if (bind_fixed(request, owner, result)) return true;
    if (owner == fixed_type) return false;
    if (bind_text(request, owner, result)) return true;
    const auto accept = [&](Member member, Type out, Type input = Type{}) {
        const bool instance = member != Member::Parse && member != Member::ToMoney &&
                              member != Member::FromMoney && member != Member::FromTdsValue;
        const bool parameter = input.kind != Kind::Void;
        auto shape = request.shape;
        if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0), static_cast<uint8_t>(parameter)}) ||
            !value_signature(shape, out) || (parameter && !value_signature(shape, input)) || !shape.end()) return false;
        if (out.kind != Kind::SqlScalar) out.token = 0;
        if (input.kind != Kind::SqlScalar) input.token = 0;
        Signature sig{out, {}, instance};
        if (parameter) sig.parameters.push_back(input);
        result = {std::move(sig), instance ? owner : Type{}, request.token, Builtin::SqlScalar,
                  static_cast<uint32_t>(member)};
        return true;
    };
    const auto name = request.name;
    if (code != money) {
        if (name == "ToSqlMoney") return accept(Member::ToScalar, money_type);
        if (code != text_code && name == (code >= Single ? "op_Implicit" : "op_Explicit"))
            return accept(Member::FromMoney, owner, money_type);
    }
    if (code == money) {
        const Type decimal{Kind::Decimal};
        if (name == ".ctor") {
            const Type empty{Kind::Void, 1};
            return accept(Member::Constructor, empty, native_type(Int)) ||
                   accept(Member::Constructor, empty, native_type(Long)) ||
                   accept(Member::Constructor, empty, native_type(Double)) ||
                   accept(Member::Constructor, empty, decimal);
        }
        if (name == "get_Value" || name == "ToDecimal") return accept(Member::Value, decimal);
        if (name == "GetTdsValue") return accept(Member::TdsValue, native_type(Long));
        if (name == "FromTdsValue") return accept(Member::FromTdsValue, owner, native_type(Long));
        if (name == "ToInt32") return accept(Member::MoneyConvert, native_type(Int));
        if (name == "ToInt64") return accept(Member::MoneyConvert, native_type(Long));
        if (name == "ToDouble") return accept(Member::MoneyConvert, native_type(Double));
        if (name == "op_Implicit" || name == "op_Explicit") {
            if (name == "op_Implicit") {
                if (accept(Member::ToMoney, owner, native_type(Long)) ||
                    accept(Member::ToMoney, owner, decimal)) return true;
            } else if (accept(Member::FromMoney, decimal, owner) ||
                       accept(Member::ToMoney, owner, native_type(Double))) return true;
            for (auto scalar : scalars) {
                const bool widen = scalar.code != Boolean && scalar.code < Single;
                if (name == (widen ? "op_Implicit" : "op_Explicit") &&
                    accept(Member::ToMoney, owner, {Kind::SqlScalar, scalar.code})) return true;
            }
            return false;
        }
        for (const auto& f : functions) {
            if (f.name != name || !f.integral || (f.op != Op::Negate && (f.op < Op::Equal || f.op == Op::Rem)))
                continue;
            auto shape = request.shape;
            const auto out = f.op >= Op::Equal && f.op <= Op::GreaterEqual ?
                             Type{Kind::SqlScalar, Boolean} : owner;
            const bool binary = f.op != Op::Negate;
            if (!shape.take({0, static_cast<uint8_t>(binary ? 2 : 1)}) || !value_signature(shape, out) ||
                !value_signature(shape, owner) || (binary && !value_signature(shape, owner)) || !shape.end()) continue;
            Signature sig{out, {owner}, false};
            if (binary) sig.parameters.push_back(owner);
            result = {std::move(sig), {}, request.token, Builtin::SqlScalar, static_cast<uint32_t>(f.op)};
            return true;
        }
    }
    if (name == ".ctor") {
        if (code == text_code) return false;
        const Type empty{Kind::Void, 1};
        return accept(Member::Constructor, empty, native_type(code)) ||
               (code == Boolean && accept(Member::Constructor, empty, native_type(Int))) ||
               (code == Single && accept(Member::Constructor, empty, native_type(Double)));
    }
    if (name == "get_IsNull") return accept(Member::IsNull, native_type(Boolean));
    if (name == "get_Value" && code != text_code) return accept(Member::Value, native_type(code));
    if (name == "CompareTo") return accept(Member::Compare, native_type(Int), owner);
    if (name == "Equals") return accept(Member::Equals, native_type(Boolean), owner);
    if (name == "Parse" && code != text_code) return accept(Member::Parse, owner, {Kind::String, 14});
    if (code == Boolean) {
        if (name == "get_IsTrue") return accept(Member::IsTrue, native_type(Boolean));
        if (name == "get_IsFalse") return accept(Member::IsFalse, native_type(Boolean));
        if (name == "get_ByteValue") return accept(Member::Value, native_type(Byte));
    }
    if (name.substr(0, 2) == "To") {
        for (const auto& target : scalars) {
            if (target.code != code && name.substr(2) == target.name)
                return accept(Member::ToScalar, {Kind::SqlScalar, target.code});
        }
    }
    return false;
}

}  // namespace novaclr::vm::typed::sql
#endif
