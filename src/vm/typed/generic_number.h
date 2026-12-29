#ifndef NOVACLR_VM_TYPED_GENERIC_NUMBER_H
#define NOVACLR_VM_TYPED_GENERIC_NUMBER_H

#include "metadata/numeric_interfaces.h"
#include "vm/typed/mixed_tuple.h"
#include "vm/typed/nfloat.h"
#include "vm/typed/big_integer_bind.h"

namespace novaclr::vm::typed::generic_number {

enum class Op {
    Addition, CheckedAddition, Subtraction, CheckedSubtraction, Multiply,
    CheckedMultiply, Division, CheckedDivision, Modulus, BitwiseAnd, BitwiseOr,
    ExclusiveOr, OnesComplement, GreaterThan, GreaterThanOrEqual, LessThan,
    LessThanOrEqual, Equality, Inequality, LeftShift, RightShift, UnsignedRightShift,
    Increment, CheckedIncrement, Decrement, CheckedDecrement, UnaryNegation,
    CheckedUnaryNegation, UnaryPlus, AdditiveIdentity, MultiplicativeIdentity,
    MinValue, MaxValue, NegativeOne, LeadingZeroCount, TrailingZeroCount,
    PopCount, RotateLeft, RotateRight, AllBitsSet, Log2, IsPow2, Zero,
    One, Radix, Abs, IsCanonical, IsComplexNumber, IsEvenInteger, IsFinite,
    IsImaginaryNumber, IsInfinity, IsInteger, IsNaN, IsNegative, IsNegativeInfinity,
    IsNormal, IsOddInteger, IsPositive, IsPositiveInfinity, IsRealNumber,
    IsSubnormal, IsZero, MaxMagnitude, MaxMagnitudeNumber, MinMagnitude,
    MinMagnitudeNumber, MultiplyAddEstimate, Clamp, ClampNative, CopySign,
    Max, MaxNative, MaxNumber, Min, MinNative, MinNumber, Sign,
    Parse, TryParse, ReadBigEndian, ReadLittleEndian, TryReadBigEndian, TryReadLittleEndian,
    GetByteCount, GetShortestBitLength, WriteBigEndian, WriteLittleEndian, TryWriteBigEndian,
    TryWriteLittleEndian, CreateChecked, CreateSaturating, CreateTruncating, DivRem,
    E, Pi, Tau, Epsilon, NaN, NegativeInfinity, NegativeZero, PositiveInfinity,
    Atan2, Atan2Pi, Ieee754Remainder, BitDecrement, BitIncrement, ReciprocalEstimate,
    ReciprocalSqrtEstimate, FusedMultiplyAdd, Lerp, ILogB, ScaleB, Acos, AcosPi,
    Asin, AsinPi, Atan, AtanPi, Cos, CosPi, DegreesToRadians, RadiansToDegrees,
    Sin, SinPi, Tan, TanPi, SinCos, SinCosPi, Exp, Exp2, Exp10, ExpM1, Exp2M1,
    Exp10M1, Acosh, Asinh, Atanh, Cosh, Sinh, Tanh, Log, Log10, LogP1,
    Log2P1, Log10P1, Pow, Cbrt, Sqrt, Hypot, RootN, Ceiling, Floor, Round,
    Truncate, RoundMode, GetExponentByteCount, GetExponentShortestBitLength,
    GetSignificandBitLength, GetSignificandByteCount, WriteExponentLittleEndian,
    TryWriteExponentLittleEndian, WriteExponentBigEndian, TryWriteExponentBigEndian,
    WriteSignificandLittleEndian, TryWriteSignificandLittleEndian, WriteSignificandBigEndian,
    TryWriteSignificandBigEndian, ConvertInteger, ConvertIntegerNative,
    FromChecked, FromSaturating, FromTruncating, ToChecked, ToSaturating, ToTruncating
};
static_assert(static_cast<uint32_t>(Op::ToTruncating) < 256);

Number integer_order(Op op, Number first, Number second, Number third);

// Compare the complete id, including the floating-point tag. MaxNumber and
// MinNumber have explicit Int32 bodies. The neighboring Native slots use
// interface defaults and cannot be bound as concrete Int32 implementations.
inline bool integer_order_id(uint32_t id) {
    return id == static_cast<uint32_t>(Op::Max) || id == static_cast<uint32_t>(Op::Min) ||
           id == static_cast<uint32_t>(Op::MaxNumber) || id == static_cast<uint32_t>(Op::MinNumber) ||
           id == static_cast<uint32_t>(Op::Sign);
}

inline bool integer_order_call(const Call& call) {
    return call.builtin == Builtin::GenericNumber && integer_order_id(call.id);
}
Number convert_hook(bool checked, bool saturating, uint8_t src, uint8_t dst, Number input);

// First signature slot is the return type. Digits denote declaring-type
// arguments (!n), while i and b are the literal Int32 and Boolean elements.
struct Member {
    std::string_view owner;
    std::string_view name;
    std::string_view signature;
    Op op;
    bool instance = false;
};

inline constexpr Member members[] = {
    {"IAdditionOperators`3", "op_Addition", "201", Op::Addition},
    {"IAdditionOperators`3", "op_CheckedAddition", "201", Op::CheckedAddition},
    {"ISubtractionOperators`3", "op_Subtraction", "201", Op::Subtraction},
    {"ISubtractionOperators`3", "op_CheckedSubtraction", "201", Op::CheckedSubtraction},
    {"IMultiplyOperators`3", "op_Multiply", "201", Op::Multiply},
    {"IMultiplyOperators`3", "op_CheckedMultiply", "201", Op::CheckedMultiply},
    {"IDivisionOperators`3", "op_Division", "201", Op::Division},
    {"IDivisionOperators`3", "op_CheckedDivision", "201", Op::CheckedDivision},
    {"IModulusOperators`3", "op_Modulus", "201", Op::Modulus},
    {"IBitwiseOperators`3", "op_BitwiseAnd", "201", Op::BitwiseAnd},
    {"IBitwiseOperators`3", "op_BitwiseOr", "201", Op::BitwiseOr},
    {"IBitwiseOperators`3", "op_ExclusiveOr", "201", Op::ExclusiveOr},
    {"IBitwiseOperators`3", "op_OnesComplement", "20", Op::OnesComplement},
    {"IComparisonOperators`3", "op_GreaterThan", "201", Op::GreaterThan},
    {"IComparisonOperators`3", "op_GreaterThanOrEqual", "201", Op::GreaterThanOrEqual},
    {"IComparisonOperators`3", "op_LessThan", "201", Op::LessThan},
    {"IComparisonOperators`3", "op_LessThanOrEqual", "201", Op::LessThanOrEqual},
    {"IEqualityOperators`3", "op_Equality", "201", Op::Equality},
    {"IEqualityOperators`3", "op_Inequality", "201", Op::Inequality},
    {"IShiftOperators`3", "op_LeftShift", "201", Op::LeftShift},
    {"IShiftOperators`3", "op_RightShift", "201", Op::RightShift},
    {"IShiftOperators`3", "op_UnsignedRightShift", "201", Op::UnsignedRightShift},
    {"IIncrementOperators`1", "op_Increment", "00", Op::Increment},
    {"IIncrementOperators`1", "op_CheckedIncrement", "00", Op::CheckedIncrement},
    {"IDecrementOperators`1", "op_Decrement", "00", Op::Decrement},
    {"IDecrementOperators`1", "op_CheckedDecrement", "00", Op::CheckedDecrement},
    {"IUnaryNegationOperators`2", "op_UnaryNegation", "10", Op::UnaryNegation},
    {"IUnaryNegationOperators`2", "op_CheckedUnaryNegation", "10", Op::CheckedUnaryNegation},
    {"IUnaryPlusOperators`2", "op_UnaryPlus", "10", Op::UnaryPlus},
    {"IAdditiveIdentity`2", "get_AdditiveIdentity", "1", Op::AdditiveIdentity},
    {"IMultiplicativeIdentity`2", "get_MultiplicativeIdentity", "1", Op::MultiplicativeIdentity},
    {"IMinMaxValue`1", "get_MinValue", "0", Op::MinValue},
    {"IMinMaxValue`1", "get_MaxValue", "0", Op::MaxValue},
    {"ISignedNumber`1", "get_NegativeOne", "0", Op::NegativeOne},
    {"IBinaryInteger`1", "LeadingZeroCount", "00", Op::LeadingZeroCount},
    {"IBinaryInteger`1", "TrailingZeroCount", "00", Op::TrailingZeroCount},
    {"IBinaryInteger`1", "PopCount", "00", Op::PopCount},
    {"IBinaryInteger`1", "RotateLeft", "00i", Op::RotateLeft},
    {"IBinaryInteger`1", "RotateRight", "00i", Op::RotateRight},
    {"IBinaryNumber`1", "get_AllBitsSet", "0", Op::AllBitsSet},
    {"IBinaryNumber`1", "Log2", "00", Op::Log2},
    {"IBinaryNumber`1", "IsPow2", "b0", Op::IsPow2},
    {"INumberBase`1", "get_Zero", "0", Op::Zero},
    {"INumberBase`1", "get_One", "0", Op::One},
    {"INumberBase`1", "get_Radix", "i", Op::Radix},
    {"INumberBase`1", "Abs", "00", Op::Abs},
    {"INumberBase`1", "IsCanonical", "b0", Op::IsCanonical},
    {"INumberBase`1", "IsComplexNumber", "b0", Op::IsComplexNumber},
    {"INumberBase`1", "IsEvenInteger", "b0", Op::IsEvenInteger},
    {"INumberBase`1", "IsFinite", "b0", Op::IsFinite},
    {"INumberBase`1", "IsImaginaryNumber", "b0", Op::IsImaginaryNumber},
    {"INumberBase`1", "IsInfinity", "b0", Op::IsInfinity},
    {"INumberBase`1", "IsInteger", "b0", Op::IsInteger},
    {"INumberBase`1", "IsNaN", "b0", Op::IsNaN},
    {"INumberBase`1", "IsNegative", "b0", Op::IsNegative},
    {"INumberBase`1", "IsNegativeInfinity", "b0", Op::IsNegativeInfinity},
    {"INumberBase`1", "IsNormal", "b0", Op::IsNormal},
    {"INumberBase`1", "IsOddInteger", "b0", Op::IsOddInteger},
    {"INumberBase`1", "IsPositive", "b0", Op::IsPositive},
    {"INumberBase`1", "IsPositiveInfinity", "b0", Op::IsPositiveInfinity},
    {"INumberBase`1", "IsRealNumber", "b0", Op::IsRealNumber},
    {"INumberBase`1", "IsSubnormal", "b0", Op::IsSubnormal},
    {"INumberBase`1", "IsZero", "b0", Op::IsZero},
    {"INumberBase`1", "MaxMagnitude", "000", Op::MaxMagnitude},
    {"INumberBase`1", "MaxMagnitudeNumber", "000", Op::MaxMagnitudeNumber},
    {"INumberBase`1", "MinMagnitude", "000", Op::MinMagnitude},
    {"INumberBase`1", "MinMagnitudeNumber", "000", Op::MinMagnitudeNumber},
    {"INumberBase`1", "MultiplyAddEstimate", "0000", Op::MultiplyAddEstimate},
    {"INumber`1", "Clamp", "0000", Op::Clamp},
    {"INumber`1", "ClampNative", "0000", Op::ClampNative},
    {"INumber`1", "CopySign", "000", Op::CopySign},
    {"INumber`1", "Max", "000", Op::Max},
    {"INumber`1", "MaxNative", "000", Op::MaxNative},
    {"INumber`1", "MaxNumber", "000", Op::MaxNumber},
    {"INumber`1", "Min", "000", Op::Min},
    {"INumber`1", "MinNative", "000", Op::MinNative},
    {"INumber`1", "MinNumber", "000", Op::MinNumber},
    {"INumberBase`1", "Parse", "0sNp", Op::Parse},
    {"INumberBase`1", "Parse", "0RNp", Op::Parse},
    {"INumberBase`1", "Parse", "0rNp", Op::Parse},
    {"INumberBase`1", "TryParse", "bsNp!", Op::TryParse},
    {"INumberBase`1", "TryParse", "bRNp!", Op::TryParse},
    {"INumberBase`1", "TryParse", "brNp!", Op::TryParse},
    {"IBinaryInteger`1", "ReadBigEndian", "0ab", Op::ReadBigEndian},
    {"IBinaryInteger`1", "ReadBigEndian", "0aib", Op::ReadBigEndian},
    {"IBinaryInteger`1", "ReadBigEndian", "0rb", Op::ReadBigEndian},
    {"IBinaryInteger`1", "TryReadBigEndian", "brb!", Op::TryReadBigEndian},
    {"IBinaryInteger`1", "ReadLittleEndian", "0ab", Op::ReadLittleEndian},
    {"IBinaryInteger`1", "ReadLittleEndian", "0aib", Op::ReadLittleEndian},
    {"IBinaryInteger`1", "ReadLittleEndian", "0rb", Op::ReadLittleEndian},
    {"IBinaryInteger`1", "TryReadLittleEndian", "brb!", Op::TryReadLittleEndian},
    {"IBinaryInteger`1", "GetByteCount", "i", Op::GetByteCount, true},
    {"IBinaryInteger`1", "GetShortestBitLength", "i", Op::GetShortestBitLength, true},
    {"IBinaryInteger`1", "WriteBigEndian", "ia", Op::WriteBigEndian, true},
    {"IBinaryInteger`1", "WriteBigEndian", "iai", Op::WriteBigEndian, true},
    {"IBinaryInteger`1", "WriteBigEndian", "iw", Op::WriteBigEndian, true},
    {"IBinaryInteger`1", "TryWriteBigEndian", "bw#", Op::TryWriteBigEndian, true},
    {"IBinaryInteger`1", "WriteLittleEndian", "ia", Op::WriteLittleEndian, true},
    {"IBinaryInteger`1", "WriteLittleEndian", "iai", Op::WriteLittleEndian, true},
    {"IBinaryInteger`1", "WriteLittleEndian", "iw", Op::WriteLittleEndian, true},
    {"IBinaryInteger`1", "TryWriteLittleEndian", "bw#", Op::TryWriteLittleEndian, true},
    {"IBinaryInteger`1", "DivRem", "P00", Op::DivRem},
    {"IFloatingPointConstants`1", "get_E", "0", Op::E},
    {"IFloatingPointConstants`1", "get_Pi", "0", Op::Pi},
    {"IFloatingPointConstants`1", "get_Tau", "0", Op::Tau},
    {"IFloatingPointIeee754`1", "get_Epsilon", "0", Op::Epsilon},
    {"IFloatingPointIeee754`1", "get_NaN", "0", Op::NaN},
    {"IFloatingPointIeee754`1", "get_NegativeInfinity", "0", Op::NegativeInfinity},
    {"IFloatingPointIeee754`1", "get_NegativeZero", "0", Op::NegativeZero},
    {"IFloatingPointIeee754`1", "get_PositiveInfinity", "0", Op::PositiveInfinity},
    {"IFloatingPointIeee754`1", "Atan2", "000", Op::Atan2},
    {"IFloatingPointIeee754`1", "Atan2Pi", "000", Op::Atan2Pi},
    {"IFloatingPointIeee754`1", "Ieee754Remainder", "000", Op::Ieee754Remainder},
    {"IFloatingPointIeee754`1", "BitDecrement", "00", Op::BitDecrement},
    {"IFloatingPointIeee754`1", "BitIncrement", "00", Op::BitIncrement},
    {"IFloatingPointIeee754`1", "ReciprocalEstimate", "00", Op::ReciprocalEstimate},
    {"IFloatingPointIeee754`1", "ReciprocalSqrtEstimate", "00", Op::ReciprocalSqrtEstimate},
    {"IFloatingPointIeee754`1", "FusedMultiplyAdd", "0000", Op::FusedMultiplyAdd},
    {"IFloatingPointIeee754`1", "Lerp", "0000", Op::Lerp},
    {"IFloatingPointIeee754`1", "ILogB", "i0", Op::ILogB},
    {"IFloatingPointIeee754`1", "ScaleB", "00i", Op::ScaleB},
    {"ITrigonometricFunctions`1", "Acos", "00", Op::Acos},
    {"ITrigonometricFunctions`1", "AcosPi", "00", Op::AcosPi},
    {"ITrigonometricFunctions`1", "Asin", "00", Op::Asin},
    {"ITrigonometricFunctions`1", "AsinPi", "00", Op::AsinPi},
    {"ITrigonometricFunctions`1", "Atan", "00", Op::Atan},
    {"ITrigonometricFunctions`1", "AtanPi", "00", Op::AtanPi},
    {"ITrigonometricFunctions`1", "Cos", "00", Op::Cos},
    {"ITrigonometricFunctions`1", "CosPi", "00", Op::CosPi},
    {"ITrigonometricFunctions`1", "DegreesToRadians", "00", Op::DegreesToRadians},
    {"ITrigonometricFunctions`1", "RadiansToDegrees", "00", Op::RadiansToDegrees},
    {"ITrigonometricFunctions`1", "Sin", "00", Op::Sin},
    {"ITrigonometricFunctions`1", "SinPi", "00", Op::SinPi},
    {"ITrigonometricFunctions`1", "Tan", "00", Op::Tan},
    {"ITrigonometricFunctions`1", "TanPi", "00", Op::TanPi},
    {"ITrigonometricFunctions`1", "SinCos", "P0", Op::SinCos},
    {"ITrigonometricFunctions`1", "SinCosPi", "P0", Op::SinCosPi},
    {"IExponentialFunctions`1", "Exp", "00", Op::Exp},
    {"IExponentialFunctions`1", "Exp2", "00", Op::Exp2},
    {"IExponentialFunctions`1", "Exp10", "00", Op::Exp10},
    {"IExponentialFunctions`1", "ExpM1", "00", Op::ExpM1},
    {"IExponentialFunctions`1", "Exp2M1", "00", Op::Exp2M1},
    {"IExponentialFunctions`1", "Exp10M1", "00", Op::Exp10M1},
    {"IHyperbolicFunctions`1", "Acosh", "00", Op::Acosh},
    {"IHyperbolicFunctions`1", "Asinh", "00", Op::Asinh},
    {"IHyperbolicFunctions`1", "Atanh", "00", Op::Atanh},
    {"IHyperbolicFunctions`1", "Cosh", "00", Op::Cosh},
    {"IHyperbolicFunctions`1", "Sinh", "00", Op::Sinh},
    {"IHyperbolicFunctions`1", "Tanh", "00", Op::Tanh},
    {"ILogarithmicFunctions`1", "Log", "00", Op::Log},
    {"ILogarithmicFunctions`1", "Log2", "00", Op::Log2},
    {"ILogarithmicFunctions`1", "Log10", "00", Op::Log10},
    {"ILogarithmicFunctions`1", "LogP1", "00", Op::LogP1},
    {"ILogarithmicFunctions`1", "Log2P1", "00", Op::Log2P1},
    {"ILogarithmicFunctions`1", "Log10P1", "00", Op::Log10P1},
    {"ILogarithmicFunctions`1", "Log", "000", Op::Log},
    {"IPowerFunctions`1", "Pow", "000", Op::Pow},
    {"IRootFunctions`1", "Cbrt", "00", Op::Cbrt},
    {"IRootFunctions`1", "Sqrt", "00", Op::Sqrt},
    {"IRootFunctions`1", "Hypot", "000", Op::Hypot},
    {"IRootFunctions`1", "RootN", "00i", Op::RootN},
    {"IFloatingPoint`1", "Ceiling", "00", Op::Ceiling},
    {"IFloatingPoint`1", "Floor", "00", Op::Floor},
    {"IFloatingPoint`1", "Round", "00", Op::Round},
    {"IFloatingPoint`1", "Truncate", "00", Op::Truncate},
    {"IFloatingPoint`1", "Round", "00i", Op::Round},
    {"IFloatingPoint`1", "Round", "00M", Op::RoundMode},
    {"IFloatingPoint`1", "Round", "00iM", Op::RoundMode},
    {"IFloatingPoint`1", "GetExponentByteCount", "i", Op::GetExponentByteCount, true},
    {"IFloatingPoint`1", "GetExponentShortestBitLength", "i", Op::GetExponentShortestBitLength, true},
    {"IFloatingPoint`1", "GetSignificandBitLength", "i", Op::GetSignificandBitLength, true},
    {"IFloatingPoint`1", "GetSignificandByteCount", "i", Op::GetSignificandByteCount, true},
    {"IFloatingPoint`1", "WriteExponentLittleEndian", "ia", Op::WriteExponentLittleEndian, true},
    {"IFloatingPoint`1", "WriteExponentLittleEndian", "iai", Op::WriteExponentLittleEndian, true},
    {"IFloatingPoint`1", "WriteExponentLittleEndian", "iw", Op::WriteExponentLittleEndian, true},
    {"IFloatingPoint`1", "TryWriteExponentLittleEndian", "bw#", Op::TryWriteExponentLittleEndian, true},
    {"IFloatingPoint`1", "WriteExponentBigEndian", "ia", Op::WriteExponentBigEndian, true},
    {"IFloatingPoint`1", "WriteExponentBigEndian", "iai", Op::WriteExponentBigEndian, true},
    {"IFloatingPoint`1", "WriteExponentBigEndian", "iw", Op::WriteExponentBigEndian, true},
    {"IFloatingPoint`1", "TryWriteExponentBigEndian", "bw#", Op::TryWriteExponentBigEndian, true},
    {"IFloatingPoint`1", "WriteSignificandLittleEndian", "ia", Op::WriteSignificandLittleEndian, true},
    {"IFloatingPoint`1", "WriteSignificandLittleEndian", "iai", Op::WriteSignificandLittleEndian, true},
    {"IFloatingPoint`1", "WriteSignificandLittleEndian", "iw", Op::WriteSignificandLittleEndian, true},
    {"IFloatingPoint`1", "TryWriteSignificandLittleEndian", "bw#", Op::TryWriteSignificandLittleEndian, true},
    {"IFloatingPoint`1", "WriteSignificandBigEndian", "ia", Op::WriteSignificandBigEndian, true},
    {"IFloatingPoint`1", "WriteSignificandBigEndian", "iai", Op::WriteSignificandBigEndian, true},
    {"IFloatingPoint`1", "WriteSignificandBigEndian", "iw", Op::WriteSignificandBigEndian, true},
    {"IFloatingPoint`1", "TryWriteSignificandBigEndian", "bw#", Op::TryWriteSignificandBigEndian, true},
    {"IParsable`1", "Parse", "0sp", Op::Parse},
    {"IParsable`1", "TryParse", "bsp!", Op::TryParse},
    {"ISpanParsable`1", "Parse", "0Rp", Op::Parse},
    {"ISpanParsable`1", "TryParse", "bRp!", Op::TryParse},
    {"IUtf8SpanParsable`1", "Parse", "0rp", Op::Parse},
    {"IUtf8SpanParsable`1", "TryParse", "brp!", Op::TryParse},
    {"INumber`1", "Sign", "i0", Op::Sign},
};

// Preserve the literal arguments of the operator interface, even if the
// self type also happens to be Int32. These are VARs in the method signature.
inline uint8_t interface_argument(const Member& member, unsigned index, uint8_t self) {
    if (index == 2 && metadata::numeric_comparison(member.owner)) return 2;
    if (index == 1 && member.owner == "IShiftOperators`3") return 8;
    return self;
}

inline bool interface_arguments(Shape& owner, const Member& member, uint8_t arity,
                                uint8_t variable_kind, uint8_t index) {
    if (!arity || !owner.take({arity})) return false;
    for (unsigned i = 0; i < arity; ++i) {
        const auto tag = interface_argument(member, i, variable_kind);
        if (tag == variable_kind ? !owner.take({tag, index}) : !owner.take({tag})) return false;
    }
    return owner.end();
}

// The private MethodImpl path also accepts scalar static functions. Keep
// the supported signatures narrow: 'i' and 'b' are literal CLI elements,
// never substitutes for a VAR that happens to have the same stack shape.
inline const Member* integer_projection(std::string_view name, Kind value = Kind::Void) {
    const bool op = name.substr(0, 3) == "op_";
    for (const auto& member : members) {
        if (member.instance || member.name != name || !metadata::numeric_supports(member.owner, false)) continue;
        if (value != Kind::Void) {
            // Only admit concrete value methods whose complete dependencies
            // are already representable by the linked graph.
            switch (member.op) {
            case Op::GreaterThan: case Op::GreaterThanOrEqual:
            case Op::LessThan: case Op::LessThanOrEqual:
            case Op::Equality: case Op::Inequality: case Op::UnaryPlus:
            case Op::IsNegative: case Op::IsPositive:
            case Op::Max: case Op::Min: case Op::MaxNumber: case Op::MinNumber:
            case Op::IsFinite: case Op::IsComplexNumber: case Op::IsImaginaryNumber:
            case Op::IsNaN: case Op::IsInfinity: case Op::IsNegativeInfinity:
            case Op::IsPositiveInfinity: case Op::IsRealNumber: case Op::IsSubnormal:
                return &member;
            case Op::IsEvenInteger: case Op::IsOddInteger:
            case Op::IsCanonical: case Op::IsInteger:
                return value != Kind::Decimal ? &member : nullptr;
            case Op::Abs: case Op::CopySign:
            case Op::MaxMagnitude: case Op::MinMagnitude:
            case Op::MaxMagnitudeNumber: case Op::MinMagnitudeNumber:
                return value != Kind::Int128Bits ? &member : nullptr;
            case Op::IsZero: case Op::IsNormal: case Op::Zero: case Op::One:
            case Op::AdditiveIdentity: case Op::MultiplicativeIdentity: case Op::NegativeOne:
            case Op::MaxValue: case Op::MinValue:
            case Op::UnaryNegation: case Op::Clamp: case Op::Sign:
                return value == Kind::Decimal ? &member : nullptr;
            default:
                return nullptr;
            }
        }
        if (op && (member.signature == "201" || member.signature == "20" ||
                   member.signature == "10" || member.signature == "00")) return &member;
        if (member.owner == "INumberBase`1" && member.signature == "b0") return &member;
        switch (member.op) {
        case Op::AdditiveIdentity: case Op::MultiplicativeIdentity:
        case Op::MinValue: case Op::MaxValue: case Op::NegativeOne:
        case Op::Zero: case Op::One: case Op::Radix:
        case Op::AllBitsSet: case Op::IsPow2: case Op::PopCount:
        case Op::RotateLeft: case Op::RotateRight:
        case Op::MaxMagnitude: case Op::MaxMagnitudeNumber:
        case Op::MinMagnitude: case Op::MinMagnitudeNumber:
        case Op::MultiplyAddEstimate:
        case Op::Clamp: case Op::CopySign: case Op::MaxNumber: case Op::MinNumber:
        case Op::Max: case Op::Min: case Op::Sign:
            return &member;
        default:
            break;
        }
    }
    return nullptr;
}

inline bool shape_matches(Shape& signature, const Member& member, uint8_t count) {
    if (!signature.take({static_cast<uint8_t>(member.instance ? 0x20 : 0), count})) return false;
    for (const auto code : member.signature) {
        if (code == 'i' || code == 'b') {
            if (!signature.take({static_cast<uint8_t>(code == 'i' ? 8 : 2)})) return false;
        } else if (code >= '0' && code <= '2') {
            if (!signature.take({0x13, static_cast<uint8_t>(code - '0')})) return false;
        } else if (code == 'M') {
            if (!signature.take({0x11}) || !signature.runtime("MidpointRounding")) return false;
        } else if (code == 'P') {
            if (!signature.take({0x15, 0x11}) || !signature.runtime("ValueTuple`2") ||
                !signature.take({2, 0x13, 0, 0x13, 0})) return false;
        } else if (code == '#') {
            if (!signature.take({0x10, 8})) return false;
        } else if (code == '!') {
            if (!signature.take({0x10, 0x13, 0})) return false;
        } else if (!big_integer::match(signature, code)) return false;
    }
    return signature.end();
}

// INumberBase conversion hooks are protected static members. Accept calls
// inside a derived scalar interface only when its actual InterfaceImpl
// and the constrained type both identify the same declaring type variable.
inline bool conversion_hook(const Module& module, uint32_t token, uint32_t constraint,
                            const Plan& plan, const Function& method, Call& result) {
    const auto& t = module.tables;
    const auto spec = token & 0xffffffu;
    const auto constrained = constraint & 0xffffffu;
    if ((token >> 24) != 43 || !spec || spec > t.count(43) ||
        (constraint >> 24) != 27 || !constrained || constrained > t.count(27) ||
        !Shape(module, t.blob(t.get(27, constrained, 0))).end({0x13, 0})) return false;
    const auto target = t.get(43, spec, 0);
    const auto row = target >> 1;
    if (!(target & 1u) || !row || row > t.count(10)) return false;
    const auto member = t.get(10, row, 0);
    if ((member & 7u) != 4 || !(member >> 3) || (member >> 3) > t.count(27)) return false;
    Shape declaring(module, t.blob(t.get(27, member >> 3, 0)));
    if (!declaring.take({0x15, 0x12}) || !declaring.runtime("INumberBase`1", "System.Numerics") ||
        !declaring.end({1, 0x13, 0})) return false;

    const auto owner = method.owner & 0xffffffu;
    if ((method.owner >> 24) != 2 || !owner || owner > t.count(2) || !(t.get(2, owner, 0) & 0x20u))
        return false;
    const auto found = plan.closed_owners.find(method.owner_instance);
    if (found == plan.closed_owners.end()) return false;
    const auto& identity = found->second.identity;
    if (identity.size() != 2 || identity[0] != method.owner) return false;
    bool derived = false;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) == owner && t.get(9, i, 1) == (((member >> 3) << 2) | 2u)) {
            derived = true;
            break;
        }
    }
    if (!derived) return false;

    const auto name = t.string(t.get(10, row, 1));
    Op op;
    if (name == "TryConvertFromChecked") op = Op::FromChecked;
    else if (name == "TryConvertFromSaturating") op = Op::FromSaturating;
    else if (name == "TryConvertFromTruncating") op = Op::FromTruncating;
    else if (name == "TryConvertToChecked") op = Op::ToChecked;
    else if (name == "TryConvertToSaturating") op = Op::ToSaturating;
    else if (name == "TryConvertToTruncating") op = Op::ToTruncating;
    else return false;
    const bool from = op <= Op::FromTruncating;
    Shape signature(module, t.blob(t.get(10, row, 2)));
    if (from ? !signature.end({0x10, 1, 2, 2, 0x1e, 0, 0x10, 0x13, 0}) :
               !signature.end({0x10, 1, 2, 2, 0x13, 0, 0x10, 0x1e, 0})) return false;

    const auto tag = [](uint64_t id) -> uint32_t {
        if (id == (static_cast<uint64_t>(Kind::I32) << 32)) return 8;
        if (id == (static_cast<uint64_t>(Kind::I64) << 32)) return 10;
        if (id == (static_cast<uint64_t>(Kind::F32) << 32)) return 12;
        if (id == (static_cast<uint64_t>(Kind::F64) << 32)) return 13;
        return 0;
    };
    const uint32_t self = tag(identity[1]);
    if (!self) return false;
    Shape input(module, t.blob(t.get(43, spec, 1)));
    if (!input.take({10, 1})) return false;
    uint32_t other = 0;
    if (input.end({0x1e, 0}) && method.method_arguments.size() == 1) {
        const auto arg = method.method_arguments[0];
        other = tag((static_cast<uint64_t>(arg.kind) << 32) | arg.token);
    } else {
        for (const auto candidate : {8u, 9u, 10u, 11u, 12u, 13u}) {
            if (input.end({static_cast<uint8_t>(candidate)})) other = candidate;
        }
    }
    if (!other) return false;
    const uint32_t src = from ? other : self;
    const uint32_t dst = from ? self : other;
    const Type value{src == 12 ? Kind::F32 : src == 13 ? Kind::F64 : src >= 10 ? Kind::I64 : Kind::I32};
    const Type output = dst <= 9 ? Type{Kind::ByRef, dst == 9 ? 9u : 0u} :
                        Type{Kind::NativeAddress, dst >= 12 ? dst : 0u};
    const uint32_t id = static_cast<uint32_t>(op) | (src << 8) | (dst << 16);
    result = {{{Kind::I32}, {value, output}, false}, {}, token, Builtin::GenericNumber, id};
    return true;
}

