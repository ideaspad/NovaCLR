#ifndef NOVACLR_VM_TYPED_DECIMAL_VALUE_H
#define NOVACLR_VM_TYPED_DECIMAL_VALUE_H

#include "vm/typed/numbers.h"

#include <array>
#include <string>
#include <string_view>

namespace novaclr::vm::typed {

class StringPool;
struct BindingRequest;
bool bind_decimal(const BindingRequest& request, Call& result);
bool bind_decimal_field(const Module& module, uint32_t token, Call& result);
bool bind_constrained_decimal(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool decimal_constructor(const Call& call) noexcept;
bool decimal_wide_cast(const Call& call) noexcept;
struct WideInteger { uint64_t low, high; };
bool decimal_wide_operation(const Call& call) noexcept;
WideInteger wide_operation(const Call& call, const std::array<WideInteger, 3>& args);
bool decimal_parse(const Call& call) noexcept;
bool decimal_try_format(const Call& call) noexcept;
bool decimal_span_constructor(const Call& call) noexcept;
bool decimal_bits_output(const Call& call) noexcept;

// Immutable values, local to one execution. Handle zero denotes default(decimal).
class DecimalValues final {
public:
    Number invoke(const Call& call, uint32_t receiver, const std::vector<Number>& args,
                  Storage& storage, StringPool& strings);
    Number wide_cast(const Call& call, Number arg, uint64_t& high);
    Number constant(const Call& field);
    Number from_parts(uint32_t lo, uint32_t mid, uint32_t hi, bool negative, uint8_t scale);
    std::u16string format(uint32_t id) const;
    std::u16string format(uint32_t id, std::u16string_view spec) const;
    Number parse(std::u16string_view text, uint32_t style = 111);
    Number to_integer(uint32_t id, uint8_t tag) const;
    Number to_floating(uint32_t id, bool single) const;
    Number from_floating(Number value);

    // The GetBits order: low, middle, high, flags (sign and scale).
    using Bits = std::array<uint32_t, 4>;
    Bits get(uint64_t id) const;
    Number from_bits(Bits bits);
    Number sum_pair(uint32_t left, uint32_t right);
    int compare_pair(uint32_t left, uint32_t right) const;
    Number mean(uint32_t total, uint32_t count);

private:
    Number create(Bits bits);
    std::vector<Bits> entries_;
};

}  // namespace novaclr::vm::typed

#endif
