#ifndef NOVACLR_VM_TYPED_URI_VALUE_H
#define NOVACLR_VM_TYPED_URI_VALUE_H

#include "bcl/net10/uri/uri.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <array>
#include <map>
#include <vector>

namespace novaclr::vm::typed {

class StringPool;
class AppDomainState;
class Bytes;
namespace io_record { class MemoryStreams; }
constexpr uint32_t mail_operation_base = 0x110700u;
namespace io_record { class MemoryStreams; }
constexpr uint32_t content_operation_base = 0x110500u;
bool bind_uri_field(const Module& module, uint32_t token, Call& result);
bool bind_uri_value(const BindingRequest& request, Call& result);
bool bind_constrained_ip_network(const Module& module, uint32_t token, uint32_t constraint, Call& result);
constexpr uint32_t ip_operation_flag = 0x10000u;

// Store both families in network order. IPv4 occupies the low four octets
// with a zero prefix, so address conversion does not depend on host endian.
struct IpValue {
    std::array<uint8_t, 16> octets{};
    uint32_t scope = 0;
    bool ipv6 = false;
};

struct UriFailure {
    const char* type;
    std::u16string_view parameter;
};

// Values are image-local, bounded and independent of network services.
class UriValues final {
public:
    using Arguments = std::array<Number, 5>;
    // The adapter writes checked ref/out slots back only after a successful invocation.
    Number field(const Call& call, StringPool& strings);
    Number invoke_mail(const Call& call, uint32_t receiver, const Arguments& args,
                       StringPool& strings, Bytes& bytes, io_record::MemoryStreams& streams);
    Number content_list(uint32_t code, uint32_t receiver, const Arguments& args, StringPool& strings);
    Number http_version(uint32_t index, AppDomainState& domain);
    Number invoke(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings);
    Number invoke_content(const Call& call, uint32_t receiver, const Arguments& args,
                          StringPool& strings, Bytes& bytes, io_record::MemoryStreams& streams,
                          uint32_t offset, uint32_t count);
    Number invoke_address(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings,
                          Bytes& bytes, uint32_t offset, uint32_t count);
    uint32_t endpoint_string(uint32_t receiver, StringPool& strings) const;
    uint32_t socket_text(uint32_t id, StringPool& strings, const Bytes& bytes) const;
    bool socket_equal(uint32_t left, uint32_t right, const Bytes& bytes) const;
    uint32_t socket_hash(uint32_t id, const Bytes& bytes) const;
    uint32_t physical_text(uint32_t id, StringPool& strings, const Bytes& bytes) const;
    bool physical_equal(uint32_t left, uint32_t right, const Bytes& bytes) const;
    uint32_t physical_hash(uint32_t id, const Bytes& bytes) const;
    uint32_t endpoint_hash(uint32_t receiver, const StringPool& strings) const;
    bool endpoint_equal(uint32_t left, uint32_t right, const StringPool& strings) const;
    uint32_t address_string(uint32_t receiver, StringPool& strings) const;
    uint32_t address_hash(uint32_t receiver) const;
    bool address_equal(uint32_t left, uint32_t right) const;
    uint32_t method_string(uint32_t id) const;
    bool method_equal(uint32_t left, uint32_t right, const StringPool& strings) const;
    uint32_t method_hash(uint32_t id, const StringPool& strings) const;
    uint32_t cookie_string(uint32_t id, StringPool& strings) const;
    uint32_t header_string(uint32_t id, StringPool& strings) const;
    uint32_t header_hash(uint32_t id, const StringPool& strings) const;
    bool header_equal(uint32_t left, uint32_t right, const StringPool& strings) const;
    uint32_t cookie_hash(uint32_t id, const StringPool& strings) const;
    bool cookie_equal(uint32_t left, uint32_t right, const StringPool& strings) const;
    uint32_t describe(uint32_t receiver, StringPool& strings) const;
    uint32_t describe_builder(uint32_t receiver, StringPool& strings) const;
    uint32_t builder_uri(uint32_t receiver, StringPool& strings);
    bool equal(uint32_t left, uint32_t right) const;
    uint32_t hash(uint32_t receiver) const;

private:
    struct Entry {
        bcl::net10::HttpUri value;
        uint32_t original;
        bool user_escaped;
        std::u16string relative;
        bool absolute() const { return !value.scheme().empty(); }
    };
    const Entry& get(uint32_t id) const;
    Number publish_relative(uint32_t original, const StringPool& strings);
    Number publish(bcl::net10::HttpUri value, uint32_t original, bool user_escaped = false);
    // Mutable state refers only to image-owned strings and immutable snapshots.
    // All edits invalidate the cached Uri without changing earlier snapshots.
    struct Builder {
        uint32_t scheme, host, port, path, query, fragment, user, password;
        uint32_t cached;
    };
    Builder builder_parts(const bcl::net10::HttpUri& value, StringPool& strings) const;
    Number invoke_builder(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings);
    std::vector<Builder> builders_;
    // A host string denotes a DnsEndPoint. IPEndPoint retains its address
    // handle so subsequent address mutations remain visible through aliases.
    struct Endpoint {
        uint32_t address, host, port, family;
    };
    const Endpoint& endpoint(uint32_t id) const;
    Number publish_endpoint(Endpoint value);
    Number invoke_endpoint(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings);
    Number numeric_address(uint64_t bits);
    std::vector<Endpoint> endpoints_;
    struct SocketBuffer { uint32_t buffer, size; };
    std::vector<SocketBuffer> sockets_;
    struct Physical {
        uint32_t buffer;
        mutable uint32_t hash;
        mutable bool hashed;
    };
    std::vector<Physical> physical_;
    Number make_physical(uint32_t buffer);
    uint32_t physical_buffer(uint32_t id) const;
    Number invoke_physical(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings, Bytes& bytes);
    const SocketBuffer& socket_buffer(uint32_t id) const;
    uint32_t make_socket(uint32_t family, uint32_t size, Bytes& bytes);
    Number invoke_socket(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings, Bytes& bytes);
    Number serialize_endpoint(uint32_t receiver, const StringPool& strings, Bytes& bytes);
    Number restore_endpoint(uint32_t receiver, uint32_t input, StringPool& strings, const Bytes& bytes);
    Number invoke_method(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings);
    std::vector<uint32_t> methods_;
    std::array<uint32_t, 10> standard_methods_{};
    std::array<uint32_t, 5> http_versions_{};
    struct NetworkOption {
        uint32_t owner, first, second, local;
        std::array<uint32_t, 11> values{};
        uint64_t created = 0, expires = 0;
    };
    const NetworkOption& cookie_at(uint32_t id) const;
    Number invoke_cookie(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings);
    void trim_cookies(uint32_t receiver, const StringPool& strings, bool reserve = false);
    Number invoke_option(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings);
    std::vector<NetworkOption> options_;
    struct MailLink { uint32_t list, item; };
    std::vector<MailLink> mail_links_;
    struct ServiceState {
        std::array<uint64_t, 23> values{};
        std::array<bool, 23> assigned{};
        uint32_t owned = 0;
        bool disposed = false;
    };
    std::map<uint32_t, ServiceState> services_;
    uint32_t service_child(uint32_t owner, StringPool& strings);
    uint32_t proxy_uri(uint32_t input, bool replace_port, uint32_t port, StringPool& strings);
    bool proxy_bypass(const ServiceState& settings, uint32_t destination, const StringPool& strings) const;
    Number invoke_service(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings);
    // Image-local records retain stable indices, independent of vector relocation.
    struct HttpItem { uint32_t owner, name, value; };
    std::vector<HttpItem> http_items_;
    uint32_t multipart_bytes(uint32_t root, Bytes& bytes, StringPool& strings);
    Number invoke_header_list(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings);
    Number invoke_header_values(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings);
    Number invoke_http_record(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings);
    std::vector<IpValue> addresses_;
    struct Network { uint32_t base, prefix; };
    std::vector<Network> networks_;
    Number make_network(IpValue ip, uint32_t prefix, uint32_t original);
    Network network(uint32_t id);
    Number invoke_network(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings,
                          Bytes& bytes, uint32_t offset, uint32_t count);
    std::array<uint32_t, 5> static_addresses_{};
    std::array<uint32_t, 17> static_schemes_{};
    const IpValue& address(uint32_t id) const;
    Number publish_address(IpValue value);
    std::vector<Entry> entries_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed
#endif
