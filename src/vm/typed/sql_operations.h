#ifndef NOVACLR_VM_TYPED_SQL_OPERATIONS_H
#define NOVACLR_VM_TYPED_SQL_OPERATIONS_H

#include "vm/typed/nfloat.h"
#include "vm/typed/interpolated.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/sql_instance.h"
#include "vm/typed/strings.h"

namespace novaclr::vm::typed::sql {

struct Cell {
    Number value{Kind::SqlScalar, 0};
    bool present = false;
};

inline Cell scalar(uint64_t bits) { return {{Kind::SqlScalar, bits}, true}; }
inline Cell integer(uint32_t bits) { return {{Kind::I32, bits}, true}; }

inline Cell constant(const Call& call) {
    if (call.signature.result.kind == Kind::I32) return integer(call.id);
    const auto field_id = static_cast<FieldId>(call.id);
    if (field_id == FieldId::Null) return {};
    if (field_id == FieldId::Zero) return scalar(0);
    if (field_id == FieldId::One) return scalar(1);
    const bool high = field_id == FieldId::Maximum;
    switch (call.signature.result.token) {
    case Byte: return scalar(high ? 255 : 0);
    case Short: return scalar(normalize(Short, high ? 0x7fffu : 0x8000u));
    case Int: return scalar(normalize(Int, high ? 0x7fffffffu : 0x80000000u));
    case money: case Long: return scalar(high ? 0x7fffffffffffffffULL : 0x8000000000000000ULL);
    case Single: return scalar(high ? 0x7f7fffffu : 0xff7fffffu);
    case Double: return scalar(high ? 0x7fefffffffffffffULL : 0xffefffffffffffffULL);
    default: throw StorageError{3, "invalid SQL scalar field"};
    }
}

inline Cell parse(uint32_t code, uint32_t id, const StringPool& strings) {
    if (!id) throw StorageError{6, "System.ArgumentNullException"};
    const std::u16string_view input = strings.text(id);
    if (input == u"Null") return {};
    if (code == Boolean) {
        const auto first = input.find_first_not_of(u" \t\f\v\r\n");
        if (first == std::u16string_view::npos) throw StorageError{6, "System.IndexOutOfRangeException"};
        const auto unit = input[first];
        if (unit == u'+' || unit == u'-' || (unit >= u'0' && unit <= u'9'))
            return scalar(scalar_parse(input, 7, Int).bits != 0);
    }
    const auto value = scalar_parse(input, code >= Single ? 231u : 7u, static_cast<uint8_t>(code));
    return code >= Single ? Cell{finite_result(value), true} : scalar(normalize(code, value.bits));
}

inline Cell value_of(uint32_t code, Cell input) {
    if (!input.present) throw StorageError{6, "System.Data.SqlTypes.SqlNullValueException"};
    const auto kind = native_type(code).kind;
    const auto bits = input.value.bits;
    return {{kind, kind == Kind::I32 ? static_cast<uint32_t>(bits) : bits}, true};
}

// Instance equality orders two nulls together. SQL operator equality, unlike
// instance equality, propagates null to its SqlBoolean result.
inline int compare(uint32_t code, Cell a, Cell b) {
    if (!a.present || !b.present) return int(a.present) - int(b.present);
    const auto key = [&](uint64_t bits) {
        if (code == Single || code == Double) return order({native_type(code).kind, bits});
        return bits ^ (uint64_t{1} << 63);
    };
    const auto left = key(a.value.bits), right = key(b.value.bits);
    return (left > right) - (left < right);
}

inline Cell instance(const Call& call, Cell self, Cell input) {
    const auto code = call.owner.token;
    const auto a = self.value.bits;
    switch (static_cast<Member>(call.id)) {
    case Member::Constructor:
        if (code == Single && input.value.kind == Kind::F64)
            return {finite_result(numeric_unary(0x6b, input.value)), true};
        if (code >= Single) return {finite_result(input.value), true};
        return scalar(normalize(code, input.value.bits));
    case Member::IsNull: return integer(!self.present);
    case Member::IsTrue: return integer(self.present && a != 0);
    case Member::IsFalse: return integer(self.present && a == 0);
    case Member::Value: return value_of(code, self);
    case Member::Compare: return integer(static_cast<uint32_t>(compare(code, self, input)));
    case Member::Equals: return integer(compare(code, self, input) == 0);
    case Member::ToScalar: {
        if (!self.present) return {};
        const auto target = call.signature.result.token;
        if (code >= Single || target >= Single) return {floating(Op::Convert, code, target, a, 0), true};
        return scalar(checked(target, a));
    }
    default: throw StorageError{3, "invalid SQL scalar instance operation"};
    }
}

#include "vm/typed/sql_money.inc"
#include "vm/typed/sql_text.inc"

inline Cell evaluate(const Call& call, Cell self, const Cell* args, StringPool& strings,
                     DecimalValues& decimals) {
    if (call.id == static_cast<uint32_t>(Member::Format)) {
        if (!self.present) return {{Kind::String, strings.create(u"Null")}, true};
        const auto value = call.owner == text_type ? self :
            sql_text::format(self, call.owner.token, strings, decimals);
        return {{Kind::String, sql_text::id(value)}, true};
    }
    if (call.owner == text_type || call.signature.result == text_type ||
        call.id == static_cast<uint32_t>(Member::OptionMap) ||
        (!call.signature.parameters.empty() && call.signature.parameters.front() == text_type))
        return sql_text::evaluate(call, self, args, strings, decimals);
    if (call.owner == money_type || call.signature.result == money_type ||
        (!call.signature.parameters.empty() && call.signature.parameters.front() == money_type))
        return currency::evaluate(call, self, args, strings, decimals);
    if (call.signature.instance) return instance(call, self, args[0]);
    const auto a = args[0], b = args[1];
    if (call.id == static_cast<uint32_t>(Member::Parse))
        return parse(call.signature.result.token, static_cast<uint32_t>(a.value.bits), strings);
    const auto op = static_cast<Op>(call.id);
    const auto source = call.signature.parameters.front().token;
    if (op == Op::To) return value_of(source, a);
    if (!a.present || (call.signature.parameters.size() == 2 && !b.present)) {
        if (source == Boolean) {
            if (op == Op::True || op == Op::False) return integer(0);
            const auto other = a.present ? a : b;
            if (other.present && ((op == Op::And && !other.value.bits) ||
                                  (op == Op::Or && other.value.bits))) return other;
        }
        return {};
    }
    return {run(call, a.value.bits, b.value.bits), true};
}

}  // namespace novaclr::vm::typed::sql
#endif
