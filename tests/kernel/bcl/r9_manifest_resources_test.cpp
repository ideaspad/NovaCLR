#include <novaclr/api.h>

#include "aot/mixed_manifest.h"
#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/resource_services.h"
#include "bcl/net10/tracing_services.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "metadata/manifest_resource.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using File = std::vector<U8>;

void check_impl(bool condition, const char* message, int line) {
    if (!condition) {
        std::fprintf(stderr, "r9_manifest_resources_test failure at line %d: %s\n", line, message);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check_impl((cond), (msg), __LINE__)

template<class Action>
void expect_failure(Error expected, Action action, const char* label) {
    try {
        action();
    } catch (const Failure& f) {
        if (f.code == expected) {
            return;
        }
        std::fprintf(stderr, "r9_manifest_resources_test (%s): expected error %d, got %d (%s)\n",
                     label, static_cast<int>(expected), static_cast<int>(f.code),
                     f.reason ? f.reason : "");
        std::exit(1);
    }
    std::fprintf(stderr, "r9_manifest_resources_test (%s): expected failure %d but succeeded\n",
                 label, static_cast<int>(expected));
    std::exit(1);
}

File read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const auto sz = static_cast<std::streamoff>(in.tellg());
    CHECK(sz > 0 && sz <= UINT32_MAX, "invalid input file size");
    File buf(static_cast<std::size_t>(sz));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(buf.data()), sz);
    CHECK(in.good(), "failed to read file");
    return buf;
}

Bytes view(const File& f) {
    return {f.data(), static_cast<U32>(f.size())};
}

NCR_Bytes ncr_bytes(const File& f) {
    return {f.data(), static_cast<U32>(f.size())};
}

NCR_Bytes ncr_text(std::string_view s) {
    return {reinterpret_cast<const U8*>(s.data()), static_cast<U32>(s.size())};
}

void put16(File& out, U16 v) {
    out.push_back(static_cast<U8>(v & 0xffu));
    out.push_back(static_cast<U8>((v >> 8) & 0xffu));
}

void put32(File& out, U32 v) {
    for (U32 i = 0; i < 4; ++i) {
        out.push_back(static_cast<U8>((v >> (8 * i)) & 0xffu));
    }
}

void put64(File& out, U64 v) {
    for (U32 i = 0; i < 8; ++i) {
        out.push_back(static_cast<U8>((v >> (8 * i)) & 0xffu));
    }
}

void put_compressed(File& out, U32 v) {
    if (v < 0x80u) {
        out.push_back(static_cast<U8>(v));
    } else if (v < 0x4000u) {
        out.push_back(static_cast<U8>(0x80u | (v >> 8)));
        out.push_back(static_cast<U8>(v & 0xffu));
    } else {
        out.push_back(static_cast<U8>(0xc0u | (v >> 24)));
        out.push_back(static_cast<U8>((v >> 16) & 0xffu));
        out.push_back(static_cast<U8>((v >> 8) & 0xffu));
        out.push_back(static_cast<U8>(v & 0xffu));
    }
}

U32 tdor_typeref(U32 tok) { return ((tok & 0x00ffffffu) << 2) | 1u; }
U16 mrp_typeref(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 1u); }
U16 mrp_typespec(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 4u); }

struct Il {
    File b;
    void op(U8 c) { b.push_back(c); }
    void tok(U8 c, U32 t) { op(c); put32(b, t); }
    void i32(std::int32_t v) {
        if (v >= 0 && v <= 8) op(static_cast<U8>(0x16u + static_cast<U32>(v)));
        else if (v == -1) op(0x15u);
        else if (v >= -128 && v <= 127) { op(0x1fu); b.push_back(static_cast<U8>(static_cast<std::int8_t>(v))); }
        else { op(0x20u); put32(b, static_cast<U32>(v)); }
    }
    void i64(std::int64_t v) { op(0x21u); put64(b, static_cast<U64>(v)); }
    void ldloc(U8 i) { if (i < 4) op(static_cast<U8>(0x06 + i)); else { op(0x11); b.push_back(i); } }
    void ldloca(U8 i) { op(0x12); b.push_back(i); }
    void stloc(U8 i) { if (i < 4) op(static_cast<U8>(0x0a + i)); else { op(0x13); b.push_back(i); } }
    void ldarg(U8 i) { if (i < 4) op(static_cast<U8>(0x02 + i)); else { op(0x0e); b.push_back(i); } }
    void r4(float v) { op(0x22); U32 bits = 0; std::memcpy(&bits, &v, 4); put32(b, bits); }
    U32 br(U8 code) {
        op(code);
        const auto pos = static_cast<U32>(b.size());
        put32(b, 0);
        return pos;
    }
    void patch(U32 pos) {
        const auto diff = static_cast<std::int32_t>(b.size()) - static_cast<std::int32_t>(pos + 4);
        for (U32 i = 0; i < 4; ++i) {
            b[pos + i] = static_cast<U8>((static_cast<U32>(diff) >> (8 * i)) & 0xffu);
        }
    }
    U32 here() const { return static_cast<U32>(b.size()); }
    void ldnull() { op(0x14); }
    void pop() { op(0x26); }
    void dup() { op(0x25); }
    void ret() { op(0x2a); }
    void call(U32 t) { tok(0x28, t); }
    void callvirt(U32 t) { tok(0x6f, t); }
    void newobj(U32 t) { tok(0x73, t); }
    void newarr(U32 t) { tok(0x8d, t); }
    void ldstr(U32 t) { tok(0x72, t); }
    void ldtoken(U32 t) { tok(0xd0, t); }
    void box(U32 t) { tok(0x8c, t); }
    void unbox_any(U32 t) { tok(0xa5, t); }
    void castclass(U32 t) { tok(0x74, t); }
    void stfld(U32 t) { tok(0x7d, t); }
    void initobj(U32 t) { op(0xfe); op(0x15); put32(b, t); }
};

struct EhClause {
    U32 flags;
    U32 try_off;
    U32 try_len;
    U32 handler_off;
    U32 handler_len;
    U32 class_tok;
};

struct ResourceEntry {
    std::string name;
    U32 flags;
    U32 impl;
    File payload;
};

// Self-contained ECMA-335 PE32+ fixture builder supporting embedded & external
// ManifestResource rows, TypeRefs across CoreLib + System.Collections, TypeSpecs,
// MemberRefs, StandaloneSigs, #US UTF-16 literals, and fat EH method bodies.
class PeBuilder {
public:
    explicit PeBuilder(std::string asm_name) : asm_name_(std::move(asm_name)) {
        strings_.push_back(0);
        blobs_.push_back(0);
        us_.push_back(0);
        s_mod_ = add_str(asm_name_ + ".dll");
        s_asm_ = add_str(asm_name_);
        s_core_ = add_str("System.Private.CoreLib");
        s_col_ = add_str("System.Collections");
        // Standard ECMA / .NET public key token blobs
        b_core_pkt_ = add_blob({0x7c, 0xec, 0x85, 0xd7, 0xbe, 0xa7, 0x79, 0x8e});
        b_col_pkt_ = add_blob({0xb0, 0x3f, 0x5f, 0x7f, 0x11, 0xd5, 0x0a, 0x3a});
        // Row 1: <Module>
        typedefs_.push_back({0u, add_str("<Module>"), 0u, 0u, 1u, 1u});
    }

    U16 add_str(std::string_view s) {
        if (s.empty()) return 0;
        const auto pos = static_cast<U16>(strings_.size());
        strings_.insert(strings_.end(), s.begin(), s.end());
        strings_.push_back(0);
        return pos;
    }

    U16 add_blob(const File& data) {
        const auto pos = static_cast<U16>(blobs_.size());
        put_compressed(blobs_, static_cast<U32>(data.size()));
        blobs_.insert(blobs_.end(), data.begin(), data.end());
        return pos;
    }

    U32 add_us_utf16(const std::vector<U16>& units) {
        const auto pos = static_cast<U32>(us_.size());
        put_compressed(us_, static_cast<U32>(units.size() * 2u + 1u));
        bool high = false;
        for (const auto u : units) {
            us_.push_back(static_cast<U8>(u & 0xffu));
            us_.push_back(static_cast<U8>((u >> 8) & 0xffu));
            if (u >= 0x80u) high = true;
        }
        us_.push_back(high ? 1u : 0u);
        return 0x70000000u | pos;
    }

    U32 add_us(std::string_view ascii) {
        std::vector<U16> units;
        units.reserve(ascii.size());
        for (char c : ascii) units.push_back(static_cast<U8>(c));
        return add_us_utf16(units);
    }

    // asmref_idx: 1 = CoreLib, 2 = System.Collections
    U32 add_typeref(U16 asmref_idx, std::string_view ns, std::string_view name) {
        // ResolutionScope coded index: tag 2 = AssemblyRef
        const U16 scope = static_cast<U16>((asmref_idx << 2) | 2u);
        typerefs_.push_back({scope, add_str(name), add_str(ns)});
        return 0x01000000u | static_cast<U32>(typerefs_.size());
    }

    U32 add_typespec(const File& sig) {
        typespecs_.push_back(add_blob(sig));
        return 0x1b000000u | static_cast<U32>(typespecs_.size());
    }

    U32 add_memberref(U16 parent_coded, std::string_view name, const File& sig) {
        memberrefs_.push_back({parent_coded, add_str(name), add_blob(sig)});
        return 0x0a000000u | static_cast<U32>(memberrefs_.size());
    }

    U32 add_locals_sig(const File& sig) {
        standalones_.push_back(add_blob(sig));
        return 0x11000000u | static_cast<U32>(standalones_.size());
    }

    U32 add_typedef(U32 flags, std::string_view ns, std::string_view name, U32 extends_coded) {
        const auto mlist = static_cast<U16>(methods_.size() + 1u);
        typedefs_.push_back({flags, add_str(name), add_str(ns), extends_coded, 1u, mlist});
        return 0x02000000u | static_cast<U32>(typedefs_.size());
    }

    U32 add_method(std::string_view name, U16 flags, const File& sig,
                   const Il& il, U16 max_stack = 8, U32 local_sig = 0,
                   const std::vector<EhClause>& eh = {}) {
        methods_.push_back({flags, add_str(name), add_blob(sig), il.b, max_stack, local_sig, eh});
        return 0x06000000u | static_cast<U32>(methods_.size());
    }

    void add_resource(ResourceEntry entry) {
        resources_.push_back(std::move(entry));
    }

    void add_external_file(std::string_view name) {
        files_.push_back({0u, add_str(name), b_core_pkt_});
    }

    File build() {
        // 1. Build CLI Resources directory
        File res_dir;
        struct ResRow { U32 offset; U32 flags; U16 name; U16 impl; };
        std::vector<ResRow> res_rows;
        for (const auto& r : resources_) {
            const auto off = static_cast<U32>(res_dir.size());
            if (r.impl == 0u) {
                put32(res_dir, static_cast<U32>(r.payload.size()));
                res_dir.insert(res_dir.end(), r.payload.begin(), r.payload.end());
            }
            res_rows.push_back({off, r.flags, add_str(r.name), static_cast<U16>(r.impl)});
        }

        // 2. Emit method bodies inside .text starting at RVA 0x2080
        constexpr U32 text_rva = 0x2000u;
        constexpr U32 text_raw = 0x0200u;
        File text(0x80u, 0u);  // CLI header occupies [0x00..0x48)
        std::vector<U32> method_rvas;
        for (const auto& m : methods_) {
            while (text.size() % 4u != 0u) text.push_back(0u);
            method_rvas.push_back(text_rva + static_cast<U32>(text.size()));
            const bool fat = m.il.size() >= 64u || m.max_stack > 8u || m.local_sig != 0u || !m.eh.empty();
            if (!fat) {
                text.push_back(static_cast<U8>((m.il.size() << 2) | 2u));
                text.insert(text.end(), m.il.begin(), m.il.end());
            } else {
                const U16 hdr = static_cast<U16>(0x3003u | (m.local_sig ? 0x0010u : 0u) |
                                                 (m.eh.empty() ? 0u : 0x0008u));
                put16(text, hdr);
                put16(text, m.max_stack);
                put32(text, static_cast<U32>(m.il.size()));
                put32(text, m.local_sig);
                text.insert(text.end(), m.il.begin(), m.il.end());
                if (!m.eh.empty()) {
                    while (text.size() % 4u != 0u) text.push_back(0u);
                    // Fat EH section: Kind=0x41 (EHTable | FatFormat), DataSize=4 + 24*N
                    const U32 data_sz = 4u + 24u * static_cast<U32>(m.eh.size());
                    text.push_back(0x41u);
                    text.push_back(static_cast<U8>(data_sz & 0xffu));
                    text.push_back(static_cast<U8>((data_sz >> 8) & 0xffu));
                    text.push_back(static_cast<U8>((data_sz >> 16) & 0xffu));
                    for (const auto& c : m.eh) {
                        put32(text, c.flags);
                        put32(text, c.try_off);
                        put32(text, c.try_len);
                        put32(text, c.handler_off);
                        put32(text, c.handler_len);
                        put32(text, c.class_tok);
                    }
                }
            }
        }
        while (text.size() % 4u != 0u) text.push_back(0u);

        // 3. Emit #~ metadata tables
        File tbl;
        put32(tbl, 0u);  // Reserved
        tbl.push_back(2u); tbl.push_back(0u);  // Major/Minor
        tbl.push_back(0u);  // HeapSizes (all 16-bit indices)
        tbl.push_back(1u);  // Reserved
        U64 valid = (1ull << 0x00) | (1ull << 0x02) | (1ull << 0x20) | (1ull << 0x23);
        if (!typerefs_.empty()) valid |= (1ull << 0x01);
        if (!methods_.empty()) valid |= (1ull << 0x06);
        if (!memberrefs_.empty()) valid |= (1ull << 0x0a);
        if (!standalones_.empty()) valid |= (1ull << 0x11);
        if (!typespecs_.empty()) valid |= (1ull << 0x1b);
        if (!files_.empty()) valid |= (1ull << 0x26);
        if (!res_rows.empty()) valid |= (1ull << 0x28);
        put64(tbl, valid);
        put64(tbl, 0ull);  // Sorted

        // Row counts in ascending table ID order
        put32(tbl, 1u);  // 0x00 Module
        if (!typerefs_.empty()) put32(tbl, static_cast<U32>(typerefs_.size()));
        put32(tbl, static_cast<U32>(typedefs_.size()));  // 0x02 TypeDef
        if (!methods_.empty()) put32(tbl, static_cast<U32>(methods_.size()));
        if (!memberrefs_.empty()) put32(tbl, static_cast<U32>(memberrefs_.size()));
        if (!standalones_.empty()) put32(tbl, static_cast<U32>(standalones_.size()));
        if (!typespecs_.empty()) put32(tbl, static_cast<U32>(typespecs_.size()));
        put32(tbl, 1u);  // 0x20 Assembly
        put32(tbl, 2u);  // 0x23 AssemblyRef (CoreLib + System.Collections)
        if (!files_.empty()) put32(tbl, static_cast<U32>(files_.size()));
        if (!res_rows.empty()) put32(tbl, static_cast<U32>(res_rows.size()));

        // 0x00 Module
        put16(tbl, 0u); put16(tbl, s_mod_); put16(tbl, 1u); put16(tbl, 0u); put16(tbl, 0u);
        // 0x01 TypeRef
        for (const auto& tr : typerefs_) {
            put16(tbl, tr.scope); put16(tbl, tr.name); put16(tbl, tr.ns);
        }
        // 0x02 TypeDef
        for (const auto& td : typedefs_) {
            put32(tbl, td.flags); put16(tbl, td.name); put16(tbl, td.ns);
            put16(tbl, static_cast<U16>(td.extends));
            put16(tbl, td.flist); put16(tbl, td.mlist);
        }
        // 0x06 MethodDef
        for (std::size_t i = 0; i < methods_.size(); ++i) {
            const auto& m = methods_[i];
            put32(tbl, method_rvas[i]); put16(tbl, 0u); put16(tbl, m.flags);
            put16(tbl, m.name); put16(tbl, m.sig); put16(tbl, 1u);
        }
        // 0x0A MemberRef
        for (const auto& mr : memberrefs_) {
            put16(tbl, mr.parent); put16(tbl, mr.name); put16(tbl, mr.sig);
        }
        // 0x11 StandAloneSig
        for (const auto s : standalones_) {
            put16(tbl, s);
        }
        // 0x1B TypeSpec
        for (const auto s : typespecs_) {
            put16(tbl, s);
        }
        // 0x20 Assembly
        put32(tbl, 0x8004u);
        put16(tbl, 1u); put16(tbl, 0u); put16(tbl, 0u); put16(tbl, 0u);
        put32(tbl, 0u); put16(tbl, 0u); put16(tbl, s_asm_); put16(tbl, 0u);
        // 0x23 AssemblyRef: 1 = CoreLib (10.0.0.0), 2 = System.Collections (10.0.0.0)
        put16(tbl, 10u); put16(tbl, 0u); put16(tbl, 0u); put16(tbl, 0u);
        put32(tbl, 0u); put16(tbl, b_core_pkt_); put16(tbl, s_core_); put16(tbl, 0u); put16(tbl, 0u);
        put16(tbl, 10u); put16(tbl, 0u); put16(tbl, 0u); put16(tbl, 0u);
        put32(tbl, 0u); put16(tbl, b_col_pkt_); put16(tbl, s_col_); put16(tbl, 0u); put16(tbl, 0u);
        // 0x26 File
        for (const auto& f : files_) {
            put32(tbl, f.flags); put16(tbl, f.name); put16(tbl, f.hash);
        }
        // 0x28 ManifestResource
        for (const auto& r : res_rows) {
            put32(tbl, r.offset); put32(tbl, r.flags); put16(tbl, r.name); put16(tbl, r.impl);
        }

        // 4. Assemble BSJB metadata root (5 streams: #~, #Strings, #US, #GUID, #Blob)
        auto pad4 = [](File& v) { while (v.size() % 4u != 0u) v.push_back(0u); };
        pad4(tbl); pad4(strings_); pad4(us_); pad4(blobs_);
        File guid(16u, 0x33u);

        File md;
        put32(md, 0x424a5342u);  // BSJB
        put16(md, 1u); put16(md, 1u); put32(md, 0u);
        put32(md, 12u);
        const char ver[] = "v4.0.30319\0";
        md.insert(md.end(), ver, ver + 12);
        put16(md, 0u);
        put16(md, 5u);

        struct StreamDesc { const char* name; const File* data; U32 hdr_pos; };
        std::vector<StreamDesc> streams = {
            {"#~", &tbl, 0}, {"#Strings", &strings_, 0}, {"#US", &us_, 0},
            {"#GUID", &guid, 0}, {"#Blob", &blobs_, 0}
        };
        for (auto& st : streams) {
            st.hdr_pos = static_cast<U32>(md.size());
            put32(md, 0u);
            put32(md, static_cast<U32>(st.data->size()));
            for (const char* p = st.name; *p; ++p) md.push_back(static_cast<U8>(*p));
            md.push_back(0u);
            pad4(md);
        }
        auto patch32 = [](File& v, U32 pos, U32 val) {
            for (U32 i = 0; i < 4; ++i) v[pos + i] = static_cast<U8>((val >> (8 * i)) & 0xffu);
        };
        for (const auto& st : streams) {
            patch32(md, st.hdr_pos, static_cast<U32>(md.size()));
            md.insert(md.end(), st.data->begin(), st.data->end());
        }

        const U32 md_rva = text_rva + static_cast<U32>(text.size());
        const U32 md_size = static_cast<U32>(md.size());
        text.insert(text.end(), md.begin(), md.end());
        pad4(text);

        U32 res_rva = 0u;
        const U32 res_size = static_cast<U32>(res_dir.size());
        if (res_size > 0u) {
            res_rva = text_rva + static_cast<U32>(text.size());
            text.insert(text.end(), res_dir.begin(), res_dir.end());
        }

        // Write CLI header at text[0..72)
        patch32(text, 0, 72u);          // cb
        text[4] = 2u; text[6] = 5u;     // Runtime 2.5
        patch32(text, 8, md_rva);
        patch32(text, 12, md_size);
        patch32(text, 16, 1u);          // COMIMAGE_FLAGS_ILONLY
        patch32(text, 24, res_rva);
        patch32(text, 28, res_size);

        // 5. Wrap in minimal valid PE32+ (AMD64, ILONLY)
        const U32 vsize = static_cast<U32>(text.size());
        const U32 raw_size = (vsize + 0x1ffu) & ~0x1ffu;
        const U32 img_size = text_rva + ((vsize + 0xfffu) & ~0xfffu);
        File pe(text_raw + raw_size, 0u);
        pe[0] = 'M'; pe[1] = 'Z';
        patch32(pe, 0x3cu, 0x80u);
        pe[0x80] = 'P'; pe[0x81] = 'E';
        // COFF header
        pe[0x84] = 0x64u; pe[0x85] = 0x86u;  // AMD64
        pe[0x86] = 1u;                        // NumberOfSections = 1
        pe[0x94] = 0xf0u;                     // SizeOfOptionalHeader = 240 (PE32+)
        pe[0x96] = 0x22u; pe[0x97] = 0x20u;   // Characteristics: EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE | DLL
        // Optional header (PE32+ at 0x98)
        pe[0x98] = 0x0bu; pe[0x99] = 0x02u;   // Magic = PE32+
        patch32(pe, 0xb8u, 0x1000u);          // SectionAlignment
        patch32(pe, 0xbcu, 0x0200u);          // FileAlignment
        patch32(pe, 0xd0u, img_size);         // SizeOfImage
        patch32(pe, 0xd4u, text_raw);         // SizeOfHeaders
        pe[0xdcu] = 3u;                       // Subsystem = CUI
        patch32(pe, 0x104u, 16u);             // NumberOfRvaAndSizes
        // DataDirectory[14] = CLR Runtime Header (at 0x98 + 112 + 14*8 = 0x178)
        patch32(pe, 0x178u, text_rva);
        patch32(pe, 0x17cu, 72u);
        // Section header .text (at 0x188)
        const char sec[] = ".text";
        std::memcpy(pe.data() + 0x188u, sec, 5u);
        patch32(pe, 0x190u, vsize);
        patch32(pe, 0x194u, text_rva);
        patch32(pe, 0x198u, raw_size);
        patch32(pe, 0x19cu, text_raw);
        patch32(pe, 0x1acu, 0x60000020u);     // CODE | EXECUTE | READ
        std::memcpy(pe.data() + text_raw, text.data(), text.size());
        return pe;
    }

private:
    struct TypeRefRow { U16 scope; U16 name; U16 ns; };
    struct TypeDefRow { U32 flags; U16 name; U16 ns; U32 extends; U16 flist; U16 mlist; };
    struct MethodRow { U16 flags; U16 name; U16 sig; File il; U16 max_stack; U32 local_sig; std::vector<EhClause> eh; };
    struct MemberRefRow { U16 parent; U16 name; U16 sig; };
    struct FileRow { U32 flags; U16 name; U16 hash; };