// A constrained generic call may itself supply a MethodVar as its
// MethodSpec argument. Its stack kind alone is insufficient to infer the
// signedness of a primitive, so accept only exact closed scalar identities.
inline bool scalar_argument(Shape input, char code, const std::vector<Type>& arguments) {
    auto literal = input;
    if (big_integer::match(literal, code) && literal.end()) return true;
    if (code != 'i' && code != 'l' && code != 'f' && code != 'd') return false;
    for (size_t i = 0; i < arguments.size() && i < 128; ++i) {
        if (input.end({0x1e, static_cast<uint8_t>(i)}))
            return arguments[i] == big_integer::stack(code);
    }
    return false;
}

inline bool bind(const Module& module, uint32_t token, uint32_t constraint,
                 const std::vector<Type>& arguments, Call& result) {
    const auto& t = module.tables;
    uint32_t rid = token & 0xffffffu;
    const uint32_t type = constraint & 0xffffffu;
    uint32_t method_spec = 0;
    if ((token >> 24) == 43) {
        if (!rid || rid > t.count(43)) return false;
        method_spec = rid;
        const auto method = t.get(43, rid, 0);
        if (!(method & 1u)) return false;
        rid = method >> 1;
    } else if ((token >> 24) != 10) return false;
    if (!rid || rid > t.count(10) ||
        (constraint >> 24) != 27 || !type || type > t.count(27)) return false;
    const uint32_t parent = t.get(10, rid, 0);
    const uint32_t spec = parent >> 3;
    if ((parent & 7u) != 4 || !spec || spec > t.count(27)) return false;
    const auto name = t.string(t.get(10, rid, 1));
    Shape closed(module, t.blob(t.get(27, type, 0)));
    // The generic closure limit is below the one-byte compressed index limit.
    size_t index = 0;
    while (index < arguments.size() && index < 128 &&
           !closed.take({0x1e, static_cast<uint8_t>(index)})) ++index;
    if (index == arguments.size() || index >= 128 || !closed.end()) return false;
    const auto type_arg = arguments[index];
    const uint32_t real = type_arg == Type{Kind::F32} ? 12u : type_arg == Type{Kind::F64} ? 13u : 0u;
    if (!real && type_arg != Type{Kind::I32}) return false;
    const auto variable = static_cast<uint8_t>(index);
    if (method_spec && real && (name == "ConvertToInteger" || name == "ConvertToIntegerNative")) {
        Shape owner(module, t.blob(t.get(27, spec, 0)));
        Shape signature(module, t.blob(t.get(10, rid, 2)));
        Shape input(module, t.blob(t.get(43, method_spec, 1)));
        if (!owner.take({0x15, 0x12}) || !owner.runtime("IFloatingPoint`1", "System.Numerics") ||
            !owner.end({1, 0x1e, variable}) || !signature.end({0x10, 1, 1, 0x1e, 0, 0x13, 0}) ||
            !input.take({10, 1})) return false;
        for (const auto code : std::string_view("xyhHiulqnU")) {
            if (!scalar_argument(input, code, arguments)) continue;
            const auto op = name == "ConvertToInteger" ? Op::ConvertInteger : Op::ConvertIntegerNative;
            const auto id = (real << 24) | (uint32_t{big_integer::primitive_tag(code)} << 8) |
                            static_cast<uint32_t>(op);
            result = {{big_integer::stack(code), {type_arg}, false}, {}, token, Builtin::GenericNumber, id};
            return true;
        }
        return false;
    }
    if (method_spec) {
        Shape owner(module, t.blob(t.get(27, spec, 0)));
        if (!owner.take({0x15, 0x12}) || !owner.runtime("INumberBase`1", "System.Numerics") ||
            !owner.take({1, 0x1e, variable}) || !owner.end()) return false;
        Shape signature(module, t.blob(t.get(10, rid, 2)));
        if (!signature.take({0x10, 1, 1, 0x13, 0, 0x1e, 0}) || !signature.end()) return false;
        if (name != "CreateChecked" && name != "CreateSaturating" && name != "CreateTruncating") return false;
        const auto op = name == "CreateChecked" ? Op::CreateChecked :
                        name == "CreateSaturating" ? Op::CreateSaturating : Op::CreateTruncating;
        Shape input(module, t.blob(t.get(43, method_spec, 1)));
        if (!input.take({10, 1})) return false;
        for (const auto code : std::string_view(real ? "xyhHiulqnUfd" : "xyhHiulqnUtTfd")) {
            if (!scalar_argument(input, code, arguments)) continue;
            const auto id = static_cast<uint32_t>(op) | (real << 24) |
                            (static_cast<uint32_t>(real ? big_integer::primitive_tag(code) : code) << 8);
            result = {{type_arg, {big_integer::stack(code)}, false}, {}, token, Builtin::GenericNumber, id};
            return true;
        }
        return false;
    }
    for (const auto& member : members) {
        if (name != member.name || !metadata::numeric_supports(member.owner, real != 0)) continue;
        Shape owner(module, t.blob(t.get(27, spec, 0)));
        const auto arity = static_cast<uint8_t>(metadata::scalar_interface_arity(member.owner));
        const auto ns = metadata::parsing_interface(member.owner) ? "System" : "System.Numerics";
        if (!arity || !owner.take({0x15, 0x12}) || !owner.runtime(member.owner, ns)) continue;
        if (!interface_arguments(owner, member, arity, 0x1e, variable)) return false;
        Shape signature(module, t.blob(t.get(10, rid, 2)));
        const auto count = static_cast<uint8_t>(member.signature.size() - 1);
        if (!shape_matches(signature, member, count)) continue;
        const auto slot = [&](char code) -> Type {
            if (code == 'P') return real ? Type{Kind::NativePair, real} : Type{Kind::ValueTuple, 2};
            if (code == '2' && metadata::numeric_comparison(member.owner)) return {Kind::I32};
            if (code >= '0' && code <= '2') return type_arg;
            return big_integer::stack(code == '#' ? '!' : code);
        };
        result = {{slot(member.signature[0]), {}, member.instance}, member.instance ? type_arg : Type{},
                  token, Builtin::GenericNumber, static_cast<uint32_t>(member.op) | (real << 24)};
        // A fully checked closed interface call uses the concrete scalar
        // parser and its NativeAddress protocol for floating out parameters.
        if (real && (member.op == Op::Parse || member.op == Op::TryParse)) {
            result.builtin = Builtin::MathScalar;
            result.id = (real << 8) | scalar_input_tag;
        }
        for (const auto code : member.signature.substr(1))
            result.signature.parameters.push_back(real && code == '!' ? Type{Kind::NativeAddress, real} : slot(code));
        return true;
    }
    return false;
}

