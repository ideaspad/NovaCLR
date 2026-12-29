#ifndef NOVACLR_VM_TYPED_LINKED_BINARY_IO_H
#define NOVACLR_VM_TYPED_LINKED_BINARY_IO_H

#include "vm/typed/linked_byte_move.h"
#include "vm/typed/numbers.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

namespace binary_io_il { struct Runner; }

class Bytes;
class Chars;
class StringPool;

namespace io_record {
class BinaryStreams;
class MemoryStreams;
}

// Executes original .NET 10.0.14 System.Private.CoreLib IL for
// System.IO.BinaryReader and System.IO.BinaryWriter over MemoryStream and
// Stream.Null without substituting C++ algorithms for ordinary BCL IL.
class LinkedBinaryIO final {
public:
    struct Request {
        uint32_t token = 0;
        bool writer = false;
        bool ctor = false;
        bool dispose_interface = false;
        std::string name;
        Type receiver{};
        Signature signature{};
        std::vector<uint8_t> raw_signature;
    };

    struct Arg {
        Kind kind = Kind::Void;
        uint64_t bits = 0;
        uint32_t span_offset = 0;
        uint32_t span_length = 0;
        bool span_stack = false;
        bool span_readonly = false;
        std::vector<uint8_t>* span_storage = nullptr;
    };

    struct Failure : ir::Error {
        std::u16string message;
        std::u16string parameter;
        std::u16string actual;
        uint32_t hresult = 0;
        bool has_message = false;
        bool has_actual = false;
    };

    using Observer = std::function<void(const Image&, const Method&, const Instruction&,
                                        const Method&, const char*)>;

    struct Host {
        io_record::BinaryStreams& binary;
        io_record::MemoryStreams& streams;
        Bytes& bytes;
        Chars& chars;
        StringPool& strings;
        std::function<uint32_t()> empty_bytes;
        Observer trace;
    };

    static bool parse_request(const Module& source, uint32_t token, Request& out);

    LinkedBinaryIO(const Module& core, uint32_t entry_method_token, const Request& request);
    ~LinkedBinaryIO();

    const Image& image() const;
    const Method& target() const;
    const Signature& signature() const;
    Type receiver() const;
    bool writer() const;
    bool constructs() const;
    bool matches(const Call& call, uint32_t token) const;
    size_t bytes() const;

    Number execute(Host& host, uint32_t receiver, const std::vector<Arg>& args,
                   uint64_t& budget, uint32_t depth) const;

private:
    friend struct binary_io_il::Runner;
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