    std::string asm_name_;
    File strings_, blobs_, us_;
    U16 s_mod_ = 0, s_asm_ = 0, s_core_ = 0, s_col_ = 0;
    U16 b_core_pkt_ = 0, b_col_pkt_ = 0;
    std::vector<TypeRefRow> typerefs_;
    std::vector<TypeDefRow> typedefs_;
    std::vector<MethodRow> methods_;
    std::vector<MemberRefRow> memberrefs_;
    std::vector<U16> standalones_;
    std::vector<U16> typespecs_;
    std::vector<FileRow> files_;
    std::vector<ResourceEntry> resources_;
};

// Build compressed TypeDefOrRef token encoding for metadata signatures.
void append_tdor(File& sig, U32 typeref_tok) {
    put_compressed(sig, tdor_typeref(typeref_tok));
}

// Build UserResFixture.dll with 4 embedded resources and 7 comprehensive probes.
File build_user_fixture() {
    PeBuilder b("UserResFixture");

    // Embedded resources
    const std::string hello = "Hello, NovaCLR R9! \xe2\x9c\x93";  // 22 bytes UTF-8
    File bin_payload(256u);
    for (U32 i = 0; i < 256u; ++i) bin_payload[i] = static_cast<U8>(i);
    const std::string uni_payload = "surrogate-ok";  // 12 bytes
    b.add_resource({"Sample.Res.hello.txt", 1u, 0u, File(hello.begin(), hello.end())});
    b.add_resource({"Sample.Res.bin.dat", 2u, 0u, bin_payload});
    b.add_resource({"Sample.Res.empty.dat", 1u, 0u, {}});
    b.add_resource({"Sample.Res.\xe4\xb8\xad\xe6\x96\x87_\xf0\x9f\x98\x80.txt", 1u, 0u,
                    File(uni_payload.begin(), uni_payload.end())});

    // CoreLib & System.Collections TypeRefs
    const U32 tr_obj = b.add_typeref(1, "System", "Object");
    const U32 tr_byte = b.add_typeref(1, "System", "Byte");
    const U32 tr_type = b.add_typeref(1, "System", "Type");
    const U32 tr_rth = b.add_typeref(1, "System", "RuntimeTypeHandle");
    const U32 tr_asm = b.add_typeref(1, "System.Reflection", "Assembly");
    const U32 tr_mri = b.add_typeref(1, "System.Reflection", "ManifestResourceInfo");
    const U32 tr_rloc = b.add_typeref(1, "System.Reflection", "ResourceLocation");
    const U32 tr_stream = b.add_typeref(1, "System.IO", "Stream");
    const U32 tr_seek = b.add_typeref(1, "System.IO", "SeekOrigin");
    const U32 tr_str = b.add_typeref(1, "System", "String");
    const U32 tr_span1 = b.add_typeref(1, "System", "Span`1");
    const U32 tr_ex = b.add_typeref(1, "System", "Exception");
    const U32 tr_arg_null = b.add_typeref(1, "System", "ArgumentNullException");
    const U32 tr_arg = b.add_typeref(1, "System", "ArgumentException");
    const U32 tr_arg_oor = b.add_typeref(1, "System", "ArgumentOutOfRangeException");
    const U32 tr_od = b.add_typeref(1, "System", "ObjectDisposedException");
    const U32 tr_io = b.add_typeref(1, "System.IO", "IOException");
    const U32 tr_gc = b.add_typeref(1, "System", "GC");
    const U32 tr_vec128_static = b.add_typeref(1, "System.Runtime.Intrinsics", "Vector128");
    const U32 tr_vec128_1 = b.add_typeref(1, "System.Runtime.Intrinsics", "Vector128`1");
    const U32 tr_m4x4 = b.add_typeref(1, "System.Numerics", "Matrix4x4");
    const U32 tr_sc = b.add_typeref(2, "System.Collections", "StructuralComparisons");

    // TypeSpec: System.Span`1<byte>
    File ts_span_byte = {0x15, 0x11};
    append_tdor(ts_span_byte, tr_span1);
    ts_span_byte.push_back(0x01);
    ts_span_byte.push_back(0x05);
    const U32 ts_span = b.add_typespec(ts_span_byte);

    // TypeSpec: System.Runtime.Intrinsics.Vector128`1<int32>
    File ts_vec128_i32_sig = {0x15, 0x11};
    append_tdor(ts_vec128_i32_sig, tr_vec128_1);
    ts_vec128_i32_sig.push_back(0x01);
    ts_vec128_i32_sig.push_back(0x08);
    const U32 ts_vec128_i32 = b.add_typespec(ts_vec128_i32_sig);

    // Helper signature builders
    auto sig_class = [](U32 tr) { File f = {0x12}; append_tdor(f, tr); return f; };
    auto sig_val = [](U32 tr) { File f = {0x11}; append_tdor(f, tr); return f; };
    auto append = [](File& dst, const File& src) { dst.insert(dst.end(), src.begin(), src.end()); };

    // MemberRefs
    // Type.GetTypeFromHandle(RuntimeTypeHandle) -> Type
    File s_gtfh = {0x00, 0x01}; append(s_gtfh, sig_class(tr_type)); append(s_gtfh, sig_val(tr_rth));
    const U32 mr_gtfh = b.add_memberref(mrp_typeref(tr_type), "GetTypeFromHandle", s_gtfh);
    // Type.get_Assembly() -> Assembly
    File s_get_asm = {0x20, 0x00}; append(s_get_asm, sig_class(tr_asm));
    const U32 mr_get_asm = b.add_memberref(mrp_typeref(tr_type), "get_Assembly", s_get_asm);
    // Assembly.GetManifestResourceNames() -> string[]
    const U32 mr_get_names = b.add_memberref(mrp_typeref(tr_asm), "GetManifestResourceNames", {0x20, 0x00, 0x1d, 0x0e});
    // Assembly.GetManifestResourceStream(string) -> Stream
    File s_get_stream = {0x20, 0x01}; append(s_get_stream, sig_class(tr_stream)); s_get_stream.push_back(0x0e);
    const U32 mr_get_stream = b.add_memberref(mrp_typeref(tr_asm), "GetManifestResourceStream", s_get_stream);
    // Assembly.GetManifestResourceStream(Type, string) -> Stream
    File s_get_stream_t = {0x20, 0x02}; append(s_get_stream_t, sig_class(tr_stream)); append(s_get_stream_t, sig_class(tr_type)); s_get_stream_t.push_back(0x0e);
    const U32 mr_get_stream_t = b.add_memberref(mrp_typeref(tr_asm), "GetManifestResourceStream", s_get_stream_t);
    // Assembly.GetManifestResourceInfo(string) -> ManifestResourceInfo
    File s_get_info = {0x20, 0x01}; append(s_get_info, sig_class(tr_mri)); s_get_info.push_back(0x0e);
    const U32 mr_get_info = b.add_memberref(mrp_typeref(tr_asm), "GetManifestResourceInfo", s_get_info);
    // ManifestResourceInfo getters
    File s_mri_asm = {0x20, 0x00}; append(s_mri_asm, sig_class(tr_asm));
    const U32 mr_mri_asm = b.add_memberref(mrp_typeref(tr_mri), "get_ReferencedAssembly", s_mri_asm);
    const U32 mr_mri_file = b.add_memberref(mrp_typeref(tr_mri), "get_FileName", {0x20, 0x00, 0x0e});
    File s_mri_loc = {0x20, 0x00}; append(s_mri_loc, sig_val(tr_rloc));
    const U32 mr_mri_loc = b.add_memberref(mrp_typeref(tr_mri), "get_ResourceLocation", s_mri_loc);
    // String.op_Equality(string, string) -> bool
    const U32 mr_str_eq = b.add_memberref(mrp_typeref(tr_str), "op_Equality", {0x00, 0x02, 0x02, 0x0e, 0x0e});
    // Exception.get_HResult() -> int32, Exception..ctor() -> void, Exception.GetBaseException() -> Exception
    const U32 mr_get_hr = b.add_memberref(mrp_typeref(tr_ex), "get_HResult", {0x20, 0x00, 0x08});
    const U32 mr_ex_ctor = b.add_memberref(mrp_typeref(tr_ex), ".ctor", {0x20, 0x00, 0x01});
    File s_get_base_ex = {0x20, 0x00}; append(s_get_base_ex, sig_class(tr_ex));
    const U32 mr_get_base_ex = b.add_memberref(mrp_typeref(tr_ex), "GetBaseException", s_get_base_ex);
    // Stream methods
    const U32 mr_can_read = b.add_memberref(mrp_typeref(tr_stream), "get_CanRead", {0x20, 0x00, 0x02});
    const U32 mr_can_seek = b.add_memberref(mrp_typeref(tr_stream), "get_CanSeek", {0x20, 0x00, 0x02});
    const U32 mr_can_write = b.add_memberref(mrp_typeref(tr_stream), "get_CanWrite", {0x20, 0x00, 0x02});
    const U32 mr_get_len = b.add_memberref(mrp_typeref(tr_stream), "get_Length", {0x20, 0x00, 0x0a});
    const U32 mr_get_pos = b.add_memberref(mrp_typeref(tr_stream), "get_Position", {0x20, 0x00, 0x0a});
    const U32 mr_set_pos = b.add_memberref(mrp_typeref(tr_stream), "set_Position", {0x20, 0x01, 0x01, 0x0a});
    const U32 mr_read_arr = b.add_memberref(mrp_typeref(tr_stream), "Read", {0x20, 0x03, 0x08, 0x1d, 0x05, 0x08, 0x08});
    File s_read_span = {0x20, 0x01, 0x08}; append(s_read_span, ts_span_byte);
    const U32 mr_read_span = b.add_memberref(mrp_typeref(tr_stream), "Read", s_read_span);
    const U32 mr_read_byte = b.add_memberref(mrp_typeref(tr_stream), "ReadByte", {0x20, 0x00, 0x08});
    File s_seek = {0x20, 0x02, 0x0a, 0x0a}; append(s_seek, sig_val(tr_seek));
    const U32 mr_seek = b.add_memberref(mrp_typeref(tr_stream), "Seek", s_seek);
    const U32 mr_dispose = b.add_memberref(mrp_typeref(tr_stream), "Dispose", {0x20, 0x00, 0x01});
    // Span<byte>::.ctor(byte[])
    const U32 mr_span_ctor = b.add_memberref(mrp_typespec(ts_span), ".ctor", {0x20, 0x01, 0x01, 0x1d, 0x13, 0x00});
    // ArgumentException.get_ParamName() -> string
    const U32 mr_get_param_name = b.add_memberref(mrp_typeref(tr_arg), "get_ParamName", {0x20, 0x00, 0x0e});
    // GC.Collect() -> void
    const U32 mr_gc_collect = b.add_memberref(mrp_typeref(tr_gc), "Collect", {0x00, 0x00, 0x01});
    // Vector128.Create(int32, int32, int32, int32) -> Vector128<int32>
    File s_v128_create = {0x00, 0x04};
    append(s_v128_create, ts_vec128_i32_sig);
    s_v128_create.insert(s_v128_create.end(), {0x08, 0x08, 0x08, 0x08});
    const U32 mr_v128_create = b.add_memberref(mrp_typeref(tr_vec128_static), "Create", s_v128_create);
    // Vector128<int32>.get_Item(int32) -> !0
    const U32 mr_v128_get_item = b.add_memberref(mrp_typespec(ts_vec128_i32), "get_Item", {0x20, 0x01, 0x13, 0x00, 0x08});
    // Matrix4x4 diagonal fields + GetDeterminant() -> float32
    const U32 mr_m4x4_m11 = b.add_memberref(mrp_typeref(tr_m4x4), "M11", {0x06, 0x0c});
    const U32 mr_m4x4_m22 = b.add_memberref(mrp_typeref(tr_m4x4), "M22", {0x06, 0x0c});
    const U32 mr_m4x4_m33 = b.add_memberref(mrp_typeref(tr_m4x4), "M33", {0x06, 0x0c});
    const U32 mr_m4x4_m44 = b.add_memberref(mrp_typeref(tr_m4x4), "M44", {0x06, 0x0c});
    const U32 mr_m4x4_det = b.add_memberref(mrp_typeref(tr_m4x4), "GetDeterminant", {0x20, 0x00, 0x0c});

    // #US string literals
    const U32 us_hello = b.add_us("Sample.Res.hello.txt");
    const U32 us_hello_short = b.add_us("hello.txt");
    const U32 us_bin = b.add_us("Sample.Res.bin.dat");
    const U32 us_empty_res = b.add_us("Sample.Res.empty.dat");
    const U32 us_missing = b.add_us("Sample.Res.missing");
    const U32 us_blank = b.add_us("");
    // "Sample.Res.\u4E2D\u6587_\uD83D\uDE00.txt"
    const U32 us_uni = b.add_us_utf16({
        'S','a','m','p','l','e','.','R','e','s','.',
        0x4e2du, 0x6587u, '_', 0xd83du, 0xde00u,
        '.','t','x','t'
    });
    const U32 us_core_strings = b.add_us("System.Private.CoreLib.Strings.resources");
    const U32 us_core_xml = b.add_us("ILLink.Descriptors.xml");
    const U32 us_col_sr = b.add_us("FxResources.System.Collections.SR.resources");
    // Lossy UTF-16 literals (embedded NUL & unpaired surrogates — DEFECT-B2-2)
    const U32 us_nul = b.add_us_utf16({'a', 0x0000u, 'b'});
    const U32 us_hi_sur = b.add_us_utf16({0xd800u});
    const U32 us_lo_sur = b.add_us_utf16({0xdc00u});
    const U32 us_rev_sur = b.add_us_utf16({0xdc00u, 0xd800u});
    const U32 us_trail_hi = b.add_us_utf16({'x', 0xd800u});
    // Exact .NET 10.0.14 ArgumentException.ParamName oracle strings
    const U32 us_p_type = b.add_us("type");
    const U32 us_p_value = b.add_us("value");
    const U32 us_p_buffer = b.add_us("buffer");
    const U32 us_p_offset = b.add_us("offset");
    const U32 us_p_count = b.add_us("count");

    // TypeDef 2: Sample.Res.Anchor
    const U32 td_anchor = b.add_typedef(0x00100101u, "Sample.Res", "Anchor", tdor_typeref(tr_obj));
    // TypeDef 3: Sample.Res.Probes
    (void)b.add_typedef(0x00100181u, "Sample.Res", "Probes", tdor_typeref(tr_obj));

    const File sig_i32_i32 = {0x00, 0x01, 0x08, 0x08};

    auto emit_asm_of = [&](Il& il, U32 type_tok) {
        il.ldtoken(type_tok);
        il.call(mr_gtfh);
        il.callvirt(mr_get_asm);
    };

    // 1. CheckUserNames(int32 x) -> 42 + x
    {
        // locals: 0 = string[]
        const U32 loc = b.add_locals_sig({0x07, 0x01, 0x1d, 0x0e});
        Il il;
        emit_asm_of(il, td_anchor);
        il.callvirt(mr_get_names);
        il.stloc(0);
        il.ldloc(0); il.op(0x8e); il.op(0x69); il.i32(4);  // ldlen; conv.i4; 4
        const U32 b_len = il.br(0x40);  // bne.un
        auto check_elem = [&](int idx, U32 lit) {
            il.ldloc(0); il.i32(idx); il.op(0x9a);  // ldelem.ref
            il.ldstr(lit);
            il.call(mr_str_eq);
            return il.br(0x39);  // brfalse
        };
        const U32 b0 = check_elem(0, us_hello);
        const U32 b1 = check_elem(1, us_bin);
        const U32 b2 = check_elem(2, us_empty_res);
        const U32 b3 = check_elem(3, us_uni);
        il.i32(42); il.ldarg(0); il.op(0x58); il.ret();
        il.patch(b_len); il.patch(b0); il.patch(b1); il.patch(b2); il.patch(b3);
        il.i32(-1); il.ret();
        b.add_method("CheckUserNames", 0x0096u, sig_i32_i32, il, 8, loc);
    }

    // 2. CheckUserInfo(int32 x) -> 100 + x
    {
        // locals: 0 = Assembly, 1 = ManifestResourceInfo, 2 = int32 mask
        File lsig = {0x07, 0x03};
        append(lsig, sig_class(tr_asm));
        append(lsig, sig_class(tr_mri));
        lsig.push_back(0x08);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<EhClause> ehs;
        emit_asm_of(il, td_anchor); il.stloc(0);
        il.ldloc(0); il.ldstr(us_hello); il.callvirt(mr_get_info); il.stloc(1);
        il.ldloc(1); const U32 b_null = il.br(0x39);
        il.ldloc(1); il.callvirt(mr_mri_asm); const U32 b_ra = il.br(0x3a);
        il.ldloc(1); il.callvirt(mr_mri_file); const U32 b_fn = il.br(0x3a);
        il.ldloc(1); il.callvirt(mr_mri_loc); il.i32(5); const U32 b_loc = il.br(0x40);
        il.ldloc(0); il.ldstr(us_missing); il.callvirt(mr_get_info); const U32 b_miss = il.br(0x3a);
        il.i32(0); il.stloc(2);

        // try { asm.GetManifestResourceInfo(null); } catch (ArgumentNullException e) { if (HR == 0x80004003) mask |= 1; }
        auto catch_check = [&](U32 ex_tr, std::int32_t expected_hr, std::int32_t bit, auto emit_try) {
            const U32 t0 = il.here();
            emit_try();
            const U32 lv1 = il.br(0xdd);  // leave
            const U32 h0 = il.here();
            il.callvirt(mr_get_hr);
            il.i32(expected_hr);
            const U32 skip = il.br(0x40);
            il.ldloc(2); il.i32(bit); il.op(0x60); il.stloc(2);
            il.patch(skip);
            const U32 lv2 = il.br(0xdd);
            const U32 h_end = il.here();
            il.patch(lv1); il.patch(lv2);
            ehs.push_back({0u, t0, h0 - t0, h0, h_end - h0, ex_tr});
        };
        catch_check(tr_arg_null, static_cast<std::int32_t>(0x80004003u), 1, [&] {
            il.ldloc(0); il.ldnull(); il.callvirt(mr_get_info); il.pop();
        });
        catch_check(tr_arg, static_cast<std::int32_t>(0x80070057u), 2, [&] {
            il.ldloc(0); il.ldstr(us_blank); il.callvirt(mr_get_info); il.pop();
        });
        il.ldloc(2); il.i32(3); const U32 b_m = il.br(0x40);
        il.i32(100); il.ldarg(0); il.op(0x58); il.ret();
        il.patch(b_null); il.patch(b_ra); il.patch(b_fn); il.patch(b_loc);
        il.patch(b_miss); il.patch(b_m);
        il.i32(-1); il.ret();
        b.add_method("CheckUserInfo", 0x0096u, sig_i32_i32, il, 8, loc, ehs);
    }

    // 3. CheckUserStreamOps(int32 x) -> 777 + x
    {
        // locals: 0 = Assembly, 1 = Stream, 2 = byte[] arr, 3 = byte[] spanBuf
        File lsig = {0x07, 0x04};
        append(lsig, sig_class(tr_asm));
        append(lsig, sig_class(tr_stream));
        lsig.push_back(0x1d); lsig.push_back(0x05);
        lsig.push_back(0x1d); lsig.push_back(0x05);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<U32> fails;
        auto fail_if_false = [&]() { fails.push_back(il.br(0x39)); };
        auto fail_if_true = [&]() { fails.push_back(il.br(0x3a)); };
        auto fail_if_ne = [&]() { fails.push_back(il.br(0x40)); };

        emit_asm_of(il, td_anchor); il.stloc(0);
        // miss -> null
        il.ldloc(0); il.ldstr(us_missing); il.callvirt(mr_get_stream); fail_if_true();
        // open bin.dat (256 B)
        il.ldloc(0); il.ldstr(us_bin); il.callvirt(mr_get_stream); il.stloc(1);
        il.ldloc(1); fail_if_false();
        il.ldloc(1); il.callvirt(mr_can_read); fail_if_false();
        il.ldloc(1); il.callvirt(mr_can_seek); fail_if_false();
        il.ldloc(1); il.callvirt(mr_can_write); fail_if_true();
        il.ldloc(1); il.callvirt(mr_get_len); il.i64(256); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_get_pos); il.i64(0); fail_if_ne();
        // Read(byte[], 4, 32)
        il.i32(40); il.newarr(tr_byte); il.stloc(2);
        il.ldloc(1); il.ldloc(2); il.i32(4); il.i32(32); il.callvirt(mr_read_arr); il.i32(32); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_get_pos); il.i64(32); fail_if_ne();
        il.ldloc(2); il.i32(3); il.op(0x91); il.i32(0); fail_if_ne();
        il.ldloc(2); il.i32(4); il.op(0x91); il.i32(0); fail_if_ne();
        il.ldloc(2); il.i32(35); il.op(0x91); il.i32(31); fail_if_ne();
        il.ldloc(2); il.i32(36); il.op(0x91); il.i32(0); fail_if_ne();
        // Read(Span<byte>) via new Span<byte>(byte[16]) -> ManifestResourceStream::Read(Span<byte>) -> ReadCore
        il.i32(16); il.newarr(tr_byte); il.stloc(3);
        il.ldloc(1); il.ldloc(3); il.newobj(mr_span_ctor); il.callvirt(mr_read_span); il.i32(16); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_get_pos); il.i64(48); fail_if_ne();
        il.ldloc(3); il.i32(0); il.op(0x91); il.i32(32); fail_if_ne();
        il.ldloc(3); il.i32(15); il.op(0x91); il.i32(47); fail_if_ne();
        // ReadByte
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(48); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(49); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_get_pos); il.i64(50); fail_if_ne();
        // Seek Begin / Current / End / EOF / Position past end
        il.ldloc(1); il.i64(10); il.i32(0); il.callvirt(mr_seek); il.i64(10); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(10); fail_if_ne();
        il.ldloc(1); il.i64(5); il.i32(1); il.callvirt(mr_seek); il.i64(16); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(16); fail_if_ne();
        il.ldloc(1); il.i64(-2); il.i32(2); il.callvirt(mr_seek); il.i64(254); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(254); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(255); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(-1); fail_if_ne();
        il.ldloc(1); il.ldloc(2); il.i32(0); il.i32(8); il.callvirt(mr_read_arr); il.i32(0); fail_if_ne();
        il.ldloc(1); il.i64(300); il.callvirt(mr_set_pos);
        il.ldloc(1); il.callvirt(mr_get_pos); il.i64(300); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(-1); fail_if_ne();
        // Double Dispose
        il.ldloc(1); il.callvirt(mr_dispose);
        il.ldloc(1); il.callvirt(mr_dispose);
        il.ldloc(1); il.callvirt(mr_can_read); fail_if_true();
        il.ldloc(1); il.callvirt(mr_can_seek); fail_if_true();
        il.ldloc(1); il.callvirt(mr_can_write); fail_if_true();
        // Empty 0-byte resource
        il.ldloc(0); il.ldstr(us_empty_res); il.callvirt(mr_get_stream); il.stloc(1);
        il.ldloc(1); fail_if_false();
        il.ldloc(1); il.callvirt(mr_get_len); il.i64(0); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(-1); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_dispose);
        // Unicode + surrogate pair emoji resource
        il.ldloc(0); il.ldstr(us_uni); il.callvirt(mr_get_stream); il.stloc(1);
        il.ldloc(1); fail_if_false();
        il.ldloc(1); il.callvirt(mr_get_len); il.i64(12); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32('s'); fail_if_ne();
        il.ldloc(1); il.i64(-1); il.i32(2); il.callvirt(mr_seek); il.i64(11); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32('k'); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_dispose);

        il.i32(777); il.ldarg(0); il.op(0x58); il.ret();
        for (const auto p : fails) il.patch(p);
        il.i32(-1); il.ret();
        b.add_method("CheckUserStreamOps", 0x0096u, sig_i32_i32, il, 8, loc);
    }

    // 4. CheckUserExceptions(int32 x) -> 0x7FFFF + x (19/19 exception paths + HResults!)
    {
        File lsig = {0x07, 0x04};
        append(lsig, sig_class(tr_asm));
        append(lsig, sig_class(tr_stream));
        lsig.push_back(0x1d); lsig.push_back(0x05);
        lsig.push_back(0x08);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<EhClause> ehs;
        emit_asm_of(il, td_anchor); il.stloc(0);
        il.i32(0); il.stloc(3);

        auto catch_bit = [&](U32 ex_tr, U32 expected_hr, int bit, auto emit_try) {
            const U32 t0 = il.here();
            emit_try();
            const U32 lv1 = il.br(0xdd);
            const U32 h0 = il.here();
            il.callvirt(mr_get_hr);
            il.i32(static_cast<std::int32_t>(expected_hr));
            const U32 skip = il.br(0x40);
            il.ldloc(3); il.i32(1 << bit); il.op(0x60); il.stloc(3);
            il.patch(skip);
            const U32 lv2 = il.br(0xdd);
            const U32 h_end = il.here();
            il.patch(lv1); il.patch(lv2);
            ehs.push_back({0u, t0, h0 - t0, h0, h_end - h0, ex_tr});
        };

        catch_bit(tr_arg_null, 0x80004003u, 0, [&] { il.ldloc(0); il.ldnull(); il.callvirt(mr_get_stream); il.pop(); });
        catch_bit(tr_arg, 0x80070057u, 1, [&] { il.ldloc(0); il.ldstr(us_blank); il.callvirt(mr_get_stream); il.pop(); });
        catch_bit(tr_arg_null, 0x80004003u, 2, [&] { il.ldloc(0); il.ldnull(); il.ldnull(); il.callvirt(mr_get_stream_t); il.pop(); });

        il.ldloc(0); il.ldstr(us_hello); il.callvirt(mr_get_stream); il.stloc(1);
        il.i32(4); il.newarr(tr_byte); il.stloc(2);

        catch_bit(tr_arg_oor, 0x80131502u, 3, [&] { il.ldloc(1); il.i64(-1); il.callvirt(mr_set_pos); });
        catch_bit(tr_io, 0x80131620u, 4, [&] { il.ldloc(1); il.i64(-1); il.i32(0); il.callvirt(mr_seek); il.pop(); });
        catch_bit(tr_arg, 0x80070057u, 5, [&] { il.ldloc(1); il.i64(0); il.i32(99); il.callvirt(mr_seek); il.pop(); });
        catch_bit(tr_arg_null, 0x80004003u, 6, [&] { il.ldloc(1); il.ldnull(); il.i32(0); il.i32(1); il.callvirt(mr_read_arr); il.pop(); });
        catch_bit(tr_arg_oor, 0x80131502u, 7, [&] { il.ldloc(1); il.ldloc(2); il.i32(-1); il.i32(1); il.callvirt(mr_read_arr); il.pop(); });
        catch_bit(tr_arg_oor, 0x80131502u, 8, [&] { il.ldloc(1); il.ldloc(2); il.i32(0); il.i32(-1); il.callvirt(mr_read_arr); il.pop(); });
        catch_bit(tr_arg_oor, 0x80131502u, 9, [&] { il.ldloc(1); il.ldloc(2); il.i32(3); il.i32(2); il.callvirt(mr_read_arr); il.pop(); });

        il.ldloc(1); il.callvirt(mr_dispose);

        catch_bit(tr_od, 0x80131622u, 10, [&] { il.ldloc(1); il.callvirt(mr_get_len); il.pop(); });
        catch_bit(tr_od, 0x80131622u, 11, [&] { il.ldloc(1); il.callvirt(mr_get_pos); il.pop(); });
        catch_bit(tr_od, 0x80131622u, 12, [&] { il.ldloc(1); il.i64(0); il.callvirt(mr_set_pos); });
        catch_bit(tr_arg_oor, 0x80131502u, 13, [&] { il.ldloc(1); il.i64(-1); il.callvirt(mr_set_pos); });
        catch_bit(tr_od, 0x80131622u, 14, [&] { il.ldloc(1); il.i64(0); il.i32(0); il.callvirt(mr_seek); il.pop(); });
        catch_bit(tr_od, 0x80131622u, 15, [&] { il.ldloc(1); il.callvirt(mr_read_byte); il.pop(); });
        catch_bit(tr_od, 0x80131622u, 16, [&] { il.ldloc(1); il.ldloc(2); il.i32(0); il.i32(1); il.callvirt(mr_read_arr); il.pop(); });
        catch_bit(tr_od, 0x80131622u, 17, [&] { il.ldloc(1); il.ldloc(2); il.newobj(mr_span_ctor); il.callvirt(mr_read_span); il.pop(); });
        catch_bit(tr_arg_null, 0x80004003u, 18, [&] { il.ldloc(1); il.ldnull(); il.i32(0); il.i32(1); il.callvirt(mr_read_arr); il.pop(); });

        il.ldloc(3); il.ldarg(0); il.op(0x58); il.ret();
        b.add_method("CheckUserExceptions", 0x0096u, sig_i32_i32, il, 8, loc, ehs);
    }

    // 5. CheckTypeOverload(int32 x) -> 555 + x (exercises 0x060085E5 original Type::get_Namespace)
    {
        File lsig = {0x07, 0x02};
        append(lsig, sig_class(tr_asm));
        append(lsig, sig_class(tr_stream));
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<U32> fails;
        auto fail_if_false = [&]() { fails.push_back(il.br(0x39)); };
        auto fail_if_true = [&]() { fails.push_back(il.br(0x3a)); };
        auto fail_if_ne = [&]() { fails.push_back(il.br(0x40)); };

        emit_asm_of(il, td_anchor); il.stloc(0);
        // (typeof(Anchor), "hello.txt") -> "Sample.Res.hello.txt" (22 B)
        il.ldloc(0); il.ldtoken(td_anchor); il.call(mr_gtfh); il.ldstr(us_hello_short);
        il.callvirt(mr_get_stream_t); il.stloc(1);
        il.ldloc(1); fail_if_false();
        il.ldloc(1); il.callvirt(mr_get_len); il.i64(22); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32('H'); fail_if_ne();
        il.ldloc(1); il.i64(-1); il.i32(2); il.callvirt(mr_seek); il.i64(21); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(0x93); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_dispose);
        // (null, "Sample.Res.hello.txt") -> hit (22 B)
        il.ldloc(0); il.ldnull(); il.ldstr(us_hello); il.callvirt(mr_get_stream_t); il.stloc(1);
        il.ldloc(1); fail_if_false();
        il.ldloc(1); il.callvirt(mr_get_len); il.i64(22); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_dispose);
        // (typeof(Anchor), null) -> miss (null)
        il.ldloc(0); il.ldtoken(td_anchor); il.call(mr_gtfh); il.ldnull();
        il.callvirt(mr_get_stream_t); fail_if_true();

        il.i32(555); il.ldarg(0); il.op(0x58); il.ret();
        for (const auto p : fails) il.patch(p);
        il.i32(-1); il.ret();
        b.add_method("CheckTypeOverload", 0x0096u, sig_i32_i32, il, 8, loc);
    }

    // 6. CheckCoreLibAndFacade(int32 x) -> sampled checksum of Strings.resources ^ x
    {
        // locals: 0 = Assembly, 1 = Stream, 2 = byte[] all, 3 = int32 checksum, 4 = int32 i, 5 = string[]
        File lsig = {0x07, 0x06};
        append(lsig, sig_class(tr_asm));
        append(lsig, sig_class(tr_stream));
        lsig.push_back(0x1d); lsig.push_back(0x05);
        lsig.push_back(0x08);
        lsig.push_back(0x08);
        lsig.push_back(0x1d); lsig.push_back(0x0e);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<U32> fails;
        auto fail_if_false = [&]() { fails.push_back(il.br(0x39)); };
        auto fail_if_ne = [&]() { fails.push_back(il.br(0x40)); };

        // CoreLib assembly
        emit_asm_of(il, tr_obj); il.stloc(0);
        il.ldloc(0); il.callvirt(mr_get_names); il.stloc(5);
        il.ldloc(5); il.op(0x8e); il.op(0x69); il.i32(4); fail_if_ne();
        il.ldloc(5); il.i32(0); il.op(0x9a); il.ldstr(us_core_strings); il.call(mr_str_eq); fail_if_false();
        il.ldloc(5); il.i32(1); il.op(0x9a); il.ldstr(us_core_xml); il.call(mr_str_eq); fail_if_false();

        // System.Private.CoreLib.Strings.resources (195,359 B, magic 0xBEEFCACE)
        il.ldloc(0); il.ldstr(us_core_strings); il.callvirt(mr_get_stream); il.stloc(1);
        il.ldloc(1); fail_if_false();
        il.ldloc(1); il.callvirt(mr_get_len); il.i64(195359); fail_if_ne();
        il.i32(195359); il.newarr(tr_byte); il.stloc(2);
        il.ldloc(1); il.ldloc(2); il.i32(0); il.i32(195359); il.callvirt(mr_read_arr); il.i32(195359); fail_if_ne();
        il.ldloc(2); il.i32(0); il.op(0x91); il.i32(0xce); fail_if_ne();
        il.ldloc(2); il.i32(1); il.op(0x91); il.i32(0xca); fail_if_ne();
        il.ldloc(2); il.i32(2); il.op(0x91); il.i32(0xef); fail_if_ne();
        il.ldloc(2); il.i32(3); il.op(0x91); il.i32(0xbe); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_dispose);

        // checksum loop: stride 17 across all 195,359 bytes + last byte
        il.i32(0); il.stloc(3);
        il.i32(0); il.stloc(4);
        const U32 loop_top = il.here();
        il.ldloc(4); il.i32(195359);
        const U32 loop_end = il.br(0x3c);  // bge
        il.ldloc(3); il.i32(31); il.op(0x5a); il.ldloc(2); il.ldloc(4); il.op(0x91); il.op(0x58); il.stloc(3);
        il.ldloc(4); il.i32(17); il.op(0x58); il.stloc(4);
        const U32 back = il.br(0x38);
        // patch back to loop_top
        {
            const auto diff = static_cast<std::int32_t>(loop_top) - static_cast<std::int32_t>(back + 4);
            for (U32 k = 0; k < 4; ++k) il.b[back + k] = static_cast<U8>((static_cast<U32>(diff) >> (8 * k)) & 0xffu);
        }
        il.patch(loop_end);
        il.ldloc(3); il.i32(31); il.op(0x5a); il.ldloc(2); il.i32(195358); il.op(0x91); il.op(0x58); il.stloc(3);

        // ILLink.Descriptors.xml (53,618 B, "<linker>")
        il.ldloc(0); il.ldstr(us_core_xml); il.callvirt(mr_get_stream); il.stloc(1);
        il.ldloc(1); fail_if_false();
        il.ldloc(1); il.callvirt(mr_get_len); il.i64(53618); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32('<'); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32('l'); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_dispose);
        il.ldloc(0); il.ldstr(us_core_xml); il.callvirt(mr_get_info); il.callvirt(mr_mri_loc); il.i32(5); fail_if_ne();

        // Facade: System.Collections.dll -> FxResources.System.Collections.SR.resources (4,645 B, 0xBEEFCACE)
        emit_asm_of(il, tr_sc); il.stloc(0);
        il.ldloc(0); il.callvirt(mr_get_names); il.stloc(5);
        il.ldloc(5); il.op(0x8e); il.op(0x69); il.i32(2); fail_if_ne();
        il.ldloc(5); il.i32(0); il.op(0x9a); il.ldstr(us_col_sr); il.call(mr_str_eq); fail_if_false();
        il.ldloc(0); il.ldstr(us_col_sr); il.callvirt(mr_get_stream); il.stloc(1);
        il.ldloc(1); fail_if_false();
        il.ldloc(1); il.callvirt(mr_get_len); il.i64(4645); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(0xce); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(0xca); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(0xef); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_read_byte); il.i32(0xbe); fail_if_ne();
        il.ldloc(1); il.callvirt(mr_dispose);

        il.ldloc(3); il.ldarg(0); il.op(0x61); il.ret();  // xor
        for (const auto p : fails) il.patch(p);
        il.i32(-1); il.ret();
        b.add_method("CheckCoreLibAndFacade", 0x0096u, sig_i32_i32, il, 8, loc);
    }

    // 7. CheckLossyNames(int32 x) -> 888 + x (DEFECT-B2-2 / EXPLOIT-5A)
    // Mutates heap first (op.wrote = true) then queries embedded NUL & lone surrogates:
    // MUST return null cleanly with zero exception and zero domain fault!
    {
        File lsig = {0x07, 0x02};
        append(lsig, sig_class(tr_asm));
        lsig.push_back(0x1d); lsig.push_back(0x05);  // byte[]
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<U32> fails;
        // Allocate & write heap byte[] so op.wrote == true before lossy lookups
        il.i32(4); il.newarr(tr_byte); il.stloc(1);
        il.ldloc(1); il.i32(0); il.i32(0x55); il.op(0x9c);  // stelem.i1
        emit_asm_of(il, td_anchor); il.stloc(0);
        for (const U32 lit : {us_nul, us_hi_sur, us_lo_sur, us_rev_sur, us_trail_hi}) {
            il.ldloc(0); il.ldstr(lit); il.callvirt(mr_get_stream);
            fails.push_back(il.br(0x3a));  // brtrue -> fail (must be null)
        }
        for (const U32 lit : {us_nul, us_hi_sur, us_lo_sur}) {
            il.ldloc(0); il.ldstr(lit); il.callvirt(mr_get_info);
            fails.push_back(il.br(0x3a));  // brtrue -> fail (must be null)
        }
        il.i32(888); il.ldarg(0); il.op(0x58); il.ret();
        for (const auto p : fails) il.patch(p);
        il.i32(-1); il.ret();
        b.add_method("CheckLossyNames", 0x0096u, sig_i32_i32, il, 8, loc);
    }

    // 8. VirtualStage8_GetBaseEx(int32 x) -> 601 + x (DEFECT-B2-3 part 1)
    // NO new Exception() anywhere in method: catching IOException from Seek(-1, Begin)
    // and calling virtual ex.GetBaseException() MUST pass Stage 8 and execute cleanly!
    {
        File lsig = {0x07, 0x03};
        append(lsig, sig_class(tr_stream));
        append(lsig, sig_class(tr_ex));
        lsig.push_back(0x08);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<EhClause> ehs;
        emit_asm_of(il, td_anchor);
        il.ldstr(us_hello); il.callvirt(mr_get_stream); il.stloc(0);
        il.i32(0); il.stloc(2);
        const U32 t0 = il.here();
        il.ldloc(0); il.i64(-1); il.i32(0); il.callvirt(mr_seek); il.pop();
        const U32 lv1 = il.br(0xdd);
        const U32 h0 = il.here();
        il.callvirt(mr_get_base_ex);
        il.stloc(1);
        il.ldloc(1); il.callvirt(mr_get_hr);
        il.i32(static_cast<std::int32_t>(0x80131620u));
        const U32 skip = il.br(0x40);
        il.i32(1); il.stloc(2);
        il.patch(skip);
        const U32 lv2 = il.br(0xdd);
        const U32 h_end = il.here();
        il.patch(lv1); il.patch(lv2);
        ehs.push_back({0u, t0, h0 - t0, h0, h_end - h0, tr_io});
        il.ldloc(0); il.callvirt(mr_dispose);
        il.ldloc(2); il.i32(1); const U32 bad = il.br(0x40);
        il.i32(601); il.ldarg(0); il.op(0x58); il.ret();
        il.patch(bad);
        il.i32(-1); il.ret();
        b.add_method("VirtualStage8_GetBaseEx", 0x0096u, sig_i32_i32, il, 8, loc, ehs);
    }

    // 9. VirtualTrap_IOAndDisposed(int32 x) -> 602 + x (DEFECT-B2-3 part 2)
    // Live new Exception() puts System.Exception into receivers_; catching EVERY R9
    // resource exception (IOException, ObjectDisposedException from ReadByte & get_Length,
    // ArgumentNullException, ArgumentException, ArgumentOutOfRangeException) and invoking
    // virtual ex.GetBaseException() MUST NOT trap with Unprepared virtual receiver!
    {
        File lsig = {0x07, 0x04};
        append(lsig, sig_class(tr_asm));
        append(lsig, sig_class(tr_stream));
        append(lsig, sig_class(tr_ex));
        lsig.push_back(0x08);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<EhClause> ehs;
        // Live new Exception() + virtual GetBaseException() so System.Exception is in receivers_
        il.newobj(mr_ex_ctor); il.callvirt(mr_get_base_ex); il.stloc(2);
        emit_asm_of(il, td_anchor); il.stloc(0);
        il.ldloc(0); il.ldstr(us_hello); il.callvirt(mr_get_stream); il.stloc(1);
        il.i32(0); il.stloc(3);

        auto catch_v = [&](U32 ex_tr, U32 expected_hr, int bit, auto emit_try) {
            const U32 t0 = il.here();
            emit_try();
            const U32 lv1 = il.br(0xdd);
            const U32 h0 = il.here();
            il.callvirt(mr_get_base_ex);
            il.callvirt(mr_get_hr);
            il.i32(static_cast<std::int32_t>(expected_hr));
            const U32 skip = il.br(0x40);
            il.ldloc(3); il.i32(1 << bit); il.op(0x60); il.stloc(3);
            il.patch(skip);
            const U32 lv2 = il.br(0xdd);
            const U32 h_end = il.here();
            il.patch(lv1); il.patch(lv2);
            ehs.push_back({0u, t0, h0 - t0, h0, h_end - h0, ex_tr});
        };

        catch_v(tr_io, 0x80131620u, 0, [&] { il.ldloc(1); il.i64(-1); il.i32(0); il.callvirt(mr_seek); il.pop(); });
        catch_v(tr_arg_null, 0x80004003u, 1, [&] { il.ldloc(0); il.ldnull(); il.callvirt(mr_get_stream); il.pop(); });
        catch_v(tr_arg, 0x80070057u, 2, [&] { il.ldloc(0); il.ldstr(us_blank); il.callvirt(mr_get_stream); il.pop(); });
        catch_v(tr_arg_oor, 0x80131502u, 3, [&] { il.ldloc(1); il.i64(-1); il.callvirt(mr_set_pos); });
        il.ldloc(1); il.callvirt(mr_dispose);
        catch_v(tr_od, 0x80131622u, 4, [&] { il.ldloc(1); il.callvirt(mr_read_byte); il.pop(); });
        catch_v(tr_od, 0x80131622u, 5, [&] { il.ldloc(1); il.callvirt(mr_get_len); il.pop(); });

        il.ldloc(3); il.i32(0x3f); const U32 bad = il.br(0x40);
        il.i32(602); il.ldarg(0); il.op(0x58); il.ret();
        il.patch(bad);
        il.i32(-1); il.ret();
        b.add_method("VirtualTrap_IOAndDisposed", 0x0096u, sig_i32_i32, il, 8, loc, ehs);
    }

    // 10. ReadCoreStringsN(int32 iters) -> iters * 390718 (DEFECT-B2-5)
    // Reads CoreLib Strings.resources (195,359 B = 12 chunks of 16 KiB) via BOTH
    // Read(Span<byte>) and Read(byte[], 0, 195359) in a loop of `iters` iterations.
    {
        // locals: 0 = Assembly, 1 = Stream, 2 = byte[] buf, 3 = int32 total, 4 = int32 i
        File lsig = {0x07, 0x05};
        append(lsig, sig_class(tr_asm));
        append(lsig, sig_class(tr_stream));
        lsig.push_back(0x1d); lsig.push_back(0x05);
        lsig.push_back(0x08);
        lsig.push_back(0x08);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        emit_asm_of(il, tr_obj); il.stloc(0);
        il.i32(195359); il.newarr(tr_byte); il.stloc(2);
        il.i32(0); il.stloc(3);
        il.i32(0); il.stloc(4);
        const U32 loop_top = il.here();
        il.ldloc(4); il.ldarg(0);
        const U32 loop_end = il.br(0x3c);  // bge
        il.ldloc(0); il.ldstr(us_core_strings); il.callvirt(mr_get_stream); il.stloc(1);
        il.ldloc(3);
        il.ldloc(1); il.ldloc(2); il.newobj(mr_span_ctor); il.callvirt(mr_read_span);
        il.op(0x58); il.stloc(3);
        il.ldloc(1); il.i64(0); il.callvirt(mr_set_pos);
        il.ldloc(3);
        il.ldloc(1); il.ldloc(2); il.i32(0); il.i32(195359); il.callvirt(mr_read_arr);
        il.op(0x58); il.stloc(3);
        il.ldloc(1); il.callvirt(mr_dispose);
        il.ldloc(4); il.i32(1); il.op(0x58); il.stloc(4);
        const U32 back = il.br(0x38);
        {
            const auto diff = static_cast<std::int32_t>(loop_top) - static_cast<std::int32_t>(back + 4);
            for (U32 k = 0; k < 4; ++k) il.b[back + k] = static_cast<U8>((static_cast<U32>(diff) >> (8 * k)) & 0xffu);
        }
        il.patch(loop_end);
        il.ldloc(3); il.ret();
        b.add_method("ReadCoreStringsN", 0x0096u, sig_i32_i32, il, 8, loc);
    }

    // 11. CheckParamNameParity(int32 x) -> 0x3FFFF + x (18/18 exact .NET 10.0.14 ParamName + HR checks)
    {
        // locals: 0 = Assembly, 1 = Stream, 2 = byte[], 3 = int32 mask, 4 = ArgumentException
        File lsig = {0x07, 0x05};
        append(lsig, sig_class(tr_asm));
        append(lsig, sig_class(tr_stream));
        lsig.push_back(0x1d); lsig.push_back(0x05);
        lsig.push_back(0x08);
        append(lsig, sig_class(tr_arg));
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        std::vector<EhClause> ehs;
        emit_asm_of(il, td_anchor); il.stloc(0);
        il.i32(0); il.stloc(3);

        auto catch_param = [&](U32 ex_tr, U32 expected_hr, U32 expected_param_us, int bit, auto emit_try) {
            const U32 t0 = il.here();
            emit_try();
            const U32 lv1 = il.br(0xdd);
            const U32 h0 = il.here();
            il.stloc(4);
            il.ldloc(4); il.callvirt(mr_get_hr);
            il.i32(static_cast<std::int32_t>(expected_hr));
            const U32 skip_hr = il.br(0x40);
            il.ldloc(4); il.callvirt(mr_get_param_name);
            U32 skip_pn = 0;
            if (expected_param_us == 0u) {
                skip_pn = il.br(0x3a);  // brtrue -> fail (must be null)
            } else {
                il.ldstr(expected_param_us);
                il.call(mr_str_eq);
                skip_pn = il.br(0x39);  // brfalse -> fail (must match literal)
            }
            il.ldloc(3); il.i32(1 << bit); il.op(0x60); il.stloc(3);
            il.patch(skip_hr);
            il.patch(skip_pn);
            const U32 lv2 = il.br(0xdd);
            const U32 h_end = il.here();
            il.patch(lv1); il.patch(lv2);
            ehs.push_back({0u, t0, h0 - t0, h0, h_end - h0, ex_tr});
        };

        // Assembly manifest resource lookups (verified against .NET 10.0.14 oracle)
        catch_param(tr_arg_null, 0x80004003u, 0u, 0, [&] { il.ldloc(0); il.ldnull(); il.callvirt(mr_get_stream); il.pop(); });
        catch_param(tr_arg, 0x80070057u, 0u, 1, [&] { il.ldloc(0); il.ldstr(us_blank); il.callvirt(mr_get_stream); il.pop(); });
        catch_param(tr_arg_null, 0x80004003u, 0u, 2, [&] { il.ldloc(0); il.ldnull(); il.callvirt(mr_get_info); il.pop(); });
        catch_param(tr_arg, 0x80070057u, 0u, 3, [&] { il.ldloc(0); il.ldstr(us_blank); il.callvirt(mr_get_info); il.pop(); });
        catch_param(tr_arg_null, 0x80004003u, us_p_type, 4, [&] { il.ldloc(0); il.ldnull(); il.ldnull(); il.callvirt(mr_get_stream_t); il.pop(); });
        catch_param(tr_arg, 0x80070057u, 0u, 5, [&] { il.ldloc(0); il.ldnull(); il.ldstr(us_blank); il.callvirt(mr_get_stream_t); il.pop(); });

        il.ldloc(0); il.ldstr(us_hello); il.callvirt(mr_get_stream); il.stloc(1);
        il.i32(4); il.newarr(tr_byte); il.stloc(2);

        // Open stream argument validation ParamName checks
        catch_param(tr_arg_oor, 0x80131502u, us_p_value, 6, [&] { il.ldloc(1); il.i64(-1); il.callvirt(mr_set_pos); });
        catch_param(tr_arg_null, 0x80004003u, us_p_buffer, 7, [&] { il.ldloc(1); il.ldnull(); il.i32(0); il.i32(1); il.callvirt(mr_read_arr); il.pop(); });
        catch_param(tr_arg_oor, 0x80131502u, us_p_offset, 8, [&] { il.ldloc(1); il.ldloc(2); il.i32(-1); il.i32(1); il.callvirt(mr_read_arr); il.pop(); });
        catch_param(tr_arg_oor, 0x80131502u, us_p_count, 9, [&] { il.ldloc(1); il.ldloc(2); il.i32(0); il.i32(-1); il.callvirt(mr_read_arr); il.pop(); });
        catch_param(tr_arg_oor, 0x80131502u, us_p_count, 10, [&] { il.ldloc(1); il.ldloc(2); il.i32(5); il.i32(0); il.callvirt(mr_read_arr); il.pop(); });
        catch_param(tr_arg_oor, 0x80131502u, us_p_count, 11, [&] { il.ldloc(1); il.ldloc(2); il.i32(3); il.i32(2); il.callvirt(mr_read_arr); il.pop(); });
        catch_param(tr_arg_oor, 0x80131502u, us_p_count, 12, [&] { il.ldloc(1); il.ldloc(2); il.i32(1); il.i32(INT32_MAX); il.callvirt(mr_read_arr); il.pop(); });
        catch_param(tr_arg, 0x80070057u, 0u, 13, [&] { il.ldloc(1); il.i64(0); il.i32(99); il.callvirt(mr_seek); il.pop(); });

        // Disposed stream argument validation precedence + ParamName checks
        il.ldloc(1); il.callvirt(mr_dispose);
        catch_param(tr_arg_oor, 0x80131502u, us_p_value, 14, [&] { il.ldloc(1); il.i64(-1); il.callvirt(mr_set_pos); });
        catch_param(tr_arg_null, 0x80004003u, us_p_buffer, 15, [&] { il.ldloc(1); il.ldnull(); il.i32(0); il.i32(1); il.callvirt(mr_read_arr); il.pop(); });
        catch_param(tr_arg_oor, 0x80131502u, us_p_offset, 16, [&] { il.ldloc(1); il.ldloc(2); il.i32(-1); il.i32(1); il.callvirt(mr_read_arr); il.pop(); });
        catch_param(tr_arg_oor, 0x80131502u, us_p_count, 17, [&] { il.ldloc(1); il.ldloc(2); il.i32(3); il.i32(2); il.callvirt(mr_read_arr); il.pop(); });

        il.ldloc(3); il.ldarg(0); il.op(0x58); il.ret();
        b.add_method("CheckParamNameParity", 0x0096u, sig_i32_i32, il, 8, loc, ehs);
    }

    // TypeDef 4: Sample.Res.HostBridge (R8 invoke_values + R9 seal_profile + ADR-0033 boxed SIMD)
    (void)b.add_typedef(0x00100181u, "Sample.Res", "HostBridge", tdor_typeref(tr_obj));
    const File sig_obj_i32 = {0x00, 0x01, 0x1c, 0x08};
    const File sig_i32_obj = {0x00, 0x01, 0x08, 0x1c};

    // OpenBinStream(int32 seed) -> object (live undisposed ManifestResourceStream positioned at seed)
    {
        File lsig = {0x07, 0x01};
        append(lsig, sig_class(tr_stream));
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        emit_asm_of(il, td_anchor);
        il.ldstr(us_bin);
        il.callvirt(mr_get_stream);
        il.stloc(0);
        il.ldloc(0); il.ldarg(0); il.op(0x6a); il.i32(0); il.callvirt(mr_seek); il.pop();
        il.ldloc(0); il.ret();
        b.add_method("OpenBinStream", 0x0096u, sig_obj_i32, il, 8, loc);
    }

    // ReadFromStream(object streamObj) -> (b0 << 16) | (b1 << 8) | (int)Position
    {
        File lsig = {0x07, 0x03};
        append(lsig, sig_class(tr_stream));
        lsig.push_back(0x08);
        lsig.push_back(0x08);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        il.ldarg(0); il.castclass(tr_stream); il.stloc(0);
        il.ldloc(0); il.callvirt(mr_read_byte); il.stloc(1);
        il.ldloc(0); il.callvirt(mr_read_byte); il.stloc(2);
        il.ldloc(1); il.i32(16); il.op(0x62);
        il.ldloc(2); il.i32(8); il.op(0x62); il.op(0x60);
        il.ldloc(0); il.callvirt(mr_get_pos); il.op(0x69); il.op(0x60);
        il.ret();
        b.add_method("ReadFromStream", 0x0096u, sig_i32_obj, il, 8, loc);
    }

    // MakeBoxedVector128(int32 baseVal) -> boxed Vector128<int32>(baseVal, +1, +2, +3)
    {
        Il il;
        il.ldarg(0);
        il.ldarg(0); il.i32(1); il.op(0x58);
        il.ldarg(0); il.i32(2); il.op(0x58);
        il.ldarg(0); il.i32(3); il.op(0x58);
        il.call(mr_v128_create);
        il.box(ts_vec128_i32);
        il.ret();
        b.add_method("MakeBoxedVector128", 0x0096u, sig_obj_i32, il, 8);
    }

    // ReadBoxedVector128(object boxed) -> v[0] + v[1]*10 + v[2]*100 + v[3]*1000
    {
        File lsig = {0x07, 0x01};
        append(lsig, ts_vec128_i32_sig);
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        il.ldarg(0); il.unbox_any(ts_vec128_i32); il.stloc(0);
        il.ldloca(0); il.i32(0); il.call(mr_v128_get_item);
        il.ldloca(0); il.i32(1); il.call(mr_v128_get_item); il.i32(10); il.op(0x5a); il.op(0x58);
        il.ldloca(0); il.i32(2); il.call(mr_v128_get_item); il.i32(100); il.op(0x5a); il.op(0x58);
        il.ldloca(0); il.i32(3); il.call(mr_v128_get_item); il.i32(1000); il.op(0x5a); il.op(0x58);
        il.ret();
        b.add_method("ReadBoxedVector128", 0x0096u, sig_i32_obj, il, 8, loc);
    }

    // MakeBoxedMatrix4x4(int32 scale) -> boxed diagonal Matrix4x4(scale, 2, 3, 4)
    {
        File lsig = {0x07, 0x01};
        append(lsig, sig_val(tr_m4x4));
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        il.ldloca(0); il.initobj(tr_m4x4);
        il.ldloca(0); il.ldarg(0); il.op(0x6b); il.stfld(mr_m4x4_m11);  // conv.r4
        il.ldloca(0); il.r4(2.0f); il.stfld(mr_m4x4_m22);
        il.ldloca(0); il.r4(3.0f); il.stfld(mr_m4x4_m33);
        il.ldloca(0); il.r4(4.0f); il.stfld(mr_m4x4_m44);
        il.ldloc(0); il.box(tr_m4x4); il.ret();
        b.add_method("MakeBoxedMatrix4x4", 0x0096u, sig_obj_i32, il, 8, loc);
    }

    // ReadBoxedMatrix4x4(object boxed) -> (int32)Matrix4x4.GetDeterminant()
    {
        File lsig = {0x07, 0x01};
        append(lsig, sig_val(tr_m4x4));
        const U32 loc = b.add_locals_sig(lsig);
        Il il;
        il.ldarg(0); il.unbox_any(tr_m4x4); il.stloc(0);
        il.ldloca(0); il.call(mr_m4x4_det); il.op(0x69); il.ret();  // conv.i4
        b.add_method("ReadBoxedMatrix4x4", 0x0096u, sig_i32_obj, il, 8, loc);
    }

    // ForceCollect(int32 x) -> allocates transient byte[] garbage, calls GC.Collect(), returns x
    {
        Il il;
        il.i32(4096); il.newarr(tr_byte); il.pop();
        il.i32(4096); il.newarr(tr_byte); il.pop();
        il.call(mr_gc_collect);
        il.ldarg(0); il.ret();
        b.add_method("ForceCollect", 0x0096u, sig_i32_i32, il, 8);
    }

    // TriggerBadSetPos(object streamObj) -> uncaught ArgumentOutOfRangeException(ParamName="value")
    {
        Il il;
        il.ldarg(0); il.castclass(tr_stream); il.i64(-1); il.callvirt(mr_set_pos);
        il.i32(0); il.ret();
        b.add_method("TriggerBadSetPos", 0x0096u, sig_i32_obj, il, 8);
    }

    // ReadArgExParamCode(object exObj) -> 1="value", 2="buffer", 3="offset", 4="count", 0=null, -1=other
    {
        const U32 loc = b.add_locals_sig({0x07, 0x01, 0x0e});
        Il il;
        il.ldarg(0); il.castclass(tr_arg); il.callvirt(mr_get_param_name); il.stloc(0);
        il.ldloc(0); const U32 b_nn = il.br(0x3a);
        il.i32(0); il.ret();
        il.patch(b_nn);
        auto check_code = [&](U32 lit, std::int32_t code) {
            il.ldloc(0); il.ldstr(lit); il.call(mr_str_eq);
            const U32 next = il.br(0x39);
            il.i32(code); il.ret();
            il.patch(next);
        };
        check_code(us_p_value, 1);
        check_code(us_p_buffer, 2);
        check_code(us_p_offset, 3);
        check_code(us_p_count, 4);
        il.i32(-1); il.ret();
        b.add_method("ReadArgExParamCode", 0x0096u, sig_i32_obj, il, 8, loc);
    }

    return b.build();
}

