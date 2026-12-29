#ifndef NOVACLR_VM_TYPED_COMPLEX_BIND_H
#define NOVACLR_VM_TYPED_COMPLEX_BIND_H

#include "vm/typed/big_integer_bind.h"
#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::complex_number {

inline constexpr Type value_type{Kind::ComplexValue};
inline constexpr Type address_type{Kind::ComplexAddress};
inline bool identity(const Module& module, uint32_t rid) {
    return assembly_type_ref(module, rid, "Complex", "System.Numerics",
                             "System.Runtime.Numerics, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline bool value_signature(Shape& s) {
    uint32_t token = 0;
    return s.take({0x11}) && s.type_ref(token) && identity(s.module(), token & 0xffffffu);
}

enum class Op : uint8_t {
    Construct, Real, Imaginary, Magnitude, Phase, Abs, Polar,
    Add, Subtract, Multiply, Divide, Plus, Minus, Increment, Decrement, Conjugate, Reciprocal,
    Equal, NotEqual, Equals, EqualsObject, Hash, MaxMagnitude, MinMagnitude,
    Sqrt, Exp, Log, LogBase, Log10, Power, Sin, Cos, Tan, Sinh, Cosh, Tanh, Asin, Acos, Atan,
    ComplexNumber, ImaginaryNumber, RealNumber, Finite, Infinity, NaN, Normal, Subnormal,
    Positive, Negative, PositiveInfinity, NegativeInfinity, Integer, Even, Odd,
    Convert, Parse, TryParse, String, Format
};

inline Op operation(const Call& c) { return static_cast<Op>(c.id & 255u); }
inline bool constructor(const Call& c) { return operation(c) == Op::Construct; }

enum class Field : uint32_t { Zero, One, ImaginaryOne, Infinity, NaN };

inline bool field(const Module& m, uint32_t token, Call& c) {
    const auto row = token & 0xffffffu;
    const auto& t = m.tables;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !identity(m, parent >> 3)) return false;
    Shape s(m, t.blob(t.get(10, row, 2)));
    if (!s.take({6}) || !value_signature(s) || !s.end()) return false;
    const auto name = t.string(t.get(10, row, 1));
    constexpr std::string_view names[]{"Zero", "One", "ImaginaryOne", "Infinity", "NaN"};
    uint32_t index = 0;
    for (const auto n : names) {
        if (n == name) {
            c = {{value_type, {}, false}, {}, token, Builtin::ComplexField, index};
            return true;
        }
        ++index;
    }
    return false;
}

