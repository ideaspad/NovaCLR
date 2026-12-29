#ifndef NOVACLR_VM_TYPED_SERVICE_OPTION_H
#define NOVACLR_VM_TYPED_SERVICE_OPTION_H

#include "vm/typed/network_option.h"

namespace novaclr::vm::typed::service_option {

enum Owner : uint32_t { Proxy = 500, ProxyInterface, Client, Handler, Invoker };
inline constexpr auto http =
    "System.Net.Http, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr auto http_namespace = "System.Net.Http";

inline bool valid(uint32_t owner) { return owner >= Proxy && owner <= Invoker; }

inline uint32_t identity(const Module& module, uint32_t row) {
    using exception_catalog::Scope::NetPrimitives;
    constexpr auto proxy =
        "System.Net.WebProxy, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    if (assembly_type_ref(module, row, "WebProxy", "System.Net", proxy)) return Proxy;
    if (assembly_type_ref(module, row, "IWebProxy", "System.Net", NetPrimitives)) return ProxyInterface;
    if (assembly_type_ref(module, row, "HttpClient", http_namespace, http)) return Client;
    if (assembly_type_ref(module, row, "HttpMessageHandler", http_namespace, http)) return Handler;
    if (assembly_type_ref(module, row, "HttpMessageInvoker", http_namespace, http)) return Invoker;
    return 0;
}

inline bool handler(uint32_t owner) {
    return owner == network_option::HttpClientConfig || owner == network_option::SocketsConfig;
}

inline bool assignable(Type expected, Type actual) {
    if (actual.kind == Kind::Null || expected == actual) return true;
    if (actual.kind != Kind::IoRecord) return false;
    return (expected.token == ProxyInterface && actual.token == Proxy) ||
           (expected.token == Invoker && actual.token == Client) ||
           (expected.token == Handler && handler(actual.token));
}

} // namespace novaclr::vm::typed::service_option
#endif