// Build a fixture with either 0 resources or 1 external (Impl != 0) resource.
File build_aux_fixture(const char* asm_name, bool with_external) {
    PeBuilder b(asm_name);
    if (with_external) {
        b.add_external_file("external.resources");
        // Implementation coded index: tag 0 = File, row 1 -> (1 << 2) | 0 = 4
        b.add_resource({"External.File.res", 1u, 4u, {}});
    }
    const U32 tr_obj = b.add_typeref(1, "System", "Object");
    const U32 tr_type = b.add_typeref(1, "System", "Type");
    const U32 tr_rth = b.add_typeref(1, "System", "RuntimeTypeHandle");
    const U32 tr_asm = b.add_typeref(1, "System.Reflection", "Assembly");
    const U32 tr_mri = b.add_typeref(1, "System.Reflection", "ManifestResourceInfo");
    const U32 tr_stream = b.add_typeref(1, "System.IO", "Stream");

    auto sig_class = [](U32 tr) { File f = {0x12}; append_tdor(f, tr); return f; };
    auto sig_val = [](U32 tr) { File f = {0x11}; append_tdor(f, tr); return f; };
    auto append = [](File& dst, const File& src) { dst.insert(dst.end(), src.begin(), src.end()); };

    File s_gtfh = {0x00, 0x01}; append(s_gtfh, sig_class(tr_type)); append(s_gtfh, sig_val(tr_rth));
    const U32 mr_gtfh = b.add_memberref(mrp_typeref(tr_type), "GetTypeFromHandle", s_gtfh);
    File s_get_asm = {0x20, 0x00}; append(s_get_asm, sig_class(tr_asm));
    const U32 mr_get_asm = b.add_memberref(mrp_typeref(tr_type), "get_Assembly", s_get_asm);
    const U32 mr_get_names = b.add_memberref(mrp_typeref(tr_asm), "GetManifestResourceNames", {0x20, 0x00, 0x1d, 0x0e});
    File s_get_stream = {0x20, 0x01}; append(s_get_stream, sig_class(tr_stream)); s_get_stream.push_back(0x0e);
    const U32 mr_get_stream = b.add_memberref(mrp_typeref(tr_asm), "GetManifestResourceStream", s_get_stream);
    File s_get_info = {0x20, 0x01}; append(s_get_info, sig_class(tr_mri)); s_get_info.push_back(0x0e);
    const U32 mr_get_info = b.add_memberref(mrp_typeref(tr_asm), "GetManifestResourceInfo", s_get_info);

    const U32 us_target = b.add_us(with_external ? "External.File.res" : "Missing.res");
    const U32 td_probe = b.add_typedef(0x00100181u, "Sample.Aux", "Probes", tdor_typeref(tr_obj));
    const File sig_i32_i32 = {0x00, 0x01, 0x08, 0x08};

    {
        Il il;
        il.ldtoken(td_probe); il.call(mr_gtfh); il.callvirt(mr_get_asm);
        il.callvirt(mr_get_names);
        il.op(0x8e); il.op(0x69); il.ret();
        b.add_method("NamesCount", 0x0096u, sig_i32_i32, il);
    }
    {
        Il il;
        il.ldtoken(td_probe); il.call(mr_gtfh); il.callvirt(mr_get_asm);
        il.ldstr(us_target); il.callvirt(mr_get_stream);
        const U32 b_null = il.br(0x39);
        il.i32(1); il.ret();
        il.patch(b_null);
        il.i32(0); il.ret();
        b.add_method("OpenStream", 0x0096u, sig_i32_i32, il);
    }
    {
        Il il;
        il.ldtoken(td_probe); il.call(mr_gtfh); il.callvirt(mr_get_asm);
        il.ldstr(us_target); il.callvirt(mr_get_info);
        const U32 b_null = il.br(0x39);
        il.i32(1); il.ret();
        il.patch(b_null);
        il.i32(0); il.ret();
        b.add_method("GetInfo", 0x0096u, sig_i32_i32, il);
    }
    return b.build();
}

