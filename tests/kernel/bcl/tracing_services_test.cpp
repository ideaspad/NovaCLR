#include "bcl/net10/tracing_services.h"

#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "types/layout_table.h"

#include <array>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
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

std::string to_hex(const std::uint8_t* data, std::size_t len) {
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        out.push_back(digits[data[i] >> 4]);
        out.push_back(digits[data[i] & 0x0fu]);
    }
    return out;
}

// Minimal synthetic PE32+ declaring spoofed System.Diagnostics.Tracing.EventSource,
// EtwEventProvider, EventPipeInternal, and System.Buffers.ArrayPoolEventSource to
// prove non-CoreLib assemblies are never authenticated as tracing services.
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

    const Id s_mod = add_str("SpoofTrace.dll");
    const Id s_asm = add_str("SpoofTrace");
    const Id s_mod_type = add_str("<Module>");
    const Id s_tracing = add_str("System.Diagnostics.Tracing");
    const Id s_buffers = add_str("System.Buffers");
    const Id s_es = add_str("EventSource");
    const Id s_apes = add_str("ArrayPoolEventSource");
    const Id s_epi = add_str("EventPipeInternal");
    const Id s_isenabled = add_str("IsEnabled");
    const Id s_write = add_str("WriteEvent");
    const Id s_delete = add_str("DeleteProvider");
    const Id s_rented = add_str("BufferRented");

    const Id b_isenabled = add_blob({0x20, 0x00, 0x02});
    const Id b_write = add_blob({0x20, 0x01, 0x01, 0x08});
    const Id b_delete = add_blob({0x00, 0x01, 0x01, 0x18});
    const Id b_rented = add_blob({0x20, 0x04, 0x01, 0x08, 0x08, 0x08, 0x08});

    pad4(str);
    pad4(blb);

    // Tiny method body: ldc.i4.0; ret (3 bytes tiny header + 2 bytes code = 3 bytes total)
    const Id text_rva = 0x2000;
    const Id body_off = 0x80;
    const Id body_rva = text_rva + body_off;
    const Id meta_off = 0x100;
    const Id meta_rva = text_rva + meta_off;

    std::vector<std::uint8_t> tables;
    put(tables, 0, 4);
    tables.push_back(2);
    tables.push_back(0);
    tables.push_back(0);
    tables.push_back(1);
    const std::uint64_t valid = (1ull << 0) | (1ull << 2) | (1ull << 6) | (1ull << 32);
    put(tables, valid, 8);
    put(tables, 0, 8);
    put(tables, 1, 4);  // Module
    put(tables, 4, 4);  // TypeDef: <Module>, EventSource, ArrayPoolEventSource, EventPipeInternal
    put(tables, 4, 4);  // MethodDef
    put(tables, 1, 4);  // Assembly

    // Module
    put(tables, 0, 2);
    put(tables, s_mod, 2);
    put(tables, 1, 2);
    put(tables, 0, 2);
    put(tables, 0, 2);

    // TypeDefs
    auto add_td = [&](Id flags, Id name, Id ns, Id mlist) {
        put(tables, flags, 4);
        put(tables, name, 2);
        put(tables, ns, 2);
        put(tables, 0, 2);
        put(tables, 1, 2);
        put(tables, mlist, 2);
    };
    add_td(0, s_mod_type, 0, 1);
    add_td(0x00100001u, s_es, s_tracing, 1);
    add_td(0x00100001u, s_apes, s_buffers, 3);
    add_td(0x00100000u, s_epi, s_tracing, 4);

    // MethodDefs
    auto add_md = [&](Id rva, Id impl, Id flags, Id name, Id sig) {
        put(tables, rva, 4);
        put(tables, impl, 2);
        put(tables, flags, 2);
        put(tables, name, 2);
        put(tables, sig, 2);
        put(tables, 1, 2);
    };
    add_md(body_rva, 0, 0x0086u, s_isenabled, b_isenabled);
    add_md(body_rva, 0, 0x0084u, s_write, b_write);
    add_md(body_rva, 0, 0x0083u, s_rented, b_rented);
    add_md(0, 0x0080u, 0x2093u, s_delete, b_delete);

    // Assembly
    put(tables, 0x8004u, 4);
    put(tables, 1, 2);
    put(tables, 0, 2);
    put(tables, 0, 2);
    put(tables, 0, 2);
    put(tables, 0, 4);
    put(tables, 0, 2);
    put(tables, s_asm, 2);
    put(tables, 0, 2);
    pad4(tables);

    std::vector<std::uint8_t> guids(16, 0x5au);  // Spoofed non-CoreLib MVID
    std::vector<std::uint8_t> meta;
    put(meta, 0x424a5342u, 4);
    put(meta, 1, 2);
    put(meta, 1, 2);
    put(meta, 0, 4);
    put(meta, 12, 4);
    const char ver[12] = "v4.0.30319\0";
    meta.insert(meta.end(), ver, ver + 12);
    put(meta, 0, 2);
    put(meta, 4, 2);

    struct Stream {
        const char* name;
        const std::vector<std::uint8_t>* bytes;
    };
    const Stream streams[] = {
        {"#~", &tables},
        {"#Strings", &str},
        {"#GUID", &guids},
        {"#Blob", &blb},
    };
    std::vector<std::size_t> off_pos;
    for (const auto& s : streams) {
        off_pos.push_back(meta.size());
        put(meta, 0, 4);
        put(meta, s.bytes->size(), 4);
        const auto len = std::strlen(s.name) + 1;
        meta.insert(meta.end(), s.name, s.name + len);
        pad4(meta);
    }
    for (std::size_t i = 0; i < 4; ++i) {
        const auto off = static_cast<Id>(meta.size());
        std::memcpy(meta.data() + off_pos[i], &off, 4);
        meta.insert(meta.end(), streams[i].bytes->begin(), streams[i].bytes->end());
    }
    pad4(meta);

    std::vector<std::uint8_t> text(meta_off + meta.size(), 0);
    // CLI header at text[0..71]
    const Id cli_size = 72;
    const Id cli_flags = 1;
    std::memcpy(text.data(), &cli_size, 4);
    text[4] = 2;
    text[6] = 5;
    std::memcpy(text.data() + 8, &meta_rva, 4);
    const auto meta_size = static_cast<Id>(meta.size());
    std::memcpy(text.data() + 12, &meta_size, 4);
    std::memcpy(text.data() + 16, &cli_flags, 4);
    // Tiny IL body: size=2 (0x0a), ldc.i4.0 (0x16), ret (0x2a)
    text[body_off] = 0x0au;
    text[body_off + 1] = 0x16u;
    text[body_off + 2] = 0x2au;
    std::memcpy(text.data() + meta_off, meta.data(), meta.size());

    const Id file_align = 0x200;
    const Id raw_size = static_cast<Id>((text.size() + file_align - 1) & ~(file_align - 1));
    text.resize(raw_size, 0);

    std::vector<std::uint8_t> pe(0x200 + raw_size, 0);
    pe[0] = 'M';
    pe[1] = 'Z';
    const Id pe_off = 0x80;
    std::memcpy(pe.data() + 0x3c, &pe_off, 4);
    pe[pe_off] = 'P';
    pe[pe_off + 1] = 'E';
    // COFF header
    const std::uint16_t machine = 0x8664u;
    const std::uint16_t sections = 1;
    const std::uint16_t opt_size = 240;
    const std::uint16_t chars = 0x2022u;
    std::memcpy(pe.data() + pe_off + 4, &machine, 2);
    std::memcpy(pe.data() + pe_off + 6, &sections, 2);
    std::memcpy(pe.data() + pe_off + 20, &opt_size, 2);
    std::memcpy(pe.data() + pe_off + 22, &chars, 2);
    // Optional header PE32+
    const Id opt = pe_off + 24;
    const std::uint16_t magic = 0x20bu;
    const Id sec_align = 0x2000;
    const Id img_size = 0x4000;
    const Id hdr_size = 0x200;
    const Id num_rvas = 16;
    std::memcpy(pe.data() + opt, &magic, 2);
    std::memcpy(pe.data() + opt + 32, &sec_align, 4);
    std::memcpy(pe.data() + opt + 36, &file_align, 4);
    std::memcpy(pe.data() + opt + 56, &img_size, 4);
    std::memcpy(pe.data() + opt + 60, &hdr_size, 4);
    std::memcpy(pe.data() + opt + 108, &num_rvas, 4);
    // CLI data directory (#14 at opt + 112 + 14*8 = opt + 224)
    std::memcpy(pe.data() + opt + 224, &text_rva, 4);
    std::memcpy(pe.data() + opt + 228, &cli_size, 4);
    // Section header .text at opt + 240
    const Id sec = opt + 240;
    std::memcpy(pe.data() + sec, ".text", 5);
    const Id vsize = static_cast<Id>(meta_off + meta.size());
    const Id raw_ptr = 0x200;
    const Id sec_chars = 0x60000020u;
    std::memcpy(pe.data() + sec + 8, &vsize, 4);
    std::memcpy(pe.data() + sec + 12, &text_rva, 4);
    std::memcpy(pe.data() + sec + 16, &raw_size, 4);
    std::memcpy(pe.data() + sec + 20, &raw_ptr, 4);
    std::memcpy(pe.data() + sec + 36, &sec_chars, 4);
    std::memcpy(pe.data() + raw_ptr, text.data(), text.size());
    return pe;
}

