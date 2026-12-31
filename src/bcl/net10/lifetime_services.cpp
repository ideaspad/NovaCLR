#include "lifetime_services.h"

#include "il/decode.h"
#include "metadata/cli_image.h"
#include "metadata/cli_signature.h"
#include "types/layout_table.h"

#include <algorithm>
#include <initializer_list>

namespace novaclr::bcl::net10 {
namespace {

using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ValueType;
using metadata::CliTables;
using metadata::MethodInfo;
using types::BindingScope;
using types::Definition;
using types::InstantiationTable;
using types::LayoutTable;
using types::MethodId;
using types::TypeId;

constexpr std::string_view core_mvid = "1676f84744ccdb4091dba39140060003";
constexpr std::string_view compiler_services = "System.Runtime.CompilerServices";
constexpr std::string_view interop = "System.Runtime.InteropServices";
constexpr std::string_view tracing = "System.Diagnostics.Tracing";

struct Rule {
    std::string_view name_space;
    std::string_view type;
    std::string_view name;
    std::string_view signature;
    std::uint32_t flags;
    std::uint32_t impl;
    LifetimeService service;
    std::string_view qcall;
    std::string_view exact_il;
};

constexpr Rule rules[] = {
    // System.Runtime.CompilerServices.MethodTable::get_HasFinalizer (Flags & 0x00100000 != 0)
    {compiler_services, "MethodTable", "get_HasFinalizer", "200002", 0x0886u, 0x0000u,
     LifetimeService::HasFinalizer, {}, "027b0716000420000010005f16fe032a"},

    // System.GC finalization primitives
    {"System", "GC", "SuppressFinalizeInternal", "0001011c", 0x0091u, 0x1000u,
     LifetimeService::SuppressFinalize, {}, {}},
    {"System", "GC", "ReRegisterForFinalize", "000101119efc", 0x2091u, 0x0080u,
     LifetimeService::ReRegisterForFinalize, "GCInterface_ReRegisterForFinalize", {}},
    {"System", "GC", "_WaitForPendingFinalizers", "000001", 0x2091u, 0x0080u,
     LifetimeService::WaitForPendingFinalizers, "GCInterface_WaitForPendingFinalizers", {}},
    {"System", "GC", "GetNextFinalizeableObject", "00010f01119efc", 0x2091u, 0x0080u,
     LifetimeService::GetNextFinalizableObject, "GCInterface_GetNextFinalizableObject", {}},

    // System.Runtime.DependentHandle primitives
    {"System.Runtime", "DependentHandle", "InternalAlloc", "0002181c1c", 0x0091u, 0x1000u,
     LifetimeService::DependentAlloc, {}, {}},
    {"System.Runtime", "DependentHandle", "_InternalAllocWithGCTransition", "000218119efc119efc", 0x2091u, 0x0080u,
     LifetimeService::DependentAllocWithGcTransition, "DependentHandle_InternalAllocWithGCTransition", {}},
    {"System.Runtime", "DependentHandle", "InternalGetTarget", "00011c18", 0x0091u, 0x0000u,
     LifetimeService::DependentGetTarget, {}, "02502a"},
    {"System.Runtime", "DependentHandle", "InternalGetDependent", "00011c18", 0x0091u, 0x1000u,
     LifetimeService::DependentGetDependent, {}, {}},
    {"System.Runtime", "DependentHandle", "InternalGetTargetAndDependent", "00021c18101c", 0x0091u, 0x1000u,
     LifetimeService::DependentGetTargetAndDependent, {}, {}},
    {"System.Runtime", "DependentHandle", "InternalSetDependent", "000201181c", 0x0091u, 0x1000u,
     LifetimeService::DependentSetDependent, {}, {}},
    {"System.Runtime", "DependentHandle", "InternalSetTargetToNull", "00010118", 0x0091u, 0x1000u,
     LifetimeService::DependentSetTargetToNull, {}, {}},
    {"System.Runtime", "DependentHandle", "InternalFree", "00010218", 0x0091u, 0x1000u,
     LifetimeService::DependentFree, {}, {}},
    {"System.Runtime", "DependentHandle", "_InternalFreeWithGCTransition", "00010118", 0x2091u, 0x0080u,
     LifetimeService::DependentFreeWithGcTransition, "DependentHandle_InternalFreeWithGCTransition", {}},

    // System.Runtime.InteropServices.GCHandle primitives
    {interop, "GCHandle", "_InternalAlloc", "0002181c1198f8", 0x0091u, 0x1000u,
     LifetimeService::GcHandleAlloc, {}, {}},
    {interop, "GCHandle", "_InternalAllocWithGCTransition", "000218119efc1198f8", 0x2091u, 0x0080u,
     LifetimeService::GcHandleAllocWithGcTransition, "GCHandle_InternalAllocWithGCTransition", {}},
    {interop, "GCHandle", "_InternalFree", "00010218", 0x0091u, 0x1000u,
     LifetimeService::GcHandleFree, {}, {}},
    {interop, "GCHandle", "_InternalFreeWithGCTransition", "00010118", 0x2091u, 0x0080u,
     LifetimeService::GcHandleFreeWithGcTransition, "GCHandle_InternalFreeWithGCTransition", {}},
    {interop, "GCHandle", "InternalGet", "00011c18", 0x0093u, 0x0000u,
     LifetimeService::GcHandleGet, {}, "02502a"},
    {interop, "GCHandle", "CheckUninitialized", "00010118", 0x0093u, 0x0100u,
     LifetimeService::GcHandleCheckUninitialized, {}, "0250262a"},
    {interop, "GCHandle", "InternalSet", "000201181c", 0x0093u, 0x1000u,
     LifetimeService::GcHandleSet, {}, {}},
    {interop, "GCHandle", "InternalCompareExchange", "00031c181c1c", 0x0093u, 0x1000u,
     LifetimeService::GcHandleCompareExchange, {}, {}},
};

constexpr LifetimeServiceDescriptor descriptors[] = {
    {LifetimeService::None, LifetimeBoundary::None, false, false, false, false, false, false, false, false, 0xff, 0, {}},
    {LifetimeService::HasFinalizer, LifetimeBoundary::RuntimeLifetime, false, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::SuppressFinalize, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::ReRegisterForFinalize, LifetimeBoundary::RuntimeLifetime, false, true, false, false, true, true, false, false, 0xff, 0, "GCInterface_ReRegisterForFinalize"},
    {LifetimeService::WaitForPendingFinalizers, LifetimeBoundary::RuntimeLifetime, false, true, false, true, false, true, false, false, 0xff, 0, "GCInterface_WaitForPendingFinalizers"},
    {LifetimeService::GetNextFinalizableObject, LifetimeBoundary::RuntimeLifetime, false, true, false, false, true, false, false, false, 0xff, 0, "GCInterface_GetNextFinalizableObject"},
    {LifetimeService::DependentAlloc, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::DependentAllocWithGcTransition, LifetimeBoundary::RuntimeLifetime, false, true, false, true, true, true, false, false, 0xff, 0, "DependentHandle_InternalAllocWithGCTransition"},
    {LifetimeService::DependentGetTarget, LifetimeBoundary::RuntimeLifetime, false, false, true, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::DependentGetDependent, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::DependentGetTargetAndDependent, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 1, 0, {}},
    {LifetimeService::DependentSetDependent, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::DependentSetTargetToNull, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::DependentFree, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::DependentFreeWithGcTransition, LifetimeBoundary::RuntimeLifetime, false, true, false, true, false, true, false, false, 0xff, 0, "DependentHandle_InternalFreeWithGCTransition"},
    {LifetimeService::GcHandleAlloc, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 2, {}},
    {LifetimeService::GcHandleAllocWithGcTransition, LifetimeBoundary::RuntimeLifetime, false, true, false, true, true, true, false, false, 0xff, 2, "GCHandle_InternalAllocWithGCTransition"},
    {LifetimeService::GcHandleFree, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 2, {}},
    {LifetimeService::GcHandleFreeWithGcTransition, LifetimeBoundary::RuntimeLifetime, false, true, false, true, false, true, false, false, 0xff, 2, "GCHandle_InternalFreeWithGCTransition"},
    {LifetimeService::GcHandleGet, LifetimeBoundary::RuntimeLifetime, false, false, true, false, false, true, false, false, 0xff, 2, {}},
    {LifetimeService::GcHandleCheckUninitialized, LifetimeBoundary::RuntimeLifetime, false, false, true, false, false, true, false, false, 0xff, 2, {}},
    {LifetimeService::GcHandleSet, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 2, {}},
    {LifetimeService::GcHandleCompareExchange, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 2, {}},
    {LifetimeService::LifetimeCheckedCast, LifetimeBoundary::RuntimeLifetime, false, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::LifetimeTryIdentityHash, LifetimeBoundary::RuntimeLifetime, true, false, false, false, false, true, false, false, 0xff, 0, {}},
    {LifetimeService::ExperimentResourceKeysTrue, LifetimeBoundary::None, false, false, false, false, false, true, false, true, 0xff, 0, {}},
    {LifetimeService::ExperimentComInfoAbsent, LifetimeBoundary::ComInteropRequired, false, false, false, false, false, true, false, true, 0xff, 0, {}},
    {LifetimeService::ExperimentComRefusal, LifetimeBoundary::ComInteropRequired, false, false, false, false, false, true, false, true, 0xff, 0, {}},
};

bool matches_hex(Bytes bytes, std::string_view hex) {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 || bytes.size != hex.size() / 2) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

bool authenticated_corelib(const BindingScope& scope, std::uint32_t image) {
    if (scope.core_library() != image || !scope.is_framework(image)) {
        return false;
    }
    const auto& tables = scope.image(image).tables();
    return matches_hex(tables.guid(tables.column(1, 2)), core_mvid);
}

bool valid_method_token(const metadata::CliImage& image, std::uint32_t token) {
    const auto rid = token & 0x00ffffffu;
    return (token >> 24) == 6u && rid != 0u && rid <= image.tables().rows(6);
}

bool matches_import(const CliTables& tables, std::uint32_t token, std::string_view expected) {
    const auto forwarded = ((token & 0x00ffffffu) << 1) | 1u;
    bool found = false;
    for (std::uint32_t i = 1; i <= tables.rows(28); ++i) {
        const auto row = 0x1c000000u | i;
        if (tables.column(row, 1) != forwarded) {
            continue;
        }
        const auto module = 0x1a000000u | tables.column(row, 3);
        if (found || tables.column(row, 0) != 0x101u ||
            tables.string(tables.column(row, 2)) != expected ||
            tables.string(tables.column(module, 0)) != "QCall") {
            return false;
        }
        found = true;
    }
    return found;
}

bool matches_rule(const metadata::CliImage& image, const MethodInfo& method, const Rule& rule) {
    const auto& tables = image.tables();
    if (method.flags != rule.flags || method.impl_flags != rule.impl ||
        method.name != rule.name ||
        tables.string(tables.column(method.owner, 1)) != rule.type ||
        tables.string(tables.column(method.owner, 2)) != rule.name_space ||
        !matches_hex(method.signature, rule.signature)) {
        return false;
    }
    if (rule.impl == 0x1000u) {
        return method.rva == 0;
    }
    if (!rule.qcall.empty()) {
        return method.rva == 0 && matches_import(tables, method.token, rule.qcall);
    }
    if (!method.rva) {
        return false;
    }
    if (!rule.exact_il.empty()) {
        const auto body = image.body(method.token);
        if (body.has_eh || body.local_signature || !matches_hex(body.il, rule.exact_il)) {
            return false;
        }
    }
    return true;
}

bool exact_body(const metadata::CliImage& image, std::uint32_t token, std::string_view hex_il,
                bool allow_locals = false) {
    const auto info = image.method(token);
    if (!info.rva) {
        return false;
    }
    const auto body = image.body(token);
    return !body.has_eh && (allow_locals || !body.local_signature) && matches_hex(body.il, hex_il);
}

bool matches_get_method_table(const metadata::CliImage& image) {
    const auto method = image.method(0x0600811bu);
    const auto& tables = image.tables();
    return method.name == "GetMethodTable" && method.flags == 0x0093u && !method.impl_flags &&
           tables.string(tables.column(method.owner, 1)) == "RuntimeHelpers" &&
           tables.string(tables.column(method.owner, 2)) == compiler_services &&
           matches_hex(method.signature, "00010f119c341c") &&
           exact_body(image, 0x0600811bu, "02281b8100062a");
}

bool matches_object_handle_on_stack(const metadata::CliImage& image) {
    const auto create = image.method(0x060083b6u);
    const auto ctor = image.method(0x060083b5u);
    const auto& tables = image.tables();
    if (tables.rows(0x2b) < 0x95u) {
        return false;
    }
    const auto spec_base = tables.column(0x2b000095u, 0);
    const auto spec_sig = tables.blob(tables.column(0x2b000095u, 1));
    return spec_base == ((0x83b6u << 1) | 0u) && matches_hex(spec_sig, "0a011c") &&
           create.name == "Create" && create.flags == 0x0093u && !create.impl_flags &&
           tables.string(tables.column(create.owner, 1)) == "ObjectHandleOnStack" &&
           tables.string(tables.column(create.owner, 2)) == compiler_services &&
           matches_hex(create.signature, "100101119efc101e00") &&
           exact_body(image, 0x060083b6u, "02287d11002b73b58300062a") &&
           ctor.name == ".ctor" && ctor.owner == create.owner &&
           ctor.flags == 0x1881u && !ctor.impl_flags &&
           matches_hex(ctor.signature, "2001010f01") &&
           exact_body(image, 0x060083b5u, "02037d001700042a");
}

bool matches_dependent_alloc_transition_wrapper(const metadata::CliImage& image) {
    const auto info = image.method(0x06004d1cu);
    const auto& tables = image.tables();
    return info.name == "InternalAllocWithGCTransition" &&
           info.flags == 0x0091u && info.impl_flags == 0x0008u &&
           tables.string(tables.column(info.owner, 1)) == "DependentHandle" &&
           tables.string(tables.column(info.owner, 2)) == "System.Runtime" &&
           matches_hex(info.signature, "0002181c1c") &&
           matches_object_handle_on_stack(image) &&
           exact_body(image, 0x06004d1cu, "0f00289500002b0f01289500002b281d4d00062a");
}

bool matches_gchandle_alloc_transition_wrapper(const metadata::CliImage& image) {
    const auto info = image.method(0x06007aa4u);
    const auto& tables = image.tables();
    return info.name == "InternalAllocWithGCTransition" &&
           info.flags == 0x0091u && info.impl_flags == 0x0008u &&
           tables.string(tables.column(info.owner, 1)) == "GCHandle" &&
           tables.string(tables.column(info.owner, 2)) == interop &&
           matches_hex(info.signature, "0002181c1198f8") &&
           matches_object_handle_on_stack(image) &&
           exact_body(image, 0x06007aa4u, "0f00289500002b0328a57a00062a");
}

bool matches_unsafe_as_object(const metadata::CliImage& image, std::uint32_t token) {
    if (token != 0x06008361u) {
        return false;
    }
    const auto info = image.method(token);
    const auto& tables = image.tables();
    return info.name == "As" && info.flags == 0x0096u && info.impl_flags == 0x0100u &&
           tables.string(tables.column(info.owner, 1)) == "Unsafe" &&
           tables.string(tables.column(info.owner, 2)) == compiler_services &&
           matches_hex(info.signature, "1001011e001c") &&
           exact_body(image, token, "733f1c00067a");
}

bool matches_try_get_hash_code(const metadata::CliImage& image, std::uint32_t token) {
    if (token != 0x06008106u) {
        return false;
    }
    const auto info = image.method(token);
    const auto& tables = image.tables();
    return info.name == "TryGetHashCode" && info.flags == 0x0093u &&
           info.impl_flags == 0x1000u && info.rva == 0u &&
           tables.string(tables.column(info.owner, 1)) == "RuntimeHelpers" &&
           tables.string(tables.column(info.owner, 2)) == compiler_services &&
           matches_hex(info.signature, "0001081c");
}

bool matches_sr_using_resource_keys(const metadata::CliImage& image, std::uint32_t token) {
    if (token != 0x06001f55u) {
        return false;
    }
    const auto info = image.method(token);
    const auto& tables = image.tables();
    return info.name == "UsingResourceKeys" && info.flags == 0x0093u && !info.impl_flags &&
           tables.string(tables.column(info.owner, 1)) == "SR" &&
           tables.string(tables.column(info.owner, 2)) == "System" &&
           matches_hex(info.signature, "000002") &&
           exact_body(image, token, "7e080600042a");
}

bool matches_com_info_from_object(const BindingScope& scope, std::uint32_t image_id,
                                  std::uint32_t token) {
    if (token != 0x06000382u) {
        return false;
    }
    const auto& image = scope.image(image_id);
    const auto& tables = image.tables();
    const auto info = image.method(token);
    const auto enclosing = scope.enclosing({image_id, info.owner});
    return enclosing != 0u &&
           tables.string(tables.column(enclosing, 1)) == "ComAwareWeakReference" &&
           tables.string(tables.column(enclosing, 2)) == "System" &&
           tables.string(tables.column(info.owner, 1)) == "ComInfo" &&
           tables.string(tables.column(info.owner, 2)).empty() &&
           info.name == "FromObject" && info.flags == 0x0093u && info.impl_flags == 0x0100u &&
           matches_hex(info.signature, "00011281fc1c") &&
           exact_body(image, token, "022c080228700300062d02142a0228830300062a");
}

bool matches_com_aware_method(const metadata::CliImage& image, std::uint32_t token) {
    const auto& tables = image.tables();
    const auto info = image.method(token);
    if (tables.string(tables.column(info.owner, 1)) != "ComAwareWeakReference" ||
        tables.string(tables.column(info.owner, 2)) != "System" || !info.rva) {
        return false;
    }
    switch (token) {
    case 0x06000376u:
        return info.name == "get_Target" && info.flags == 0x0883u && !info.impl_flags &&
               matches_hex(info.signature, "20001c");
    case 0x06000377u:
        return info.name == "get_WeakHandle" && info.flags == 0x0883u && !info.impl_flags &&
               matches_hex(info.signature, "200018");
    case 0x06000378u:
        return info.name == "RehydrateTarget" && info.flags == 0x0083u && !info.impl_flags &&
               matches_hex(info.signature, "3001001e00");
    case 0x0600037au:
        return info.name == "GetFromTaggedReference" && info.flags == 0x0093u &&
               info.impl_flags == 0x0100u && matches_hex(info.signature, "00011281f818");
    case 0x0600037bu:
        return info.name == "SetTarget" && info.flags == 0x0093u &&
               info.impl_flags == 0x0008u && matches_hex(info.signature, "00030110181c1281fc");
    case 0x0600037cu:
        return info.name == "SetComInfoInConstructor" && info.flags == 0x0093u &&
               info.impl_flags == 0x0008u && matches_hex(info.signature, "00020110181281fc");
    default:
        return false;
    }
}

bool permitted_caller(const BindingScope& scope, Definition caller, LifetimeService service) {
    if (!authenticated_corelib(scope, caller.image)) {
        return false;
    }
    const auto& image = scope.image(caller.image);
    if (!valid_method_token(image, caller.token)) {
        return false;
    }
    switch (service) {
    case LifetimeService::HasFinalizer: {
        const auto kind = verify_gc_finalization_wrapper(scope, caller);
        return kind == LifetimeService::SuppressFinalize || kind == LifetimeService::ReRegisterForFinalize;
    }
    case LifetimeService::SuppressFinalize:
        return verify_gc_finalization_wrapper(scope, caller) == LifetimeService::SuppressFinalize;
    case LifetimeService::ReRegisterForFinalize:
        return verify_gc_finalization_wrapper(scope, caller) == LifetimeService::ReRegisterForFinalize;
    case LifetimeService::WaitForPendingFinalizers:
        return verify_gc_finalization_wrapper(scope, caller) == LifetimeService::WaitForPendingFinalizers;
    case LifetimeService::GetNextFinalizableObject:
        return false;

    case LifetimeService::DependentAlloc:
        return caller.token == 0x06004d0fu;
    case LifetimeService::DependentAllocWithGcTransition:
        return caller.token == 0x06004d1cu && matches_dependent_alloc_transition_wrapper(image);
    case LifetimeService::DependentGetTarget:
        return caller.token == 0x06004d11u || caller.token == 0x06004d16u;
    case LifetimeService::DependentGetDependent:
        return caller.token == 0x06004d13u;
    case LifetimeService::DependentGetTargetAndDependent:
        return caller.token == 0x06004d15u || caller.token == 0x06004d17u;
    case LifetimeService::DependentSetDependent:
        return caller.token == 0x06004d14u || caller.token == 0x06004d19u;
    case LifetimeService::DependentSetTargetToNull:
        return caller.token == 0x06004d12u || caller.token == 0x06004d18u;
    case LifetimeService::DependentFree:
        return caller.token == 0x06004d1au;
    case LifetimeService::DependentFreeWithGcTransition:
        return caller.token == 0x06004d24u &&
               exact_body(image, 0x06004d24u, "0228254d00062a");

    case LifetimeService::GcHandleAlloc:
        return caller.token == 0x06007aa2u;
    case LifetimeService::GcHandleAllocWithGcTransition:
        return caller.token == 0x06007aa4u && matches_gchandle_alloc_transition_wrapper(image);
    case LifetimeService::GcHandleFree:
        return caller.token == 0x06007aa6u;
    case LifetimeService::GcHandleFreeWithGcTransition:
        return caller.token == 0x06007aa8u &&
               exact_body(image, 0x06007aa8u, "0228a97a00062a");
    case LifetimeService::GcHandleGet:
        // Strictly runtime-lifetime wrappers (excludes ComAwareWeakReference,
        // PinnedGCHandle<T>, AddrOfPinnedObject, and RuntimeType native cache).
        return caller.token == 0x06007ab2u ||  // GCHandle::get_Target
               caller.token == 0x06007cf8u ||  // GCHandle<T>::get_Target
               caller.token == 0x06007edeu ||  // WeakGCHandle<T>::TryGetTarget
               caller.token == 0x06002b1eu ||  // WeakReference::get_IsAlive
               caller.token == 0x06002b1fu ||  // WeakReference::get_Target
               caller.token == 0x06002b2au ||  // WeakReference<T>::get_Target
               caller.token == 0x060005e1u;    // GC::GetGeneration(WeakReference)
    case LifetimeService::GcHandleCheckUninitialized:
        return caller.token == 0x06007cf8u ||  // GCHandle<T>::get_Target
               caller.token == 0x06007cf9u ||  // GCHandle<T>::set_Target
               caller.token == 0x06007edeu ||  // WeakGCHandle<T>::TryGetTarget
               caller.token == 0x06007edfu;    // WeakGCHandle<T>::SetTarget
    case LifetimeService::GcHandleSet:
        return caller.token == 0x06007ab3u ||  // GCHandle::set_Target
               caller.token == 0x06007cf9u ||  // GCHandle<T>::set_Target
               caller.token == 0x06007edfu ||  // WeakGCHandle<T>::SetTarget
               caller.token == 0x06002b20u ||  // WeakReference::set_Target
               caller.token == 0x06002b29u;    // WeakReference<T>::SetTarget
    case LifetimeService::GcHandleCompareExchange:
        return false;
    default:
        return false;
    }
}

Definition outermost_enclosing(const BindingScope& scope, Definition type) {
    while (const auto parent = scope.enclosing(type)) {
        type.token = parent;
    }
    return type;
}

bool is_reference_type(const InstantiationTable& table, TypeId id) {
    if (!id) {
        return false;
    }
    const auto& t = table.type(id);
    if (t.open_definition) {
        return false;
    }
    if (t.element == 0x0eu || t.element == 0x1cu || t.element == 0x1du) {
        return true;
    }
    return t.element == 0u && !table.is_value_type(id);
}

bool matches_type_arg(const InstantiationTable& table, const types::MethodInstance& source,
                      const metadata::TypeSignature& expr, TypeId id) {
    if (!id || expr.pinned || !expr.modifiers.empty()) {
        return false;
    }
    const auto& value = table.type(id);
    if (value.open_definition) {
        return false;
    }
    const auto element = expr.element;
    if (element == 0x13u || element == 0x1eu) {
        const auto& args = element == 0x13u ? table.type(source.owner).arguments : source.arguments;
        return expr.index < args.size() && args[expr.index] == id;
    }
    if (element == 0x11u || element == 0x12u || element == 0x15u) {
        if (value.element || value.definition != table.scope().type(source.definition.image, expr.token)) {
            return false;
        }
    } else if (value.element != element) {
        return false;
    }
    if (value.arguments.size() != expr.children.size()) {
        return false;
    }
    for (std::size_t i = 0; i < value.arguments.size(); ++i) {
        if (!matches_type_arg(table, source, expr.children[i], value.arguments[i])) {
            return false;
        }
    }
    return true;
}

bool matches_method_spec_at(const InstantiationTable& table, MethodId caller,
                            std::uint32_t il_offset, MethodId symbol, il::Code expected_code) {
    const auto& source = table.method(caller);
    const auto& target = table.method(symbol);
    const auto image_id = source.definition.image;
    const auto& image = table.scope().image(image_id);
    const auto body = image.body(source.definition.token);
    for (const auto& ins : il::decode(body.il)) {
        if (ins.il_offset != il_offset) {
            continue;
        }
        if (!ins.prefixes.empty() || ins.code != expected_code || (ins.operand >> 24) != 0x2bu) {
            return false;
        }
        const auto& tables = image.tables();
        const auto rid = ins.operand & 0x00ffffffu;
        if (!rid || rid > tables.rows(0x2b)) {
            return false;
        }
        const auto base = tables.column(ins.operand, 0);
        const auto member_rid = base >> 1;
        const bool is_ref = (base & 1u) != 0u;
        const auto member_table = is_ref ? 0x0au : 0x06u;
        if (!member_rid || member_rid > tables.rows(member_table)) {
            return false;
        }
        const auto member = (member_table << 24) | member_rid;
        if (is_ref && (tables.column(member, 0) & 7u) > 1u) {
            return false;
        }
        if (table.scope().method(image_id, member) != target.definition) {
            return false;
        }
        const auto sig = metadata::parse_signature(tables.blob(tables.column(ins.operand, 1)),
                                                   metadata::SignatureKind::MethodSpec);
        if (target.arguments.size() != sig.type_arguments.size()) {
            return false;
        }
        for (std::size_t i = 0; i < target.arguments.size(); ++i) {
            if (!matches_type_arg(table, source, sig.type_arguments[i], target.arguments[i])) {
                return false;
            }
        }
        return true;
    }
    return false;
}

bool matches_direct_call_at(const metadata::CliImage& image, std::uint32_t caller_token,
                            std::uint32_t il_offset, std::uint32_t expected_operand,
                            il::Code expected_code = il::Code::Call) {
    const auto body = image.body(caller_token);
    for (const auto& ins : il::decode(body.il)) {
        if (ins.il_offset == il_offset) {
            return ins.prefixes.empty() && ins.code == expected_code &&
                   ins.operand == expected_operand;
        }
    }
    return false;
}

bool clean_lifetime_binding(const ManagedBinding& b, LifetimeService service,
                            bool allow_instance_owner) {
    if (!b.symbol || (!allow_instance_owner && !(b.owner == ValueType{})) ||
        b.constrained_type ||
        (!allow_instance_owner ? b.receiver_type != 0u
                               : (b.receiver_type != 0u && b.receiver_type != b.owner.type)) ||
        b.constructor || b.delegate || b.function ||
        b.string_length != UINT32_MAX || b.writes_receiver ||
        b.numeric != ir::Numeric::None || b.unaligned || b.readonly_element ||
        b.transfer != ir::CallTransfer::Normal || b.vararg_start != UINT32_MAX ||
        b.returns_typed_reference || b.argument_frame || b.nonzero_result ||
        b.host_callback || b.readonly_field || b.readonly_receiver) {
        return false;
    }
    return b.writes_last_argument == (service == LifetimeService::DependentGetTargetAndDependent);
}

bool valid_argument_roots(const InstantiationTable& table, const ir::ManagedSite& site,
                          bool has_owner) {
    if (site.source > UINT32_MAX - site.count) {
        return false;
    }
    const auto check_slot = [&](std::uint32_t slot, ValueType expected, bool exact_ref_owner) {
        std::uint32_t matches = 0;
        for (const auto& root : site.roots) {
            if (root.slot != slot) {
                continue;
            }
            ++matches;
            if (expected.kind == Kind::Ref) {
                if (root.value.kind != Kind::Ref || root.value.readonly_byref) {
                    return false;
                }
                if (exact_ref_owner) {
                    if (root.value.type != 0u && root.value.type != expected.type) {
                        return false;
                    }
                } else if (root.value.type != 0u && !is_reference_type(table, root.value.type)) {
                    return false;
                }
            } else if (expected.kind == Kind::ByRef) {
                if (!(root.value == expected) || root.value.readonly_byref) {
                    return false;
                }
            } else {
                return false;
            }
        }
        const bool needs_root = expected.kind == Kind::Ref || expected.kind == Kind::ByRef;
        return matches == (needs_root ? 1u : 0u);
    };

    std::uint32_t index = 0;
    if (has_owner) {
        if (!check_slot(site.source, site.binding.owner, true)) {
            return false;
        }
        ++index;
    }
    for (const auto& param : site.binding.parameters) {
        if (!check_slot(site.source + index, param, false)) {
            return false;
        }
        ++index;
    }
    return index == site.count;
}

bool matches_checked_cast_offset(std::uint32_t caller_token, std::uint32_t offset,
                                 LifetimeSiteOptions options) {
    switch (caller_token) {
    case 0x06007cf8u:  // GCHandle<T>::get_Target
    case 0x06007edeu:  // WeakGCHandle<T>::TryGetTarget
        return offset == 0x11u;
    case 0x06002b2au:  // WeakReference<T>::get_Target
        return offset == 0x4cu || (options.com_absent_experiment && offset == 0x2bu);
    case 0x06008250u:  // Container::TryGetValueWorker
        return offset == 0x0bu;
    case 0x06008252u:  // Container::TryGetEntry
        return offset == 0x2fu || offset == 0x3bu;
    case 0x06008254u:  // Container::Remove
        return offset == 0x1du;
    default:
        return false;
    }
}

bool matches_wrapper_site_offset(std::uint32_t caller_token, LifetimeService service,
                                 std::uint32_t offset) {
    switch (caller_token) {
    case 0x060005e8u:
        return (service == LifetimeService::HasFinalizer && offset == 0x11u) ||
               (service == LifetimeService::SuppressFinalize && offset == 0x19u);
    case 0x060005eau:
        return (service == LifetimeService::HasFinalizer && offset == 0x11u) ||
               (service == LifetimeService::ReRegisterForFinalize && offset == 0x1fu);
    case 0x06004d1cu:
        return service == LifetimeService::DependentAllocWithGcTransition && offset == 0x0eu;
    case 0x06007aa4u:
        return service == LifetimeService::GcHandleAllocWithGcTransition && offset == 0x08u;
    default:
        return true;
    }
}

bool matches_com_refusal_pair(std::uint32_t caller_token, std::uint32_t target_token,
                              std::uint32_t* expected_offset = nullptr) {
    struct Entry {
        std::uint32_t caller;
        std::uint32_t target;
        std::uint32_t offset;
    };
    constexpr Entry entries[] = {
        {0x06002b1bu, 0x0600037cu, 0x2fu},  // WeakReference::Create -> SetComInfoInConstructor
        {0x06002b28u, 0x0600037cu, 0x39u},  // WeakReference<T>::Create -> SetComInfoInConstructor
        {0x06002b20u, 0x0600037bu, 0x31u},  // WeakReference::set_Target -> SetTarget
        {0x06002b29u, 0x0600037bu, 0x3bu},  // WeakReference<T>::SetTarget -> SetTarget
        {0x06002b1du, 0x0600037au, 0x0eu},  // WeakReference::get_WeakHandle -> GetFromTaggedReference
        {0x06002b1du, 0x06000377u, 0x13u},  // WeakReference::get_WeakHandle -> get_WeakHandle
        {0x06002b1fu, 0x0600037au, 0x17u},  // WeakReference::get_Target -> GetFromTaggedReference
        {0x06002b1fu, 0x06000376u, 0x1eu},  // WeakReference::get_Target -> get_Target
        {0x06002b1fu, 0x06000378u, 0x28u},  // WeakReference::get_Target -> RehydrateTarget<object>
        {0x06002b2au, 0x0600037au, 0x1fu},  // WeakReference<T>::get_Target -> GetFromTaggedReference
        {0x06002b2au, 0x06000376u, 0x26u},  // WeakReference<T>::get_Target -> get_Target
        {0x06002b2au, 0x06000378u, 0x3au},  // WeakReference<T>::get_Target -> RehydrateTarget<T>
    };
    for (const auto& entry : entries) {
        if (entry.caller == caller_token && entry.target == target_token) {
            if (expected_offset) {
                *expected_offset = entry.offset;
            }
            return true;
        }
    }
    return false;
}

bool matches_com_info_caller(std::uint32_t caller_token, std::uint32_t* expected_offset = nullptr) {
    std::uint32_t offset = UINT32_MAX;
    switch (caller_token) {
    case 0x06002b1bu: offset = 0x1fu; break;  // WeakReference::Create
    case 0x06002b20u: offset = 0x1au; break;  // WeakReference::set_Target
    case 0x06002b28u: offset = 0x29u; break;  // WeakReference<T>::Create
    case 0x06002b29u: offset = 0x1fu; break;  // WeakReference<T>::SetTarget
    default: return false;
    }
    if (expected_offset) {
        *expected_offset = offset;
    }
    return true;
}

bool matches_sr_caller(std::uint32_t caller_token, std::uint32_t* expected_offset = nullptr) {
    std::uint32_t offset = UINT32_MAX;
    switch (caller_token) {
    case 0x06001f56u:  // SR::GetResourceString
    case 0x06001f57u:  // SR::Format(string, object)
    case 0x06001f58u:  // SR::Format(string, object, object)
    case 0x06001f59u:  // SR::Format(string, object, object, object)
    case 0x06001f5bu:  // SR::Format(IFormatProvider, string, object)
    case 0x06001f5cu:  // SR::Format(IFormatProvider, string, object, object)
        offset = 0x00u;
        break;
    case 0x06001f5au:  // SR::Format(string, object[])
        offset = 0x03u;
        break;
    default:
        return false;
    }
    if (expected_offset) {
        *expected_offset = offset;
    }
    return true;
}

}  // namespace

std::optional<ManagedBinding> LifetimeWrapperProof::binding(ManagedOp op, std::uint32_t token,
                                                            std::uint32_t offset) const {
    if (op != ManagedOp::Call) {
        return std::nullopt;
    }
    if (primary_token && offset == primary_offset && token == primary_token) {
        return primary;
    }
    if (secondary_token && offset == secondary_offset && token == secondary_token) {
        return secondary;
    }
    return std::nullopt;
}

LifetimeService classify_lifetime_service(const BindingScope& scope, Definition method) {
    if (!authenticated_corelib(scope, method.image)) {
        return LifetimeService::None;
    }
    const auto& image = scope.image(method.image);
    if (!valid_method_token(image, method.token)) {
        return LifetimeService::None;
    }
    const auto info = image.method(method.token);
    for (const auto& rule : rules) {
        if (matches_rule(image, info, rule)) {
            return rule.service;
        }
    }
    return LifetimeService::None;
}

LifetimeService classify_lifetime_service_at(const BindingScope& scope, Definition caller, Definition method) {
    if (!authenticated_corelib(scope, method.image) || caller.image != method.image) {
        return LifetimeService::None;
    }
    const auto& image = scope.image(method.image);
    if (!valid_method_token(image, caller.token) || !valid_method_token(image, method.token)) {
        return LifetimeService::None;
    }
    if (matches_unsafe_as_object(image, method.token)) {
        if (caller.token == 0x06007cf8u || caller.token == 0x06007edeu ||
            caller.token == 0x06002b2au || caller.token == 0x06008250u ||
            caller.token == 0x06008252u || caller.token == 0x06008254u) {
            return LifetimeService::LifetimeCheckedCast;
        }
        return LifetimeService::None;
    }
    if (matches_try_get_hash_code(image, method.token)) {
        const auto info = image.method(caller.token);
        if (caller.token == 0x06008251u && info.name == "FindEntry" &&
            info.flags == 0x0083u && !info.impl_flags &&
            matches_hex(info.signature, "2002081300101c") &&
            classify_lifetime_boundary(scope, caller) == LifetimeBoundary::RuntimeLifetime) {
            return LifetimeService::LifetimeTryIdentityHash;
        }
        return LifetimeService::None;
    }
    const auto service = classify_lifetime_service(scope, method);
    if (service == LifetimeService::None || !permitted_caller(scope, caller, service)) {
        return LifetimeService::None;
    }
    return service;
}

LifetimeService classify_lifetime_experiment_at(const BindingScope& scope, Definition caller,
                                                Definition method, LifetimeSiteOptions options) {
    if (!options.resource_key_experiment && !options.com_absent_experiment) {
        return LifetimeService::None;
    }
    if (!authenticated_corelib(scope, method.image) || caller.image != method.image) {
        return LifetimeService::None;
    }
    const auto& image = scope.image(method.image);
    if (!valid_method_token(image, caller.token) || !valid_method_token(image, method.token)) {
        return LifetimeService::None;
    }
    if (options.resource_key_experiment &&
        matches_sr_using_resource_keys(image, method.token) &&
        matches_sr_caller(caller.token)) {
        return LifetimeService::ExperimentResourceKeysTrue;
    }
    if (options.com_absent_experiment) {
        if (matches_com_info_from_object(scope, method.image, method.token) &&
            matches_com_info_caller(caller.token)) {
            return LifetimeService::ExperimentComInfoAbsent;
        }
        if (matches_com_aware_method(image, method.token) &&
            matches_com_refusal_pair(caller.token, method.token)) {
            return LifetimeService::ExperimentComRefusal;
        }
    }
    return LifetimeService::None;
}

const LifetimeServiceDescriptor& describe_lifetime_service(LifetimeService service) noexcept {
    const auto index = static_cast<std::size_t>(service);
    if (index >= sizeof(descriptors) / sizeof(descriptors[0])) {
        return descriptors[0];
    }
    return descriptors[index];
}

LifetimeService verify_gc_finalization_wrapper(const BindingScope& scope, Definition wrapper) {
    if (!authenticated_corelib(scope, wrapper.image)) {
        return LifetimeService::None;
    }
    const auto& image = scope.image(wrapper.image);
    if (!valid_method_token(image, wrapper.token)) {
        return LifetimeService::None;
    }
    const auto& tables = image.tables();
    const auto info = image.method(wrapper.token);
    if (tables.string(tables.column(info.owner, 2)) != "System" ||
        tables.string(tables.column(info.owner, 1)) != "GC" ||
        info.flags != 0x0096u || info.impl_flags != 0u) {
        return LifetimeService::None;
    }
    if (wrapper.token == 0x060005e6u && info.name == "WaitForPendingFinalizers" &&
        matches_hex(info.signature, "000001") &&
        exact_body(image, 0x060005e6u, "28e50500062a") &&
        classify_lifetime_service(scope, {wrapper.image, 0x060005e5u}) ==
            LifetimeService::WaitForPendingFinalizers) {
        return LifetimeService::WaitForPendingFinalizers;
    }
    if (wrapper.token == 0x060005e8u && info.name == "SuppressFinalize" &&
        matches_hex(info.signature, "0001011c") &&
        exact_body(image, 0x060005e8u,
                   "02720707007028990c000602281b81000628468100062c060228e70500062a") &&
        matches_get_method_table(image) &&
        classify_lifetime_service(scope, {wrapper.image, 0x06008146u}) == LifetimeService::HasFinalizer &&
        classify_lifetime_service(scope, {wrapper.image, 0x060005e7u}) == LifetimeService::SuppressFinalize) {
        return LifetimeService::SuppressFinalize;
    }
    if (wrapper.token == 0x060005eau && info.name == "ReRegisterForFinalize" &&
        matches_hex(info.signature, "0001011c") &&
        exact_body(image, 0x060005eau,
                   "02720707007028990c000602281b81000628468100062c0c0f00289500002b28e90500062a") &&
        matches_get_method_table(image) &&
        matches_object_handle_on_stack(image) &&
        classify_lifetime_service(scope, {wrapper.image, 0x06008146u}) == LifetimeService::HasFinalizer &&
        classify_lifetime_service(scope, {wrapper.image, 0x060005e9u}) == LifetimeService::ReRegisterForFinalize) {
        return LifetimeService::ReRegisterForFinalize;
    }
    return LifetimeService::None;
}

LifetimeBoundary classify_lifetime_boundary(const BindingScope& scope, Definition member) {
    if (!authenticated_corelib(scope, member.image)) {
        return LifetimeBoundary::None;
    }
    const auto& image = scope.image(member.image);
    const auto& tables = image.tables();
    const auto tag = member.token >> 24;
    const auto rid = member.token & 0x00ffffffu;
    Definition type = member;
    if (tag == 6u) {
        if (!rid || rid > tables.rows(6)) {
            return LifetimeBoundary::None;
        }
        const auto info = image.method(member.token);
        type = {member.image, info.owner};
        // Method-specific boundaries on GCHandle, GC, and MethodTable.
        const auto tname = tables.string(tables.column(type.token, 1));
        const auto tns = tables.string(tables.column(type.token, 2));
        if (tns == interop && tname == "GCHandle" && info.name == "AddrOfPinnedObject") {
            return LifetimeBoundary::PinningRequired;
        }
        if (tns == "System" && tname == "GC") {
            if (verify_gc_finalization_wrapper(scope, member) != LifetimeService::None ||
                classify_lifetime_service(scope, member) != LifetimeService::None ||
                info.name == "RunFinalizers") {
                return LifetimeBoundary::RuntimeLifetime;
            }
            return LifetimeBoundary::None;
        }
        if (tns == compiler_services && tname == "MethodTable") {
            return classify_lifetime_service(scope, member) == LifetimeService::HasFinalizer
                ? LifetimeBoundary::RuntimeLifetime : LifetimeBoundary::None;
        }
    } else if (tag != 2u || !rid || rid > tables.rows(2)) {
        return LifetimeBoundary::None;
    }

    const auto outer = outermost_enclosing(scope, type);
    const auto name = tables.string(tables.column(outer.token, 1));
    const auto ns = tables.string(tables.column(outer.token, 2));

    // Platform tracing / ETW / EventPipe registration boundary (ADR-0032).
    if ((ns == "System.Buffers" && name == "ArrayPoolEventSource") ||
        (ns == tracing && (name == "EventSource" || name == "EventProvider" ||
                           name == "EtwEventProvider" || name == "EventPipeEventProvider" ||
                           name == "EventPipeInternal" || name == "EventListener"))) {
        return LifetimeBoundary::PlatformEventTracing;
    }
    // COM interop weak-reference extension boundary.
    if (ns == "System" && name == "ComAwareWeakReference") {
        return LifetimeBoundary::ComInteropRequired;
    }
    // Object pinning boundary.
    if (ns == interop && name == "PinnedGCHandle`1") {
        return LifetimeBoundary::PinningRequired;
    }
    // Pure managed runtime lifetime boundary.
    if ((ns == "System.Runtime" && name == "DependentHandle") ||
        (ns == interop && (name == "GCHandle" || name == "GCHandle`1" || name == "WeakGCHandle`1")) ||
        (ns == "System" && (name == "WeakReference" || name == "WeakReference`1" || name == "Gen2GcCallback")) ||
        (ns == compiler_services && name == "ConditionalWeakTable`2") ||
        (ns == "System.Runtime.ConstrainedExecution" && name == "CriticalFinalizerObject")) {
        return LifetimeBoundary::RuntimeLifetime;
    }
    return LifetimeBoundary::None;
}

std::optional<LifetimeWrapperProof> prove_lifetime_wrapper(InstantiationTable& table,
                                                           MethodId caller) {
    if (!caller) {
        return std::nullopt;
    }
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (!method.arguments.empty() || table.type(method.owner).open_definition ||
        !authenticated_corelib(scope, def.image)) {
        return std::nullopt;
    }
    const auto& image = scope.image(def.image);
    const ValueType obj{Kind::Ref, table.primitive(0x1cu)};
    const ValueType boolean{Kind::I32, table.primitive(0x02u)};
    const ValueType nint{Kind::NativeInt, table.primitive(0x18u)};

    const auto gc_kind = verify_gc_finalization_wrapper(scope, def);
    if (gc_kind == LifetimeService::SuppressFinalize) {
        const auto body = image.body(def.token);
        LifetimeWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        // Elide RuntimeHelpers::GetMethodTable (IL_000c..0010); pass obj directly to HasFinalizer.
        for (std::uint32_t i = 0x0cu; i <= 0x10u; ++i) {
            proof.code[i] = 0u;
        }
        proof.primary_offset = 0x11u;
        proof.primary_token = 0x06008146u;
        proof.primary.symbol = table.bind_method(caller, 0x06008146u);
        proof.primary.service = lifetime_service_tag(LifetimeService::HasFinalizer);
        proof.primary.parameters = {obj};
        proof.primary.value = boolean;

        proof.secondary_offset = 0x19u;
        proof.secondary_token = 0x060005e7u;
        proof.secondary.symbol = table.bind_method(caller, 0x060005e7u);
        proof.secondary.service = lifetime_service_tag(LifetimeService::SuppressFinalize);
        proof.secondary.parameters = {obj};
        return proof;
    }
    if (gc_kind == LifetimeService::ReRegisterForFinalize) {
        const auto body = image.body(def.token);
        LifetimeWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        // Elide GetMethodTable (IL_000c..0010) and ldarga.s 0 + ObjectHandleOnStack::Create (IL_0018..001e).
        for (std::uint32_t i = 0x0cu; i <= 0x10u; ++i) {
            proof.code[i] = 0u;
        }
        proof.code[0x18u] = 0x02u;  // ldarg.0
        proof.code[0x19u] = 0x00u;  // nop
        for (std::uint32_t i = 0x1au; i <= 0x1eu; ++i) {
            proof.code[i] = 0u;
        }
        proof.primary_offset = 0x11u;
        proof.primary_token = 0x06008146u;
        proof.primary.symbol = table.bind_method(caller, 0x06008146u);
        proof.primary.service = lifetime_service_tag(LifetimeService::HasFinalizer);
        proof.primary.parameters = {obj};
        proof.primary.value = boolean;

        proof.secondary_offset = 0x1fu;
        proof.secondary_token = 0x060005e9u;
        proof.secondary.symbol = table.bind_method(caller, 0x060005e9u);
        proof.secondary.service = lifetime_service_tag(LifetimeService::ReRegisterForFinalize);
        proof.secondary.parameters = {obj};
        return proof;
    }
    if (def.token == 0x06004d1cu &&
        classify_lifetime_service_at(scope, def, {def.image, 0x06004d1du}) ==
            LifetimeService::DependentAllocWithGcTransition) {
        const auto body = image.body(def.token);
        LifetimeWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        // Replace both ldarga.s + ObjectHandleOnStack::Create<object> pairs with ldarg.0 / ldarg.1.
        proof.code[0x00u] = 0x02u;
        proof.code[0x01u] = 0x00u;
        for (std::uint32_t i = 0x02u; i <= 0x06u; ++i) {
            proof.code[i] = 0u;
        }
        proof.code[0x07u] = 0x03u;
        proof.code[0x08u] = 0x00u;
        for (std::uint32_t i = 0x09u; i <= 0x0du; ++i) {
            proof.code[i] = 0u;
        }
        proof.primary_offset = 0x0eu;
        proof.primary_token = 0x06004d1du;
        proof.primary.symbol = table.bind_method(caller, 0x06004d1du);
        proof.primary.service = lifetime_service_tag(LifetimeService::DependentAllocWithGcTransition);
        proof.primary.parameters = {obj, obj};
        proof.primary.value = nint;
        return proof;
    }
    if (def.token == 0x06007aa4u &&
        classify_lifetime_service_at(scope, def, {def.image, 0x06007aa5u}) ==
            LifetimeService::GcHandleAllocWithGcTransition) {
        const auto body = image.body(def.token);
        LifetimeWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        // Replace ldarga.s 0 + ObjectHandleOnStack::Create<object> with ldarg.0.
        proof.code[0x00u] = 0x02u;
        proof.code[0x01u] = 0x00u;
        for (std::uint32_t i = 0x02u; i <= 0x06u; ++i) {
            proof.code[i] = 0u;
        }
        proof.primary_offset = 0x08u;
        proof.primary_token = 0x06007aa5u;
        proof.primary.symbol = table.bind_method(caller, 0x06007aa5u);
        proof.primary.service = lifetime_service_tag(LifetimeService::GcHandleAllocWithGcTransition);
        proof.primary.parameters = {obj, {Kind::I32, table.method(proof.primary.symbol).parameters.at(1)}};
        proof.primary.value = nint;
        return proof;
    }
    return std::nullopt;
}

bool valid_lifetime_service_site(const InstantiationTable& table, MethodId caller,
                                 const ir::ManagedSite& site, LifetimeSiteOptions options) {
    const auto service = lifetime_service_from_tag(site.binding.service);
    if (service == LifetimeService::None) {
        return false;
    }
    const auto& desc = describe_lifetime_service(service);
    if (!desc.managed_callable || desc.default_authorized) {
        return false;
    }
    if (!caller || !site.binding.symbol) {
        return false;
    }
    const auto& scope = table.scope();
    const auto& caller_info = table.method(caller);
    const auto& sink_info = table.method(site.binding.symbol);
    const auto source = caller_info.definition;
    const auto sink = sink_info.definition;
    if (!authenticated_corelib(scope, source.image) || source.image != sink.image ||
        !caller_info.arguments.empty() ||
        table.type(caller_info.owner).open_definition ||
        table.type(sink_info.owner).open_definition) {
        return false;
    }
    const auto expected_service = desc.experiment_only
        ? classify_lifetime_experiment_at(scope, source, sink, options)
        : classify_lifetime_service_at(scope, source, sink);
    if (expected_service != service) {
        return false;
    }

    const auto& image = scope.image(source.image);
    const auto& b = site.binding;
    if (!(site.result == b.value)) {
        return false;
    }
    const bool is_void = b.value.kind == Kind::Void;
    if (site.destination != (is_void ? 0u : site.source)) {
        return false;
    }

    const auto is_obj = [&](ValueType v) {
        return v.kind == Kind::Ref && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x1cu;
    };
    const auto is_nint = [&](ValueType v) {
        return v.kind == Kind::NativeInt && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x18u;
    };
    const auto is_bool = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x02u;
    };
    const auto is_i32 = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x08u;
    };
    const auto is_void_v = [](ValueType v) {
        return v == ValueType{};
    };
    const auto is_out_obj = [&](ValueType v) {
        return v.kind == Kind::ByRef && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x1cu;
    };
    const auto is_byref_nint = [&](ValueType v) {
        return v.kind == Kind::ByRef && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x18u;
    };
    const auto is_gc_handle_type = [&](ValueType v) {
        if (v.kind != Kind::I32 || !v.type || v.readonly_byref || sink_info.parameters.size() != 2 ||
            v.type != sink_info.parameters[1]) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == scope.find_type(source.image, interop, "GCHandleType");
    };
    const auto is_exact_ref = [&](ValueType v, TypeId expected_type) {
        return v.kind == Kind::Ref && v.type && !v.readonly_byref && v.type == expected_type &&
               is_reference_type(table, v.type);
    };

    // ExperimentComRefusal includes 3 sealed-class instance methods (CallVirt)
    // and 3 static helpers (Call).
    if (service == LifetimeService::ExperimentComRefusal) {
        std::uint32_t expected_offset = UINT32_MAX;
        if (!matches_com_refusal_pair(source.token, sink.token, &expected_offset) ||
            site.il_offset != expected_offset) {
            return false;
        }
        const bool instance = sink.token == 0x06000376u || sink.token == 0x06000377u ||
                              sink.token == 0x06000378u;
        if (!clean_lifetime_binding(b, service, instance)) {
            return false;
        }
        if (instance) {
            if (site.op != ManagedOp::CallVirt || site.count != 1u || !b.parameters.empty() ||
                !is_exact_ref(b.owner, sink_info.owner) ||
                !valid_argument_roots(table, site, true)) {
                return false;
            }
            if (sink.token == 0x06000378u) {
                return sink_info.arguments.size() == 1u &&
                       is_exact_ref(b.value, sink_info.arguments.front()) &&
                       matches_method_spec_at(table, caller, site.il_offset, b.symbol,
                                              il::Code::Callvirt);
            }
            if (!sink_info.arguments.empty() ||
                !matches_direct_call_at(image, source.token, site.il_offset, sink.token,
                                        il::Code::Callvirt)) {
                return false;
            }
            return sink.token == 0x06000376u ? is_obj(b.value) : is_nint(b.value);
        }
        if (site.op != ManagedOp::Call || !sink_info.arguments.empty() ||
            site.count != b.parameters.size() || !valid_argument_roots(table, site, false) ||
            !matches_direct_call_at(image, source.token, site.il_offset, sink.token)) {
            return false;
        }
        if (sink.token == 0x0600037au) {
            return site.count == 1u && is_nint(b.parameters[0]) &&
                   is_exact_ref(b.value, sink_info.result);
        }
        if (sink.token == 0x0600037bu) {
            return site.count == 3u && is_byref_nint(b.parameters[0]) &&
                   is_obj(b.parameters[1]) &&
                   sink_info.parameters.size() == 3u &&
                   is_exact_ref(b.parameters[2], sink_info.parameters[2]) &&
                   is_void_v(b.value);
        }
        return sink.token == 0x0600037cu && site.count == 2u &&
               is_byref_nint(b.parameters[0]) && sink_info.parameters.size() == 2u &&
               is_exact_ref(b.parameters[1], sink_info.parameters[1]) &&
               is_void_v(b.value);
    }

    if (site.op != ManagedOp::Call || !clean_lifetime_binding(b, service, false) ||
        site.count != b.parameters.size() || !valid_argument_roots(table, site, false)) {
        return false;
    }

    if (service == LifetimeService::LifetimeCheckedCast) {
        return site.count == 1u && sink_info.arguments.size() == 1u &&
               table.type(sink_info.owner).arguments.empty() &&
               is_obj(b.parameters[0]) &&
               is_exact_ref(b.value, sink_info.arguments.front()) &&
               matches_checked_cast_offset(source.token, site.il_offset, options) &&
               matches_method_spec_at(table, caller, site.il_offset, b.symbol, il::Code::Call);
    }

    if (!sink_info.arguments.empty() || !table.type(sink_info.owner).arguments.empty() ||
        !matches_wrapper_site_offset(source.token, service, site.il_offset) ||
        !matches_direct_call_at(image, source.token, site.il_offset, sink.token)) {
        return false;
    }

    switch (service) {
    case LifetimeService::HasFinalizer:
        return site.count == 1u && is_obj(b.parameters[0]) && is_bool(b.value);
    case LifetimeService::SuppressFinalize:
    case LifetimeService::ReRegisterForFinalize:
        return site.count == 1u && is_obj(b.parameters[0]) && is_void_v(b.value);
    case LifetimeService::WaitForPendingFinalizers:
        return site.count == 0u && site.il_offset == 0x00u && is_void_v(b.value);
    case LifetimeService::DependentAlloc:
    case LifetimeService::DependentAllocWithGcTransition:
        return site.count == 2u && is_obj(b.parameters[0]) && is_obj(b.parameters[1]) &&
               is_nint(b.value);
    case LifetimeService::DependentGetTarget:
    case LifetimeService::DependentGetDependent:
    case LifetimeService::GcHandleGet:
        return site.count == 1u && is_nint(b.parameters[0]) && is_obj(b.value);
    case LifetimeService::DependentGetTargetAndDependent:
        return site.count == 2u && is_nint(b.parameters[0]) && is_out_obj(b.parameters[1]) &&
               is_obj(b.value);
    case LifetimeService::DependentSetDependent:
    case LifetimeService::GcHandleSet:
        return site.count == 2u && is_nint(b.parameters[0]) && is_obj(b.parameters[1]) &&
               is_void_v(b.value);
    case LifetimeService::DependentSetTargetToNull:
    case LifetimeService::DependentFreeWithGcTransition:
    case LifetimeService::GcHandleFreeWithGcTransition:
    case LifetimeService::GcHandleCheckUninitialized:
        return site.count == 1u && is_nint(b.parameters[0]) && is_void_v(b.value);
    case LifetimeService::DependentFree:
    case LifetimeService::GcHandleFree:
        return site.count == 1u && is_nint(b.parameters[0]) && is_bool(b.value);
    case LifetimeService::GcHandleAlloc:
    case LifetimeService::GcHandleAllocWithGcTransition:
        return site.count == 2u && is_obj(b.parameters[0]) &&
               is_gc_handle_type(b.parameters[1]) && is_nint(b.value);
    case LifetimeService::LifetimeTryIdentityHash:
        return site.count == 1u && site.il_offset == 0x06u &&
               is_obj(b.parameters[0]) && is_i32(b.value);
    case LifetimeService::ExperimentResourceKeysTrue: {
        std::uint32_t expected_offset = UINT32_MAX;
        return matches_sr_caller(source.token, &expected_offset) &&
               site.il_offset == expected_offset && site.count == 0u && is_bool(b.value);
    }
    case LifetimeService::ExperimentComInfoAbsent: {
        std::uint32_t expected_offset = UINT32_MAX;
        return matches_com_info_caller(source.token, &expected_offset) &&
               site.il_offset == expected_offset && site.count == 1u &&
               is_obj(b.parameters[0]) && is_exact_ref(b.value, sink_info.result);
    }
    default:
        return false;
    }
}

