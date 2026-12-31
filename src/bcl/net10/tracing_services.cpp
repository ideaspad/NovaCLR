#include "tracing_services.h"

#include "il/decode.h"
#include "metadata/cli_image.h"
#include "types/layout_table.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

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
constexpr std::string_view tracing_ns = "System.Diagnostics.Tracing";
constexpr std::string_view buffers_ns = "System.Buffers";

// Directly verified from CoreLib 10.0.14 FieldRVA 0x040025c1 (I_00245B58):
// 482C2DB2-C390-47C8-87F8-1A15BFC130FB.
constexpr std::uint8_t event_source_namespace_bytes[16] = {
    0x48u, 0x2cu, 0x2du, 0xb2u, 0xc3u, 0x90u, 0x47u, 0xc8u,
    0x87u, 0xf8u, 0x1au, 0x15u, 0xbfu, 0xc1u, 0x30u, 0xfbu
};

constexpr std::string_view il_06009b5d =
    "0203252d0c2672e1d4017073950c00067a6f4c0a000628349b000603040528319b00062a";

constexpr std::string_view il_06009ad6 =
    "0228f69a0006020373a31d000a7d3d2100042a";

constexpr std::string_view il_06009aa8 =
    "0228f69a0006020373a31d000a7d1e2100042a";

constexpr std::string_view il_06009ada =
    "020273b41d000a7d3f210004166a0a02037d41210004027b412100040b1201e0fe06d99a0006"
    "027b3f21000428b51d000a1200e028770100060c082c17027c3f21000428b61d000a0828e900"
    "000673870c00067a02067d3e2100042a";

constexpr std::string_view locals_06009ada = "07030a11855409";

constexpr std::string_view il_06009aab =
    "020273a71d000a7d202100040204fe06aa9a0006027b2021000428a81d000a28879a00067d1f"
    "210004027b1f2100042d11027c2021000428a91d000a732a1c00067a2a";

constexpr std::string_view il_06009b32 =
    "02057d5e210004027b5e2100042c1c027b5e2100048e69185d2c1028d12100067257d0017073"
    "8a0c00067a037e13050004284c1400062c0b28bd21000673870c00067a042d0b28be21000673"
    "870c00067a02047d4a21000402037d4c2100040228fb9900067d61210004026f5a9b00060d12"
    "03287302000a2d0602286a9b000602fe066f9b000673ce1d000a0a0328959b00060b072d5706"
    "17738c9b00060b0703046fc69a00060228fb9a00067265d00170288a0900062d072870050006"
    "2c2e026f5a9b000613041204285b03000a13061106e01305071811051204287302000a6fd59a"
    "000626de0516e01306dc0428969b00060c082d100618738c9b00060c0803046fc69a00060228"
    "a69b00060207fe137d562100040208fe137d59210004de361307027b5b2100042d080211077d"
    "5b2100040272c7d001700228fb9a0006722f02007011076fae05000628f109000628559b0006"
    "de0028aa9b000613081613091108120928363e0006027b5d210004130a2b1102110a28449b00"
    "06110a7b9a210004130a110a2deb027b5b2100042d0702177d5a210004de0c11092c07110828"
    "3b3e0006dc2a";

constexpr std::string_view locals_06009b32 =
    "070b151284c00112a6a812a6b412a6b41511870001051511870001050f0545100512824c1c02"
    "12a6d0";

struct Rule {
    std::uint32_t token;
    std::uint32_t owner_token;
    std::string_view name_space;
    std::string_view type;
    std::string_view name;
    std::string_view signature;
    std::uint32_t flags;
    std::uint32_t impl;
    TracingService service;
    std::string_view import_module;
    std::string_view import_name;
    std::string_view exact_il;
    std::uint32_t exact_locals = 0u;
};

constexpr Rule rules[] = {
    {0x06000c0eu, 0x020000eeu, "System", "AppContext", "TryGetSwitch",
     "0002020e1002", 0x0096u, 0x0000u, TracingService::TryGetTracingSwitch, {}, {}, {}},
    {0x06009b56u, 0x020009aau, tracing_ns, "EventSource", "ValidateSettings",
     "000111a6c411a6c4", 0x0091u, 0x0000u, TracingService::ValidateEventSourceSettings, {}, {}, {}},
    {0x06009b34u, 0x020009aau, tracing_ns, "EventSource", "GenerateGuidFromName",
     "00011185540e", 0x0091u, 0x0000u, TracingService::EventSourceGuidFromName, {}, {}, {}},
    {0x06009b6au, 0x020009aau, tracing_ns, "EventSource", "InitializeProviderMetadata",
     "200001", 0x0081u, 0x0000u, TracingService::InitializeProviderMetadata, {}, {}, {}},
    {0x06000570u, 0x0200008eu, "System", "Environment", "get_IsWindows8OrAbove",
     "000002", 0x0893u, 0x0000u, TracingService::IsWindows8OrAbove, {}, {}, {}},
    {0x06000177u, 0x02000033u, "", "Advapi32", "EventRegister",
     "0004090f1185541b0907010f11855408050a0a0f1180d40f010f010f0a",
     0x2093u, 0x0080u, TracingService::EtwRegister, "advapi32.dll", "EventRegister", {}},
    {0x060000e9u, 0x02000008u, "", "Kernel32", "GetMessage",
     "00010e08", 0x0093u, 0x0000u, TracingService::FormatTracingError, {}, {}, {}},
    {0x0600017au, 0x02000033u, "", "Advapi32", "EventUnregister",
     "0001090a", 0x2093u, 0x0080u, TracingService::EtwUnregister, "advapi32.dll", "EventUnregister", {}},
    {0x06009ad5u, 0x020009a2u, tracing_ns, "EventProvider", "SetInformation",
     "2003081180d80f0109", 0x0083u, 0x0000u, TracingService::EventProviderSetInformationSpan, {}, {}, {}},
    {0x06009a87u, 0x02000997u, tracing_ns, "EventPipeInternal", "CreateProvider",
     "0003180e1b0907010f0508050a0a0f1180d40f010f01",
     0x0093u, 0x0000u, TracingService::EventPipeCreateProvider, {}, {}, {}},
    {0x06009a8au, 0x02000997u, tracing_ns, "EventPipeInternal", "DeleteProvider",
     "00010118", 0x2093u, 0x0080u, TracingService::EventPipeDeleteProvider,
     "QCall", "EventPipeInternal_DeleteProvider", {}},
    {0x06009ba6u, 0x020009b2u, tracing_ns, "EventListener", "AddEventSource",
     "00010112a6a8", 0x0093u, 0x0000u, TracingService::RegisterEventSource, {}, {}, {}},
    {0x06009b55u, 0x020009aau, tracing_ns, "EventSource", "ReportOutOfBandMessage",
     "2001010e", 0x0083u, 0x0000u, TracingService::ReportOutOfBandMessage, {}, {}, {}},
    {0x06009baau, 0x020009b2u, tracing_ns, "EventListener", "get_EventListenersLock",
     "00001c", 0x0893u, 0x0000u, TracingService::GetEventListenersLock, {}, {}, {}},
    {0x06009b44u, 0x020009aau, tracing_ns, "EventSource", "DoCommand",
     "20010112a6d0", 0x0083u, 0x0000u, TracingService::DoEventCommand, {}, {}, {}},
    {0x06009b49u, 0x020009aau, tracing_ns, "EventSource", "SendManifest",
     "2001011d05", 0x0081u, 0x0000u, TracingService::EventSourceSendManifest, {}, {}, {}},
    {0x06009afdu, 0x020009aau, tracing_ns, "EventSource", "IsEnabled",
     "200002", 0x0086u, 0x0000u, TracingService::EventSourceIsEnabled, {}, {}, "027b522100042a"},
    {0x060039e0u, 0x02000313u, buffers_ns, "ArrayPoolEventSource", "BufferRented",
     "20040108080808", 0x0083u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x060039e1u, 0x02000313u, buffers_ns, "ArrayPoolEventSource", "BufferAllocated",
     "20050108080808118c50", 0x0083u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x060039e5u, 0x02000313u, buffers_ns, "ArrayPoolEventSource", "BufferDropped",
     "20050108080808118c54", 0x0083u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x06009b15u, 0x020009aau, tracing_ns, "EventSource", "WriteEvent",
     "20010108", 0x0084u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x06009b16u, 0x020009aau, tracing_ns, "EventSource", "WriteEvent",
     "2002010808", 0x0084u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x06009b17u, 0x020009aau, tracing_ns, "EventSource", "WriteEvent",
     "200301080808", 0x0084u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x06009b18u, 0x020009aau, tracing_ns, "EventSource", "WriteEvent",
     "20040108080808", 0x0084u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x06009b19u, 0x020009aau, tracing_ns, "EventSource", "WriteEvent",
     "200201080a", 0x0084u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x06009b1au, 0x020009aau, tracing_ns, "EventSource", "WriteEvent",
     "200301080a0a", 0x0084u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x06009b1bu, 0x020009aau, tracing_ns, "EventSource", "WriteEvent",
     "200401080a0a0a", 0x0084u, 0x0000u, TracingService::WriteEventScalars, {}, {}, {}},
    {0x06009b1cu, 0x020009aau, tracing_ns, "EventSource", "WriteEvent",
     "200201080e", 0x0084u, 0x0000u, TracingService::WriteEventString, {}, {}, {}},
    {0x06003e36u, 0x02000391u, "System.Threading", "Monitor", "Enter",
     "0002011c1002", 0x0096u, 0x0000u, TracingService::EnterEventListenersLock, {}, {},
     "03472c0528373e0006021428990c000602282f3e00062d060228323e00060317522a", 0u},
    {0x06003e3bu, 0x02000391u, "System.Threading", "Monitor", "Exit",
     "0001011c", 0x0096u, 0x0000u, TracingService::ExitEventListenersLock, {}, {},
     "021428990c00060228383e00060a062d012a0602283a3e00062a", 0x110006d7u},
};