// Stub TracingProvider for R9 C2 tests.
NCR_Status NCR_CALL stub_reg(void*, U32, const U8*, const U8*, U32,
                             const NCR_TracingHostGate*, U64, U64* out) {
    *out = 1u;
    return NCR_OK;
}
NCR_Status NCR_CALL stub_meta(void*, U64, U32, const U8*, U32) { return NCR_OK; }
void NCR_CALL stub_revoke(void*, U64, U32) {}
NCR_Status NCR_CALL stub_poll(void*, U64, U32* q) { *q = 1u; return NCR_OK; }
NCR_Status NCR_CALL stub_rel(void*, U64, U32, U32* out) {
    *out = NCR_TRACE_OUTCOME_COMPLETED;
    return NCR_OK;
}
NCR_Status NCR_CALL stub_write(void*, U64, const NCR_TraceEvent*, const U8*, U32) {
    return NCR_OK;
}

void close_r9_context(const NCR_ApiR9* r9, NCR_Handle ctx, bool expect_clean = true) {
    const auto* r7 = &r9->base.base;
    const auto* r1 = &r7->base.base.base;
    const auto req = r7->request_close(ctx);
    CHECK(req == NCR_OK, "request_close failed");
    NCR_AsyncProgress prog{};
    NCR_CloseReport rep{};
    U32 need = 0;
    bool closed = false;
    for (int i = 0; i < 64; ++i) {
        CHECK(r7->advance(ctx, &prog, &rep, sizeof(rep), &need) == NCR_OK, "advance failed");
        if (prog.event == NCR_EVENT_CLOSED) {
            if (expect_clean) {
                CHECK(rep.status == NCR_OK, "close report must be clean");
            }
            closed = true;
            break;
        }
    }
    CHECK(closed, "R9 context did not reach NCR_EVENT_CLOSED");
    CHECK(r1->base.close(ctx) == NCR_STALE_HANDLE, "retired R9 handle must reject synchronous close");
}