bool is_weak_reference_generic(const InstantiationTable& table, TypeId type) {
    if (!type) {
        return false;
    }
    const auto& info = table.type(type);
    const auto& scope = table.scope();
    if (info.open_definition || info.element != 0u || info.arguments.size() != 1u ||
        !authenticated_corelib(scope, info.definition.image) ||
        !is_reference_type(table, info.arguments.front())) {
        return false;
    }
    const auto& image = scope.image(info.definition.image);
    const auto& tables = image.tables();
    if (info.definition.token != 0x0200021eu ||
        tables.string(tables.column(info.definition.token, 1)) != "WeakReference`1" ||
        tables.string(tables.column(info.definition.token, 2)) != "System") {
        return false;
    }
    const auto f0 = tables.column(info.definition.token, 4);
    const auto f1 = (info.definition.token & 0x00ffffffu) == tables.rows(2)
        ? tables.rows(4) + 1u : tables.column(info.definition.token + 1u, 4);
    if (f1 != f0 + 1u) {
        return false;
    }
    const auto field_token = 0x04000000u | f0;
    if (field_token != 0x040007a3u || tables.column(field_token, 0) != 1u ||
        tables.string(tables.column(field_token, 1)) != "_taggedHandle" ||
        !matches_hex(tables.blob(tables.column(field_token, 2)), "0618")) {
        return false;
    }
    if (!valid_method_token(image, 0x06002b2bu)) {
        return false;
    }
    const auto fin = image.method(0x06002b2bu);
    if (fin.owner != info.definition.token || fin.name != "Finalize" ||
        fin.flags != 0x00c4u || fin.impl_flags != 0u || !fin.rva ||
        !matches_hex(fin.signature, "200001")) {
        return false;
    }
    const auto body = image.body(0x06002b2bu);
    return body.has_eh && !body.local_signature && body.clauses.size() == 1u &&
           body.clauses[0].flags == 2u && matches_hex(body.il, "de070228ee060006dc2a");
}

