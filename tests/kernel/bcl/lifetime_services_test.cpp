#include "bcl/net10/lifetime_services.h"

#include "il/decode.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "types/layout_table.h"

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ManagedSite;
using ir::Root;
using ir::ValueType;
using loader::FrameworkInput;
using loader::FrameworkRole;
using metadata::CliImage;
using types::BindingScope;
using types::Definition;
using types::InstantiationTable;
using types::LayoutTable;
using types::MethodId;
using types::TypeId;
using Id = std::uint32_t;

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void reject(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected lifetime service rejection");
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    check(size > 0 && size <= UINT32_MAX, "Invalid fixture size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(input.good(), "Incomplete fixture read");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

Id find_method(const CliImage& image, Id owner_token, std::string_view name) {
    const auto& tables = image.tables();
    const Id first = tables.column(owner_token, 5);
    const Id end = (owner_token & 0x00ffffffu) == tables.rows(2)
        ? tables.rows(6) + 1 : tables.column(owner_token + 1, 5);
    for (Id row = first; row < end; ++row) {
        const Id token = 0x06000000u | row;
        if (tables.string(tables.column(token, 3)) == name) {
            return token;
        }
    }
    throw std::runtime_error("Missing expected method");
}

// Minimal synthetic PE32+ declaring spoofed System.GC, System.Runtime.DependentHandle,
// System.Runtime.InteropServices.GCHandle, and System.Diagnostics.Tracing.EventSource
// to verify non-CoreLib assemblies are never classified as authenticated services.
std::vector<std::uint8_t> build_spoof_pe() {
    std::vector<std::uint8_t> str{0};
    std::vector<std::uint8_t> blb{0};
    const auto add_str = [&](std::string_view text) {
        if (text.empty()) return Id{0};
        const auto pos = static_cast<Id>(str.size());
        str.insert(str.end(), text.begin(), text.end());
        str.push_back(0);
        return pos;
    };
    const auto add_blob = [&](std::initializer_list<std::uint8_t> data) {
        const auto pos = static_cast<Id>(blb.size());
        blb.push_back(static_cast<std::uint8_t>(data.size()));
        blb.insert(blb.end(), data.begin(), data.end());
        return pos;
    };
    const auto put = [](std::vector<std::uint8_t>& out, std::uint64_t v, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    const auto pad4 = [](std::vector<std::uint8_t>& out) {
        while (out.size() % 4) out.push_back(0);
    };

    const Id s_mod = add_str("Spoof.dll");
    const Id s_asm = add_str("Spoof");
    const Id s_mod_type = add_str("<Module>");
    const Id s_sys = add_str("System");
    const Id s_sys_rt = add_str("System.Runtime");
    const Id s_sys_interop = add_str("System.Runtime.InteropServices");
    const Id s_sys_trace = add_str("System.Diagnostics.Tracing");
    const Id s_gc = add_str("GC");
    const Id s_dh = add_str("DependentHandle");
    const Id s_gch = add_str("GCHandle");
    const Id s_es = add_str("EventSource");
    const Id s_suppress = add_str("SuppressFinalizeInternal");
    const Id s_dalloc = add_str("InternalAlloc");
    const Id s_gget = add_str("InternalGet");

    const Id b_suppress = add_blob({0x00, 0x01, 0x01, 0x1c});
    const Id b_dalloc = add_blob({0x00, 0x02, 0x18, 0x1c, 0x1c});
    const Id b_gget = add_blob({0x00, 0x01, 0x1c, 0x18});

    std::vector<std::uint8_t> tbl;
    const std::uint64_t valid = (1ull << 0) | (1ull << 2) | (1ull << 6) | (1ull << 32);
    put(tbl, 0, 4);
    put(tbl, 0x01000002u, 4);
    put(tbl, valid, 8);
    put(tbl, valid, 8);
    put(tbl, 1, 4);  // Module
    put(tbl, 5, 4);  // TypeDef
    put(tbl, 3, 4);  // MethodDef
    put(tbl, 1, 4);  // Assembly

    // Module
    put(tbl, 0, 2); put(tbl, s_mod, 2); put(tbl, 1, 2); put(tbl, 0, 2); put(tbl, 0, 2);
    // TypeDefs: <Module>, System.GC, System.Runtime.DependentHandle, GCHandle, EventSource
    put(tbl, 0, 4); put(tbl, s_mod_type, 2); put(tbl, 0, 2); put(tbl, 0, 2); put(tbl, 1, 2); put(tbl, 1, 2);
    put(tbl, 1, 4); put(tbl, s_gc, 2); put(tbl, s_sys, 2); put(tbl, 0, 2); put(tbl, 1, 2); put(tbl, 1, 2);
    put(tbl, 1, 4); put(tbl, s_dh, 2); put(tbl, s_sys_rt, 2); put(tbl, 0, 2); put(tbl, 1, 2); put(tbl, 2, 2);
    put(tbl, 1, 4); put(tbl, s_gch, 2); put(tbl, s_sys_interop, 2); put(tbl, 0, 2); put(tbl, 1, 2); put(tbl, 3, 2);
    put(tbl, 1, 4); put(tbl, s_es, 2); put(tbl, s_sys_trace, 2); put(tbl, 0, 2); put(tbl, 1, 2); put(tbl, 4, 2);
    // MethodDefs matching CoreLib flags/impl/signatures/IL exactly
    put(tbl, 0, 4); put(tbl, 0x1000u, 2); put(tbl, 0x0091u, 2); put(tbl, s_suppress, 2); put(tbl, b_suppress, 2); put(tbl, 1, 2);
    put(tbl, 0, 4); put(tbl, 0x1000u, 2); put(tbl, 0x0091u, 2); put(tbl, s_dalloc, 2); put(tbl, b_dalloc, 2); put(tbl, 1, 2);
    put(tbl, 0x2048u, 4); put(tbl, 0x0000u, 2); put(tbl, 0x0093u, 2); put(tbl, s_gget, 2); put(tbl, b_gget, 2); put(tbl, 1, 2);
    // Assembly
    put(tbl, 0x8004u, 4); put(tbl, 1, 2); put(tbl, 0, 2); put(tbl, 0, 2); put(tbl, 0, 2);
    put(tbl, 0, 4); put(tbl, 0, 2); put(tbl, s_asm, 2); put(tbl, 0, 2);
    pad4(tbl);
    pad4(str);
    pad4(blb);

    std::vector<std::uint8_t> meta;
    put(meta, 0x424a5342u, 4);
    put(meta, 1, 2); put(meta, 1, 2); put(meta, 0, 4); put(meta, 12, 4);
    const char ver[12] = "v4.0.30319\0";
    meta.insert(meta.end(), ver, ver + 12);
    put(meta, 0, 2); put(meta, 5, 2);
    const auto add_hdr = [&](const char* name) {
        const auto pos = static_cast<Id>(meta.size());
        put(meta, 0, 8);
        while (*name) meta.push_back(static_cast<std::uint8_t>(*name++));
        meta.push_back(0);
        pad4(meta);
        return pos;
    };
    const Id h0 = add_hdr("#~");
    const Id h1 = add_hdr("#Strings");
    const Id h2 = add_hdr("#Blob");
    const Id h3 = add_hdr("#GUID");
    const Id h4 = add_hdr("#US");
    const auto patch32 = [](std::vector<std::uint8_t>& buf, std::size_t at, Id v) {
        for (std::size_t i = 0; i < 4; ++i) buf.at(at + i) = static_cast<std::uint8_t>(v >> (8 * i));
    };
    const auto emit = [&](Id h, const std::vector<std::uint8_t>& data) {
        const auto start = static_cast<Id>(meta.size());
        meta.insert(meta.end(), data.begin(), data.end());
        pad4(meta);
        patch32(meta, h, start);
        patch32(meta, h + 4, static_cast<Id>(meta.size()) - start);
    };
    emit(h0, tbl);
    emit(h1, str);
    emit(h2, blb);
    // Even reusing the CoreLib MVID bytes in a non-framework image must never authenticate.
    emit(h3, {0x16, 0x76, 0xf8, 0x47, 0x44, 0xcc, 0xdb, 0x40,
              0x91, 0xdb, 0xa3, 0x91, 0x40, 0x06, 0x00, 0x03});
    emit(h4, {0, 0, 0, 0});

    const Id text_unaligned = 80u + static_cast<Id>(meta.size());
    const Id text_raw = (text_unaligned + 0x1ffu) & ~0x1ffu;
    const Id image_size = 0x2000u + ((text_raw + 0x1fffu) & ~0x1fffu);
    std::vector<std::uint8_t> pe(0x200u + text_raw, 0);
    const auto w16 = [&](std::size_t at, std::uint16_t v) {
        pe[at] = static_cast<std::uint8_t>(v);
        pe[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    const auto w32 = [&](std::size_t at, Id v) { patch32(pe, at, v); };
    w16(0, 0x5a4du);
    w32(60, 0x80u);
    w32(0x80, 0x00004550u);
    w16(0x84, 0x8664u);
    w16(0x86, 1u);
    w16(0x94, 240u);
    w16(0x96, 0x2002u);
    w16(0x98, 0x20bu);
    w32(0x98 + 32, 0x2000u);
    w32(0x98 + 36, 0x200u);
    w32(0x98 + 56, image_size);
    w32(0x98 + 60, 0x200u);
    w32(0x98 + 108, 16u);
    w32(0x98 + 112 + 14 * 8, 0x2000u);
    w32(0x98 + 112 + 14 * 8 + 4, 72u);
    std::memcpy(&pe[0x188], ".text", 5);
    w32(0x188 + 8, text_unaligned);
    w32(0x188 + 12, 0x2000u);
    w32(0x188 + 16, text_raw);
    w32(0x188 + 20, 0x200u);
    w32(0x188 + 36, 0x60000020u);
    w32(0x200, 72u);
    w16(0x204, 2u);
    w16(0x206, 5u);
    w32(0x208, 0x2050u);
    w32(0x20c, static_cast<Id>(meta.size()));
    w32(0x210, 1u);
    // Tiny IL body matching GCHandle::InternalGet (`ldarg.0; ldind.ref; ret`)
    pe[0x248] = 0x0eu;  // tiny header: length 3 << 2 | 2 = 0x0e
    pe[0x249] = 0x02u;
    pe[0x24a] = 0x50u;
    pe[0x24b] = 0x2au;
    std::memcpy(&pe[0x250], meta.data(), meta.size());
    return pe;
}

void verify_tags() {
    check(lifetime_service_tag(LifetimeService::None) == 0u &&
          !is_lifetime_service_tag(0u) &&
          lifetime_service_from_tag(0u) == LifetimeService::None,
          "None tag invariant broken");
    // Legacy synthetic LifetimeOp tags (0x80000001..0x80000003) remain disjoint.
    for (Id legacy : {0x80000000u, 0x80000001u, 0x80000002u, 0x80000003u, 0x80000100u,
                      0x8000011cu, 0x800001ffu, 0x80000201u, 0x00000001u, 0x7fffffffu}) {
        check(!is_lifetime_service_tag(legacy) &&
              lifetime_service_from_tag(legacy) == LifetimeService::None,
              "Disjoint/invalid tag decoded as LifetimeService");
    }
    const auto max_val = static_cast<Id>(LifetimeService::ExperimentComRefusal);
    for (Id i = 1u; i <= max_val; ++i) {
        const auto svc = static_cast<LifetimeService>(i);
        const auto tag = lifetime_service_tag(svc);
        check((tag & lifetime_service_flag) != 0u &&
              (tag & ~0xffu) == lifetime_service_tag_base &&
              is_lifetime_service_tag(tag) &&
              lifetime_service_from_tag(tag) == svc,
              "LifetimeService tag round-trip mismatch");
    }
    check(lifetime_service_tag(static_cast<LifetimeService>(max_val + 1u)) == 0u,
          "Out-of-range LifetimeService encoded non-zero tag");
}

void verify_classifications(const BindingScope& scope) {
    const Id core = scope.core_library().value();
    const struct { Id token; LifetimeService expected; } known[] = {
        {0x06008146u, LifetimeService::HasFinalizer},
        {0x060005e7u, LifetimeService::SuppressFinalize},
        {0x060005e9u, LifetimeService::ReRegisterForFinalize},
        {0x060005e5u, LifetimeService::WaitForPendingFinalizers},
        {0x060005e3u, LifetimeService::GetNextFinalizableObject},
        {0x06004d1bu, LifetimeService::DependentAlloc},
        {0x06004d1du, LifetimeService::DependentAllocWithGcTransition},
        {0x06004d1eu, LifetimeService::DependentGetTarget},
        {0x06004d1fu, LifetimeService::DependentGetDependent},
        {0x06004d20u, LifetimeService::DependentGetTargetAndDependent},
        {0x06004d21u, LifetimeService::DependentSetDependent},
        {0x06004d22u, LifetimeService::DependentSetTargetToNull},
        {0x06004d23u, LifetimeService::DependentFree},
        {0x06004d25u, LifetimeService::DependentFreeWithGcTransition},
        {0x06007aa3u, LifetimeService::GcHandleAlloc},
        {0x06007aa5u, LifetimeService::GcHandleAllocWithGcTransition},
        {0x06007aa7u, LifetimeService::GcHandleFree},
        {0x06007aa9u, LifetimeService::GcHandleFreeWithGcTransition},
        {0x06007aaau, LifetimeService::GcHandleGet},
        {0x06007ac2u, LifetimeService::GcHandleCheckUninitialized},
        {0x06007aabu, LifetimeService::GcHandleSet},
        {0x06007aacu, LifetimeService::GcHandleCompareExchange},
    };
    for (const auto& entry : known) {
        check(classify_lifetime_service(scope, {core, entry.token}) == entry.expected,
              "CoreLib lifetime primitive classification mismatch");
    }

    // Contextual/experiment methods must never classify as standalone lifetime primitives.
    for (Id non_standalone : {0x06008361u, 0x06008106u, 0x06001f55u, 0x06000382u,
                              0x06000376u, 0x06000377u, 0x06000378u, 0x0600037au,
                              0x0600037bu, 0x0600037cu}) {
        check(classify_lifetime_service(scope, {core, non_standalone}) == LifetimeService::None,
              "Contextual or experiment method leaked into standalone classification");
    }

    // Exhaustive CoreLib scan: exact 22 primitives, zero unintended false positives.
    const auto total_methods = scope.image(core).tables().rows(6);
    Id matched = 0;
    for (Id row = 1; row <= total_methods; ++row) {
        if (classify_lifetime_service(scope, {core, 0x06000000u | row}) != LifetimeService::None) {
            ++matched;
        }
    }
    check(matched == sizeof(known) / sizeof(known[0]), "Unexpected CoreLib lifetime service count");

    // Bad tokens and non-CoreLib images always return None.
    check(classify_lifetime_service(scope, {core, 0x02000001u}) == LifetimeService::None &&
          classify_lifetime_service(scope, {core, 0x06000000u}) == LifetimeService::None &&
          classify_lifetime_service(scope, {core, 0x06ffffffu}) == LifetimeService::None &&
          classify_lifetime_service(scope, {0, 0x06000001u}) == LifetimeService::None,
          "Invalid token or non-CoreLib image classified");
}

void verify_descriptors() {
    const auto max_val = static_cast<Id>(LifetimeService::ExperimentComRefusal);
    for (Id i = 0; i <= max_val; ++i) {
        const auto service = static_cast<LifetimeService>(i);
        const auto& desc = describe_lifetime_service(service);
        check(desc.service == service && !desc.default_authorized,
              "Descriptor identity or default_authorized invariant broken");
        const bool expected_raw_deref =
            service == LifetimeService::DependentGetTarget ||
            service == LifetimeService::GcHandleGet ||
            service == LifetimeService::GcHandleCheckUninitialized;
        check(desc.raw_handle_deref_il == expected_raw_deref, "Unexpected raw_handle_deref_il");
        const bool expected_callable =
            service != LifetimeService::None &&
            service != LifetimeService::GetNextFinalizableObject;
        check(desc.managed_callable == expected_callable, "Unexpected managed_callable flag");
        const bool expected_experiment =
            service == LifetimeService::ExperimentResourceKeysTrue ||
            service == LifetimeService::ExperimentComInfoAbsent ||
            service == LifetimeService::ExperimentComRefusal;
        check(desc.experiment_only == expected_experiment, "Unexpected experiment_only flag");
        const std::uint8_t expected_out =
            service == LifetimeService::DependentGetTargetAndDependent ? 1u : 0xffu;
        check(desc.out_parameter_index == expected_out, "Unexpected out_parameter_index");
        const std::uint8_t expected_tags =
            (i >= static_cast<Id>(LifetimeService::GcHandleAlloc) &&
             i <= static_cast<Id>(LifetimeService::GcHandleCompareExchange)) ? 2u : 0u;
        check(desc.reserved_low_tag_bits == expected_tags, "Unexpected reserved_low_tag_bits");
        check(desc.is_qcall == !desc.qcall_entrypoint.empty(), "QCall entrypoint mismatch");
        check(!(desc.is_internal_call && desc.is_qcall), "Service cannot be both ICall and QCall");
    }
    const auto& invalid = describe_lifetime_service(static_cast<LifetimeService>(999u));
    check(invalid.service == LifetimeService::None && !invalid.default_authorized &&
          !invalid.experiment_only,
          "Out-of-range service descriptor");
}

void verify_callers_and_wrappers(const BindingScope& scope) {
    const Id core = scope.core_library().value();
    const auto& image = scope.image(core);

    check(verify_gc_finalization_wrapper(scope, {core, 0x060005e6u}) == LifetimeService::WaitForPendingFinalizers &&
          verify_gc_finalization_wrapper(scope, {core, 0x060005e8u}) == LifetimeService::SuppressFinalize &&
          verify_gc_finalization_wrapper(scope, {core, 0x060005eau}) == LifetimeService::ReRegisterForFinalize &&
          verify_gc_finalization_wrapper(scope, {core, 0x060005dau}) == LifetimeService::None &&
          verify_gc_finalization_wrapper(scope, {core, 0x060005e7u}) == LifetimeService::None &&
          verify_gc_finalization_wrapper(scope, {core, 0x060006eeu}) == LifetimeService::None &&
          verify_gc_finalization_wrapper(scope, {0, 0x06000001u}) == LifetimeService::None,
          "GC finalization wrapper verification failed");

    // Authorized caller pairs (20 callable primitives + 2 contextual lifetime services).
    const struct { Id caller; Id target; LifetimeService expected; } allowed[] = {
        {0x060005e8u, 0x06008146u, LifetimeService::HasFinalizer},
        {0x060005eau, 0x06008146u, LifetimeService::HasFinalizer},
        {0x060005e8u, 0x060005e7u, LifetimeService::SuppressFinalize},
        {0x060005eau, 0x060005e9u, LifetimeService::ReRegisterForFinalize},
        {0x060005e6u, 0x060005e5u, LifetimeService::WaitForPendingFinalizers},
        {0x06004d0fu, 0x06004d1bu, LifetimeService::DependentAlloc},
        {0x06004d1cu, 0x06004d1du, LifetimeService::DependentAllocWithGcTransition},
        {0x06004d11u, 0x06004d1eu, LifetimeService::DependentGetTarget},
        {0x06004d16u, 0x06004d1eu, LifetimeService::DependentGetTarget},
        {0x06004d13u, 0x06004d1fu, LifetimeService::DependentGetDependent},
        {0x06004d15u, 0x06004d20u, LifetimeService::DependentGetTargetAndDependent},
        {0x06004d17u, 0x06004d20u, LifetimeService::DependentGetTargetAndDependent},
        {0x06004d14u, 0x06004d21u, LifetimeService::DependentSetDependent},
        {0x06004d19u, 0x06004d21u, LifetimeService::DependentSetDependent},
        {0x06004d12u, 0x06004d22u, LifetimeService::DependentSetTargetToNull},
        {0x06004d18u, 0x06004d22u, LifetimeService::DependentSetTargetToNull},
        {0x06004d1au, 0x06004d23u, LifetimeService::DependentFree},
        {0x06004d24u, 0x06004d25u, LifetimeService::DependentFreeWithGcTransition},
        {0x06007aa2u, 0x06007aa3u, LifetimeService::GcHandleAlloc},
        {0x06007aa4u, 0x06007aa5u, LifetimeService::GcHandleAllocWithGcTransition},
        {0x06007aa6u, 0x06007aa7u, LifetimeService::GcHandleFree},
        {0x06007aa8u, 0x06007aa9u, LifetimeService::GcHandleFreeWithGcTransition},
        {0x06007ab2u, 0x06007aaau, LifetimeService::GcHandleGet},
        {0x06007cf8u, 0x06007aaau, LifetimeService::GcHandleGet},
        {0x06007edeu, 0x06007aaau, LifetimeService::GcHandleGet},
        {0x06002b1eu, 0x06007aaau, LifetimeService::GcHandleGet},
        {0x06002b1fu, 0x06007aaau, LifetimeService::GcHandleGet},
        {0x06002b2au, 0x06007aaau, LifetimeService::GcHandleGet},
        {0x060005e1u, 0x06007aaau, LifetimeService::GcHandleGet},
        {0x06007cf8u, 0x06007ac2u, LifetimeService::GcHandleCheckUninitialized},
        {0x06007cf9u, 0x06007ac2u, LifetimeService::GcHandleCheckUninitialized},
        {0x06007edeu, 0x06007ac2u, LifetimeService::GcHandleCheckUninitialized},
        {0x06007edfu, 0x06007ac2u, LifetimeService::GcHandleCheckUninitialized},
        {0x06007ab3u, 0x06007aabu, LifetimeService::GcHandleSet},
        {0x06007cf9u, 0x06007aabu, LifetimeService::GcHandleSet},
        {0x06007edfu, 0x06007aabu, LifetimeService::GcHandleSet},
        {0x06002b20u, 0x06007aabu, LifetimeService::GcHandleSet},
        {0x06002b29u, 0x06007aabu, LifetimeService::GcHandleSet},
        {0x06007cf8u, 0x06008361u, LifetimeService::LifetimeCheckedCast},
        {0x06007edeu, 0x06008361u, LifetimeService::LifetimeCheckedCast},
        {0x06002b2au, 0x06008361u, LifetimeService::LifetimeCheckedCast},
        {0x06008250u, 0x06008361u, LifetimeService::LifetimeCheckedCast},
        {0x06008252u, 0x06008361u, LifetimeService::LifetimeCheckedCast},
        {0x06008254u, 0x06008361u, LifetimeService::LifetimeCheckedCast},
        {0x06008251u, 0x06008106u, LifetimeService::LifetimeTryIdentityHash},
    };
    for (const auto& pair : allowed) {
        check(classify_lifetime_service_at(scope, {core, pair.caller}, {core, pair.target}) == pair.expected,
              "Authorized CoreLib lifetime caller rejected");
    }

    // Experiment classification requires explicit experiment flags and never leaks through classify_lifetime_service_at.
    const LifetimeSiteOptions none_opts{};
    const LifetimeSiteOptions res_opts{true, false};
    const LifetimeSiteOptions com_opts{false, true};
    for (Id sr_caller : {0x06001f56u, 0x06001f57u, 0x06001f58u, 0x06001f59u,
                         0x06001f5au, 0x06001f5bu, 0x06001f5cu}) {
        check(classify_lifetime_service_at(scope, {core, sr_caller}, {core, 0x06001f55u}) == LifetimeService::None &&
              classify_lifetime_experiment_at(scope, {core, sr_caller}, {core, 0x06001f55u}, none_opts) == LifetimeService::None &&
              classify_lifetime_experiment_at(scope, {core, sr_caller}, {core, 0x06001f55u}, com_opts) == LifetimeService::None &&
              classify_lifetime_experiment_at(scope, {core, sr_caller}, {core, 0x06001f55u}, res_opts) ==
                  LifetimeService::ExperimentResourceKeysTrue,
              "Resource key experiment gating failed");
    }
    for (Id com_caller : {0x06002b1bu, 0x06002b20u, 0x06002b28u, 0x06002b29u}) {
        check(classify_lifetime_service_at(scope, {core, com_caller}, {core, 0x06000382u}) == LifetimeService::None &&
              classify_lifetime_experiment_at(scope, {core, com_caller}, {core, 0x06000382u}, none_opts) == LifetimeService::None &&
              classify_lifetime_experiment_at(scope, {core, com_caller}, {core, 0x06000382u}, res_opts) == LifetimeService::None &&
              classify_lifetime_experiment_at(scope, {core, com_caller}, {core, 0x06000382u}, com_opts) ==
                  LifetimeService::ExperimentComInfoAbsent,
              "ComInfo experiment gating failed");
    }

    // Cross-wrapper, VM-internal, pinning, COM, native cache, and user callers must be refused.
    const Id gc_handle_type = scope.find_type(core, "System.Runtime.InteropServices", "GCHandle").token;
    const Id addr_of_pinned = find_method(image, gc_handle_type, "AddrOfPinnedObject");
    const Id pinned_handle_type = scope.find_type(core, "System.Runtime.InteropServices", "PinnedGCHandle`1").token;
    const Id pinned_target = find_method(image, pinned_handle_type, "get_Target");
    const Id com_wr_type = scope.find_type(core, "System", "ComAwareWeakReference").token;
    const Id com_wr_target = find_method(image, com_wr_type, "get_Target");
    const Id rt_type = scope.find_type(core, "System", "RuntimeType").token;
    const Id rt_cache = find_method(image, rt_type, "get_Cache");
    const Id gc_type = scope.find_type(core, "System", "GC").token;
    const Id run_finalizers = find_method(image, gc_type, "RunFinalizers");

    const struct { Definition caller; Id target; } denied[] = {
        {{core, 0x060005e8u}, 0x060005e9u},  // SuppressFinalize -> ReRegisterForFinalize
        {{core, 0x060005eau}, 0x060005e7u},  // ReRegisterForFinalize -> SuppressFinalize
        {{core, 0x060005e6u}, 0x06008146u},  // WaitForPendingFinalizers -> HasFinalizer
        {{core, run_finalizers}, 0x060005e3u},  // GetNextFinalizeableObject is VM-internal only
        {{core, 0x060005e6u}, 0x060005e3u},
        {{core, addr_of_pinned}, 0x06007aaau},  // Pinning boundary excluded
        {{core, pinned_target}, 0x06007aaau},
        {{core, pinned_target}, 0x06007ac2u},
        {{core, pinned_target}, 0x06008361u},   // PinnedGCHandle<T> excluded from LifetimeCheckedCast
        {{core, com_wr_target}, 0x06007aaau},   // COM interop boundary excluded
        {{core, com_wr_target}, 0x06007aabu},
        {{core, 0x0600037au}, 0x06008361u},     // ComAwareWeakReference excluded from LifetimeCheckedCast
        {{core, rt_cache}, 0x06007aaau},        // RuntimeType native cache excluded
        {{core, rt_cache}, 0x06007aacu},
        {{core, 0x06008108u}, 0x06008106u},     // RuntimeHelpers::GetHashCode uses Service::TryIdentityHash, not LifetimeTryIdentityHash
        {{core, 0x06004d0fu}, 0x06004d23u},     // DependentHandle cross-wrapper
        {{0, 0x06000001u}, 0x060005e7u},        // User caller
        {{0, 0x06000001u}, 0x06008361u},        // User caller -> Unsafe::As
        {{core, 0x06000000u}, 0x060005e7u},     // Invalid caller token
        {{core, 0x02000001u}, 0x060005e7u},     // Non-method caller token
    };
    for (const auto& pair : denied) {
        check(classify_lifetime_service_at(scope, pair.caller, {core, pair.target}) == LifetimeService::None,
              "Unauthorized caller accepted for CoreLib lifetime service");
    }
}

void verify_boundaries(const BindingScope& scope) {
    const Id core = scope.core_library().value();
    const auto& image = scope.image(core);
    const auto td = [&](const char* ns, const char* name) {
        const auto def = scope.find_type(core, ns, name);
        check(def.token != 0, "Missing CoreLib boundary type");
        return def;
    };

    // Platform tracing / ETW / EventPipe boundary (ADR-0032).
    const auto apes = td("System.Buffers", "ArrayPoolEventSource");
    const auto es = td("System.Diagnostics.Tracing", "EventSource");
    check(classify_lifetime_boundary(scope, apes) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, {core, 0x060039e8u}) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, es) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, {core, 0x06009b2eu}) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, {core, 0x06009b32u}) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, td("System.Diagnostics.Tracing", "EventProvider")) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, td("System.Diagnostics.Tracing", "EtwEventProvider")) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, td("System.Diagnostics.Tracing", "EventPipeEventProvider")) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, td("System.Diagnostics.Tracing", "EventPipeInternal")) == LifetimeBoundary::PlatformEventTracing &&
          classify_lifetime_boundary(scope, td("System.Diagnostics.Tracing", "EventListener")) == LifetimeBoundary::PlatformEventTracing,
          "PlatformEventTracing boundary classification failed");

    // COM interop boundary.
    const auto com_wr = td("System", "ComAwareWeakReference");
    check(classify_lifetime_boundary(scope, com_wr) == LifetimeBoundary::ComInteropRequired &&
          classify_lifetime_boundary(scope, {core, find_method(image, com_wr.token, "get_Target")}) ==
              LifetimeBoundary::ComInteropRequired,
          "ComInteropRequired boundary classification failed");

    // Pinning boundary.
    const auto pinned = td("System.Runtime.InteropServices", "PinnedGCHandle`1");
    const auto gch = td("System.Runtime.InteropServices", "GCHandle");
    check(classify_lifetime_boundary(scope, pinned) == LifetimeBoundary::PinningRequired &&
          classify_lifetime_boundary(scope, {core, find_method(image, pinned.token, "get_Target")}) ==
              LifetimeBoundary::PinningRequired &&
          classify_lifetime_boundary(scope, {core, find_method(image, gch.token, "AddrOfPinnedObject")}) ==
              LifetimeBoundary::PinningRequired,
          "PinningRequired boundary classification failed");

    // Pure runtime lifetime boundary.
    const auto cwt = td("System.Runtime.CompilerServices", "ConditionalWeakTable`2");
    const auto gc = td("System", "GC");
    const auto mt = td("System.Runtime.CompilerServices", "MethodTable");
    check(classify_lifetime_boundary(scope, td("System.Runtime", "DependentHandle")) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, gch) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, {core, 0x06007ab2u}) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, td("System.Runtime.InteropServices", "GCHandle`1")) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, td("System.Runtime.InteropServices", "WeakGCHandle`1")) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, td("System", "WeakReference")) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, td("System", "WeakReference`1")) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, cwt) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, {core, 0x0600825au}) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, td("System", "Gen2GcCallback")) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, td("System.Runtime.ConstrainedExecution", "CriticalFinalizerObject")) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, {core, 0x060005e8u}) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, {core, 0x060005eau}) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, {core, 0x060005e6u}) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, {core, find_method(image, gc.token, "RunFinalizers")}) == LifetimeBoundary::RuntimeLifetime &&
          classify_lifetime_boundary(scope, {core, 0x06008146u}) == LifetimeBoundary::RuntimeLifetime,
          "RuntimeLifetime boundary classification failed");

    // Non-lifetime CoreLib types/methods and non-CoreLib definitions return None.
    check(classify_lifetime_boundary(scope, td("System", "Object")) == LifetimeBoundary::None &&
          classify_lifetime_boundary(scope, td("System", "String")) == LifetimeBoundary::None &&
          classify_lifetime_boundary(scope, gc) == LifetimeBoundary::None &&
          classify_lifetime_boundary(scope, {core, 0x060005dau}) == LifetimeBoundary::None &&
          classify_lifetime_boundary(scope, mt) == LifetimeBoundary::None &&
          classify_lifetime_boundary(scope, {core, find_method(image, mt.token, "get_ContainsGCPointers")}) ==
              LifetimeBoundary::None &&
          classify_lifetime_boundary(scope, {0, 0x02000001u}) == LifetimeBoundary::None &&
          classify_lifetime_boundary(scope, {core, 0x04000001u}) == LifetimeBoundary::None &&
          classify_lifetime_boundary(scope, {core, 0x02ffffffu}) == LifetimeBoundary::None,
          "Non-lifetime definition misclassified");
}

