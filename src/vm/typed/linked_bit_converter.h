#ifndef NOVACLR_VM_TYPED_LINKED_BIT_CONVERTER_H
#define NOVACLR_VM_TYPED_LINKED_BIT_CONVERTER_H

#include "metadata/member_ref.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Identifies which scalar payload width/format a BitConverter entry uses.
enum class BitValueKind : uint8_t {
    None,
    Bool,
    Char,
    Int16,
    UInt16,
    Int32,
    UInt32,
    Int64,
    UInt64,
    Single,
    Double,
    Half,
    Int128,
    UInt128
};

struct BitConverterRequest {
    Signature signature;
    std::string_view name;
    BitValueKind value_kind = BitValueKind::None;
    uint8_t mode = 0; // 0=GetBytes, 1=TryWriteBytes, 2=ToArray, 3=ToSpan, 4=ToString
};

// Borrowed byte array or span window valid only during one invocation.
struct BitByteBuffer {
    uint32_t id = 0;
    uint32_t length = 0;
    bool writable = false;
    std::function<uint8_t(uint32_t)> read;
    std::function<void(uint32_t, uint8_t)> write;
};

struct BitScalar {
    uint64_t lo = 0;
    uint64_t hi = 0;
};

struct BitConverterHost {
    std::function<BitByteBuffer(int32_t)> alloc_bytes;
    std::function<uint32_t(const std::u16string&)> publish_string;
    std::function<uint32_t(const Module&, const Method&, uint32_t, const std::u16string&)> resource;
    std::function<uint32_t(const std::u16string&)> intern;
    std::function<uint32_t(uint32_t, uint32_t, uint32_t)> format_two;
    std::function<uint32_t(uint32_t, uint32_t, uint32_t, uint32_t)> format_three;
    std::function<uint32_t(const Method&, uint32_t, const char*, uint32_t, uint32_t, uint8_t, uint32_t)> make_exception;
    std::function<void(const Method&, uint32_t, uint32_t)> raise;
};

struct BitConverterResult {
    Kind kind = Kind::Void;
    uint64_t lo = 0;
    uint64_t hi = 0;
};

// Public System.BitConverter byte[]/Span/ReadOnlySpan/ToString candidates
// eligible for original .NET 10.0.14 CoreLib IL.
bool linked_bit_converter_candidate(const metadata::MemberIdentity& ref);
bool linked_bit_converter_request(const Module& source, uint32_t token, BitConverterRequest& request);

class LinkedBitConverter final {
public:
    using Audit = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);

    LinkedBitConverter(const Module& core, const Method& method, const BitConverterRequest& request);
    const BitConverterRequest& request() const;
    const Function& root() const;
    size_t bytes() const;
    size_t frame_bytes() const;
    BitConverterResult invoke(const BitByteBuffer* buffer, BitScalar scalar,
                              uint32_t start, uint32_t length,
                              uint64_t& budget, uint32_t depth,
                              Audit audit, const BitConverterHost& host) const;

private:
    struct Graph;
    struct Run;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
