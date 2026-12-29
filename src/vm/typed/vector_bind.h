#ifndef NOVACLR_VM_TYPED_VECTOR_BIND_H
#define NOVACLR_VM_TYPED_VECTOR_BIND_H

#include "vm/typed/isa_shape.h"
#include "vm/typed/vector_op.h"

#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace vector_bind {

using Op = VectorOp;

inline uint32_t element(uint8_t tag) {
    for (uint32_t i = 0; i < isa_detail::element_count; ++i) {
        if (isa_detail::elements[i].tag == tag) return i + 1;
    }
    return 0;
}

inline Type scalar(uint8_t tag) {
    if (tag == 12) return {Kind::F32};
    if (tag == 13) return {Kind::F64};
    if (tag == 10 || tag == 11 || (tag >= 0x18 && sizeof(void*) == 8)) return {Kind::I64};
    return {Kind::I32};
}

struct Family {
    int bytes;
    bool numerics = false;

    uint32_t index() const {
        if (numerics) return isa_detail::family_count - 1;
        return bytes == 8 ? 0u : bytes == 16 ? 1u : bytes == 32 ? 2u : 3u;
    }
};

inline constexpr Family portable{hardware_detail::numerics_width, true};

inline bool accept(const BindingRequest& request, Call& result, Op op, Type output, std::vector<Type> args) {
    result = {{output, std::move(args), false}, {}, request.token, Builtin::VectorOp, static_cast<uint32_t>(op)};
    return true;
}

// Each declaration preserves vector width and integer signedness.
struct Pair { uint8_t small, large; };
inline constexpr Pair conversions[] = {{4, 6}, {5, 7}, {6, 8}, {7, 9}, {8, 10}, {9, 11}, {12, 13}};

inline bool pair_result(const BindingRequest& request, Call& result, Family family, Shape sig, uint8_t count) {
    const bool widen = request.name == "Widen";
    const bool byref = widen && family.numerics;
    constexpr auto lanes = isa_detail::element_count;
    uint32_t output = 0;
    if (byref) {
        if (count != 3 || !sig.take({1})) return false;
    } else {
        if (count != 1 || isa_detail::tuple_prefix(sig) != 2) return false;
        output = isa_detail::vector_token(sig);
        if (!output || isa_detail::vector_token(sig) != output) return false;
    }
    const auto input = isa_detail::vector_token(sig);
    if (!input || (input - 1) / lanes != family.index()) return false;
    if (byref) {
        if (!sig.take({0x10})) return false;
        output = isa_detail::vector_token(sig);
        if (!sig.take({0x10}) || isa_detail::vector_token(sig) != output) return false;
    }
    if (!sig.end() || !output || (output - 1) / lanes != family.index()) return false;
    const auto tag = isa_detail::elements[(input - 1) % lanes].tag;
    if (widen) {
        bool match = false;
        for (const auto& pair : conversions) {
            if (tag == pair.small && output == family.index() * lanes + element(pair.large)) match = true;
        }
        if (!match) return false;
    } else if (input != output || (tag != 12 && tag != 13)) {
        return false;
    }
    const Type source{Kind::IsaValue, input};
    if (byref) {
        const Type dest{Kind::IsaAddress, output};
        return accept(request, result, Op::WidenOut, {}, {source, dest, dest});
    }
    return accept(request, result, widen ? Op::WidenPair : Op::SinCos,
                  {Kind::IsaValue, output + isa_detail::vector_count}, {source});
}

