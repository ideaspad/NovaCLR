#ifndef NOVACLR_VM_TYPED_LINKED_STRING_SLICE_H
#define NOVACLR_VM_TYPED_LINKED_STRING_SLICE_H

#include "vm/typed/linked_manifest.h"

namespace novaclr::vm::typed {

// The same checked allocation and Char move program serves string
// concatenation and slicing. Only a successful return publishes storage.
class LinkedStringSlice final {
public:
    static bool candidate(const Call& call) {
        return call.builtin == Builtin::StringSubstring || call.builtin == Builtin::StringRemove ||
               call.builtin == Builtin::StringPadLeft || call.builtin == Builtin::StringPadRight;
    }

    struct Failure : ir::Error {
        uint32_t parameter;
        uint32_t message;
        uint32_t actual;
        bool has_actual;
    };

    LinkedStringSlice(const Module& core, uint32_t declaration);
    const Method& target() const;
    const Image& image() const;
    size_t bytes() const;

    using Resource = std::function<uint32_t(const Module&, uint32_t)>;
    uint32_t execute(uint32_t receiver, uint32_t start, uint32_t count, StringPool& strings,
                     Chars& chars, uint64_t& budget, uint32_t depth, const LinkedManifest::Trace& trace,
                     const Resource& resource) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
