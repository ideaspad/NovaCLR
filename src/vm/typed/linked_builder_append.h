#ifndef NOVACLR_VM_TYPED_LINKED_BUILDER_APPEND_H
#define NOVACLR_VM_TYPED_LINKED_BUILDER_APPEND_H

#include "vm/typed/builder.h"
#include "vm/typed/memory_view.h"
#include "vm/typed/linked_list_item.h"

#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// A closed graph in the registry's CoreLib. Only the mutable receiver and
// the string pool belong to the invoking interpreter.
class LinkedBuilderAppend final {
public:
    static constexpr uint32_t id = static_cast<uint32_t>(ChunkOp::LinkedAppend);
    static bool accepts(const Module& source, uint32_t member, const metadata::MemberIdentity& ref);
    LinkedBuilderAppend(const Module& core, const Method& target);
    const Method& target() const;
    Kind input() const;
    const Signature& call_signature() const;
    const Image& image() const;
    size_t bytes() const;
    bool overwrites() const;
    bool mutates_chunks() const;
    bool reads_memory() const;
    using Trace = LinkedListItem::Trace;
    // A cursor is copied by value. Long chains share a ManyChunkInfo
    // reference whose index and array live in the invoking interpreter.
    // Only ordinals survive the call. No pointer into a builder is retained.
    struct Cursor {
        struct Series {
            uint32_t owner = 0, position = 0;
            std::vector<uint32_t> chunks;
        };
        uint32_t first = 0, current = 0;
        Series* series = nullptr; // Borrowed only for this invocation.
        uint32_t array = 0, start = 0, length = 0;
        uint32_t hresult = 0;
        bool moved = false;
    };
    // An invocation copies only bounds and identities. The caller keeps
    // the actual array/string owner alive and publishes the checked result.
    struct Bounds {
        uint32_t start = 0, count = 0, extent = 0, text = 0, hresult = 0;
        bool present = false;
    };
    static bool reads_view(const Call& call) {
        if (call.builtin != Builtin::MemoryView || call.owner != Type{Kind::ReadOnlyCharMemory}) return false;
        const auto op = static_cast<MemoryOp>(call.id);
        return op == MemoryOp::Span || op == MemoryOp::Slice || op == MemoryOp::Length;
    }
    struct Outcome {
        interp::Result result{};
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
        uint32_t text = 0;
        struct Write {
            uint32_t offset;
            std::u16string units;
        };
        std::vector<Write> writes;
    };
    [[nodiscard]] Outcome execute(Builders& storage, StringPool& strings, uint32_t receiver,
                                  uint32_t item, const interp::Options& options, Trace* trace,
                                  uint32_t start = 0, uint32_t count = 0,
                                  std::u16string_view borrowed = {}, uint32_t fourth = 0,
                                  Cursor* cursor = nullptr, Bounds* bounds = nullptr) const;
private:
    friend class LinkedStreamArray;
    friend class LinkedInternalSubstring;
    struct Program;
    std::shared_ptr<const Program> program_;
};

// InternalSubString shares the StringBuilder graph's verified CoreLib
// allocator and UTF-16 transfer. No builder or writable input is involved.
class LinkedInternalSubstring final {
public:
    using Trace = LinkedBuilderAppend::Trace;
    LinkedInternalSubstring(const Module& core, const Method& method);
    const Method& target() const;
    size_t bytes() const;
    uint32_t run(StringPool& pool, uint32_t text, uint32_t start, uint32_t length,
                 uint64_t& remaining, uint32_t depth, Trace* trace) const;
private:
    std::shared_ptr<const LinkedBuilderAppend::Program> program_;
};

}  // namespace novaclr::vm::typed
#endif
