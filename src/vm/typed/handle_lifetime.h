#ifndef NOVACLR_VM_TYPED_HANDLE_LIFETIME_H
#define NOVACLR_VM_TYPED_HANDLE_LIFETIME_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/framework_handle.h"

namespace novaclr::vm::typed {

enum class HandleOp : uint8_t {
    Construct, Set, Invalid, Closed, Invalidate, Dispose, AddRef, Release, Get, Field,
    Wrap, InvalidToken, FileAsync, DisposeCore, DeclaredInvalid
};

constexpr Type handle_word{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
inline bool safe_family(HandleBase base) {
    return base == HandleBase::Safe || base == HandleBase::SafeMinus || base == HandleBase::SafeZero;
}

inline HandleBase handle_base(const Module& module, uint32_t token) {
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 1 || !rid || rid > module.tables.count(1)) return HandleBase::None;
    const auto name = module.tables.string(module.tables.get(1, rid, 1));
    constexpr auto interop = "System.Runtime.InteropServices";
    constexpr auto handles = "Microsoft.Win32.SafeHandles";
    if (name == "SafeHandle" && runtime_type(module, rid, name, interop)) return HandleBase::Safe;
    if (name == "CriticalHandle" && runtime_type(module, rid, name, interop)) return HandleBase::Critical;
    if (name == "SafeHandleMinusOneIsInvalid" && runtime_type(module, rid, name, handles))
        return HandleBase::SafeMinus;
    if (name == "SafeHandleZeroOrMinusOneIsInvalid" && runtime_type(module, rid, name, handles))
        return HandleBase::SafeZero;
    if (name == "CriticalHandleMinusOneIsInvalid" && runtime_type(module, rid, name, handles))
        return HandleBase::CriticalMinus;
    if (name == "CriticalHandleZeroOrMinusOneIsInvalid" && runtime_type(module, rid, name, handles))
        return HandleBase::CriticalZero;
    return HandleBase::None;
}

inline bool handle_assignable(const Module& module, Type expected, Type actual) {
    if (expected.kind != Kind::Object || actual.kind != Kind::Object || expected.token >> 24 != 1)
        return false;
    auto want = handle_base(module, expected.token);
    if (want == HandleBase::None) return false;
    const auto wrapper = wrapper_kind(module, actual.token);
    if (wrapper != WrapperKind::None) {
        return want == HandleBase::Safe || (want == HandleBase::SafeZero && wrapper != WrapperKind::AccessToken);
    }
    const auto it = module.classes.find(actual.token);
    auto got = it == module.classes.end() ? handle_base(module, actual.token) : it->second.handle_base;
    return got != HandleBase::None && (got == want ||
        (safe_family(got) ? want == HandleBase::Safe : want == HandleBase::Critical));
}

inline bool bind_handle_lifetime(const BindingRequest& r, Call& out) {
    if (r.instantiated || (r.parent & 7) != 1) return false;
    const Type owner{Kind::Object, 0x01000000u | (r.parent >> 3)};
    auto base = handle_base(r.module, owner.token);
    const auto wrapper = wrapper_kind(r.module, owner.token);
    if (base == HandleBase::None && wrapper == WrapperKind::None) return false;
    const auto bind = [&](HandleOp op, Type result, std::vector<Type> args = {}) {
        out = {{result, std::move(args), true}, owner, r.token, Builtin::HandleLifetime, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = r.name;
    const auto sig = r.shape;
    constexpr Type i32{Kind::I32};
    if (wrapper != WrapperKind::None) {
        if (name == ".ctor") {
            if (sig.end({0x20, 0, 1})) return bind(HandleOp::Wrap, {});
            if ((wrapper == WrapperKind::File || wrapper == WrapperKind::Borrowable) &&
                sig.end({0x20, 2, 1, 0x18, 2})) return bind(HandleOp::Wrap, {}, {handle_word, i32});
            if (wrapper == WrapperKind::AccessToken && sig.end({0x20, 1, 1, 0x18}))
                return bind(HandleOp::Wrap, {}, {handle_word});
        }
        if (name == "get_InvalidHandle" && wrapper == WrapperKind::AccessToken) {
            auto shape = sig;
            uint32_t token;
            if (!shape.take({0, 0, 0x12}) || !shape.type_ref(token) || token != owner.token || !shape.end())
                return false;
            out = {{owner, {}, false}, owner, r.token, Builtin::HandleLifetime,
                   static_cast<uint32_t>(HandleOp::InvalidToken)};
            return true;
        }
        if (name == "get_IsAsync" && wrapper == WrapperKind::File && sig.end({0x20, 0, 2}))
            return bind(HandleOp::FileAsync, i32);
        if (name == "get_IsInvalid" && sig.end({0x20, 0, 2})) return bind(HandleOp::Invalid, i32);
        return false;
    }
    if (name == ".ctor") {
        if (base == HandleBase::Safe && sig.end({0x20, 2, 1, 0x18, 2}))
            return bind(HandleOp::Construct, {}, {handle_word, i32});
        if (base == HandleBase::Critical && sig.end({0x20, 1, 1, 0x18}))
            return bind(HandleOp::Construct, {}, {handle_word});
        if ((base == HandleBase::SafeMinus || base == HandleBase::SafeZero) && sig.end({0x20, 1, 1, 2}))
            return bind(HandleOp::Construct, {}, {i32});
        if ((base == HandleBase::CriticalMinus || base == HandleBase::CriticalZero) && sig.end({0x20, 0, 1}))
            return bind(HandleOp::Construct, {});
        return false;
    }
    if (name == "get_IsInvalid" && sig.end({0x20, 0, 2})) return bind(HandleOp::Invalid, i32);
    if (base != HandleBase::Safe && base != HandleBase::Critical) return false;
    if (name == "SetHandle" && sig.end({0x20, 1, 1, 0x18})) return bind(HandleOp::Set, {}, {handle_word});
    if (name == "get_IsClosed" && sig.end({0x20, 0, 2})) return bind(HandleOp::Closed, i32);
    if (name == "SetHandleAsInvalid" && sig.end({0x20, 0, 1})) return bind(HandleOp::Invalidate, {});
    if ((name == "Dispose" || name == "Close") && sig.end({0x20, 0, 1})) return bind(HandleOp::Dispose, {});
    if (name == "Dispose" && sig.end({0x20, 1, 1, 2})) return bind(HandleOp::DisposeCore, {}, {i32});
    if (base != HandleBase::Safe) return false;
    if (name == "DangerousGetHandle" && sig.end({0x20, 0, 0x18})) return bind(HandleOp::Get, handle_word);
    if (name == "DangerousAddRef" && sig.end({0x20, 1, 1, 0x10, 2}))
        return bind(HandleOp::AddRef, {}, {{Kind::ByRef, 2}});
    if (name == "DangerousRelease" && sig.end({0x20, 0, 1})) return bind(HandleOp::Release, {});
    return false;
}

inline bool bind_handle_field(const Module& module, uint32_t token, Call& out) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1 || t.string(t.get(10, row, 1)) != "handle" ||
        !Shape(module, t.blob(t.get(10, row, 2))).end({6, 0x18})) return false;
    const Type owner{Kind::Object, 0x01000000u | (parent >> 3)};
    const auto base = handle_base(module, owner.token);
    if (base != HandleBase::Safe && base != HandleBase::Critical) return false;
    out = {{handle_word, {}, true}, owner, token, Builtin::HandleField, static_cast<uint32_t>(HandleOp::Field)};
    return true;
}

// Accept only direct sealed subclasses with unambiguous ordinary overrides.
// The two callbacks use local MethodDefs and pass through the normal verifier.
inline HandleCallbacks handle_callbacks(const Module& module, uint32_t type) {
    const auto& info = module.classes.at(type);
    const auto& t = module.tables;
    const auto rid = type & 0xffffffu;
    auto unsupported = [&]() {
        throw metadata::ParseError{5, t.offset(2, rid, 3), "unsupported handle override shape"};
    };
    if (!info.instance_supported || !info.sealed || info.abstract || info.generic) unsupported();
    for (uint32_t i = 1; i <= t.count(25); ++i)
        if (t.get(25, i, 0) == rid) unsupported();
    HandleCallbacks callbacks;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = module.image.methods.at(i - 1);
        if (!(method.flags & 0x40)) continue;
        const bool getter = method.name == "get_IsInvalid";
        if (!getter && method.name != "ReleaseHandle") {
            if (!(method.flags & 0x100)) unsupported();
            continue;
        }
        auto& target = getter ? callbacks.invalid : callbacks.release;
        if (target || (method.flags & 0x557u) != (getter ? 0x46u : 0x44u) || !method.rva ||
            method.impl_flags || !Shape(module, {method.signature_offset, method.signature_size}).end({0x20, 0, 2}))
            unsupported();
        target = method.token;
    }
    const auto base = info.handle_base;
    if (!callbacks.release || (!callbacks.invalid && (base == HandleBase::Safe || base == HandleBase::Critical)))
        unsupported();
    return callbacks;
}

}  // namespace novaclr::vm::typed
#endif
