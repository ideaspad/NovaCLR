#ifndef NOVACLR_VM_TYPED_LINKED_CRYPTO_H
#define NOVACLR_VM_TYPED_LINKED_CRYPTO_H

#include "vm/typed/binary.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

class StringPool;

// Executes original .NET 10.0.14 System.Security.Cryptography + System.Private.CoreLib
// IL for CryptographicOperations.{FixedTimeEquals,ZeroMemory} and
// RandomNumberGenerator.{Fill,GetInt32(int),GetInt32(int,int)}, with a single
// controlled OS boundary at Interop+BCrypt::BCryptGenRandom (audited as service).
class LinkedCrypto final {
public:
    enum class Entry : uint8_t {
        FixedTimeEquals,
        ZeroMemory,
        Fill,
        GetInt32One,
        GetInt32Two,
    };

    static bool candidate(const Call& call) {
        if (call.builtin != Builtin::Binary) return false;
        const auto op = binary_operation_kind(call.id);
        return op == BinaryOp::FixedTimeEquals || op == BinaryOp::ClearSensitive;
    }

    struct View {
        uint32_t count = 0;
        bool writable = false;
        std::function<uint8_t(uint32_t)> read;
        std::function<void(uint32_t, uint8_t)> write;
    };

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
    };

    using Trace = std::function<void(const Image&, const Method&, const Instruction&,
                                     const Image&, const Method&, const char*)>;
    using Resource = std::function<uint32_t(const Module&, const Image&, uint32_t)>;

    LinkedCrypto(const Module& crypto, const Module& core, uint32_t declaration);

    const Method& target() const;
    const Image& image() const;
    const Image& core_image() const;
    Entry entry() const;
    Signature signature() const;
    size_t bytes() const;

    uint32_t execute(const View* views, uint32_t arg0, uint32_t arg1,
                     StringPool& strings, uint64_t& budget, uint32_t depth,
                     const Trace& trace, const Resource& resource) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
