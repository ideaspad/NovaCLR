#ifndef NOVACLR_VM_TYPED_LINKED_BINARY_H
#define NOVACLR_VM_TYPED_LINKED_BINARY_H

#include "ir/program.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

struct BinaryPrimitiveRequest {
    enum class Op : uint8_t { Reverse, Read, TryRead, Write, TryWrite };

    uint32_t token = 0;
    Op op = Op::Reverse;
    uint8_t tag = 0; // CLI primitive tag or 0x81=Half, 0x82=Int128, 0x83=UInt128
    bool big = false;
    bool core_owner = false; // true only if caller TypeRef explicitly named CoreLib

    bool span_op() const noexcept { return op != Op::Reverse; }
    bool named() const noexcept { return tag >= 0x80; }
    bool needs_runtime() const noexcept { return span_op() || named(); }
    Kind scalar_kind() const noexcept;
    uint32_t width() const noexcept;
    Call binding() const;

    static bool parse(const Module& source, uint32_t token, BinaryPrimitiveRequest& request);
};

// Executes verified original .NET 10.0.14 System.Buffers.Binary.BinaryPrimitives
// IL graphs (ReverseEndianness and Read/TryRead/Write/TryWrite byte-span ops).
// Never caches borrowed span pointers or host memory addresses across calls.
class LinkedBinaryPrimitives final {
public:
    using Observer = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);

    struct Span {
        uint32_t length = 0;
        std::function<uint8_t(uint32_t)> read_byte;
        std::function<void(uint32_t, uint8_t)> write_byte;
    };

    struct Result {
        uint64_t low = 0;
        uint64_t high = 0;
        uint64_t out_low = 0;
        uint64_t out_high = 0;
        bool has_output = false;
    };

    struct Failure : ir::Error {
        std::u16string parameter;
    };

    LinkedBinaryPrimitives(const Module& core, uint32_t owner_rid, const BinaryPrimitiveRequest& request);

    const BinaryPrimitiveRequest& request() const noexcept { return request_; }
    const Method& target() const noexcept { return *nodes_.front().body.method; }
    const Image& image() const noexcept { return *nodes_.front().body.origin; }
    size_t bytes() const noexcept { return bytes_; }
    Call call(uint32_t token) const;

    Result run(const Span& span, uint64_t input_low, uint64_t input_high, uint64_t& budget,
               uint32_t depth, Observer trace = nullptr) const;

private:
    enum class Action : uint8_t {
        None,
        Call,
        Construct,
        LittleEndian,
        SpanLength,
        SpanReference,
        HalfValue,
        WideLower,
        WideUpper,
        ContainsReferences,
        ReadUnaligned,
        WriteUnaligned,
        BitCast,
        NamedRangeException,
        Unreachable,
    };

    struct Edge {
        Action action = Action::None;
        size_t child = 0;
        const Method* callee = nullptr;
    };

    struct Node {
        Function body;
        std::vector<Edge> edges;
        uint8_t element_tag = 0;
    };

    struct Builder;

    BinaryPrimitiveRequest request_;
    std::vector<Node> nodes_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
