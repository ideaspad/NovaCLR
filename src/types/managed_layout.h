#ifndef NOVACLR_TYPES_MANAGED_LAYOUT_H
#define NOVACLR_TYPES_MANAGED_LAYOUT_H

#include <cstdint>
#include <vector>

namespace novaclr::types {

// Storage categories, not nominal identities. ObjectData describes only the
// fields of an ordinary class. A field of class type uses Reference instead.
enum class StorageKind { Byte, Int16, Int32, Int64, NativeInt, Reference, Value, ObjectData };
enum class LayoutRule { Sequential, Auto, Explicit };

struct LayoutTarget {
    std::uint32_t pointer_bytes;
    std::uint32_t align64_bytes;
};

// Self-contained result. Borrow already closed instance fields only during
// construction. Publish by const reference for the lifetime of the type.
class ManagedLayout {
public:
    static ManagedLayout primitive(LayoutTarget target, StorageKind kind);
    // Managed function pointer (0x1b): pointer-width native storage tracked in
    // function_offsets() so unions, bit-casts, and raw-byte ops cannot forge or
    // leak internal VM method identities.
    static ManagedLayout function_pointer(LayoutTarget target);
    // The binder must exclude inherited data, declared class size, byref-like
    // fields and platform-special types before requesting this subset.
    static ManagedLayout aggregate(LayoutTarget target, const std::vector<const ManagedLayout*>& fields,
                                   LayoutRule rule = LayoutRule::Sequential, std::uint32_t pack = 0,
                                   StorageKind kind = StorageKind::Value);
    // A sequential inline array has one declared field at zero. Its element
    // repeats inside the value, unlike an ordinary managed array on the heap.
    static ManagedLayout inline_array(const ManagedLayout& element, std::uint32_t count);
    // Sequential value with an explicit metadata size and no instance fields.
    static ManagedLayout sized_block(LayoutTarget target, std::uint32_t size_bytes);
    // Only for an authenticated and structurally checked CoreLib intrinsic.
    static ManagedLayout fixed_vector(LayoutTarget target, const std::vector<const ManagedLayout*>& fields,
                                      std::uint32_t width);
    static ManagedLayout explicit_value(LayoutTarget target, const std::vector<const ManagedLayout*>& fields,
                                        const std::vector<std::uint32_t>& offsets, std::uint32_t pack,
                                        std::uint32_t declared_size);
    // The prefix ends at the parent's payload size, before heap alignment.
    // Own fields retain declaration order. Roots include all inherited slots.
    static ManagedLayout derived_class(const ManagedLayout& parent,
                                      const std::vector<const ManagedLayout*>& fields);
    static ManagedLayout derived_class(const ManagedLayout& parent,
                                       const std::vector<const ManagedLayout*>& fields,
                                       LayoutRule rule, std::uint32_t pack);

    // Avoid moving just the maps away from an otherwise valid description.
    ManagedLayout(const ManagedLayout&) = default;
    ManagedLayout& operator=(const ManagedLayout&) = delete;

    LayoutTarget target() const noexcept { return target_; }
    StorageKind kind() const noexcept { return kind_; }
    LayoutRule rule() const noexcept { return rule_; }
    std::uint32_t size_bytes() const noexcept { return size_bytes_; }
    std::uint32_t alignment_bytes() const noexcept { return alignment_bytes_; }
    // True iff every byte in [0, size_bytes()) belongs to a non-empty,
    // recursively fully covered field with no internal or trailing padding.
    bool fully_covered() const noexcept { return fully_covered_; }

    // Relative to the unboxed payload, one element, or ordinary object data
    // at O + pointer_bytes. Fields in declaration order, roots in address order.
    const std::vector<std::uint32_t>& field_offsets() const noexcept { return fields_; }
    const std::vector<std::uint32_t>& reference_offsets() const noexcept { return references_; }
    const std::vector<std::uint32_t>& function_offsets() const noexcept { return functions_; }
    bool contains_functions() const noexcept { return !functions_.empty(); }

    // Element area only. Repeat the reference map at size_bytes() intervals.
    // The allocator checks actual alignment, array prefix, and final rounding.
    std::uint32_t array_bytes(std::uint32_t count, std::uint32_t limit_bytes) const;

private:
    static ManagedLayout place(LayoutTarget target, const std::vector<const ManagedLayout*>& fields,
                               LayoutRule rule, std::uint32_t pack, StorageKind kind,
                               const ManagedLayout* parent);

    ManagedLayout(LayoutTarget target, StorageKind kind, LayoutRule rule, std::uint32_t size_bytes,
                  std::uint32_t alignment_bytes, std::vector<std::uint32_t> fields,
                  std::vector<std::uint32_t> references, std::vector<std::uint32_t> functions,
                  bool fully_covered);

    LayoutTarget target_;
    StorageKind kind_;
    LayoutRule rule_;
    std::uint32_t size_bytes_;
    std::uint32_t alignment_bytes_;
    std::vector<std::uint32_t> fields_;
    std::vector<std::uint32_t> references_;
    std::vector<std::uint32_t> functions_;
    bool fully_covered_;
};

}  // namespace novaclr::types

#endif
