#ifndef NOVACLR_VM_TYPED_LINKED_VALUE_ARRAY_H
#define NOVACLR_VM_TYPED_LINKED_VALUE_ARRAY_H

#include "vm/typed/array_bind.h"
#include "vm/typed/linked_list_item.h"

namespace novaclr::vm::typed {

class ArrayViews;
class StructMatrices;
class StructArrayBoxes;
class ValuePool;

// A resolved System.Array entry. Preselection inspects the invocation-local
// shape before entering any IL. The plan never retains a borrowed value page.
class LinkedValueArray final {
public:
    LinkedValueArray(const Module& core, const Method& target);
    const Image& image() const;
    const Method& target() const;
    size_t bytes() const;
    bool accepts(const ValuePool& pool, const StructMatrices& matrices, uint32_t source, int32_t first,
                 uint32_t destination, int32_t last, int32_t count) const;
    interp::Result run(ValuePool& pool, uint32_t source, int32_t first, uint32_t destination, int32_t last,
                       int32_t count, const interp::Options& options, LinkedListItem::Trace* events) const;
    struct MatrixError;
    interp::Result dimension(Storage& storage, const ArrayViews& views, uint32_t id, int32_t index,
                             const interp::Options& options, LinkedListItem::Trace* events,
                             const std::u16string*& message, MatrixError* error = nullptr) const;
    interp::Result dimension(Storage& storage, const ValuePool& pool, const StructMatrices& matrices,
                             uint32_t id, int32_t index, const interp::Options& options,
                             LinkedListItem::Trace* events, const std::u16string*& message,
                             MatrixError* error = nullptr) const;
    bool accepts_mixed(const StructArrayBoxes& boxes, const StructMatrices& matrices, bool boxing,
                       uint32_t source, int32_t first, uint32_t destination, int32_t last, int32_t count) const;
    interp::Result run_mixed(StructArrayBoxes& boxes, const StructMatrices& matrices, bool boxing,
                             uint32_t source, int32_t first, uint32_t destination, int32_t last, int32_t count,
                             const interp::Options& options, LinkedListItem::Trace* events,
                             const std::u16string*& message) const;
    bool accepts_matrix(const Storage& storage, const ArrayViews& views, uint32_t source, int32_t first,
                        uint32_t destination, int32_t last, int32_t count) const;
    // Formatted text belongs to this invocation. The caller publishes
    // actual as the original box before it reaches the next safepoint.
    struct MatrixError {
        std::u16string formatted{};
        uint32_t actual = 0;
        const std::u16string* parameter = nullptr;
        uint32_t hresult = 0;
        uint32_t xcode = 0;
    };
    interp::Result copy_to(Storage& storage, uint32_t source, const ArrayViews* source_view,
                           uint32_t destination, const ArrayViews* destination_view, uint64_t index,
                           const interp::Options& options, LinkedListItem::Trace* events,
                           const std::u16string*& message, MatrixError* error) const;
    bool accepts_clear(const ValuePool& pool, const StructMatrices& matrices, uint32_t id) const;
    interp::Result clear_matrix(Storage& storage, ValuePool& pool, const StructMatrices& matrices,
                                uint32_t id, int32_t index, int32_t count, const interp::Options& options,
                                LinkedListItem::Trace* events, const std::u16string** message = nullptr,
                                MatrixError* error = nullptr) const;
    interp::Result run_matrix(Storage& storage, ArrayViews& views, uint32_t source, int32_t first,
                              uint32_t destination, int32_t last, int32_t count,
                              const interp::Options& options, LinkedListItem::Trace* events,
                              const std::u16string** message = nullptr, MatrixError* error = nullptr) const;
    bool accepts(const Storage& storage, uint32_t source, int32_t first, uint32_t destination, int32_t last,
                 int32_t count) const;
    interp::Result run(Storage& storage, uint32_t source, int32_t first, uint32_t destination, int32_t last,
                       int32_t count, const interp::Options& options, LinkedListItem::Trace* events,
                       const std::u16string*& message, MatrixError* details = nullptr) const;
    interp::Result run(Storage& storage, uint32_t source, int32_t first, uint32_t destination, int32_t last,
                       int32_t count, const interp::Options& options, LinkedListItem::Trace* events) const {
        const std::u16string* message = nullptr;
        return run(storage, source, first, destination, last, count, options, events, message);
    }

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