inline bool bind(const BindingRequest& req, Call& result) {
    if ((req.parent & 7u) != 1 || !identity(req.module, req.parent >> 3)) return false;
    constexpr Type d{Kind::F64}, i{Kind::I32}, text{Kind::String}, provider{Kind::Null};
    constexpr Type z = value_type;
    const auto set = [&](Op op, Type ret, std::initializer_list<Type> args, bool instance = false, uint8_t tag = 0) {
        result = {{ret, args, instance}, instance ? z : Type{}, req.token, Builtin::Complex,
                  static_cast<uint32_t>(op) | (uint32_t{tag} << 8)};
        return true;
    };
    const auto name = req.name;
    const auto primitive = [&](uint8_t tag) {
        if (!((tag >= 3 && tag <= 13) || tag == 0x18 || tag == 0x19)) return false;
        const bool wide = tag == 10 || tag == 11 || (tag >= 0x18 && sizeof(void*) == 8);
        return set(Op::Convert, z, {tag == 13 ? d : tag == 12 ? Type{Kind::F32} :
                                    wide ? Type{Kind::I64} : i}, false, tag);
    };
    auto s = req.shape;
    if (req.instantiated) {
        if (req.method_arity != 1 || (name != "CreateChecked" && name != "CreateSaturating" &&
            name != "CreateTruncating") || !s.take({0x10, 1, 1}) || !value_signature(s) ||
            !s.end({0x1e, 0})) return false;
        return primitive(req.method_argument_tag);
    }
    if (name == ".ctor") return s.end({0x20, 2, 1, 13, 13}) && set(Op::Construct, {}, {d, d}, true);
    if (name == "get_Real") return s.end({0x20, 0, 13}) && set(Op::Real, d, {}, true);
    if (name == "get_Imaginary") return s.end({0x20, 0, 13}) && set(Op::Imaginary, d, {}, true);
    if (name == "get_Magnitude") return s.end({0x20, 0, 13}) && set(Op::Magnitude, d, {}, true);
    if (name == "get_Phase") return s.end({0x20, 0, 13}) && set(Op::Phase, d, {}, true);
    if (name == "GetHashCode") return s.end({0x20, 0, 8}) && set(Op::Hash, i, {}, true);
    if (name == "Equals") {
        if (!s.take({0x20, 1, 2})) return false;
        if (s.end({0x1c})) return set(Op::EqualsObject, i, {{Kind::Object}}, true);
        return value_signature(s) && s.end() && set(Op::Equals, i, {z}, true);
    }
    const auto take_provider = [](Shape& shape) {
        return shape.take({0x12}) && shape.runtime("IFormatProvider");
    };
    const auto span = [](Shape& shape, bool output, uint8_t tag) {
        return shape.take({0x15, 0x11}) && shape.runtime(output ? "Span`1" : "ReadOnlySpan`1") &&
               shape.take({1, tag});
    };
    if (name == "ToString") {
        if (s.end({0x20, 0, 14})) return set(Op::String, text, {}, true);
        if (s.end({0x20, 1, 14, 14})) return set(Op::String, text, {text}, true);
        if (s.take({0x20, 1, 14}) && take_provider(s) && s.end()) return set(Op::String, text, {provider}, true);
        return s.take({0x20, 2, 14, 14}) && take_provider(s) && s.end() &&
               set(Op::String, text, {text, provider}, true);
    }
    if (name == "TryFormat") {
        for (const bool bytes : {false, true}) {
            auto shape = s;
            if (shape.take({0x20, 4, 2}) && span(shape, true, bytes ? 5 : 3) && shape.take({0x10, 8}) &&
                span(shape, false, 3) && take_provider(shape) && shape.end())
                return set(Op::Format, i, {{bytes ? Kind::ByteSpan : Kind::CharSpan}, {Kind::ByRef},
                                           {Kind::ReadOnlyCharSpan}, provider}, true);
        }
        return false;
    }
    if (name == "Parse" || name == "TryParse") {
        const bool attempt = name == "TryParse";
        const bool styled = s.take({0, static_cast<uint8_t>(3 + attempt)});
        if (!styled && !s.take({0, static_cast<uint8_t>(2 + attempt)})) return false;
        if (!(attempt ? s.take({2}) : value_signature(s))) return false;
        const bool str = s.take({14});
        if (!str && !span(s, false, 3)) return false;
        if (styled && (!s.take({0x11}) || !s.runtime("NumberStyles", "System.Globalization"))) return false;
        if (!take_provider(s) || (attempt && (!s.take({0x10}) || !value_signature(s))) || !s.end()) return false;
        set(attempt ? Op::TryParse : Op::Parse, attempt ? i : z, {str ? text : Type{Kind::ReadOnlyCharSpan}});
        if (styled) result.signature.parameters.push_back(i);
        result.signature.parameters.push_back(provider);
        if (attempt) result.signature.parameters.push_back(address_type);
        return true;
    }
    if (s.take({0, 1, 2})) {
        if (!value_signature(s) || !s.end()) return false;
        constexpr struct { std::string_view name; Op op; } queries[] = {
            {"IsComplexNumber", Op::ComplexNumber}, {"IsImaginaryNumber", Op::ImaginaryNumber},
            {"IsRealNumber", Op::RealNumber}, {"IsFinite", Op::Finite}, {"IsInfinity", Op::Infinity},
            {"IsNaN", Op::NaN}, {"IsNormal", Op::Normal}, {"IsSubnormal", Op::Subnormal},
            {"IsPositive", Op::Positive}, {"IsNegative", Op::Negative}, {"IsInteger", Op::Integer},
            {"IsPositiveInfinity", Op::PositiveInfinity}, {"IsNegativeInfinity", Op::NegativeInfinity},
            {"IsEvenInteger", Op::Even}, {"IsOddInteger", Op::Odd}
        };
        for (const auto& q : queries) if (name == q.name) return set(q.op, i, {z});
        return false;
    }
    if (name == "Abs") return s.take({0, 1, 13}) && value_signature(s) && s.end() && set(Op::Abs, d, {z});
    if (s.take({0, 2, 2})) {
        if (!value_signature(s) || !value_signature(s) || !s.end()) return false;
        if (name == "op_Equality") return set(Op::Equal, i, {z, z});
        if (name == "op_Inequality") return set(Op::NotEqual, i, {z, z});
        return false;
    }
    if (s.take({0, 1})) {
        if (!value_signature(s)) return false;
        if (name == "op_Implicit") {
            for (uint8_t tag = 3; tag <= 0x19; ++tag)
                if (s.end({tag})) return primitive(tag);
            return s.take({0x11}) && s.runtime("Half") && s.end() &&
                   set(Op::Convert, z, {{Kind::HalfBits}}, false, 0x81);
        }
        if (name == "op_Explicit") {
            if (!s.take({0x11})) return false;
            uint32_t source = 0;
            auto big = s;
            if (big.type_ref(source) && big_integer::identity(req.module, source & 0xffffffu) && big.end())
                return set(Op::Convert, z, {big_integer::value_type}, false, 0x85);
            if (s.runtime("Decimal") && s.end()) return set(Op::Convert, z, {{Kind::Decimal}}, false, 0x80);
            if (s.runtime("Int128") && s.end()) return set(Op::Convert, z, {{Kind::Int128Bits}}, false, 0x82);
            return s.runtime("UInt128") && s.end() && set(Op::Convert, z, {{Kind::UInt128Bits}}, false, 0x83);
        }
        if (!value_signature(s) || !s.end()) return false;
        constexpr struct { std::string_view name; Op op; } unary[] = {
            {"op_UnaryNegation", Op::Minus}, {"Negate", Op::Minus}, {"op_UnaryPlus", Op::Plus},
            {"op_Increment", Op::Increment}, {"op_Decrement", Op::Decrement}, {"Conjugate", Op::Conjugate},
            {"Reciprocal", Op::Reciprocal}, {"Sqrt", Op::Sqrt}, {"Exp", Op::Exp}, {"Log", Op::Log},
            {"Log10", Op::Log10}, {"Sin", Op::Sin}, {"Cos", Op::Cos}, {"Tan", Op::Tan}, {"Sinh", Op::Sinh},
            {"Cosh", Op::Cosh}, {"Tanh", Op::Tanh}, {"Asin", Op::Asin}, {"Acos", Op::Acos}, {"Atan", Op::Atan}
        };
        for (const auto& f : unary) if (name == f.name) return set(f.op, z, {z});
        return false;
    }
    if (!s.take({0, 2}) || !value_signature(s)) return false;
    const auto first = s.take({13}) ? d : value_signature(s) ? z : Type{};
    const auto second = s.take({13}) ? d : value_signature(s) ? z : Type{};
    if (first == Type{} || second == Type{} || !s.end()) return false;
    if (first == d && second == d) return name == "FromPolarCoordinates" && set(Op::Polar, z, {d, d});
    if (name == "Log") return first == z && second == d && set(Op::LogBase, z, {z, d});
    if (name == "Pow") return first == z && set(Op::Power, z, {z, second});
    if (name == "MinMagnitude" || name == "MaxMagnitude")
        return first == z && second == z && set(name == "MinMagnitude" ? Op::MinMagnitude : Op::MaxMagnitude, z, {z, z});
    if (name == "Add" || name == "op_Addition") return set(Op::Add, z, {first, second});
    if (name == "Subtract" || name == "op_Subtraction") return set(Op::Subtract, z, {first, second});
    if (name == "Multiply" || name == "op_Multiply") return set(Op::Multiply, z, {first, second});
    if (name == "Divide" || name == "op_Division") return set(Op::Divide, z, {first, second});
    return false;
}

inline bool constrained(const Module& m, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1 ||
        !identity(m, constraint & 0xffffffu)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(m, parent >> 3, "Object")) return false;
    const auto name = t.string(t.get(10, row, 1));
    const Shape shape(m, t.blob(t.get(10, row, 2)));
    if (!((name == "ToString" && shape.end({0x20, 0, 14})) ||
          (name == "GetHashCode" && shape.end({0x20, 0, 8})) ||
          (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})))) return false;
    return bind({m, token, 0, ((constraint & 0xffffffu) << 3) | 1, name, shape, false, false}, result);
}

}  // namespace novaclr::vm::typed::complex_number
#endif

