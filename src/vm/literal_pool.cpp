#include "literal_pool.h"

#include "managed_heap.h"
#include "metadata/string_literal.h"

namespace novaclr::vm {

gc::ObjectRef LiteralPool::get(ManagedHeap& heap, std::uint32_t image, std::uint32_t token) {
    const auto& source = heap.instances().scope().image(image);
    return intern(heap, metadata::string_literal(source, token));
}

gc::ObjectRef LiteralPool::empty(ManagedHeap& heap) {
    return intern(heap, {});
}

gc::ObjectRef LiteralPool::intern(ManagedHeap& heap, Bytes bytes) {
    // Reserve the node before allocating an object. No stop, callback or
    // nested lookup is possible between reservation and root publication.
    const auto [it, inserted] = strings_.try_emplace(key_of(bytes));
    if (inserted) {
        try {
            it->second = heap.allocate_string(heap.instances().primitive(0x0e), bytes);
        } catch (...) {
            strings_.erase(it);
            throw;
        }
    }
    return it->second;
}

}  // namespace novaclr::vm