// Concrete overloads encode the full lane type in both the result and
// parameters. A multi-argument scalar Create must fill the entire vector.
inline bool concrete(const BindingRequest& request, Call& result, Family family) {
    auto sig = request.shape;
    if (!sig.take({0})) return false;
    uint8_t count = 1;
    if (sig.take({3})) count = 3;
    else while (count <= 64 && !sig.take({count})) count = static_cast<uint8_t>(count * 2);
    if (count > 64) return false;
    if (request.name == "Widen" || request.name == "SinCos") {
        return pair_result(request, result, family, sig, count);
    }
    const auto token = isa_detail::vector_token(sig);
    constexpr auto lanes = isa_detail::element_count;
    if (!token || (token - 1) / lanes != family.index()) return false;
    const Type vector{Kind::IsaValue, token};
    const auto tag = isa_detail::elements[(token - 1) % lanes].tag;
    const auto name = request.name;
    const int bytes = family.bytes;
    if (family.numerics) {
        const auto offset = family.index() * lanes;
        if (name == "ConditionalSelect" && count == 3 && (tag == 12 || tag == 13)) {
            const auto mask = offset + element(tag == 12 ? 8 : 10);
            if (isa_detail::vector_token(sig) != mask || isa_detail::vector_token(sig) != token ||
                isa_detail::vector_token(sig) != token || !sig.end()) return false;
            return accept(request, result, Op::ConditionalSelect, vector,
                          {{Kind::IsaValue, mask}, vector, vector});
        }
        // The concrete comparison overloads return an integer mask even
        // when the input signature is Vector<Single> or Vector<Double>.
        if ((tag == 8 || tag == 10) && count == 2 &&
            (name == "Equals" || name == "GreaterThan" || name == "GreaterThanOrEqual" ||
             name == "LessThan" || name == "LessThanOrEqual")) {
            const auto source = isa_detail::vector_token(sig);
            if ((source != token && source != offset + element(tag == 8 ? 12 : 13)) ||
                isa_detail::vector_token(sig) != source || !sig.end()) return false;
            const auto op = name == "Equals" ? Op::Equals : name == "GreaterThan" ? Op::GreaterThan :
                            name == "GreaterThanOrEqual" ? Op::GreaterThanOrEqual :
                            name == "LessThan" ? Op::LessThan : Op::LessThanOrEqual;
            const Type input{Kind::IsaValue, source};
            return accept(request, result, op, vector, {input, input});
        }
    }
    if (name.substr(0, 9) == "ConvertTo") {
        if (count != 1) return false;
        const auto source = isa_detail::vector_token(sig);
        if (!source || (source - 1) / lanes != family.index() || !sig.end()) return false;
        const auto from = isa_detail::elements[(source - 1) % lanes].tag;
        const bool native = name == "ConvertToInt32Native" || name == "ConvertToUInt32Native" ||
                            name == "ConvertToInt64Native" || name == "ConvertToUInt64Native";
        if (!((name == "ConvertToSingle" && tag == 12 && (from == 8 || from == 9)) ||
              (name == "ConvertToDouble" && tag == 13 && (from == 10 || from == 11)) ||
              ((name == "ConvertToInt32" || name == "ConvertToInt32Native") && tag == 8 && from == 12) ||
              ((name == "ConvertToUInt32" || name == "ConvertToUInt32Native") && tag == 9 && from == 12) ||
              ((name == "ConvertToInt64" || name == "ConvertToInt64Native") && tag == 10 && from == 13) ||
              ((name == "ConvertToUInt64" || name == "ConvertToUInt64Native") && tag == 11 && from == 13)))
            return false;
        return accept(request, result, native ? Op::ConvertNative : Op::Convert, vector, {{Kind::IsaValue, source}});
    }
    if (tag == 12 || tag == 13) {
        if (name == "Round" && count == 2) {
            if (isa_detail::vector_token(sig) != token || !sig.take({0x11}) ||
                !sig.runtime("MidpointRounding") || !sig.end()) return false;
            return accept(request, result, Op::RoundMode, vector, {vector, {Kind::I32}});
        }
        struct Function { std::string_view name; Op op; uint8_t arity; };
        constexpr Function functions[] = {
            {"Ceiling", Op::Ceiling, 1}, {"Floor", Op::Floor, 1}, {"Truncate", Op::Truncate, 1},
            {"Round", Op::Round, 1}, {"Sin", Op::Sin, 1}, {"Cos", Op::Cos, 1}, {"Exp", Op::Exp, 1},
            {"Log", Op::Log, 1}, {"Log2", Op::Log2, 1}, {"Hypot", Op::Hypot, 2},
            {"DegreesToRadians", Op::DegreesToRadians, 1}, {"RadiansToDegrees", Op::RadiansToDegrees, 1},
            {"FusedMultiplyAdd", Op::FusedMultiplyAdd, 3}, {"MultiplyAddEstimate", Op::MultiplyAddEstimate, 3},
            {"Lerp", Op::Lerp, 3}
        };
        for (const auto& fn : functions) {
            if (name != fn.name || count != fn.arity) continue;
            for (uint8_t i = 0; i < count; ++i) {
                if (isa_detail::vector_token(sig) != token) return false;
            }
            if (!sig.end()) return false;
            return accept(request, result, fn.op, vector, std::vector<Type>(count, vector));
        }
    }
    if (name == "Shuffle" || name == "ShuffleNative") {
        // Index lanes are signed integers for floating-point data. There is
        // no overload for one-lane vectors or native-sized element types.
        if (family.numerics || count != 2 || tag >= 0x18 || (bytes == 8 && (tag == 10 || tag == 11 || tag == 13))) return false;
        const uint8_t index_tag = tag == 12 ? 8 : tag == 13 ? 10 : tag;
        const auto indices = family.index() * lanes + element(index_tag);
        if (isa_detail::vector_token(sig) != token || isa_detail::vector_token(sig) != indices ||
            !sig.end()) return false;
        return accept(request, result, Op::Shuffle, vector, {vector, {Kind::IsaValue, indices}});
    }
    if (name == "Narrow" || name == "NarrowWithSaturation" || name == "WidenLower" || name == "WidenUpper") {
        const bool narrow = name == "Narrow" || name == "NarrowWithSaturation";
        if (count != (narrow ? 2 : 1)) return false;
        for (const auto& pair : conversions) {
            if (tag != (narrow ? pair.small : pair.large)) continue;
            const auto source = family.index() * lanes + element(narrow ? pair.large : pair.small);
            for (uint8_t i = 0; i < count; ++i) {
                if (isa_detail::vector_token(sig) != source) return false;
            }
            if (!sig.end()) return false;
            const auto op = name == "NarrowWithSaturation" ? Op::NarrowWithSaturation :
                            narrow ? Op::Narrow : name == "WidenLower" ? Op::WidenLower : Op::WidenUpper;
            return accept(request, result, op, vector, std::vector<Type>(count, Type{Kind::IsaValue, source}));
        }
        return false;
    }
    if (name == "ShiftLeft" || name == "ShiftRightLogical" || name == "ShiftRightArithmetic") {
        if (count != 2 || tag == 12 || tag == 13 || (name == "ShiftRightArithmetic" && (tag & 1)) ||
            isa_detail::vector_token(sig) != token || !sig.end({8})) return false;
        const auto op = name == "ShiftLeft" ? Op::ShiftLeft :
                        name == "ShiftRightLogical" ? Op::ShiftRightLogical : Op::ShiftRightArithmetic;
        return accept(request, result, op, vector, {vector, {Kind::I32}});
    }
    if (family.numerics) return false;
    if (name != "Create" && name != "CreateScalar" && name != "CreateScalarUnsafe") return false;
    if (name == "Create" && bytes > 8 && count == 2) {
        const auto first = isa_detail::vector_token(sig);
        if (first) {
            if (first != token - lanes || isa_detail::vector_token(sig) != first || !sig.end()) return false;
            const Type half{Kind::IsaValue, first};
            return accept(request, result, Op::Create, vector, {half, half});
        }
    }
    if (count != 1) {
        if (name != "Create" || tag >= 0x18) return false;
        const int size = tag <= 5 ? 1 : tag <= 7 ? 2 : tag <= 9 || tag == 12 ? 4 : 8;
        if (count * size != bytes) return false;
    }
    for (uint8_t i = 0; i < count; ++i) {
        if (!sig.take({tag})) return false;
    }
    if (!sig.end()) return false;
    const auto op = name == "Create" ? Op::Create :
                    name == "CreateScalar" ? Op::CreateScalar : Op::CreateScalarUnsafe;
    return accept(request, result, op, vector, std::vector<Type>(count, scalar(tag)));
}

