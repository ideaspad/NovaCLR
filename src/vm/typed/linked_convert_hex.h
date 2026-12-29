#ifndef NOVACLR_VM_TYPED_LINKED_CONVERT_HEX_H
#define NOVACLR_VM_TYPED_LINKED_CONVERT_HEX_H

#include "vm/typed/linked_array_empty.h"
#include "vm/typed/linked_manifest.h"
#include "vm/typed/linked_stream_array.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

class Bytes;
class Chars;
class StringPool;

// Execute all 16 System.Convert hexadecimal overloads through the verified
// original .NET 10.0.14 System.Private.CoreLib IL call graph. No raw pointers
// cross the boundary and unpublished strings are discarded on any fault.
class LinkedConvertHex final {
public:
    static bool candidate(const Call& call) {
        return call.builtin == Builtin::ConvertValue &&
               (call.id == 0x20002u || call.id == 0x20003u || call.id == 0x20004u);
    }

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
    };

    enum class ResultKind : uint8_t { String, ByteArray, Boolean, OperationStatus };

    struct ByteView {
        uint32_t length = 0;
        std::function<uint8_t(uint32_t)> read;
        std::function<void(uint32_t, uint8_t)> write;
    };

    struct CharView {
        uint32_t owner = 0;
        uint32_t index = 0;
        uint32_t length = 0;
        bool read_only = true;
    };

    struct Input {
        uint32_t handle = 0;  // String ID or ByteArray ID when applicable.
        uint32_t first = 0;   // offset for (byte[], int, int)
        uint32_t second = 0;  // length for (byte[], int, int)
        ByteView source_bytes{};
        ByteView dest_bytes{};
        CharView source_chars{};
        CharView dest_chars{};
    };

    struct Host {
        StringPool& strings;
        Bytes& bytes;
        Chars& chars;
        uint64_t& budget;
        uint32_t available = 0;
        LinkedManifest::Trace trace;
        std::function<void(const Method&, uint32_t)> trace_throw;
        std::function<void(const Method&, uint32_t, uint32_t, const Method&, const char*)> trace_field;
        std::function<uint32_t(const Module&, uint32_t)> resource;
        std::function<uint32_t(const LinkedArrayEmpty&)> array_empty;
        std::function<uint32_t(uint32_t)> allocate_bytes;
        std::function<int32_t(uint32_t)> read_out;
        std::function<void(uint32_t, int32_t)> write_out;
        std::function<uint32_t&(uint32_t, uint32_t)> closure_slot;
    };

    struct Shared;

    static std::shared_ptr<const Shared> share(const Module& core);
    LinkedConvertHex(const Module& core, uint32_t declaration);
    LinkedConvertHex(std::shared_ptr<const Shared> shared, uint32_t declaration);
    const Method& target() const;
    const Image& image() const;
    size_t bytes() const;
    ResultKind result_kind() const;
    uint32_t expected_arity() const;
    bool matches_call(const Call& call) const;

    uint32_t execute(const Input& input, Host& host) const;

private:
    std::shared_ptr<const Shared> shared_;
    uint8_t root_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
