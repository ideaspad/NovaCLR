#ifndef NOVACLR_VM_TYPED_THROW_BIND_H
#define NOVACLR_VM_TYPED_THROW_BIND_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

inline constexpr auto trace_identity = "System.Diagnostics.TraceSource, Version=10.0.0.0, Culture=neutral, "
                                        "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline bool trace_listener_type(const Module& module, uint32_t token) {
    return (token >> 24) == 1 && assembly_type_ref(module, token & 0xffffffu,
        "TraceListener", "System.Diagnostics", trace_identity);
}

std::map<uint32_t, uint32_t> trace_listener_targets(const Module& module, bool direct);

bool bind_throw_helper(const BindingRequest& request, Call& result);

}  // namespace novaclr::vm::typed

#endif
