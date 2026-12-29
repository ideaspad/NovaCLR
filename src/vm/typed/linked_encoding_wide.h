#ifndef NOVACLR_VM_TYPED_LINKED_ENCODING_WIDE_H
#define NOVACLR_VM_TYPED_LINKED_ENCODING_WIDE_H

#include "vm/typed/linked_manifest.h"

namespace novaclr::vm::typed {

class Bytes;
class Chars;
class FrameBlocks;
class StringPool;

// Executes original .NET 10 System.Private.CoreLib IL for System.Text.Encoding
// UTF-16LE (Unicode), UTF-16BE (BigEndianUnicode), and Latin1 operations.
// All memory accesses use checked buffer handles; no native host pointers enter
// IL evaluation stacks, locals, or fields.
class LinkedEncodingWide final {
public:
    static bool candidate(const Call& call);
    static bool handles_receiver(uint32_t descriptor);

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
    };

    struct Operand {
        uint32_t id = 0;
        uint32_t index = 0;
        uint32_t count = 0;
        Kind kind = Kind::Void;
        bool stack_backed = false;
    };

    struct Result {
        uint32_t value = 0;
        uint32_t count = 0;
        uint32_t out_value = 0;
        bool has_out = false;
    };

    LinkedEncodingWide(const Module& core, uint32_t declaration);
    LinkedEncodingWide(const LinkedEncodingWide& shared, uint32_t declaration);

    const Method& target() const;
    const Method& dispatch_target(uint32_t receiver, bool virtual_call) const;
    const Image& image() const;
    size_t bytes() const;

    using Resource = std::function<uint32_t(const Module&, uint32_t)>;
    Result execute(uint32_t receiver, bool virtual_call, const Operand* args, size_t arg_count,
                   Bytes& bytes, Chars& chars, StringPool& strings, FrameBlocks* blocks,
                   uint64_t& budget, uint32_t depth, const LinkedManifest::Trace& trace,
                   const Resource& resource) const;

private:
    struct Program;
    std::shared_ptr<const Program> program_;
    uint32_t root_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
