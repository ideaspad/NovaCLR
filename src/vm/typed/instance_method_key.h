#ifndef NOVACLR_VM_TYPED_INSTANCE_METHOD_KEY_H
#define NOVACLR_VM_TYPED_INSTANCE_METHOD_KEY_H

#include <cstdint>

namespace novaclr::vm::typed {

// A retained listener outlives its creating plan. Reserve distinct spaces
// for the two supported method arguments without truncating a MethodDef RID
// or identifying a closure by the order its MethodSpecs were discovered.
inline constexpr uint32_t imported_i4_method = 0xec000000u;
inline constexpr uint32_t imported_string_method = 0xed000000u;
inline constexpr uint32_t imported_object_method = 0xcb000000u;

inline constexpr bool imported_closed_method(uint32_t key) {
    const auto prefix = key & 0xff000000u;
    return (prefix == imported_i4_method || prefix == imported_string_method ||
            prefix == imported_object_method) &&
           (key & 0xff0000u) && (key & 0xffffu);
}

// Closed external G<T>.M<U> bodies use a canonical TypeSpec RID and a
// source MethodDef RID. An override in a non-generic local class instead
// uses its whole MethodDef RID, which already identifies its closed parent.
inline constexpr uint32_t constructed_i4_method = 0xd9000000u;
inline constexpr uint32_t constructed_string_method = 0xda000000u;
inline constexpr uint32_t constructed_object_method = 0xcc000000u;
inline constexpr uint32_t override_i4_method = 0xdb000000u;
inline constexpr uint32_t override_string_method = 0xdc000000u;
inline constexpr uint32_t override_object_method = 0xcd000000u;

// Multi-parameter method keys include a leading 1 and one bit per
// argument (0 = Int32, 1 = String). A leading 1 preserves arity even
// for all-Int32 arguments. Retained keys never depend on discovery order.
// D0-D7: 9 bits each for the argument code, TypeSpec RID and MethodDef RID.
// D8/DF: argument code and local MethodDef RID, plus !0 for a generic owner.
inline constexpr uint32_t imported_method_arity_limit = 8;
inline constexpr uint32_t multi_instance_tag = 0xd0000000u;
inline constexpr uint32_t multi_instance_mask = 0x1ffu;
// CF: two ordered declaring arguments, the complete method argument
// code and a checked 13-bit local MethodDef RID.
inline constexpr uint32_t pair_derived_tag = 0xcf000000u;
inline constexpr uint32_t pair_derived_mask = 0x1fffu;
inline constexpr uint32_t multi_derived_tag = 0xd8000000u;
inline constexpr uint32_t multi_override_tag = 0xdf000000u;
inline constexpr uint32_t multi_override_mask = 0x7fffu;
inline constexpr uint32_t multi_derived_owner = 0x4000u;
inline constexpr uint32_t multi_derived_mask = 0x3fffu;

inline constexpr bool multi_instance_method(uint32_t key) {
    return (key & 0xf8000000u) == multi_instance_tag && ((key >> 18) & multi_instance_mask) >= 4 &&
           ((key >> 9) & multi_instance_mask) && (key & multi_instance_mask);
}

inline constexpr bool constructed_instance_method(uint32_t key) {
    if (multi_instance_method(key)) return true;
    const auto prefix = key & 0xff000000u;
    return (prefix == constructed_i4_method || prefix == constructed_string_method ||
            prefix == constructed_object_method) &&
           (key & 0xfff000u) && (key & 0xfffu);
}

inline constexpr bool constructed_instance_override(uint32_t key) {
    const auto prefix = key & 0xff000000u;
    if (prefix == multi_override_tag) return ((key >> 15) & multi_instance_mask) >= 4 && (key & multi_override_mask);
    return (prefix == override_i4_method || prefix == override_string_method ||
            prefix == override_object_method) && (key & 0xffffffu);
}

// For a local G<T> overriding a projected method both T and U are part
// of the retained identity. The high payload bit distinguishes the two
// verified T values. The declaration RID must fit the remaining 23 bits.
inline constexpr uint32_t derived_i4_method = 0xdd000000u;
inline constexpr uint32_t derived_string_method = 0xde000000u;
inline constexpr uint32_t derived_object_method = 0xca000000u;
inline constexpr uint32_t derived_string_owner = 0x800000u;
inline constexpr uint32_t derived_method_mask = 0x7fffffu;

inline constexpr bool derived_override(uint32_t key) {
    const auto prefix = key & 0xff000000u;
    if (prefix == pair_derived_tag) return ((key >> 15) & multi_instance_mask) >= 2 && (key & pair_derived_mask);
    if (prefix == multi_derived_tag) return ((key >> 15) & multi_instance_mask) >= 4 && (key & multi_derived_mask);
    return (prefix == derived_i4_method || prefix == derived_string_method ||
            prefix == derived_object_method) && (key & derived_method_mask);
}

// Non-generic methods on a constructed application class retain the
// canonical caller TypeSpec RID and the defining image's MethodDef RID.
inline constexpr bool projected_instance_method(uint32_t key) {
    return (key >> 24) == 0xe7 && (key & 0xfff000u) && (key & 0xfffu);
}

// The caller MemberRef/MethodSpec and the ordered set of selected
// implementations identify a projected default across entry points.
// A MethodSpec cannot alias a MemberRef with the same RID.
inline constexpr uint32_t default_method_tag = 0xef000000u;
inline constexpr uint32_t default_generic_bit = 0x800u;
inline constexpr uint32_t default_body_mask = default_generic_bit - 1;

inline constexpr bool imported_default_method(uint32_t key) {
    return (key & 0xff000000u) == default_method_tag && (key & 0xfff000u) && (key & default_body_mask);
}

inline constexpr bool imported_listener(uint32_t key) {
    return projected_instance_method(key) || imported_closed_method(key) || constructed_instance_method(key) ||
           constructed_instance_override(key) || derived_override(key) || imported_default_method(key);
}

}  // namespace novaclr::vm::typed

#endif
