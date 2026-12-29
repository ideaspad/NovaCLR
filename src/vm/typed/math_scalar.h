#ifndef NOVACLR_VM_TYPED_MATH_SCALAR_H
#define NOVACLR_VM_TYPED_MATH_SCALAR_H

#include "vm/typed/numbers.h"

namespace novaclr::vm::typed {

enum class ScalarMember : uint8_t { None, Compare, CompareObject, Equals, EqualsObject, Hash, Code, Text, Format };
inline ScalarMember scalar_member(const Call& call) {
    return call.builtin == Builtin::MathScalar && (call.id & 255u) == 0x87u
        ? static_cast<ScalarMember>((call.id >> 8) & 255) : ScalarMember::None;
}
inline uint8_t scalar_member_tag(const Call& call) { return static_cast<uint8_t>(call.id >> 16); }
Type scalar_address(uint8_t tag);
std::u16string scalar_text(uint8_t tag, Number number, std::u16string_view format);
uint32_t scalar_instance(const Call& call, Number self, Number other, const Storage& storage);

struct BindingRequest;
bool bind_math_scalar(const BindingRequest& request, Call& result);
// The second word holds a remainder, a low product, a high product or cosine.
Number named_floating(const Call& call, const std::vector<Number>& args, Number& second);
// For verified CoreLib Sin, Cos and the two-output SinCos InternalCalls.
Number trig_internal_call(std::string_view name, Number input, Number& second);
Number math_scalar(const Call& call, const std::vector<Number>& args, Number& second);

}  // namespace novaclr::vm::typed

#endif