// These patterns describe the open MemberRef, before substitution. V is
// VectorN<T>, H is the half-width Vector<T>, S is the element T, I is Int32
// and B is Boolean. The first character is always the return type.
struct Method {
    std::string_view name;
    Op op;
    std::string_view types;
};

inline constexpr Method methods[] = {
    {"MaxNative", Op::MaxNative, "VVV"},
    {"MinNative", Op::MinNative, "VVV"},
    {"MaxNumber", Op::MaxNumber, "VVV"},
    {"MinNumber", Op::MinNumber, "VVV"},
    {"MinMagnitude", Op::MinMagnitude, "VVV"},
    {"MaxMagnitude", Op::MaxMagnitude, "VVV"},
    {"MinMagnitudeNumber", Op::MinMagnitudeNumber, "VVV"},
    {"MaxMagnitudeNumber", Op::MaxMagnitudeNumber, "VVV"},
    {"AddSaturate", Op::AddSaturate, "VVV"},
    {"SubtractSaturate", Op::SubtractSaturate, "VVV"},
    {"CopySign", Op::CopySign, "VVV"},
    {"GreaterThan", Op::GreaterThan, "VVV"},
    {"LessThan", Op::LessThan, "VVV"},
    {"GreaterThanOrEqual", Op::GreaterThanOrEqual, "VVV"},
    {"LessThanOrEqual", Op::LessThanOrEqual, "VVV"},
    {"GreaterThanAny", Op::GreaterThanAny, "BVV"},
    {"GreaterThanAll", Op::GreaterThanAll, "BVV"},
    {"LessThanAny", Op::LessThanAny, "BVV"},
    {"LessThanAll", Op::LessThanAll, "BVV"},
    {"GreaterThanOrEqualAny", Op::GreaterThanOrEqualAny, "BVV"},
    {"GreaterThanOrEqualAll", Op::GreaterThanOrEqualAll, "BVV"},
    {"LessThanOrEqualAny", Op::LessThanOrEqualAny, "BVV"},
    {"LessThanOrEqualAll", Op::LessThanOrEqualAll, "BVV"},
    {"ConditionalSelect", Op::ConditionalSelect, "VVVV"},
    {"Clamp", Op::Clamp, "VVVV"},
    {"ClampNative", Op::ClampNative, "VVVV"},
    {"IsEvenInteger", Op::IsEvenInteger, "VV"},
    {"IsFinite", Op::IsFinite, "VV"},
    {"IsInfinity", Op::IsInfinity, "VV"},
    {"IsInteger", Op::IsInteger, "VV"},
    {"IsNaN", Op::IsNaN, "VV"},
    {"IsNegative", Op::IsNegative, "VV"},
    {"IsNegativeInfinity", Op::IsNegativeInfinity, "VV"},
    {"IsNormal", Op::IsNormal, "VV"},
    {"IsOddInteger", Op::IsOddInteger, "VV"},
    {"IsPositive", Op::IsPositive, "VV"},
    {"IsPositiveInfinity", Op::IsPositiveInfinity, "VV"},
    {"IsSubnormal", Op::IsSubnormal, "VV"},
    {"IsZero", Op::IsZero, "VV"},
    {"Sqrt", Op::Sqrt, "VV"},
    {"All", Op::All, "BVS"},
    {"Any", Op::Any, "BVS"},
    {"None", Op::None, "BVS"},
    {"Count", Op::Count, "IVS"},
    {"IndexOf", Op::IndexOf, "IVS"},
    {"LastIndexOf", Op::LastIndexOf, "IVS"},
    {"AllWhereAllBitsSet", Op::AllWhereAllBitsSet, "BV"},
    {"AnyWhereAllBitsSet", Op::AnyWhereAllBitsSet, "BV"},
    {"NoneWhereAllBitsSet", Op::NoneWhereAllBitsSet, "BV"},
    {"CountWhereAllBitsSet", Op::CountWhereAllBitsSet, "IV"},
    {"IndexOfWhereAllBitsSet", Op::IndexOfWhereAllBitsSet, "IV"},
    {"LastIndexOfWhereAllBitsSet", Op::LastIndexOfWhereAllBitsSet, "IV"},
    {"Create", Op::Create, "VS"}, {"Create", Op::Create, "VH"}, {"Create", Op::Create, "VHH"},
    {"CreateScalar", Op::CreateScalar, "VS"}, {"CreateScalarUnsafe", Op::CreateScalarUnsafe, "VS"},
    {"CreateSequence", Op::CreateSequence, "VSS"},
    {"GetElement", Op::GetElement, "SVI"}, {"WithElement", Op::WithElement, "VVIS"},
    {"ToScalar", Op::ToScalar, "SV"},
    {"GetLower", Op::GetLower, "HV"}, {"GetUpper", Op::GetUpper, "HV"},
    {"WithLower", Op::WithLower, "VVH"}, {"WithUpper", Op::WithUpper, "VVH"},
    {"Add", Op::Add, "VVV"}, {"Subtract", Op::Subtract, "VVV"},
    {"Multiply", Op::Multiply, "VVV"}, {"Multiply", Op::Multiply, "VSV"}, {"Multiply", Op::Multiply, "VVS"},
    {"Divide", Op::Divide, "VVV"}, {"Divide", Op::Divide, "VVS"},
    {"BitwiseAnd", Op::BitwiseAnd, "VVV"}, {"BitwiseOr", Op::BitwiseOr, "VVV"},
    {"Xor", Op::Xor, "VVV"}, {"OnesComplement", Op::OnesComplement, "VV"}, {"AndNot", Op::AndNot, "VVV"},
    {"Abs", Op::Abs, "VV"}, {"Negate", Op::Negate, "VV"}, {"Max", Op::Max, "VVV"}, {"Min", Op::Min, "VVV"},
    {"Sum", Op::Sum, "SV"}, {"Dot", Op::Dot, "SVV"},
    {"Equals", Op::Equals, "VVV"}, {"EqualsAny", Op::EqualsAny, "BVV"}, {"EqualsAll", Op::EqualsAll, "BVV"}
};

