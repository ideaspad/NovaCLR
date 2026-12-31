#ifndef NOVACLR_TYPES_LAYOUT_TABLE_H
#define NOVACLR_TYPES_LAYOUT_TABLE_H

#include "types/instantiation.h"
#include "types/managed_layout.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace novaclr::types {

struct StackLayout {
    const ManagedLayout& layout;
    std::vector<std::uint32_t> borrow_offsets;
};

struct NullableLayout {
    TypeId underlying;
    std::uint32_t has_value_offset;
    std::uint32_t value_offset;
};

struct FinalizableObjectLayout {
    const ManagedLayout& layout;
    // Exact closed most-derived override of System.Object::Finalize, or zero
    // when the concrete class inherits System.Object::Finalize directly.
    MethodId finalizer;
};

// Borrowed structural evidence for verification. No conversion to the
// ManagedLayout consumed by allocators, frames or raw access helpers.
class InstanceShape {
public:
    std::uint32_t size_bytes() const noexcept { return layout_.size_bytes(); }
    std::uint32_t alignment_bytes() const noexcept { return layout_.alignment_bytes(); }
    const std::vector<std::uint32_t>& field_offsets() const noexcept { return layout_.field_offsets(); }
    const std::vector<std::uint32_t>& reference_offsets() const noexcept { return layout_.reference_offsets(); }
    bool is_abstract() const noexcept { return abstract_; }
    bool requires_lifetime() const noexcept { return finalizer_ != 0; }
    // Closed most-derived override of System.Object::Finalize, or zero if none.
    MethodId finalizer_method() const noexcept { return finalizer_; }

private:
    friend class LayoutTable;
    InstanceShape(const ManagedLayout& layout, bool abstract_type, MethodId finalizer) noexcept
        : layout_(layout), abstract_(abstract_type), finalizer_(finalizer) {}
    const ManagedLayout& layout_;
    bool abstract_;
    MethodId finalizer_;
};

// One sealed instantiation scope and target. Publish only completed layouts.
// The table must outlive every heap, frame and plan borrowing these results.
class LayoutTable {
public:
    explicit LayoutTable(InstantiationTable& table, LayoutTarget target = {8, 8});
    ~LayoutTable();
    LayoutTable(const LayoutTable&) = delete;
    LayoutTable& operator=(const LayoutTable&) = delete;
    bool belongs_to(const InstantiationTable& table) const noexcept;

    // storage is a value, primitive or reference slot, not an object's data.
    // Query the element type for an SZ array. Enum storage is the integer
    // leaf, with nominal identity retained in TypeId. Void and byrefs have no heap slot.
    const ManagedLayout& storage(TypeId type);
    // Only the authenticated System.Nullable<T> has special boxing rules.
    std::optional<NullableLayout> nullable(TypeId type);
    // Exact integer element for primitive/enum loads, including signedness.
    // Non-integers return zero. An unverified enum description is rejected.
    std::uint8_t integer_element(TypeId type);
    // Only for a verified InlineArrayAttribute with an exact field type.
    std::uint32_t inline_count(TypeId buffer, TypeId element);
    // Only for managed frames. Borrow offsets require separate owner tracking.
    const StackLayout& stack(TypeId type);
    // Inspection only. Dimensions and offsets cannot grant allocation or field access.
    InstanceShape instance_shape(TypeId type);
    std::uint32_t instance_offset(FieldId field);
    // Exact closed most-derived override of System.Object::Finalize, or zero
    // when the type inherits System.Object::Finalize directly or is a value/array.
    // Rejects open types, interfaces, malformed overrides and abstract finalizers on concrete classes.
    MethodId finalizer_method(TypeId type);
    // Rejects abstract and finalizable classes. Unapproved finalizable objects
    // require explicit lifetime opt-in via finalizable_object_data().
    const ManagedLayout& object_data(TypeId type);
    // Explicit opt-in for lifetime-enabled allocators (ADR-0032 / DESIGN-036).
    // Accepts concrete ordinary or finalizable classes, returning the resolved
    // closed finalizer slot alongside the object payload layout.
    FinalizableObjectLayout finalizable_object_data(TypeId type);
    // Relative to unboxed data or the first payload byte of a class instance.
    // Rejects fields of finalizable classes by default.
    std::uint32_t field_offset(FieldId field);
    // Explicit opt-in field offset for value types, strings and any verified
    // class, including finalizable classes once lifetime services are enabled.
    std::uint32_t finalizable_field_offset(FieldId field);
    // A private window identifier, never a host address. Ordinary field
    // access and general pointer storage remain forbidden.
    std::uint32_t resource_offset(FieldId field);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace novaclr::types

#endif