constexpr TracingServiceDescriptor descriptors[] = {
    {TracingService::None, LifetimeBoundary::None, true, false, false, false, false, false},
    {TracingService::TryGetTracingSwitch, LifetimeBoundary::PlatformEventTracing, true, false, true, false, false, false},
    {TracingService::ValidateEventSourceSettings, LifetimeBoundary::PlatformEventTracing, true, false, false, false, false, false},
    {TracingService::EventSourceGuidFromName, LifetimeBoundary::PlatformEventTracing, true, true, false, false, false, false},
    {TracingService::ValidateEventSourceInitArgs, LifetimeBoundary::PlatformEventTracing, true, true, false, false, false, false},
    {TracingService::InitializeProviderMetadata, LifetimeBoundary::PlatformEventTracing, true, false, false, false, false, false},
    {TracingService::IsProviderKindEnabled, LifetimeBoundary::PlatformEventTracing, true, true, false, false, false, false},
    {TracingService::IsWindows8OrAbove, LifetimeBoundary::PlatformEventTracing, true, false, false, false, false, false},
    {TracingService::NewProviderWeakRef, LifetimeBoundary::PlatformEventTracing, true, true, false, true, false, false},
    {TracingService::EtwRegister, LifetimeBoundary::PlatformEventTracing, true, true, true, false, true, false},
    {TracingService::FormatTracingError, LifetimeBoundary::PlatformEventTracing, true, false, false, true, false, false},
    {TracingService::EtwUnregister, LifetimeBoundary::PlatformEventTracing, true, false, false, false, true, false},
    {TracingService::EventProviderSetInformationSpan, LifetimeBoundary::PlatformEventTracing, true, true, false, false, true, false},
    {TracingService::EventPipeCreateProvider, LifetimeBoundary::PlatformEventTracing, true, true, false, false, true, false},
    {TracingService::EventPipeDeleteProvider, LifetimeBoundary::PlatformEventTracing, true, false, false, false, true, false},
    {TracingService::RegisterEventSource, LifetimeBoundary::PlatformEventTracing, true, false, false, false, false, false},
    {TracingService::ReportOutOfBandMessage, LifetimeBoundary::PlatformEventTracing, true, true, false, false, true, false},
    {TracingService::GetEventListenersLock, LifetimeBoundary::PlatformEventTracing, true, false, false, true, false, false},
    {TracingService::DoEventCommand, LifetimeBoundary::PlatformEventTracing, true, false, false, false, false, false},
    {TracingService::EventSourceSendManifest, LifetimeBoundary::PlatformEventTracing, true, false, false, false, true, false},
    {TracingService::EventSourceIsEnabled, LifetimeBoundary::PlatformEventTracing, false, false, false, false, false, false},
    {TracingService::WriteEventScalars, LifetimeBoundary::PlatformEventTracing, false, false, false, false, true, false},
    {TracingService::WriteEventString, LifetimeBoundary::PlatformEventTracing, false, false, false, false, true, false},
    {TracingService::EnterEventListenersLock, LifetimeBoundary::PlatformEventTracing, true, false, true, false, false, false},
    {TracingService::ExitEventListenersLock, LifetimeBoundary::PlatformEventTracing, true, false, false, false, false, false},
};