inline constexpr Method operators[] = {
    {"get_Zero", Op::Zero, "V"}, {"get_One", Op::One, "V"}, {"get_AllBitsSet", Op::AllBitsSet, "V"},
    {"get_Indices", Op::Indices, "V"},
    {"op_Addition", Op::Add, "VVV"}, {"op_Subtraction", Op::Subtract, "VVV"},
    {"op_Multiply", Op::Multiply, "VVV"}, {"op_Multiply", Op::Multiply, "VSV"}, {"op_Multiply", Op::Multiply, "VVS"},
    {"op_Division", Op::Divide, "VVV"}, {"op_Division", Op::Divide, "VVS"},
    {"op_BitwiseAnd", Op::BitwiseAnd, "VVV"}, {"op_BitwiseOr", Op::BitwiseOr, "VVV"},
    {"op_ExclusiveOr", Op::Xor, "VVV"}, {"op_OnesComplement", Op::OnesComplement, "VV"},
    {"op_UnaryNegation", Op::Negate, "VV"}, {"op_UnaryPlus", Op::Copy, "VV"},
    {"op_LeftShift", Op::ShiftLeft, "VVI"}, {"op_RightShift", Op::ShiftRightArithmetic, "VVI"},
    {"op_UnsignedRightShift", Op::ShiftRightLogical, "VVI"},
    {"op_Equality", Op::EqualsAll, "BVV"}, {"op_Inequality", Op::NotEqualsAll, "BVV"}
};

