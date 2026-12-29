#ifndef NOVACLR_VM_TYPED_LINKED_BUFFERED_STREAM_H
#define NOVACLR_VM_TYPED_LINKED_BUFFERED_STREAM_H

#include "interp/execute.h"
#include "vm/typed/binary.h"
#include "vm/typed/io_record.h"
#include "vm/typed/strings.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace novaclr::vm::typed {

// Original .NET 10 CoreLib System.IO.BufferedStream & System.IO.Stream
// verification and execution, supporting both built-in streams (MemoryStream,
// Stream.Null, nested BufferedStream) and custom derived Stream subclasses.
class LinkedBufferedStream final {
public:
    struct CoreGraph;

    enum class EntryKind : uint8_t {
        CtorDefault,
        CtorSized,
        GetUnderlyingStream,
        GetBufferSize,
        GetCanRead,
        GetCanWrite,
        GetCanSeek,
        GetLength,
        GetPosition,
        SetPosition,
        Flush,
        ReadArray,
        ReadSpan,
        ReadByte,
        WriteArray,
        WriteSpan,
        WriteByte,
        Seek,
        SetLength,
        CopyToDefault,
        CopyToSized,
        Close,
        Dispose,
        ReadExactlySpan,
        ReadExactlyArray,
        ReadAtLeastSpan,
        StreamReadSpan,
        StreamWriteSpan,
        StreamReadByte,
        StreamWriteByte,
        StreamCopyToSized,
        Count
    };

    enum class StreamSlot : uint8_t {
        GetCanRead,
        GetCanWrite,
        GetCanSeek,
        GetLength,
        GetPosition,
        SetPosition,
        Flush,
        ReadArray,
        ReadSpan,
        ReadByte,
        WriteArray,
        WriteSpan,
        WriteByte,
        Seek,
        SetLength,
        CopyToSized,
        Close,
        Dispose,
        DisposeBool
    };

    struct Fault {
        const char* reason = nullptr;
        std::u16string parameter;
        std::u16string message;
        int64_t actual = 0;
        bool has_actual = false;
        uint32_t hresult = 0;
        uint8_t arity = 0;
        uint32_t raised_id = 0;  // Non-zero when a callback already raised a managed exception.
    };

    // Pack a Stream reference: 0 = null, bit 32 = 1 for Kind::Object subclass, 0 for Kind::IoRecord.
    static constexpr uint64_t object_bit = uint64_t{1} << 32;
    static constexpr uint64_t pack_stream(uint32_t id, bool is_object) noexcept {
        return id ? ((is_object ? object_bit : 0u) | uint64_t{id}) : 0u;
    }
    static constexpr bool is_object_stream(uint64_t ref) noexcept { return (ref & object_bit) != 0; }
    static constexpr uint32_t unpack_stream(uint64_t ref) noexcept { return static_cast<uint32_t>(ref); }

    struct Instance {
        uint64_t stream = 0;      // _stream
        uint32_t buffer = 0;      // _buffer (Bytes handle)
        int32_t buffer_size = 0;  // _bufferSize
        int32_t read_pos = 0;     // _readPos
        int32_t read_len = 0;     // _readLen
        int32_t write_pos = 0;    // _writePos
    };

    struct Runtime {
        std::map<uint32_t, Instance> instances;
    };

    struct SpanArg {
        uint32_t handle = 0;
        uint32_t offset = 0;
        uint32_t length = 0;
        bool stack_backed = false;
    };

    struct CallArgs {
        uint64_t stream = 0;
        uint32_t arr = 0;
        int64_t i0 = 0;
        int32_t i1 = 0;
        SpanArg span{};
    };

    struct CallResult {
        int64_t i64 = 0;
        uint64_t stream = 0;
        bool threw = false;
        Fault fault{};
        uint32_t error_status = 0;
        const char* error_reason = nullptr;
    };

    struct Host {
        std::function<uint8_t(uint32_t block, uint32_t offset)> read_stack;
        std::function<void(uint32_t block, uint32_t offset, uint8_t value)> write_stack;
        std::function<uint32_t(uint32_t block)> stack_size;
        std::function<bool(uint32_t obj, StreamSlot slot)> has_override;
        std::function<void(const Method& caller, const Instruction& site, const Method& slot_method,
                           uint32_t obj, StreamSlot slot, const CallArgs& args, CallResult& out)> invoke_override;
        std::function<void(uint32_t stream_id, StreamSlot slot, const CallArgs& args, CallResult& out)> invoke_builtin;
        std::function<std::u16string(uint64_t stream_ref)> stream_name;
        std::function<void(const Method& caller, const Instruction& site,
                           const Method& callee, const char* kind)> on_event;
    };

    static std::shared_ptr<const CoreGraph> build_graph(const Module& core);

    LinkedBufferedStream(std::shared_ptr<const CoreGraph> graph, EntryKind kind,
                         Type owner, Signature signature, uint32_t legacy_op);

    const Image& image() const;
    const Method& target() const;
    const Signature& signature() const { return signature_; }
    Type owner() const { return owner_; }
    uint32_t legacy_op() const { return legacy_op_; }
    EntryKind kind() const { return kind_; }
    bool is_ctor() const {
        return kind_ == EntryKind::CtorDefault || kind_ == EntryKind::CtorSized;
    }
    size_t bytes() const;

    [[nodiscard]] interp::Result execute(Bytes& bytes, StringPool& strings, Runtime& runtime,
                                         const Host& host, uint64_t receiver, const CallArgs& args,
                                         const interp::Options& options, Fault* fault,
                                         CallResult* out = nullptr) const;

private:
    std::shared_ptr<const CoreGraph> graph_;
    EntryKind kind_;
    Type owner_;
    Signature signature_;
    uint32_t legacy_op_;
};

}  // namespace novaclr::vm::typed

#endif