// Compute expected sampled checksum of System.Private.CoreLib.Strings.resources
// directly from immutable PE bytes via ManifestResource::find.
std::int32_t corelib_strings_checksum(const metadata::CliImage& core_img) {
    const auto found = metadata::ManifestResource::find(
        core_img, "System.Private.CoreLib.Strings.resources");
    CHECK(found.has_value() && found->size() == 195359u, "CoreLib Strings.resources oracle size");
    const auto payload = found->read(core_img, 0, found->size());
    std::uint32_t checksum = 0;
    for (U32 i = 0; i < payload.size; i += 17u) {
        checksum = checksum * 31u + payload.data[i];
    }
    checksum = checksum * 31u + payload.data[payload.size - 1u];
    return static_cast<std::int32_t>(checksum);
}

// Suite 1: Public C ABI R5 default refusal + R9 C1 & C2 end-to-end tests + External/Empty PE.
void test_public_abi(const File& core_bytes, const File& rt_bytes, const File& col_bytes,
                     const File& user_bytes, const File& empty_bytes, const File& ext_bytes,
                     std::int32_t expected_checksum) {
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK, "ncr_query R9");
    const auto* r9 = reinterpret_cast<const NCR_ApiR9*>(base);
    const auto* r3 = &r9->base.base.base.base;
    const auto* r1 = &r3->base;

    const char* probes[] = {
        "CheckUserNames", "CheckUserInfo", "CheckUserStreamOps",
        "CheckUserExceptions", "CheckTypeOverload", "CheckCoreLibAndFacade",
        "CheckLossyNames", "VirtualStage8_GetBaseEx", "VirtualTrap_IOAndDisposed",
        "CheckParamNameParity"
    };
    const std::int32_t expected_vals[] = {
        42 + 7, 100 + 7, 777 + 7, 0x7ffff + 7, 555 + 7, expected_checksum ^ 7,
        888 + 7, 601 + 7, 602 + 7, 0x3ffff + 7
    };

    // 1A. Default R0..R8 host (ordinary seal): strict zero-step zero-effect NCR_UNSUPPORTED.
    {
        NCR_Handle ctx = 0, ic = 0, ir = 0, icol = 0, iu = 0;
        CHECK(r1->base.create(&ctx) == NCR_OK, "R5 create");
        CHECK(r3->load_framework(ctx, ncr_bytes(core_bytes), &ic) == NCR_OK, "R5 load core");
        CHECK(r3->load_framework(ctx, ncr_bytes(rt_bytes), &ir) == NCR_OK, "R5 load rt");
        CHECK(r3->load_framework(ctx, ncr_bytes(col_bytes), &icol) == NCR_OK, "R5 load col");
        CHECK(r1->load(ctx, ncr_bytes(user_bytes), &iu) == NCR_OK, "R5 load user");
        CHECK(r1->seal(ctx) == NCR_OK, "R5 seal");
        for (const char* name : probes) {
            NCR_Handle m = 0;
            CHECK(r1->resolve(ctx, iu, ncr_text("Sample.Res.Probes"), ncr_text(name),
                              ncr_text("i32(i32)"), &m) == NCR_OK, "R5 resolve");
            std::int32_t arg = 7, out = -999;
            const auto st = r1->invoke_i32(ctx, m, &arg, 1, &out);
            NCR_FailureInfo fi{};
            U32 need = 0;
            (void)r1->failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &need);
            if (st != NCR_UNSUPPORTED) {
                std::fprintf(stderr, "R5 probe %s: st=%d stage=%u tok=0x%08X il=0x%X out=%d\n",
                             name, static_cast<int>(st), fi.stage, fi.token, fi.il_offset, out);
            }
            CHECK(st == NCR_UNSUPPORTED,
                  "R5 default host must reject R9 manifest resource access");
            CHECK(out == -999, "R5 rejected invoke must not overwrite output");
            CHECK(fi.status == NCR_UNSUPPORTED && fi.stage == NCR_STAGE_PREPARE &&
                  fi.steps == 0u && fi.effects == 0u && fi.health == NCR_HEALTH_HEALTHY,
                  "R5 rejection must be zero-step zero-effect PREPARE NCR_UNSUPPORTED");
        }
        CHECK(r1->base.close(ctx) == NCR_OK, "R5 close");
    }

    // 1B. R9 C1 (LIFETIME) and R9 C2 (LIFETIME | TRACING): 100% .NET 10.0.14 parity + empty/external PE.
    for (int mode = 1; mode <= 2; ++mode) {
        NCR_Handle ctx = 0, ic = 0, ir = 0, icol = 0, iu = 0, iemp = 0, iext = 0;
        CHECK(r1->base.create(&ctx) == NCR_OK, "R9 create");
        CHECK(r3->load_framework(ctx, ncr_bytes(core_bytes), &ic) == NCR_OK, "R9 load core");
        CHECK(r3->load_framework(ctx, ncr_bytes(rt_bytes), &ir) == NCR_OK, "R9 load rt");
        CHECK(r3->load_framework(ctx, ncr_bytes(col_bytes), &icol) == NCR_OK, "R9 load col");
        CHECK(r1->load(ctx, ncr_bytes(user_bytes), &iu) == NCR_OK, "R9 load user");
        CHECK(r1->load(ctx, ncr_bytes(empty_bytes), &iemp) == NCR_OK, "R9 load empty");
        CHECK(r1->load(ctx, ncr_bytes(ext_bytes), &iext) == NCR_OK, "R9 load external");

        NCR_Profile prof{};
        prof.version = NCR_PROFILE_VERSION;
        prof.size = sizeof(prof);
        prof.capabilities = (mode == 1)
            ? NCR_CAP_RUNTIME_LIFETIME
            : (NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING);
        prof.max_tickets_per_wait = 64;
        prof.max_worker_steps = 1000000;
        prof.max_resources = (mode == 2) ? 64 : 0;

        NCR_TracingProvider tp{};
        tp.version = NCR_TRACING_PROVIDER_VERSION;
        tp.size = sizeof(tp);
        tp.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
        tp.max_transfer_bytes = 65536;
        tp.provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;
        tp.register_source = stub_reg;
        tp.set_metadata = stub_meta;
        tp.revoke_source = stub_revoke;
        tp.poll_quiescent = stub_poll;
        tp.release_source = stub_rel;
        tp.write_event = stub_write;

        CHECK(r9->seal_profile(ctx, &prof, mode == 2 ? &tp : nullptr) == NCR_OK, "R9 seal_profile");

        for (std::size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); ++i) {
            NCR_Handle m = 0;
            CHECK(r1->resolve(ctx, iu, ncr_text("Sample.Res.Probes"), ncr_text(probes[i]),
                              ncr_text("i32(i32)"), &m) == NCR_OK, "R9 resolve probe");
            std::int32_t arg = 7, out = 0;
            const auto st = r1->invoke_i32(ctx, m, &arg, 1, &out);
            if (st != NCR_OK || out != expected_vals[i]) {
                NCR_FailureInfo fi{};
                U32 need = 0;
                (void)r1->failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &need);
                std::fprintf(stderr, "R9 mode=%d probe %s: st=%d stage=%u tok=0x%08X il=0x%X out=%d exp=%d\n",
                             mode, probes[i], static_cast<int>(st), fi.stage, fi.token, fi.il_offset, out, expected_vals[i]);
            }
            CHECK(st == NCR_OK, "R9 invoke probe");
            CHECK(out == expected_vals[i], "R9 probe result matches .NET 10.0.14 oracle");
        }

        // Post-lossy & post-virtual-exception canary on the SAME R9 context:
        // confirms session stayed healthy and resource windows were NOT revoked!
        {
            NCR_Handle m_canary = 0;
            CHECK(r1->resolve(ctx, iu, ncr_text("Sample.Res.Probes"), ncr_text("CheckUserNames"),
                              ncr_text("i32(i32)"), &m_canary) == NCR_OK, "R9 canary resolve");
            std::int32_t arg = 11, out = 0;
            CHECK(r1->invoke_i32(ctx, m_canary, &arg, 1, &out) == NCR_OK && out == 53,
                  "R9 post-lossy/virtual-exception canary must remain healthy");
        }

        // Zero-resource assembly: NamesCount == 0, OpenStream == 0, GetInfo == 0
        for (const char* name : {"NamesCount", "OpenStream", "GetInfo"}) {
            NCR_Handle m = 0;
            CHECK(r1->resolve(ctx, iemp, ncr_text("Sample.Aux.Probes"), ncr_text(name),
                              ncr_text("i32(i32)"), &m) == NCR_OK, "R9 resolve empty");
            std::int32_t arg = 0, out = -1;
            CHECK(r1->invoke_i32(ctx, m, &arg, 1, &out) == NCR_OK && out == 0,
                  "R9 zero-resource assembly result mismatch");
        }

        close_r9_context(r9, ctx);

        // External Implementation != 0 assembly: strict NCR_UNSUPPORTED refusal on all 3 APIs!
        // Run each in its own fresh R9 context because a runtime NCR_UNSUPPORTED latches the
        // session faulted and revokes resource windows.
        for (const char* name : {"NamesCount", "OpenStream", "GetInfo"}) {
            NCR_Handle ectx = 0, eic = 0, eir = 0, eicol = 0, eiext = 0;
            CHECK(r1->base.create(&ectx) == NCR_OK, "R9 ext create");
            CHECK(r3->load_framework(ectx, ncr_bytes(core_bytes), &eic) == NCR_OK, "R9 ext load core");
            CHECK(r3->load_framework(ectx, ncr_bytes(rt_bytes), &eir) == NCR_OK, "R9 ext load rt");
            CHECK(r3->load_framework(ectx, ncr_bytes(col_bytes), &eicol) == NCR_OK, "R9 ext load col");
            CHECK(r1->load(ectx, ncr_bytes(ext_bytes), &eiext) == NCR_OK, "R9 ext load external");
            CHECK(r9->seal_profile(ectx, &prof, mode == 2 ? &tp : nullptr) == NCR_OK, "R9 ext seal_profile");
            NCR_Handle m = 0;
            CHECK(r1->resolve(ectx, eiext, ncr_text("Sample.Aux.Probes"), ncr_text(name),
                              ncr_text("i32(i32)"), &m) == NCR_OK, "R9 resolve ext");
            std::int32_t arg = 0, out = -1;
            const auto ist = r1->invoke_i32(ectx, m, &arg, 1, &out);
            if (ist != NCR_UNSUPPORTED) {
                NCR_FailureInfo fi{}; U32 need = 0;
                (void)r1->failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &need);
                std::fprintf(stderr, "R9 invoke ext %s: st=%d stage=%u tok=0x%08X il=0x%X out=%d\n",
                             name, static_cast<int>(ist), fi.stage, fi.token, fi.il_offset, out);
            }
            CHECK(ist == NCR_UNSUPPORTED,
                  "R9 external ManifestResource (Impl != 0) must be rejected");
            close_r9_context(r9, ectx, false);
        }
    }
}