inline bool vector_prefix(Shape& sig, Family family) {
    uint32_t owner = 0;
    if (!sig.take({0x15, 0x11}) || !sig.type_ref(owner) || !sig.take({1})) return false;
    const uint32_t row = owner & 0xffffff;
    if (family.numerics) return hardware_detail::numerics_vector(sig.module(), row, true);
    return hardware_detail::vector_bytes(sig.module(), row, true) == family.bytes;
}

inline bool slot(Shape& sig, char part, Family family, uint8_t tag, uint8_t variable, Type& type) {
    if (part == 'B' || part == 'I') {
        type = {Kind::I32};
        return sig.take({static_cast<uint8_t>(part == 'B' ? 2 : 8)});
    }
    if (part == 'S') {
        type = scalar(tag);
    } else {
        if (part == 'H') {
            if (family.numerics || family.bytes == 8) return false;
            family.bytes /= 2;
        }
        if (!vector_prefix(sig, family)) return false;
        type = {Kind::IsaValue, family.index() * isa_detail::element_count + element(tag)};
    }
    return sig.take({variable, 0});
}

// Bind only array/span/byref element kinds that have matching managed storage.
// A Span<byte> overload of Vector<T> is a byte view, independent of T.
inline bool buffer(const BindingRequest& request, Call& result, Family family, uint8_t tag, bool instance) {
    const bool byref = !instance && (request.name == "LoadUnsafe" || request.name == "StoreUnsafe");
    const bool load = request.name == (instance ? ".ctor" : byref ? "LoadUnsafe" : "Create");
    const bool attempt = request.name == "TryCopyTo";
    if (!load && !byref && !attempt && request.name != "CopyTo") return false;
    if (family.numerics && !instance && !load && !byref) return false;
    auto sig = request.shape;
    if (instance ? !sig.take({0x20}) : !sig.take({0x10, 1})) return false;
    const uint8_t variable = instance ? 0x13 : 0x1e;
    const uint8_t parameters = !load && !instance ? 2 : 1;
    const bool offset = !sig.take({parameters});
    if (offset && !sig.take({static_cast<uint8_t>(parameters + 1)})) return false;

    const Type vector{Kind::IsaValue, family.index() * isa_detail::element_count + element(tag)};
    Type output{};
    std::vector<Type> args;
    if (load && !instance) {
        if (!slot(sig, 'V', family, tag, variable, output)) return false;
    } else {
        if (!sig.take({static_cast<uint8_t>(attempt ? 2 : 1)})) return false;
        if (attempt) output = {Kind::I32};
        if (!instance) {
            Type source;
            if (!slot(sig, 'V', family, tag, variable, source)) return false;
            args.push_back(source);
        }
    }
    if (byref) {
        if ((tag != 8 && tag != 5 && tag != 12) || !sig.take({0x10, variable, 0})) return false;
        args.push_back({tag == 8 ? Kind::ByRef : tag == 12 ? Kind::SingleAddress : Kind::ByteAddress});
        if (offset) {
            if (!sig.take({0x19})) return false;
            args.push_back(scalar(0x19));
        }
    } else if (sig.take({0x1d, variable, 0})) {
        if (attempt || (family.numerics && !instance) || (tag != 8 && tag != 5 && tag != 12)) return false;
        args.push_back({tag == 8 ? Kind::Array : tag == 12 ? Kind::SingleArray : Kind::ByteArray});
        if (offset) {
            if (!sig.take({8})) return false;
            args.push_back({Kind::I32});
        }
    } else {
        if (offset || !sig.take({0x15, 0x11})) return false;
        const bool readonly = load && sig.runtime("ReadOnlySpan`1");
        if (!readonly && ((load && !instance) || !sig.runtime("Span`1"))) return false;
        if (!sig.take({1})) return false;
        if (sig.take({variable, 0})) {
            if (tag == 8) args.push_back({readonly ? Kind::ReadOnlySpan : Kind::Span});
            else if (tag == 5) args.push_back({readonly ? Kind::ReadOnlyByteSpan : Kind::ByteSpan});
            else if (tag == 12) args.push_back({readonly ? Kind::ReadOnlySingleSpan : Kind::SingleSpan});
            else return false;
        } else {
            if (!instance || (load && !readonly) || !sig.take({5})) return false;
            args.push_back({readonly ? Kind::ReadOnlyByteSpan : Kind::ByteSpan});
        }
    }
    if (!sig.end()) return false;
    const Op op = load ? Op::FromBuffer : attempt ? Op::TryCopyTo : Op::CopyTo;
    result = {{output, std::move(args), instance}, instance ? vector : Type{}, request.token,
              Builtin::VectorOp, static_cast<uint32_t>(op)};
    return true;
}