ManagedSite make_site(const InstantiationTable& table, ManagedOp op, Id il_offset,
                      const ManagedBinding& binding, Id source = 0) {
    ManagedSite site{};
    site.op = op;
    site.il_offset = il_offset;
    site.source = source;
    site.binding = binding;
    site.result = binding.value;
    site.destination = binding.value.kind == Kind::Void ? 0u : source;
    const bool has_owner = binding.owner.kind != Kind::Void;
    site.count = static_cast<Id>(binding.parameters.size()) + (has_owner ? 1u : 0u);
    Id slot = source;
    const auto maybe_root = [&](ValueType v) {
        if (v.kind == Kind::Ref || v.kind == Kind::ByRef || v.kind == Kind::Value) {
            site.roots.push_back(Root{slot, v});
        }
        ++slot;
    };
    if (has_owner) {
        maybe_root(binding.owner);
    }
    for (const auto& p : binding.parameters) {
        maybe_root(p);
    }
    (void)table;
    return site;
}

void test_tags_and_descriptors() {
    check(tracing_service_tag(TracingService::None) == 0u, "None tag must be 0");
    check(tracing_service_from_tag(0u) == TracingService::None, "0 tag must map to None");
    check(!is_tracing_service_tag(0u), "0 is not a tracing service tag");
    check(!is_tracing_service_tag(0x80000001u), "LifetimeOp tag must not match tracing");
    check(!is_tracing_service_tag(0x80000101u), "LifetimeService tag must not match tracing");
    check(!is_tracing_service_tag(0x80000200u), "Base 0x80000200 must not match tracing");
    check(!is_tracing_service_tag(0x80000219u), "Out-of-range 0x80000219 must not match tracing");
    check(!is_tracing_service_tag(0x00000001u), "Ordinary Service tag must not match tracing");
    check(tracing_service_tag(static_cast<TracingService>(25u)) == 0u, "Out-of-range enum must return 0");

    for (std::uint32_t i = 1u; i <= 24u; ++i) {
        const auto svc = static_cast<TracingService>(i);
        const auto tag = tracing_service_tag(svc);
        check(tag == (0x80000200u | i), "Unexpected tracing tag encoding");
        check((tag & lifetime_service_flag) != 0u, "Tracing tag must carry lifetime_service_flag");
        check(!is_lifetime_service_tag(tag), "Tracing tag must be disjoint from LifetimeService");
        check(is_tracing_service_tag(tag), "is_tracing_service_tag failed");
        check(tracing_service_from_tag(tag) == svc, "tracing_service_from_tag round-trip failed");

        const auto& desc = describe_tracing_service(svc);
        check(desc.service == svc, "Descriptor service mismatch");
        check(desc.boundary == LifetimeBoundary::PlatformEventTracing, "Descriptor boundary mismatch");
        check(!desc.default_authorized, "Tracing services must NEVER be default_authorized");
        const bool expected_public = i >= 20u && i <= 22u;
        check(desc.caller_restricted == !expected_public, "Descriptor caller_restricted mismatch");
        const bool expected_write_last =
            svc == TracingService::TryGetTracingSwitch ||
            svc == TracingService::EtwRegister ||
            svc == TracingService::EnterEventListenersLock;
        check(desc.writes_last_argument == expected_write_last, "Descriptor writes_last_argument mismatch");
    }
    check(describe_tracing_service(static_cast<TracingService>(99u)).service == TracingService::None,
          "Out-of-range descriptor must return None");
}

