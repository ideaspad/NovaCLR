// Reuse the scalar implementations after the constrained MemberRef was
// validated. Special values retain the caller's binary32 or binary64 width.
template<class T>
Number named_float(generic_number::Op op, const std::vector<Number>& args, Number& second) {
    using G = generic_number::Op;
    constexpr Kind kind = sizeof(T) == 4 ? Kind::F32 : Kind::F64;
    constexpr uint64_t mask = sizeof(T) == 4 ? UINT32_MAX : UINT64_MAX;
    const auto constant = [](T value) {
        Number result{sizeof(T) == 4 ? Kind::F32 : Kind::F64, 0};
        std::memcpy(&result.bits, &value, sizeof(T));
        return result;
    };
    switch (op) {
    case G::E: return constant(static_cast<T>(2.71828182845904523536));
    case G::Pi: return constant(static_cast<T>(3.14159265358979323846));
    case G::Tau: return constant(static_cast<T>(6.28318530717958647692));
    case G::Epsilon: return constant(static_cast<T>(std::numeric_limits<T>::denorm_min()));
    case G::NegativeInfinity: return constant(static_cast<T>(-std::numeric_limits<T>::infinity()));
    case G::PositiveInfinity: return constant(static_cast<T>(std::numeric_limits<T>::infinity()));
    case G::NegativeZero: return constant(static_cast<T>(-0.0));
    case G::Zero: return constant(static_cast<T>(0));
    case G::One: return constant(static_cast<T>(1));
    case G::NegativeOne: return constant(static_cast<T>(-1));
    case G::MinValue: return constant(static_cast<T>(std::numeric_limits<T>::lowest()));
    case G::MaxValue: return constant(static_cast<T>(std::numeric_limits<T>::max()));
    case G::AdditiveIdentity: return constant(static_cast<T>(0));
    case G::MultiplicativeIdentity: return constant(static_cast<T>(1));
    case G::NaN: return {kind, sizeof(T) == 4 ? 0xffc00000ull : 0xfff8000000000000ull};
    case G::AllBitsSet: return {kind, mask};
    case G::BitwiseAnd: return {kind, args[0].bits & args[1].bits};
    case G::BitwiseOr: return {kind, args[0].bits | args[1].bits};
    case G::ExclusiveOr: return {kind, args[0].bits ^ args[1].bits};
    case G::OnesComplement: return {kind, mask ^ args[0].bits};
    case G::IsCanonical: return {Kind::I32, 1};
    case G::IsComplexNumber: case G::IsImaginaryNumber: return {Kind::I32, 0};
    case G::IsZero: return {Kind::I32, (args[0].bits & (mask >> 1)) == 0};
    case G::Radix: return {Kind::I32, 2};
    case G::Addition: return floating<T>(Op::Add, args, second);
    case G::CheckedAddition: return floating<T>(Op::Add, args, second);
    case G::Subtraction: return floating<T>(Op::Subtract, args, second);
    case G::CheckedSubtraction: return floating<T>(Op::Subtract, args, second);
    case G::Multiply: return floating<T>(Op::Multiply, args, second);
    case G::CheckedMultiply: return floating<T>(Op::Multiply, args, second);
    case G::Division: return floating<T>(Op::Divide, args, second);
    case G::CheckedDivision: return floating<T>(Op::Divide, args, second);
    case G::Modulus: return floating<T>(Op::Modulus, args, second);
    case G::GreaterThan: return floating<T>(Op::Greater, args, second);
    case G::GreaterThanOrEqual: return floating<T>(Op::GreaterEqual, args, second);
    case G::LessThan: return floating<T>(Op::Less, args, second);
    case G::LessThanOrEqual: return floating<T>(Op::LessEqual, args, second);
    case G::Equality: return floating<T>(Op::Equal, args, second);
    case G::Inequality: return floating<T>(Op::NotEqual, args, second);
    case G::Increment: return floating<T>(Op::Increment, args, second);
    case G::CheckedIncrement: return floating<T>(Op::Increment, args, second);
    case G::Decrement: return floating<T>(Op::Decrement, args, second);
    case G::CheckedDecrement: return floating<T>(Op::Decrement, args, second);
    case G::UnaryNegation: return floating<T>(Op::Negate, args, second);
    case G::CheckedUnaryNegation: return floating<T>(Op::Negate, args, second);
    case G::UnaryPlus: return floating<T>(Op::Positive, args, second);
    case G::IsPow2: return floating<T>(Op::IsPow2, args, second);
    case G::Abs: return floating<T>(Op::Abs, args, second);
    case G::IsEvenInteger: return floating<T>(Op::IsEvenInteger, args, second);
    case G::IsFinite: return floating<T>(Op::IsFinite, args, second);
    case G::IsInfinity: return floating<T>(Op::IsInfinity, args, second);
    case G::IsInteger: return floating<T>(Op::IsInteger, args, second);
    case G::IsNaN: return floating<T>(Op::IsNaN, args, second);
    case G::IsNegative: return floating<T>(Op::IsNegative, args, second);
    case G::IsNegativeInfinity: return floating<T>(Op::IsNegativeInfinity, args, second);
    case G::IsNormal: return floating<T>(Op::IsNormal, args, second);
    case G::IsOddInteger: return floating<T>(Op::IsOddInteger, args, second);
    case G::IsPositive: return floating<T>(Op::IsPositive, args, second);
    case G::IsPositiveInfinity: return floating<T>(Op::IsPositiveInfinity, args, second);
    case G::IsRealNumber: return floating<T>(Op::IsRealNumber, args, second);
    case G::IsSubnormal: return floating<T>(Op::IsSubnormal, args, second);
    case G::MaxMagnitude: return floating<T>(Op::MaxMagnitude, args, second);
    case G::MaxMagnitudeNumber: return floating<T>(Op::MaxMagnitudeNumber, args, second);
    case G::MinMagnitude: return floating<T>(Op::MinMagnitude, args, second);
    case G::MinMagnitudeNumber: return floating<T>(Op::MinMagnitudeNumber, args, second);
    case G::MultiplyAddEstimate: return floating<T>(Op::MultiplyAddEstimate, args, second);
    case G::Clamp: return floating<T>(Op::Clamp, args, second);
    case G::ClampNative: return floating<T>(Op::ClampNative, args, second);
    case G::CopySign: return floating<T>(Op::CopySign, args, second);
    case G::Max: return floating<T>(Op::Max, args, second);
    case G::MaxNative: return floating<T>(Op::MaxNative, args, second);
    case G::MaxNumber: return floating<T>(Op::MaxNumber, args, second);
    case G::Min: return floating<T>(Op::Min, args, second);
    case G::MinNative: return floating<T>(Op::MinNative, args, second);
    case G::MinNumber: return floating<T>(Op::MinNumber, args, second);
    case G::Sign: return floating<T>(Op::Sign, args, second);
    case G::Atan2: return floating<T>(Op::Atan2, args, second);
    case G::Atan2Pi: return floating<T>(Op::Atan2Pi, args, second);
    case G::Ieee754Remainder: return floating<T>(Op::IEEERemainder, args, second);
    case G::BitDecrement: return floating<T>(Op::BitDecrement, args, second);
    case G::BitIncrement: return floating<T>(Op::BitIncrement, args, second);
    case G::ReciprocalEstimate: return floating<T>(Op::ReciprocalEstimate, args, second);
    case G::ReciprocalSqrtEstimate: return floating<T>(Op::ReciprocalSqrtEstimate, args, second);
    case G::FusedMultiplyAdd: return floating<T>(Op::FusedMultiplyAdd, args, second);
    case G::Lerp: return floating<T>(Op::Lerp, args, second);
    case G::ILogB: return floating<T>(Op::ILogB, args, second);
    case G::ScaleB: return floating<T>(Op::ScaleB, args, second);
    case G::Acos: return floating<T>(Op::Acos, args, second);
    case G::AcosPi: return floating<T>(Op::AcosPi, args, second);
    case G::Asin: return floating<T>(Op::Asin, args, second);
    case G::AsinPi: return floating<T>(Op::AsinPi, args, second);
    case G::Atan: return floating<T>(Op::Atan, args, second);
    case G::AtanPi: return floating<T>(Op::AtanPi, args, second);
    case G::Cos: return floating<T>(Op::Cos, args, second);
    case G::CosPi: return floating<T>(Op::CosPi, args, second);
    case G::DegreesToRadians: return floating<T>(Op::DegreesToRadians, args, second);
    case G::RadiansToDegrees: return floating<T>(Op::RadiansToDegrees, args, second);
    case G::Sin: return floating<T>(Op::Sin, args, second);
    case G::SinPi: return floating<T>(Op::SinPi, args, second);
    case G::Tan: return floating<T>(Op::Tan, args, second);
    case G::TanPi: return floating<T>(Op::TanPi, args, second);
    case G::SinCos: return floating<T>(Op::SinCos, args, second);
    case G::SinCosPi: return floating<T>(Op::SinCosPi, args, second);
    case G::Exp: return floating<T>(Op::Exp, args, second);
    case G::Exp2: return floating<T>(Op::Exp2, args, second);
    case G::Exp10: return floating<T>(Op::Exp10, args, second);
    case G::ExpM1: return floating<T>(Op::ExpM1, args, second);
    case G::Exp2M1: return floating<T>(Op::Exp2M1, args, second);
    case G::Exp10M1: return floating<T>(Op::Exp10M1, args, second);
    case G::Acosh: return floating<T>(Op::Acosh, args, second);
    case G::Asinh: return floating<T>(Op::Asinh, args, second);
    case G::Atanh: return floating<T>(Op::Atanh, args, second);
    case G::Cosh: return floating<T>(Op::Cosh, args, second);
    case G::Sinh: return floating<T>(Op::Sinh, args, second);
    case G::Tanh: return floating<T>(Op::Tanh, args, second);
    case G::Log: return floating<T>(Op::Log, args, second);
    case G::Log2: return floating<T>(Op::Log2, args, second);
    case G::Log10: return floating<T>(Op::Log10, args, second);
    case G::LogP1: return floating<T>(Op::LogP1, args, second);
    case G::Log2P1: return floating<T>(Op::Log2P1, args, second);
    case G::Log10P1: return floating<T>(Op::Log10P1, args, second);
    case G::Pow: return floating<T>(Op::Pow, args, second);
    case G::Cbrt: return floating<T>(Op::Cbrt, args, second);
    case G::Sqrt: return floating<T>(Op::Sqrt, args, second);
    case G::Hypot: return floating<T>(Op::Hypot, args, second);
    case G::RootN: return floating<T>(Op::RootN, args, second);
    case G::Ceiling: return floating<T>(Op::Ceiling, args, second);
    case G::Floor: return floating<T>(Op::Floor, args, second);
    case G::Round: return floating<T>(Op::Round, args, second);
    case G::Truncate: return floating<T>(Op::Truncate, args, second);
    case G::RoundMode: return floating<T>(Op::RoundMode, args, second);
    default: throw StorageError{3, "invalid generic floating operation"};
    }
}

Number named_floating(const Call& call, const std::vector<Number>& args, Number& second) {
    using G = generic_number::Op;
    const auto type = static_cast<uint8_t>(call.id >> 24);
    const auto other = static_cast<uint8_t>(call.id >> 8);
    const auto op = static_cast<G>(call.id & 255u);
    if (op == G::ConvertInteger || op == G::ConvertIntegerNative) {
        return generic_conversion(op == G::ConvertInteger ? Op::ConvertInteger : Op::ConvertIntegerNative,
                                  type, other, args.at(0));
    }
    if (op == G::CreateChecked || op == G::CreateSaturating || op == G::CreateTruncating) {
        const auto mode = op == G::CreateChecked ? Op::GenericChecked :
                          op == G::CreateSaturating ? Op::GenericSaturating : Op::GenericTruncating;
        return generic_conversion(mode, other, type, args.at(0));
    }
    if (type == 12) return named_float<float>(op, args, second);
    if (type == 13) return named_float<double>(op, args, second);
    throw StorageError{3, "invalid generic floating type"};
}
