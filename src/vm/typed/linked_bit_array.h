#ifndef NOVACLR_VM_TYPED_LINKED_BIT_ARRAY_H
#define NOVACLR_VM_TYPED_LINKED_BIT_ARRAY_H

#include "vm/typed/bit_collections.h"
#include "vm/typed/linked_manifest.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

// Original .NET 10.0.14 System.Collections.BitArray (defined in CoreLib,
// forwarded by System.Collections.dll). All public constructors and methods
// (except GetEnumerator, which stays synced with bit_states_) execute genuine
// CoreLib IL with static metadata/bytecode validation and zero native fallback.
class LinkedBitArray final {
public:
    static bool candidate(const Call& call) {
        return call.builtin == Builtin::BitCollections &&
               call.owner.kind == Kind::PackedBits &&
               call.id != static_cast<uint32_t>(BitCollectionOp::Cursor);
    }

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        int32_t actual = 0;
        bool has_actual = false;
    };

    enum class ArrayKind : uint8_t { Null, Byte, Int, Bool, Object, Matrix };
    struct ArrayHandle {
        uint32_t id = 0;
        ArrayKind kind = ArrayKind::Null;
    };

    struct Host {
        std::function<uint32_t()> alloc_bit_array;
        std::function<uint32_t(uint32_t)> get_array;
        std::function<void(uint32_t, uint32_t)> set_array;
        std::function<int32_t(uint32_t)> get_length;
        std::function<void(uint32_t, int32_t)> set_length;
        std::function<int32_t(uint32_t)> get_version;
        std::function<void(uint32_t, int32_t)> set_version;
        std::function<uint32_t()> empty_byte_array;
        std::function<uint32_t(int32_t)> new_byte_array;
        std::function<uint32_t(ArrayHandle)> array_length;
        std::function<int32_t(ArrayHandle)> array_rank;
        std::function<uint8_t(ArrayHandle, uint32_t)> read_byte;
        std::function<void(ArrayHandle, uint32_t, uint8_t)> write_byte;
        std::function<uint32_t(const Module&, uint32_t)> resource;
    };

    struct Program;
    static std::shared_ptr<const Program> compile(const Module& core, uint32_t bit_array_type);

    LinkedBitArray(std::shared_ptr<const Program> program, uint32_t declaration);
    const Method& target() const;
    const Image& image() const;
    size_t bytes() const;
    size_t program_bytes() const;
    bool constructs() const;
    bool returns_object() const;
    bool returns_void() const;

    struct CallArg {
        uint32_t id = 0;
        ArrayKind array_kind = ArrayKind::Null;
        bool is_bit_array = false;
    };

    struct Outcome {
        uint32_t bits = 0;
        bool is_object = false;
    };

    Outcome execute(uint32_t receiver, const CallArg* args, size_t arg_count,
                    StringPool& strings, uint64_t& budget, uint32_t depth,
                    const Host& host, const LinkedManifest::Trace& trace) const;

private:
    std::shared_ptr<const Program> program_;
    uint8_t root_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