void verify_layouts(const BindingScope& scope, const CliImage& cases) {
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    const auto hl = verify_lifetime_layouts(types, layouts);
    check(hl.dependent_handle != 0 && hl.dependent_handle_field != 0 &&
          hl.dependent_handle_offset == 0 && hl.dependent_handle_size == 8 &&
          hl.gc_handle != 0 && hl.gc_handle_field != 0 &&
          hl.gc_handle_offset == 0 && hl.gc_handle_size == 8 &&
          hl.weak_reference != 0 && hl.weak_reference_field != 0 &&
          hl.weak_reference_offset == 0 && hl.weak_reference_size == 8 &&
          hl.weak_reference_finalizer != 0 &&
          types.method(hl.weak_reference_finalizer).definition.token == 0x06002b21u &&
          hl.weak_reference_generic != 0 && hl.weak_reference_generic_field != 0 &&
          hl.weak_reference_generic_offset == 0 && hl.weak_reference_generic_size == 8 &&
          hl.weak_reference_generic_finalizer != 0 &&
          types.method(hl.weak_reference_generic_finalizer).definition.token == 0x06002b2bu,
          "Verified lifetime handle layouts mismatch");
    // Verifying WeakReference / WeakReference<T> via opt-in path must not authorize default object_data().
    reject(Error::Unsupported, [&] { layouts.object_data(hl.weak_reference); });
    reject(Error::Unsupported, [&] { layouts.object_data(hl.weak_reference_generic); });

    // is_weak_reference_generic authenticates closed WeakReference<T> reference types only.
    const Id core = scope.core_library().value();
    const auto wr1_open = types.bind_type_token(hl.weak_reference_finalizer,
                                                scope.find_type(core, "System", "WeakReference`1").token);
    const auto wr1_str = types.construct_unary(wr1_open, types.primitive(0x0eu));
    check(is_weak_reference_generic(types, hl.weak_reference_generic) &&
          is_weak_reference_generic(types, wr1_str) &&
          !is_weak_reference_generic(types, 0u) &&
          !is_weak_reference_generic(types, wr1_open) &&
          !is_weak_reference_generic(types, hl.weak_reference) &&
          !is_weak_reference_generic(types, hl.dependent_handle) &&
          !is_weak_reference_generic(types, hl.gc_handle) &&
          !is_weak_reference_generic(types, types.primitive(0x1cu)),
          "is_weak_reference_generic classification mismatch");

    // Mismatched LayoutTable scope rejects with BadArgument.
    InstantiationTable other_types(scope);
    LayoutTable other_layouts(other_types);
    reject(Error::BadArgument, [&] { verify_lifetime_layouts(types, other_layouts); });

    // Scope without authenticated CoreLib rejects with Unsupported.
    const BindingScope no_core({&cases});
    InstantiationTable bare_types(no_core);
    LayoutTable bare_layouts(bare_types);
    reject(Error::Unsupported, [&] { verify_lifetime_layouts(bare_types, bare_layouts); });
}