// Minimal in-process FinalizerRuntime stub for internal CallDriver GC-stress &
// anti-tamper tests (no background threads needed for non-finalizable streams).
class TestFinalizerRuntime final : public runtime::FinalizerRuntime {
public:
    types::MethodId approved_finalizer(types::TypeId) const noexcept override { return 0; }
    void suppress_finalize(gc::ObjectRef) override {}
    void reregister_finalize(gc::ObjectRef) override {}
    gc::CollectionStats collect(const runtime::ManagedStop&) override { return {}; }
    void wait_for_pending_finalizers(const runtime::ManagedStop&, U64, bool, U64& debit) override { debit = 0; }
    void check_active_finalizer(const gc::FinalizerWork&) const override {}
};

// Suite 2, 3, 4: GC stress, R6 AOT refusal, forged CallPlan, tampered _mem /
// _manifestAssembly / SafeBuffer / revocation, and live SR progression checks.
void test_internal_security_and_stress(const File& core_bytes, const File& rt_bytes,
                                       const File& col_bytes, const File& user_bytes,
                                       std::int32_t expected_checksum) {
    const loader::FrameworkInput core(view(core_bytes), "win-x64");
    const loader::FrameworkInput rt(view(rt_bytes), "win-x64");
    const loader::FrameworkInput col(view(col_bytes), "win-x64");
    const metadata::CliImage user_img(view(user_bytes));
    const types::BindingScope scope({&core.image(), &rt.image(), &col.image(), &user_img},
                                    {&core, &rt, &col});

    // 2A. Verify tag namespace isolation & default_authorized == false.
    for (U32 raw = 1u; raw <= static_cast<U32>(bcl::net10::ResourceService::ConcatResourceName); ++raw) {
        const auto svc = static_cast<bcl::net10::ResourceService>(raw);
        const auto tag = bcl::net10::resource_service_tag(svc);
        CHECK((tag & bcl::net10::lifetime_service_flag) != 0u, "resource tag must set high bit");
        CHECK(bcl::net10::is_resource_service_tag(tag), "resource tag roundtrip");
        CHECK(!bcl::net10::is_lifetime_service_tag(tag), "disjoint from LifetimeService");
        CHECK(!bcl::net10::is_tracing_service_tag(tag), "disjoint from TracingService");
        CHECK(!bcl::net10::describe_resource_service(svc).default_authorized,
              "default_authorized must be false");
    }

    // 2B. GC stress (collect_at_stops = true) across all 6 user/CoreLib/facade probes.
    {
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        TestFinalizerRuntime fin_rt;
        runtime::ManagedServices services{table, layouts, heap, true, &fin_rt, nullptr};

        const char* probes[] = {
            "CheckUserNames", "CheckUserInfo", "CheckUserStreamOps",
            "CheckUserExceptions", "CheckTypeOverload", "CheckCoreLibAndFacade",
            "CheckParamNameParity"
        };
        const std::int32_t expected_vals[] = {
            42, 100, 777, 0x7ffff, 555, expected_checksum, 0x3ffff
        };
        for (std::size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); ++i) {
            const U32 tok = user_img.resolve_i32("Sample.Res.Probes", probes[i], "i32(i32)");
            const auto entry = table.entry({3u, tok});
            const auto plan = prepare::plan_managed_lifetime(
                table, entry, {}, heap.delegate_targets(), heap.known_receivers(),
                prepare::LifetimePlanOptions{false, false}, false, heap.function_targets(), true);
            CHECK(plan.resources_enabled && plan.lifetime_enabled, "R9 resource plan flags");

            // R6 static AOT refusal: describe_mixed MUST reject plan.resources_enabled!
            expect_failure(Error::Unsupported, [&] {
                (void)aot::describe_mixed(plan, table, aot::win_x64);
            }, "R6 describe_mixed refuses resources_enabled plan");

            // Ordinary compile_calls & allow_resources=false compile_lifetime MUST reject!
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::compile_calls(plan, statics);
            }, "compile_calls refuses resource plan");
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::compile_lifetime(plan, statics, false, false);
            }, "compile_lifetime(allow_resources=false) refuses resource plan");

            // Forged plans MUST reject even when allow_resources=true!
            {
                auto forged = plan;
                forged.instances = nullptr;
                expect_failure(Error::Unsupported, [&] {
                    (void)runtime::compile_lifetime(forged, statics, false, true);
                }, "forged plan with !instances refused");
            }
            {
                auto forged = plan;
                forged.resources_enabled = false;
                expect_failure(Error::Unsupported, [&] {
                    (void)runtime::compile_lifetime(forged, statics, false, true);
                }, "forged plan with !resources_enabled + 0x800003xx site refused");
            }

            const auto prog = runtime::compile_lifetime(plan, statics, false, true);
            CHECK(prog.needs_resources(), "CallProgram needs_resources");

            // Detached call without FinalizerRuntime MUST fail.
            {
                runtime::ManagedServices detached{table, layouts, heap, false, nullptr, nullptr};
                std::int32_t arg = 0;
                interp::Execution exec{5000000};
                expect_failure(Error::WrongState, [&] {
                    (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, nullptr, &detached);
                }, "missing opt-in R9 runtime rejected");
            }

            std::int32_t arg = 0;
            interp::Execution exec{5000000};
            runtime::CallStatus st{};
            const auto got = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &st, &services);
            CHECK(got == expected_vals[i], "GC stress probe result matches oracle");
            CHECK(st.stress_collections > 0u, "GC stress actually triggered collections");
        }
        // All streams were disposed; verify resource field slot table is empty after sweep.
        vm::CallStack empty_stack(16, 64);
        vm::ManagedValues empty_values(empty_stack, heap.heap());
        (void)heap.collect(statics, empty_values);
        CHECK(heap.resources().field_count() == 0u, "all disposed streams swept cleanly");
    }

    // 2C. Direct tamper & SafeBuffer & post-revoke security tests on execute_resource_service.
    {
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        const auto rl = bcl::net10::verify_resource_layouts(table, layouts);

        // Open a real ManifestResourceStream backed by user_img "Sample.Res.hello.txt"
        const auto entry = metadata::ManifestResource::find(user_img, "Sample.Res.hello.txt").value();
        const auto win = heap.resources().open(3u, entry);
        const auto asm_obj = heap.runtime_assembly(3u);
        const auto core_asm_obj = heap.runtime_assembly(0u);
        const auto stream = heap.allocate(rl.manifest_stream);
        const auto data = vm::ManagedAccess::payload(heap.heap(), stream);
        data.slice(rl.mrs_manifest_assembly, rl.ref_bytes).store_reference(asm_obj);
        data.slice(rl.ums_length, rl.nuint_bytes).store_bits(win.size_bytes());
        data.slice(rl.ums_capacity, rl.nuint_bytes).store_bits(win.size_bytes());
        data.slice(rl.ums_access, 4u).store_bits(1u);
        data.slice(rl.ums_is_open, 1u).store_bits(1u);
        heap.resources().store(stream, rl.ums_mem_field, win);

        // Prepare a minimal CallStack + ManagedValues frame with 4 slots: [stream, result, ...]
        vm::CallStack stack(8, 32);
        vm::ManagedValues values(stack, heap.heap());
        stack.enter_typed({1u, 0u, 4u, 0u});
        values.push();
        values.set_reference(0, stream);

        ir::ManagedSite read_byte_site{};
        read_byte_site.op = ir::ManagedOp::Call;
        read_byte_site.source = 0;
        read_byte_site.destination = 1;
        read_byte_site.count = 1;
        read_byte_site.binding.service =
            bcl::net10::resource_service_tag(bcl::net10::ResourceService::ManifestStreamReadByte);

        // Baseline valid ReadByte -> 'H'
        {
            bcl::net10::ResourceCallContext ctx{read_byte_site, values, heap, layouts};
            bcl::net10::execute_resource_service(ctx);
            CHECK(!ctx.thrown_address && values.load_bits(1) == static_cast<U64>('H'),
                  "valid ReadByte returns 'H'");
        }

        // Tamper 1: swap _manifestAssembly to CoreLib assembly -> StaleHandle!
        data.slice(rl.mrs_manifest_assembly, rl.ref_bytes).store_reference(core_asm_obj);
        expect_failure(Error::StaleHandle, [&] {
            bcl::net10::ResourceCallContext ctx{read_byte_site, values, heap, layouts};
            bcl::net10::execute_resource_service(ctx);
        }, "tampered _manifestAssembly rejected with StaleHandle");
        data.slice(rl.mrs_manifest_assembly, rl.ref_bytes).store_reference(asm_obj);

        // Tamper 2: overwrite _mem marker word -> StaleHandle!
        const auto mem_off = layouts.resource_offset(rl.ums_mem_field);
        std::uintptr_t saved_marker = 0;
        std::memcpy(&saved_marker, heap.heap().data(stream).data + mem_off, sizeof(saved_marker));
        const std::uintptr_t fake_marker = saved_marker ^ 0x55aa55aau;
        heap.heap().write_bytes(stream, mem_off, &fake_marker, sizeof(fake_marker));
        expect_failure(Error::StaleHandle, [&] {
            bcl::net10::ResourceCallContext ctx{read_byte_site, values, heap, layouts};
            bcl::net10::execute_resource_service(ctx);
        }, "tampered _mem marker rejected with StaleHandle");
        heap.heap().write_bytes(stream, mem_off, &saved_marker, sizeof(saved_marker));

        // Tamper 3: non-null _buffer (SafeBuffer UnmanagedMemoryStream) -> Unsupported!
        data.slice(rl.ums_buffer, rl.ref_bytes).store_reference(asm_obj);
        expect_failure(Error::Unsupported, [&] {
            bcl::net10::ResourceCallContext ctx{read_byte_site, values, heap, layouts};
            bcl::net10::execute_resource_service(ctx);
        }, "SafeBuffer UnmanagedMemoryStream rejected with Unsupported");
        data.slice(rl.ums_buffer, rl.ref_bytes).store_reference({});

        // Tamper 4: unbacked UnmanagedMemoryStream (_isOpen=1, _mem=0, base class) -> Unsupported!
        const auto raw_ums = heap.allocate(rl.unmanaged_stream);
        const auto raw_data = vm::ManagedAccess::payload(heap.heap(), raw_ums);
        raw_data.slice(rl.ums_is_open, 1u).store_bits(1u);
        raw_data.slice(rl.ums_access, 4u).store_bits(1u);
        values.set_reference(0, raw_ums);
        expect_failure(Error::Unsupported, [&] {
            bcl::net10::ResourceCallContext ctx{read_byte_site, values, heap, layouts};
            bcl::net10::execute_resource_service(ctx);
        }, "unbacked raw UnmanagedMemoryStream rejected with Unsupported");
        values.set_reference(0, stream);

        // Tamper 5: valid_resource_service_site rejects forged caller / offset / writes_last_argument!
        {
            const auto m_open = table.entry({0u, 0x060085e6u});
            const auto plan = prepare::plan_managed_lifetime(
                table, m_open, {}, {}, {}, prepare::LifetimePlanOptions{false, false},
                false, {}, true);
            const prepare::PlannedMethod* open_pm = nullptr;
            for (const auto& pm : plan.methods) {
                if (pm.id == m_open) { open_pm = &pm; break; }
            }
            CHECK(open_pm != nullptr, "expected 0x060085e6 in plan");
            const ir::ManagedSite* found_site = nullptr;
            for (const auto& s : open_pm->checked.sites) {
                if (bcl::net10::is_resource_service_tag(s.binding.service)) {
                    CHECK(found_site == nullptr, "expected single resource service site in 0x060085e6");
                    found_site = &s;
                }
            }
            CHECK(found_site != nullptr, "expected resource service site in 0x060085e6");
            const auto good_site = *found_site;
            CHECK(bcl::net10::valid_resource_service_site(table, m_open, good_site),
                  "authentic 0x060085e6 site validates");
            auto bad_off = good_site;
            bad_off.il_offset = 0x03u;
            CHECK(!bcl::net10::valid_resource_service_site(table, m_open, bad_off),
                  "wrong il_offset rejected");
            auto bad_caller = table.entry({0u, 0x060085f6u});
            CHECK(!bcl::net10::valid_resource_service_site(table, bad_caller, good_site),
                  "wrong caller rejected");
            auto bad_wla = good_site;
            bad_wla.binding.writes_last_argument = true;
            CHECK(!bcl::net10::valid_resource_service_site(table, m_open, bad_wla),
                  "forged writes_last_argument rejected");
            auto bad_roots = good_site;
            bad_roots.roots.pop_back();
            CHECK(!bcl::net10::valid_resource_service_site(table, m_open, bad_roots),
                  "missing GC root rejected");
        }

        // DEFECT-B2-1 (EXPLOIT-2): Multi-chunk ReadCore (>16 KiB) with fnptr overlap
        // at offset 16384 MUST preflight and fail with ZERO bytes mutated and wrote_heap == false!
        {
            const auto core_entry = metadata::ManifestResource::find(
                core.image(), "System.Private.CoreLib.Strings.resources").value();
            const auto big_win = heap.resources().open(0u, core_entry);
            const auto big_stream = heap.allocate(rl.manifest_stream);
            const auto big_data = vm::ManagedAccess::payload(heap.heap(), big_stream);
            big_data.slice(rl.mrs_manifest_assembly, rl.ref_bytes).store_reference(core_asm_obj);
            big_data.slice(rl.ums_length, rl.nuint_bytes).store_bits(big_win.size_bytes());
            big_data.slice(rl.ums_capacity, rl.nuint_bytes).store_bits(big_win.size_bytes());
            big_data.slice(rl.ums_access, 4u).store_bits(1u);
            big_data.slice(rl.ums_is_open, 1u).store_bits(1u);
            heap.resources().store(big_stream, rl.ums_mem_field, big_win);

            const types::LayoutTarget tgt{rl.ref_bytes, 8u};
            const auto plain16k = types::ManagedLayout::sized_block(tgt, 16384u);
            const auto fn_lay = types::ManagedLayout::function_pointer(tgt);
            const U32 total_sz = 16384u + rl.ref_bytes;
            const auto mixed_lay = types::ManagedLayout::explicit_value(
                tgt, {&plain16k, &fn_lay}, {0u, 16384u}, 1u, total_sz);
            values.set_value(2, mixed_lay);
            const auto mixed_addr = values.local(2, mixed_lay);
            for (U32 off = 0; off < 16384u; off += 8u) {
                mixed_addr.slice(off, 8u).store_bits(0xaaaaaaaaaaaaaaaaull);
            }
            const auto& span_sl = layouts.stack(rl.span_byte);
            values.set_value(1, span_sl);
            const auto span_loc = values.local(1, span_sl.layout);
            span_loc.slice(rl.span_ref_offset, rl.ref_bytes).store_address(mixed_addr);
            span_loc.slice(rl.span_len_offset, 4u).store_bits(total_sz);

            ir::ManagedSite read_core_site{};
            read_core_site.op = ir::ManagedOp::Call;
            read_core_site.source = 0;
            read_core_site.destination = 3;
            read_core_site.count = 2;
            read_core_site.binding.service =
                bcl::net10::resource_service_tag(bcl::net10::ResourceService::ManifestStreamReadCore);

            values.set_reference(0, big_stream);
            bool wrote_on_fail = true;
            expect_failure(Error::Unsupported, [&] {
                bcl::net10::ResourceCallContext ctx{read_core_site, values, heap, layouts};
                try {
                    bcl::net10::execute_resource_service(ctx);
                } catch (...) {
                    wrote_on_fail = ctx.wrote_heap;
                    throw;
                }
            }, "EXPLOIT-2 multi-chunk fnptr overlap rejected preflight");
            CHECK(!wrote_on_fail, "EXPLOIT-2 must report wrote_heap == false");
            CHECK(big_data.slice(rl.ums_position, 8u).load_bits() == 0u,
                  "EXPLOIT-2 must leave stream _position == 0");
            for (U32 off = 0; off < 16384u; off += 8u) {
                CHECK(mixed_addr.slice(off, 8u).load_bits() == 0xaaaaaaaaaaaaaaaaull,
                      "EXPLOIT-2 must leave all 16384 prefix bytes untouched");
            }

            // Foreign stack localloc: cross-scope store_address rejected + copy_to_address
            // rejected with StaleHandle + 0 bytes mutated!
            {
                vm::ManagedHeap heap2(table, layouts);
                vm::CallStack stack2(4, 16);
                vm::ManagedValues values2(stack2, heap2.heap());
                stack2.enter_typed({0u, 0u, 2u, 0u});
                values2.push();
                const auto foreign_loc = values2.allocate_local(64u, 1024u);
                for (U32 off = 0; off < 64u; off += 8u) {
                    foreign_loc.slice(off, 8u).store_bits(0xccccccccccccccccull);
                }
                expect_failure(Error::Unsupported, [&] {
                    span_loc.slice(rl.span_ref_offset, rl.ref_bytes).store_address(foreign_loc);
                }, "cross-scope Span<byte> store_address rejected");
                expect_failure(Error::StaleHandle, [&] {
                    heap.resources().copy_to_address(big_win, 0u, foreign_loc, 64u);
                }, "copy_to_address foreign stack localloc rejected with StaleHandle");
                for (U32 off = 0; off < 64u; off += 8u) {
                    CHECK(foreign_loc.slice(off, 8u).load_bits() == 0xccccccccccccccccull,
                          "foreign stack localloc must remain untouched");
                }
                values2.discard();
                stack2.discard();
            }

            // Read-only Span<byte> (>16 KiB) rejected preflight with wrote_heap == false!
            {
                const auto ro_arr = heap.allocate(rl.byte_array, 20000u);
                const auto ro_el = vm::ManagedAccess::elements(heap.heap(), ro_arr, 0u, 20000u);
                ro_el.slice(0u, 8u).store_bits(0x7777777777777777ull);
                span_loc.slice(rl.span_ref_offset, rl.ref_bytes)
                    .store_address(values.view(ro_el).read_only());
                span_loc.slice(rl.span_len_offset, 4u).store_bits(20000u);
                bool ro_wrote = true;
                expect_failure(Error::Unsupported, [&] {
                    bcl::net10::ResourceCallContext ctx{read_core_site, values, heap, layouts};
                    try {
                        bcl::net10::execute_resource_service(ctx);
                    } catch (...) {
                        ro_wrote = ctx.wrote_heap;
                        throw;
                    }
                }, "ReadCore readonly Span<byte> rejected preflight");
                CHECK(!ro_wrote, "readonly Span<byte> reject must report wrote_heap == false");
                CHECK(ro_el.slice(0u, 8u).load_bits() == 0x7777777777777777ull,
                      "readonly Span<byte> buffer must remain untouched");
            }

            // DEFECT-B2-5 direct budget exhaustion: rejecting >2 chunks on 195,359 B read
            // MUST throw LimitExceeded with zero partial writes and wrote_heap == false!
            {
                const auto dst_arr = heap.allocate(rl.byte_array, 195359u);
                const auto arr_el = vm::ManagedAccess::elements(heap.heap(), dst_arr, 0u, 195359u);
                arr_el.slice(0u, 8u).store_bits(0x5a5a5a5a5a5a5a5aull);
                span_loc.slice(rl.span_ref_offset, rl.ref_bytes).store_address(values.view(arr_el));
                span_loc.slice(rl.span_len_offset, 4u).store_bits(195359u);
                U64 charged = 0;
                bool limit_wrote = true;
                expect_failure(Error::LimitExceeded, [&] {
                    bcl::net10::ResourceCallContext ctx{
                        read_core_site, values, heap, layouts, nullptr, nullptr,
                        [](void* p, U64 steps) {
                            *static_cast<U64*>(p) = steps;
                            if (steps > 2u) {
                                throw Failure{Error::LimitExceeded, "budget exhausted"};
                            }
                        },
                        &charged};
                    try {
                        bcl::net10::execute_resource_service(ctx);
                    } catch (...) {
                        limit_wrote = ctx.wrote_heap;
                        throw;
                    }
                }, "12-chunk ReadCore with 2-step budget rejected with LimitExceeded");
                CHECK(charged == 12u, "195,359 B ReadCore must charge exact 12 chunks");
                CHECK(!limit_wrote, "budget-exhausted ReadCore must report wrote_heap == false");
                CHECK(arr_el.slice(0u, 8u).load_bits() == 0x5a5a5a5a5a5a5a5aull,
                      "budget-exhausted ReadCore must leave destination untouched");
                CHECK(big_data.slice(rl.ums_position, 8u).load_bits() == 0u,
                      "budget-exhausted ReadCore must leave _position == 0");
            }
            values.set_reference(0, stream);
        }

        // DEFECT-B2-4: ManifestStreamDispose wrong-receiver rejection before field touch!
        {
            ir::ManagedSite dispose_site{};
            dispose_site.op = ir::ManagedOp::Call;
            dispose_site.source = 0;
            dispose_site.destination = 0;
            dispose_site.count = 2;
            dispose_site.binding.service =
                bcl::net10::resource_service_tag(bcl::net10::ResourceService::ManifestStreamDispose);
            values.set_reference(0, asm_obj);
            values.set_bits(1, 1u);
            bool wrong_wrote = true;
            expect_failure(Error::BadArgument, [&] {
                bcl::net10::ResourceCallContext ctx{dispose_site, values, heap, layouts};
                try {
                    bcl::net10::execute_resource_service(ctx);
                } catch (...) {
                    wrong_wrote = ctx.wrote_heap;
                    throw;
                }
            }, "Dispose on non-UnmanagedMemoryStream rejected with BadArgument");
            CHECK(!wrong_wrote, "wrong-receiver Dispose must report wrote_heap == false");
            values.set_reference(0, stream);
        }

        // Domain close revocation: after revoke(), ReadByte AND Dispose MUST throw StaleHandle
        // with ZERO mutation (_isOpen stays 1, wrote_heap == false — DEFECT-B2-4 / EXPLOIT-3A)!
        heap.resources().revoke();
        expect_failure(Error::StaleHandle, [&] {
            bcl::net10::ResourceCallContext ctx{read_byte_site, values, heap, layouts};
            bcl::net10::execute_resource_service(ctx);
        }, "post-revoke ReadByte rejected with StaleHandle");
        {
            ir::ManagedSite dispose_site{};
            dispose_site.op = ir::ManagedOp::Call;
            dispose_site.source = 0;
            dispose_site.destination = 0;
            dispose_site.count = 2;
            dispose_site.binding.service =
                bcl::net10::resource_service_tag(bcl::net10::ResourceService::ManifestStreamDispose);
            values.set_reference(0, stream);
            values.set_bits(1, 1u);
            bool disp_wrote = true;
            expect_failure(Error::StaleHandle, [&] {
                bcl::net10::ResourceCallContext ctx{dispose_site, values, heap, layouts};
                try {
                    bcl::net10::execute_resource_service(ctx);
                } catch (...) {
                    disp_wrote = ctx.wrote_heap;
                    throw;
                }
            }, "EXPLOIT-3A post-revoke Dispose rejected with StaleHandle");
            CHECK(!disp_wrote, "EXPLOIT-3A post-revoke Dispose must report wrote_heap == false");
            CHECK(data.slice(rl.ums_is_open, 1u).load_bits() == 1u,
                  "EXPLOIT-3A post-revoke Dispose must leave _isOpen == 1 untouched");
        }
        values.discard();
        stack.discard();
    }

    // 2E. DEFECT-B2-5: Live CallDriver step-budget chunk scaling & LimitExceeded enforcement!
    {
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        TestFinalizerRuntime fin_rt;
        runtime::ManagedServices services{table, layouts, heap, false, &fin_rt, nullptr};

        const U32 m_tok = user_img.resolve_i32("Sample.Res.Probes", "ReadCoreStringsN", "i32(i32)");
        const auto mid = table.entry({3u, m_tok});
        const auto plan = prepare::plan_managed_lifetime(
            table, mid, {}, {}, {}, prepare::LifetimePlanOptions{false, false},
            false, {}, true);
        const auto prog = runtime::compile_lifetime(plan, statics, false, true);

        std::int32_t arg1 = 1;
        interp::Execution exec1{1000000};
        const auto got1 = runtime::invoke_calls(prog, statics, &arg1, 1, exec1, {}, nullptr, &services);
        CHECK(got1 == 390718, "ReadCoreStringsN(1) read exact 2 * 195359 bytes");

        std::int32_t arg10 = 10;
        interp::Execution exec10{1000000};
        const auto got10 = runtime::invoke_calls(prog, statics, &arg10, 1, exec10, {}, nullptr, &services);
        CHECK(got10 == 3907180, "ReadCoreStringsN(10) read exact 20 * 195359 bytes");

        // Each iteration executes ~24 chunks (12 ReadCore + 12 ReadArray) plus ~30 IL ops,
        // so 9 extra iterations MUST charge well over 9 * 24 = 216 steps.
        CHECK(exec10.executed > exec1.executed + 9u * 24u,
              "ReadCoreStringsN step counter must debit every 16 KiB read chunk");
        CHECK(exec10.remaining == 1000000u - exec10.executed,
              "remaining + executed invariant preserved");

        // Tight budget that runs out during the chunked read loop -> LimitExceeded!
        interp::Execution exec_tight{exec1.executed + 30u};
        expect_failure(Error::LimitExceeded, [&] {
            (void)runtime::invoke_calls(prog, statics, &arg10, 1, exec_tight, {}, nullptr, &services);
        }, "tight step budget on ReadCoreStringsN(10) must fail with LimitExceeded");
        CHECK(exec_tight.remaining == 0u, "exhausted budget leaves remaining == 0");
    }

    // 2D. Live SR progression & anti-bypass controls:
    //   - 0x060085E6 cleared on SR::InternalGetResourceString (0x06001F53) under R9 C2 + allow_resources
    //   - SR::UsingResourceKeys() (0x06001F55) STILL returns false (0)
    //   - Environment::GetEnvironmentVariableCore (0x0600058A) STILL strictly rejected (zero bypass!)
    {
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        TestFinalizerRuntime fin_rt;
        runtime::ManagedServices services{table, layouts, heap, false, &fin_rt, nullptr};

        // 0x06001F53 SR::InternalGetResourceString must clear 0x060085E6 under R9 C2 + allow_resources
        bool progressed_past_85e6 = false;
        try {
            const auto sr_entry = table.entry({0u, 0x06001f53u});
            (void)prepare::plan_managed_lifetime(
                table, sr_entry, {}, {}, {}, prepare::LifetimePlanOptions{false, false},
                true, {}, true);
            progressed_past_85e6 = true;
        } catch (const Failure& f) {
            CHECK(f.code == Error::Unsupported, "downstream SR boundary must remain Unsupported");
            CHECK(f.token != 0x060085e6u, "0x060085E6 must be cleared on SR::InternalGetResourceString");
            progressed_past_85e6 = true;
        }
        CHECK(progressed_past_85e6, "SR progression check completed");

        // SR::UsingResourceKeys() (0x06001F55) MUST NOT be bypassed by ExperimentResourceKeysTrue!
        const auto sr_keys = table.entry({0u, 0x06001f55u});
        const auto sr_plan = prepare::plan_managed_lifetime(
            table, sr_keys, {}, {}, {}, prepare::LifetimePlanOptions{false, false},
            true, {}, true);
        CHECK(!sr_plan.methods.empty(), "SR::UsingResourceKeys plan must be non-empty");
        for (const auto& m : sr_plan.methods) {
            for (const auto& s : m.checked.sites) {
                CHECK(bcl::net10::lifetime_service_from_tag(s.binding.service) !=
                          bcl::net10::LifetimeService::ExperimentResourceKeysTrue,
                      "SR::UsingResourceKeys must never be bypassed by ExperimentResourceKeysTrue");
            }
        }

        // Environment::GetEnvironmentVariableCore (0x0600058A) MUST remain refused!
        expect_failure(Error::Unsupported, [&] {
            const auto env_entry = table.entry({0u, 0x0600058au});
            (void)prepare::plan_managed_lifetime(
                table, env_entry, {}, {}, {}, prepare::LifetimePlanOptions{false, false},
                true, {}, true);
        }, "0x0600058A GetEnvironmentVariableCore must remain refused");
    }
}

