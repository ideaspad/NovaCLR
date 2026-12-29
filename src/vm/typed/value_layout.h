#ifndef NOVACLR_VM_TYPED_VALUE_LAYOUT_H
#define NOVACLR_VM_TYPED_VALUE_LAYOUT_H

#include "bcl/net10/corelib.h"
#include "gc/heap.h"
#include "metadata/image.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

enum class ReferenceField : uint8_t { None, Object, String, Array, Local, Delegate, Unsupported, WeakTarget, ReferenceVector, Span };

struct ValueMember {
    uint32_t token;
    uint32_t offset;
    uint32_t size;
    uint32_t nested_type;  // Local TypeDef or projected TypeRef, zero for a leaf.
    bool sign_extend;
    bool i32;
    ReferenceField reference;
};

// Constructed from a validated Image. Descriptors own all layout metadata.
class ValueLayout {
public:
    static ValueLayout load(const metadata::Image& image, uint32_t type_token);
    // Only static value binders supply admitted third-image children. Their
    // layout keys remain relative to the declaring image until projection.
    using Children = std::map<uint32_t, std::pair<const metadata::Image*, uint32_t>>;
    static ValueLayout load_static(const metadata::Image& image, uint32_t token, const Children& children);
    // Resolves cross-assembly TypeRefs during imported value layout loading.
    // When is_class is true, a non-null image certifies an admitted reference class.
    using Resolver = std::function<std::pair<const metadata::Image*, uint32_t>(
        const metadata::Image&, uint32_t, bool is_class)>;
    static ValueLayout load_imported(const metadata::Image& image, uint32_t token, const Resolver& resolver);
    ValueLayout project(uint32_t reference, uint32_t field_prefix,
                        const std::map<uint32_t, uint32_t>& nested) const;
    const bcl::net10::TypeLayout& descriptor() const noexcept;
    bool integer_storage() const noexcept;  // All leaves fit the i32 stack type.
    bool numeric_storage() const noexcept;  // Also accepts I8, U8, R4, R8 and native integers.
    bool pool_storage() const noexcept;     // Includes non-overlapping managed slots.
    bool array_storage() const noexcept;    // Checked local structs, excluding enums.
    bool static_storage() const noexcept;   // Every nested reference has image lifetime.
    bool byref_like() const noexcept;       // Marked with [IsByRefLike] (ref struct).
    const ValueMember* member(uint32_t field_token) const noexcept;
    bool matches(const ValueLayout& other) const noexcept;

private:
    struct Data;
    explicit ValueLayout(Data data);
    std::shared_ptr<const Data> data_;
};

// A temporary value, not an object identity. The heap must outlive the slot.
// Scalar bytes never contain native pointers or GC IDs. Logical reference
// offsets map to a rooted array, including the references in nested values.
class ValueSlot final {
public:
    ValueSlot(gc::Heap& heap, const ValueLayout& layout);
    ~ValueSlot();
    ValueSlot(const ValueSlot&) = delete;
    ValueSlot& operator=(const ValueSlot&) = delete;

    bool read_bytes(size_t offset, void* destination, size_t size) const;
    bool write_bytes(size_t offset, const void* source, size_t size);
    bool read_ref(size_t offset, gc::Ref& result) const;
    bool write_ref(size_t offset, gc::Ref value);
    bool copy_from(const ValueSlot& source);

private:
    bool scalar_range(size_t offset, size_t size) const;
    size_t ref_index(size_t offset) const;
    gc::Heap& heap_;
    ValueLayout layout_;
    std::vector<uint8_t> bytes_;
    gc::Ref references_ = 0;
    gc::Handle root_{};
};

}  // namespace novaclr::vm::typed

#endif