inline bool pair_field(const Module& module, uint32_t token, const std::vector<Type>& arguments, Call& result) {
    const auto& t = module.tables;
    const uint32_t rid = token & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > t.count(10) || arguments.empty()) return false;
    const auto parent = t.get(10, rid, 0);
    const auto row = parent >> 3;
    if ((parent & 7u) != 4 || !row || row > t.count(27)) return false;
    const auto name = t.string(t.get(10, rid, 1));
    if (name != "Item1" && name != "Item2") return false;
    const auto index = static_cast<uint8_t>(name == "Item2");
    Shape field(module, t.blob(t.get(10, rid, 2)));
    Shape pair(module, t.blob(t.get(27, row, 0)));
    if (!field.end({6, 0x13, index})) return false;
    if (const auto tag = mixed_tuple(pair, &arguments, true)) {
        if (!pair.end()) return false;
        const auto type = tag == 2 ? Type{Kind::I32} : mixed_field(tag, index);
        result = {{type, {}, true}, {Kind::ValueTuple, tag}, token, Builtin::ValueTupleField, index};
        return true;
    }
    if (!pair.take({0x15, 0x11}) || !pair.runtime("ValueTuple`2") || !pair.take({2})) return false;
    for (size_t i = 0; i < arguments.size() && i < 128; ++i) {
        const auto variable = static_cast<uint8_t>(i);
        if (!pair.end({0x1e, variable, 0x1e, variable})) continue;
        if (arguments[i] != Type{Kind::F32} && arguments[i] != Type{Kind::F64}) return false;
        const uint32_t tag = arguments[i].kind == Kind::F32 ? 12u : 13u;
        result = {{arguments[i], {}, true}, {Kind::NativePair, tag}, token, Builtin::NativePairField, index};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed::generic_number

#endif