bool matches_hex(Bytes bytes, std::string_view hex) {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 != 0u || bytes.size != hex.size() / 2) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15u] != hex[2 * i + 1]) {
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

bool valid_type_token(const metadata::CliImage& image, std::uint32_t token) {
    const auto rid = token & 0x00ffffffu;
    return (token >> 24) == 2u && rid != 0u && rid <= image.tables().rows(2);
}

bool matches_import(const CliTables& tables, std::uint32_t token,
                    std::string_view expected_module, std::string_view expected_name) {
    const auto forwarded = ((token & 0x00ffffffu) << 1) | 1u;
    bool found = false;
    for (std::uint32_t i = 1; i <= tables.rows(28); ++i) {
        const auto row = 0x1c000000u | i;
        if (tables.column(row, 1) != forwarded) {
            continue;
        }
        const auto mod = 0x1a000000u | tables.column(row, 3);
        if (found || tables.column(row, 0) != 0x101u ||
            tables.string(tables.column(row, 2)) != expected_name ||
            tables.string(tables.column(mod, 0)) != expected_module) {
            return false;
        }
        found = true;
    }
    return found;
}

bool matches_rule(const metadata::CliImage& image, const MethodInfo& method, const Rule& rule) {
    const auto& tables = image.tables();
    if (method.token != rule.token || method.owner != rule.owner_token ||
        method.flags != rule.flags || method.impl_flags != rule.impl ||
        method.name != rule.name ||
        tables.string(tables.column(method.owner, 1)) != rule.type ||
        tables.string(tables.column(method.owner, 2)) != rule.name_space ||
        !matches_hex(method.signature, rule.signature)) {
        return false;
    }
    if (!rule.import_module.empty()) {
        return method.rva == 0u &&
               matches_import(tables, method.token, rule.import_module, rule.import_name);
    }
    if (!method.rva) {
        return false;
    }
    if (!rule.exact_il.empty()) {
        const auto body = image.body(method.token);
        if (body.has_eh || body.local_signature != rule.exact_locals ||
            !matches_hex(body.il, rule.exact_il)) {
            return false;
        }
    }
    return true;
}

bool matches_projected_slot(const metadata::CliImage& image, std::uint32_t caller_token,
                            std::uint32_t target_token, TracingService& out_service) {
    const auto& tables = image.tables();
    const auto info = image.method(target_token);
    if (caller_token == 0x06009b32u && target_token == 0x060021d1u) {
        if (info.owner == 0x020001d5u && info.flags == 0x0893u && info.impl_flags == 0u &&
            info.name == "get_EventSource_TraitEven" &&
            tables.string(tables.column(info.owner, 1)) == "SR" &&
            tables.string(tables.column(info.owner, 2)) == "System" &&
            matches_hex(info.signature, "00000e")) {
            out_service = TracingService::ValidateEventSourceInitArgs;
            return true;
        }
        return false;
    }
    if (caller_token == 0x06009b32u && (target_token == 0x06009b95u || target_token == 0x06009b96u)) {
        const bool etw = target_token == 0x06009b95u;
        if (info.owner == 0x020009b0u && info.flags == 0x0093u && info.impl_flags == 0u &&
            info.name == (etw ? "TryGetPreregisteredEtwProvider" : "TryGetPreregisteredEventPipeProvider") &&
            tables.string(tables.column(info.owner, 1)) == "EventSourceInitHelper" &&
            tables.string(tables.column(info.owner, 2)) == tracing_ns &&
            matches_hex(info.signature, etw ? "000112a6b4118554" : "000112a6b40e")) {
            out_service = TracingService::IsProviderKindEnabled;
            return true;
        }
        return false;
    }
    if ((caller_token == 0x06009ad6u || caller_token == 0x06009aa8u) && target_token == 0x06002b22u) {
        if (info.owner == 0x0200021eu && info.flags == 0x1886u && info.impl_flags == 0u &&
            info.name == ".ctor" &&
            tables.string(tables.column(info.owner, 1)) == "WeakReference`1" &&
            tables.string(tables.column(info.owner, 2)) == "System" &&
            matches_hex(info.signature, "2001011300")) {
            out_service = TracingService::NewProviderWeakRef;
            return true;
        }
        return false;
    }
    return false;
}

bool matches_wrapper_06009b5d(const metadata::CliImage& image) {
    if (!valid_method_token(image, 0x06009b5du)) {
        return false;
    }
    const auto info = image.method(0x06009b5du);
    if (info.owner != 0x020009aau || info.flags != 0x1886u || info.impl_flags != 0u ||
        info.name != ".ctor" || !info.rva || !matches_hex(info.signature, "2003010e11a6c41d0e")) {
        return false;
    }
    const auto body = image.body(0x06009b5du);
    return !body.has_eh && !body.local_signature && matches_hex(body.il, il_06009b5d);
}

bool matches_wrapper_provider_ctor(const metadata::CliImage& image, std::uint32_t token) {
    const bool is_etw = token == 0x06009ad6u;
    if (!is_etw && token != 0x06009aa8u) {
        return false;
    }
    if (!valid_method_token(image, token)) {
        return false;
    }
    const auto info = image.method(token);
    if (info.owner != (is_etw ? 0x020009a5u : 0x0200099cu) || info.flags != 0x1883u ||
        info.impl_flags != 0u || info.name != ".ctor" || !info.rva ||
        !matches_hex(info.signature, "20010112a688")) {
        return false;
    }
    const auto body = image.body(token);
    return !body.has_eh && !body.local_signature &&
           matches_hex(body.il, is_etw ? il_06009ad6 : il_06009aa8);
}

bool matches_wrapper_06009ada(const metadata::CliImage& image) {
    if (!valid_method_token(image, 0x06009adau)) {
        return false;
    }
    const auto info = image.method(0x06009adau);
    if (info.owner != 0x020009a5u || info.flags != 0x02c3u || info.impl_flags != 0u ||
        info.name != "Register" || !info.rva || !matches_hex(info.signature, "2002011185540e")) {
        return false;
    }
    const auto body = image.body(0x06009adau);
    if (body.has_eh || body.local_signature != 0x11000d94u || !matches_hex(body.il, il_06009ada)) {
        return false;
    }
    const auto& tables = image.tables();
    return matches_hex(tables.blob(tables.column(body.local_signature, 0)), locals_06009ada);
}

bool matches_wrapper_06009aab(const metadata::CliImage& image) {
    if (!valid_method_token(image, 0x06009aabu)) {
        return false;
    }
    const auto info = image.method(0x06009aabu);
    if (info.owner != 0x0200099cu || info.flags != 0x02c3u || info.impl_flags != 0u ||
        info.name != "Register" || !info.rva || !matches_hex(info.signature, "2002011185540e")) {
        return false;
    }
    const auto body = image.body(0x06009aabu);
    return !body.has_eh && !body.local_signature && matches_hex(body.il, il_06009aab);
}

bool matches_wrapper_06009b32(const metadata::CliImage& image) {
    if (!valid_method_token(image, 0x06009b32u)) {
        return false;
    }
    const auto info = image.method(0x06009b32u);
    if (info.owner != 0x020009aau || info.flags != 0x0081u || info.impl_flags != 0u ||
        info.name != "Initialize" || !info.rva ||
        !matches_hex(info.signature, "2003011185540e1d0e")) {
        return false;
    }
    const auto body = image.body(0x06009b32u);
    if (!body.has_eh || body.local_signature != 0x11000da6u || body.clauses.size() != 3u ||
        !matches_hex(body.il, il_06009b32)) {
        return false;
    }
    const auto& c0 = body.clauses[0];
    const auto& c1 = body.clauses[1];
    const auto& c2 = body.clauses[2];
    if (c0.flags != 2u || c0.try_offset != 0xc8u || c0.try_length != 0x21u ||
        c0.handler_offset != 0xe9u || c0.handler_length != 0x05u ||
        c0.class_token_or_filter_offset != 0u) {
        return false;
    }
    if (c1.flags != 0u || c1.try_offset != 0x00u || c1.try_length != 0x122u ||
        c1.handler_offset != 0x122u || c1.handler_length != 0x36u ||
        c1.class_token_or_filter_offset != 0x02000093u) {
        return false;
    }
    if (c2.flags != 2u || c2.try_offset != 0x162u || c2.try_length != 0x39u ||
        c2.handler_offset != 0x19bu || c2.handler_length != 0x0cu ||
        c2.class_token_or_filter_offset != 0u) {
        return false;
    }
    const auto& tables = image.tables();
    return matches_hex(tables.blob(tables.column(body.local_signature, 0)), locals_06009b32);
}

bool permitted_caller_offset(TracingService service, std::uint32_t caller_token,
                             std::uint32_t target_token, std::uint32_t* expected_offset = nullptr) {
    struct Entry {
        TracingService service;
        std::uint32_t caller;
        std::uint32_t target;
        std::uint32_t offset;
    };
    constexpr Entry entries[] = {
        {TracingService::TryGetTracingSwitch, 0x06009b6eu, 0x06000c0eu, 0x07u},
        {TracingService::TryGetTracingSwitch, 0x06009af8u, 0x06000c0eu, 0x07u},
        {TracingService::TryGetTracingSwitch, 0x06009afau, 0x06000c0eu, 0x07u},
        {TracingService::ValidateEventSourceSettings, 0x06009b31u, 0x06009b56u, 0x25u},
        {TracingService::ValidateEventSourceSettings, 0x06009b12u, 0x06009b56u, 0x25u},
        {TracingService::EventSourceGuidFromName, 0x06009b5du, 0x06009b34u, 0x16u},
        {TracingService::ValidateEventSourceInitArgs, 0x06009b32u, 0x060021d1u, 0x0bu},
        {TracingService::InitializeProviderMetadata, 0x06009b32u, 0x06009b6au, 0x7bu},
        {TracingService::IsProviderKindEnabled, 0x06009b32u, 0x06009b95u, 0x90u},
        {TracingService::IsProviderKindEnabled, 0x06009b32u, 0x06009b96u, 0xf1u},
        {TracingService::IsWindows8OrAbove, 0x06009b32u, 0x06000570u, 0xb9u},
        {TracingService::NewProviderWeakRef, 0x06009ad6u, 0x06002b22u, 0x08u},
        {TracingService::NewProviderWeakRef, 0x06009aa8u, 0x06002b22u, 0x08u},
        {TracingService::EtwRegister, 0x06009adau, 0x06000177u, 0x34u},
        {TracingService::FormatTracingError, 0x06009adau, 0x060000e9u, 0x49u},
        {TracingService::EtwUnregister, 0x06009adbu, 0x0600017au, 0x0eu},
        {TracingService::EventProviderSetInformationSpan, 0x06009b32u, 0x06009ad5u, 0xe1u},
        {TracingService::EventPipeCreateProvider, 0x06009aabu, 0x06009a87u, 0x1fu},
        {TracingService::EventPipeDeleteProvider, 0x06009aacu, 0x06009a8au, 0x0eu},
        {TracingService::RegisterEventSource, 0x06009b32u, 0x06009ba6u, 0x109u},
        {TracingService::ReportOutOfBandMessage, 0x06009b32u, 0x06009b55u, 0x151u},
        {TracingService::GetEventListenersLock, 0x06009b32u, 0x06009baau, 0x158u},
        {TracingService::GetEventListenersLock, 0x06009ac8u, 0x06009baau, 0x14u},
        {TracingService::DoEventCommand, 0x06009b32u, 0x06009b44u, 0x178u},
        {TracingService::EventSourceSendManifest, 0x06009b2du, 0x06009b49u, 0x1cu},
        {TracingService::EnterEventListenersLock, 0x06009b32u, 0x06003e36u, 0x166u},
        {TracingService::EnterEventListenersLock, 0x06009ac8u, 0x06003e36u, 0x1fu},
        {TracingService::ExitEventListenersLock, 0x06009b32u, 0x06003e3bu, 0x1a1u},
        {TracingService::ExitEventListenersLock, 0x06009ac8u, 0x06003e3bu, 0x3bu},
    };
    for (const auto& entry : entries) {
        if (entry.service == service && entry.caller == caller_token &&
            entry.target == target_token) {
            if (expected_offset) {
                *expected_offset = entry.offset;
            }
            return true;
        }
    }
    return false;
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

bool derives_from(const InstantiationTable& table, TypeId derived, TypeId base) {
    if (!derived || !base) {
        return false;
    }
    if (derived == base) {
        return true;
    }
    const auto& base_info = table.type(base);
    if (base_info.element == 0x1cu) {
        return is_reference_type(table, derived);
    }
    if (!is_reference_type(table, derived) || base_info.element != 0u ||
        !base_info.arguments.empty()) {
        return false;
    }
    const auto& scope = table.scope();
    auto cur = table.type(derived).definition;
    for (unsigned depth = 0; depth < 64u && cur.token; ++depth) {
        if (cur == base_info.definition) {
            return true;
        }
        const auto& tables = scope.image(cur.image).tables();
        const auto coded = tables.column(cur.token, 3);
        if (!coded) {
            return false;
        }
        const auto tag = coded & 3u;
        if (tag == 0u || tag == 1u) {
            cur = scope.type(cur.image, (tag ? 0x01000000u : 0x02000000u) | (coded >> 2));
        } else if (tag == 2u) {
            const auto blob = tables.blob(tables.column(0x1b000000u | (coded >> 2), 0));
            if (blob.size < 3u || blob.data[0] != 0x15u || blob.data[1] != 0x12u) {
                return false;
            }
            std::uint32_t raw = 0;
            const auto b0 = blob.data[2];
            if ((b0 & 0x80u) == 0u) {
                raw = b0;
            } else if ((b0 & 0xc0u) == 0x80u && blob.size >= 4u) {
                raw = (static_cast<std::uint32_t>(b0 & 0x3fu) << 8) | blob.data[3];
            } else if ((b0 & 0xe0u) == 0xc0u && blob.size >= 6u) {
                raw = (static_cast<std::uint32_t>(b0 & 0x1fu) << 24) |
                      (static_cast<std::uint32_t>(blob.data[3]) << 16) |
                      (static_cast<std::uint32_t>(blob.data[4]) << 8) | blob.data[5];
            } else {
                return false;
            }
            const auto gtag = raw & 3u;
            if (gtag > 1u) {
                return false;
            }
            cur = scope.type(cur.image, (gtag ? 0x01000000u : 0x02000000u) | (raw >> 2));
        } else {
            return false;
        }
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

bool matches_public_call_at(const InstantiationTable& table, MethodId caller,
                            std::uint32_t il_offset, Definition sink_def, il::Code expected_code) {
    const auto& source = table.method(caller);
    const auto image_id = source.definition.image;
    const auto& image = table.scope().image(image_id);
    const auto body = image.body(source.definition.token);
    for (const auto& ins : il::decode(body.il)) {
        if (ins.il_offset != il_offset) {
            continue;
        }
        if (!ins.prefixes.empty() || ins.code != expected_code) {
            return false;
        }
        const auto tag = ins.operand >> 24;
        if (tag != 0x06u && tag != 0x0au) {
            return false;
        }
        try {
            return table.scope().method(image_id, ins.operand) == sink_def;
        } catch (const Failure&) {
            return false;
        }
    }
    return false;
}

bool clean_tracing_binding(const InstantiationTable& table, const ManagedBinding& b,
                           ManagedOp op, TracingService service, bool allow_instance_owner) {
    if (!b.symbol || (!allow_instance_owner && !(b.owner == ValueType{})) ||
        b.constrained_type ||
        b.constructor || b.delegate || b.function ||
        b.string_length != UINT32_MAX || b.writes_receiver ||
        b.numeric != ir::Numeric::None || b.unaligned || b.readonly_element ||
        b.transfer != ir::CallTransfer::Normal || b.vararg_start != UINT32_MAX ||
        b.returns_typed_reference || b.argument_frame || b.nonzero_result ||
        b.host_callback || b.readonly_field || b.readonly_receiver) {
        return false;
    }
    if (!allow_instance_owner || op == ManagedOp::Call) {
        if (b.receiver_type != 0u) {
            return false;
        }
    } else if (b.receiver_type != 0u && !derives_from(table, b.receiver_type, b.owner.type)) {
        return false;
    }
    const bool expects_write_last =
        service == TracingService::TryGetTracingSwitch ||
        service == TracingService::EtwRegister ||
        service == TracingService::EnterEventListenersLock;
    return b.writes_last_argument == expects_write_last;
}

bool valid_tracing_roots(const InstantiationTable& table, const ir::ManagedSite& site,
                         bool has_owner) {
    if (site.source > UINT32_MAX - site.count) {
        return false;
    }
    const auto check_slot = [&](std::uint32_t slot, ValueType expected) {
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
                if (root.value.type != 0u && !derives_from(table, root.value.type, expected.type)) {
                    return false;
                }
            } else if (expected.kind == Kind::ByRef || expected.kind == Kind::Value) {
                if (!(root.value == expected) || root.value.readonly_byref) {
                    return false;
                }
            } else {
                return false;
            }
        }
        const bool needs_root = expected.kind == Kind::Ref || expected.kind == Kind::ByRef ||
                                expected.kind == Kind::Value;
        return matches == (needs_root ? 1u : 0u);
    };

    std::uint32_t index = 0;
    if (has_owner) {
        if (!check_slot(site.source, site.binding.owner)) {
            return false;
        }
        ++index;
    }
    for (const auto& param : site.binding.parameters) {
        if (!check_slot(site.source + index, param)) {
            return false;
        }
        ++index;
    }
    return index == site.count;
}

// Pure platform-neutral SHA-1 (FIPS 180-4) used exclusively for deterministic
// EventSource v5 provider GUID derivation (0x06009b34).
struct Sha1State {
    std::uint32_t h[5] = {
        0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u
    };
    std::uint8_t block[64]{};
    std::size_t block_len = 0;
    std::uint64_t total_bits = 0;

    static std::uint32_t rotl(std::uint32_t v, unsigned bits) noexcept {
        return (v << bits) | (v >> (32u - bits));
    }

    void process_block(const std::uint8_t b[64]) noexcept {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(b[4 * i]) << 24) |
                   (static_cast<std::uint32_t>(b[4 * i + 1]) << 16) |
                   (static_cast<std::uint32_t>(b[4 * i + 2]) << 8) |
                   static_cast<std::uint32_t>(b[4 * i + 3]);
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1u);
        }
        std::uint32_t a = h[0];
        std::uint32_t b0 = h[1];
        std::uint32_t c = h[2];
        std::uint32_t d = h[3];
        std::uint32_t e = h[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0;
            std::uint32_t k = 0;
            if (i < 20) {
                f = (b0 & c) | ((~b0) & d);
                k = 0x5a827999u;
            } else if (i < 40) {
                f = b0 ^ c ^ d;
                k = 0x6ed9eba1u;
            } else if (i < 60) {
                f = (b0 & c) | (b0 & d) | (c & d);
                k = 0x8f1bbcdcu;
            } else {
                f = b0 ^ c ^ d;
                k = 0xca62c1d6u;
            }
            const std::uint32_t temp = rotl(a, 5u) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl(b0, 30u);
            b0 = a;
            a = temp;
        }
        h[0] += a;
        h[1] += b0;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }

    void update(const std::uint8_t* data, std::size_t len) noexcept {
        for (std::size_t i = 0; i < len; ++i) {
            block[block_len++] = data[i];
            total_bits += 8u;
            if (block_len == 64u) {
                process_block(block);
                block_len = 0;
            }
        }
    }

    void update_byte(std::uint8_t byte) noexcept {
        block[block_len++] = byte;
        total_bits += 8u;
        if (block_len == 64u) {
            process_block(block);
            block_len = 0;
        }
    }

    void finish(std::uint8_t out[20]) noexcept {
        const std::uint64_t bits = total_bits;
        update_byte(0x80u);
        while (block_len != 56u) {
            update_byte(0x00u);
        }
        for (int i = 7; i >= 0; --i) {
            block[block_len++] = static_cast<std::uint8_t>((bits >> (i * 8)) & 0xffu);
        }
        process_block(block);
        for (int i = 0; i < 5; ++i) {
            out[4 * i] = static_cast<std::uint8_t>((h[i] >> 24) & 0xffu);
            out[4 * i + 1] = static_cast<std::uint8_t>((h[i] >> 16) & 0xffu);
            out[4 * i + 2] = static_cast<std::uint8_t>((h[i] >> 8) & 0xffu);
            out[4 * i + 3] = static_cast<std::uint8_t>(h[i] & 0xffu);
        }
    }
};

