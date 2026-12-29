// SqlMoney stores a signed count of ten-thousandths. Use unsigned magnitudes
// throughout so the MinValue bit pattern and all intermediates are defined.
namespace currency {

constexpr uint64_t sign = uint64_t{1} << 63;
constexpr uint64_t scale = 10000;
[[noreturn]] inline void overflow() { throw StorageError{6, "System.OverflowException"}; }
inline uint64_t magnitude(uint64_t bits) { return bits & sign ? 0 - bits : bits; }
inline uint64_t finish(uint64_t units, bool negative) {
    if (units > (negative ? sign : sign - 1)) overflow();
    return negative ? 0 - units : units;
}

inline Number decimal(DecimalValues& decimals, uint64_t bits) {
    const auto value = magnitude(bits);
    return decimals.from_parts(static_cast<uint32_t>(value), static_cast<uint32_t>(value >> 32),
                               0, (bits & sign) != 0, 4);
}

inline uint64_t from_decimal(DecimalValues& decimals, uint64_t id) {
    auto words = decimals.get(id);
    auto places = (words[3] >> 16) & 255u;
    const bool negative = (words[3] >> 31) != 0;
    uint64_t digit = 0;
    // Divide all 96 bits before checking the reduced integer against Int64.
    while (places > 4) {
        digit = 0;
        for (size_t i = 3; i-- > 0;) {
            const auto n = (digit << 32) | words[i];
            words[i] = static_cast<uint32_t>(n / 10);
            digit = n % 10;
        }
        --places;
    }
    if (words[2] || (words[1] > 0x80000000u)) overflow();
    auto value = (uint64_t{words[1]} << 32) | words[0];
    if (digit >= 5) ++value;
    while (places++ < 4) {
        if (value > sign / 10) overflow();
        value *= 10;
    }
    return finish(value, negative);
}

inline uint64_t from_integer(uint64_t bits) {
    if (magnitude(bits) > sign / scale) overflow();
    return bits * scale;
}

inline uint64_t from_input(DecimalValues& decimals, Number input, uint32_t code) {
    if (input.kind == Kind::Decimal) return from_decimal(decimals, input.bits);
    if (input.kind == Kind::I32) return from_integer(normalize(Int, input.bits));
    if (input.kind == Kind::F64 || code == Single || code == Double) {
        const Number value = code == Single ? numeric_unary(0x6c, {Kind::F32, input.bits}) :
                                              Number{Kind::F64, input.bits};
        return from_decimal(decimals, decimals.from_floating(value).bits);
    }
    return from_integer(input.bits);
}

inline Cell convert(DecimalValues& decimals, uint64_t bits, Type target) {
    const auto code = target.token;
    if (target.kind == Kind::Decimal) return {decimal(decimals, bits), true};
    if (code == Boolean) return scalar(bits != 0);
    if (target.kind == Kind::F64 || code == Double || code == Single) {
        const auto id = decimal(decimals, bits);
        const Number value = decimals.to_floating(static_cast<uint32_t>(id.bits), false);
        if (target.kind == Kind::F64) return {value, true};
        return scalar(code == Single ? numeric_unary(0x6b, value).bits : value.bits);
    }
    // .NET 10 uses signed remainder >= 5 after truncating to tenths.
    // Negative fractions therefore truncate towards zero, even at -0.5.
    const auto rounded = bits & sign ? 0 - magnitude(bits) / scale : (bits + scale / 2) / scale;
    if (target.kind == Kind::I64) return {{Kind::I64, rounded}, true};
    if (target.kind == Kind::I32) return integer(static_cast<uint32_t>(checked(Int, rounded)));
    return scalar(checked(code, rounded));
}

inline uint64_t multiply(uint64_t left, uint64_t right) {
    const auto a = magnitude(left), b = magnitude(right);
    // (a*b)/scale = floor(a/scale)*b + (a%scale)*floor(b/scale)
    //               + (a%scale)*(b%scale)/scale.
    if (b && a / scale > sign / b) overflow();
    const auto high = a / scale * b;
    const auto low = (a % scale) * (b / scale) + ((a % scale) * (b % scale) + scale / 2) / scale;
    if (low > sign - high) overflow();
    return finish(high + low, ((left ^ right) & sign) != 0);
}

inline uint64_t divide(uint64_t left, uint64_t right) {
    const auto a = magnitude(left), b = magnitude(right);
    if (!b) throw StorageError{6, "System.DivideByZeroException"};
    if (a / b > sign / scale) overflow();
    auto quotient = a / b, remainder = a % b;
    for (unsigned digit = 0; digit < 4; ++digit) {
        quotient *= 10;
        const auto carry = remainder;
        remainder = 0;
        // Two operands are each less than b <= 2^63.
        for (unsigned n = 0; n < 10; ++n) {
            remainder += carry;
            if (remainder >= b) {
                remainder -= b;
                ++quotient;
            }
        }
    }
    if (remainder * 2 >= b) ++quotient;
    return finish(quotient, ((left ^ right) & sign) != 0);
}

inline Cell evaluate(const Call& call, Cell self, const Cell* args,
                     const StringPool& strings, DecimalValues& decimals) {
    const auto target = call.signature.result;
    const auto source = call.signature.parameters.empty() ? 0 : call.signature.parameters.front().token;
    const auto member = static_cast<Member>(call.id);
    const auto x = args[0], y = args[1];
    const auto a = x.value.bits, b = y.value.bits;
    if (member == Member::Parse) {
        if (!a) throw StorageError{6, "System.ArgumentNullException"};
        const auto& text = strings.text(static_cast<uint32_t>(a));
        if (text == u"Null") return {};
        return scalar(from_decimal(decimals, decimals.parse(text, 383).bits));
    }
    if (member == Member::FromTdsValue) return scalar(a);
    if (member == Member::ToScalar && target == money_type)
        return self.present ? scalar(from_input(decimals, self.value, call.owner.token)) : Cell{};
    if (member == Member::Constructor || member == Member::ToMoney)
        return x.present ? scalar(from_input(decimals, x.value, source)) : Cell{};
    if (member == Member::FromMoney || member == Member::MoneyConvert || member == Member::Value ||
        member == Member::ToScalar || member == Member::TdsValue) {
        const auto value = call.signature.instance ? self : x;
        if (!value.present) {
            if (target.kind == Kind::SqlScalar) return {};
            throw StorageError{6, "System.Data.SqlTypes.SqlNullValueException"};
        }
        if (member == Member::TdsValue) return {{Kind::I64, value.value.bits}, true};
        return convert(decimals, value.value.bits, target);
    }
    if (call.signature.instance) return instance(call, self, x);
    if (!x.present || (call.signature.parameters.size() == 2 && !y.present)) return {};
    const auto op = static_cast<Op>(call.id);
    switch (op) {
    case Op::Negate:
        // The runtime tests against MinValue expressed in *whole* units,
        // not ticks. Negating the raw TDS minimum wraps in unchecked arithmetic.
        if (a == 0 - sign / scale) overflow();
        return scalar(0 - a);
    case Op::Add: case Op::Sub:
        return scalar(numeric_binary(op == Op::Add ? 0xd6 : 0xda, {Kind::I64, a}, {Kind::I64, b}).bits);
    case Op::Mul: return scalar(multiply(a, b));
    case Op::Div: return scalar(divide(a, b));
    case Op::Equal: return scalar(a == b);
    case Op::Unequal: return scalar(a != b);
    case Op::Less: return scalar((a ^ sign) < (b ^ sign));
    case Op::Greater: return scalar((a ^ sign) > (b ^ sign));
    case Op::LessEqual: return scalar((a ^ sign) <= (b ^ sign));
    case Op::GreaterEqual: return scalar((a ^ sign) >= (b ^ sign));
    default: throw StorageError{3, "invalid SqlMoney operation"};
    }
}
}  // namespace currency
