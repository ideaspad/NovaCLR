#include "bcl/net10/corelib.h"

#include "base/sha256.h"
#include "metadata/image.h"
#include "metadata/pe.h"
#include "metadata/tables.h"

#include <cstring>

namespace novaclr::bcl::net10 {
namespace {

#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
constexpr bool win_x64 = true;
#else
constexpr bool win_x64 = false;
#endif

#if defined(__EMSCRIPTEN__) && defined(__wasm32__)
constexpr bool wasm32 = true;
#else
constexpr bool wasm32 = false;
#endif

// Microsoft.NETCore.App/10.0.10/win-x64 System.Private.CoreLib.dll, as shipped.
constexpr size_t implementation_size = 16033576;
constexpr std::array<uint8_t, 32> implementation_hash{
    0x76, 0xa4, 0x9f, 0x17, 0xe8, 0x3f, 0x61, 0x3b, 0xc8, 0xa5, 0xb5, 0x5f, 0xc9, 0x88, 0x30, 0xb7,
    0x64, 0xe7, 0x83, 0x82, 0x65, 0xaa, 0xcb, 0xdb, 0xcc, 0x8f, 0x46, 0x70, 0x7f, 0x80, 0xa3, 0xc9
};
constexpr std::array<uint8_t, 16> mvid{
    0xdf, 0x68, 0x2a, 0x6f, 0x3f, 0x03, 0xe3, 0x46, 0x8d, 0x3a, 0x50, 0x43, 0x48, 0x9d, 0xbf, 0xb7
};

// runtime.browser-wasm.Microsoft.DotNet.ILCompiler.LLVM 10.0.0-rc.1.26357.1
// runtimes/browser-wasm/native-hidden/System.Private.CoreLib.dll. This is an
// experimental NativeAOT build. PE32 alone cannot distinguish a Wasm target.
constexpr size_t wasm_size = 5694976;
constexpr std::array<uint8_t, 32> wasm_hash{
    0x57, 0x88, 0xef, 0x75, 0x68, 0x23, 0x75, 0xc2, 0xb0, 0xaa, 0xe3, 0xbd, 0x0e, 0x63, 0x77, 0x08,
    0x60, 0x85, 0xd4, 0xd0, 0xca, 0x38, 0x5e, 0x72, 0xd0, 0xf3, 0xb7, 0xfb, 0x4a, 0xc8, 0xb1, 0xee
};
constexpr std::array<uint8_t, 16> wasm_mvid{
    0x77, 0x7c, 0x75, 0x89, 0x71, 0xa5, 0xcf, 0x43, 0x89, 0x83, 0x5c, 0xbf, 0x9e, 0x4a, 0x32, 0xbc
};
constexpr char x64_conversion[] = "0001151187000113001D1300";
constexpr char wasm_conversion[] = "00011511841C0113001D1300";
constexpr char x64_indexer[] = "20011F991C10130008";
constexpr char wasm_indexer[] = "20011F98C810130008";
constexpr char identity[] =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e";

bool matches(const std::vector<uint8_t>& bytes, metadata::FileRange blob,
             std::string_view signature) {
    constexpr char hex[] = "0123456789ABCDEF";
    if (blob.size != signature.size() / 2 || signature.size() % 2 != 0) {
        return false;
    }
    for (size_t i = 0; i < blob.size; ++i) {
        const uint8_t value = bytes[blob.offset + i];
        if (hex[value >> 4] != signature[2 * i] || hex[value & 15] != signature[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

std::string type_name(const metadata::Tables& tables, uint32_t rid) {
    return std::string(tables.string(tables.get(2, rid, 2))) + "." +
           std::string(tables.string(tables.get(2, rid, 1)));
}

Error verify_type(const metadata::Tables& tables, const metadata::PeView& pe,
                  const TypeLayout& type, const std::vector<Binding>& bindings) {
    const uint32_t rid = type.token & 0xffffff;
    const uint32_t base = tables.get(2, rid, 3);
    if (type_name(tables, rid) != type.name || (base & 3) != 0 ||
        (base == 0 ? !type.base.empty() : type_name(tables, base >> 2) != type.base)) {
        return Error::Identity;
    }
    const auto end = [&](size_t column, size_t table) {
        return rid == tables.count(2) ? tables.count(table) + 1 : tables.get(2, rid + 1, column);
    };
    // NativeAOT Object and Array declare only foreign runtime header fields.
    const auto& fields = type.runtime_header_fields.empty() ? type.fields : type.runtime_header_fields;
    size_t index = 0;
    const uint32_t field_end = end(4, 4);
    for (uint32_t row = tables.get(2, rid, 4); row < field_end; ++row) {
        if (tables.get(4, row, 0) & 0x10) {
            continue;
        }
        if (index >= fields.size()) {
            return Error::Field;
        }
        const auto& field = fields[index++];
        if (field.token != (0x04000000 | row) || tables.string(tables.get(4, row, 1)) != field.name ||
            !matches(pe.bytes(), tables.blob(tables.get(4, row, 2)), field.signature_hex)) {
            return Error::Field;
        }
    }
    if (index != fields.size()) {
        return Error::Field;
    }
    bool has_initializer = false;
    const uint32_t first = tables.get(2, rid, 5), method_end = end(5, 6);
    for (uint32_t row = first; row < method_end; ++row) {
        if (tables.string(tables.get(6, row, 3)) == ".cctor") {
            has_initializer = true;
        }
    }
    if (has_initializer != type.has_initializer ||
        ((tables.get(2, rid, 0) & 0x100000) != 0) != type.before_field_init) {
        return Error::Initializer;
    }
    for (const auto& binding : bindings) {
        if (binding.type != type.name) {
            continue;
        }
        size_t found = 0;
        for (uint32_t row = first; row < method_end; ++row) {
            if (tables.string(tables.get(6, row, 3)) != binding.name ||
                !matches(pe.bytes(), tables.blob(tables.get(6, row, 4)), binding.signature_hex)) {
                continue;
            }
            ++found;
            const bool internal = (tables.get(6, row, 1) & 0x1000) != 0;
            if (internal != binding.internal_call) {
                return Error::Binding;
            }
            // Verify the IL of both the elided constructor and the target's
            // own pointer size getter. Do not execute foreign runtime code.
            if (binding.name == ".ctor" || binding.name == "get_Size") {
                const auto body = pe.method_body(tables.get(6, row, 0), tables.offset(6, row, 0),
                    {tables.count(1), tables.count(2), tables.count(27)});
                if (body.has_sections) {
                    return Error::Binding;
                }
                if (binding.name == ".ctor") {
                    if (body.il.size != 1 || pe.bytes()[body.il.offset] != 0x2a) {
                        return Error::Binding;
                    }
                } else if (type.pointer_bits != 32 || body.il.size != 2 ||
                           pe.bytes()[body.il.offset] != 0x1a || pe.bytes()[body.il.offset + 1] != 0x2a) {
                    return Error::Target;
                }
            }
        }
        if (found != 1) {
            return Error::Binding;
        }
    }
    return Error::None;
}

Error verify_implementation(const std::vector<uint8_t>& bytes, const Profile& profile) {
    const metadata::PeView pe(bytes);
    const metadata::Tables tables(pe);
    const auto guid = tables.guid(tables.get(0, 1, 2));
    if (tables.count(32) != 1 || tables.string(tables.get(32, 1, 7)) != "System.Private.CoreLib" ||
        tables.get(32, 1, 1) != 10 || tables.get(32, 1, 2) || tables.get(32, 1, 3) ||
        tables.get(32, 1, 4) ||
        std::memcmp(bytes.data() + guid.offset, profile.types[0].mvid.data(), guid.size)) {
        return Error::Identity;
    }
    for (const auto& type : profile.types) {
        const Error result = verify_type(tables, pe, type, profile.bindings);
        if (result != Error::None) {
            return result;
        }
    }
    return Error::None;
}

}  // namespace

const Profile& win_x64_profile() {
    // GC payload offsets are NovaCLR's own. Metadata supplies field identity,
    // order and signature. The byref in a span needs a frame owner, never a heap slot.
    static const Profile profile{
        {
            {identity, mvid, "System.Object", "", 0x020000a5, 64, 0, 1, true, false, {}, {}},
            {identity, mvid, "System.ValueType", "System.Object", 0x020000cf, 64, 0, 1, true, false, {}, {}},
            {identity, mvid, "System.Int32", "System.ValueType", 0x0200016e, 64, 4, 4, true, false,
             {{0x0400054b, "m_value", "0608", 0}}, {}},
            {identity, mvid, "System.IntPtr", "System.ValueType", 0x02000171, 64, 8, 8, true, false,
             {{0x04000553, "_value", "0618", 0}}, {}},
            {identity, mvid, "System.Version", "System.Object", 0x0200021b, 64, 16, 4, true, false,
             {{0x0400079e, "_Major", "0608", 0}, {0x0400079f, "_Minor", "0608", 4},
              {0x040007a0, "_Build", "0608", 8}, {0x040007a1, "_Revision", "0608", 12}}, {}},
            {identity, mvid, "System.OperatingSystem", "System.Object", 0x020001ab, 64, 32, 8, true, false,
             {{0x040005c2, "_version", "0612886C", 0}, {0x040005c3, "_platform", "061186C8", 8},
              {0x040005c4, "_servicePack", "060E", 16}, {0x040005c5, "_versionString", "060E", 24}},
             {0, 16, 24}},
            {identity, mvid, "System.Math", "System.Object", 0x020000a2, 64, 0, 1, true, false, {}, {}},
            {identity, mvid, "System.ReadOnlySpan`1", "System.ValueType", 0x020001c0, 64, 16, 8, true, false,
             {{0x040005e9, "_reference", "06101300", 0}, {0x040005ea, "_length", "0608", 8}}, {}}
        },
        {
            {"System.Object", ".ctor", "200001"},
            {"System.Math", "Floor", "00010D0D", true},
            {"System.ReadOnlySpan`1", "op_Implicit", x64_conversion},
            {"System.ReadOnlySpan`1", "get_Item", x64_indexer}
        }
    };
    return profile;
}

const Profile& wasm32_profile() {
    // Keep this catalog independent of win-x64. In particular the encoded type
    // references inside MethodDef signatures are scoped to the NativeAOT MVID.
    static const Profile profile{
        {
            {identity, wasm_mvid, "System.Object", "", 0x02000023, 32, 0, 1, true, false,
             {}, {}, {{0x040000a5, "m_pEEType", "060F11A050", 0}}},
            {identity, wasm_mvid, "System.ValueType", "System.Object", 0x02000038, 32, 0, 1, true, false,
             {}, {}},
            {identity, wasm_mvid, "System.Int32", "System.ValueType", 0x020000c7, 32, 4, 4, true, false,
             {{0x040002e6, "m_value", "0608", 0}}, {}},
            {identity, wasm_mvid, "System.IntPtr", "System.ValueType", 0x020000ca, 32, 4, 4, true, false,
             {{0x040002f9, "_value", "0618", 0}}, {}},
            {identity, wasm_mvid, "System.Version", "System.Object", 0x0200014e, 32, 16, 4, true, false,
             {{0x04000559, "_Major", "0608", 0}, {0x0400055a, "_Minor", "0608", 4},
              {0x0400055b, "_Build", "0608", 8}, {0x0400055c, "_Revision", "0608", 12}}, {}},
            {identity, wasm_mvid, "System.OperatingSystem", "System.Object", 0x020000f8, 32, 16, 4,
             true, false, {{0x0400035a, "_version", "06128538", 0}, {0x0400035b, "_platform", "061183FC", 4},
                           {0x0400035c, "_servicePack", "060E", 8}, {0x0400035d, "_versionString", "060E", 12}},
             {0, 8, 12}},
            {identity, wasm_mvid, "System.Array", "System.Object", 0x02000027, 32, 0, 1, true, false,
             {}, {}, {{0x040000b0, "_numComponents", "0608", 0}}},
            {identity, wasm_mvid, "System.ReadOnlySpan`1", "System.ValueType", 0x02000107, 32, 8, 4,
             true, false, {{0x0400037b, "_reference", "06101300", 0}, {0x0400037c, "_length", "0608", 4}},
             {}}
        },
        {
            {"System.Object", ".ctor", "200001"},
            {"System.IntPtr", "get_Size", "000008"},
            {"System.ReadOnlySpan`1", "op_Implicit", wasm_conversion},
            {"System.ReadOnlySpan`1", "get_Item", wasm_indexer}
        }
    };
    return profile;
}

namespace {
bool same_fields(const std::vector<FieldLayout>& a, const std::vector<FieldLayout>& b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        const auto& x = a[i];
        const auto& y = b[i];
        if (x.token != y.token || x.name != y.name || x.signature_hex != y.signature_hex ||
            x.offset_bytes != y.offset_bytes) {
            return false;
        }
    }
    return true;
}
}  // namespace

Error compare_layout(const TypeLayout& a, const TypeLayout& b) noexcept {
    if (a.pointer_bits != b.pointer_bits) {
        return Error::Target;
    }
    if (a.name != b.name || a.assembly != b.assembly || a.mvid != b.mvid ||
        a.base != b.base || a.token != b.token) {
        return Error::Identity;
    }
    if (a.has_initializer != b.has_initializer || a.before_field_init != b.before_field_init) {
        return Error::Initializer;
    }
    if (a.size_bytes != b.size_bytes || a.alignment_bytes != b.alignment_bytes ||
        !same_fields(a.fields, b.fields) || !same_fields(a.runtime_header_fields, b.runtime_header_fields)) {
        return Error::Field;
    }
    return a.reference_offsets == b.reference_offsets ? Error::None : Error::ReferenceMap;
}

Error CoreLib::activate(const uint8_t* bytes, size_t size_bytes, uint32_t pointer_bits) {
    return verify(bytes, size_bytes, pointer_bits, nullptr, false);
}

Error CoreLib::activate(const uint8_t* bytes, size_t size_bytes, uint32_t pointer_bits,
                        const Profile& candidate) {
    return verify(bytes, size_bytes, pointer_bits, &candidate, false);
}

Error CoreLib::prepare_wasm32(const uint8_t* bytes, size_t size_bytes, const Profile& candidate) {
    return verify(bytes, size_bytes, 32, &candidate, true);
}

Error CoreLib::verify(const uint8_t* bytes, size_t size_bytes, uint32_t bits,
                      const Profile* requested, bool offline) {
    if (offline ? bits != 32 : (bits != sizeof(void*) * 8 ||
        !((win_x64 && bits == 64) || (wasm32 && bits == 32)))) {
        return Error::Target;
    }
    if (!bytes || size_bytes != (bits == 32 ? wasm_size : implementation_size)) {
        return Error::Identity;
    }
    const auto& known = bits == 32 ? wasm32_profile() : win_x64_profile();
    const auto& candidate = requested ? *requested : known;
    if (candidate.types.size() != known.types.size()) {
        return Error::Identity;
    }
    for (size_t i = 0; i < known.types.size(); ++i) {
        const Error result = compare_layout(known.types[i], candidate.types[i]);
        if (result != Error::None) {
            return result;
        }
    }
    if (candidate.bindings.size() != known.bindings.size()) {
        return Error::Binding;
    }
    for (size_t i = 0; i < known.bindings.size(); ++i) {
        const auto& a = known.bindings[i];
        const auto& b = candidate.bindings[i];
        if (a.type != b.type || a.name != b.name || a.signature_hex != b.signature_hex ||
            a.internal_call != b.internal_call) {
            return Error::Binding;
        }
    }
    const std::vector<uint8_t> snapshot(bytes, bytes + size_bytes);
    const auto digest = base::sha256(snapshot.data(), snapshot.size());
    if (digest != (bits == 32 ? wasm_hash : implementation_hash)) {
        return Error::Identity;
    }
    const Error result = verify_implementation(snapshot, known);
    if (result == Error::None) {
        profile_ = &known;
        digest_ = digest;
        active_ = !offline;
    }
    return result;
}

bool CoreLib::has_span_conversion() const noexcept {
    return has_binding("System.ReadOnlySpan`1", "op_Implicit",
                       pointer_bits() == 32 ? wasm_conversion : x64_conversion);
}

bool CoreLib::has_span_indexer() const noexcept {
    return has_binding("System.ReadOnlySpan`1", "get_Item",
                       pointer_bits() == 32 ? wasm_indexer : x64_indexer);
}

bool CoreLib::has_binding(std::string_view type, std::string_view name,
                          std::string_view signature_hex) const noexcept {
    if (!prepared()) {
        return false;
    }
    for (const auto& binding : profile_->bindings) {
        if (binding.type == type && binding.name == name && binding.signature_hex == signature_hex) {
            return true;
        }
    }
    return false;
}

const TypeLayout* CoreLib::find_type(std::string_view name) const noexcept {
    if (prepared()) {
        for (const auto& type : profile_->types) {
            if (type.name == name) {
                return &type;
            }
        }
    }
    return nullptr;
}

}  // namespace novaclr::bcl::net10
