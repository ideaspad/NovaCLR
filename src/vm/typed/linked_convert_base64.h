#ifndef NOVACLR_VM_TYPED_LINKED_CONVERT_BASE64_H
#define NOVACLR_VM_TYPED_LINKED_CONVERT_BASE64_H

#include "vm/typed/linked_manifest.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

class Bytes;
class Chars;
class LinkedArrayEmpty;
class StringPool;

// Bound CoreLib System.Convert Base64 graph (all 12 Base64 encoding/decoding
// overloads) executed from verified original .NET 10.0.14 CoreLib IL.
class LinkedConvertBase64 {
public:
    class Shared;

    struct ByteView {
        uint32_t length = 0;
        std::function<uint8_t(uint32_t)> read;
        std::function<void(uint32_t, uint8_t)> write;
    };

    struct CharView {
        uint32_t handle = 0;
        uint32_t offset = 0;
        uint32_t length = 0;
        bool read_only = true;
    };

    struct Input {
        uint32_t handle = 0;     // byte[], char[], or string first argument
        uint32_t secondary = 0;  // char[] fourth argument (ToBase64CharArray)
        uint32_t first = 0;      // offset / offsetIn
        uint32_t second = 0;     // length
        uint32_t third = 0;      // offsetOut
        uint32_t options = 0;    // Base64FormattingOptions
        ByteView source_bytes;   // ReadOnlySpan<byte>
        ByteView dest_bytes;     // Span<byte>
        CharView source_chars;   // ReadOnlySpan<char>
        CharView dest_chars;     // Span<char>
    };

    struct Host {
        StringPool& strings;
        Bytes& bytes;
        Chars& chars;
        uint64_t& budget;
        uint32_t depth = 0;
        std::function<uint32_t(const Module&, uint32_t)> resource;
        std::function<uint32_t(const LinkedArrayEmpty&)> array_empty;
        std::function<uint32_t(uint32_t)> allocate_bytes;
        std::function<int32_t(uint32_t)> read_out;
        std::function<void(uint32_t, int32_t)> write_out;
        std::function<void(const Method&, const Instruction&, const Method&, const char*)> trace;
        std::function<void(const Method&, uint32_t)> trace_throw;
    };

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
    };

    enum class ResultKind : uint8_t { String, ByteArray, Int32, Boolean };

    static bool candidate(const Call& call);
    static std::shared_ptr<const Shared> share(const Module& core);

    LinkedConvertBase64(std::shared_ptr<const Shared> shared, uint32_t entry_token);
    ~LinkedConvertBase64() = default;

    const metadata::Image& image() const;
    const Method& target() const;
    ResultKind result_kind() const;
    size_t size_bytes() const;
    bool matches_call(const Call& call) const;
    uint32_t execute(const Input& input, Host& host) const;

private:
    std::shared_ptr<const Shared> shared_;
    uint32_t root_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
