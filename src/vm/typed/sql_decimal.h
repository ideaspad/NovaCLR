#ifndef NOVACLR_VM_TYPED_SQL_DECIMAL_H
#define NOVACLR_VM_TYPED_SQL_DECIMAL_H

#include "vm/typed/binary.h"
#include "vm/typed/sql_digits.h"
#include "vm/typed/sql_operations.h"

#include <cmath>
#include <cstring>

namespace novaclr::vm::typed::sql::fixed {

[[noreturn]] inline void format_error() { throw StorageError{6, "System.FormatException"}; }
[[noreturn]] inline void truncate_error() { throw StorageError{6, "System.Data.SqlTypes.SqlTruncateException"}; }
[[noreturn]] inline void invalid_type() { throw StorageError{6, "System.Data.SqlTypes.SqlTypeException"}; }

struct Value {
    Magnitude number;
    int precision = 1;
    int scale = 0;
    bool negative = false;

    int size() const { return static_cast<int>(number.used); }
    int whole() const { return precision - scale; }
    void infer_precision() { precision = std::max(1, std::max(size(), scale)); }
    void check() {
        if (scale < 0 || scale > 38 || precision < 1 || precision > 38 || scale > precision || size() > 38)
            overflow();
        if (number.zero()) negative = false;
    }
    void resize(int target, bool round = true) {
        if (target < 0) truncate_error();
        if (target > 38) overflow();
        if (target < scale) number.discard(static_cast<size_t>(scale - target), round);
        else number.shift(static_cast<size_t>(target - scale));
        precision = std::clamp(precision + target - scale, 1, 38);
        scale = target;
        check();
    }
    void round_to(int position, bool round) {
        if (position >= scale) return;
        position = std::max(position, -38);
        const auto places = static_cast<size_t>(scale - position);
        number.discard(places, round);
        number.shift(places);
        check();
    }
    void integral(bool ceiling) {
        if (!scale) return;
        bool fraction = false;
        for (int i = 0; i < scale; ++i) if (number.digits[i]) fraction = true;
        number.discard(static_cast<size_t>(scale), false);
        if (fraction && negative != ceiling) number.accumulate(1, 1);
        scale = 0;
        check();
    }
    std::u16string text() const {
        std::u16string result;
        if (negative) result.push_back(u'-');
        for (int i = std::max(size(), scale + 1); i-- > 0;) {
            if (scale && i == scale - 1) result.push_back(u'.');
            result.push_back(static_cast<char16_t>(u'0' + number.digits[i]));
        }
        return result;
    }
    double as_double() const {
        double result = 0;
        const auto words = number.words();
        for (size_t i = 4; i-- > 0;) result = result * 4294967296.0 + words[i];
        result /= std::pow(10.0, scale);
        return negative ? -result : result;
    }
    Number as_decimal(DecimalValues& decimals) const {
        const auto words = number.words();
        if (words[3] || scale > 28) overflow();
        return decimals.from_parts(words[0], words[1], words[2], negative, static_cast<uint8_t>(scale));
    }
};

inline Value parse_digits(std::u16string_view text) {
    if (text.size() > 1048576) throw StorageError{7, "SQL decimal input limit"};
    while (!text.empty() && text.front() == u' ') text.remove_prefix(1);
    while (!text.empty() && text.back() == u' ') text.remove_suffix(1);
    Value result;
    if (!text.empty() && (text.front() == u'-' || text.front() == u'+')) {
        result.negative = text.front() == u'-';
        text.remove_prefix(1);
    }
    // The input window admits 38 digits plus the point. A 39-digit
    // integer still reaches numeric overflow, longer strings fail syntax.
    const auto first = text.find_first_not_of(u'0');
    if (first != std::u16string_view::npos && text.size() - first > 39) format_error();
    bool point = false, any = false;
    for (const auto ch : text) {
        if (ch == u'.' && !point) { point = true; continue; }
        if (ch < u'0' || ch > u'9') format_error();
        any = true;
        if (point) ++result.scale;
        if (result.scale > 38 || (point && result.size() == 38)) format_error();
        result.number.accumulate(10, ch - u'0');
        if (result.size() > 38) overflow();
    }
    if (!any) format_error();
    if (point && result.number.zero() && !result.scale) result.scale = 1;
    result.infer_precision();
    result.check();
    return result;
}

inline Value from_words(const std::array<uint32_t, 4>& words, int scale, bool negative) {
    Value result;
    for (size_t i = 4; i-- > 0;) result.number.accumulate(uint64_t{1} << 32, words[i]);
    result.scale = scale;
    result.negative = negative;
    result.infer_precision();
    result.check();
    return result;
}

inline Value from_integer(uint64_t bits, int scale = 0) {
    Value result;
    result.number.accumulate(1, currency::magnitude(bits));
    result.negative = (bits & currency::sign) != 0;
    result.scale = scale;
    result.infer_precision();
    return result;
}

inline Value from_double(double value) {
    if (std::isnan(value)) value = 0;
    if (std::abs(value) >= 1e38) overflow();
    double whole = 0;
    double fraction = std::modf(std::abs(value), &whole);
    std::array<uint32_t, 4> words{};
    for (auto& word : words) {
        word = static_cast<uint32_t>(std::fmod(whole, 4294967296.0));
        whole = std::floor(whole / 4294967296.0);
    }
    auto result = from_words(words, 0, value < 0);
    result.negative = value < 0;
    // The floating constructor reserves 17 significant digits, taking up
    // to nine fractional digits per step from the binary remainder.
    if (result.size() >= 17) {
        result.round_to(17 - result.size(), true);
        result.infer_precision();
    } else {
        result.scale = 17 - result.size();
        result.precision = 17;
        for (int places = result.scale; places > 0; places -= 9) {
            const auto factor = static_cast<uint32_t>(std::pow(10.0, std::min(9, places)));
            double part = 0;
            fraction = std::modf(fraction * factor, &part);
            result.number.accumulate(factor, static_cast<uint32_t>(part));
        }
        if (fraction >= 0.5) result.number.accumulate(1, 1);
    }
    result.check();
    return result;
}

inline int compare(Value a, Value b) {
    if (a.negative != b.negative) return a.negative ? -1 : 1;
    const auto common = std::max(a.scale, b.scale);
    a.number.shift(common - a.scale);
    b.number.shift(common - b.scale);
    return a.number.compare(b.number) * (a.negative ? -1 : 1);
}

inline Value add(Value a, Value b, bool subtract) {
    const int integral = std::max(a.whole(), b.whole());
    const int scale = std::min(std::max(a.scale, b.scale), 38 - integral);
    a.resize(scale);
    b.resize(scale);
    if (subtract) b.negative = !b.negative;
    if (a.negative == b.negative) a.number.add(b.number);
    else {
        if (a.number.compare(b.number) < 0) std::swap(a, b);
        a.number.subtract(b.number);
    }
    a.precision = std::min(38, integral + scale + 1);
    a.check();
    return a;
}

inline Value multiply(const Value& a, const Value& b) {
    Value product;
    product.number = a.number.product(b.number);
    product.negative = a.negative != b.negative;
    const auto integral = a.whole() + b.whole() + 1;
    const auto raw_scale = a.scale + b.scale;
    product.precision = std::min(38, a.precision + b.precision + 1);
    product.scale = std::min(raw_scale, std::max(6, 38 - integral));
    product.number.discard(raw_scale - product.scale, true);
    product.check();
    return product;
}

inline Value divide(Value a, const Value& b) {
    if (b.number.zero()) throw StorageError{6, "System.DivideByZeroException"};
    const auto integral = a.whole() + b.scale;
    const auto scale = std::max(6, std::min(38 - integral, a.scale + b.precision + 1));
    // The framework expands the dividend as a SqlDecimal before dividing.
    // Expansion can overflow even if the unscaled quotient would fit.
    a.resize(b.scale + scale);
    a.number = a.number.divide(b.number);
    a.scale = scale;
    a.precision = std::min(38, integral + scale);
    a.negative = a.negative != b.negative;
    a.check();
    return a;
}

inline uint32_t low(Cell c) { return static_cast<uint32_t>(c.value.bits); }

inline int32_t signed_word(uint32_t bits) {
    int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

inline double floating_value(Cell c) {
    const uint64_t bits = c.value.kind == Kind::F32 ? numeric_unary(0x6c, c.value).bits : c.value.bits;
    double result;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

inline Cell to_scalar(Value value, uint32_t target, StringPool& strings, DecimalValues& decimals) {
    if (target == Boolean) return scalar(!value.number.zero());
    if (target == text_code) return sql_text::make(strings.create(value.text()));
    if (target == money) return scalar(currency::from_decimal(decimals, value.as_decimal(decimals).bits));
    if (target == Double || target == Single) {
        const auto d = value.as_double();
        uint64_t bits;
        std::memcpy(&bits, &d, sizeof(bits));
        return scalar(target == Single ? numeric_unary(0x6b, {Kind::F64, bits}).bits : bits);
    }
    value.resize(0, target != Long);
    return scalar(checked(target, currency::finish(value.number.to_uint64(), value.negative)));
}

inline Value from_scalar(Cell source, uint32_t code, DecimalValues& decimals) {
    const auto bits = source.value.bits;
    if (source.value.kind == Kind::Decimal) {
        auto words = decimals.get(bits);
        const auto flags = words[3];
        words[3] = 0;
        return from_words(words, static_cast<int>((flags >> 16) & 255), (flags >> 31) != 0);
    }
    if (code == Single || code == Double || source.value.kind == Kind::F64) {
        if (code == Single) source.value.kind = Kind::F32;
        return from_double(floating_value(source));
    }
    if (source.value.kind == Kind::I32) return from_integer(normalize(Int, bits));
    return from_integer(bits, code == money ? 4 : 0);
}

inline Value from_data(const Cell* args, size_t count, Storage& storage) {
    const auto precision = low(args[0]), scale = low(args[1]);
    if (!precision || precision > 38 || scale > precision) invalid_type();
    std::array<uint32_t, 4> words{};
    if (count == 4) {
        const auto id = low(args[3]);
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        if (storage.length(id) != 4) throw StorageError{6, "System.ArgumentException"};
        for (int32_t i = 0; i != 4; ++i) words[i] = static_cast<uint32_t>(storage.element(id, i));
    } else {
        for (size_t i = 0; i != 4; ++i) words[i] = low(args[3 + i]);
    }
    auto result = from_words(words, static_cast<int>(scale), !low(args[2]));
    if (result.number.used > precision) overflow();
    result.precision = static_cast<int>(precision);
    return result;
}

inline bool handles(const Call& call) {
    return call.owner == fixed_type || call.signature.result == fixed_type ||
           (!call.signature.parameters.empty() && call.signature.parameters.front() == fixed_type);
}

class Store {
    std::vector<Value> values_;
    Cell extremes_[2]{};

    Cell save(Value value) {
        value.check();
        if (values_.size() >= 8192) throw StorageError{7, "SQL decimal store limit"};
        values_.push_back(value);
        return scalar(values_.size());
    }

    Value get(Cell input) const {
        if (!input.present) throw StorageError{6, "System.Data.SqlTypes.SqlNullValueException"};
        const auto index = input.value.bits;
        if (!index || index > values_.size()) throw StorageError{3, "invalid SQL decimal handle"};
        return values_[static_cast<size_t>(index) - 1];
    }

    Cell parse(Cell input, StringPool& strings) {
        if (!low(input)) throw StorageError{6, "System.ArgumentNullException"};
        const auto& text = strings.text(low(input));
        if (text == u"Null") return {};
        return save(parse_digits(text));
    }

public:
    Cell constant(const Call& call) {
        if (call.signature.result != fixed_type) return sql::constant(call);
        const auto id = static_cast<FieldId>(call.id);
        if (id == FieldId::Null) return {};
        const bool negative = id == FieldId::Minimum;
        auto& cached = extremes_[negative ? 1 : 0];
        if (!cached.present) {
            auto maximum = parse_digits(u"99999999999999999999999999999999999999");
            maximum.negative = negative;
            cached = save(maximum);
        }
        return cached;
    }

    Cell evaluate(const Call& call, Cell self, const Cell* args, StringPool& strings,
                  DecimalValues& decimals, Storage& storage, Bytes& bytes) {
        const bool instance = call.signature.instance;
        const auto count = call.signature.parameters.size();
        const auto a = instance ? self : args[0], b = instance ? args[0] : args[1];
        const auto member = static_cast<Member>(call.id);
        const auto operation = static_cast<FixedOp>(call.id);
        if (member == Member::Constructor) {
            if (count >= 4) return save(from_data(args, count, storage));
            return save(from_scalar(args[0], 0, decimals));
        }
        if (member == Member::Parse) return parse(a, strings);
        if (member == Member::Format) {
            const auto id = a.present ? strings.create(get(a).text()) : strings.create(u"Null");
            return {{Kind::String, id}, true};
        }
        if (member == Member::IsNull) return integer(!a.present);
        if (member == Member::Compare || member == Member::Equals) {
            const auto diff = a.present && b.present ? compare(get(a), get(b)) : int(a.present) - int(b.present);
            return integer(member == Member::Compare ? static_cast<uint32_t>(diff) : diff == 0);
        }
        if (!a.present && call.signature.result.kind == Kind::SqlScalar) return {};
        if (operation == FixedOp::FromScalar) {
            const auto source = instance ? call.owner.token : call.signature.parameters.front().token;
            if (source == text_code) return parse(a, strings);
            return save(from_scalar(a, source, decimals));
        }
        auto value = get(a);
        switch (operation) {
        case FixedOp::FromScalar: break;
        case FixedOp::ToScalar: return to_scalar(value, call.signature.result.token, strings, decimals);
        case FixedOp::Precision: return integer(static_cast<uint32_t>(value.precision));
        case FixedOp::Scale: return integer(static_cast<uint32_t>(value.scale));
        case FixedOp::Positive: return integer(!value.negative);
        case FixedOp::Value: return {value.as_decimal(decimals), true};
        case FixedOp::DoubleValue: return {{Kind::F64, to_scalar(value, Double, strings, decimals).value.bits}, true};
        case FixedOp::Words: {
            const auto words = value.number.words();
            const auto id = storage.array(4);
            for (int32_t i = 0; i != 4; ++i) storage.set_element(id, i, signed_word(words[i]));
            return {{Kind::Array, id}, true};
        }
        case FixedOp::Bytes: {
            const auto words = value.number.words();
            const auto id = bytes.create(16);
            for (uint32_t i = 0; i != 16; ++i)
                bytes.write(id, i, static_cast<uint8_t>(words[i / 4] >> ((i % 4) * 8)));
            return {{Kind::ByteArray, id}, true};
        }
        case FixedOp::Abs: value.negative = false; return save(value);
        case FixedOp::Sign: return scalar(value.negative ? UINT64_MAX : !value.number.zero());
        case FixedOp::Round: case FixedOp::Truncate:
            value.round_to(signed_word(low(b)), operation == FixedOp::Round);
            return save(value);
        case FixedOp::Ceiling: case FixedOp::Floor:
            value.integral(operation == FixedOp::Ceiling);
            return save(value);
        case FixedOp::Adjust: {
            const auto adjustment = signed_word(low(b));
            if (adjustment > 38) overflow();
            value.resize(value.scale + adjustment, low(args[2]) != 0);
            return save(value);
        }
        case FixedOp::Convert: {
            const auto precision = low(b), scale = low(args[2]);
            if (!precision || precision > 38 || scale > precision) invalid_type();
            value.resize(static_cast<int>(scale));
            if (value.number.used > precision) truncate_error();
            value.precision = static_cast<int>(precision);
            return save(value);
        }
        case FixedOp::Power: {
            auto result = from_double(std::pow(value.as_double(), floating_value(b)));
            result.resize(value.scale);
            result.precision = 38;
            return save(result);
        }
        }
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Negate) { value.negative = !value.negative; return save(value); }
        if (!b.present) return {};
        const auto right = get(b);
        switch (op) {
        case Op::Equal: return scalar(compare(value, right) == 0);
        case Op::Unequal: return scalar(compare(value, right) != 0);
        case Op::Less: return scalar(compare(value, right) < 0);
        case Op::Greater: return scalar(compare(value, right) > 0);
        case Op::LessEqual: return scalar(compare(value, right) <= 0);
        case Op::GreaterEqual: return scalar(compare(value, right) >= 0);
        case Op::Add: case Op::Sub: return save(add(value, right, op == Op::Sub));
        case Op::Mul: return save(multiply(value, right));
        case Op::Div: return save(divide(value, right));
        default: throw StorageError{3, "invalid SQL decimal operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::sql::fixed
#endif
