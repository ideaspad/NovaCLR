#ifndef NOVACLR_VM_TYPED_LINKED_SHA_HASH_H
#define NOVACLR_VM_TYPED_LINKED_SHA_HASH_H

#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace novaclr::vm::typed {

class Bytes;
class StringPool;

// Executes original .NET 10.0.14 System.Security.Cryptography.dll IL for
// SHA256/SHA512 HashData and TryHashData down to authentic OS CNG bcrypt.dll
// service boundaries.
class LinkedShaHash final {
public:
    enum class Entry : uint8_t {
        Sha256HashArray,
        Sha256HashSpan,
        Sha256HashInto,
        Sha256TryHash,
        Sha512HashArray,
        Sha512HashSpan,
        Sha512HashInto,
        Sha512TryHash,
        Count
    };

    struct Request {
        Entry entry = Entry::Count;
        Signature signature{};
    };

    static bool parse(const Module& source, uint32_t token, Request& request);

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        int32_t hresult = 0;
    };

    struct Input {
        Kind kind = Kind::Void;
        uint32_t id = 0;
        uint32_t count = 0;
        bool writable = false;
        std::function<void(uint32_t offset, uint8_t* dst, uint32_t len)> read_bytes;
        std::function<void(uint32_t offset, const uint8_t* src, uint32_t len)> write_bytes;
    };

    struct Output {
        uint32_t value = 0;
        int32_t bytes_written = 0;
    };

    // Null event records physical opcode visits; non-null records enter/return/unwind/service/throw.
    using Trace = std::function<void(const Image&, const Method&, const Instruction&, const Method&, const char*)>;

    LinkedShaHash(const Module& crypto, const Module& core, uint32_t declaration, const Request& request);
    Entry entry() const;
    const Method& target() const;
    const Image& image() const;
    const Signature& signature() const;
    size_t bytes() const;

    Output execute(const std::vector<Input>& inputs, Bytes& bytes, StringPool& strings,
                   uint64_t& budget, uint32_t depth, const Trace& trace) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