void test_guid_and_metadata(const CliImage& core_img) {
    struct GuidCase {
        std::u16string_view name;
        std::string_view expected_hex;
    };
    // Cross-checked bit-for-bit against .NET 10.0.14 EventSource::GenerateGuidFromName(name.ToUpperInvariant()).
    constexpr GuidCase cases[] = {
        {u"System.Buffers.ArrayPoolEventSource", "b8b26608ef5cb95d26120c0ffd814a44"},
        {u"SYSTEM.BUFFERS.ARRAYPOOLEVENTSOURCE", "b8b26608ef5cb95d26120c0ffd814a44"},
        {u"Test.Source", "e82217797b0e3e5b9c3d82f64a411dc9"},
        {u"TEST.SOURCE", "e82217797b0e3e5b9c3d82f64a411dc9"},
        {u"a", "b4355301d641995d07c3a140d76d05e3"},
        {u"A", "b4355301d641995d07c3a140d76d05e3"},
        {u"", "6cee45445afd155b047a5866ffa76aa6"},
    };
    for (const auto& c : cases) {
        const auto guid = event_source_guid_from_name(c.name.data(), c.name.size());
        const auto hex = to_hex(guid.data(), guid.size());
        check(hex == c.expected_hex, "EventSource v5 GUID mismatch vs .NET 10.0.14");
    }

    // Verify build_provider_metadata matches CoreLib FieldRVA 0x040025c2 (I_00245B68) bit-exact!
    std::vector<std::uint8_t> meta;
    const std::u16string_view apes_name = u"System.Buffers.ArrayPoolEventSource";
    check(build_provider_metadata(apes_name.data(), apes_name.size(), meta),
          "build_provider_metadata failed for ArrayPoolEventSource");
    check(meta.size() == 38u, "Expected 38-byte ArrayPoolEventSource provider metadata");

    const auto& tables = core_img.tables();
    bool found_rva = false;
    for (Id r = 1; r <= tables.rows(29); ++r) {
        const Id row = 0x1d000000u | r;
        if ((0x04000000u | tables.column(row, 1)) == 0x040025c2u) {
            const Id rva = tables.column(row, 0);
            const Bytes core_meta = core_img.pe().at_rva(rva, 38u);
            check(core_meta.size == meta.size() &&
                  std::memcmp(core_meta.data, meta.data(), meta.size()) == 0,
                  "build_provider_metadata bytes differ from CoreLib I_00245B68");
            found_rva = true;
            break;
        }
    }
    check(found_rva, "Missing CoreLib FieldRVA 0x040025c2");

    // Multi-byte UTF-8 + surrogate pair + negative controls (unpaired surrogates & cap).
    const char16_t utf16_valid[] = {u'A', 0x00e9u, 0x4e2du, 0xd83du, 0xde00u};
    check(build_provider_metadata(utf16_valid, 5u, meta), "Valid UTF-16 metadata failed");
    check(meta.size() == 2u + 1u + 2u + 3u + 4u + 1u, "Unexpected UTF-8 encoded metadata size");
    check(meta[0] == 13u && meta[1] == 0u && meta.back() == 0u, "Bad metadata header/NUL");

    const char16_t bad_high[] = {u'A', 0xd800u};
    check(!build_provider_metadata(bad_high, 2u, meta) && meta.empty(),
          "Unpaired high surrogate must fail");
    const char16_t bad_low[] = {0xdc00u, u'A'};
    check(!build_provider_metadata(bad_low, 2u, meta) && meta.empty(),
          "Unpaired low surrogate must fail");
    check(!build_provider_metadata(apes_name.data(), apes_name.size(), meta, 16u) && meta.empty(),
          "Exceeding max_bytes must fail");
    check(!build_provider_metadata(nullptr, 1u, meta), "Null pointer with non-zero len must fail");
    check(build_provider_metadata(nullptr, 0u, meta) && meta.size() == 3u &&
          meta[0] == 3u && meta[1] == 0u && meta[2] == 0u,
          "Empty provider name must produce 3-byte metadata");

    // ArrayPool implicit event IDs & levels.
    check(array_pool_implicit_event_id(0x060039e0u) == 1u && array_pool_implicit_level(0x060039e0u) == 5u,
          "BufferRented implicit id/level mismatch");
    check(array_pool_implicit_event_id(0x060039e1u) == 2u && array_pool_implicit_level(0x060039e1u) == 4u,
          "BufferAllocated implicit id/level mismatch");
    check(array_pool_implicit_event_id(0x060039e5u) == 6u && array_pool_implicit_level(0x060039e5u) == 4u,
          "BufferDropped implicit id/level mismatch");
    check(array_pool_implicit_event_id(0x06009b15u) == 0u && array_pool_implicit_level(0x06009b15u) == 0u,
          "Non-ArrayPool method must have implicit id/level 0");
}

void test_classification_and_refusals(const BindingScope& scope, Id core_img, Id spoof_img) {
    struct DirectCase {
        Id caller;
        Id target;
        TracingService service;
        bool standalone;
    };
    constexpr DirectCase cases[] = {
        {0x06009b6eu, 0x06000c0eu, TracingService::TryGetTracingSwitch, true},
        {0x06009af8u, 0x06000c0eu, TracingService::TryGetTracingSwitch, true},
        {0x06009afau, 0x06000c0eu, TracingService::TryGetTracingSwitch, true},
        {0x06009b31u, 0x06009b56u, TracingService::ValidateEventSourceSettings, true},
        {0x06009b12u, 0x06009b56u, TracingService::ValidateEventSourceSettings, true},
        {0x06009b5du, 0x06009b34u, TracingService::EventSourceGuidFromName, true},
        {0x06009b32u, 0x060021d1u, TracingService::ValidateEventSourceInitArgs, false},
        {0x06009b32u, 0x06009b6au, TracingService::InitializeProviderMetadata, true},
        {0x06009b32u, 0x06009b95u, TracingService::IsProviderKindEnabled, false},
        {0x06009b32u, 0x06009b96u, TracingService::IsProviderKindEnabled, false},
        {0x06009b32u, 0x06000570u, TracingService::IsWindows8OrAbove, true},
        {0x06009ad6u, 0x06002b22u, TracingService::NewProviderWeakRef, false},
        {0x06009aa8u, 0x06002b22u, TracingService::NewProviderWeakRef, false},
        {0x06009adau, 0x06000177u, TracingService::EtwRegister, true},
        {0x06009adau, 0x060000e9u, TracingService::FormatTracingError, true},
        {0x06009adbu, 0x0600017au, TracingService::EtwUnregister, true},
        {0x06009b32u, 0x06009ad5u, TracingService::EventProviderSetInformationSpan, true},
        {0x06009aabu, 0x06009a87u, TracingService::EventPipeCreateProvider, true},
        {0x06009aacu, 0x06009a8au, TracingService::EventPipeDeleteProvider, true},
        {0x06009b32u, 0x06009ba6u, TracingService::RegisterEventSource, true},
        {0x06009b32u, 0x06009b55u, TracingService::ReportOutOfBandMessage, true},
        {0x06009b32u, 0x06009baau, TracingService::GetEventListenersLock, true},
        {0x06009ac8u, 0x06009baau, TracingService::GetEventListenersLock, true},
        {0x06009b32u, 0x06009b44u, TracingService::DoEventCommand, true},
        {0x06009b2du, 0x06009b49u, TracingService::EventSourceSendManifest, true},
        {0x06009affu, 0x06009afdu, TracingService::EventSourceIsEnabled, true},
        {0x06009b32u, 0x060039e0u, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x060039e1u, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x060039e5u, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x06009b15u, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x06009b16u, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x06009b17u, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x06009b18u, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x06009b19u, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x06009b1au, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x06009b1bu, TracingService::WriteEventScalars, true},
        {0x06009b32u, 0x06009b1cu, TracingService::WriteEventString, true},
        {0x06009b32u, 0x06003e36u, TracingService::EnterEventListenersLock, true},
        {0x06009ac8u, 0x06003e36u, TracingService::EnterEventListenersLock, true},
        {0x06009b32u, 0x06003e3bu, TracingService::ExitEventListenersLock, true},
        {0x06009ac8u, 0x06003e3bu, TracingService::ExitEventListenersLock, true},
    };

    for (const auto& c : cases) {
        const auto standalone = classify_tracing_service(scope, {core_img, c.target});
        if (c.standalone) {
            check(standalone == c.service, "Expected standalone tracing service match");
        } else {
            check(standalone == TracingService::None,
                  "Wrapper-projected-only slot must return None standalone");
        }
        check(classify_tracing_service_at(scope, {core_img, c.caller}, {core_img, c.target}) == c.service,
              "Expected classify_tracing_service_at match");

        // Wrong caller must fail for every caller-restricted service, succeed for public ones.
        const bool is_public = !describe_tracing_service(c.service).caller_restricted;
        const auto wrong_core = classify_tracing_service_at(scope, {core_img, 0x060006edu}, {core_img, c.target});
        const auto user_caller = classify_tracing_service_at(scope, {spoof_img, 0x06000001u}, {core_img, c.target});
        if (is_public) {
            check(wrong_core == c.service && user_caller == c.service,
                  "Public tracing service must allow any caller targeting CoreLib");
        } else {
            check(wrong_core == TracingService::None && user_caller == TracingService::None,
                  "Caller-restricted tracing service must reject unauthorized caller");
        }
    }

    // Spoofed non-CoreLib targets MUST NEVER classify.
    for (Id m = 0x06000001u; m <= 0x06000004u; ++m) {
        check(classify_tracing_service(scope, {spoof_img, m}) == TracingService::None,
              "Spoofed assembly method must never classify standalone");
        check(classify_tracing_service_at(scope, {core_img, 0x06009b32u}, {spoof_img, m}) == TracingService::None,
              "Spoofed assembly method must never classify with CoreLib caller");
    }

    // Strictly closed boundaries & refused tracing methods MUST remain None.
    constexpr Id refused_tokens[] = {
        // 11 refused EventPipeInternal session/write QCalls (0x06009a81..9a86, 9a88..9a89, 9a8b..9a8f)
        0x06009a81u, 0x06009a82u, 0x06009a83u, 0x06009a84u, 0x06009a85u, 0x06009a86u,
        0x06009a88u, 0x06009a89u, 0x06009a8bu, 0x06009a8cu, 0x06009a8du, 0x06009a8eu, 0x06009a8fu,
        // Raw Advapi32 P/Invokes (EventWriteTransfer, EventActivityIdControl, EnumerateTraceGuidsEx)
        0x06000176u, 0x06000179u, 0x0600017bu, 0x0600017cu, 0x0600019au, 0x0600019bu, 0x0600019cu,
        // [UnmanagedCallersOnly] callbacks
        0x06009ad9u, 0x06009aaau,
        // Unauthorized OS env / SR / COM / Pinning methods
        0x0600058au, 0x0600058bu, 0x06001f53u, 0x0600037au, 0x06000382u, 0x06007a9cu,
        // Virtual / Reflection EventSource methods
        0x06009b4eu, 0x06009b27u, 0x06009b28u, 0x06009b29u, 0x06009b2au,
    };
    for (const Id tok : refused_tokens) {
        check(classify_tracing_service(scope, {core_img, tok}) == TracingService::None,
              "Refused CoreLib method must not classify as TracingService");
        check(classify_tracing_service_at(scope, {core_img, 0x06009b32u}, {core_img, tok}) == TracingService::None,
              "Refused CoreLib method must not classify from EventSource::Initialize");
    }

    // is_tracing_finalizable_base boundary checks.
    check(is_tracing_finalizable_base(scope, {core_img, 0x020009aau}), "EventSource must be tracing base");
    check(is_tracing_finalizable_base(scope, {core_img, 0x02000313u}), "ArrayPoolEventSource must be tracing base");
    check(is_tracing_finalizable_base(scope, {core_img, 0x020009a2u}), "EventProvider must be tracing base");
    check(is_tracing_finalizable_base(scope, {core_img, 0x020009adu}), "OverrideEventProvider must be tracing base");
    check(!is_tracing_finalizable_base(scope, {core_img, 0x0200021du}), "WeakReference is not tracing base");
    check(!is_tracing_finalizable_base(scope, {core_img, 0x0200063eu}), "PinnedGCHandle must not be tracing base");
    check(!is_tracing_finalizable_base(scope, {core_img, 0x0200004bu}), "ComAwareWeakReference must not be tracing base");
    check(!is_tracing_finalizable_base(scope, {spoof_img, 0x02000002u}), "Spoofed EventSource must not be tracing base");
}

