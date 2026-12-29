#ifndef NOVACLR_VM_TYPED_LINKED_BIG_INTEGER_H
#define NOVACLR_VM_TYPED_LINKED_BIG_INTEGER_H

#include "interp/execute.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

class ArrayStatics;
class Bytes;
class FrameBlocks;
class Storage;

struct BigIntegerRequest {
    uint32_t member_id = UINT32_MAX; // index into big_integer::members
    bool constrained = false;
    Signature signature{};

    static bool supported_member(uint32_t member_id) noexcept;
    static bool parse(const Module& module, uint32_t token, uint32_t constraint, BigIntegerRequest& out);
};

// Executes original .NET 10.0.14 System.Runtime.Numerics.dll and
// System.Private.CoreLib.dll IL for System.Numerics.BigInteger operations.
// Internal uint[] _bits arrays are allocated on NovaCLR's GC Storage heap.
class LinkedBigInteger final {
public:
    struct Program;

    struct TraceEvent {
        const Image* caller_image = nullptr;
        const Method* caller = nullptr;
        const Instruction* site = nullptr;
        const Image* callee_image = nullptr;
        const Method* callee = nullptr;
        const char* kind = nullptr;
    };
    using Trace = std::vector<TraceEvent>;

    struct BigVal {
        int32_t sign = 0;
        uint32_t bits_ref = 0; // GC Storage::array(len) ref, 0 = null
    };

    struct Input {
        enum class Tag : uint8_t {
            I32, I64, Big, ByteArray, ByteSpan, BoxedBig, NullObject, OtherObject
        };
        Tag tag = Tag::I32;
        uint64_t u64 = 0;
        BigVal big{};
        uint32_t id = 0;
        uint32_t index = 0;
        uint32_t count = 0;
        bool stack_backed = false;
    };

    struct Result {
        interp::Result execution{};
        BigVal big{};
        BigVal out_big{};
        uint64_t scalar = 0;
        uint32_t byte_array = 0;
        int32_t out_i32 = 0;
        bool has_out_big = false;
        bool has_out_i32 = false;
        std::u16string message;
        std::u16string parameter;
        int32_t hresult = 0;
        bool has_actual_i32 = false;
        int32_t actual_i32 = 0;
    };

    static std::shared_ptr<const Program> bind_program(const Module& numerics, const Module& core);

    LinkedBigInteger(std::shared_ptr<const Program> program, uint32_t member_id,
                     bool constrained, const Signature& signature);

    const Image& image() const;
    const Method& target() const;
    size_t bytes() const;
    uint32_t member_id() const noexcept { return member_id_; }
    bool constrained() const noexcept { return constrained_; }
    const Signature& signature() const noexcept { return signature_; }
    bool matches(const Call& call, uint32_t token) const;

    Result execute(ArrayStatics& statics, Storage& storage, Bytes& bytes, FrameBlocks& blocks,
                   uint32_t& min_int_bits_ref, const BigVal* receiver,
                   const std::vector<Input>& inputs, const interp::Options& options,
                   Trace* trace) const;

private:
    std::shared_ptr<const Program> program_;
    uint32_t entry_ = 0;
    uint32_t member_id_ = 0;
    bool constrained_ = false;
    Signature signature_{};
};

}  // namespace novaclr::vm::typed

#endif
