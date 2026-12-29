#ifndef NOVACLR_VM_TYPED_MIXED_TUPLE_H
#define NOVACLR_VM_TYPED_MIXED_TUPLE_H

#include "metadata/record_shape.h"
#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// A method argument must round-trip through a subsequent MethodSpec.
// Preserve its TypeRef RID alongside the two-field layout. Only the
// layout goes into locals, value slots and the invocation's tuple pool.
inline uint8_t tuple_argument_layout(Type argument, uint32_t owner) {
    if (argument.kind != Kind::ValueTuple || (owner >> 24) != 1 ||
        !(owner & 0xffffffu) || (argument.token & 0xffffffu) != (owner & 0xffffffu)) return 0;
    const auto tag = static_cast<uint8_t>(argument.token >> 24);
    if (tag == metadata::record_shape::int_pair + 2) return 2;
    return metadata::record_shape::is_tuple(tag) ? tag : 0;
}

// Match one constructed type at the cursor. A closed local MethodSpec
// can supply exact primitive identities before any stack normalization.
// Concrete field owners keep their original MemberRef binding.
inline uint8_t mixed_tuple(Shape& shape, const std::vector<Type>* arguments = nullptr,
                           bool require_variable = false) {
    using namespace metadata::record_shape;
    auto input = shape;
    uint32_t owner = 0;
    if (!input.take({0x15, 0x11}) || !input.runtime("ValueTuple`2", "System", &owner) ||
        !input.take({2})) return 0;
    bool substituted = false;
    const auto scalar = [&](bool allow_pair = false) -> uint8_t {
        if (input.take({i4})) return i4;
        if (input.take({i8})) return i8;
        if (!arguments) return 0;
        for (size_t i = 0; i < arguments->size() && i < 128; ++i) {
            if (!input.take({0x1e, static_cast<uint8_t>(i)})) continue;
            substituted = true;
            const auto item = (*arguments)[i];
            if (item == Type{Kind::I32}) return i4;
            if (item == Type{Kind::I64}) return i8;
            return allow_pair ? tuple_argument_layout(item, owner) : 0;
        }
        return 0;
    };
    const auto field = [&]() -> uint8_t {
        uint32_t token = 0;
        if (!input.take({0x15, 0x11})) return scalar(true);
        if (!input.type_ref(token) || token != owner || !input.take({2})) return 0;
        const auto first = scalar();
        return tuple_tag(first, scalar());
    };
    const auto first = field();
    const auto tag = tuple_tag(first, field());
    if (require_variable && !substituted) return 0;
    const bool homogeneous = substituted && tag == int_pair + 2;
    if (!is_tuple(tag) && !homogeneous) return 0;
    shape.commit(input);
    return homogeneous ? 2 : tag;
}

inline Type mixed_field(uint8_t tag, size_t index) {
    const auto field = metadata::record_shape::tuple_element(tag, index);
    if (field == metadata::record_shape::i4) return {Kind::I32};
    if (field == metadata::record_shape::i8) return {Kind::I64};
    return field ? Type{Kind::ValueTuple, field} : Type{};
}

}  // namespace novaclr::vm::typed

#endif
