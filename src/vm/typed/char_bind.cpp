#include "vm/typed/char_bind.h"

#include <algorithm>
#include <iterator>

#include "vm/typed/linked_encoding_utf32.inc"

namespace novaclr::vm::typed {
namespace {

struct NumericValue {
    uint32_t point;
    double value;
};

#include "char_data.inc"

// Each key stores the start of a range in the upper bits. The first range
// starts at U+0000. Callers supply either a code unit or a decoded scalar.
uint32_t category(uint32_t point) {
    const auto end = std::upper_bound(std::begin(category_runs), std::end(category_runs),
                                      (point << 5) | 31u);
    return end[-1] & 31u;
}

double numeric(uint32_t point) {
    const auto it = std::lower_bound(std::begin(numeric_values), std::end(numeric_values),
        point, [](const NumericValue& item, uint32_t key) { return item.point < key; });
    return it != std::end(numeric_values) && it->point == point ? it->value : -1.0;
}

template<size_t N>
uint32_t map_case(uint32_t unit, const uint32_t (&table)[N]) {
    const auto it = std::lower_bound(std::begin(table), std::end(table), unit << 16);
    return it != std::end(table) && (*it >> 16) == unit ? (*it & 0xffff) : unit;
}

bool high(uint32_t unit) { return unit >= 0xd800 && unit <= 0xdbff; }
bool low(uint32_t unit) { return unit >= 0xdc00 && unit <= 0xdfff; }

uint32_t combine(uint32_t first, uint32_t second) {
    return 0x10000 + ((first - 0xd800) << 10) + (second - 0xdc00);
}

void check_index(std::u16string_view text, int32_t index) {
    if (index < 0 || static_cast<size_t>(index) >= text.size()) {
        throw CharError{"System.ArgumentOutOfRangeException"};
    }
}

// Classification accepts unpaired surrogates. Only ConvertToUtf32 requires
// both halves and rejects starting at the low half of a valid pair.
uint32_t scalar(std::u16string_view text, size_t index, bool strict) {
    const auto first = text[index];
    if (high(first) && index + 1 < text.size() && low(text[index + 1])) {
        return combine(first, text[index + 1]);
    }
    if (strict && (high(first) || low(first))) throw CharError{"System.ArgumentException"};
    return first;
}

int32_t classify(CharOp op, uint32_t point) {
    const auto cat = category(point);
    switch (op) {
    case CharOp::DecimalDigit: return cat == 8 ? static_cast<int32_t>(numeric(point)) : -1;
    case CharOp::GetUnicodeCategory: return cat;
    case CharOp::IsControl: return cat == 14;
    case CharOp::IsDigit: return cat == 8;
    case CharOp::IsLetter: return cat <= 4;
    case CharOp::IsLetterOrDigit: return cat <= 4 || cat == 8;
    case CharOp::IsLower: return cat == 1;
    case CharOp::IsUpper: return cat == 0;
    case CharOp::IsNumber: return cat >= 8 && cat <= 10;
    case CharOp::IsPunctuation: return cat >= 18 && cat <= 24;
    case CharOp::IsSeparator: return cat >= 11 && cat <= 13;
    case CharOp::IsSymbol: return cat >= 25 && cat <= 28;
    case CharOp::IsWhiteSpace:
        return (point >= 9 && point <= 13) || point == 0x85 || (cat >= 11 && cat <= 13);
    default: throw CharError{"System.InvalidProgramException"};
    }
}

}  // namespace

bool bind_char(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    if (!request.runtime_owner("Char")) return false;
    constexpr Type i32{Kind::I32}, str{Kind::String};
    const auto bind = [&](CharOp op, Type ret, std::initializer_list<Type> params) {
        result = {{ret, params, false}, {}, request.token, Builtin::Char, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    auto shape = request.shape;
    if (name == "TryParse" && shape.end({0, 2, 2, 0x0e, 0x10, 3})) {
        return bind(CharOp::TryParse, i32, {str, {Kind::CharAddress}});
    }
    const auto instance = [&](CharOp op, Type ret, std::initializer_list<Type> params) {
        result = {{ret, params, true}, {Kind::Character}, request.token,
                  Builtin::CharInstance, static_cast<uint32_t>(op)};
        return true;
    };
    // The Char overloads require CoreLib IL. Object overloads remain separate.
    if (name == "CompareTo" && shape.end({0x20, 1, 8, 0x1c})) {
        return instance(CharOp::CompareObject, i32, {{Kind::Object}});
    }
    if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
        return instance(CharOp::EqualsObject, i32, {{Kind::Object}});
    }
    if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return instance(CharOp::Hash, i32, {});
    if (name == "GetTypeCode" && shape.take({0x20, 0, 0x11}) && shape.runtime("TypeCode") &&
        shape.end()) return instance(CharOp::TypeCode, i32, {});
    if (name == "ToString" && shape.end({0x20, 0, 0x0e})) return instance(CharOp::InstanceString, str, {});
    if (name == "ToString") {
        auto provider = shape;
        if (provider.take({0x20, 1, 0x0e, 0x12}) && provider.runtime("IFormatProvider") && provider.end()) {
            return instance(CharOp::InstanceString, str, {{Kind::Null}});
        }
    }
    if (name == "ConvertFromUtf32" && shape.end({0, 1, 0x0e, 8})) {
        return bind(CharOp::ConvertFromUtf32, str, {i32});
    }
    if (name == "ToString" && shape.end({0, 1, 0x0e, 3})) {
        return bind(CharOp::ToString, str, {i32});
    }
    if (name == "Parse" && shape.end({0, 1, 3, 0x0e})) {
        return bind(CharOp::Parse, i32, {str});
    }
    if (name == "ToLower" || name == "ToUpper") {
        // CurrentCulture and InvariantCulture both designate the invariant
        // culture in this host. Do not accept an arbitrary provider here.
        const auto op = name == "ToLower" ? CharOp::ToLowerInvariant : CharOp::ToUpperInvariant;
        if (shape.end({0, 1, 3, 3})) return bind(op, i32, {i32});
        return shape.take({0, 2, 3, 3, 0x12}) && shape.runtime("CultureInfo", "System.Globalization") &&
               shape.end() && bind(op, i32, {i32, {Kind::InvariantCulture}});
    }
    return false;
}

bool bind_constrained_char(const Module& module, uint32_t token, uint32_t constraint,
                           Call& result) {
    const auto rid = token & 0xffffffu;
    const auto type = constraint & 0xffffffu;
    const auto& tables = module.tables;
    if (token >> 24 != 0x0a || !rid || rid > tables.count(10) ||
        constraint >> 24 != 1 || !type || type > tables.count(1) ||
        !runtime_type(module, type, "Char")) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = tables.string(tables.get(10, rid, 1));
    Shape shape(module, tables.blob(tables.get(10, rid, 2)));
    if (name != "GetHashCode" && name != "ToString" && name != "Equals") return false;
    const BindingRequest request{module, token, 0, (type << 3) | 1, name, shape, false, false};
    if (!bind_char(request, result)) return false;
    const auto op = static_cast<CharOp>(result.id);
    return result.builtin == Builtin::CharInstance &&
           (op == CharOp::Hash || op == CharOp::EqualsObject ||
            (op == CharOp::InstanceString && result.signature.parameters.empty()));
}

uint32_t char_case(uint32_t scalar, bool upper) {
    if (scalar <= 0xffff) {
        return upper ? map_case(scalar, uppercase) : map_case(scalar, lowercase);
    }
    for (const auto& range : supplementary_case) {
        const auto source = upper ? range.lower : range.upper;
        if (scalar < source) break;
        if (scalar - source < range.count) {
            return (upper ? range.upper : range.lower) + (scalar - source);
        }
    }
    return scalar;
}

int32_t char_value(CharOp op, int32_t x, int32_t y, int32_t) {
    const uint32_t c = static_cast<uint16_t>(x);
    const uint32_t second = static_cast<uint16_t>(y);
    const bool digit = c >= '0' && c <= '9';
    const bool upper = c >= 'A' && c <= 'Z';
    const bool lower = c >= 'a' && c <= 'z';
    switch (op) {
    case CharOp::IsAsciiLetterOrDigit: return lower || upper || digit;
    case CharOp::ToUpperInvariant: return char_case(c, true);
    case CharOp::ToLowerInvariant: return char_case(c, false);
    case CharOp::IsSurrogate: return high(c) || low(c);
    case CharOp::IsLowSurrogate: return low(c);
    case CharOp::IsHighSurrogate: return high(c);
    case CharOp::IsSurrogatePair: return high(c) && low(second);
    case CharOp::ConvertToUtf32:
        if (!high(c) || !low(second)) throw CharError{"System.ArgumentOutOfRangeException"};
        return combine(c, second);
    default: return classify(op, c);
    }
}

int32_t char_value(CharOp op, std::u16string_view text, int32_t index) {
    if (op == CharOp::Parse) {
        if (text.size() != 1) throw CharError{"System.FormatException"};
        return text[0];
    }
    check_index(text, index);
    const auto at = static_cast<size_t>(index);
    switch (op) {
    case CharOp::IsSurrogate:
    case CharOp::IsHighSurrogate:
    case CharOp::IsLowSurrogate: return char_value(op, text[at]);
    case CharOp::IsSurrogatePair: return at + 1 < text.size() && high(text[at]) && low(text[at + 1]);
    case CharOp::ConvertToUtf32: return scalar(text, at, true);
    default: return classify(op, scalar(text, at, false));
    }
}

double char_numeric(std::u16string_view text, int32_t index) {
    check_index(text, index);
    return numeric(scalar(text, static_cast<size_t>(index), false));
}

std::u16string char_string(CharOp op, int32_t x) {
    if (op == CharOp::ToString) return std::u16string(1, static_cast<char16_t>(x));
    if (op != CharOp::ConvertFromUtf32) throw CharError{"System.InvalidProgramException"};
    const auto point = static_cast<uint32_t>(x);
    if (point > 0x10ffff || high(point) || low(point)) throw CharError{"System.ArgumentOutOfRangeException"};
    if (point < 0x10000) return std::u16string(1, static_cast<char16_t>(point));
    const auto offset = point - 0x10000;
    return {static_cast<char16_t>(0xd800 + (offset >> 10)), static_cast<char16_t>(0xdc00 + (offset & 1023))};
}

}  // namespace novaclr::vm::typed
