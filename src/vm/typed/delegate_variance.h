#ifndef NOVACLR_VM_TYPED_DELEGATE_VARIANCE_H
#define NOVACLR_VM_TYPED_DELEGATE_VARIANCE_H

#include "bcl/net10/corelib.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/plan.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>

namespace novaclr::vm::typed {

// Generic delegate variance in ECMA-335 / C# applies strictly to reference-type
// arguments. Value types (Int32, Boolean, Struct, etc.) remain invariant.
inline bool variant_reference_type(Type type) noexcept {
    switch (type.kind) {
    case Kind::Object:
    case Kind::String:
    case Kind::Array:
    case Kind::Delegate:
    case Kind::Exception:
    case Kind::ObjectArray:
    case Kind::StringArray:
        return true;
    default:
        return false;
    }
}

// Variance metadata for the standard System.* generic delegate families
// (including .NET 10's contravariant EventHandler<in TEventArgs>).
// SpanAction<T, TArg> and custom application delegates remain invariant here.
inline bool variant_delegate_family(DelegateFamily family, bool& has_out) noexcept {
    switch (family) {
    case DelegateFamily::Func:
    case DelegateFamily::Converter:
        has_out = true;
        return true;
    case DelegateFamily::FuncPredicate:
    case DelegateFamily::Action:
    case DelegateFamily::Comparison:
    case DelegateFamily::Predicate:
    case DelegateFamily::Event:
        has_out = false;
        return true;
    default:
        has_out = false;
        return false;
    }
}

// Determine whether reference type `actual` is assignable to reference type
// `expected` using the plan/module class and interface hierarchy (both local
// TypeDefs and projected cross-assembly TypeRefs).
inline bool variant_reference_assignable(const std::map<uint32_t, Class>& classes,
                                         Type expected, Type actual) {
    if (expected == actual) return true;
    if (!variant_reference_type(expected) || !variant_reference_type(actual)) return false;
    if (expected == Type{Kind::Object, 0}) return true;
    if (expected.kind == Kind::Object && expected.token &&
        actual.kind == Kind::Object && actual.token) {
        uint32_t owner = actual.token;
        for (uint32_t depth = 0; depth < 64 && owner; ++depth) {
            if (owner == expected.token) return true;
            const auto found = classes.find(owner);
            if (found == classes.end()) break;
            const auto& cls = found->second;
            if (std::binary_search(cls.interfaces.begin(), cls.interfaces.end(), expected.token)) {
                return true;
            }
            owner = cls.base;
        }
    }
    return false;
}

inline bool delegate_signature_variant(const std::map<uint32_t, Class>& classes,
                                       DelegateFamily expected_family, const Signature& expected,
                                       DelegateFamily actual_family, const Signature& actual) {
    if (expected_family != actual_family) return false;
    bool has_out = false;
    if (!variant_delegate_family(expected_family, has_out)) return false;
    if (expected.parameters.size() != actual.parameters.size()) return false;
    // Contravariant `in` parameters: actual accepts a wider type than expected.
    for (size_t i = 0; i < expected.parameters.size(); ++i) {
        if (expected.parameters[i] == actual.parameters[i]) continue;
        if (!variant_reference_assignable(classes, actual.parameters[i], expected.parameters[i])) {
            return false;
        }
    }
    // Covariant `out` result: actual returns a narrower type than expected.
    if (expected.result == actual.result) return true;
    return has_out && variant_reference_assignable(classes, expected.result, actual.result);
}

inline bool delegate_variant_assignable(const Module& module,
                                        uint32_t expected_token, uint32_t actual_token) {
    if (!expected_token || expected_token == actual_token) return true;
    if (!actual_token) return false;
    Signature expected_sig, actual_sig;
    DelegateFamily expected_family = DelegateFamily::Unbound;
    DelegateFamily actual_family = DelegateFamily::Unbound;
    if (!declared_delegate_invocation(module, expected_token, expected_sig, &expected_family) ||
        !declared_delegate_invocation(module, actual_token, actual_sig, &actual_family)) {
        return false;
    }
    return delegate_signature_variant(module.classes, expected_family, expected_sig,
                                      actual_family, actual_sig);
}

// Lightweight runtime family decoder for castclass/isinst on closed generic
// delegates without rebuilding a full Module or altering Plan's layout.
inline DelegateFamily runtime_delegate_family(const Image& image, const metadata::PeView& pe,
                                              const metadata::Tables& tables, uint32_t token) {
    (void)pe;
    const uint32_t rid = token & 0xffffffu;
    const bool embedded = embedded_delegate(token);
    const bool inlined = inline_delegate(token);
    const uint8_t* p = nullptr;
    const uint8_t* end = nullptr;
    if (inlined) {
        if (!rid || rid >= image.bytes.size()) return DelegateFamily::Unbound;
        p = image.bytes.data() + rid;
        end = image.bytes.data() + image.bytes.size();
    } else {
        const uint32_t table = embedded ? 43u : 27u;
        if ((!embedded && (token >> 24) != 27u) || !rid || rid > tables.count(table)) {
            return DelegateFamily::Unbound;
        }
        const auto blob = tables.blob(tables.get(table, rid, embedded ? 1 : 0));
        p = image.bytes.data() + blob.offset;
        end = p + blob.size;
        if (embedded) {
            if (end - p < 2 || *p++ != 0x0a || *p++ != 1) return DelegateFamily::Unbound;
        }
    }
    if (end - p < 4 || *p++ != 0x15 || *p++ != 0x12) return DelegateFamily::Unbound;
    if (*p >= 0xe0) return DelegateFamily::Unbound;
    const int width = *p < 0x80 ? 1 : (*p < 0xc0 ? 2 : 4);
    if (end - p < width + 1) return DelegateFamily::Unbound;
    uint32_t coded = *p++ & (width == 1 ? 0x7fu : (width == 2 ? 0x3fu : 0x1fu));
    for (int i = 1; i < width; ++i) coded = (coded << 8) | *p++;
    if ((coded & 3u) != 1u) return DelegateFamily::Unbound;
    const uint32_t row = coded >> 2;
    if (!row || row > tables.count(1)) return DelegateFamily::Unbound;
    const uint32_t arity = *p++;
    if (!arity || arity > 17) return DelegateFamily::Unbound;
    const auto skip_compressed = [&](const uint8_t*& cur) -> bool {
        if (cur >= end || *cur >= 0xe0) return false;
        const int w = *cur < 0x80 ? 1 : (*cur < 0xc0 ? 2 : 4);
        if (end - cur < w) return false;
        cur += w;
        return true;
    };
    const auto skip_arg = [&](const uint8_t*& cur) -> bool {
        if (cur >= end) return false;
        const uint8_t tag = *cur++;
        if (tag == 0x12 || tag == 0x11) return skip_compressed(cur);
        if (tag == 0x1d) {
            if (cur >= end) return false;
            const uint8_t elem = *cur++;
            if (elem == 0x12 || elem == 0x11) return skip_compressed(cur);
            return true;
        }
        return true;
    };
    const auto suffix = std::to_string(arity);
    if (bcl::net10::is_runtime_ref(tables, row, image.bytes, "System", "Func`" + suffix)) {
        const auto* cur = p;
        for (uint32_t i = 0; i + 1 < arity; ++i) {
            if (!skip_arg(cur)) return DelegateFamily::Unbound;
        }
        if (cur >= end) return DelegateFamily::Unbound;
        return *cur == 2 ? DelegateFamily::FuncPredicate : DelegateFamily::Func;
    }
    if (arity <= 16 && bcl::net10::is_runtime_ref(tables, row, image.bytes, "System", "Action`" + suffix)) {
        return DelegateFamily::Action;
    }
    if (arity == 1) {
        if (bcl::net10::is_runtime_ref(tables, row, image.bytes, "System", "Comparison`1")) {
            return DelegateFamily::Comparison;
        }
        if (bcl::net10::is_runtime_ref(tables, row, image.bytes, "System", "Predicate`1")) {
            return DelegateFamily::Predicate;
        }
        if (bcl::net10::is_runtime_ref(tables, row, image.bytes, "System", "EventHandler`1")) {
            return DelegateFamily::Event;
        }
    }
    if (arity == 2 && bcl::net10::is_runtime_ref(tables, row, image.bytes, "System", "Converter`2")) {
        return DelegateFamily::Converter;
    }
    return DelegateFamily::Unbound;
}

}  // namespace novaclr::vm::typed

#endif
