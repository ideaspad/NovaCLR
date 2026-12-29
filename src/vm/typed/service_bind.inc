// Configuration only. No transport operation, ambient proxy or credential
// provider is bound here.
constexpr uint32_t service_operation_flag = 0x1000000u;
namespace service {
using namespace service_option;
using exception_catalog::Scope::NetPrimitives;
using network_option::SocketsConfig;
using network_option::HttpClientConfig;

enum class Operation : uint32_t {
    Decompression, SslProtocols, Revocation, Certificates, RequestLimit, Cookies, ProxyValue, SslOptions,
    Connect, Expect, PingDelay, PingTimeout, PingPolicy, Idle, Lifetime, Drain,
    Base, Policy, ResponseLimit, Timeout, Address, Local, List,
    Create, WithPort, Dispose, GetProxy, IsBypassed
};
enum class Format {
    Bool, Long, Texts, Uri, Time, Methods, Policy, Ping, Certificate, Protocol, ProxyRef, Container, Ssl
};
struct Property { uint32_t owner; View name; Operation op; Format format; };
constexpr Property properties[] = {
    {HttpClientConfig, "AutomaticDecompression", Operation::Decompression, Format::Methods},
    {HttpClientConfig, "SslProtocols", Operation::SslProtocols, Format::Protocol},
    {HttpClientConfig, "CheckCertificateRevocationList", Operation::Revocation, Format::Bool},
    {HttpClientConfig, "ClientCertificateOptions", Operation::Certificates, Format::Certificate},
    {HttpClientConfig, "MaxRequestContentBufferSize", Operation::RequestLimit, Format::Long},
    {HttpClientConfig, "CookieContainer", Operation::Cookies, Format::Container},
    {HttpClientConfig, "Proxy", Operation::ProxyValue, Format::ProxyRef},
    {SocketsConfig, "AutomaticDecompression", Operation::Decompression, Format::Methods},
    {SocketsConfig, "CookieContainer", Operation::Cookies, Format::Container},
    {SocketsConfig, "Proxy", Operation::ProxyValue, Format::ProxyRef},
    {SocketsConfig, "SslOptions", Operation::SslOptions, Format::Ssl},
    {SocketsConfig, "ConnectTimeout", Operation::Connect, Format::Time},
    {SocketsConfig, "Expect100ContinueTimeout", Operation::Expect, Format::Time},
    {SocketsConfig, "KeepAlivePingDelay", Operation::PingDelay, Format::Time},
    {SocketsConfig, "KeepAlivePingTimeout", Operation::PingTimeout, Format::Time},
    {SocketsConfig, "KeepAlivePingPolicy", Operation::PingPolicy, Format::Ping},
    {SocketsConfig, "PooledConnectionIdleTimeout", Operation::Idle, Format::Time},
    {SocketsConfig, "PooledConnectionLifetime", Operation::Lifetime, Format::Time},
    {SocketsConfig, "ResponseDrainTimeout", Operation::Drain, Format::Time},
    {Client, "BaseAddress", Operation::Base, Format::Uri},
    {Client, "DefaultVersionPolicy", Operation::Policy, Format::Policy},
    {Client, "MaxResponseContentBufferSize", Operation::ResponseLimit, Format::Long},
    {Client, "Timeout", Operation::Timeout, Format::Time},
    {Proxy, "Address", Operation::Address, Format::Uri},
    {Proxy, "BypassProxyOnLocal", Operation::Local, Format::Bool},
    {Proxy, "BypassList", Operation::List, Format::Texts}
};

bool match(Shape& shape, Format format, Type& type) {
    type = integer;
    const auto named = [&](uint8_t tag, View name, View ns, View assembly) {
        uint32_t ref = 0;
        return shape.take({tag}) && shape.type_ref(ref) &&
               assembly_type_ref(shape.module(), ref & 0xffffffu, name, ns, assembly);
    };
    switch (format) {
    case Format::Bool: return shape.end({2});
    case Format::Long: type = {Kind::I64}; return shape.end({10});
    case Format::Texts: type = {Kind::StringArray}; return shape.end({0x1d, 14});
    case Format::Time:
        type = {Kind::TimeSpan};
        return shape.take({0x11}) && shape.runtime("TimeSpan") && shape.end();
    case Format::Uri:
        type = uri;
        return shape.take({0x12}) && shape.runtime("Uri") && shape.end();
    case Format::Methods: return named(0x11, "DecompressionMethods", "System.Net", NetPrimitives) && shape.end();
    case Format::Policy: return named(0x11, "HttpVersionPolicy", http_namespace, http) && shape.end();
    case Format::Ping: return named(0x11, "HttpKeepAlivePingPolicy", http_namespace, http) && shape.end();
    case Format::Certificate: return named(0x11, "ClientCertificateOption", http_namespace, http) && shape.end();
    case Format::Protocol:
        return named(0x11, "SslProtocols", "System.Security.Authentication", NetPrimitives) && shape.end();
    case Format::ProxyRef:
        type = {Kind::IoRecord, ProxyInterface};
        return named(0x12, "IWebProxy", "System.Net", NetPrimitives) && shape.end();
    case Format::Container:
        type = {Kind::IoRecord, network_option::Jar};
        return named(0x12, "CookieContainer", "System.Net", NetPrimitives) && shape.end();
    case Format::Ssl:
        type = {Kind::IoRecord, network_option::ClientSsl};
        return named(0x12, "SslClientAuthenticationOptions", "System.Net.Security",
                     exception_catalog::Scope::NetSecurity) && shape.end();
    }
    return false;
}

bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1) return false;
    const auto row = request.parent >> 3;
    auto owner = service_option::identity(request.module, row);
    if (!owner) {
        owner = network_option::identity(request.module, row);
        if (!handler(owner)) return false;
    }
    const auto name = request.name;
    auto s = request.shape;
    const auto emit = [&](Operation op, Type output, std::initializer_list<Type> inputs) {
        result = {{output, inputs, true}, {Kind::IoRecord, owner}, request.token,
                  name == ".ctor" ? Builtin::IPAddressCtor : Builtin::Uri,
                  ip_operation_flag | service_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    if (name == ".ctor") {
        if ((owner == Proxy || owner == Client) && s.end({0x20, 0, 1}))
            return emit(Operation::Create, {}, {});
        if (owner == Client || owner == Invoker) {
            const bool dispose = s.take({0x20, 2, 1, 0x12});
            uint32_t ref = 0;
            if ((!dispose && !s.take({0x20, 1, 1, 0x12})) || !s.type_ref(ref) ||
                service_option::identity(request.module, ref & 0xffffffu) != service_option::Handler) return false;
            constexpr Type input{Kind::IoRecord, service_option::Handler};
            if (dispose) return s.end({2}) && emit(Operation::Create, {}, {input, integer});
            return s.end() && emit(Operation::Create, {}, {input});
        }
        if (owner != Proxy) return false;
        if (s.end({0x20, 2, 1, 14, 8})) return emit(Operation::WithPort, {}, {text, integer});
        for (uint8_t count = 1; count <= 3; ++count) {
            if (!s.take({0x20, count, 1})) continue;
            Type first = text;
            if (!s.take({14})) {
                if (!s.take({0x12}) || !s.runtime("Uri")) return false;
                first = uri;
            }
            if (count == 1) return s.end() && emit(Operation::Create, {}, {first});
            if (count == 2) return s.end({2}) && emit(Operation::Create, {}, {first, integer});
            return s.end({2, 0x1d, 14}) && emit(Operation::Create, {}, {first, integer, {Kind::StringArray}});
        }
        return false;
    }
    if (name == "Dispose" && (owner == Invoker || owner == service_option::Handler) && s.end({0x20, 0, 1}))
        return emit(Operation::Dispose, {}, {});
    if ((owner == Proxy || owner == ProxyInterface) && (name == "GetProxy" || name == "IsBypassed")) {
        const bool get = name == "GetProxy";
        if (get ? !(s.take({0x20, 1, 0x12}) && s.runtime("Uri")) : !s.take({0x20, 1, 2})) return false;
        return s.take({0x12}) && s.runtime("Uri") && s.end() &&
               emit(get ? Operation::GetProxy : Operation::IsBypassed, get ? uri : integer, {uri});
    }
    const bool set = name.substr(0, 4) == "set_";
    if (!set && name.substr(0, 4) != "get_") return false;
    for (const auto& property : properties) {
        if (owner != property.owner || property.name != name.substr(4)) continue;
        if (set ? !s.take({0x20, 1, 1}) : !s.take({0x20, 0})) return false;
        Type type;
        if (!match(s, property.format, type)) return false;
        return set ? emit(property.op, {}, {type}) : emit(property.op, type, {});
    }
    return false;
}
} // namespace service
