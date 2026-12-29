#ifndef NOVACLR_VM_TYPED_VALUE_COMPARER_TYPE_H
#define NOVACLR_VM_TYPED_VALUE_COMPARER_TYPE_H

#include "vm/typed/plan.h"

namespace novaclr::vm::typed {

// Keep the complete local TypeDef plus one bit for equality. Local operands
// never cross images without the defining Image carried by the binding.
inline Type local_comparer_type(uint32_t token, bool equality) {
    if (token >> 24 != 2 || !(token & 0xffffffu)) return {};
    return {Kind::IntComparer, (token << 1) | static_cast<uint32_t>(equality)};
}

inline uint32_t local_comparer_owner(Type type) {
    const auto token = type.token >> 1;
    return type.kind == Kind::IntComparer && token >> 24 == 2 && (token & 0xffffffu) ? token : 0u;
}

// Primitive comparer tokens preserve the exact CLI tag and use the same
// low equality bit as the local and time identities. Int32 retains slot 0.
inline Type integer_order_type(uint8_t tag) {
    if (tag < 4 || tag > 11) return {};
    if (tag == 8) return {Kind::IntComparer};
    return {Kind::IntComparer, uint32_t{tag} << 1};
}

// Nullable orderings retain the complete payload tag. The high interface
// bit and the low equality bit stay independent of these closed identities.
inline Type nullable_order_type(uint8_t tag) {
    if (integer_order_type(tag) == Type{}) return {};
    return {Kind::IntComparer, 0x80u | (uint32_t{tag} << 1)};
}

inline uint8_t nullable_order_tag(Type type) {
    const auto tag = static_cast<uint8_t>((type.token & 0x7fu) >> 1);
    return type.kind == Kind::IntComparer && type == nullable_order_type(tag) ? tag : 0;
}

inline Type nullable_order_argument(Type type) {
    const auto tag = nullable_order_tag(type);
    if (!tag) return {};
    return tag == 8 ? Type{Kind::NullableInt} : Type{Kind::NullableNumeric, tag};
}

// Concrete Comparer<int> slots can hold the singleton or an instance
// returned by Create. Keep the singleton proof for default-only adapters.
constexpr Type int_order_slot{Kind::IntComparer, 0x40000000u};

inline uint8_t integer_order_tag(Type type) {
    if (type == Type{Kind::IntComparer}) return 8;
    const auto tag = static_cast<uint8_t>(type.token >> 1);
    return type.kind == Kind::IntComparer && type == integer_order_type(tag) ? tag : 0;
}

// The low bit distinguishes ordering and equality. Keep the additional
// date/time slots outside the primitive CLI tag range used by comparers.
struct TimeComparerIdentity {
    Kind kind;
    uint32_t order;
    const char* name;
};

inline constexpr TimeComparerIdentity time_comparer_identities[] = {
    {Kind::DateTime, 2, "System.DateTime"},
    {Kind::TimeSpan, 4, "System.TimeSpan"},
    {Kind::DateOnly, 0x40, "System.DateOnly"},
    {Kind::TimeOnly, 0x42, "System.TimeOnly"},
};

inline const TimeComparerIdentity* time_comparer_identity(Type reference) {
    if (reference.kind != Kind::IntComparer) return nullptr;
    for (const auto& entry : time_comparer_identities)
        if ((reference.token & ~1u) == entry.order) return &entry;
    return nullptr;
}

// An interface slot may hold either the closed default singleton or a
// checked local object. Keep that wider view distinct from Comparer<T>.
inline Type order_interface_type(Type receiver) {
    if ((receiver.token & 1u) || (!integer_order_tag(receiver) && !nullable_order_tag(receiver) &&
                                  !local_comparer_owner(receiver))) return {};
    return {Kind::IntComparer, receiver.token | 0x80000000u};
}

inline Type order_interface_receiver(Type view) {
    if (view.kind != Kind::IntComparer || !(view.token & 0x80000000u)) return {};
    const Type receiver{Kind::IntComparer, view.token & 0x7fffffffu};
    return order_interface_type(receiver) == view ? receiver : Type{};
}

inline bool comparer_reference(Type type) {
    return type.kind == Kind::IntComparer &&
           (type.token <= 1 || time_comparer_identity(type) ||
            integer_order_tag(type) || nullable_order_tag(type) || local_comparer_owner(type));
}

}  // namespace novaclr::vm::typed
#endif