void verify_wrappers_and_sites(const BindingScope& scope) {
    InstantiationTable types(scope);
    const Id core = scope.core_library().value();
    const auto& image = scope.image(core);
    const auto module = types.module_type(core);

    const auto obj_t = types.primitive(0x1cu);
    const auto nint_t = types.primitive(0x18u);
    const auto bool_t = types.primitive(0x02u);
    const auto i32_t = types.primitive(0x08u);
    const auto gc_handle_type_t = types.bind_type_in(
        module, scope.find_type(core, "System.Runtime.InteropServices", "GCHandleType").token);
    const auto gc_t = types.bind_type_in(module, scope.find_type(core, "System", "GC").token);
    const auto dh_t = types.bind_type_in(module, scope.find_type(core, "System.Runtime", "DependentHandle").token);
    const auto gch_t = types.bind_type_in(module, scope.find_type(core, "System.Runtime.InteropServices", "GCHandle").token);
    const auto wr_t = types.bind_type_in(module, scope.find_type(core, "System", "WeakReference").token);
    const auto sr_t = types.bind_type_in(module, scope.find_type(core, "System", "SR").token);

    const auto gc_wait = types.declared_method(gc_t, 0x060005e6u);
    const auto gc_suppress = types.declared_method(gc_t, 0x060005e8u);
    const auto gc_rereg = types.declared_method(gc_t, 0x060005eau);
    const auto gc_gen_wr = types.declared_method(gc_t, 0x060005e1u);
    const auto dh_alloc_gc = types.declared_method(dh_t, 0x06004d1cu);
    const auto gch_alloc_gc = types.declared_method(gch_t, 0x06007aa4u);

    const auto gch1_open = types.bind_type_token(gc_wait, scope.find_type(core, "System.Runtime.InteropServices", "GCHandle`1").token);
    const auto gch1_t = types.construct_unary(gch1_open, obj_t);
    const auto wgch1_open = types.bind_type_token(gc_wait, scope.find_type(core, "System.Runtime.InteropServices", "WeakGCHandle`1").token);
    const auto wgch1_t = types.construct_unary(wgch1_open, obj_t);
    const auto wr1_open = types.bind_type_token(gc_wait, scope.find_type(core, "System", "WeakReference`1").token);
    const auto wr1_t = types.construct_unary(wr1_open, obj_t);

    // Obtain a closed ConditionalWeakTable<Assembly, DllImportResolver>/Container via NativeLibrary::s_nativeDllResolveMap.
    const auto nl_t = types.bind_type_in(
        module, scope.find_type(core, "System.Runtime.InteropServices", "NativeLibrary").token);
    TypeId cwt_t = 0;
    for (const auto fid : types.static_fields(nl_t)) {
        const auto& f = types.field(fid);
        if (image.tables().string(image.tables().column(f.definition.token, 1)) == "s_nativeDllResolveMap") {
            cwt_t = f.value;
            break;
        }
    }
    check(cwt_t != 0, "Missing closed ConditionalWeakTable field on NativeLibrary");
    TypeId container_t = 0;
    for (const auto fid : types.instance_fields(cwt_t)) {
        const auto& f = types.field(fid);
        if (image.tables().string(image.tables().column(f.definition.token, 1)) == "_container") {
            container_t = f.value;
            break;
        }
    }
    check(container_t != 0, "Missing closed Container field on ConditionalWeakTable");

    const ValueType v_obj{Kind::Ref, obj_t};
    const ValueType v_nint{Kind::NativeInt, nint_t};
    const ValueType v_bool{Kind::I32, bool_t};
    const ValueType v_i32{Kind::I32, i32_t};
    const ValueType v_void{};
    const ValueType v_out_obj{Kind::ByRef, obj_t};
    const ValueType v_byref_nint{Kind::ByRef, nint_t};
    const ValueType v_gch_type{Kind::I32, gc_handle_type_t};

    const auto make_site = [&](MethodId caller_id, Id il_offset, ManagedBinding binding,
                               ManagedOp op = ManagedOp::Call, Id source = 4u) {
        ManagedSite site{};
        site.op = op;
        site.il_offset = il_offset;
        site.source = source;
        const bool has_owner = binding.owner.kind != Kind::Void;
        site.count = static_cast<Id>(binding.parameters.size()) + (has_owner ? 1u : 0u);
        site.result = binding.value;
        site.destination = binding.value.kind == Kind::Void ? 0u : source;
        Id slot = source;
        if (has_owner) {
            if (binding.owner.kind == Kind::Ref || binding.owner.kind == Kind::ByRef) {
                site.roots.push_back({slot, binding.owner});
            }
            ++slot;
        }
        for (const auto& p : binding.parameters) {
            if (p.kind == Kind::Ref || p.kind == Kind::ByRef) {
                site.roots.push_back({slot, p});
            }
            ++slot;
        }
        site.binding = std::move(binding);
        (void)caller_id;
        return site;
    };

    // 1. Verify all 4 prove_lifetime_wrapper projections and their decoded IL + sites.
    const auto check_wrapper = [&](MethodId wrapper, Id expected_len, Id p_off, Id p_tok,
                                   LifetimeService p_svc, Id s_off, Id s_tok, LifetimeService s_svc) {
        const auto proof = prove_lifetime_wrapper(types, wrapper);
        check(proof.has_value() && proof->code.size() == expected_len, "Wrapper proof missing or size changed");
        const auto decoded = il::decode(proof->il());
        check(!decoded.empty(), "Projected wrapper IL failed decode");
        for (const auto& ins : decoded) {
            check(ins.operand != 0x0600811bu && ins.operand != 0x2b000095u,
                  "Projected wrapper IL still references GetMethodTable or ObjectHandleOnStack::Create");
        }
        const auto pb = proof->binding(ManagedOp::Call, p_tok, p_off);
        check(pb.has_value() && pb->service == lifetime_service_tag(p_svc),
              "Wrapper primary binding mismatch");
        check(!proof->binding(ManagedOp::CallVirt, p_tok, p_off).has_value() &&
              !proof->binding(ManagedOp::Call, p_tok, p_off + 1u).has_value() &&
              !proof->binding(ManagedOp::Call, 0x06000c99u, 0x06u).has_value(),
              "Wrapper binding accepted wrong op, offset, or ordinary call");
        const auto psite = make_site(wrapper, p_off, *pb);
        check(valid_lifetime_service_site(types, wrapper, psite),
              "Wrapper primary site rejected by valid_lifetime_service_site");
        if (s_tok) {
            const auto sb = proof->binding(ManagedOp::Call, s_tok, s_off);
            check(sb.has_value() && sb->service == lifetime_service_tag(s_svc),
                  "Wrapper secondary binding mismatch");
            const auto ssite = make_site(wrapper, s_off, *sb);
            check(valid_lifetime_service_site(types, wrapper, ssite),
                  "Wrapper secondary site rejected by valid_lifetime_service_site");
        }
    };
    check_wrapper(gc_suppress, 31u, 0x11u, 0x06008146u, LifetimeService::HasFinalizer,
                  0x19u, 0x060005e7u, LifetimeService::SuppressFinalize);
    check_wrapper(gc_rereg, 37u, 0x11u, 0x06008146u, LifetimeService::HasFinalizer,
                  0x1fu, 0x060005e9u, LifetimeService::ReRegisterForFinalize);
    check_wrapper(dh_alloc_gc, 20u, 0x0eu, 0x06004d1du, LifetimeService::DependentAllocWithGcTransition,
                  UINT32_MAX, 0u, LifetimeService::None);
    check_wrapper(gch_alloc_gc, 14u, 0x08u, 0x06007aa5u, LifetimeService::GcHandleAllocWithGcTransition,
                  UINT32_MAX, 0u, LifetimeService::None);

    // Non-wrapper methods must return std::nullopt.
    check(!prove_lifetime_wrapper(types, 0u).has_value() &&
          !prove_lifetime_wrapper(types, gc_wait).has_value() &&
          !prove_lifetime_wrapper(types, types.declared_method(dh_t, 0x06004d0fu)).has_value() &&
          !prove_lifetime_wrapper(types, types.declared_method(gch_t, 0x06007aa2u)).has_value(),
          "Non-wrapper method produced LifetimeWrapperProof");

    // 2. Verify all remaining direct callable lifetime sites + contextual sites.
    const auto check_direct = [&](MethodId caller_id, Id il_offset, Id call_token,
                                  LifetimeService svc, std::vector<ValueType> params,
                                  ValueType res, bool writes_last = false,
                                  LifetimeSiteOptions opts = {}) {
        ManagedBinding b{};
        b.symbol = types.bind_method(caller_id, call_token);
        b.service = lifetime_service_tag(svc);
        b.parameters = std::move(params);
        b.value = res;
        b.writes_last_argument = writes_last;
        const auto site = make_site(caller_id, il_offset, b);
        check(valid_lifetime_service_site(types, caller_id, site, opts),
              "Valid CoreLib lifetime site rejected");
        return site;
    };

    (void)check_direct(gc_wait, 0x00u, 0x060005e5u, LifetimeService::WaitForPendingFinalizers, {}, v_void);
    (void)check_direct(types.declared_method(dh_t, 0x06004d0fu), 0x02u, 0x06004d1bu,
                       LifetimeService::DependentAlloc, {v_obj, v_obj}, v_nint);
    (void)check_direct(types.declared_method(dh_t, 0x06004d11u), 0x0eu, 0x06004d1eu,
                       LifetimeService::DependentGetTarget, {v_nint}, v_obj);
    (void)check_direct(types.declared_method(dh_t, 0x06004d16u), 0x06u, 0x06004d1eu,
                       LifetimeService::DependentGetTarget, {v_nint}, v_obj);
    (void)check_direct(types.declared_method(dh_t, 0x06004d13u), 0x0eu, 0x06004d1fu,
                       LifetimeService::DependentGetDependent, {v_nint}, v_obj);
    const auto dh_get_both_caller = types.declared_method(dh_t, 0x06004d15u);
    const auto dh_get_both_site = check_direct(
        dh_get_both_caller, 0x10u, 0x06004d20u,
        LifetimeService::DependentGetTargetAndDependent, {v_nint, v_out_obj}, v_obj, true);
    (void)check_direct(types.declared_method(dh_t, 0x06004d17u), 0x07u, 0x06004d20u,
                       LifetimeService::DependentGetTargetAndDependent, {v_nint, v_out_obj}, v_obj, true);
    (void)check_direct(types.declared_method(dh_t, 0x06004d14u), 0x0fu, 0x06004d21u,
                       LifetimeService::DependentSetDependent, {v_nint, v_obj}, v_void);
    (void)check_direct(types.declared_method(dh_t, 0x06004d19u), 0x07u, 0x06004d21u,
                       LifetimeService::DependentSetDependent, {v_nint, v_obj}, v_void);
    (void)check_direct(types.declared_method(dh_t, 0x06004d12u), 0x11u, 0x06004d22u,
                       LifetimeService::DependentSetTargetToNull, {v_nint}, v_void);
    (void)check_direct(types.declared_method(dh_t, 0x06004d18u), 0x06u, 0x06004d22u,
                       LifetimeService::DependentSetTargetToNull, {v_nint}, v_void);
    (void)check_direct(types.declared_method(dh_t, 0x06004d1au), 0x13u, 0x06004d23u,
                       LifetimeService::DependentFree, {v_nint}, v_bool);
    (void)check_direct(types.declared_method(dh_t, 0x06004d24u), 0x01u, 0x06004d25u,
                       LifetimeService::DependentFreeWithGcTransition, {v_nint}, v_void);

    const auto gch_alloc_caller = types.declared_method(gch_t, 0x06007aa2u);
    const auto gch_alloc_site = check_direct(
        gch_alloc_caller, 0x02u, 0x06007aa3u,
        LifetimeService::GcHandleAlloc, {v_obj, v_gch_type}, v_nint);
    (void)check_direct(types.declared_method(gch_t, 0x06007aa6u), 0x01u, 0x06007aa7u,
                       LifetimeService::GcHandleFree, {v_nint}, v_bool);
    (void)check_direct(types.declared_method(gch_t, 0x06007aa8u), 0x01u, 0x06007aa9u,
                       LifetimeService::GcHandleFreeWithGcTransition, {v_nint}, v_void);
    (void)check_direct(types.declared_method(gch_t, 0x06007ab2u), 0x11u, 0x06007aaau,
                       LifetimeService::GcHandleGet, {v_nint}, v_obj);
    (void)check_direct(types.declared_method(gch1_t, 0x06007cf8u), 0x0cu, 0x06007aaau,
                       LifetimeService::GcHandleGet, {v_nint}, v_obj);
    (void)check_direct(types.declared_method(wgch1_t, 0x06007edeu), 0x0cu, 0x06007aaau,
                       LifetimeService::GcHandleGet, {v_nint}, v_obj);
    (void)check_direct(types.declared_method(wr_t, 0x06002b1eu), 0x0du, 0x06007aaau,
                       LifetimeService::GcHandleGet, {v_nint}, v_obj);
    (void)check_direct(types.declared_method(wr_t, 0x06002b1fu), 0x35u, 0x06007aaau,
                       LifetimeService::GcHandleGet, {v_nint}, v_obj);
    (void)check_direct(types.declared_method(wr1_t, 0x06002b2au), 0x47u, 0x06007aaau,
                       LifetimeService::GcHandleGet, {v_nint}, v_obj);
    (void)check_direct(gc_gen_wr, 0x06u, 0x06007aaau,
                       LifetimeService::GcHandleGet, {v_nint}, v_obj);
    (void)check_direct(types.declared_method(gch1_t, 0x06007cf8u), 0x07u, 0x06007ac2u,
                       LifetimeService::GcHandleCheckUninitialized, {v_nint}, v_void);
    (void)check_direct(types.declared_method(gch1_t, 0x06007cf9u), 0x07u, 0x06007ac2u,
                       LifetimeService::GcHandleCheckUninitialized, {v_nint}, v_void);
    (void)check_direct(types.declared_method(wgch1_t, 0x06007edeu), 0x07u, 0x06007ac2u,
                       LifetimeService::GcHandleCheckUninitialized, {v_nint}, v_void);
    (void)check_direct(types.declared_method(wgch1_t, 0x06007edfu), 0x07u, 0x06007ac2u,
                       LifetimeService::GcHandleCheckUninitialized, {v_nint}, v_void);
    (void)check_direct(types.declared_method(gch_t, 0x06007ab3u), 0x32u, 0x06007aabu,
                       LifetimeService::GcHandleSet, {v_nint, v_obj}, v_void);
    (void)check_direct(types.declared_method(gch1_t, 0x06007cf9u), 0x12u, 0x06007aabu,
                       LifetimeService::GcHandleSet, {v_nint, v_obj}, v_void);
    (void)check_direct(types.declared_method(wgch1_t, 0x06007edfu), 0x12u, 0x06007aabu,
                       LifetimeService::GcHandleSet, {v_nint, v_obj}, v_void);
    (void)check_direct(types.declared_method(wr_t, 0x06002b20u), 0x3fu, 0x06007aabu,
                       LifetimeService::GcHandleSet, {v_nint, v_obj}, v_void);
    (void)check_direct(types.declared_method(wr1_t, 0x06002b29u), 0x4eu, 0x06007aabu,
                       LifetimeService::GcHandleSet, {v_nint, v_obj}, v_void);

    // 3. Contextual LifetimeCheckedCast (all 6 callers) & LifetimeTryIdentityHash.
    const ValueType v_cwt_key{Kind::Ref, types.type(container_t).arguments.at(0)};
    const ValueType v_cwt_val{Kind::Ref, types.type(container_t).arguments.at(1)};
    const auto cast_gch1 = check_direct(
        types.declared_method(gch1_t, 0x06007cf8u), 0x11u, 0x2b0000bau,
        LifetimeService::LifetimeCheckedCast, {v_obj}, v_obj);
    (void)cast_gch1;
    (void)check_direct(types.declared_method(wgch1_t, 0x06007edeu), 0x11u, 0x2b0000bau,
                       LifetimeService::LifetimeCheckedCast, {v_obj}, v_obj);
    const auto wr1_get_target = types.declared_method(wr1_t, 0x06002b2au);
    (void)check_direct(wr1_get_target, 0x4cu, 0x2b0000bau,
                       LifetimeService::LifetimeCheckedCast, {v_obj}, v_obj);
    // WeakReference<T>::get_Target IL_002b is in the COM arm: accepted ONLY when com_absent_experiment is true.
    {
        ManagedBinding b{};
        b.symbol = types.bind_method(wr1_get_target, 0x2b0000bau);
        b.service = lifetime_service_tag(LifetimeService::LifetimeCheckedCast);
        b.parameters = {v_obj};
        b.value = v_obj;
        const auto com_cast_site = make_site(wr1_get_target, 0x2bu, b);
        check(!valid_lifetime_service_site(types, wr1_get_target, com_cast_site) &&
              valid_lifetime_service_site(types, wr1_get_target, com_cast_site, {false, true}),
              "WeakReference<T> COM-arm cast gating failed");
    }
    (void)check_direct(types.declared_method(container_t, 0x06008250u), 0x0bu, 0x2b001209u,
                       LifetimeService::LifetimeCheckedCast, {v_obj}, v_cwt_val);
    (void)check_direct(types.declared_method(container_t, 0x06008252u), 0x2fu, 0x2b0000bau,
                       LifetimeService::LifetimeCheckedCast, {v_obj}, v_cwt_key);
    (void)check_direct(types.declared_method(container_t, 0x06008252u), 0x3bu, 0x2b001209u,
                       LifetimeService::LifetimeCheckedCast, {v_obj}, v_cwt_val);
    (void)check_direct(types.declared_method(container_t, 0x06008254u), 0x1du, 0x2b001209u,
                       LifetimeService::LifetimeCheckedCast, {v_obj}, v_cwt_val);
    (void)check_direct(types.declared_method(container_t, 0x06008251u), 0x06u, 0x06008106u,
                       LifetimeService::LifetimeTryIdentityHash, {v_obj}, v_i32);

    // 4. Separate DESIGN-035 §6.3 experiment sites (strictly refused by default options).
    const LifetimeSiteOptions res_opts{true, false};
    const LifetimeSiteOptions com_opts{false, true};
    const auto sr_get = types.declared_method(sr_t, 0x06001f56u);
    const auto sr_site = check_direct(sr_get, 0x00u, 0x06001f55u,
                                      LifetimeService::ExperimentResourceKeysTrue, {}, v_bool,
                                      false, res_opts);
    check(!valid_lifetime_service_site(types, sr_get, sr_site) &&
          !valid_lifetime_service_site(types, sr_get, sr_site, com_opts),
          "ExperimentResourceKeysTrue accepted without resource_key_experiment");
    (void)check_direct(types.declared_method(sr_t, 0x06001f5au), 0x03u, 0x06001f55u,
                       LifetimeService::ExperimentResourceKeysTrue, {}, v_bool, false, res_opts);

    const auto wr_create = types.declared_method(wr_t, 0x06002b1bu);
    const auto com_info_sym = types.bind_method(wr_create, 0x06000382u);
    const ValueType v_com_info{Kind::Ref, types.method(com_info_sym).result};
    const auto com_info_site = check_direct(wr_create, 0x1fu, 0x06000382u,
                                            LifetimeService::ExperimentComInfoAbsent,
                                            {v_obj}, v_com_info, false, com_opts);
    check(!valid_lifetime_service_site(types, wr_create, com_info_site) &&
          !valid_lifetime_service_site(types, wr_create, com_info_site, res_opts),
          "ExperimentComInfoAbsent accepted without com_absent_experiment");
    (void)check_direct(types.declared_method(wr1_t, 0x06002b28u), 0x29u, 0x06000382u,
                       LifetimeService::ExperimentComInfoAbsent, {v_obj}, v_com_info, false, com_opts);

    // ExperimentComRefusal: static Call + sealed instance CallVirt + MethodSpec RehydrateTarget<T>.
    const auto wr_get_target = types.declared_method(wr_t, 0x06002b1fu);
    const auto com_wr_sym = types.bind_method(wr_get_target, 0x0600037au);
    const ValueType v_com_wr{Kind::Ref, types.method(com_wr_sym).result};
    const auto com_get_ref_site = check_direct(wr_get_target, 0x17u, 0x0600037au,
                                               LifetimeService::ExperimentComRefusal,
                                               {v_nint}, v_com_wr, false, com_opts);
    check(!valid_lifetime_service_site(types, wr_get_target, com_get_ref_site),
          "ExperimentComRefusal static accepted without com_absent_experiment");
    (void)check_direct(wr_create, 0x2fu, 0x0600037cu, LifetimeService::ExperimentComRefusal,
                       {v_byref_nint, v_com_info}, v_void, false, com_opts);
    (void)check_direct(types.declared_method(wr_t, 0x06002b20u), 0x31u, 0x0600037bu,
                       LifetimeService::ExperimentComRefusal, {v_byref_nint, v_obj, v_com_info},
                       v_void, false, com_opts);
    {
        ManagedBinding b{};
        b.symbol = types.bind_method(wr_get_target, 0x06000376u);
        b.owner = v_com_wr;
        b.value = v_obj;
        b.service = lifetime_service_tag(LifetimeService::ExperimentComRefusal);
        const auto inst_site = make_site(wr_get_target, 0x1eu, b, ManagedOp::CallVirt);
        check(valid_lifetime_service_site(types, wr_get_target, inst_site, com_opts) &&
              !valid_lifetime_service_site(types, wr_get_target, inst_site),
              "ExperimentComRefusal instance CallVirt validation failed");
        auto wrong_op = inst_site;
        wrong_op.op = ManagedOp::Call;
        check(!valid_lifetime_service_site(types, wr_get_target, wrong_op, com_opts),
              "ExperimentComRefusal instance accepted Call instead of CallVirt");
        auto wrong_owner_root = inst_site;
        wrong_owner_root.roots[0].value = v_obj;
        check(!valid_lifetime_service_site(types, wr_get_target, wrong_owner_root, com_opts),
              "ExperimentComRefusal instance accepted mismatched receiver root type");
        auto com_with_recv = inst_site;
        com_with_recv.binding.receiver_type = v_com_wr.type;
        check(valid_lifetime_service_site(types, wr_get_target, com_with_recv, com_opts),
              "ExperimentComRefusal CallVirt rejected exact receiver_type");
        auto com_bad_recv = inst_site;
        com_bad_recv.binding.receiver_type = v_obj.type;
        check(!valid_lifetime_service_site(types, wr_get_target, com_bad_recv, com_opts),
              "ExperimentComRefusal CallVirt accepted mismatched receiver_type");
    }
    {
        ManagedBinding b{};
        b.symbol = types.bind_method(wr1_get_target, 0x2b000634u);
        b.owner = v_com_wr;
        b.receiver_type = v_com_wr.type;
        b.value = v_obj;
        b.service = lifetime_service_tag(LifetimeService::ExperimentComRefusal);
        const auto rehydrate_site = make_site(wr1_get_target, 0x3au, b, ManagedOp::CallVirt);
        check(valid_lifetime_service_site(types, wr1_get_target, rehydrate_site, com_opts) &&
              !valid_lifetime_service_site(types, wr1_get_target, rehydrate_site),
              "ExperimentComRefusal MethodSpec RehydrateTarget validation failed");
    }

    // 5. Exhaustive tamper / negative matrix on valid_lifetime_service_site.
    const auto expect_bad = [&](MethodId c, const ManagedSite& s, const char* msg) {
        check(!valid_lifetime_service_site(types, c, s, {true, true}), msg);
    };
    {
        auto s = dh_get_both_site;
        s.binding.writes_last_argument = false;
        expect_bad(dh_get_both_caller, s, "Accepted DependentGetTargetAndDependent without writes_last_argument");

        s = dh_get_both_site;
        s.binding.parameters[1].readonly_byref = true;
        s.roots[0].value.readonly_byref = true;
        expect_bad(dh_get_both_caller, s, "Accepted readonly_byref on [out] object&");

        s = dh_get_both_site;
        s.roots.clear();
        expect_bad(dh_get_both_caller, s, "Accepted missing ByRef root");

        s = dh_get_both_site;
        s.roots.push_back({s.source, v_obj});
        expect_bad(dh_get_both_caller, s, "Accepted stray root on NativeInt argument slot");

        s = dh_get_both_site;
        s.roots.push_back(s.roots.front());
        expect_bad(dh_get_both_caller, s, "Accepted duplicate root on same slot");

        s = dh_get_both_site;
        s.il_offset += 1u;
        expect_bad(dh_get_both_caller, s, "Accepted tampered il_offset");

        s = dh_get_both_site;
        s.destination = 0u;
        expect_bad(dh_get_both_caller, s, "Accepted wrong destination on non-void site");

        s = dh_get_both_site;
        s.op = ManagedOp::CallVirt;
        expect_bad(dh_get_both_caller, s, "Accepted CallVirt on static lifetime primitive");

        s = dh_get_both_site;
        s.binding.service = lifetime_service_tag(LifetimeService::GetNextFinalizableObject);
        expect_bad(dh_get_both_caller, s, "Accepted non-callable GetNextFinalizableObject tag");

        s = dh_get_both_site;
        s.binding.service = 0x80000001u;
        expect_bad(dh_get_both_caller, s, "Accepted legacy synthetic LifetimeOp tag");

        expect_bad(gc_wait, dh_get_both_site, "Accepted mismatched caller");
    }
    {
        // Non-zero destination on void site rejected.
        const auto proof = prove_lifetime_wrapper(types, gc_suppress);
        auto s = make_site(gc_suppress, 0x19u, proof->secondary);
        check(valid_lifetime_service_site(types, gc_suppress, s), "Sanity check failed");
        s.destination = s.source;
        expect_bad(gc_suppress, s, "Accepted non-zero destination on void lifetime site");

        // Wrong GCHandleType parameter (i32 instead of GCHandleType enum) rejected.
        auto ga = gch_alloc_site;
        ga.binding.parameters[1] = v_i32;
        expect_bad(gch_alloc_caller, ga, "Accepted raw i32 instead of GCHandleType enum");

        // Stray ManagedBinding flags all rejected.
        auto f = gch_alloc_site; f.binding.writes_last_argument = true;
        expect_bad(gch_alloc_caller, f, "Accepted writes_last_argument on GcHandleAlloc");
        f = gch_alloc_site; f.binding.writes_receiver = true;
        expect_bad(gch_alloc_caller, f, "Accepted writes_receiver");
        f = gch_alloc_site; f.binding.constructor = true;
        expect_bad(gch_alloc_caller, f, "Accepted constructor flag");
        f = gch_alloc_site; f.binding.delegate = true;
        expect_bad(gch_alloc_caller, f, "Accepted delegate flag");
        f = gch_alloc_site; f.binding.function = 1u;
        expect_bad(gch_alloc_caller, f, "Accepted function flag");
        f = gch_alloc_site; f.binding.constrained_type = obj_t;
        expect_bad(gch_alloc_caller, f, "Accepted constrained_type");
        f = gch_alloc_site; f.binding.receiver_type = obj_t;
        expect_bad(gch_alloc_caller, f, "Accepted receiver_type");
        f = gch_alloc_site; f.binding.host_callback = true;
        expect_bad(gch_alloc_caller, f, "Accepted host_callback");
        f = gch_alloc_site; f.binding.transfer = ir::CallTransfer::Tail;
        expect_bad(gch_alloc_caller, f, "Accepted tail transfer");
        f = gch_alloc_site; f.binding.vararg_start = 0u;
        expect_bad(gch_alloc_caller, f, "Accepted vararg_start");
        f = gch_alloc_site; f.binding.unaligned = 1u;
        expect_bad(gch_alloc_caller, f, "Accepted unaligned");
        f = gch_alloc_site; f.binding.readonly_element = true;
        expect_bad(gch_alloc_caller, f, "Accepted readonly_element");
        f = gch_alloc_site; f.binding.readonly_field = true;
        expect_bad(gch_alloc_caller, f, "Accepted readonly_field");
        f = gch_alloc_site; f.binding.readonly_receiver = true;
        expect_bad(gch_alloc_caller, f, "Accepted readonly_receiver");
        f = gch_alloc_site; f.binding.argument_frame = true;
        expect_bad(gch_alloc_caller, f, "Accepted argument_frame");
        f = gch_alloc_site; f.binding.returns_typed_reference = true;
        expect_bad(gch_alloc_caller, f, "Accepted returns_typed_reference");
        f = gch_alloc_site; f.binding.nonzero_result = true;
        expect_bad(gch_alloc_caller, f, "Accepted nonzero_result");
        f = gch_alloc_site; f.binding.string_length = 0u;
        expect_bad(gch_alloc_caller, f, "Accepted string_length");
        f = gch_alloc_site; f.binding.numeric = ir::Numeric::Div;
        expect_bad(gch_alloc_caller, f, "Accepted numeric flag");
        f = gch_alloc_site; f.roots[0].value = {Kind::Ref, dh_t};
        expect_bad(gch_alloc_caller, f, "Accepted value-type root in Ref parameter slot");
    }
}