void test_wrappers_and_sites(InstantiationTable& table, LayoutTable& layouts,
                             const FrameworkInput& core_fw, Id core_img, Id spoof_img) {
    const auto mod = table.module_type(core_img);
    const auto& scope = table.scope();
    const auto& img = scope.image(core_img);

    // 1. Verify TracingLayouts
    const auto tl = verify_tracing_layouts(table, layouts);
    check(tl.event_source && tl.event_source_finalizer && tl.array_pool_event_source &&
          tl.event_provider && tl.event_provider_finalizer && tl.override_event_provider &&
          tl.etw_event_provider && tl.eventpipe_event_provider && tl.event_provider_impl &&
          tl.weak_ref_event_provider && tl.weak_ref_event_provider_finalizer &&
          tl.guid_type && tl.guid_size == 16u,
          "verify_tracing_layouts returned incomplete layout set");

    // 2. Verify all 6 wrapper projections decode cleanly with preserved offsets & EH boundaries.
    struct WrapperExpect {
        Id token;
        std::size_t il_size;
        std::size_t binding_count;
        bool has_locals;
    };
    constexpr WrapperExpect wrappers[] = {
        {0x06009b5du, 36u, 1u, false},
        {0x06009ad6u, 19u, 1u, false},
        {0x06009aa8u, 19u, 1u, false},
        {0x06009adau, 92u, 1u, false},
        {0x06009aabu, 67u, 1u, false},
        {0x06009b32u, 424u, 5u, true},
    };
    for (const auto& w : wrappers) {
        const auto caller = table.bind_method_in(mod, w.token);
        const auto proof = prove_tracing_wrapper(table, caller);
        check(proof.has_value(), "Expected TracingWrapperProof");
        check(proof->code.size() == w.il_size, "Projected IL length mismatch");
        check(proof->bindings.size() == w.binding_count, "Projected binding count mismatch");
        check(proof->has_locals() == w.has_locals, "Projected locals presence mismatch");
        if (w.has_locals) {
            check(proof->locals.size() == 11u &&
                  proof->locals[5] == table.primitive(0x08u) &&
                  proof->locals[6] == table.primitive(0x08u),
                  "0x06009b32 locals [5..6] must be overridden to int32");
        }

        const auto decoded = il::decode(proof->il());
        std::set<Id> offsets;
        for (const auto& ins : decoded) {
            offsets.insert(ins.il_offset);
            check(ins.code != il::Code::ConvU, "Projected tracing wrapper must not contain conv.u");
            if (ins.code == il::Code::Ldftn) {
                check(w.token == 0x06009b32u && ins.operand == 0x06009b6fu,
                      "Only managed Func<EventSource> delegate ldftn is permitted");
            }
        }
        // Verify EH clause boundaries remain exact instruction boundaries.
        const auto raw_body = img.body(w.token);
        for (const auto& c : raw_body.clauses) {
            check(offsets.count(c.try_offset) == 1u, "EH try_offset must land on instruction boundary");
            check(offsets.count(c.handler_offset) == 1u, "EH handler_offset must land on instruction boundary");
        }

        // Verify every projected binding passes valid_tracing_service_site and rejects tampers!
        for (const auto& wb : proof->bindings) {
            check(offsets.count(wb.offset) == 1u, "Projected binding offset not on instruction boundary");
            const auto lookup = proof->binding(wb.op, wb.token, wb.offset);
            check(lookup.has_value() && lookup->service == wb.binding.service,
                  "TracingWrapperProof::binding lookup failed");

            const auto site = make_site(table, wb.op, wb.offset, wb.binding);
            check(valid_tracing_service_site(table, caller, site),
                  "Projected wrapper site failed valid_tracing_service_site");

            // Negative tamper 1: wrong IL offset.
            auto bad_off = site;
            bad_off.il_offset += 1u;
            check(!valid_tracing_service_site(table, caller, bad_off),
                  "Tampered IL offset must be rejected");

            // Negative tamper 2: flipped writes_last_argument.
            auto bad_wla = site;
            bad_wla.binding.writes_last_argument = !bad_wla.binding.writes_last_argument;
            check(!valid_tracing_service_site(table, caller, bad_wla),
                  "Tampered writes_last_argument must be rejected");

            // Negative tamper 3: dropped GC root (when roots exist).
            if (!site.roots.empty()) {
                auto bad_root = site;
                bad_root.roots.pop_back();
                check(!valid_tracing_service_site(table, caller, bad_root),
                      "Missing GC root must be rejected");
                auto dup_root = site;
                dup_root.roots.push_back(site.roots.front());
                check(!valid_tracing_service_site(table, caller, dup_root),
                      "Duplicate GC root must be rejected");
            }

            // Negative tamper 4: stray binding flags (host_callback / readonly_receiver / delegate).
            auto bad_flag = site;
            bad_flag.binding.host_callback = true;
            check(!valid_tracing_service_site(table, caller, bad_flag),
                  "Tampered host_callback flag must be rejected");

            // Negative tamper 5: wrong destination slot.
            auto bad_dest = site;
            bad_dest.destination = site.destination + 1u;
            check(!valid_tracing_service_site(table, caller, bad_dest),
                  "Tampered destination slot must be rejected");

            // Negative tamper 6: wrong ManagedOp.
            auto bad_op = site;
            bad_op.op = ManagedOp::CallVirt;
            check(!valid_tracing_service_site(table, caller, bad_op),
                  "CallVirt on wrapper-projected static/direct site must be rejected");
        }
    }

    // Non-wrapper CoreLib method & spoofed assembly method must return std::nullopt.
    check(!prove_tracing_wrapper(table, table.bind_method_in(mod, 0x06009b6eu)).has_value(),
          "Non-wrapper CoreLib method must not return TracingWrapperProof");
    const auto spoof_mod = table.module_type(spoof_img);
    check(!prove_tracing_wrapper(table, table.bind_method_in(spoof_mod, 0x06000001u)).has_value(),
          "Spoofed assembly method must not return TracingWrapperProof");

    // 3. Verify non-projected caller-restricted CoreLib sites pass valid_tracing_service_site.
    auto check_direct = [&](Id caller_tok, Id il_off, Id target_tok, TracingService svc,
                            ValueType owner, std::vector<ValueType> params, ValueType result,
                            bool writes_last = false) {
        const auto caller = table.bind_method_in(mod, caller_tok);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, target_tok);
        b.service = tracing_service_tag(svc);
        b.owner = owner;
        b.parameters = std::move(params);
        b.value = result;
        b.writes_last_argument = writes_last;
        const auto site = make_site(table, ManagedOp::Call, il_off, b);
        check(valid_tracing_service_site(table, caller, site),
              "Direct tracing service site failed valid_tracing_service_site");

        auto bad_off = site;
        bad_off.il_offset = il_off + 2u;
        check(!valid_tracing_service_site(table, caller, bad_off),
              "Direct site with wrong offset must be rejected");

        auto bad_caller = table.bind_method_in(mod, 0x060006edu);
        check(!valid_tracing_service_site(table, bad_caller, site),
              "Direct site with wrong caller must be rejected");
    };

    const ValueType str_v{Kind::Ref, table.primitive(0x0eu)};
    const ValueType obj_v{Kind::Ref, table.primitive(0x1cu)};
    const ValueType bool_v{Kind::I32, table.primitive(0x02u)};
    const ValueType i32_v{Kind::I32, table.primitive(0x08u)};
    const ValueType u32_v{Kind::I32, table.primitive(0x09u)};
    const ValueType i64_v{Kind::I64, table.primitive(0x0au)};
    const ValueType nint_v{Kind::NativeInt, table.primitive(0x18u)};
    const ValueType byref_bool_v{Kind::ByRef, table.primitive(0x02u)};
    const ValueType es_v{Kind::Ref, tl.event_source};
    const ValueType settings_v{Kind::I32, table.bind_type_in(mod, 0x020009b1u)};
    const ValueType cmd_args_v{Kind::Ref, table.bind_type_in(mod, 0x020009b4u)};
    const ValueType byte_arr_v{Kind::Ref, table.szarray(table.primitive(0x05u))};

    check_direct(0x06009b6eu, 0x07u, 0x06000c0eu, TracingService::TryGetTracingSwitch,
                 {}, {str_v, byref_bool_v}, bool_v, true);
    check_direct(0x06009af8u, 0x07u, 0x06000c0eu, TracingService::TryGetTracingSwitch,
                 {}, {str_v, byref_bool_v}, bool_v, true);
    check_direct(0x06009afau, 0x07u, 0x06000c0eu, TracingService::TryGetTracingSwitch,
                 {}, {str_v, byref_bool_v}, bool_v, true);
    check_direct(0x06009b31u, 0x25u, 0x06009b56u, TracingService::ValidateEventSourceSettings,
                 {}, {settings_v}, settings_v);
    check_direct(0x06009b12u, 0x25u, 0x06009b56u, TracingService::ValidateEventSourceSettings,
                 {}, {settings_v}, settings_v);
    check_direct(0x06009b32u, 0x7bu, 0x06009b6au, TracingService::InitializeProviderMetadata,
                 es_v, {}, {});
    check_direct(0x06009b32u, 0xb9u, 0x06000570u, TracingService::IsWindows8OrAbove,
                 {}, {}, bool_v);
    check_direct(0x06009adau, 0x49u, 0x060000e9u, TracingService::FormatTracingError,
                 {}, {i32_v}, str_v);
    check_direct(0x06009adbu, 0x0eu, 0x0600017au, TracingService::EtwUnregister,
                 {}, {i64_v}, u32_v);
    check_direct(0x06009aacu, 0x0eu, 0x06009a8au, TracingService::EventPipeDeleteProvider,
                 {}, {nint_v}, {});
    check_direct(0x06009b32u, 0x109u, 0x06009ba6u, TracingService::RegisterEventSource,
                 {}, {es_v}, {});
    check_direct(0x06009b32u, 0x158u, 0x06009baau, TracingService::GetEventListenersLock,
                 {}, {}, obj_v);
    check_direct(0x06009ac8u, 0x14u, 0x06009baau, TracingService::GetEventListenersLock,
                 {}, {}, obj_v);
    check_direct(0x06009b32u, 0x178u, 0x06009b44u, TracingService::DoEventCommand,
                 es_v, {cmd_args_v}, {});
    check_direct(0x06009b2du, 0x1cu, 0x06009b49u, TracingService::EventSourceSendManifest,
                 es_v, {byte_arr_v}, {});
    check_direct(0x06009b32u, 0x166u, 0x06003e36u, TracingService::EnterEventListenersLock,
                 {}, {obj_v, byref_bool_v}, {}, true);
    check_direct(0x06009ac8u, 0x1fu, 0x06003e36u, TracingService::EnterEventListenersLock,
                 {}, {obj_v, byref_bool_v}, {}, true);
    check_direct(0x06009b32u, 0x1a1u, 0x06003e3bu, TracingService::ExitEventListenersLock,
                 {}, {obj_v}, {}, false);
    check_direct(0x06009ac8u, 0x3bu, 0x06003e3bu, TracingService::ExitEventListenersLock,
                 {}, {obj_v}, {}, false);

    // Flipped writes_last_argument on Enter/ExitEventListenersLock must be rejected.
    {
        const auto caller = table.bind_method_in(mod, 0x06009b32u);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06003e36u);
        b.service = tracing_service_tag(TracingService::EnterEventListenersLock);
        b.parameters = {obj_v, byref_bool_v};
        b.writes_last_argument = false;
        const auto bad_site = make_site(table, ManagedOp::Call, 0x166u, b);
        check(!valid_tracing_service_site(table, caller, bad_site),
              "EnterEventListenersLock without writes_last_argument must be rejected");

        ManagedBinding bx{};
        bx.symbol = table.bind_method(caller, 0x06003e3bu);
        bx.service = tracing_service_tag(TracingService::ExitEventListenersLock);
        bx.parameters = {obj_v};
        bx.writes_last_argument = true;
        const auto bad_exit = make_site(table, ManagedOp::Call, 0x1a1u, bx);
        check(!valid_tracing_service_site(table, caller, bad_exit),
              "ExitEventListenersLock with writes_last_argument must be rejected");
    }

    // 4. Verify public-callable services (EventSourceIsEnabled, WriteEventScalars, WriteEventString),
    // including subclass receiver ArrayPoolEventSource -> EventSource::WriteEvent!
    {
        // 0x06009aff (EventSource::IsEnabled(lvl,kw,ch)) calls 0x06009afd at IL_0001.
        const auto caller = table.bind_method_in(mod, 0x06009affu);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06009afdu);
        b.service = tracing_service_tag(TracingService::EventSourceIsEnabled);
        b.owner = es_v;
        b.value = bool_v;
        const auto site = make_site(table, ManagedOp::Call, 0x01u, b);
        check(valid_tracing_service_site(table, caller, site),
              "EventSourceIsEnabled site failed validation");
        // Subclass receiver root (ArrayPoolEventSource deriving from EventSource) must pass!
        auto sub_site = site;
        sub_site.roots[0].value = ValueType{Kind::Ref, tl.array_pool_event_source};
        check(valid_tracing_service_site(table, caller, sub_site),
              "Subclass receiver root on EventSourceIsEnabled must pass");
        // Unrelated class root (System.String) must FAIL!
        auto bad_root_type = site;
        bad_root_type.roots[0].value = str_v;
        check(!valid_tracing_service_site(table, caller, bad_root_type),
              "Unrelated receiver root type on EventSourceIsEnabled must be rejected");
        // Non-zero receiver_type on ManagedOp::Call must FAIL!
        auto bad_call_recv = site;
        bad_call_recv.binding.receiver_type = tl.array_pool_event_source;
        check(!valid_tracing_service_site(table, caller, bad_call_recv),
              "Non-zero receiver_type on Call must be rejected");
        // Mismatched opcode (CallVirt when raw IL has Call) must FAIL!
        auto bad_op = site;
        bad_op.op = ManagedOp::CallVirt;
        check(!valid_tracing_service_site(table, caller, bad_op),
              "CallVirt when IL has Call must be rejected");
    }
    {
        // 0x060039e2 (ArrayPoolEventSource::BufferReturned) calls 0x06009b18 (WriteEvent(int,int,int,int)) at IL_0005.
        const auto caller = table.bind_method_in(mod, 0x060039e2u);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06009b18u);
        b.service = tracing_service_tag(TracingService::WriteEventScalars);
        b.owner = es_v;
        b.parameters = {i32_v, i32_v, i32_v, i32_v};
        const auto site = make_site(table, ManagedOp::Call, 0x05u, b);
        check(valid_tracing_service_site(table, caller, site),
              "WriteEventScalars (0x06009b18) site failed validation");
        // Subclass receiver root ArrayPoolEventSource must pass!
        auto sub_site = site;
        sub_site.roots[0].value = ValueType{Kind::Ref, tl.array_pool_event_source};
        check(valid_tracing_service_site(table, caller, sub_site),
              "Subclass receiver root on WriteEventScalars must pass");
        // Tampered readonly_byref on argument must FAIL!
        auto bad_ro = site;
        bad_ro.binding.parameters[0].readonly_byref = true;
        check(!valid_tracing_service_site(table, caller, bad_ro),
              "Tampered readonly_byref on WriteEventScalars must be rejected");
    }
    // 5. Verify cross-assembly user subclass calling EventSource::IsEnabled (CallVirt with
    // subclass receiver_type), WriteEvent(int, long) (Call), and WriteEvent(int, string) (CallVirt).
    {
        // Build a minimal user PE32+ with AssemblyRef("System.Private.CoreLib"),
        // TypeRef("System.Diagnostics.Tracing.EventSource"), UserSource : EventSource,
        // and 3 MemberRefs calling 0x06009afd (Callvirt), 0x06009b19 (Call), 0x06009b1c (Callvirt).
        std::vector<std::uint8_t> str{0};
        std::vector<std::uint8_t> blb{0};
        auto add_str = [&](std::string_view text) {
            if (text.empty()) return Id{0};
            const auto pos = static_cast<Id>(str.size());
            str.insert(str.end(), text.begin(), text.end());
            str.push_back(0);
            return pos;
        };
        auto add_blob = [&](std::initializer_list<std::uint8_t> data) {
            const auto pos = static_cast<Id>(blb.size());
            blb.push_back(static_cast<std::uint8_t>(data.size()));
            blb.insert(blb.end(), data.begin(), data.end());
            return pos;
        };
        auto put = [](std::vector<std::uint8_t>& out, std::uint64_t v, std::size_t n) {
            for (std::size_t i = 0; i < n; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        };
        auto pad4 = [](std::vector<std::uint8_t>& out) {
            while (out.size() % 4) out.push_back(0);
        };

        const Id s_mod = add_str("UserTrace.dll");
        const Id s_asm = add_str("UserTrace");
        const Id s_core = add_str("System.Private.CoreLib");
        const Id s_mod_t = add_str("<Module>");
        const Id s_tr_ns = add_str("System.Diagnostics.Tracing");
        const Id s_es = add_str("EventSource");
        const Id s_user_ns = add_str("UserTrace");
        const Id s_user_src = add_str("MySource");
        const Id s_emit = add_str("Emit");
        const Id s_is_en = add_str("IsEnabled");
        const Id s_we = add_str("WriteEvent");

        const Id b_emit = add_blob({0x20, 0x00, 0x01});
        const Id b_is_en = add_blob({0x20, 0x00, 0x02});
        const Id b_we_i64 = add_blob({0x20, 0x02, 0x01, 0x08, 0x0a});
        const Id b_we_str = add_blob({0x20, 0x02, 0x01, 0x08, 0x0e});
        const Id b_pkt = add_blob({0x7c, 0xec, 0x85, 0xd7, 0xbe, 0xa7, 0x79, 0x8e});
        pad4(str);
        pad4(blb);

        // Method body at body_off:
        // IL_0000: ldarg.0 (02)
        // IL_0001: callvirt 0x0a000001 [EventSource::IsEnabled()] (6f 01 00 00 0a)
        // IL_0006: pop (26)
        // IL_0007: ldarg.0 (02); ldc.i4.1 (17); ldc.i4.2 (18); conv.i8 (6a); call 0x0a000002 (28 02 00 00 0a)
        // IL_0010: ldarg.0 (02); ldc.i4.2 (18); ldnull (14); callvirt 0x0a000003 (6f 03 00 00 0a)
        // IL_0018: ret (2a)
        const std::uint8_t il[] = {
            0x02u, 0x6fu, 0x01u, 0x00u, 0x00u, 0x0au, 0x26u,
            0x02u, 0x17u, 0x18u, 0x6au, 0x28u, 0x02u, 0x00u, 0x00u, 0x0au,
            0x02u, 0x18u, 0x14u, 0x6fu, 0x03u, 0x00u, 0x00u, 0x0au,
            0x2au
        };
        const Id text_rva = 0x2000;
        const Id body_off = 0x80;
        const Id body_rva = text_rva + body_off;
        const Id meta_off = 0x100;
        const Id meta_rva = text_rva + meta_off;

        std::vector<std::uint8_t> tbl;
        put(tbl, 0, 4);
        tbl.push_back(2); tbl.push_back(0); tbl.push_back(0); tbl.push_back(1);
        const std::uint64_t valid =
            (1ull << 0) | (1ull << 1) | (1ull << 2) | (1ull << 6) |
            (1ull << 10) | (1ull << 32) | (1ull << 35);
        put(tbl, valid, 8);
        put(tbl, 0, 8);
        put(tbl, 1, 4);  // Module (0)
        put(tbl, 1, 4);  // TypeRef (1): EventSource
        put(tbl, 2, 4);  // TypeDef (2): <Module>, MySource
        put(tbl, 1, 4);  // MethodDef (6): Emit
        put(tbl, 3, 4);  // MemberRef (10): IsEnabled, WriteEvent(i32,i64), WriteEvent(i32,str)
        put(tbl, 1, 4);  // Assembly (32)
        put(tbl, 1, 4);  // AssemblyRef (35): CoreLib

        // Module
        put(tbl, 0, 2); put(tbl, s_mod, 2); put(tbl, 1, 2); put(tbl, 0, 2); put(tbl, 0, 2);
        // TypeRef[1]: ResolutionScope = AssemblyRef[1] ((1 << 2) | 2 = 6)
        put(tbl, 6, 2); put(tbl, s_es, 2); put(tbl, s_tr_ns, 2);
        // TypeDef[1]: <Module>
        put(tbl, 0, 4); put(tbl, s_mod_t, 2); put(tbl, 0, 2); put(tbl, 0, 2); put(tbl, 1, 2); put(tbl, 1, 2);
        // TypeDef[2]: MySource extends TypeRef[1] ((1 << 2) | 1 = 5)
        put(tbl, 0x00100001u, 4); put(tbl, s_user_src, 2); put(tbl, s_user_ns, 2);
        put(tbl, 5, 2); put(tbl, 1, 2); put(tbl, 1, 2);
        // MethodDef[1]: Emit
        put(tbl, body_rva, 4); put(tbl, 0, 2); put(tbl, 0x0086u, 2);
        put(tbl, s_emit, 2); put(tbl, b_emit, 2); put(tbl, 1, 2);
        // MemberRef[1..3]: Class = TypeRef[1] ((1 << 3) | 1 = 9)
        put(tbl, 9, 2); put(tbl, s_is_en, 2); put(tbl, b_is_en, 2);
        put(tbl, 9, 2); put(tbl, s_we, 2); put(tbl, b_we_i64, 2);
        put(tbl, 9, 2); put(tbl, s_we, 2); put(tbl, b_we_str, 2);
        // Assembly
        put(tbl, 0x8004u, 4); put(tbl, 1, 2); put(tbl, 0, 2); put(tbl, 0, 2); put(tbl, 0, 2);
        put(tbl, 0, 4); put(tbl, 0, 2); put(tbl, s_asm, 2); put(tbl, 0, 2);
        // AssemblyRef[1]: System.Private.CoreLib 10.0.0.0, PublicKeyToken=7cec85d7bea7798e
        put(tbl, 10, 2); put(tbl, 0, 2); put(tbl, 0, 2); put(tbl, 0, 2);
        put(tbl, 0, 4); put(tbl, b_pkt, 2); put(tbl, s_core, 2); put(tbl, 0, 2); put(tbl, 0, 2);
        pad4(tbl);

        std::vector<std::uint8_t> guids(16, 0x33u);
        std::vector<std::uint8_t> meta;
        put(meta, 0x424a5342u, 4); put(meta, 1, 2); put(meta, 1, 2); put(meta, 0, 4);
        put(meta, 12, 4);
        const char ver[12] = "v4.0.30319\0";
        meta.insert(meta.end(), ver, ver + 12);
        put(meta, 0, 2); put(meta, 4, 2);
        struct St { const char* name; const std::vector<std::uint8_t>* bytes; };
        const St sts[] = {{"#~", &tbl}, {"#Strings", &str}, {"#GUID", &guids}, {"#Blob", &blb}};
        std::vector<std::size_t> off_pos;
        for (const auto& s : sts) {
            off_pos.push_back(meta.size());
            put(meta, 0, 4); put(meta, s.bytes->size(), 4);
            meta.insert(meta.end(), s.name, s.name + std::strlen(s.name) + 1);
            pad4(meta);
        }
        for (std::size_t i = 0; i < 4; ++i) {
            const auto off = static_cast<Id>(meta.size());
            std::memcpy(meta.data() + off_pos[i], &off, 4);
            meta.insert(meta.end(), sts[i].bytes->begin(), sts[i].bytes->end());
        }
        pad4(meta);

        std::vector<std::uint8_t> text(meta_off + meta.size(), 0);
        const Id cli_size = 72;
        const Id cli_flags = 1;
        std::memcpy(text.data(), &cli_size, 4);
        text[4] = 2; text[6] = 5;
        std::memcpy(text.data() + 8, &meta_rva, 4);
        const auto meta_size = static_cast<Id>(meta.size());
        std::memcpy(text.data() + 12, &meta_size, 4);
        std::memcpy(text.data() + 16, &cli_flags, 4);
        text[body_off] = static_cast<std::uint8_t>((sizeof(il) << 2) | 2u);
        std::memcpy(text.data() + body_off + 1, il, sizeof(il));
        std::memcpy(text.data() + meta_off, meta.data(), meta.size());

        const Id file_align = 0x200;
        const Id raw_size = static_cast<Id>((text.size() + file_align - 1) & ~(file_align - 1));
        text.resize(raw_size, 0);
        std::vector<std::uint8_t> user_pe(0x200 + raw_size, 0);
        user_pe[0] = 'M'; user_pe[1] = 'Z';
        const Id pe_off = 0x80;
        std::memcpy(user_pe.data() + 0x3c, &pe_off, 4);
        user_pe[pe_off] = 'P'; user_pe[pe_off + 1] = 'E';
        const std::uint16_t machine = 0x8664u, sections = 1, opt_size = 240, chars = 0x2022u;
        std::memcpy(user_pe.data() + pe_off + 4, &machine, 2);
        std::memcpy(user_pe.data() + pe_off + 6, &sections, 2);
        std::memcpy(user_pe.data() + pe_off + 20, &opt_size, 2);
        std::memcpy(user_pe.data() + pe_off + 22, &chars, 2);
        const Id opt = pe_off + 24;
        const std::uint16_t magic = 0x20bu;
        const Id sec_align = 0x2000, img_size = 0x4000, hdr_size = 0x200, num_rvas = 16;
        std::memcpy(user_pe.data() + opt, &magic, 2);
        std::memcpy(user_pe.data() + opt + 32, &sec_align, 4);
        std::memcpy(user_pe.data() + opt + 36, &file_align, 4);
        std::memcpy(user_pe.data() + opt + 56, &img_size, 4);
        std::memcpy(user_pe.data() + opt + 60, &hdr_size, 4);
        std::memcpy(user_pe.data() + opt + 108, &num_rvas, 4);
        std::memcpy(user_pe.data() + opt + 224, &text_rva, 4);
        std::memcpy(user_pe.data() + opt + 228, &cli_size, 4);
        const Id sec = opt + 240;
        std::memcpy(user_pe.data() + sec, ".text", 5);
        const Id vsize = static_cast<Id>(meta_off + meta.size()), raw_ptr = 0x200, sec_chars = 0x60000020u;
        std::memcpy(user_pe.data() + sec + 8, &vsize, 4);
        std::memcpy(user_pe.data() + sec + 12, &text_rva, 4);
        std::memcpy(user_pe.data() + sec + 16, &raw_size, 4);
        std::memcpy(user_pe.data() + sec + 20, &raw_ptr, 4);
        std::memcpy(user_pe.data() + sec + 36, &sec_chars, 4);
        std::memcpy(user_pe.data() + raw_ptr, text.data(), text.size());

        CliImage user_img(view(user_pe));
        const BindingScope user_scope({&user_img, &core_fw.image()}, {&core_fw});
        InstantiationTable utable(user_scope);
        const auto umod = utable.module_type(0u);
        const auto ucore = *user_scope.core_library();
        const auto ucore_mod = utable.module_type(ucore);
        const auto ues = utable.bind_type_in(ucore_mod, 0x020009aau);
        const auto umy = utable.bind_type_in(umod, 0x02000002u);
        const auto uemit = utable.bind_method_in(umod, 0x06000001u);

        // 5a. CallVirt IsEnabled() with subclass receiver_type = MySource
        {
            ManagedBinding b{};
            b.symbol = utable.bind_method(uemit, 0x0a000001u);
            b.service = tracing_service_tag(TracingService::EventSourceIsEnabled);
            b.owner = {Kind::Ref, ues};
            b.receiver_type = umy;
            b.value = {Kind::I32, utable.primitive(0x02u)};
            auto site = make_site(utable, ManagedOp::CallVirt, 0x01u, b);
            site.roots[0].value = {Kind::Ref, umy};
            check(valid_tracing_service_site(utable, uemit, site),
                  "Cross-assembly CallVirt EventSourceIsEnabled with subclass receiver_type failed");
            auto bad_recv = site;
            bad_recv.binding.receiver_type = utable.primitive(0x0eu);  // System.String
            check(!valid_tracing_service_site(utable, uemit, bad_recv),
                  "CallVirt with unrelated receiver_type must be rejected");
        }
        // 5b. Call WriteEvent(int32, int64) via cross-assembly MemberRef, with Family-tightened owner = MySource
        {
            ManagedBinding b{};
            b.symbol = utable.bind_method(uemit, 0x0a000002u);
            b.service = tracing_service_tag(TracingService::WriteEventScalars);
            b.owner = {Kind::Ref, umy};
            b.parameters = {{Kind::I32, utable.primitive(0x08u)}, {Kind::I64, utable.primitive(0x0au)}};
            auto site = make_site(utable, ManagedOp::Call, 0x0bu, b);
            check(valid_tracing_service_site(utable, uemit, site),
                  "Cross-assembly Family-tightened WriteEventScalars (i64) failed");
            auto bad_owner = site;
            bad_owner.binding.owner = {Kind::Ref, utable.primitive(0x0eu)};
            bad_owner.roots[0].value = bad_owner.binding.owner;
            check(!valid_tracing_service_site(utable, uemit, bad_owner),
                  "Unrelated owner on Family WriteEventScalars must be rejected");
        }
        // 5c. CallVirt WriteEvent(int32, string) with Family-tightened owner = MySource & null string
        {
            ManagedBinding b{};
            b.symbol = utable.bind_method(uemit, 0x0a000003u);
            b.service = tracing_service_tag(TracingService::WriteEventString);
            b.owner = {Kind::Ref, umy};
            b.receiver_type = umy;
            b.parameters = {{Kind::I32, utable.primitive(0x08u)}, {Kind::Ref, utable.primitive(0x0eu)}};
            auto site = make_site(utable, ManagedOp::CallVirt, 0x13u, b);
            site.roots[1].value = {Kind::Ref, 0u};  // ldnull
            check(valid_tracing_service_site(utable, uemit, site),
                  "Cross-assembly Family-tightened CallVirt WriteEventString with null string failed");
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Usage: tracing_services_test <framework_dir>");
        const std::filesystem::path fw_dir(argv[1]);
        const auto core_bytes = read_file(fw_dir / "System.Private.CoreLib.dll");
        const auto spoof_bytes = build_spoof_pe();

        FrameworkInput core(view(core_bytes), "win-x64", FrameworkRole::CoreLib);
        CliImage spoof(view(spoof_bytes));
        BindingScope scope({&spoof, &core.image()}, {&core});
        const auto core_id = *scope.core_library();
        const Id spoof_id = 0u;

        test_tags_and_descriptors();
        test_guid_and_metadata(core.image());
        test_classification_and_refusals(scope, core_id, spoof_id);

        InstantiationTable table(scope);
        LayoutTable layouts(table);
        test_wrappers_and_sites(table, layouts, core, core_id, spoof_id);

        // Scope without authenticated CoreLib must reject verify_tracing_layouts with Unsupported,
        // and mismatched LayoutTable must reject with BadArgument.
        {
            const BindingScope bare_scope({&spoof});
            InstantiationTable bare_table(bare_scope);
            LayoutTable bare_layouts(bare_table);
            bool threw_unsupported = false;
            try {
                (void)verify_tracing_layouts(bare_table, bare_layouts);
            } catch (const Failure& f) {
                threw_unsupported = (f.code == Error::Unsupported);
            }
            check(threw_unsupported, "Bare scope must reject verify_tracing_layouts with Unsupported");

            bool threw_bad_arg = false;
            try {
                (void)verify_tracing_layouts(table, bare_layouts);
            } catch (const Failure& f) {
                threw_bad_arg = (f.code == Error::BadArgument);
            }
            check(threw_bad_arg, "Mismatched LayoutTable must reject with BadArgument");
        }

        std::puts("TRACING SERVICES OK");
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "Failure(%u): %s (tok=0x%08x il=0x%x)\n",
                     static_cast<unsigned>(f.code), f.reason ? f.reason : "",
                     f.token, f.il_offset);
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }
}