// Suite 5: Cross-module R8 host_values strong NCR_Object roots x R9 seal_profile
// resource revocation & ADR-0033 boxed Vector128<int> / Matrix4x4 zero-leak proofs.
void test_r8_r9_cross_module_revocation(const File& core_bytes, const File& rt_bytes,
                                        const File& col_bytes, const File& user_bytes) {
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK, "ncr_query R9 for R8xR9");
    const auto* r9 = reinterpret_cast<const NCR_ApiR9*>(base);
    const auto* r8 = &r9->base;
    const auto* r7 = &r8->base;
    const auto* r3 = &r7->base.base;
    const auto* r1 = &r3->base;

    auto make_r9_context = [&](int mode, NCR_Handle& ctx_out, NCR_Handle& iu_out) {
        NCR_Handle ic = 0, ir = 0, icol = 0;
        CHECK(r1->base.create(&ctx_out) == NCR_OK, "R8xR9 create");
        CHECK(r3->load_framework(ctx_out, ncr_bytes(core_bytes), &ic) == NCR_OK, "R8xR9 load core");
        CHECK(r3->load_framework(ctx_out, ncr_bytes(rt_bytes), &ir) == NCR_OK, "R8xR9 load rt");
        CHECK(r3->load_framework(ctx_out, ncr_bytes(col_bytes), &icol) == NCR_OK, "R8xR9 load col");
        CHECK(r1->load(ctx_out, ncr_bytes(user_bytes), &iu_out) == NCR_OK, "R8xR9 load user");

        NCR_Profile prof{};
        prof.version = NCR_PROFILE_VERSION;
        prof.size = sizeof(prof);
        prof.capabilities = (mode == 1)
            ? NCR_CAP_RUNTIME_LIFETIME
            : (NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING);
        prof.max_tickets_per_wait = 64;
        prof.max_worker_steps = 1000000;
        prof.max_resources = (mode == 2) ? 64 : 0;

        NCR_TracingProvider tp{};
        tp.version = NCR_TRACING_PROVIDER_VERSION;
        tp.size = sizeof(tp);
        tp.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
        tp.max_transfer_bytes = 65536;
        tp.provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;
        tp.register_source = stub_reg;
        tp.set_metadata = stub_meta;
        tp.revoke_source = stub_revoke;
        tp.poll_quiescent = stub_poll;
        tp.release_source = stub_rel;
        tp.write_event = stub_write;

        CHECK(r9->seal_profile(ctx_out, &prof, mode == 2 ? &tp : nullptr) == NCR_OK,
              "R8xR9 seal_profile");
    };

    auto res_val = [&](NCR_Handle ctx, NCR_Handle iu, const char* name, const char* sig) {
        NCR_Handle m = 0;
        CHECK(r8->resolve_values(ctx, iu, ncr_text("Sample.Res.HostBridge"), ncr_text(name),
                                 ncr_text(sig), &m) == NCR_OK && m != 0u,
              "R8xR9 resolve_values");
        return m;
    };

    for (int mode = 1; mode <= 2; ++mode) {
        // 5A. Explicit release_ref BEFORE request_close/advance: strong NCR_Object roots keep
        // ManifestResourceStream + boxed Vector128<int> + boxed Matrix4x4 alive across GC,
        // R8 exception handle preserves ParamName="value", and releasing roots + GC sweeps cleanly.
        {
            NCR_Handle ctx = 0, iu = 0;
            make_r9_context(mode, ctx, iu);

            const auto m_open = res_val(ctx, iu, "OpenBinStream", "object(i32)");
            const auto m_read = res_val(ctx, iu, "ReadFromStream", "i32(object)");
            const auto m_mk_v128 = res_val(ctx, iu, "MakeBoxedVector128", "object(i32)");
            const auto m_rd_v128 = res_val(ctx, iu, "ReadBoxedVector128", "i32(object)");
            const auto m_mk_m4 = res_val(ctx, iu, "MakeBoxedMatrix4x4", "object(i32)");
            const auto m_rd_m4 = res_val(ctx, iu, "ReadBoxedMatrix4x4", "i32(object)");
            const auto m_gc = res_val(ctx, iu, "ForceCollect", "i32(i32)");
            const auto m_bad_pos = res_val(ctx, iu, "TriggerBadSetPos", "i32(object)");
            const auto m_param_code = res_val(ctx, iu, "ReadArgExParamCode", "i32(object)");

            NCR_Value v_stream{}, v_vec{}, v_mat{}, v_out{};
            NCR_Handle ex = 0;
            const NCR_Value a_seed{NCR_VALUE_I32, 0u, 10u};
            const NCR_Value a_vbase{NCR_VALUE_I32, 0u, 5u};
            const NCR_Value a_mscale{NCR_VALUE_I32, 0u, 3u};
            const NCR_Value a_gc{NCR_VALUE_I32, 0u, 1u};

            CHECK(r8->invoke_values(ctx, m_open, &a_seed, 1u, nullptr, &v_stream, &ex) == NCR_OK,
                  "R8xR9 OpenBinStream");
            CHECK(v_stream.kind == NCR_VALUE_OBJECT && v_stream.bits != 0u && ex == 0u,
                  "R8xR9 stream handle valid");
            CHECK(r8->invoke_values(ctx, m_mk_v128, &a_vbase, 1u, nullptr, &v_vec, &ex) == NCR_OK,
                  "R8xR9 MakeBoxedVector128");
            CHECK(v_vec.kind == NCR_VALUE_OBJECT && v_vec.bits != 0u && v_vec.bits != v_stream.bits,
                  "R8xR9 Vector128 handle valid");
            CHECK(r8->invoke_values(ctx, m_mk_m4, &a_mscale, 1u, nullptr, &v_mat, &ex) == NCR_OK,
                  "R8xR9 MakeBoxedMatrix4x4");
            CHECK(v_mat.kind == NCR_VALUE_OBJECT && v_mat.bits != 0u &&
                  v_mat.bits != v_stream.bits && v_mat.bits != v_vec.bits,
                  "R8xR9 Matrix4x4 handle valid");

            // Force two GC cycles while ONLY R8 host handles root the stream & boxed SIMD values.
            for (int k = 0; k < 2; ++k) {
                CHECK(r8->invoke_values(ctx, m_gc, &a_gc, 1u, nullptr, &v_out, &ex) == NCR_OK &&
                      v_out.kind == NCR_VALUE_I32 && v_out.bits == 1u,
                      "R8xR9 ForceCollect");
            }

            // All three rooted objects must remain intact and live after GC.
            CHECK(r8->invoke_values(ctx, m_read, &v_stream, 1u, nullptr, &v_out, &ex) == NCR_OK,
                  "R8xR9 ReadFromStream post-GC");
            CHECK(v_out.kind == NCR_VALUE_I32 && v_out.bits == ((10u << 16) | (11u << 8) | 12u),
                  "R8xR9 stream payload & position preserved across GC");

            CHECK(r8->invoke_values(ctx, m_rd_v128, &v_vec, 1u, nullptr, &v_out, &ex) == NCR_OK,
                  "R8xR9 ReadBoxedVector128 post-GC");
            CHECK(v_out.kind == NCR_VALUE_I32 && v_out.bits == 8765u,
                  "R8xR9 boxed Vector128<int> preserved across GC");

            CHECK(r8->invoke_values(ctx, m_rd_m4, &v_mat, 1u, nullptr, &v_out, &ex) == NCR_OK,
                  "R8xR9 ReadBoxedMatrix4x4 post-GC");
            CHECK(v_out.kind == NCR_VALUE_I32 && v_out.bits == 72u,
                  "R8xR9 boxed Matrix4x4 GetDeterminant preserved across GC");

            // Uncaught set_Position(-1) escapes through R8 exception handle with ParamName == "value".
            NCR_Handle ex_h = 0;
            const auto st_ex = r8->invoke_values(ctx, m_bad_pos, &v_stream, 1u, nullptr, &v_out, &ex_h);
            CHECK(st_ex == NCR_MANAGED_EXCEPTION && ex_h != 0u,
                  "R8xR9 TriggerBadSetPos returns managed exception handle");
            const NCR_Value ex_arg{NCR_VALUE_OBJECT, 0u, ex_h};
            CHECK(r8->invoke_values(ctx, m_param_code, &ex_arg, 1u, nullptr, &v_out, &ex) == NCR_OK &&
                  v_out.kind == NCR_VALUE_I32 && v_out.bits == 1u,
                  "R8xR9 escaped ArgumentOutOfRangeException has ParamName == \"value\"");
            CHECK(r8->release_ref(ctx, ex_h) == NCR_OK, "R8xR9 release exception ref");
            CHECK(r8->release_ref(ctx, ex_h) == NCR_STALE_HANDLE, "R8xR9 double release exception ref");

            // Release all 3 strong roots and verify double-release / use-after-release reject.
            for (const U64 h : {v_stream.bits, v_vec.bits, v_mat.bits}) {
                CHECK(r8->release_ref(ctx, h) == NCR_OK, "R8xR9 release strong root");
                CHECK(r8->release_ref(ctx, h) == NCR_STALE_HANDLE, "R8xR9 double release strong root");
            }
            CHECK(r8->invoke_values(ctx, m_read, &v_stream, 1u, nullptr, &v_out, &ex) == NCR_STALE_HANDLE,
                  "R8xR9 use-after-release stream handle rejected");

            // Collect now-unrooted undisposed ManifestResourceStream and close R9 cleanly.
            CHECK(r8->invoke_values(ctx, m_gc, &a_gc, 1u, nullptr, &v_out, &ex) == NCR_OK,
                  "R8xR9 post-release ForceCollect");
            close_r9_context(r9, ctx);
        }

        // 5B. Strong NCR_Object roots HELD ACROSS request_close/advance:
        // request_close revokes ResourceWindows immediately and rejects post-close
        // invoke_values/release_ref with NCR_WRONG_STATE; advance drains cleanly to
        // NCR_EVENT_CLOSED and retires all handles (NCR_STALE_HANDLE thereafter).
        {
            NCR_Handle ctx = 0, iu = 0;
            make_r9_context(mode, ctx, iu);

            const auto m_open = res_val(ctx, iu, "OpenBinStream", "object(i32)");
            const auto m_read = res_val(ctx, iu, "ReadFromStream", "i32(object)");
            const auto m_mk_v128 = res_val(ctx, iu, "MakeBoxedVector128", "object(i32)");
            const auto m_mk_m4 = res_val(ctx, iu, "MakeBoxedMatrix4x4", "object(i32)");
            const auto m_gc = res_val(ctx, iu, "ForceCollect", "i32(i32)");

            NCR_Value v_stream{}, v_vec{}, v_mat{}, v_out{};
            NCR_Handle ex = 0;
            const NCR_Value a_seed{NCR_VALUE_I32, 0u, 20u};
            const NCR_Value a_vbase{NCR_VALUE_I32, 0u, 9u};
            const NCR_Value a_mscale{NCR_VALUE_I32, 0u, 4u};
            const NCR_Value a_gc{NCR_VALUE_I32, 0u, 2u};

            CHECK(r8->invoke_values(ctx, m_open, &a_seed, 1u, nullptr, &v_stream, &ex) == NCR_OK &&
                  v_stream.bits != 0u, "R8xR9 5B OpenBinStream");
            CHECK(r8->invoke_values(ctx, m_mk_v128, &a_vbase, 1u, nullptr, &v_vec, &ex) == NCR_OK &&
                  v_vec.bits != 0u, "R8xR9 5B MakeBoxedVector128");
            CHECK(r8->invoke_values(ctx, m_mk_m4, &a_mscale, 1u, nullptr, &v_mat, &ex) == NCR_OK &&
                  v_mat.bits != 0u, "R8xR9 5B MakeBoxedMatrix4x4");
            CHECK(r8->invoke_values(ctx, m_gc, &a_gc, 1u, nullptr, &v_out, &ex) == NCR_OK,
                  "R8xR9 5B ForceCollect");

            // Request close while all 3 strong roots (including undisposed stream) remain held.
            CHECK(r7->request_close(ctx) == NCR_OK, "R8xR9 5B request_close with held strong roots");
            CHECK(r8->invoke_values(ctx, m_read, &v_stream, 1u, nullptr, &v_out, &ex) == NCR_WRONG_STATE,
                  "R8xR9 5B post-request_close invoke_values rejected");
            CHECK(r8->release_ref(ctx, v_stream.bits) == NCR_WRONG_STATE,
                  "R8xR9 5B post-request_close release_ref rejected while closing");

            NCR_AsyncProgress prog{};
            NCR_CloseReport rep{};
            U32 need = 0;
            bool closed = false;
            for (int i = 0; i < 64; ++i) {
                CHECK(r7->advance(ctx, &prog, &rep, sizeof(rep), &need) == NCR_OK, "R8xR9 5B advance");
                if (prog.event == NCR_EVENT_CLOSED) {
                    CHECK(rep.status == NCR_OK, "R8xR9 5B clean close report");
                    closed = true;
                    break;
                }
            }
            CHECK(closed, "R8xR9 5B reached NCR_EVENT_CLOSED");
            CHECK(r8->release_ref(ctx, v_stream.bits) == NCR_STALE_HANDLE,
                  "R8xR9 5B retired handle rejected with NCR_STALE_HANDLE");
            CHECK(r8->release_ref(ctx, v_vec.bits) == NCR_STALE_HANDLE,
                  "R8xR9 5B retired Vector128 handle rejected");
            CHECK(r8->release_ref(ctx, v_mat.bits) == NCR_STALE_HANDLE,
                  "R8xR9 5B retired Matrix4x4 handle rejected");
            CHECK(r1->base.close(ctx) == NCR_STALE_HANDLE, "R8xR9 5B retired context close");
        }
    }

    // 5C. White-box ManagedHeap exact zero-leak counter proof:
    // Verifies host_count(), resources().field_count(), post-revoke StaleHandle on rooted
    // ManifestResourceStream, and full sweep to 0 after releasing all strong host roots.
    {
        const loader::FrameworkInput core(view(core_bytes), "win-x64");
        const loader::FrameworkInput rt(view(rt_bytes), "win-x64");
        const loader::FrameworkInput col(view(col_bytes), "win-x64");
        const metadata::CliImage user_img(view(user_bytes));
        const types::BindingScope scope({&core.image(), &rt.image(), &col.image(), &user_img},
                                        {&core, &rt, &col});
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        TestFinalizerRuntime fin_rt;
        runtime::ManagedServices services{table, layouts, heap, false, &fin_rt, nullptr};

        auto compile_val = [&](const char* name, const char* sig) {
            const U32 tok = user_img.resolve_values("Sample.Res.HostBridge", name, sig);
            const auto entry = table.entry_values({3u, tok});
            const auto plan = prepare::plan_host_lifetime(
                table, entry, {}, heap.delegate_targets(), {}, heap.known_receivers(),
                false, heap.function_targets(), true);
            return runtime::compile_lifetime(plan, statics, false, true);
        };

        const auto p_open = compile_val("OpenBinStream", "object(i32)");
        const auto p_v128 = compile_val("MakeBoxedVector128", "object(i32)");
        const auto p_m4 = compile_val("MakeBoxedMatrix4x4", "object(i32)");

        auto call_obj_i32 = [&](const runtime::CallProgram& prog, std::int32_t arg) -> U64 {
            const U64 handle = heap.host_reserve();
            runtime::HostValue in{NCR_VALUE_I32, static_cast<U64>(static_cast<U32>(arg)), {}};
            runtime::HostCall hc{&in, 1u, {}, {}, nullptr, nullptr};
            interp::Execution exec{5000000};
            runtime::invoke_values(prog, statics, hc, exec, {}, nullptr, &services);
            CHECK(hc.result.kind == NCR_VALUE_OBJECT && hc.result.object.address != 0u,
                  "5C expected object result");
            CHECK(heap.host_publish(handle, hc.result.object), "5C host_publish");
            return handle;
        };

        const U64 h_stream = call_obj_i32(p_open, 30);
        const U64 h_vec = call_obj_i32(p_v128, 11);
        const U64 h_mat = call_obj_i32(p_m4, 5);
        CHECK(heap.host_count() == 3u, "5C host_count == 3 while strong roots held");
        CHECK(heap.resources().field_count() == 1u, "5C live ManifestResourceStream resource window == 1");
        // Compile ReadFromStream after OpenBinStream populates heap.known_receivers()
        // (matching catalog.cpp::invoke_typed on-demand preparation).
        const auto p_read = compile_val("ReadFromStream", "i32(object)");

        // GC collection while host roots are held MUST retain the stream and its resource window.
        vm::CallStack empty_stack(16, 64);
        vm::ManagedValues empty_values(empty_stack, heap.heap());
        (void)heap.collect(statics, empty_values);
        CHECK(heap.host_count() == 3u && heap.resources().field_count() == 1u,
              "5C GC preserves rooted stream and resource window");

        // Stream is readable while window is active.
        {
            runtime::HostValue in{NCR_VALUE_OBJECT, 0u, heap.host_read(h_stream)};
            runtime::HostCall hc{&in, 1u, {}, {}, nullptr, nullptr};
            interp::Execution exec{5000000};
            runtime::invoke_values(p_read, statics, hc, exec, {}, nullptr, &services);
            CHECK(hc.result.kind == NCR_VALUE_I32 &&
                  hc.result.bits == ((30u << 16) | (31u << 8) | 32u),
                  "5C pre-revoke stream read matches oracle");
        }

        // Revoking ResourceWindows while R8 strong root is STILL held MUST reject reads with StaleHandle.
        heap.resources().revoke();
        expect_failure(Error::StaleHandle, [&] {
            runtime::HostValue in{NCR_VALUE_OBJECT, 0u, heap.host_read(h_stream)};
            runtime::HostCall hc{&in, 1u, {}, {}, nullptr, nullptr};
            interp::Execution exec{5000000};
            runtime::invoke_values(p_read, statics, hc, exec, {}, nullptr, &services);
        }, "5C post-revoke read on rooted ManifestResourceStream rejected with StaleHandle");

        // Release all 3 strong roots and collect -> zero host handles, zero resource windows!
        heap.host_release(h_stream);
        heap.host_release(h_vec);
        heap.host_release(h_mat);
        CHECK(heap.host_count() == 0u, "5C host_count == 0 after releasing all roots");
        (void)heap.collect(statics, empty_values);
        CHECK(heap.resources().field_count() == 0u,
              "5C resource field table == 0 after releasing strong roots + GC");
    }
}

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc >= 2, "Usage: kernel_r9_manifest_resources <framework_dir>");
    const std::filesystem::path fx(argv[1]);
    const auto core_bytes = read_file(fx / "System.Private.CoreLib.dll");
    const auto rt_bytes = read_file(fx / "System.Runtime.dll");
    const auto col_bytes = read_file(fx / "System.Collections.dll");

    const loader::FrameworkInput core_oracle(view(core_bytes), "win-x64");
    const auto expected_checksum = corelib_strings_checksum(core_oracle.image());

    const auto user_bytes = build_user_fixture();
    const auto empty_bytes = build_aux_fixture("EmptyResFixture", false);
    const auto ext_bytes = build_aux_fixture("ExternalResFixture", true);

    test_public_abi(core_bytes, rt_bytes, col_bytes, user_bytes, empty_bytes, ext_bytes, expected_checksum);
    test_r8_r9_cross_module_revocation(core_bytes, rt_bytes, col_bytes, user_bytes);
    test_internal_security_and_stress(core_bytes, rt_bytes, col_bytes, user_bytes, expected_checksum);
    std::printf("r9_manifest_resources_test PASS (C1+C2 parity, ParamName, R8xR9 revocation, GC stress, R5/R6/tamper/external/SR controls)\n");
    return 0;
} catch (const Failure& f) {
    std::fprintf(stderr, "UNCAUGHT Failure: code=%d msg=%s tok=0x%08X il=0x%X img=%u\n",
                 static_cast<int>(f.code), f.reason ? f.reason : "(null)",
                 f.token, f.il_offset, f.image_index);
    return 2;
} catch (const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT std::exception: %s\n", e.what());
    return 3;
}