char16_t invariant_upper(char16_t c) noexcept {
    if (c >= u'a' && c <= u'z') {
        return static_cast<char16_t>(c - u'a' + u'A');
    }
    if ((c >= 0x00e0u && c <= 0x00f6u) || (c >= 0x00f8u && c <= 0x00feu)) {
        return static_cast<char16_t>(c - 0x0020u);
    }
    return c;
}

}  // namespace

std::optional<ManagedBinding> TracingWrapperProof::binding(ManagedOp op, std::uint32_t token,
                                                           std::uint32_t offset) const {
    for (const auto& entry : bindings) {
        if (entry.op == op && entry.token == token && entry.offset == offset) {
            return entry.binding;
        }
    }
    return std::nullopt;
}

TracingService classify_tracing_service(const BindingScope& scope, Definition method) {
    if (!authenticated_corelib(scope, method.image)) {
        return TracingService::None;
    }
    const auto& image = scope.image(method.image);
    if (!valid_method_token(image, method.token)) {
        return TracingService::None;
    }
    const auto info = image.method(method.token);
    for (const auto& rule : rules) {
        if (matches_rule(image, info, rule)) {
            return rule.service;
        }
    }
    return TracingService::None;
}

TracingService classify_tracing_service_at(const BindingScope& scope, Definition caller,
                                           Definition method) {
    if (!authenticated_corelib(scope, method.image)) {
        return TracingService::None;
    }
    const auto& image = scope.image(method.image);
    if (!valid_method_token(image, method.token)) {
        return TracingService::None;
    }
    // Public-callable EventSource services (IsEnabled / WriteEventScalars /
    // WriteEventString) may be called by any assembly (CoreLib or user code)
    // once allow_tracing is explicitly sealed.
    const auto direct = classify_tracing_service(scope, method);
    if (direct == TracingService::EventSourceIsEnabled ||
        direct == TracingService::WriteEventScalars ||
        direct == TracingService::WriteEventString) {
        return direct;
    }
    // All remaining 19 services are strictly caller-restricted to authenticated
    // CoreLib 10.0.14 wrapper/internal methods.
    if (caller.image != method.image || !valid_method_token(image, caller.token)) {
        return TracingService::None;
    }
    if (direct != TracingService::None) {
        return permitted_caller_offset(direct, caller.token, method.token)
            ? direct : TracingService::None;
    }
    TracingService projected = TracingService::None;
    if (matches_projected_slot(image, caller.token, method.token, projected) &&
        permitted_caller_offset(projected, caller.token, method.token)) {
        return projected;
    }
    return TracingService::None;
}