LifetimeHandleLayouts verify_lifetime_layouts(InstantiationTable& table, LayoutTable& layouts) {
    if (!layouts.belongs_to(table)) {
        throw Failure{Error::BadArgument, "LayoutTable belongs to another InstantiationTable"};
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !authenticated_corelib(scope, *core)) {
        throw Failure{Error::Unsupported, "Lifetime layouts require authenticated CoreLib 10.0.14"};
    }
    const auto module = table.module_type(*core);
    const auto nint = table.primitive(0x18);
    const auto& nint_layout = layouts.storage(nint);
    const auto ptr_bytes = nint_layout.size_bytes();
    const auto ptr_align = nint_layout.alignment_bytes();
    if ((ptr_bytes != 4u && ptr_bytes != 8u) || ptr_align != ptr_bytes) {
        throw Failure{Error::Unsupported, "Unexpected native integer pointer layout"};
    }
    const auto& rows = scope.image(*core).tables();

    const auto check_single_nint_struct = [&](const char* ns, const char* type_name,
                                              const char* field_name,
                                              types::TypeId& out_type, types::FieldId& out_field,
                                              std::uint32_t& out_offset, std::uint32_t& out_size) {
        const auto def = scope.find_type(*core, ns, type_name);
        if (!def.token) {
            throw Failure{Error::ResolutionFailed, "Missing CoreLib handle struct"};
        }
        const auto type_id = table.bind_type_in(module, def.token);
        const auto& layout = layouts.storage(type_id);
        const auto fields = table.instance_fields(type_id);
        if (!table.is_value_type(type_id) || fields.size() != 1 ||
            layout.size_bytes() != ptr_bytes || layout.alignment_bytes() != ptr_align ||
            !layout.reference_offsets().empty()) {
            throw Failure{Error::Unsupported, "Unexpected CoreLib handle struct layout", def.token};
        }
        const auto field_id = fields.front();
        const auto& field = table.field(field_id);
        const auto sig = rows.blob(rows.column(field.definition.token, 2));
        if (field.value != nint || field.flags != 1u ||
            rows.string(rows.column(field.definition.token, 1)) != field_name ||
            !matches_hex(sig, "0618")) {
            throw Failure{Error::Unsupported, "Unexpected CoreLib handle field contract", field.definition.token};
        }
        const auto offset = layouts.field_offset(field_id);
        if (offset != 0) {
            throw Failure{Error::Unsupported, "Unexpected CoreLib handle field offset", field.definition.token};
        }
        out_type = type_id;
        out_field = field_id;
        out_offset = offset;
        out_size = layout.size_bytes();
    };

    LifetimeHandleLayouts result{};
    check_single_nint_struct("System.Runtime", "DependentHandle", "_handle",
                             result.dependent_handle, result.dependent_handle_field,
                             result.dependent_handle_offset, result.dependent_handle_size);
    check_single_nint_struct("System.Runtime.InteropServices", "GCHandle", "_handle",
                             result.gc_handle, result.gc_handle_field,
                             result.gc_handle_offset, result.gc_handle_size);

    const auto wr_def = scope.find_type(*core, "System", "WeakReference");
    if (!wr_def.token) {
        throw Failure{Error::ResolutionFailed, "Missing CoreLib System.WeakReference"};
    }
    const auto wr_type = table.bind_type_in(module, wr_def.token);
    const auto wr_layout = layouts.finalizable_object_data(wr_type);
    const auto wr_fields = table.instance_fields(wr_type);
    if (!wr_layout.finalizer || wr_fields.size() != 1 ||
        wr_layout.layout.size_bytes() != ptr_bytes || wr_layout.layout.alignment_bytes() != ptr_align ||
        !wr_layout.layout.reference_offsets().empty()) {
        throw Failure{Error::Unsupported, "Unexpected WeakReference layout or finalizer", wr_def.token};
    }
    const auto wr_field_id = wr_fields.front();
    const auto& wr_field = table.field(wr_field_id);
    const auto wr_sig = rows.blob(rows.column(wr_field.definition.token, 2));
    if (wr_field.value != nint || wr_field.flags != 1u ||
        rows.string(rows.column(wr_field.definition.token, 1)) != "_taggedHandle" ||
        !matches_hex(wr_sig, "0618")) {
        throw Failure{Error::Unsupported, "Unexpected WeakReference handle field", wr_field.definition.token};
    }
    const auto wr_offset = layouts.finalizable_field_offset(wr_field_id);
    if (wr_offset != 0 || table.method(wr_layout.finalizer).definition.token != 0x06002b21u) {
        throw Failure{Error::Unsupported, "Unexpected WeakReference offset or finalizer token", wr_def.token};
    }
    result.weak_reference = wr_type;
    result.weak_reference_field = wr_field_id;
    result.weak_reference_offset = wr_offset;
    result.weak_reference_size = wr_layout.layout.size_bytes();
    result.weak_reference_finalizer = wr_layout.finalizer;

    const auto wr1_def = scope.find_type(*core, "System", "WeakReference`1");
    if (!wr1_def.token) {
        throw Failure{Error::ResolutionFailed, "Missing CoreLib System.WeakReference`1"};
    }
    const auto wr1_open = table.bind_type_token(result.weak_reference_finalizer, wr1_def.token);
    const auto wr1_type = table.construct_unary(wr1_open, table.primitive(0x1cu));
    const auto wr1_layout = layouts.finalizable_object_data(wr1_type);
    const auto wr1_fields = table.instance_fields(wr1_type);
    if (!wr1_layout.finalizer || wr1_fields.size() != 1 ||
        wr1_layout.layout.size_bytes() != ptr_bytes || wr1_layout.layout.alignment_bytes() != ptr_align ||
        !wr1_layout.layout.reference_offsets().empty() ||
        !is_weak_reference_generic(table, wr1_type)) {
        throw Failure{Error::Unsupported, "Unexpected WeakReference<T> layout or finalizer", wr1_def.token};
    }
    const auto wr1_field_id = wr1_fields.front();
    const auto& wr1_field = table.field(wr1_field_id);
    const auto wr1_offset = layouts.finalizable_field_offset(wr1_field_id);
    if (wr1_field.value != nint || wr1_offset != 0 ||
        table.method(wr1_layout.finalizer).definition.token != 0x06002b2bu) {
        throw Failure{Error::Unsupported, "Unexpected WeakReference<T> handle field or finalizer", wr1_def.token};
    }
    result.weak_reference_generic = wr1_type;
    result.weak_reference_generic_field = wr1_field_id;
    result.weak_reference_generic_offset = wr1_offset;
    result.weak_reference_generic_size = wr1_layout.layout.size_bytes();
    result.weak_reference_generic_finalizer = wr1_layout.finalizer;
    return result;
}

}  // namespace novaclr::bcl::net10
