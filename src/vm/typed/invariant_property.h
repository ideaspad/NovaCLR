#ifndef NOVACLR_VM_TYPED_INVARIANT_PROPERTY_H
#define NOVACLR_VM_TYPED_INVARIANT_PROPERTY_H

#include "vm/typed/strings.h"

namespace novaclr::vm::typed {

// Each mutable property has a unique operation even when several share the
// same initial value. Integer ranges apply to setters only.
struct InvariantProperty {
    std::string_view name;
    StringOp op;
    const char16_t* text;
    uint32_t initial = 0;
    uint32_t maximum = 0;
    bool nonempty = false;
};
inline constexpr InvariantProperty number_properties[] = {
    {"CurrencyDecimalDigits", StringOp::CurrencyDecimalDigits, nullptr, 2, 99},
    {"NumberDecimalDigits", StringOp::NumberDecimalDigits, nullptr, 2, 99},
    {"PercentDecimalDigits", StringOp::PercentDecimalDigits, nullptr, 2, 99},
    {"CurrencyPositivePattern", StringOp::CurrencyPositive, nullptr, 0, 3},
    {"CurrencyNegativePattern", StringOp::CurrencyNegative, nullptr, 0, 16},
    {"PercentPositivePattern", StringOp::PercentPositive, nullptr, 0, 3},
    {"PercentNegativePattern", StringOp::PercentNegative, nullptr, 0, 11},
    {"NumberNegativePattern", StringOp::NumberNegative, nullptr, 1, 4},
    {"DigitSubstitution", StringOp::DigitShape, nullptr, 1, 2},
    {"CurrencyDecimalSeparator", StringOp::CurrencyDecimalSeparator, u".", 0, 0, true},
    {"NumberDecimalSeparator", StringOp::DecimalSeparator, u".", 0, 0, true},
    {"PercentDecimalSeparator", StringOp::PercentDecimalSeparator, u".", 0, 0, true},
    {"CurrencyGroupSeparator", StringOp::CurrencyGroupSeparator, u","},
    {"NumberGroupSeparator", StringOp::GroupSeparator, u","},
    {"PercentGroupSeparator", StringOp::PercentGroupSeparator, u","},
    {"CurrencySymbol", StringOp::CurrencySymbol, u"\u00a4"},
    {"PercentSymbol", StringOp::PercentSymbol, u"%"},
    {"PerMilleSymbol", StringOp::PerMilleSymbol, u"\u2030"},
    {"NegativeSign", StringOp::NegativeSign, u"-"},
    {"PositiveSign", StringOp::PositiveSign, u"+"},
    {"NaNSymbol", StringOp::NaNSymbol, u"NaN"},
    {"NegativeInfinitySymbol", StringOp::NegativeInfinity, u"-Infinity"},
    {"PositiveInfinitySymbol", StringOp::PositiveInfinity, u"Infinity"}
};
inline constexpr InvariantProperty text_separator{"ListSeparator", StringOp::ListSeparator, u","};
inline const InvariantProperty* invariant_property(StringOp op) {
    if (op == StringOp::ListSeparator) return &text_separator;
    for (const auto& property : number_properties) if (property.op == op) return &property;
    return nullptr;
}
}  // namespace novaclr::vm::typed
#endif