const TracingServiceDescriptor& describe_tracing_service(TracingService service) noexcept {
    const auto index = static_cast<std::size_t>(service);
    if (index >= sizeof(descriptors) / sizeof(descriptors[0])) {
        return descriptors[0];
    }
    return descriptors[index];
}

std::optional<TracingWrapperProof> prove_tracing_wrapper(InstantiationTable& table,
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
    const auto mod = table.module_type(def.image);
    const auto str_id = table.primitive(0x0eu);
    const auto i32_id = table.primitive(0x08u);
    const auto u32_id = table.primitive(0x09u);
    const auto i64_id = table.primitive(0x0au);
    const auto u8_id = table.primitive(0x05u);
    const auto bool_id = table.primitive(0x02u);
    const auto obj_id = table.primitive(0x1cu);
    const auto nint_id = table.primitive(0x18u);

    const ValueType str_v{Kind::Ref, str_id};
    const ValueType i32_v{Kind::I32, i32_id};
    const ValueType u32_v{Kind::I32, u32_id};
    const ValueType bool_v{Kind::I32, bool_id};
    const ValueType nint_v{Kind::NativeInt, nint_id};
    const ValueType byref_i64_v{Kind::ByRef, i64_id};

    // 1. 0x06009b5d EventSource::.ctor(string, EventSourceSettings, string[])
    if (def.token == 0x06009b5du && matches_wrapper_06009b5d(image)) {
        const auto body = image.body(def.token);
        TracingWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        for (std::uint32_t i = 0x02u; i <= 0x15u; ++i) {
            proof.code[i] = 0x00u;
        }
        const auto sym = table.bind_method(caller, 0x06009b34u);
        const auto guid_id = table.method(sym).result;
        ManagedBinding b{};
        b.symbol = sym;
        b.service = tracing_service_tag(TracingService::EventSourceGuidFromName);
        b.parameters = {str_v};
        b.value = {Kind::Value, guid_id};
        proof.bindings.push_back({ManagedOp::Call, 0x16u, 0x06009b34u, std::move(b)});
        return proof;
    }

    // 2 & 3. 0x06009ad6 EtwEventProvider::.ctor & 0x06009aa8 EventPipeEventProvider::.ctor
    if ((def.token == 0x06009ad6u || def.token == 0x06009aa8u) &&
        matches_wrapper_provider_ctor(image, def.token)) {
        const auto body = image.body(def.token);
        TracingWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        // Rewrite IL_0008 newobj 0x0a001da3 -> call 0x0a001da3 (NewProviderWeakRef).
        proof.code[0x08u] = 0x28u;
        const auto sym = table.bind_method(caller, 0x0a001da3u);
        const auto wr_ep_id = table.method(sym).owner;
        const auto ep_id = table.method(sym).parameters.at(0);
        ManagedBinding b{};
        b.symbol = sym;
        b.service = tracing_service_tag(TracingService::NewProviderWeakRef);
        b.parameters = {{Kind::Ref, ep_id}};
        b.value = {Kind::Ref, wr_ep_id};
        proof.bindings.push_back({ManagedOp::Call, 0x08u, 0x0a001da3u, std::move(b)});
        return proof;
    }

    // 4. 0x06009ada EtwEventProvider::Register(Guid, string)
    if (def.token == 0x06009adau && matches_wrapper_06009ada(image) &&
        classify_tracing_service(scope, {def.image, 0x06000177u}) == TracingService::EtwRegister) {
        const auto body = image.body(def.token);
        TracingWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        proof.code[0x16u] = 0x02u;  // ldarg.0 (EtwEventProvider)
        proof.code[0x17u] = 0x03u;  // ldarg.1 (Guid)
        proof.code[0x18u] = 0x04u;  // ldarg.2 (string)
        proof.code[0x19u] = 0x12u;  // ldloca.s 0 (out int64)
        proof.code[0x1au] = 0x00u;
        for (std::uint32_t i = 0x1bu; i <= 0x33u; ++i) {
            proof.code[i] = 0x00u;
        }
        const auto guid_id = method.parameters.at(0);
        // 0x06000177's raw P/Invoke signature contains ELEMENT_TYPE_FNPTR (0x1b),
        // which InstantiationTable intentionally refuses; bind symbol to the
        // verified wrapper MethodId while keeping the raw IL call token 0x06000177.
        ManagedBinding b{};
        b.symbol = caller;
        b.service = tracing_service_tag(TracingService::EtwRegister);
        b.parameters = {{Kind::Ref, method.owner}, {Kind::Value, guid_id}, str_v, byref_i64_v};
        b.value = u32_v;
        b.writes_last_argument = true;
        proof.bindings.push_back({ManagedOp::Call, 0x34u, 0x06000177u, std::move(b)});
        return proof;
    }

    // 5. 0x06009aab EventPipeEventProvider::Register(Guid, string)
    if (def.token == 0x06009aabu && matches_wrapper_06009aab(image) &&
        classify_tracing_service(scope, {def.image, 0x06009a87u}) == TracingService::EventPipeCreateProvider) {
        const auto body = image.body(def.token);
        TracingWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        // IL_000c..000d already leave [this (for stfld), arg.2 (string)] on stack.
        proof.code[0x0eu] = 0x02u;  // ldarg.0 (EventPipeEventProvider)
        proof.code[0x0fu] = 0x03u;  // ldarg.1 (Guid)
        for (std::uint32_t i = 0x10u; i <= 0x1eu; ++i) {
            proof.code[i] = 0x00u;
        }
        const auto guid_id = method.parameters.at(0);
        // 0x06009a87's raw signature contains ELEMENT_TYPE_FNPTR (0x1b); bind
        // symbol to the verified wrapper MethodId while keeping IL token 0x06009a87.
        ManagedBinding b{};
        b.symbol = caller;
        b.service = tracing_service_tag(TracingService::EventPipeCreateProvider);
        b.parameters = {str_v, {Kind::Ref, method.owner}, {Kind::Value, guid_id}};
        b.value = nint_v;
        proof.bindings.push_back({ManagedOp::Call, 0x1fu, 0x06009a87u, std::move(b)});
        return proof;
    }

    // 6. 0x06009b32 EventSource::Initialize(Guid, string, string[])
    if (def.token == 0x06009b32u && matches_wrapper_06009b32(image)) {
        const auto body = image.body(def.token);
        TracingWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);

        const auto es_id = method.owner;
        const auto guid_id = method.parameters.at(0);
        const auto str_arr_id = method.parameters.at(2);
        const auto ep_id = table.bind_type_in(mod, 0x020009a2u);
        const auto override_ep_id = table.bind_type_in(mod, 0x020009adu);
        const auto func_open = table.bind_type_token(caller, 0x02000130u);
        const auto func_es_id = table.construct_unary(func_open, es_id);
        const auto ros_open = table.bind_type_token(caller, 0x020001c0u);
        const auto ros_byte_id = table.construct_unary(ros_open, u8_id);
        const auto ex_id = table.bind_type_in(mod, 0x02000093u);
        const auto cmd_args_id = table.bind_type_in(mod, 0x020009b4u);

        // Replace dead unsafe locals [5] (uint8*) & [6] (uint8& pinned) with int32.
        proof.locals = {
            func_es_id, override_ep_id, override_ep_id, ros_byte_id, ros_byte_id,
            i32_id, i32_id, ex_id, obj_id, bool_id, cmd_args_id
        };

        // IL_0007..0050 -> ldarg.0..3; call 0x060021d1 (ValidateEventSourceInitArgs); 65 x nop
        proof.code[0x07u] = 0x02u;
        proof.code[0x08u] = 0x03u;
        proof.code[0x09u] = 0x04u;
        proof.code[0x0au] = 0x05u;
        proof.code[0x0bu] = 0x28u;
        proof.code[0x0cu] = 0xd1u;
        proof.code[0x0du] = 0x21u;
        proof.code[0x0eu] = 0x00u;
        proof.code[0x0fu] = 0x06u;
        for (std::uint32_t i = 0x10u; i <= 0x50u; ++i) {
            proof.code[i] = 0x00u;
        }
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x060021d1u);
            b.service = tracing_service_tag(TracingService::ValidateEventSourceInitArgs);
            b.parameters = {{Kind::Ref, es_id}, {Kind::Value, guid_id}, str_v, {Kind::Ref, str_arr_id}};
            proof.bindings.push_back({ManagedOp::Call, 0x0bu, 0x060021d1u, std::move(b)});
        }

        // IL_008d..0096 (10 B -> 10 B): loc.1 = null; if (!IsProviderKindEnabled(1)) br IL_00ee
        proof.code[0x8du] = 0x14u;  // ldnull
        proof.code[0x8eu] = 0x0bu;  // stloc.1
        proof.code[0x8fu] = 0x17u;  // ldc.i4.1 (ETW)
        proof.code[0x90u] = 0x28u;  // call 0x06009b95
        proof.code[0x91u] = 0x95u;
        proof.code[0x92u] = 0x9bu;
        proof.code[0x93u] = 0x00u;
        proof.code[0x94u] = 0x06u;
        proof.code[0x95u] = 0x2cu;  // brfalse.s +0x57 (= IL_00ee)
        proof.code[0x96u] = 0x57u;
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06009b95u);
            b.service = tracing_service_tag(TracingService::IsProviderKindEnabled);
            b.parameters = {i32_v};
            b.value = bool_v;
            proof.bindings.push_back({ManagedOp::Call, 0x90u, 0x06009b95u, std::move(b)});
        }

        // IL_00c8..00e6 (inside .try [0xc8,+0x21)): safe ReadOnlySpan<byte> SetInformation
        proof.code[0xc8u] = 0x07u;  // ldloc.1 (OverrideEventProvider)
        proof.code[0xc9u] = 0x18u;  // ldc.i4.2 (EventProviderSetTraits)
        proof.code[0xcau] = 0x11u;  // ldloc.s 4 (ReadOnlySpan<byte>)
        proof.code[0xcbu] = 0x04u;
        for (std::uint32_t i = 0xccu; i <= 0xe0u; ++i) {
            proof.code[i] = 0x00u;
        }
        proof.code[0xe1u] = 0x28u;  // call 0x06009ad5 (EventProviderSetInformationSpan)
        // IL_00e2..00e8 (token d5 9a 00 06, pop, leave.s IL_00ee) stay untouched.
        // IL_00e9..00ec (inside .finally [0xe9,+0x5)): 4 x nop; IL_00ed endfinally untouched.
        for (std::uint32_t i = 0xe9u; i <= 0xecu; ++i) {
            proof.code[i] = 0x00u;
        }
        {
            const auto sym = table.bind_method(caller, 0x06009ad5u);
            const auto info_class_id = table.method(sym).parameters.at(0);
            ManagedBinding b{};
            b.symbol = sym;
            b.service = tracing_service_tag(TracingService::EventProviderSetInformationSpan);
            b.owner = {Kind::Ref, ep_id};
            b.parameters = {{Kind::I32, info_class_id}, {Kind::Value, ros_byte_id}};
            b.value = i32_v;
            proof.bindings.push_back({ManagedOp::Call, 0xe1u, 0x06009ad5u, std::move(b)});
        }

        // IL_00ee..00f7 (10 B -> 10 B): loc.2 = null; if (!IsProviderKindEnabled(2)) br IL_0108
        proof.code[0xeeu] = 0x14u;  // ldnull
        proof.code[0xefu] = 0x0cu;  // stloc.2
        proof.code[0xf0u] = 0x18u;  // ldc.i4.2 (EVENTPIPE)
        proof.code[0xf1u] = 0x28u;  // call 0x06009b96
        proof.code[0xf2u] = 0x96u;
        proof.code[0xf3u] = 0x9bu;
        proof.code[0xf4u] = 0x00u;
        proof.code[0xf5u] = 0x06u;
        proof.code[0xf6u] = 0x2cu;  // brfalse.s +0x10 (= IL_0108)
        proof.code[0xf7u] = 0x10u;
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06009b96u);
            b.service = tracing_service_tag(TracingService::IsProviderKindEnabled);
            b.parameters = {i32_v};
            b.value = bool_v;
            proof.bindings.push_back({ManagedOp::Call, 0xf1u, 0x06009b96u, std::move(b)});
        }

        // IL_0134..0155 (inside catch Exception): pass (this, ex) directly to
        // ReportOutOfBandMessage, eliminating Exception::get_Message & String::Concat(4) SR drag-in
        // while keeping IL_0122..0133 (m_constructionException = ex) 100% authentic.
        proof.code[0x134u] = 0x02u;  // ldarg.0 (EventSource)
        proof.code[0x135u] = 0x11u;  // ldloc.s 7 (Exception)
        proof.code[0x136u] = 0x07u;
        for (std::uint32_t i = 0x137u; i <= 0x150u; ++i) {
            proof.code[i] = 0x00u;
        }
        // IL_0151..0157 (call 0x06009b55, leave.s IL_0158) stay untouched.
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06009b55u);
            b.service = tracing_service_tag(TracingService::ReportOutOfBandMessage);
            b.owner = {Kind::Ref, es_id};
            b.parameters = {{Kind::Ref, ex_id}};
            proof.bindings.push_back({ManagedOp::Call, 0x151u, 0x06009b55u, std::move(b)});
        }

        return proof;
    }

    return std::nullopt;
}