template<size_t N>
inline bool match(const BindingRequest& request, Call& result, Family family, uint8_t tag,
                  const Method (&table)[N]) {
    for (const auto& entry : table) {
        if (entry.op == Op::Sqrt && family.numerics) {
            if (request.name != "SquareRoot") continue;
        } else if (entry.name != request.name) continue;
        auto sig = request.shape;
        if (request.instantiated ? !sig.take({0x10, 1}) : !sig.take({0})) continue;
        if (!sig.take({static_cast<uint8_t>(entry.types.size() - 1)})) continue;
        const uint8_t variable = request.instantiated ? 0x1e : 0x13;
        Type types[4]{};
        size_t i = 0;
        while (i < entry.types.size() && slot(sig, entry.types[i], family, tag, variable, types[i])) ++i;
        if (i != entry.types.size() || !sig.end()) continue;
        auto op = entry.op;
        if (op == Op::ShiftRightArithmetic && (tag & 1) && tag != 13) op = Op::ShiftRightLogical;
        return accept(request, result, op, types[0], std::vector<Type>(types + 1, types + i));
    }
    return false;
}

inline bool reinterpret_vector(const BindingRequest& request, Call& result, Family family, uint8_t target) {
    auto sig = request.shape;
    const auto source = element(request.method_argument_tag);
    if (!source) return false;
    if (request.method_arity == 2) {
        if (request.name != "As" || !element(target) || !sig.take({0x10, 2, 1}) ||
            !vector_prefix(sig, family) || !sig.take({0x1e, 1})) return false;
    } else {
        if (!sig.take({0x10, 1, 1}) || !vector_prefix(sig, family)) return false;
        const std::string_view prefix = family.numerics ? "AsVector" : "As";
        if (request.name.substr(0, prefix.size()) != prefix) return false;
        for (const auto& entry : isa_detail::elements) {
            const auto suffix = entry.tag == 0x18 ? "NInt" : entry.tag == 0x19 ? "NUInt" : entry.name;
            if (request.name.substr(prefix.size()) == suffix) {
                target = entry.tag;
                break;
            }
        }
        if (!target || !sig.take({target})) return false;
    }
    if (!vector_prefix(sig, family) || !sig.end({0x1e, 0})) return false;
    const auto offset = family.index() * isa_detail::element_count;
    return accept(request, result, Op::As, {Kind::IsaValue, offset + element(target)},
                  {{Kind::IsaValue, offset + source}});
}

}  // namespace vector_bind

