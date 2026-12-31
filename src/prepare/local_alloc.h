#ifndef NOVACLR_PREPARE_LOCAL_ALLOC_H
#define NOVACLR_PREPARE_LOCAL_ALLOC_H

#include "ir/checked.h"
#include "types/instantiation.h"
#include "types/layout_table.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace novaclr::prepare {

enum class SpanPtrCtorKind : std::uint8_t {
    None,
    Mutable,   // System.Span<T>::.ctor(void*, int32) (0x06001e76)
    ReadOnly,  // System.ReadOnlySpan<T>::.ctor(void*, int32) (0x06001cd6)
};

// Pure-const authentication of CoreLib (ReadOnly)Span<T>::.ctor(void*, int32).
// Verifies authenticated CoreLib MVID, owner, flags, impl_flags, signature, and exact 46-byte IL.
SpanPtrCtorKind classify_span_pointer_ctor(const types::InstantiationTable& table,
                                           types::MethodId method,
                                           types::TypeId* element_out = nullptr);

// Pure-const authentication of CoreLib Unsafe::WriteUnaligned<T>(void*|ref byte, T).
// Verifies authenticated CoreLib MVID, owner, flags, impl_flags, signature, and exact 22-byte IL.
bool is_unsafe_write_unaligned(const types::InstantiationTable& table,
                               types::MethodId method,
                               types::TypeId* element_out = nullptr);

// Pure-const structural check that `element` is a closed, non-byref-like, GC-reference-free
// primitive, enum, or unmanaged value type. Sets *fixed_size_out when exact byte size is known
// without LayoutTable (primitives and enums; 0 for general unmanaged structs).
bool is_admissible_local_alloc_element(const types::InstantiationTable& table,
                                       types::TypeId element,
                                       std::uint32_t* fixed_size_out = nullptr);

// Full layout check during preparation and runtime execution: verifies !is_byref_like,
// positive size_bytes <= INT32_MAX, alignment_bytes <= 8, zero GC refs, and zero embedded borrows.
bool is_admissible_local_alloc_layout(const types::InstantiationTable& table,
                                      types::LayoutTable& layouts,
                                      types::TypeId element,
                                      std::uint32_t& size_out);

struct LocalAllocSite {
    std::uint32_t localloc_offset = unknown_offset;
    std::uint32_t ctor_offset = unknown_offset;
    types::MethodId constructor = 0;
    types::TypeId element = 0;
    std::uint32_t element_size = 0;
    SpanPtrCtorKind span_kind = SpanPtrCtorKind::None;
    bool constant_count = false;
    std::uint32_t count = 0;
    // Scoped typed-buffer local fields: localloc(N*sizeof(T)) -> stloc L ->
    // constant aligned in-bounds stind/stobj/WriteUnaligned<T> writes ->
    // sole newobj/call (ReadOnly)Span<T>::.ctor(void*, len), strictly dead thereafter.
    bool scoped_local = false;
    bool ctor_in_place = false;
    std::uint32_t local_index = 0;
    std::uint32_t span_local_index = 0;
    std::uint32_t store_offset = unknown_offset;
    std::uint32_t byte_size = 0;
};

// Generic multi-site proof for immediate `localloc -> newobj (ReadOnly)Span<T>::.ctor(void*, int32)`
// and scoped `localloc -> stloc L -> aligned in-bounds writes -> (ReadOnly)Span<T>::.ctor(void*, len)`.
// Works uniformly for user assemblies and CoreLib, supports multiple localloc sites per method
// and top-level/nested .try blocks (never inside EH handlers or filters).
class LocalAllocPlan {
public:
    static LocalAllocPlan prove(types::InstantiationTable& table,
                                types::LayoutTable& layouts,
                                types::MethodId caller,
                                const std::vector<types::TypeId>& locals,
                                std::uint32_t& remaining);

    bool active() const noexcept { return !by_localloc_.empty(); }
    ir::ValueType allocation_type(std::uint32_t localloc_offset) const noexcept;
    bool matches_constructor(types::MethodId target, std::uint32_t ctor_offset) const noexcept;
    const LocalAllocSite* at_localloc(std::uint32_t localloc_offset) const noexcept;
    std::uint32_t element_size(std::uint32_t localloc_offset) const noexcept;

    // Scoped typed-buffer local hooks.
    std::optional<ir::ValueType> projected_local(std::uint32_t local_index) const noexcept;
    std::uint32_t scoped_elements(std::uint32_t localloc_offset) const noexcept;
    bool allows_pointer_arithmetic(std::uint32_t il_offset, bool scale) const noexcept;
    types::TypeId write_unaligned_element(types::MethodId target,
                                          std::uint32_t il_offset) const noexcept;
    void lower(const types::InstantiationTable& table,
               types::MethodId caller,
               ir::CheckedMethod& checked) const;

private:
    struct WriteUnalignedSite {
        std::uint32_t alloc_offset = unknown_offset;
        types::MethodId method = 0;
        types::TypeId element = 0;
    };

    std::map<std::uint32_t, LocalAllocSite> by_localloc_;
    std::map<std::uint32_t, std::uint32_t> ctor_to_localloc_;
    std::map<std::uint32_t, ir::ValueType> projected_locals_;
    std::set<std::uint32_t> pointer_add_offsets_;
    std::set<std::uint32_t> pointer_scale_offsets_;
    std::map<std::uint32_t, WriteUnalignedSite> write_unaligned_;
};

// Pure-const publication gate called by call_driver.cpp:validate_edges on ManagedOp::LocalAlloc.
// Re-verifies raw IL at allocation.il_offset (0xfe 0x0f), non-handler placement, exact producer/
// consumer sequence, admissible unmanaged element type, and exact checked.sites pairing.
bool valid_local_alloc_site(const types::InstantiationTable& table,
                            types::MethodId caller,
                            const ir::CheckedMethod& checked,
                            const ir::ManagedSite& allocation);

}  // namespace novaclr::prepare

#endif