bool valid_tracing_service_site(const InstantiationTable& table, MethodId caller,
                                const ir::ManagedSite& site) {
    const auto service = tracing_service_from_tag(site.binding.service);
    if (service == TracingService::None) {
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
    if (!authenticated_corelib(scope, sink.image) ||
        table.type(caller_info.owner).open_definition ||
        table.type(sink_info.owner).open_definition) {
        return false;
    }
    const bool self_bound_fnptr_wrapper =
        (service == TracingService::EtwRegister && source.image == sink.image &&
         source.token == 0x06009adau && sink.token == 0x06009adau &&
         classify_tracing_service(scope, {source.image, 0x06000177u}) == TracingService::EtwRegister) ||
        (service == TracingService::EventPipeCreateProvider && source.image == sink.image &&
         source.token == 0x06009aabu && sink.token == 0x06009aabu &&
         classify_tracing_service(scope, {source.image, 0x06009a87u}) == TracingService::EventPipeCreateProvider);
    if (!self_bound_fnptr_wrapper &&
        classify_tracing_service_at(scope, source, sink) != service) {
        return false;
    }
    const auto& desc = describe_tracing_service(service);
    if (desc.default_authorized) {
        return false;
    }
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
    const auto is_str = [&](ValueType v) {
        return v.kind == Kind::Ref && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x0eu;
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
    const auto is_u32 = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x09u;
    };
    const auto is_i64 = [&](ValueType v) {
        return v.kind == Kind::I64 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x0au;
    };
    const auto is_byref_bool = [&](ValueType v) {
        return v.kind == Kind::ByRef && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x02u;
    };
    const auto is_byref_i64 = [&](ValueType v) {
        return v.kind == Kind::ByRef && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x0au;
    };
    const auto is_void_v = [](ValueType v) {
        return v == ValueType{};
    };
    const auto is_core_def_ref = [&](ValueType v, std::uint32_t expected_td) {
        if (v.kind != Kind::Ref || !v.type || v.readonly_byref || !is_reference_type(table, v.type)) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == Definition{sink.image, expected_td};
    };
    const auto is_core_def_value = [&](ValueType v, std::uint32_t expected_td) {
        if (v.kind != Kind::Value || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == Definition{sink.image, expected_td};
    };
    const auto is_core_enum_i32 = [&](ValueType v, std::uint32_t expected_td) {
        if (v.kind != Kind::I32 || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == Definition{sink.image, expected_td};
    };
    const auto is_szarray_of_elem = [&](ValueType v, std::uint8_t elem) {
        if (v.kind != Kind::Ref || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0x1du && t.arguments.size() == 1u &&
               table.type(t.arguments.front()).element == elem;
    };
    const auto is_ros_byte = [&](ValueType v) {
        if (v.kind != Kind::Value || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.size() == 1u &&
               t.definition == Definition{sink.image, 0x020001c0u} &&
               table.type(t.arguments.front()).element == 0x05u;
    };

    // 1. Public-callable EventSource services (0x80000214u..0x80000216u).
    if (!desc.caller_restricted) {
        // Explicit non-virtual assertion (#705 #3): EventSource::IsEnabled /
        // WriteEvent / ArrayPoolEventSource::Buffer* are all non-virtual.
        const auto& sink_img = scope.image(sink.image);
        const auto meta = sink_img.method(sink.token);
        if ((meta.flags & 0x0040u) != 0u || !sink_info.arguments.empty() ||
            !table.type(sink_info.owner).arguments.empty()) {
            return false;
        }
        if (site.op != ManagedOp::Call && site.op != ManagedOp::CallVirt) {
            return false;
        }
        const bool family_access = (meta.flags & 7u) == 4u;
        const bool owner_ok = b.owner.kind == Kind::Ref && b.owner.type && !b.owner.readonly_byref &&
                              (family_access ? derives_from(table, b.owner.type, sink_info.owner)
                                             : (b.owner.type == sink_info.owner &&
                                                is_reference_type(table, b.owner.type)));
        if (!clean_tracing_binding(table, b, site.op, service, true) ||
            site.count != 1u + b.parameters.size() ||
            !owner_ok ||
            !valid_tracing_roots(table, site, true)) {
            return false;
        }
        const auto expected_code = site.op == ManagedOp::CallVirt ? il::Code::Callvirt : il::Code::Call;
        if (!matches_public_call_at(table, caller, site.il_offset, sink, expected_code)) {
            return false;
        }
        if (service == TracingService::EventSourceIsEnabled) {
            return b.parameters.empty() && is_bool(b.value);
        }
        if (service == TracingService::WriteEventString) {
            return b.parameters.size() == 2u && is_i32(b.parameters[0]) &&
                   is_str(b.parameters[1]) && is_void_v(b.value);
        }
        // WriteEventScalars: verify exact parameter kinds match sink_info.parameters.
        if (!is_void_v(b.value) || b.parameters.size() != sink_info.parameters.size() ||
            b.parameters.empty() || b.parameters.size() > 5u) {
            return false;
        }
        for (std::size_t i = 0; i < b.parameters.size(); ++i) {
            const auto p = b.parameters[i];
            const auto expected_t = sink_info.parameters[i];
            if (p.readonly_byref || p.type != expected_t) {
                return false;
            }
            const auto elem = table.type(expected_t).element;
            if (elem == 0x08u || elem == 0u) {
                if (p.kind != Kind::I32) {
                    return false;
                }
            } else if (elem == 0x0au) {
                if (p.kind != Kind::I64) {
                    return false;
                }
            } else {
                return false;
            }
        }
        return true;
    }

    // 2. All 19 caller-restricted CoreLib services (0x80000201u..0x80000213u).
    if (source.image != sink.image || !caller_info.arguments.empty() ||
        !sink_info.arguments.empty() || site.op != ManagedOp::Call) {
        return false;
    }
    const std::uint32_t lookup_target =
        self_bound_fnptr_wrapper
            ? (service == TracingService::EtwRegister ? 0x06000177u : 0x06009a87u)
            : sink.token;
    std::uint32_t expected_offset = UINT32_MAX;
    if (!permitted_caller_offset(service, source.token, lookup_target, &expected_offset) ||
        site.il_offset != expected_offset) {
        return false;
    }
    const auto& image = scope.image(source.image);

    // Verify exact wrapper bytes for wrapper-projected sites, or direct raw IL
    // call instruction for non-projected sites.
    if (desc.wrapper_projected) {
        bool wrapper_ok = false;
        if (source.token == 0x06009b5du) {
            wrapper_ok = matches_wrapper_06009b5d(image);
        } else if (source.token == 0x06009ad6u || source.token == 0x06009aa8u) {
            wrapper_ok = matches_wrapper_provider_ctor(image, source.token);
        } else if (source.token == 0x06009adau) {
            wrapper_ok = matches_wrapper_06009ada(image);
        } else if (source.token == 0x06009aabu) {
            wrapper_ok = matches_wrapper_06009aab(image);
        } else if (source.token == 0x06009b32u) {
            wrapper_ok = matches_wrapper_06009b32(image);
        }
        if (!wrapper_ok) {
            return false;
        }
    } else {
        if (!matches_direct_call_at(image, source.token, site.il_offset, sink.token, il::Code::Call)) {
            return false;
        }
    }

    const bool instance_service =
        service == TracingService::InitializeProviderMetadata ||
        service == TracingService::EventProviderSetInformationSpan ||
        service == TracingService::ReportOutOfBandMessage ||
        service == TracingService::DoEventCommand ||
        service == TracingService::EventSourceSendManifest;

    if (!clean_tracing_binding(table, b, site.op, service, instance_service)) {
        return false;
    }
    const std::uint32_t expected_count =
        static_cast<std::uint32_t>(b.parameters.size()) + (instance_service ? 1u : 0u);
    if (site.count != expected_count || !valid_tracing_roots(table, site, instance_service)) {
        return false;
    }
    if (service != TracingService::NewProviderWeakRef &&
        !table.type(sink_info.owner).arguments.empty()) {
        return false;
    }

    switch (service) {
    case TracingService::TryGetTracingSwitch:
        return b.parameters.size() == 2u && is_str(b.parameters[0]) &&
               is_byref_bool(b.parameters[1]) && is_bool(b.value);
    case TracingService::ValidateEventSourceSettings:
        return b.parameters.size() == 1u &&
               is_core_enum_i32(b.parameters[0], 0x020009b1u) &&
               is_core_enum_i32(b.value, 0x020009b1u);
    case TracingService::EventSourceGuidFromName:
        return b.parameters.size() == 1u && is_str(b.parameters[0]) &&
               is_core_def_value(b.value, 0x02000155u);
    case TracingService::ValidateEventSourceInitArgs:
        return b.parameters.size() == 4u &&
               is_core_def_ref(b.parameters[0], 0x020009aau) &&
               is_core_def_value(b.parameters[1], 0x02000155u) &&
               is_str(b.parameters[2]) &&
               is_szarray_of_elem(b.parameters[3], 0x0eu) &&
               is_void_v(b.value);
    case TracingService::InitializeProviderMetadata:
        return is_core_def_ref(b.owner, 0x020009aau) && b.parameters.empty() && is_void_v(b.value);
    case TracingService::IsProviderKindEnabled:
        return b.parameters.size() == 1u && is_i32(b.parameters[0]) && is_bool(b.value);
    case TracingService::IsWindows8OrAbove:
        return b.parameters.empty() && is_bool(b.value);
    case TracingService::NewProviderWeakRef: {
        if (b.parameters.size() != 1u || !is_core_def_ref(b.parameters[0], 0x020009a2u) ||
            b.value.kind != Kind::Ref || !b.value.type || b.value.readonly_byref) {
            return false;
        }
        return b.value.type == sink_info.owner && is_weak_reference_generic(table, b.value.type) &&
               table.type(b.value.type).arguments.front() == b.parameters[0].type;
    }
    case TracingService::EtwRegister:
        return b.parameters.size() == 4u &&
               is_core_def_ref(b.parameters[0], 0x020009a5u) &&
               is_core_def_value(b.parameters[1], 0x02000155u) &&
               is_str(b.parameters[2]) &&
               is_byref_i64(b.parameters[3]) &&
               is_u32(b.value);
    case TracingService::FormatTracingError:
        return b.parameters.size() == 1u && is_i32(b.parameters[0]) && is_str(b.value);
    case TracingService::EtwUnregister:
        return b.parameters.size() == 1u && is_i64(b.parameters[0]) && is_u32(b.value);
    case TracingService::EventProviderSetInformationSpan:
        return is_core_def_ref(b.owner, 0x020009a2u) && b.parameters.size() == 2u &&
               is_core_enum_i32(b.parameters[0], 0x02000036u) &&
               is_ros_byte(b.parameters[1]) && is_i32(b.value);
    case TracingService::EventPipeCreateProvider:
        return b.parameters.size() == 3u && is_str(b.parameters[0]) &&
               is_core_def_ref(b.parameters[1], 0x0200099cu) &&
               is_core_def_value(b.parameters[2], 0x02000155u) &&
               is_nint(b.value);
    case TracingService::EventPipeDeleteProvider:
        return b.parameters.size() == 1u && is_nint(b.parameters[0]) && is_void_v(b.value);
    case TracingService::RegisterEventSource:
        return b.parameters.size() == 1u &&
               is_core_def_ref(b.parameters[0], 0x020009aau) && is_void_v(b.value);
    case TracingService::ReportOutOfBandMessage:
        return is_core_def_ref(b.owner, 0x020009aau) && b.parameters.size() == 1u &&
               is_core_def_ref(b.parameters[0], 0x02000093u) && is_void_v(b.value);
    case TracingService::GetEventListenersLock:
        return b.parameters.empty() && is_obj(b.value);
    case TracingService::DoEventCommand:
        return is_core_def_ref(b.owner, 0x020009aau) && b.parameters.size() == 1u &&
               is_core_def_ref(b.parameters[0], 0x020009b4u) && is_void_v(b.value);
    case TracingService::EventSourceSendManifest:
        return is_core_def_ref(b.owner, 0x020009aau) && b.parameters.size() == 1u &&
               is_szarray_of_elem(b.parameters[0], 0x05u) && is_void_v(b.value);
    case TracingService::EnterEventListenersLock:
        return b.parameters.size() == 2u && is_obj(b.parameters[0]) &&
               is_byref_bool(b.parameters[1]) && is_void_v(b.value);
    case TracingService::ExitEventListenersLock:
        return b.parameters.size() == 1u && is_obj(b.parameters[0]) && is_void_v(b.value);
    default:
        return false;
    }
}

bool is_tracing_finalizable_base(const BindingScope& scope, Definition type) {
    if (!authenticated_corelib(scope, type.image)) {
        return false;
    }
    const auto& image = scope.image(type.image);
    if (!valid_type_token(image, type.token)) {
        return false;
    }
    return classify_lifetime_boundary(scope, type) == LifetimeBoundary::PlatformEventTracing;
}

TracingLayouts verify_tracing_layouts(InstantiationTable& table, LayoutTable& layouts) {
    if (!layouts.belongs_to(table)) {
        throw Failure{Error::BadArgument, "LayoutTable belongs to another InstantiationTable"};
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !authenticated_corelib(scope, *core)) {
        throw Failure{Error::Unsupported, "Tracing layouts require authenticated CoreLib 10.0.14"};
    }
    const auto mod = table.module_type(*core);
    TracingLayouts out{};

    out.event_source = table.bind_type_in(mod, 0x020009aau);
    const auto es_layout = layouts.finalizable_object_data(out.event_source);
    if (!es_layout.finalizer ||
        table.method(es_layout.finalizer).definition.token != 0x06009b2eu) {
        throw Failure{Error::Unsupported, "Unexpected EventSource finalizer layout", 0x020009aau};
    }
    out.event_source_finalizer = es_layout.finalizer;

    out.array_pool_event_source = table.bind_type_in(mod, 0x02000313u);
    const auto apes_layout = layouts.finalizable_object_data(out.array_pool_event_source);
    if (!apes_layout.finalizer ||
        table.method(apes_layout.finalizer).definition.token != 0x06009b2eu) {
        throw Failure{Error::Unsupported, "Unexpected ArrayPoolEventSource finalizer layout", 0x02000313u};
    }

    out.event_provider = table.bind_type_in(mod, 0x020009a2u);
    const auto ep_layout = layouts.finalizable_object_data(out.event_provider);
    if (!ep_layout.finalizer ||
        table.method(ep_layout.finalizer).definition.token != 0x06009ac9u) {
        throw Failure{Error::Unsupported, "Unexpected EventProvider finalizer layout", 0x020009a2u};
    }
    out.event_provider_finalizer = ep_layout.finalizer;

    out.override_event_provider = table.bind_type_in(mod, 0x020009adu);
    const auto oep_layout = layouts.finalizable_object_data(out.override_event_provider);
    if (!oep_layout.finalizer ||
        table.method(oep_layout.finalizer).definition.token != 0x06009ac9u) {
        throw Failure{Error::Unsupported, "Unexpected OverrideEventProvider finalizer layout", 0x020009adu};
    }

    out.etw_event_provider = table.bind_type_in(mod, 0x020009a5u);
    (void)layouts.object_data(out.etw_event_provider);

    out.eventpipe_event_provider = table.bind_type_in(mod, 0x0200099cu);
    (void)layouts.object_data(out.eventpipe_event_provider);

    out.event_provider_impl = table.bind_type_in(mod, 0x020009a9u);
    (void)layouts.object_data(out.event_provider_impl);

    const auto wr1_open = table.bind_type_token(out.event_provider_finalizer, 0x0200021eu);
    out.weak_ref_event_provider = table.construct_unary(wr1_open, out.event_provider);
    const auto wr_layout = layouts.finalizable_object_data(out.weak_ref_event_provider);
    if (!wr_layout.finalizer ||
        !is_weak_reference_generic(table, out.weak_ref_event_provider) ||
        table.method(wr_layout.finalizer).definition.token != 0x06002b2bu) {
        throw Failure{Error::Unsupported, "Unexpected WeakReference<EventProvider> layout", 0x0200021eu};
    }
    out.weak_ref_event_provider_finalizer = wr_layout.finalizer;

    out.guid_type = table.bind_type_in(mod, 0x02000155u);
    const auto& guid_storage = layouts.storage(out.guid_type);
    if (!table.is_value_type(out.guid_type) || guid_storage.size_bytes() != 16u ||
        !guid_storage.reference_offsets().empty()) {
        throw Failure{Error::Unsupported, "Unexpected System.Guid layout", 0x02000155u};
    }
    out.guid_size = guid_storage.size_bytes();
    return out;
}

std::array<std::uint8_t, 16> event_source_guid_from_name(const char16_t* chars,
                                                         std::size_t length) noexcept {
    Sha1State sha;
    sha.update(event_source_namespace_bytes, sizeof(event_source_namespace_bytes));
    for (std::size_t i = 0; i < length; ++i) {
        const auto upper = invariant_upper(chars[i]);
        sha.update_byte(static_cast<std::uint8_t>((upper >> 8) & 0xffu));
        sha.update_byte(static_cast<std::uint8_t>(upper & 0xffu));
    }
    std::uint8_t digest[20]{};
    sha.finish(digest);
    // CoreLib EventSource::GenerateGuidFromName (0x06009b34) sets version-5
    // nibble on digest[7] only and copies digest[0..15] directly into Guid.
    digest[7] = static_cast<std::uint8_t>((digest[7] & 0x0fu) | 0x50u);
    std::array<std::uint8_t, 16> guid{};
    std::memcpy(guid.data(), digest, 16u);
    return guid;
}

bool build_provider_metadata(const char16_t* name, std::size_t name_len,
                             std::vector<std::uint8_t>& out, std::size_t max_bytes) {
    out.clear();
    const std::size_t cap = std::min<std::size_t>(max_bytes, 65535u);
    if (cap < 3u || (name_len != 0u && name == nullptr)) {
        return false;
    }
    out.reserve(std::min<std::size_t>(cap, name_len + 3u));
    out.push_back(0u);
    out.push_back(0u);

    for (std::size_t i = 0; i < name_len; ++i) {
        const std::uint32_t c = name[i];
        std::uint32_t cp = c;
        if (c >= 0xd800u && c <= 0xdbffu) {
            if (i + 1u >= name_len) {
                out.clear();
                return false;
            }
            const std::uint32_t low = name[i + 1u];
            if (low < 0xdc00u || low > 0xdfffu) {
                out.clear();
                return false;
            }
            cp = 0x10000u + (((c - 0xd800u) << 10) | (low - 0xdc00u));
            ++i;
        } else if (c >= 0xdc00u && c <= 0xdfffu) {
            out.clear();
            return false;
        }
        if (cp < 0x80u) {
            if (out.size() + 2u > cap) {
                out.clear();
                return false;
            }
            out.push_back(static_cast<std::uint8_t>(cp));
        } else if (cp < 0x800u) {
            if (out.size() + 3u > cap) {
                out.clear();
                return false;
            }
            out.push_back(static_cast<std::uint8_t>(0xc0u | (cp >> 6)));
            out.push_back(static_cast<std::uint8_t>(0x80u | (cp & 0x3fu)));
        } else if (cp < 0x10000u) {
            if (out.size() + 4u > cap) {
                out.clear();
                return false;
            }
            out.push_back(static_cast<std::uint8_t>(0xe0u | (cp >> 12)));
            out.push_back(static_cast<std::uint8_t>(0x80u | ((cp >> 6) & 0x3fu)));
            out.push_back(static_cast<std::uint8_t>(0x80u | (cp & 0x3fu)));
        } else {
            if (out.size() + 5u > cap) {
                out.clear();
                return false;
            }
            out.push_back(static_cast<std::uint8_t>(0xf0u | (cp >> 18)));
            out.push_back(static_cast<std::uint8_t>(0x80u | ((cp >> 12) & 0x3fu)));
            out.push_back(static_cast<std::uint8_t>(0x80u | ((cp >> 6) & 0x3fu)));
            out.push_back(static_cast<std::uint8_t>(0x80u | (cp & 0x3fu)));
        }
    }

    if (out.size() + 1u > cap) {
        out.clear();
        return false;
    }
    out.push_back(0u);  // NUL terminator
    const auto total = static_cast<std::uint16_t>(out.size());
    out[0] = static_cast<std::uint8_t>(total & 0xffu);
    out[1] = static_cast<std::uint8_t>((total >> 8) & 0xffu);
    return true;
}

std::uint32_t array_pool_implicit_event_id(std::uint32_t method_token) noexcept {
    switch (method_token) {
    case 0x060039e0u: return 1u;  // BufferRented
    case 0x060039e1u: return 2u;  // BufferAllocated
    case 0x060039e5u: return 6u;  // BufferDropped
    default: return 0u;
    }
}

std::uint8_t array_pool_implicit_level(std::uint32_t method_token) noexcept {
    switch (method_token) {
    case 0x060039e0u: return 5u;  // Verbose
    case 0x060039e1u: return 4u;  // Informational
    case 0x060039e5u: return 4u;  // Informational
    default: return 0u;
    }
}

}  // namespace novaclr::bcl::net10
