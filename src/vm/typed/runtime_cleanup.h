#ifndef NOVACLR_VM_TYPED_RUNTIME_CLEANUP_H
#define NOVACLR_VM_TYPED_RUNTIME_CLEANUP_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::runtime_cleanup {

// TryCode and CleanupCode are nested delegates. Never accept a flattened
// TypeRef with the same name or a delegate in a different runtime scope.
inline std::string_view name(const Module& module, uint32_t token) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 1 || !row || row > tables.count(1)) return {};
    const auto nested = tables.string(tables.get(1, row, 1));
    if (nested != "TryCode" && nested != "CleanupCode") return {};
    if (!tables.string(tables.get(1, row, 2)).empty()) return {};
    const auto parent = tables.get(1, row, 0);
    if ((parent & 3u) != 3 || !runtime_type(module, parent >> 2, "RuntimeHelpers",
                                           "System.Runtime.CompilerServices")) return {};
    return nested;
}

inline Signature invocation(bool cleanup) {
    Signature sig{{}, {{Kind::Object}}, true};
    // Keep the Boolean metadata tag distinct from the normalized I4 stack
    // value when checking the target MethodDef of a constructed delegate.
    if (cleanup) sig.parameters.push_back({Kind::I32, 2});
    return sig;
}

inline bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1) return false;
    const Type owner{Kind::Delegate, 0x01000000u | (request.parent >> 3)};
    const auto nested = name(request.module, owner.token);
    if (nested.empty()) return false;
    auto sig = request.shape;
    const auto member = request.name;
    if (member == ".ctor" && sig.end({0x20, 2, 1, 0x1c, 0x18})) {
        result = {{{}, {{Kind::Object}, {Kind::Function}}, true}, owner, request.token,
                  Builtin::DelegateCtor};
        return true;
    }
    const bool cleanup = nested == "CleanupCode";
    auto target = invocation(cleanup);
    // Constructor verification compares the raw MethodDef Boolean tag.
    // Invoke and BeginInvoke are external calls and consume normalized I4
    // stack values after matching the exact Boolean MemberRef tag below.
    if (cleanup) target.parameters[1] = {Kind::I32};
    const auto count = static_cast<uint8_t>(target.parameters.size());
    if (member == "Invoke") {
        if (!sig.take({0x20, count, 1, 0x1c}) || (cleanup && !sig.take({2})) || !sig.end()) return false;
        result = {target, owner, request.token, Builtin::DelegateInvoke};
        return true;
    }
    if (member == "BeginInvoke") {
        if (!sig.take({0x20, static_cast<uint8_t>(count + 2), 0x12}) || !sig.runtime("IAsyncResult") ||
            !sig.take({0x1c}) || (cleanup && !sig.take({2})) || !sig.take({0x12}) ||
            !sig.runtime("AsyncCallback") || !sig.end({0x1c})) return false;
        target.result = {Kind::AsyncResult};
        target.parameters.push_back({Kind::Null});
        target.parameters.push_back({Kind::Object});
    } else if (member == "EndInvoke") {
        if (!sig.take({0x20, 1, 1, 0x12}) || !sig.runtime("IAsyncResult") || !sig.end()) return false;
        target.parameters = {{Kind::AsyncResult}};
    } else {
        return false;
    }
    result = {target, owner, request.token, Builtin::DelegateAsync};
    return true;
}

}  // namespace novaclr::vm::typed::runtime_cleanup

#endif
