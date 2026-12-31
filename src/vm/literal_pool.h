#ifndef NOVACLR_VM_LITERAL_POOL_H
#define NOVACLR_VM_LITERAL_POOL_H

#include "gc/precise_heap.h"

#include <cstdint>
#include <map>
#include <string_view>

namespace novaclr::vm {

class ManagedHeap;

// One pool per managed heap. Its keys borrow immutable UTF-16LE bytes
// from the sealed images, which outlive the heap. No normalization.
class LiteralPool final {
    friend class ManagedHeap;
    gc::ObjectRef get(ManagedHeap& heap, std::uint32_t image, std::uint32_t token);
    gc::ObjectRef empty(ManagedHeap& heap);
    gc::ObjectRef intern(ManagedHeap& heap, Bytes bytes);

    static std::string_view key_of(Bytes bytes) noexcept {
        return bytes.size ? std::string_view(reinterpret_cast<const char*>(bytes.data), bytes.size)
                          : std::string_view{};
    }
    bool contains(Bytes bytes) const {
        return strings_.find(key_of(bytes)) != strings_.end();
    }

    template<class Visit>
    void visit_roots(Visit&& visit) const {
        for (const auto& entry : strings_) {
            visit(entry.second);
        }
    }

    std::map<std::string_view, gc::ObjectRef> strings_;
};

}  // namespace novaclr::vm

#endif