inline bool bind_vector(const BindingRequest& request, Call& result, uint8_t cast_target = 0) {
    if (request.int_comparer || request.forwarding_exception) return false;
    const auto row = request.parent >> 3;
    if ((request.parent & 7u) == 1) {
        using namespace vector_bind;
        const Family family = hardware_detail::numerics_vector(request.module, row, false)
                              ? portable : Family{hardware_detail::vector_bytes(request.module, row, false)};
        const int bytes = family.bytes;
        if (!bytes) return false;
        if (!request.instantiated) return vector_bind::concrete(request, result, family);
        if (request.name.substr(0, 2) == "As" && request.method_arity <= 2) {
            if (!family.numerics && bytes >= 16 && request.method_arity == 1 &&
                element(request.method_argument_tag)) {
                const bool to_portable = request.name == "AsVector";
                const auto fixed_name = bytes == 16 ? "AsVector128" : bytes == 32 ? "AsVector256" : "AsVector512";
                if (to_portable || request.name == fixed_name) {
                    auto sig = request.shape;
                    const auto tag = request.method_argument_tag;
                    Type output, input;
                    if (!sig.take({0x10, 1, 1}) ||
                        !slot(sig, 'V', to_portable ? portable : family, tag, 0x1e, output) ||
                        !slot(sig, 'V', to_portable ? family : portable, tag, 0x1e, input) || !sig.end()) return false;
                    return accept(request, result, Op::Resize, output, {input});
                }
            }
            return vector_bind::reinterpret_vector(request, result, family, cast_target);
        }
        if (request.method_arity != 1 || !vector_bind::element(request.method_argument_tag)) return false;
        const auto tag = request.method_argument_tag;
        if (!family.numerics && bytes >= 32 && request.name == "Create") {
            // An exact smaller register is repeated as a whole, without
            // broadcasting its first element or numerically converting it.
            for (int source = 8; source < bytes / 2; source *= 2) {
                auto sig = request.shape;
                Type input, output;
                if (sig.take({0x10, 1, 1}) && slot(sig, 'V', family, tag, 0x1e, output) &&
                    slot(sig, 'V', Family{source}, tag, 0x1e, input) && sig.end())
                    return accept(request, result, Op::Create, output, {input});
            }
        }
        if (!family.numerics && request.name == "ExtractMostSignificantBits") {
            auto sig = request.shape;
            const uint8_t ret = bytes == 64 ? 11 : 9;
            Type input;
            if (!sig.take({0x10, 1, 1, ret}) || !slot(sig, 'V', family, tag, 0x1e, input) ||
                !sig.end()) return false;
            return accept(request, result, Op::ExtractMostSignificantBits, scalar(ret), {input});
        }
        if (!family.numerics && bytes < 64) {
            const auto name = request.name;
            const bool extend = bytes == 8 ? name == "ToVector128" || name == "ToVector128Unsafe" :
                                bytes == 16 ? name == "ToVector256" || name == "ToVector256Unsafe" :
                                              name == "ToVector512" || name == "ToVector512Unsafe";
            if (extend) {
                auto sig = request.shape;
                Type input, output;
                if (!sig.take({0x10, 1, 1}) || !slot(sig, 'V', Family{bytes * 2}, tag, 0x1e, output) ||
                    !slot(sig, 'V', family, tag, 0x1e, input) || !sig.end()) return false;
                return accept(request, result, Op::Extend, output, {input});
            }
        }
        if (vector_bind::buffer(request, result, family, tag, false)) return true;
        return vector_bind::match(request, result, family, tag, vector_bind::methods);
    }
    const auto& tables = request.module.tables;
    if (request.instantiated || (request.parent & 7u) != 4 || !row || row > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, row, 0)));
    const auto token = isa_detail::vector_token(owner);
    constexpr auto lanes = isa_detail::element_count;
    if (!token || token > isa_detail::vector_count || !owner.end()) return false;
    const auto index = (token - 1) / lanes;
    const auto family = index == vector_bind::portable.index() ? vector_bind::portable
                                                               : vector_bind::Family{8 << index};
    if (family.numerics && request.name == "op_Explicit") {
        auto sig = request.shape;
        if (!sig.take({0, 1})) return false;
        const auto output = isa_detail::vector_token(sig);
        if (!output || (output - 1) / lanes != index || !vector_bind::vector_prefix(sig, family) ||
            !sig.end({0x13, 0})) return false;
        return vector_bind::accept(request, result, VectorOp::As, {Kind::IsaValue, output},
                                   {{Kind::IsaValue, token}});
    }
    const auto tag = isa_detail::elements[(token - 1) % lanes].tag;
    if (family.numerics && vector_bind::buffer(request, result, family, tag, true)) return true;
    const Type vector{Kind::IsaValue, token};
    auto sig = request.shape;
    if (request.name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        result = {{{Kind::I32}, {}, true}, vector, request.token, Builtin::VectorOp,
                  static_cast<uint32_t>(VectorOp::HashCode)};
        return true;
    }
    if (request.name == "ToString") {
        std::vector<Type> parameters;
        if (!sig.end({0x20, 0, 14})) {
            if (!family.numerics) return false;
            parameters.push_back({Kind::String});
            if (!sig.end({0x20, 1, 14, 14})) {
                if (!sig.take({0x20, 2, 14, 14, 0x12}) || !sig.runtime("IFormatProvider") || !sig.end()) return false;
                parameters.push_back({Kind::InvariantCulture});
            }
        }
        result = {{{Kind::String}, std::move(parameters), true}, vector, request.token, Builtin::VectorOp,
                  static_cast<uint32_t>(VectorOp::Format)};
        return true;
    }
    if (family.numerics && request.name == ".ctor" && sig.end({0x20, 1, 1, 0x13, 0})) {
        result = {{{}, {vector_bind::scalar(tag)}, true}, vector, request.token, Builtin::VectorOp,
                  static_cast<uint32_t>(VectorOp::BroadcastCtor)};
        return true;
    }
    if (request.name == "get_Item" && sig.end({0x20, 1, 0x13, 0, 8})) {
        result = {{vector_bind::scalar(tag), {{Kind::I32}}, true}, vector, request.token, Builtin::VectorOp,
                  static_cast<uint32_t>(VectorOp::Item)};
        return true;
    }
    if (request.name == "Equals" && sig.take({0x20, 1, 2}) &&
        vector_bind::vector_prefix(sig, family) && sig.end({0x13, 0})) {
        result = {{{Kind::I32}, {vector}, true}, vector, request.token, Builtin::VectorOp,
                  static_cast<uint32_t>(VectorOp::ValueEquals)};
        return true;
    }
    return vector_bind::match(request, result, family, tag, vector_bind::operators);
}

inline bool bind_constrained_vector(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > tables.count(10)) return false;
    const auto vector = isa_operand_type(module, constraint);
    if (vector.kind != Kind::IsaValue || vector.token > isa_detail::vector_count) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = tables.string(tables.get(10, rid, 1));
    const Shape sig(module, tables.blob(tables.get(10, rid, 2)));
    const bool text = name == "ToString" && sig.end({0x20, 0, 14});
    if (!text && !(name == "GetHashCode" && sig.end({0x20, 0, 8}))) return false;
    result = {{{text ? Kind::String : Kind::I32}, {}, true}, vector, token, Builtin::VectorOp,
              static_cast<uint32_t>(text ? VectorOp::Format : VectorOp::HashCode)};
    return true;
}

}  // namespace novaclr::vm::typed

#endif
