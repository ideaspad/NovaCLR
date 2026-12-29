#ifndef NOVACLR_VM_TYPED_LINKED_MANIFEST_H
#define NOVACLR_VM_TYPED_LINKED_MANIFEST_H

#include "vm/typed/plan.h"

#include <array>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

class LinkedTypeQuery;
class Chars;
class StringPool;

// The entry is a virtual slot resolved against the caller's catalog. Subcalls
// share the caller's budget, string pool and char storage. There are no native
// addresses in stack cells or incoming assembly and type handles.
class LinkedManifest final {
public:
    LinkedManifest(const Module& core, uint32_t declaration);
    const Method& target() const;
    bool namespaced() const;
    const Image& image() const;
    size_t bytes() const;

    struct Region {
        uint32_t assembly = 0;
        uint32_t size = 0;
    };
    struct Invoke {
        std::function<Region(uint32_t, uint32_t, uint32_t)> lookup;
        std::function<uint32_t(Region, uint32_t)> publish;
        std::function<uint32_t(const LinkedTypeQuery&, uint32_t, uint32_t)> type_namespace;
        std::function<void(uint32_t)> raise_null;
    };
    // A null event records the physical opcode visit only. Managed frames
    // send separate enter and return or unwind events.
    using Trace = std::function<void(const Method&, const Instruction&, const Method&, const char*)>;

    uint32_t execute(uint32_t assembly, uint32_t type, uint32_t name, StringPool& strings, Chars& chars,
                     uint64_t& budget, uint32_t depth, const Invoke& invoke, const Trace& trace) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
