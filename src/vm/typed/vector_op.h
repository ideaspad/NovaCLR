#ifndef NOVACLR_VM_TYPED_VECTOR_OP_H
#define NOVACLR_VM_TYPED_VECTOR_OP_H

#include <cstdint>

namespace novaclr::vm::typed {

// Vector element type and width are carried by the checked signature.
enum class VectorOp : uint32_t {
    Create = 1, CreateScalar, CreateScalarUnsafe, GetElement, WithElement, ToScalar,
    Zero, One, AllBitsSet, Add, Subtract, Multiply, Divide, BitwiseAnd, BitwiseOr,
    Xor, OnesComplement, AndNot, ShiftLeft, ShiftRightArithmetic, ShiftRightLogical,
    Negate, Abs, Max, Min, Sum, Dot, EqualsAll, EqualsAny, Equals, As, NotEqualsAll,
    Copy, GetLower, GetUpper, WithLower, WithUpper, CreateSequence, Indices,
    Shuffle, Narrow, WidenLower, WidenUpper,
    Extend, ExtractMostSignificantBits, NarrowWithSaturation, Ceiling, Floor,
    Round, Truncate, MaxNative, MinNative, MaxNumber,
    MinNumber, MinMagnitude, MaxMagnitude, MinMagnitudeNumber, MaxMagnitudeNumber,
    AddSaturate, SubtractSaturate, CopySign, GreaterThan, LessThan,
    GreaterThanOrEqual, LessThanOrEqual, GreaterThanAny, GreaterThanAll, LessThanAny,
    LessThanAll, GreaterThanOrEqualAny, GreaterThanOrEqualAll, LessThanOrEqualAny, LessThanOrEqualAll,
    ConditionalSelect, Clamp, ClampNative, IsEvenInteger, IsFinite,
    IsInfinity, IsInteger, IsNaN, IsNegative, IsNegativeInfinity,
    IsNormal, IsOddInteger, IsPositive, IsPositiveInfinity, IsSubnormal,
    IsZero, Sqrt, All, Any, None,
    Count, IndexOf, LastIndexOf, AllWhereAllBitsSet, AnyWhereAllBitsSet,
    NoneWhereAllBitsSet, CountWhereAllBitsSet, IndexOfWhereAllBitsSet, LastIndexOfWhereAllBitsSet,
    Convert, ConvertNative, RoundMode, Sin, Cos, Exp, Log, Log2, Hypot,
    DegreesToRadians, RadiansToDegrees, FusedMultiplyAdd, MultiplyAddEstimate, Lerp,
    Resize, BroadcastCtor, Item, ValueEquals,
    FromBuffer, CopyTo, TryCopyTo,
    WidenPair, WidenOut, SinCos,
    Format, HashCode,
};

}  // namespace novaclr::vm::typed

#endif
