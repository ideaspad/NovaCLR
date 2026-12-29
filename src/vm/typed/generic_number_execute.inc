    Value generic_integer_read(generic_number::Op op, const std::vector<Value>& args, Location site) {
        using Op = generic_number::Op;
        const bool big = op == Op::ReadBigEndian || op == Op::TryReadBigEndian;
        const bool attempt = op == Op::TryReadBigEndian || op == Op::TryReadLittleEndian;
        const auto& source = args[0];
        const bool span = source.kind == Kind::ReadOnlyByteSpan;
        const bool indexed = !span && args.size() == 3;
        const bool as_unsigned = args[indexed ? 2 : 1].bits != 0;
        const auto extent = span ? source.count : source.bits ? bytes_.size(source.bits) : 0u;
        const auto start = indexed ? args[1].bits : 0u;
        if (start > extent) site.error(6, "System.ArgumentOutOfRangeException");
        const auto count = extent - start;
        big_values_.spend(count);
        const auto read = [&](uint32_t i) {
            return bytes_.read(source.bits, source.index + start + (big ? count - 1 - i : i));
        };
        const bool negative = !as_unsigned && count && (read(count - 1) & 128u);
        uint32_t bits = 0;
        bool valid = true;
        for (uint32_t i = 0; i < count; ++i) {
            const auto byte = static_cast<uint32_t>(read(i));
            if (i < 4) bits |= byte << (i * 8);
            else if (byte != (negative ? 255u : 0u)) valid = false;
        }
        if (negative && count < 4) bits |= UINT32_MAX << (count * 8);
        valid = valid && (((bits >> 31) != 0) == negative);
        if (attempt) {
            write(args.back(), {valid ? bits : 0u}, site);
            return Value::number(valid);
        }
        if (!valid) big_integer::overflow();
        return {bits};
    }

    Value generic_integer_instance(generic_number::Op op, Value receiver,
                                   const std::vector<Value>& args, Location site) {
        using Op = generic_number::Op;
        const auto input = read(receiver, site);
        if (op == Op::GetByteCount) return Value::number(4);
        if (op == Op::GetShortestBitLength) {
            const auto n = big_integer_input('i', input);
            return {big_integer::signed_length(n) + (n.negative ? 1u : 0u)};
        }
        const bool big = op == Op::WriteBigEndian || op == Op::TryWriteBigEndian;
        const bool attempt = op == Op::TryWriteBigEndian || op == Op::TryWriteLittleEndian;
        return generic_number_write(input.bits, 4, big, attempt, args, site);
    }

    Value generic_float_instance(generic_number::Op op, Value receiver,
                                 const std::vector<Value>& args, Location site) {
        using Op = generic_number::Op;
        const auto input = slot(receiver, site).numeric();
        const bool single = input.kind == Kind::F32;
        const uint32_t exponent_bytes = single ? 1u : 2u;
        const uint32_t significand_bytes = single ? 4u : 8u;
        const uint32_t fraction_width = single ? 23u : 52u;
        const auto hidden = uint64_t{1} << fraction_width;
        const auto biased = static_cast<uint32_t>((input.bits >> fraction_width) & (single ? 255u : 2047u));
        const int32_t exponent = single && biased == 255 ? -128 :
                                 static_cast<int32_t>(biased) - (single ? 127 : 1023);
        const auto significand = (input.bits & (hidden - 1)) | (biased ? hidden : 0);
        if (op == Op::GetExponentByteCount) return {exponent_bytes};
        if (op == Op::GetSignificandByteCount) return {significand_bytes};
        if (op == Op::GetSignificandBitLength) return {fraction_width + 1};
        if (op == Op::GetExponentShortestBitLength) {
            const auto n = big_integer_input('i', Value::number(exponent));
            return {big_integer::signed_length(n) + (n.negative ? 1u : 0u)};
        }
        const bool exp = op == Op::WriteExponentBigEndian || op == Op::WriteExponentLittleEndian ||
                         op == Op::TryWriteExponentBigEndian || op == Op::TryWriteExponentLittleEndian;
        const bool big = op == Op::WriteExponentBigEndian || op == Op::TryWriteExponentBigEndian ||
                         op == Op::WriteSignificandBigEndian || op == Op::TryWriteSignificandBigEndian;
        const bool attempt = op == Op::TryWriteExponentBigEndian || op == Op::TryWriteExponentLittleEndian ||
                             op == Op::TryWriteSignificandBigEndian || op == Op::TryWriteSignificandLittleEndian;
        return generic_number_write(exp ? static_cast<uint32_t>(exponent) : significand,
                                    exp ? exponent_bytes : significand_bytes, big, attempt, args, site);
    }

    Value generic_number_write(uint64_t payload, uint32_t width, bool big, bool attempt,
                               const std::vector<Value>& args, Location site) {
        const auto& dest = args.at(0);
        const bool span = dest.kind == Kind::ByteSpan;
        const auto extent = span ? dest.count : dest.bits ? bytes_.size(dest.bits) : 0u;
        const auto start = !span && args.size() == 2 ? args.at(1).bits : 0u;
        if (start > extent) site.error(6, "System.ArgumentOutOfRangeException");
        const bool fits = extent - start >= width;
        if (fits) {
            for (uint32_t i = 0; i < width; ++i) {
                const uint32_t shift = (big ? width - 1 - i : i) * 8;
                bytes_.write(dest.bits, dest.index + start + i, static_cast<uint8_t>(payload >> shift));
            }
        }
        if (!attempt) {
            if (!fits) site.error(6, "System.ArgumentException");
            return {width};
        }
        write(args.at(1), {fits ? width : 0u}, site);
        return Value::number(fits);
    }

    Value generic_integer_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = generic_number::Op;
        using Scalar = bcl::IntegerOp;
        const auto op = static_cast<Op>(call.id & 255u);
        if (op >= Op::FromChecked && op <= Op::ToTruncating) {
            const auto src = static_cast<uint8_t>(call.id >> 8);
            const auto dst = static_cast<uint8_t>(call.id >> 16);
            // The signed primitives handle incoming signed/IEEE values, and
            // outgoing unsigned values. The opposite side handles the rest.
            const bool supported = op <= Op::FromTruncating ? src != 9 && src != 11 && src != dst :
                                   dst == 9 || dst == 11;
            const bool checked = op == Op::FromChecked || op == Op::ToChecked;
            const bool saturating = op == Op::FromSaturating || op == Op::ToSaturating;
            const auto kind = dst == 12 ? Kind::F32 : dst == 13 ? Kind::F64 : dst >= 10 ? Kind::I64 : Kind::I32;
            Number output{kind, 0};
            if (supported) output = generic_number::convert_hook(checked, saturating, src, dst, args.at(0).numeric());
            const auto address = args.at(1);
            if (address.kind == Kind::ByRef) write(address, Value::from(output), site);
            else {
                if (address.kind != Kind::NativeAddress || !address.frame || address.read_only)
                    site.error(3, "invalid numeric conversion slot");
                slot(address, site) = Value::from(output);
            }
            return Value::number(supported);
        }
        if (call.id >> 24) {
            if (call.signature.instance) return generic_float_instance(op, receiver, args, site);
            std::vector<Number> numbers;
            for (const auto& arg : args) numbers.push_back(arg.numeric());
            Number other{};
            const auto result = named_floating(call, numbers, other);
            if (call.signature.result.kind != Kind::NativePair) return Value::from(result);
            if (native_pairs_.size() >= 65536) site.error(7, "native pair storage limit");
            native_pairs_.push_back({result, other});
            return {static_cast<uint32_t>(native_pairs_.size()), Kind::NativePair};
        }
        if (call.signature.instance) return generic_integer_instance(op, receiver, args, site);
        if (op == Op::CreateChecked || op == Op::CreateSaturating || op == Op::CreateTruncating) {
            const auto code = static_cast<char>(call.id >> 8);
            if (code == 'f' || code == 'd') {
                return Value::from(generic_number::convert_hook(op == Op::CreateChecked, op == Op::CreateSaturating,
                                                                big_integer::primitive_tag(code), 8,
                                                                args.at(0).numeric()));
            }
            const auto n = big_integer_input(code, args.at(0));
            if (big_integer::signed_length(n) >= 32) {
                if (op == Op::CreateChecked) big_integer::overflow();
                if (op == Op::CreateSaturating) return Value::number(n.negative ? INT32_MIN : INT32_MAX);
            }
            return {big_integer::twos(n, 1).front()};
        }
        if (op == Op::Parse || op == Op::TryParse)
            return fixed_parse(args, site, args.at(1).kind == Kind::I32 ? args[1].bits : 7u,
                               op == Op::TryParse, true, 32);
        if (op == Op::ReadBigEndian || op == Op::ReadLittleEndian ||
            op == Op::TryReadBigEndian || op == Op::TryReadLittleEndian)
            return generic_integer_read(op, args, site);
        int32_t input[3]{};
        if (args.size() > 3) site.error(3, "invalid generic numeric argument count");
        for (size_t i = 0; i < args.size(); ++i) input[i] = args[i].integer();
        const auto x = input[0], y = input[1];
        const auto a = static_cast<uint32_t>(x), b = static_cast<uint32_t>(y);
        const auto scalar = [&](Scalar op) {
            int32_t result = 0;
            if (const auto* error = bcl::integer_call(op, input, result)) site.error(6, error);
            return Value::number(result);
        };
        const auto apply = [&](uint32_t op, int32_t left, int32_t right) {
            return Value::number(binary(site.token, site.il, op, left, right));
        };
        switch (op) {
        case Op::DivRem: {
            const auto quotient = apply(0x5b, x, y);
            const auto remainder = apply(0x5d, x, y);
            return make_value_tuple({quotient.integer(), remainder.integer()}, site);
        }
        case Op::Addition: return apply(0x58, x, y);
        case Op::CheckedAddition: return apply(0xd6, x, y);
        case Op::Subtraction: return apply(0x59, x, y);
        case Op::CheckedSubtraction: return apply(0xda, x, y);
        case Op::Multiply: return apply(0x5a, x, y);
        case Op::CheckedMultiply: return apply(0xd8, x, y);
        case Op::Division: case Op::CheckedDivision: return apply(0x5b, x, y);
        case Op::Modulus: return apply(0x5d, x, y);
        case Op::BitwiseAnd: return apply(0x5f, x, y);
        case Op::BitwiseOr: return apply(0x60, x, y);
        case Op::ExclusiveOr: return apply(0x61, x, y);
        case Op::OnesComplement: return Value::number(~x);
        case Op::GreaterThan: return Value::number(x > y);
        case Op::GreaterThanOrEqual: return Value::number(x >= y);
        case Op::LessThan: return Value::number(x < y);
        case Op::LessThanOrEqual: return Value::number(x <= y);
        case Op::Equality: return Value::number(x == y);
        case Op::Inequality: return Value::number(x != y);
        case Op::LeftShift: return apply(0x62, x, y);
        case Op::RightShift: return apply(0x63, x, y);
        case Op::UnsignedRightShift: return apply(0x64, x, y);
        case Op::Increment: return apply(0x58, x, 1);
        case Op::CheckedIncrement: return apply(0xd6, x, 1);
        case Op::Decrement: return apply(0x59, x, 1);
        case Op::CheckedDecrement: return apply(0xda, x, 1);
        case Op::UnaryNegation: return apply(0x59, 0, x);
        case Op::CheckedUnaryNegation: return apply(0xda, 0, x);
        case Op::UnaryPlus: return Value::number(x);
        case Op::Zero: case Op::AdditiveIdentity: return Value::number(0);
        case Op::One: case Op::MultiplicativeIdentity: return Value::number(1);
        case Op::AllBitsSet: case Op::NegativeOne: return Value::number(-1);
        case Op::MinValue: return Value::number(INT32_MIN);
        case Op::MaxValue: return Value::number(INT32_MAX);
        case Op::Radix: return Value::number(2);
        case Op::IsCanonical: case Op::IsRealNumber: case Op::IsInteger:
        case Op::IsFinite: return Value::number(1);
        case Op::IsComplexNumber: case Op::IsImaginaryNumber: case Op::IsInfinity:
        case Op::IsNegativeInfinity: case Op::IsPositiveInfinity: case Op::IsNaN:
        case Op::IsSubnormal: return Value::number(0);
        case Op::IsZero: return Value::number(x == 0);
        case Op::IsNormal: return Value::number(x != 0);
        case Op::IsEvenInteger: return Value::number((a & 1) == 0);
        case Op::IsOddInteger: return Value::number((a & 1) != 0);
        case Op::IsNegative: return Value::number(x < 0);
        case Op::IsPositive: return Value::number(x >= 0);
        case Op::MultiplyAddEstimate:
            return Value::number(bcl::integer_detail::stack_value(a * b + static_cast<uint32_t>(input[2])));
        case Op::MaxMagnitude: case Op::MaxMagnitudeNumber:
        case Op::MinMagnitude: case Op::MinMagnitudeNumber: {
            const auto first = x < 0 ? 0u - a : a;
            const auto second = y < 0 ? 0u - b : b;
            const bool maximum = op == Op::MaxMagnitude || op == Op::MaxMagnitudeNumber;
            const bool greater = first == second ? x > y : first > second;
            return Value::number(greater == maximum ? x : y);
        }
        case Op::Abs: case Op::CopySign: case Op::Clamp: case Op::ClampNative:
        case Op::Min: case Op::MinNumber: case Op::MinNative:
        case Op::Max: case Op::MaxNumber: case Op::MaxNative: case Op::Sign:
            return Value::from(generic_number::integer_order(op, args.at(0).numeric(),
                               args.size() > 1 ? args[1].numeric() : Number{},
                               args.size() > 2 ? args[2].numeric() : Number{}));
        case Op::LeadingZeroCount: return scalar(Scalar::LeadingZeroCount);
        case Op::TrailingZeroCount: return scalar(Scalar::TrailingZeroCount);
        case Op::PopCount: return scalar(Scalar::PopCount);
        case Op::RotateLeft: return scalar(Scalar::RotateLeft);
        case Op::RotateRight: return scalar(Scalar::RotateRight);
        case Op::Log2: return scalar(Scalar::Log2);
        case Op::IsPow2: return scalar(Scalar::IsPow2);
        default: break;
        }
        site.error(3, "invalid generic integer operation");
    }
