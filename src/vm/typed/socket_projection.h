#ifndef NOVACLR_VM_TYPED_SOCKET_PROJECTION_H
#define NOVACLR_VM_TYPED_SOCKET_PROJECTION_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/exception_catalog.h"

namespace novaclr::vm::typed::socket_projection {

inline Type identity(const Module& module, uint32_t row) {
    using exception_catalog::Scope::NetPrimitives;
    constexpr auto sockets = "System.Net.Sockets, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (assembly_type_ref(module, row, "UnixDomainSocketEndPoint", "System.Net.Sockets", sockets))
        return {Kind::UnixEndpoint};
    if (assembly_type_ref(module, row, "SocketAddress", "System.Net", NetPrimitives))
        return {Kind::SocketAddress};
    if (assembly_type_ref(module, row, "IPNetwork", "System.Net", NetPrimitives))
        return {Kind::IPNetwork};
    if (assembly_type_ref(module, row, "PhysicalAddress", "System.Net.NetworkInformation",
                          "System.Net.NetworkInformation, Version=10.0.0.0, Culture=neutral, "
                          "PublicKeyToken=b03f5f7f11d50a3a, Flags=0"))
        return {Kind::PhysicalAddress};
    return {};
}

} // namespace novaclr::vm::typed::socket_projection
#endif
