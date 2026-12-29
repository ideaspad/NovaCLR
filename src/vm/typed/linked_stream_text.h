#ifndef NOVACLR_VM_TYPED_LINKED_STREAM_TEXT_H
#define NOVACLR_VM_TYPED_LINKED_STREAM_TEXT_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

class Bytes;
class Chars;
class StringPool;
namespace io_record {
class MemoryStreams;
class TextStreams;
}  // namespace io_record
namespace stream_text_il { struct Runner; }

class LinkedStreamText final {
public:
    struct Request {
        uint32_t token = 0;
        bool writer = false;          // StreamWriter / TextWriter vs StreamReader / TextReader
        bool base_contract = false;   // MemberRef owner is TextReader / TextWriter (dual-dispatch)
        bool dispose_interface = false; // IDisposable::Dispose
        bool construct = false;
        std::string_view name;
        Type receiver{};
        Signature signature{};
    };

    struct Arg {
        uint64_t bits = 0;
        uint32_t index = 0;
        uint32_t count = 0;
        Kind kind = Kind::Void;
    };

    struct Failure {
        uint32_t status = 6;
        std::string type;
        std::string error_reason;
        std::u16string message;
        std::u16string param;
    };

    struct Host {
        io_record::MemoryStreams* memory = nullptr;
        io_record::TextStreams* text_streams = nullptr;
        Bytes* bytes = nullptr;
        Chars* chars = nullptr;
        StringPool* strings = nullptr;
        uint32_t* encoding_serial = nullptr;
        uint32_t empty_byte_array = 0;
        uint32_t empty_char_array = 0;
    };

    struct Observer {
        std::function<void(const metadata::Image&, uint32_t, const std::string&,
                           uint32_t, uint32_t, const metadata::Image&, uint32_t,
                           const std::string&, const char*)> event;
    };

    LinkedStreamText(const Module& core, uint32_t target_token, const Request& request);
    ~LinkedStreamText();

    static bool parse_request(const Module& source, uint32_t member, Request& out);

    bool constructs() const noexcept { return request_.construct; }
    bool is_writer() const noexcept { return request_.writer; }
    bool is_base_contract() const noexcept { return request_.base_contract; }
    bool is_dispose_interface() const noexcept { return request_.dispose_interface; }
    Type receiver() const noexcept { return request_.receiver; }
    const Signature& signature() const noexcept { return request_.signature; }
    const metadata::Image& image() const noexcept { return core_.image; }
    const metadata::Method& target() const noexcept;
    size_t bytes() const noexcept { return total_bytes_; }

    Arg invoke(Host& host, uint32_t receiver_handle, const std::vector<Arg>& args,
               const Observer* observer, Failure& failure) const;

private:
    friend struct stream_text_il::Runner;
    struct Graph;
    const Module& core_;
    Request request_;
    std::unique_ptr<Graph> graph_;
    size_t total_bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