void verify_spoof_rejection(const FrameworkInput& core, const FrameworkInput& runtime,
                            const FrameworkInput& collections) {
    const auto spoof_bytes = build_spoof_pe();
    const CliImage spoof(view(spoof_bytes));
    const BindingScope scope({&spoof, &core.image(), &runtime.image(), &collections.image()},
                             {&core, &runtime, &collections});
    // Spoofed System.GC, DependentHandle, GCHandle, EventSource in image 0 must all return None.
    for (Id row = 1; row <= spoof.tables().rows(6); ++row) {
        const Definition method{0, 0x06000000u | row};
        check(classify_lifetime_service(scope, method) == LifetimeService::None &&
              classify_lifetime_service_at(scope, method, method) == LifetimeService::None &&
              classify_lifetime_experiment_at(scope, method, method, {true, true}) == LifetimeService::None &&
              verify_gc_finalization_wrapper(scope, method) == LifetimeService::None &&
              classify_lifetime_boundary(scope, method) == LifetimeBoundary::None,
              "Spoofed method authenticated as CoreLib lifetime service");
    }
    for (Id row = 1; row <= spoof.tables().rows(2); ++row) {
        check(classify_lifetime_boundary(scope, {0, 0x02000000u | row}) == LifetimeBoundary::None,
              "Spoofed type classified into CoreLib lifetime boundary");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "Expected KernelCases.dll framework-directory");
        const std::filesystem::path fx(argv[2]);
        const FrameworkInput core(view(read_file(fx / "System.Private.CoreLib.dll")), "win-x64", FrameworkRole::CoreLib);
        const FrameworkInput runtime(view(read_file(fx / "System.Runtime.dll")), "win-x64", FrameworkRole::Runtime);
        const FrameworkInput collections(view(read_file(fx / "System.Collections.dll")), "win-x64", FrameworkRole::Collections);
        const CliImage cases(view(read_file(argv[1])));
        const BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});

        verify_tags();
        verify_classifications(scope);
        verify_descriptors();
        verify_callers_and_wrappers(scope);
        verify_boundaries(scope);
        verify_layouts(scope, cases);
        verify_wrappers_and_sites(scope);
        verify_spoof_rejection(core, runtime, collections);

        std::puts("CoreLib 10.0.14 lifetime service descriptors, tags, wrappers, site validators, boundaries, layouts, and spoof checks OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Lifetime service failure: %s at 0x%08x\n", failure.reason, failure.token);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
