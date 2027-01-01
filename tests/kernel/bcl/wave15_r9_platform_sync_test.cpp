#include <novaclr/api.h>

#include "aot/mixed_manifest.h"
#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/platform_sync_services.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/binding.h"
#include "types/dispatch_map.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <climits>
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
        std::fprintf(stderr, "wave15_r9_platform_sync_test failure at line %d: %s\n", line, message);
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
        std::fprintf(stderr, "wave15_r9_platform_sync_test (%s): expected error %d, got %d (%s)\n",
                     label, static_cast<int>(expected), static_cast<int>(f.code),
                     f.reason ? f.reason : "");
        std::exit(1);
    }
    std::fprintf(stderr, "wave15_r9_platform_sync_test (%s): expected failure %d but succeeded\n",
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

U32 tdor_typedef(U32 tok) { return ((tok & 0x00ffffffu) << 2) | 0u; }
U32 tdor_typeref(U32 tok) { return ((tok & 0x00ffffffu) << 2) | 1u; }
U32 tdor_typespec(U32 tok) { return ((tok & 0x00ffffffu) << 2) | 2u; }
U16 mdor_methoddef(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 1) | 0u); }
U16 mdor_memberref(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 1) | 1u); }
U16 mrp_typedef(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 0u); }
U16 mrp_typeref(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 1u); }
U16 mrp_typespec(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 4u); }
U16 tomd_typedef(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 1) | 0u); }
U16 tomd_methoddef(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 1) | 1u); }

void append_tdor(File& out, U32 typeref_tok) {
    put_compressed(out, tdor_typeref(typeref_tok));
}

File sig_class(U32 tr) {
    File f{0x12u};
    append_tdor(f, tr);
    return f;
}

File sig_valuetype(U32 tr) {
    File f{0x11u};
    append_tdor(f, tr);
    return f;
}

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
    void box(U32 t) { tok(0x8c, t); }
    void ldsfld(U32 t) { tok(0x7e, t); }
    void stsfld(U32 t) { tok(0x80, t); }
    void initobj(U32 t) { op(0xfe); op(0x15); put32(b, t); }
    void throw_op() { op(0x7a); }
    U32 leave() { return br(0xdd); }
};

struct EhClause {
    U32 flags;
    U32 try_off;
    U32 try_len;
    U32 handler_off;
    U32 handler_len;
    U32 class_tok;
};

class PeBuilder {
public:
    explicit PeBuilder(std::string asm_name) : asm_name_(std::move(asm_name)) {
        strings_.push_back(0);
        blobs_.push_back(0);
        us_.push_back(0);
        s_mod_ = add_str(asm_name_ + ".dll");
        s_asm_ = add_str(asm_name_);
        s_core_ = add_str("System.Private.CoreLib");
        b_core_pkt_ = add_blob({0x7c, 0xec, 0x85, 0xd7, 0xbe, 0xa7, 0x79, 0x8e});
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

    U32 add_us(std::string_view ascii) {
        const auto pos = static_cast<U32>(us_.size());
        put_compressed(us_, static_cast<U32>(ascii.size() * 2u + 1u));
        U8 flag = 0u;
        for (char ch : ascii) {
            const auto low = static_cast<U8>(ch);
            us_.push_back(low);
            us_.push_back(0u);
            if ((low >= 1 && low <= 8) || (low >= 14 && low <= 31) ||
                low == 39 || low == 45 || low >= 127) {
                flag = 1u;
            }
        }
        us_.push_back(flag);
        return 0x70000000u | pos;
    }

    U32 add_typeref(std::string_view ns, std::string_view name) {
        const U16 scope = static_cast<U16>((1u << 2) | 2u);  // AssemblyRef 1 (CoreLib)
        typerefs_.push_back({scope, add_str(name), add_str(ns)});
        return 0x01000000u | static_cast<U32>(typerefs_.size());
    }

    U32 add_nested_typeref(U32 enclosing_tr, std::string_view name) {
        const U16 scope = static_cast<U16>(((enclosing_tr & 0x00ffffffu) << 2) | 3u);  // TypeRef
        typerefs_.push_back({scope, add_str(name), 0u});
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
        const auto flist = static_cast<U16>(fields_.size() + 1u);
        const auto mlist = static_cast<U16>(methods_.size() + 1u);
        typedefs_.push_back({flags, add_str(name), add_str(ns), extends_coded, flist, mlist});
        return 0x02000000u | static_cast<U32>(typedefs_.size());
    }

    U32 add_field(std::string_view name, U16 flags, const File& sig) {
        fields_.push_back({flags, add_str(name), add_blob(sig)});
        return 0x04000000u | static_cast<U32>(fields_.size());
    }

    U32 add_method(std::string_view name, U16 flags, const File& sig,
                   const Il& il, U16 max_stack = 8, U32 local_sig = 0,
                   const std::vector<EhClause>& eh = {}, bool has_body = true) {
        methods_.push_back({flags, add_str(name), add_blob(sig), il.b, max_stack, local_sig, eh, has_body});
        return 0x06000000u | static_cast<U32>(methods_.size());
    }

    void add_interface_impl(U32 class_td, U32 iface_tdor) {
        iface_impls_.push_back({static_cast<U16>(class_td & 0x00ffffffu), static_cast<U16>(iface_tdor)});
    }

    void add_method_impl(U32 class_td, U16 body_mdor, U16 decl_mdor) {
        method_impls_.push_back({static_cast<U16>(class_td & 0x00ffffffu), body_mdor, decl_mdor});
    }

    void add_generic_param(U16 number, U16 flags, U16 owner_tomd, std::string_view name) {
        generic_params_.push_back({number, flags, owner_tomd, add_str(name)});
    }

    File build() {
        constexpr U32 text_rva = 0x2000u;
        constexpr U32 text_raw = 0x0200u;
        File text(0x80u, 0u);
        std::vector<U32> method_rvas;
        for (const auto& m : methods_) {
            if (!m.has_body) {
                method_rvas.push_back(0u);
                continue;
            }
            while (text.size() % 4u != 0u) text.push_back(0u);
            method_rvas.push_back(text_rva + static_cast<U32>(text.size()));
            const bool fat = m.il.size() >= 64u || m.max_stack > 8u ||
                             m.local_sig != 0u || !m.eh.empty();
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

        File tbl;
        put32(tbl, 0u);
        tbl.push_back(2u); tbl.push_back(0u);
        tbl.push_back(0u); tbl.push_back(1u);
        U64 valid = (1ull << 0x00) | (1ull << 0x02) | (1ull << 0x20) | (1ull << 0x23);
        if (!typerefs_.empty()) valid |= (1ull << 0x01);
        if (!fields_.empty()) valid |= (1ull << 0x04);
        if (!methods_.empty()) valid |= (1ull << 0x06);
        if (!iface_impls_.empty()) valid |= (1ull << 0x09);
        if (!memberrefs_.empty()) valid |= (1ull << 0x0a);
        if (!standalones_.empty()) valid |= (1ull << 0x11);
        if (!method_impls_.empty()) valid |= (1ull << 0x19);
        if (!typespecs_.empty()) valid |= (1ull << 0x1b);
        if (!generic_params_.empty()) valid |= (1ull << 0x2a);
        put64(tbl, valid);
        put64(tbl, 0ull);

        put32(tbl, 1u);
        if (!typerefs_.empty()) put32(tbl, static_cast<U32>(typerefs_.size()));
        put32(tbl, static_cast<U32>(typedefs_.size()));
        if (!fields_.empty()) put32(tbl, static_cast<U32>(fields_.size()));
        if (!methods_.empty()) put32(tbl, static_cast<U32>(methods_.size()));
        if (!iface_impls_.empty()) put32(tbl, static_cast<U32>(iface_impls_.size()));
        if (!memberrefs_.empty()) put32(tbl, static_cast<U32>(memberrefs_.size()));
        if (!standalones_.empty()) put32(tbl, static_cast<U32>(standalones_.size()));
        if (!method_impls_.empty()) put32(tbl, static_cast<U32>(method_impls_.size()));
        if (!typespecs_.empty()) put32(tbl, static_cast<U32>(typespecs_.size()));
        put32(tbl, 1u);
        put32(tbl, 1u);
        if (!generic_params_.empty()) put32(tbl, static_cast<U32>(generic_params_.size()));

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
        // 0x04 Field
        for (const auto& f : fields_) {
            put16(tbl, f.flags); put16(tbl, f.name); put16(tbl, f.sig);
        }
        // 0x06 MethodDef
        for (std::size_t i = 0; i < methods_.size(); ++i) {
            const auto& m = methods_[i];
            put32(tbl, method_rvas[i]); put16(tbl, 0u); put16(tbl, m.flags);
            put16(tbl, m.name); put16(tbl, m.sig); put16(tbl, 1u);
        }
        // 0x09 InterfaceImpl
        for (const auto& ii : iface_impls_) {
            put16(tbl, ii.cls); put16(tbl, ii.iface);
        }
        // 0x0A MemberRef
        for (const auto& mr : memberrefs_) {
            put16(tbl, mr.parent); put16(tbl, mr.name); put16(tbl, mr.sig);
        }
        // 0x11 StandAloneSig
        for (const auto s : standalones_) put16(tbl, s);
        // 0x19 MethodImpl
        for (const auto& mi : method_impls_) {
            put16(tbl, mi.cls); put16(tbl, mi.body); put16(tbl, mi.decl);
        }
        // 0x1B TypeSpec
        for (const auto s : typespecs_) put16(tbl, s);
        // 0x20 Assembly
        put32(tbl, 0x8004u);
        put16(tbl, 1u); put16(tbl, 0u); put16(tbl, 0u); put16(tbl, 0u);
        put32(tbl, 0u); put16(tbl, 0u); put16(tbl, s_asm_); put16(tbl, 0u);
        // 0x23 AssemblyRef: CoreLib 10.0.0.0
        put16(tbl, 10u); put16(tbl, 0u); put16(tbl, 0u); put16(tbl, 0u);
        put32(tbl, 0u); put16(tbl, b_core_pkt_); put16(tbl, s_core_); put16(tbl, 0u); put16(tbl, 0u);
        // 0x2A GenericParam
        for (const auto& gp : generic_params_) {
            put16(tbl, gp.number); put16(tbl, gp.flags); put16(tbl, gp.owner); put16(tbl, gp.name);
        }

        auto pad4 = [](File& v) { while (v.size() % 4u != 0u) v.push_back(0u); };
        pad4(tbl); pad4(strings_); pad4(us_); pad4(blobs_);
        File guid(16u, 0x55u);

        File md;
        put32(md, 0x424a5342u);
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

        patch32(text, 0, 72u);
        text[4] = 2u; text[6] = 5u;
        patch32(text, 8, md_rva);
        patch32(text, 12, md_size);
        patch32(text, 16, 1u);

        const U32 vsize = static_cast<U32>(text.size());
        const U32 raw_size = (vsize + 0x1ffu) & ~0x1ffu;
        const U32 img_size = text_rva + ((vsize + 0xfffu) & ~0xfffu);
        File pe(text_raw + raw_size, 0u);
        pe[0] = 'M'; pe[1] = 'Z';
        patch32(pe, 0x3cu, 0x80u);
        pe[0x80] = 'P'; pe[0x81] = 'E';
        pe[0x84] = 0x64u; pe[0x85] = 0x86u;
        pe[0x86] = 1u;
        pe[0x94] = 0xf0u;
        pe[0x96] = 0x22u; pe[0x97] = 0x20u;
        pe[0x98] = 0x0bu; pe[0x99] = 0x02u;
        patch32(pe, 0xb8u, 0x1000u);
        patch32(pe, 0xbcu, 0x0200u);
        patch32(pe, 0xd0u, img_size);
        patch32(pe, 0xd4u, text_raw);
        pe[0xdcu] = 3u;
        patch32(pe, 0x104u, 16u);
        patch32(pe, 0x178u, text_rva);
        patch32(pe, 0x17cu, 72u);
        const char sec[] = ".text";
        std::memcpy(pe.data() + 0x188u, sec, 5u);
        patch32(pe, 0x190u, vsize);
        patch32(pe, 0x194u, text_rva);
        patch32(pe, 0x198u, raw_size);
        patch32(pe, 0x19cu, text_raw);
        patch32(pe, 0x1acu, 0x60000020u);
        std::memcpy(pe.data() + text_raw, text.data(), text.size());
        return pe;
    }

private:
    struct TypeRefRow { U16 scope; U16 name; U16 ns; };
    struct TypeDefRow { U32 flags; U16 name; U16 ns; U32 extends; U16 flist; U16 mlist; };
    struct FieldRow { U16 flags; U16 name; U16 sig; };
    struct MethodRow { U16 flags; U16 name; U16 sig; File il; U16 max_stack; U32 local_sig; std::vector<EhClause> eh; bool has_body; };
    struct IfaceImplRow { U16 cls; U16 iface; };
    struct MethodImplRow { U16 cls; U16 body; U16 decl; };
    struct GenericParamRow { U16 number; U16 flags; U16 owner; U16 name; };
    struct MemberRefRow { U16 parent; U16 name; U16 sig; };

    std::string asm_name_;
    File strings_, blobs_, us_;
    U16 s_mod_ = 0, s_asm_ = 0, s_core_ = 0, b_core_pkt_ = 0;
    std::vector<TypeRefRow> typerefs_;
    std::vector<TypeDefRow> typedefs_;
    std::vector<FieldRow> fields_;
    std::vector<MethodRow> methods_;
    std::vector<IfaceImplRow> iface_impls_;
    std::vector<MethodImplRow> method_impls_;
    std::vector<GenericParamRow> generic_params_;
    std::vector<MemberRefRow> memberrefs_;
    std::vector<U16> standalones_, typespecs_;
};

// Build user test assembly exercising all ADR-0035 Pillars 1-3 + cross-thread
// T1/T2 FinalizerExecutor Lock/TID isolation + negative controls.
File build_w15_probe_assembly() {
    PeBuilder b("Sample.W15Probes");
    auto append = [](File& dst, const File& src) { dst.insert(dst.end(), src.begin(), src.end()); };

    const U32 tr_obj = b.add_typeref("System", "Object");
    const U32 tr_ex = b.add_typeref("System", "Exception");
    const U32 tr_arg_ex = b.add_typeref("System", "ArgumentException");
    const U32 tr_arg_null = b.add_typeref("System", "ArgumentNullException");
    const U32 tr_arg_oor = b.add_typeref("System", "ArgumentOutOfRangeException");
    const U32 tr_str = b.add_typeref("System", "String");
    const U32 tr_i32 = b.add_typeref("System", "Int32");
    const U32 tr_env = b.add_typeref("System", "Environment");
    const U32 tr_gc = b.add_typeref("System", "GC");
    const U32 tr_gckind = b.add_typeref("System", "GCKind");
    const U32 tr_gcinfo = b.add_typeref("System", "GCMemoryInfo");
    const U32 tr_thread = b.add_typeref("System.Threading", "Thread");
    const U32 tr_lock = b.add_typeref("System.Threading", "Lock");
    const U32 tr_lock_scope = b.add_nested_typeref(tr_lock, "Scope");
    const U32 tr_sync_lock_ex = b.add_typeref("System.Threading", "SynchronizationLockException");
    const U32 tr_timespan = b.add_typeref("System", "TimeSpan");
    const U32 tr_ap1 = b.add_typeref("System.Buffers", "ArrayPool`1");
    const U32 tr_dish = b.add_typeref("System.Runtime.CompilerServices", "DefaultInterpolatedStringHandler");
    const U32 tr_rospan1 = b.add_typeref("System", "ReadOnlySpan`1");
    const U32 tr_ci = b.add_typeref("System.Globalization", "CultureInfo");
    const U32 tr_ifp = b.add_typeref("System", "IFormatProvider");
    const U32 tr_convert = b.add_typeref("System", "Convert");
    const U32 tr_idict = b.add_typeref("System.Collections", "IDictionary");
    const U32 tr_memext = b.add_typeref("System", "MemoryExtensions");

    // TypeSpecs
    File ts_ap_char_sig{0x15u, 0x12u}; append_tdor(ts_ap_char_sig, tr_ap1); ts_ap_char_sig.push_back(0x01u); ts_ap_char_sig.push_back(0x03u);
    const U32 ts_ap_char = b.add_typespec(ts_ap_char_sig);
    File ts_rospan_char_sig{0x15u, 0x11u}; append_tdor(ts_rospan_char_sig, tr_rospan1); ts_rospan_char_sig.push_back(0x01u); ts_rospan_char_sig.push_back(0x03u);
    const U32 ts_rospan_char = b.add_typespec(ts_rospan_char_sig);
    (void)ts_rospan_char;

    const File s_lock = sig_class(tr_lock);
    const File s_lock_scope = sig_valuetype(tr_lock_scope);
    const File s_gcinfo = sig_valuetype(tr_gcinfo);
    const File s_gckind = sig_valuetype(tr_gckind);
    const File s_timespan = sig_valuetype(tr_timespan);
    const File s_dish = sig_valuetype(tr_dish);
    const File s_ci = sig_class(tr_ci);
    const File s_ifp = sig_class(tr_ifp);

    // MemberRefs
    const U32 mr_obj_ctor = b.add_memberref(mrp_typeref(tr_obj), ".ctor", {0x20u, 0x00u, 0x01u});
    const U32 mr_ex_ctor_s = b.add_memberref(mrp_typeref(tr_ex), ".ctor", {0x20u, 0x01u, 0x01u, 0x0eu});
    const U32 mr_ex_hr = b.add_memberref(mrp_typeref(tr_ex), "get_HResult", {0x20u, 0x00u, 0x08u});
    const U32 mr_arg_pname = b.add_memberref(mrp_typeref(tr_arg_ex), "get_ParamName", {0x20u, 0x00u, 0x0eu});
    const U32 mr_str_eq = b.add_memberref(mrp_typeref(tr_str), "op_Equality", {0x00u, 0x02u, 0x02u, 0x0eu, 0x0eu});
    const U32 mr_str_len = b.add_memberref(mrp_typeref(tr_str), "get_Length", {0x20u, 0x00u, 0x08u});
    const U32 mr_str_chars = b.add_memberref(mrp_typeref(tr_str), "get_Chars", {0x20u, 0x01u, 0x03u, 0x08u});

    const U32 mr_proc_id = b.add_memberref(mrp_typeref(tr_thread), "GetCurrentProcessorId", {0x00u, 0x00u, 0x08u});
    const U32 mr_proc_cnt = b.add_memberref(mrp_typeref(tr_env), "get_ProcessorCount", {0x00u, 0x00u, 0x08u});
    const U32 mr_cur_tid = b.add_memberref(mrp_typeref(tr_env), "get_CurrentManagedThreadId", {0x00u, 0x00u, 0x08u});
    const U32 mr_get_env = b.add_memberref(mrp_typeref(tr_env), "GetEnvironmentVariable", {0x00u, 0x01u, 0x0eu, 0x0eu});
    const U32 mr_set_env = b.add_memberref(mrp_typeref(tr_env), "SetEnvironmentVariable", {0x00u, 0x02u, 0x01u, 0x0eu, 0x0eu});
    File sig_get_envs{0x00u, 0x00u}; append(sig_get_envs, sig_class(tr_idict));
    const U32 mr_get_envs = b.add_memberref(mrp_typeref(tr_env), "GetEnvironmentVariables", sig_get_envs);
    const U32 mr_page_sz = b.add_memberref(mrp_typeref(tr_env), "get_SystemPageSize", {0x00u, 0x00u, 0x08u});

    const U32 mr_gc_collect = b.add_memberref(mrp_typeref(tr_gc), "Collect", {0x00u, 0x00u, 0x01u});
    const U32 mr_gc_wait = b.add_memberref(mrp_typeref(tr_gc), "WaitForPendingFinalizers", {0x00u, 0x00u, 0x01u});
    File sig_gcinfo0{0x00u, 0x00u}; append(sig_gcinfo0, s_gcinfo);
    const U32 mr_gc_info0 = b.add_memberref(mrp_typeref(tr_gc), "GetGCMemoryInfo", sig_gcinfo0);
    File sig_gcinfo1{0x00u, 0x01u}; append(sig_gcinfo1, s_gcinfo); append(sig_gcinfo1, s_gckind);
    const U32 mr_gc_info1 = b.add_memberref(mrp_typeref(tr_gc), "GetGCMemoryInfo", sig_gcinfo1);
    const U32 mr_gci_heap = b.add_memberref(mrp_typeref(tr_gcinfo), "get_HeapSizeBytes", {0x20u, 0x00u, 0x0au});
    const U32 mr_gci_comm = b.add_memberref(mrp_typeref(tr_gcinfo), "get_TotalCommittedBytes", {0x20u, 0x00u, 0x0au});
    const U32 mr_gci_thresh = b.add_memberref(mrp_typeref(tr_gcinfo), "get_HighMemoryLoadThresholdBytes", {0x20u, 0x00u, 0x0au});
    const U32 mr_gci_pinned = b.add_memberref(mrp_typeref(tr_gcinfo), "get_PinnedObjectsCount", {0x20u, 0x00u, 0x0au});
    const U32 mr_gci_index = b.add_memberref(mrp_typeref(tr_gcinfo), "get_Index", {0x20u, 0x00u, 0x0au});

    const U32 mr_lock_ctor = b.add_memberref(mrp_typeref(tr_lock), ".ctor", {0x20u, 0x00u, 0x01u});
    const U32 mr_lock_enter = b.add_memberref(mrp_typeref(tr_lock), "Enter", {0x20u, 0x00u, 0x01u});
    const U32 mr_lock_exit = b.add_memberref(mrp_typeref(tr_lock), "Exit", {0x20u, 0x00u, 0x01u});
    const U32 mr_lock_held = b.add_memberref(mrp_typeref(tr_lock), "get_IsHeldByCurrentThread", {0x20u, 0x00u, 0x02u});
    const U32 mr_lock_try0 = b.add_memberref(mrp_typeref(tr_lock), "TryEnter", {0x20u, 0x00u, 0x02u});
    const U32 mr_lock_try_i = b.add_memberref(mrp_typeref(tr_lock), "TryEnter", {0x20u, 0x01u, 0x02u, 0x08u});
    File sig_lock_try_ts{0x20u, 0x01u, 0x02u}; append(sig_lock_try_ts, s_timespan);
    const U32 mr_lock_try_ts = b.add_memberref(mrp_typeref(tr_lock), "TryEnter", sig_lock_try_ts);
    File sig_lock_scope{0x20u, 0x00u}; append(sig_lock_scope, s_lock_scope);
    const U32 mr_lock_scope = b.add_memberref(mrp_typeref(tr_lock), "EnterScope", sig_lock_scope);
    const U32 mr_scope_disp = b.add_memberref(mrp_typeref(tr_lock_scope), "Dispose", {0x20u, 0x00u, 0x01u});
    const U32 mr_ts_ctor_i64 = b.add_memberref(mrp_typeref(tr_timespan), ".ctor", {0x20u, 0x01u, 0x01u, 0x0au});

    File sig_ap_shared{0x00u, 0x00u, 0x15u, 0x12u}; append_tdor(sig_ap_shared, tr_ap1); sig_ap_shared.push_back(0x01u); sig_ap_shared.push_back(0x13u); sig_ap_shared.push_back(0x00u);
    const U32 mr_ap_shared = b.add_memberref(mrp_typespec(ts_ap_char), "get_Shared", sig_ap_shared);
    const U32 mr_ap_rent = b.add_memberref(mrp_typespec(ts_ap_char), "Rent", {0x20u, 0x01u, 0x1du, 0x13u, 0x00u, 0x08u});
    const U32 mr_ap_return = b.add_memberref(mrp_typespec(ts_ap_char), "Return", {0x20u, 0x02u, 0x01u, 0x1du, 0x13u, 0x00u, 0x02u});

    const U32 mr_dish_ctor = b.add_memberref(mrp_typeref(tr_dish), ".ctor", {0x20u, 0x02u, 0x01u, 0x08u, 0x08u});
    const U32 mr_dish_lit = b.add_memberref(mrp_typeref(tr_dish), "AppendLiteral", {0x20u, 0x01u, 0x01u, 0x0eu});
    const U32 mr_dish_str = b.add_memberref(mrp_typeref(tr_dish), "AppendFormatted", {0x20u, 0x01u, 0x01u, 0x0eu});
    File sig_dish_span{0x20u, 0x01u, 0x01u}; append(sig_dish_span, ts_rospan_char_sig);
    const U32 mr_dish_span = b.add_memberref(mrp_typeref(tr_dish), "AppendFormatted", sig_dish_span);
    const U32 mr_dish_done = b.add_memberref(mrp_typeref(tr_dish), "ToStringAndClear", {0x20u, 0x00u, 0x0eu});
    File sig_asspan{0x00u, 0x01u}; append(sig_asspan, ts_rospan_char_sig); sig_asspan.push_back(0x0eu);
    const U32 mr_asspan = b.add_memberref(mrp_typeref(tr_memext), "AsSpan", sig_asspan);

    File sig_inv{0x00u, 0x00u}; append(sig_inv, s_ci);
    const U32 mr_ci_inv = b.add_memberref(mrp_typeref(tr_ci), "get_InvariantCulture", sig_inv);
    auto conv_obj_sig = [&](U8 ret_el) {
        File f{0x00u, 0x02u, ret_el, 0x1cu};
        append(f, s_ifp);
        return f;
    };
    const U32 mr_conv_bool = b.add_memberref(mrp_typeref(tr_convert), "ToBoolean", conv_obj_sig(0x02u));
    const U32 mr_conv_byte = b.add_memberref(mrp_typeref(tr_convert), "ToByte", conv_obj_sig(0x05u));
    const U32 mr_conv_i16 = b.add_memberref(mrp_typeref(tr_convert), "ToInt16", conv_obj_sig(0x06u));
    const U32 mr_conv_i32 = b.add_memberref(mrp_typeref(tr_convert), "ToInt32", conv_obj_sig(0x08u));
    const U32 mr_conv_i64 = b.add_memberref(mrp_typeref(tr_convert), "ToInt64", conv_obj_sig(0x0au));
    File sig_conv_char_s{0x00u, 0x02u, 0x03u, 0x0eu}; append(sig_conv_char_s, s_ifp);
    const U32 mr_conv_char_s = b.add_memberref(mrp_typeref(tr_convert), "ToChar", sig_conv_char_s);

    // #US strings
    const U32 us_path = b.add_us("PATH");
    const U32 us_user = b.add_us("USERNAME");
    const U32 us_inv_env = b.add_us("DOTNET_SYSTEM_GLOBALIZATION_INVARIANT");
    const U32 us_variable = b.add_us("variable");
    const U32 us_array = b.add_us("array");
    const U32 us_minlen = b.add_us("minimumLength");
    const U32 us_mstimeout = b.add_us("millisecondsTimeout");
    const U32 us_timeout = b.add_us("timeout");
    const U32 us_kind = b.add_us("kind");
    const U32 us_unwind = b.add_us("unwind");
    const U32 us_hello = b.add_us("hello=");
    const U32 us_world = b.add_us("world-0123456789-abcdef-ghijkl");
    const U32 us_7 = b.add_us("7");
    const U32 us_forbid = b.add_us("NOVACLR_W15_FORBIDDEN");
    const U32 us_one = b.add_us("1");

    // -------------------------------------------------------------------------
    // TypeDef 2: Sample.W15.FinObserver (finalizable class observing T2 TID & Lock)
    // -------------------------------------------------------------------------
    const U32 td_fin = b.add_typedef(0x00100101u, "Sample.W15", "FinObserver", tdor_typeref(tr_obj));
    (void)td_fin;
    const U32 fld_fin_tid = b.add_field("LastTid", 0x0016u, {0x06u, 0x08u});
    const U32 fld_fin_cnt = b.add_field("Count", 0x0016u, {0x06u, 0x08u});
    File fld_lock_sig{0x06u}; append(fld_lock_sig, s_lock);
    const U32 fld_target_lock = b.add_field("TargetLock", 0x0016u, fld_lock_sig);
    const U32 fld_fin_mask = b.add_field("LockObsMask", 0x0016u, {0x06u, 0x08u});
    const U32 fld_trigger_block = b.add_field("TriggerBlock", 0x0016u, {0x06u, 0x08u});

    U32 md_fin_ctor = 0;
    {
        Il il;
        il.ldarg(0); il.call(mr_obj_ctor); il.ret();
        md_fin_ctor = b.add_method(".ctor", 0x1886u, {0x20u, 0x00u, 0x01u}, il);
    }
    // protected override void Finalize()
    {
        // locals: 0=Lock target, 1=int mask, 2=Lock own, 3=Lock.Scope, 4=SynchronizationLockException
        File loc{0x07u, 0x05u};
        append(loc, s_lock);
        loc.push_back(0x08u);
        append(loc, s_lock);
        append(loc, s_lock_scope);
        append(loc, sig_class(tr_sync_lock_ex));
        const U32 ls_fin = b.add_locals_sig(loc);

        Il il;
        // Count++
        il.ldsfld(fld_fin_cnt); il.i32(1); il.op(0x58); il.stsfld(fld_fin_cnt);
        // LastTid = Environment.CurrentManagedThreadId
        il.call(mr_cur_tid); il.stsfld(fld_fin_tid);
        // target = TargetLock; if (target == null) return;
        il.ldsfld(fld_target_lock); il.stloc(0);
        il.ldloc(0);
        const U32 br_no_target = il.br(0x39);  // brfalse
        // mask = 0
        il.i32(0); il.stloc(1);
        // bit 0: !target.IsHeldByCurrentThread
        il.ldloc(0); il.callvirt(mr_lock_held);
        const U32 br_held = il.br(0x3a);
        il.ldloc(1); il.i32(1); il.op(0x60); il.stloc(1);
        il.patch(br_held);
        // bit 1: !target.TryEnter()
        il.ldloc(0); il.callvirt(mr_lock_try0);
        const U32 br_try = il.br(0x3a);
        il.ldloc(1); il.i32(2); il.op(0x60); il.stloc(1);
        il.patch(br_try);
        // bit 2: try { target.Exit(); } catch (SynchronizationLockException e) { if (HR == 0x80131518) mask |= 4; }
        const U32 try_start = il.here();
        il.ldloc(0); il.callvirt(mr_lock_exit);
        const U32 leave_try = il.leave();
        const U32 hdl_start = il.here();
        il.stloc(4);
        il.ldloc(4); il.callvirt(mr_ex_hr); il.i32(static_cast<std::int32_t>(0x80131518u));
        const U32 br_bad_hr = il.br(0x40);  // bne.un
        il.ldloc(1); il.i32(4); il.op(0x60); il.stloc(1);
        il.patch(br_bad_hr);
        const U32 leave_hdl = il.leave();
        const U32 after_eh = il.here();
        il.patch(leave_try); il.patch(leave_hdl);
        // bit 3: T2 enters/reenters/exits its own fresh Lock cleanly!
        il.newobj(mr_lock_ctor); il.stloc(2);
        il.ldloc(2); il.callvirt(mr_lock_scope); il.stloc(3);
        il.ldloc(2); il.callvirt(mr_lock_held);
        const U32 br_own0 = il.br(0x39);
        il.ldloc(2); il.callvirt(mr_lock_try0);
        const U32 br_own1 = il.br(0x39);
        il.ldloc(2); il.callvirt(mr_lock_exit);
        il.ldloc(2); il.callvirt(mr_lock_held);
        const U32 br_own2 = il.br(0x39);
        il.ldloca(3); il.call(mr_scope_disp);
        il.ldloc(2); il.callvirt(mr_lock_held);
        const U32 br_own3 = il.br(0x3a);
        il.ldloc(1); il.i32(8); il.op(0x60); il.stloc(1);
        il.patch(br_own0); il.patch(br_own1); il.patch(br_own2); il.patch(br_own3);
        il.ldloc(1); il.stsfld(fld_fin_mask);
        // If TriggerBlock != 0, call target.Enter() -> FailContendedLockWait!
        il.ldsfld(fld_trigger_block);
        const U32 br_no_block = il.br(0x39);
        il.ldloc(0); il.callvirt(mr_lock_enter);
        il.patch(br_no_block);
        il.patch(br_no_target);
        il.ret();

        std::vector<EhClause> eh = {
            {0u, try_start, hdl_start - try_start, hdl_start, after_eh - hdl_start, tr_sync_lock_ex}
        };
        b.add_method("Finalize", 0x00c4u, {0x20u, 0x00u, 0x01u}, il, 8, ls_fin, eh);
    }

    // -------------------------------------------------------------------------
    // TypeDef 3: Sample.W15.Probes (all static i32(i32) entry points)
    // -------------------------------------------------------------------------
    const U32 td_probes = b.add_typedef(0x00100101u, "Sample.W15", "Probes", tdor_typeref(tr_obj));
    (void)td_probes;
    const File sig_i32_i32 = {0x00u, 0x01u, 0x08u, 0x08u};

    // Helper: DropObserver() [noinline]
    U32 md_drop = 0;
    {
        Il il;
        il.newobj(md_fin_ctor); il.pop(); il.ret();
        md_drop = b.add_method("DropObserver", 0x0091u, {0x00u, 0x00u, 0x01u}, il);
    }

    // 1. P1_Topology(int unused) -> returns procId*100 + procCount*10 + mainTid == 11
    {
        Il il;
        il.call(mr_proc_id); il.i32(100); il.op(0x5a);
        il.call(mr_proc_cnt); il.i32(10); il.op(0x5a); il.op(0x58);
        il.call(mr_cur_tid); il.op(0x58);
        il.ldarg(0); il.i32(0); il.op(0x5f); il.op(0x58);
        il.ret();
        b.add_method("P1_Topology", 0x0096u, sig_i32_i32, il);
    }

    // 2. P1_FinalizerThreadId(int unused) -> returns mainTid*100 + finTid*10 + count == 121
    {
        Il il;
        il.ldnull(); il.stsfld(fld_target_lock);
        il.i32(0); il.stsfld(fld_trigger_block);
        il.i32(0); il.stsfld(fld_fin_tid);
        il.i32(0); il.stsfld(fld_fin_cnt);
        il.call(mr_cur_tid); il.i32(100); il.op(0x5a);
        il.call(md_drop);
        il.call(mr_gc_collect);
        il.call(mr_gc_wait);
        il.ldsfld(fld_fin_tid); il.i32(10); il.op(0x5a); il.op(0x58);
        il.ldsfld(fld_fin_cnt); il.op(0x58);
        il.ldarg(0); il.i32(0); il.op(0x5f); il.op(0x58);
        il.ret();
        b.add_method("P1_FinalizerThreadId", 0x0096u, sig_i32_i32, il);
    }

    // 3. P1_GcMemoryInfo(int dynKind) -> checks GetGCMemoryInfo() + FullBlocking + invalid dynKind(99) -> returns 0x3F
    {
        // locals: 0=GCMemoryInfo, 1=int mask, 2=ArgumentOutOfRangeException
        File loc{0x07u, 0x03u};
        append(loc, s_gcinfo);
        loc.push_back(0x08u);
        append(loc, sig_class(tr_arg_oor));
        const U32 ls = b.add_locals_sig(loc);

        Il il;
        il.i32(0); il.stloc(1);
        il.call(mr_gc_info0); il.stloc(0);
        // bit 0: HeapSizeBytes >= 0
        il.ldloca(0); il.call(mr_gci_heap); il.i64(0);
        const U32 b0 = il.br(0x3f);  // blt
        il.ldloc(1); il.i32(1); il.op(0x60); il.stloc(1);
        il.patch(b0);
        // bit 1: TotalCommittedBytes >= HeapSizeBytes
        il.ldloca(0); il.call(mr_gci_comm); il.ldloca(0); il.call(mr_gci_heap);
        const U32 b1 = il.br(0x3f);
        il.ldloc(1); il.i32(2); il.op(0x60); il.stloc(1);
        il.patch(b1);
        // bit 2: HighMemoryLoadThresholdBytes > 0
        il.ldloca(0); il.call(mr_gci_thresh); il.i64(0);
        const U32 b2 = il.br(0x3e);  // ble
        il.ldloc(1); il.i32(4); il.op(0x60); il.stloc(1);
        il.patch(b2);
        // bit 3: PinnedObjectsCount == 0
        il.ldloca(0); il.call(mr_gci_pinned); il.i64(0);
        const U32 b3 = il.br(0x40);  // bne.un
        il.ldloc(1); il.i32(8); il.op(0x60); il.stloc(1);
        il.patch(b3);
        // bit 4: GetGCMemoryInfo(FullBlocking).Index >= 0
        il.i32(2); il.call(mr_gc_info1); il.stloc(0);
        il.ldloca(0); il.call(mr_gci_index); il.i64(0);
        const U32 b4 = il.br(0x3f);
        il.ldloc(1); il.i32(16); il.op(0x60); il.stloc(1);
        il.patch(b4);
        // bit 5: GetGCMemoryInfo((GCKind)dynKind) with dynKind==99 throws ArgumentOutOfRangeException("kind")
        const U32 try_s = il.here();
        il.ldarg(0); il.call(mr_gc_info1); il.stloc(0);
        const U32 lv1 = il.leave();
        const U32 hdl_s = il.here();
        il.stloc(2);
        il.ldloc(2); il.callvirt(mr_arg_pname); il.ldstr(us_kind); il.call(mr_str_eq);
        const U32 b5 = il.br(0x39);
        il.ldloc(1); il.i32(32); il.op(0x60); il.stloc(1);
        il.patch(b5);
        const U32 lv2 = il.leave();
        const U32 after = il.here();
        il.patch(lv1); il.patch(lv2);
        il.ldloc(1); il.ret();

        std::vector<EhClause> eh = {{0u, try_s, hdl_s - try_s, hdl_s, after - hdl_s, tr_arg_oor}};
        b.add_method("P1_GcMemoryInfo", 0x0096u, sig_i32_i32, il, 8, ls, eh);
    }

    // 4. P1_ArrayPoolAndInterp(int reqSize) -> tests ArrayPool<char>.Shared.Rent/Return, cold throws, and DefaultInterpolatedStringHandler -> returns 0x3F
    {
        // locals: 0=char[], 1=int mask, 2=DefaultInterpolatedStringHandler, 3=string, 4=ArgumentOutOfRangeException, 5=ArgumentNullException, 6=ArgumentException
        File loc{0x07u, 0x07u, 0x1du, 0x03u, 0x08u};
        append(loc, s_dish);
        loc.push_back(0x0eu);
        append(loc, sig_class(tr_arg_oor));
        append(loc, sig_class(tr_arg_null));
        append(loc, sig_class(tr_arg_ex));
        const U32 ls = b.add_locals_sig(loc);

        Il il;
        il.i32(0); il.stloc(1);
        // bit 0: Rent(reqSize) with reqSize=48, write/read, Return(buf, false)
        il.call(mr_ap_shared); il.ldarg(0); il.callvirt(mr_ap_rent); il.stloc(0);
        il.ldloc(0); il.op(0x8e); il.op(0x69); il.ldarg(0);
        const U32 b0 = il.br(0x3f);  // blt
        il.ldloc(0); il.i32(0); il.i32('Z'); il.op(0x9d);  // stelem.i2
        il.ldloc(0); il.i32(0); il.op(0x93); il.i32('Z');  // ldelem.u2
        const U32 b0b = il.br(0x40);
        il.ldloc(1); il.i32(1); il.op(0x60); il.stloc(1);
        il.patch(b0); il.patch(b0b);
        il.call(mr_ap_shared); il.ldloc(0); il.i32(0); il.callvirt(mr_ap_return);
        // bit 1: second Rent(16) reuses pooled buffer cleanly + Return(buf, true)
        il.call(mr_ap_shared); il.i32(16); il.callvirt(mr_ap_rent); il.stloc(0);
        il.ldloc(0); il.op(0x8e); il.op(0x69); il.i32(16);
        const U32 b1 = il.br(0x3f);
        il.ldloc(1); il.i32(2); il.op(0x60); il.stloc(1);
        il.patch(b1);
        il.call(mr_ap_shared); il.ldloc(0); il.i32(1); il.callvirt(mr_ap_return);
        // bit 2: DefaultInterpolatedStringHandler(6, 2) + AppendLiteral + AppendFormatted(string) + AppendFormatted(ReadOnlySpan<char>) + ToStringAndClear()
        il.ldloca(2); il.i32(6); il.i32(2); il.call(mr_dish_ctor);
        il.ldloca(2); il.ldstr(us_hello); il.call(mr_dish_lit);
        il.ldloca(2); il.ldstr(us_world); il.call(mr_dish_str);
        il.ldloca(2); il.ldstr(us_hello); il.call(mr_asspan); il.call(mr_dish_span);
        il.ldloca(2); il.call(mr_dish_done); il.stloc(3);
        il.ldloc(3); il.callvirt(mr_str_len); il.i32(6 + 30 + 6);
        const U32 b2 = il.br(0x40);
        il.ldloc(3); il.i32(0); il.callvirt(mr_str_chars); il.i32('h');
        const U32 b2b = il.br(0x40);
        il.ldloc(1); il.i32(4); il.op(0x60); il.stloc(1);
        il.patch(b2); il.patch(b2b);
        // bit 3: Rent(-1) -> ArgumentOutOfRangeException("minimumLength")
        const U32 t3 = il.here();
        il.call(mr_ap_shared); il.i32(-1); il.callvirt(mr_ap_rent); il.pop();
        const U32 lv3a = il.leave();
        const U32 h3 = il.here();
        il.stloc(4);
        il.ldloc(4); il.callvirt(mr_arg_pname); il.ldstr(us_minlen); il.call(mr_str_eq);
        const U32 b3 = il.br(0x39);
        il.ldloc(1); il.i32(8); il.op(0x60); il.stloc(1);
        il.patch(b3);
        const U32 lv3b = il.leave();
        const U32 a3 = il.here();
        il.patch(lv3a); il.patch(lv3b);
        // bit 4: Return(null, false) -> ArgumentNullException("array")
        const U32 t4 = il.here();
        il.call(mr_ap_shared); il.ldnull(); il.i32(0); il.callvirt(mr_ap_return);
        const U32 lv4a = il.leave();
        const U32 h4 = il.here();
        il.stloc(5);
        il.ldloc(5); il.callvirt(mr_arg_pname); il.ldstr(us_array); il.call(mr_str_eq);
        const U32 b4 = il.br(0x39);
        il.ldloc(1); il.i32(16); il.op(0x60); il.stloc(1);
        il.patch(b4);
        const U32 lv4b = il.leave();
        const U32 a4 = il.here();
        il.patch(lv4a); il.patch(lv4b);
        // bit 5: Return(new char[17], false) -> ArgumentException("array")
        const U32 t5 = il.here();
        il.call(mr_ap_shared); il.i32(17); il.newarr(b.add_typeref("System", "Char")); il.i32(0); il.callvirt(mr_ap_return);
        const U32 lv5a = il.leave();
        const U32 h5 = il.here();
        il.stloc(6);
        il.ldloc(6); il.callvirt(mr_arg_pname); il.ldstr(us_array); il.call(mr_str_eq);
        const U32 b5 = il.br(0x39);
        il.ldloc(1); il.i32(32); il.op(0x60); il.stloc(1);
        il.patch(b5);
        const U32 lv5b = il.leave();
        const U32 a5 = il.here();
        il.patch(lv5a); il.patch(lv5b);
        il.ldloc(1); il.ret();

        std::vector<EhClause> eh = {
            {0u, t3, h3 - t3, h3, a3 - h3, tr_arg_oor},
            {0u, t4, h4 - t4, h4, a4 - h4, tr_arg_null},
            {0u, t5, h5 - t5, h5, a5 - h5, tr_arg_ex},
        };
        b.add_method("P1_ArrayPoolAndInterp", 0x0096u, sig_i32_i32, il, 8, ls, eh);
    }

    // 5. P2_LockCore(int dynNegTimeout) -> Enter/Exit/EnterScope/Dispose/reentrancy/TimeSpan/unowned Exit/invalid timeouts -> returns 0xFF
    {
        // locals: 0=Lock, 1=Lock.Scope, 2=int mask, 3=SynchronizationLockException, 4=ArgumentOutOfRangeException, 5=Exception
        File loc{0x07u, 0x06u};
        append(loc, s_lock);
        append(loc, s_lock_scope);
        loc.push_back(0x08u);
        append(loc, sig_class(tr_sync_lock_ex));
        append(loc, sig_class(tr_arg_oor));
        append(loc, sig_class(tr_ex));
        const U32 ls = b.add_locals_sig(loc);

        Il il;
        il.i32(0); il.stloc(2);
        il.newobj(mr_lock_ctor); il.stloc(0);
        // bit 0: Enter -> IsHeld -> Exit -> !IsHeld
        il.ldloc(0); il.callvirt(mr_lock_enter);
        il.ldloc(0); il.callvirt(mr_lock_held);
        const U32 b0a = il.br(0x39);
        il.ldloc(0); il.callvirt(mr_lock_exit);
        il.ldloc(0); il.callvirt(mr_lock_held);
        const U32 b0b = il.br(0x3a);
        il.ldloc(2); il.i32(1); il.op(0x60); il.stloc(2);
        il.patch(b0a); il.patch(b0b);
        // bit 1: EnterScope + nested TryEnter(0) + TryEnter(-1) + TryEnter(TimeSpan.FromMilliseconds(0.0)) + Exit x3 + double Scope.Dispose
        il.ldloc(0); il.callvirt(mr_lock_scope); il.stloc(1);
        il.ldloc(0); il.i32(0); il.callvirt(mr_lock_try_i);
        const U32 b1a = il.br(0x39);
        il.ldloc(0); il.i32(-1); il.callvirt(mr_lock_try_i);
        const U32 b1b = il.br(0x39);
        il.ldloc(0); il.i64(0); il.newobj(mr_ts_ctor_i64); il.callvirt(mr_lock_try_ts);
        const U32 b1c = il.br(0x39);
        il.ldloc(0); il.callvirt(mr_lock_exit);
        il.ldloc(0); il.callvirt(mr_lock_exit);
        il.ldloc(0); il.callvirt(mr_lock_exit);
        il.ldloc(0); il.callvirt(mr_lock_held);
        const U32 b1d = il.br(0x39);
        il.ldloca(1); il.call(mr_scope_disp);
        il.ldloca(1); il.call(mr_scope_disp);  // idempotent double dispose
        il.ldloc(0); il.callvirt(mr_lock_held);
        const U32 b1e = il.br(0x3a);
        il.ldloc(2); il.i32(2); il.op(0x60); il.stloc(2);
        il.patch(b1a); il.patch(b1b); il.patch(b1c); il.patch(b1d); il.patch(b1e);
        // bit 2: default(Scope).Dispose() is a no-op
        il.ldloca(1); il.initobj(tr_lock_scope);
        il.ldloca(1); il.call(mr_scope_disp);
        il.ldloc(2); il.i32(4); il.op(0x60); il.stloc(2);
        // bit 3: unowned Exit() throws SynchronizationLockException (HR 0x80131518)
        const U32 t3 = il.here();
        il.ldloc(0); il.callvirt(mr_lock_exit);
        const U32 lv3a = il.leave();
        const U32 h3 = il.here();
        il.stloc(3);
        il.ldloc(3); il.callvirt(mr_ex_hr); il.i32(static_cast<std::int32_t>(0x80131518u));
        const U32 b3 = il.br(0x40);
        il.ldloc(2); il.i32(8); il.op(0x60); il.stloc(2);
        il.patch(b3);
        const U32 lv3b = il.leave();
        const U32 a3 = il.here();
        il.patch(lv3a); il.patch(lv3b);
        // bit 4: exception unwind releases Lock via finally { scope.Dispose(); }
        const U32 t4_outer = il.here();
        il.ldloc(0); il.callvirt(mr_lock_scope); il.stloc(1);
        const U32 t4_inner = il.here();
        il.ldstr(us_unwind); il.newobj(mr_ex_ctor_s); il.throw_op();
        const U32 h4_fin = il.here();
        il.ldloca(1); il.call(mr_scope_disp);
        il.op(0xdc);  // endfinally
        const U32 h4_catch = il.here();
        il.stloc(5);
        il.ldloc(0); il.callvirt(mr_lock_held);
        const U32 b4 = il.br(0x3a);
        il.ldloc(2); il.i32(16); il.op(0x60); il.stloc(2);
        il.patch(b4);
        const U32 lv4 = il.leave();
        const U32 a4 = il.here();
        il.patch(lv4);
        // bit 5: TryEnter(dynNegTimeout) with dynNegTimeout==-2 throws ArgumentOutOfRangeException("millisecondsTimeout")
        const U32 t5 = il.here();
        il.ldloc(0); il.ldarg(0); il.callvirt(mr_lock_try_i); il.pop();
        const U32 lv5a = il.leave();
        const U32 h5 = il.here();
        il.stloc(4);
        il.ldloc(4); il.callvirt(mr_arg_pname); il.ldstr(us_mstimeout); il.call(mr_str_eq);
        const U32 b5 = il.br(0x39);
        il.ldloc(2); il.i32(32); il.op(0x60); il.stloc(2);
        il.patch(b5);
        const U32 lv5b = il.leave();
        const U32 a5 = il.here();
        il.patch(lv5a); il.patch(lv5b);
        // bit 6: TryEnter(new TimeSpan(-20000L)) (-2 ms) throws ArgumentOutOfRangeException("timeout")
        const U32 t6 = il.here();
        il.ldloc(0); il.i64(-20000);
        il.newobj(mr_ts_ctor_i64); il.callvirt(mr_lock_try_ts); il.pop();
        const U32 lv6a = il.leave();
        const U32 h6 = il.here();
        il.stloc(4);
        il.ldloc(4); il.callvirt(mr_arg_pname); il.ldstr(us_timeout); il.call(mr_str_eq);
        const U32 b6 = il.br(0x39);
        il.ldloc(2); il.i32(64); il.op(0x60); il.stloc(2);
        il.patch(b6);
        const U32 lv6b = il.leave();
        const U32 a6 = il.here();
        il.patch(lv6a); il.patch(lv6b);
        // bit 7: re-acquire cleanly after all exceptions
        il.ldloc(0); il.callvirt(mr_lock_try0);
        const U32 b7 = il.br(0x39);
        il.ldloc(0); il.callvirt(mr_lock_exit);
        il.ldloc(2); il.i32(128); il.op(0x60); il.stloc(2);
        il.patch(b7);
        il.ldloc(2); il.ret();

        std::vector<EhClause> eh = {
            {0u, t3, h3 - t3, h3, a3 - h3, tr_sync_lock_ex},
            {2u, t4_inner, h4_fin - t4_inner, h4_fin, h4_catch - h4_fin, 0u},
            {0u, t4_outer, h4_catch - t4_outer, h4_catch, a4 - h4_catch, tr_ex},
            {0u, t5, h5 - t5, h5, a5 - h5, tr_arg_oor},
            {0u, t6, h6 - t6, h6, a6 - h6, tr_arg_oor},
        };
        b.add_method("P2_LockCore", 0x0096u, sig_i32_i32, il, 8, ls, eh);
    }

    // 6. P2_LockCrossThread(int triggerBlock): T1 holds Lock while T2 Finalizer runs.
    //    triggerBlock==0 -> returns 0xF (T2 saw !held, !TryEnter, Exit threw SLE, own Lock OK) + 100*finTid == 215
    //    triggerBlock!=0 -> T2 calls target.Enter() -> FailContendedLockWait -> NCR_CALLBACK_FAILED!
    {
        File loc{0x07u, 0x02u};
        append(loc, s_lock);
        append(loc, s_lock_scope);
        const U32 ls = b.add_locals_sig(loc);

        Il il;
        il.newobj(mr_lock_ctor); il.stloc(0);
        il.ldloc(0); il.stsfld(fld_target_lock);
        il.ldarg(0); il.stsfld(fld_trigger_block);
        il.i32(0); il.stsfld(fld_fin_tid);
        il.i32(0); il.stsfld(fld_fin_cnt);
        il.i32(0); il.stsfld(fld_fin_mask);
        il.ldloc(0); il.callvirt(mr_lock_scope); il.stloc(1);
        il.call(md_drop);
        il.call(mr_gc_collect);
        il.call(mr_gc_wait);
        il.ldloca(1); il.call(mr_scope_disp);
        il.ldnull(); il.stsfld(fld_target_lock);
        il.ldsfld(fld_fin_tid); il.i32(100); il.op(0x5a);
        il.ldsfld(fld_fin_mask); il.op(0x58);
        il.ret();
        b.add_method("P2_LockCrossThread", 0x0096u, sig_i32_i32, il, 8, ls);
    }

    // 7. P3_EnvAndCulture(int val) -> PATH/USERNAME/INVARIANT==null + GetEnvironmentVariable(null)->ANE("variable") + CultureInfo.InvariantCulture + Convert.To*
    {
        // locals: 0=int mask, 1=ArgumentNullException, 2=CultureInfo, 3=object boxed
        File loc{0x07u, 0x04u, 0x08u};
        append(loc, sig_class(tr_arg_null));
        append(loc, s_ci);
        loc.push_back(0x1cu);
        const U32 ls = b.add_locals_sig(loc);

        Il il;
        il.i32(0); il.stloc(0);
        // bit 0: PATH == null
        il.ldstr(us_path); il.call(mr_get_env);
        const U32 b0 = il.br(0x3a);
        il.ldloc(0); il.i32(1); il.op(0x60); il.stloc(0);
        il.patch(b0);
        // bit 1: USERNAME == null
        il.ldstr(us_user); il.call(mr_get_env);
        const U32 b1 = il.br(0x3a);
        il.ldloc(0); il.i32(2); il.op(0x60); il.stloc(0);
        il.patch(b1);
        // bit 2: DOTNET_SYSTEM_GLOBALIZATION_INVARIANT == null
        il.ldstr(us_inv_env); il.call(mr_get_env);
        const U32 b2 = il.br(0x3a);
        il.ldloc(0); il.i32(4); il.op(0x60); il.stloc(0);
        il.patch(b2);
        // bit 3: GetEnvironmentVariable(null) -> ArgumentNullException("variable", HR 0x80004003)
        const U32 t3 = il.here();
        il.ldnull(); il.call(mr_get_env); il.pop();
        const U32 lv3a = il.leave();
        const U32 h3 = il.here();
        il.stloc(1);
        il.ldloc(1); il.callvirt(mr_ex_hr); il.i32(static_cast<std::int32_t>(0x80004003u));
        const U32 b3a = il.br(0x40);
        il.ldloc(1); il.callvirt(mr_arg_pname); il.ldstr(us_variable); il.call(mr_str_eq);
        const U32 b3b = il.br(0x39);
        il.ldloc(0); il.i32(8); il.op(0x60); il.stloc(0);
        il.patch(b3a); il.patch(b3b);
        const U32 lv3b = il.leave();
        const U32 a3 = il.here();
        il.patch(lv3a); il.patch(lv3b);
        // bit 4: CultureInfo.InvariantCulture + Convert.To*(boxed, inv) + Convert.ToChar("7", inv)
        il.call(mr_ci_inv); il.stloc(2);
        il.ldarg(0); il.box(tr_i32); il.stloc(3);
        il.ldloc(3); il.ldloc(2); il.call(mr_conv_bool);
        const U32 b4a = il.br(0x39);
        il.ldloc(3); il.ldloc(2); il.call(mr_conv_byte); il.ldarg(0);
        const U32 b4b = il.br(0x40);
        il.ldloc(3); il.ldloc(2); il.call(mr_conv_i16); il.ldarg(0);
        const U32 b4c = il.br(0x40);
        il.ldloc(3); il.ldloc(2); il.call(mr_conv_i32); il.ldarg(0);
        const U32 b4d = il.br(0x40);
        il.ldloc(3); il.ldloc(2); il.call(mr_conv_i64); il.ldarg(0); il.op(0x6a);
        const U32 b4e = il.br(0x40);
        il.ldstr(us_7); il.ldloc(2); il.call(mr_conv_char_s); il.i32('7');
        const U32 b4f = il.br(0x40);
        il.ldloc(0); il.i32(16); il.op(0x60); il.stloc(0);
        il.patch(b4a); il.patch(b4b); il.patch(b4c); il.patch(b4d); il.patch(b4e); il.patch(b4f);
        il.ldloc(0); il.ret();

        std::vector<EhClause> eh = {{0u, t3, h3 - t3, h3, a3 - h3, tr_arg_null}};
        b.add_method("P3_EnvAndCulture", 0x0096u, sig_i32_i32, il, 8, ls, eh);
    }

    // 8-10. Hard-closed negative controls (must be refused on Default, C1, AND C2)
    {
        Il il;
        il.ldstr(us_forbid); il.ldstr(us_one); il.call(mr_set_env);
        il.ldarg(0); il.ret();
        b.add_method("Neg_SetEnv", 0x0096u, sig_i32_i32, il);
    }
    {
        Il il;
        il.call(mr_get_envs); il.pop();
        il.ldarg(0); il.ret();
        b.add_method("Neg_GetEnvs", 0x0096u, sig_i32_i32, il);
    }
    {
        Il il;
        il.call(mr_page_sz); il.ldarg(0); il.op(0x58); il.ret();
        b.add_method("Neg_PageSize", 0x0096u, sig_i32_i32, il);
    }

    return b.build();
}

// Build a spoofed user assembly declaring same-named System.Environment::GetEnvironmentVariableCore
// and System.Environment::get_CurrentManagedThreadId to verify zero name-based spoofing.
File build_spoof_assembly() {
    PeBuilder b("Spoof.PlatformSync");
    const U32 tr_obj = b.add_typeref("System", "Object");
    b.add_typedef(0x00100101u, "System", "Environment", tdor_typeref(tr_obj));
    Il il;
    il.ldarg(0); il.ret();
    b.add_method("GetEnvironmentVariableCore", 0x0096u, {0x00u, 0x01u, 0x0eu, 0x0eu}, il);
    Il il2;
    il2.i32(77); il2.ret();
    b.add_method("get_CurrentManagedThreadId", 0x0896u, {0x00u, 0x00u, 0x08u}, il2);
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
    CHECK(r7->request_close(ctx) == NCR_OK, "request_close failed");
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
    CHECK(r1->base.close(ctx) == NCR_STALE_HANDLE, "retired R9 handle must reject close");
}

void check_ncr(const NCR_ApiR1* r1, NCR_Status st, NCR_Status expected, const char* label, int line) {
    if (st == expected) return;
    NCR_FailureInfo fi{};
    U32 need = 0;
    (void)r1->failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &need);
    std::fprintf(stderr,
                 "wave15_r9_platform_sync_test failure at line %d (%s): status=%d expected=%d "
                 "(fi: status=%d stage=%u token=0x%08x il=0x%x file=0x%x steps=%llu effects=%u health=%u)\n",
                 line, label, static_cast<int>(st), static_cast<int>(expected),
                 static_cast<int>(fi.status), fi.stage, fi.token, fi.il_offset, fi.file_offset,
                 static_cast<unsigned long long>(fi.steps), fi.effects, fi.health);
    std::exit(1);
}

#define CHECK_ST(r1, expr, expected, msg) check_ncr((r1), (expr), (expected), (msg), __LINE__)

// Suite 1: Public C ABI Default R0-R8 refusal + R9 C1 & C2 end-to-end tests.
void test_public_abi(const File& core_bytes, const File& rt_bytes, const File& user_bytes) {
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK, "ncr_query R9");
    const auto* r9 = reinterpret_cast<const NCR_ApiR9*>(base);
    const auto* r3 = &r9->base.base.base.base;
    const auto* r1 = &r3->base;

    const char* all_probes[] = {
        "P1_Topology", "P1_FinalizerThreadId", "P1_GcMemoryInfo",
        "P1_ArrayPoolAndInterp", "P2_LockCore", "P2_LockCrossThread",
        "P3_EnvAndCulture", "Neg_SetEnv", "Neg_GetEnvs", "Neg_PageSize"
    };

    // 1A. Default R0..R8 host (ordinary seal): ALL 10 probes rejected at PREPARE with steps=0, effects=0.
    {
        NCR_Handle ctx = 0, ic = 0, ir = 0, iu = 0;
        CHECK_ST(r1, r1->base.create(&ctx), NCR_OK, "R5 create");
        CHECK_ST(r1, r3->load_framework(ctx, ncr_bytes(core_bytes), &ic), NCR_OK, "R5 load core");
        CHECK_ST(r1, r3->load_framework(ctx, ncr_bytes(rt_bytes), &ir), NCR_OK, "R5 load rt");
        CHECK_ST(r1, r1->load(ctx, ncr_bytes(user_bytes), &iu), NCR_OK, "R5 load user");
        CHECK_ST(r1, r1->seal(ctx), NCR_OK, "R5 seal");
        for (const char* name : all_probes) {
            NCR_Handle m = 0;
            CHECK_ST(r1, r1->resolve(ctx, iu, ncr_text("Sample.W15.Probes"), ncr_text(name),
                                     ncr_text("i32(i32)"), &m), NCR_OK, name);
            std::int32_t arg = 1, out = -999;
            const auto st = r1->invoke_i32(ctx, m, &arg, 1, &out);
            NCR_FailureInfo fi{};
            U32 need = 0;
            (void)r1->failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &need);
            if (!(st == NCR_UNSUPPORTED && out == -999 &&
                  fi.status == NCR_UNSUPPORTED && fi.stage == NCR_STAGE_PREPARE &&
                  fi.steps == 0u && fi.effects == 0u && fi.health == NCR_HEALTH_HEALTHY)) {
                std::fprintf(stderr,
                             "1A probe %s failed: st=%d out=%d fi(status=%d stage=%u tok=0x%08x il=0x%x steps=%llu effects=%u health=%u)\n",
                             name, static_cast<int>(st), out, static_cast<int>(fi.status), fi.stage,
                             fi.token, fi.il_offset, static_cast<unsigned long long>(fi.steps),
                             fi.effects, fi.health);
                std::exit(1);
            }
        }
        CHECK(r1->base.close(ctx) == NCR_OK, "R5 close");
    }

    // 1B. R9 C1 (LIFETIME) and R9 C2 (LIFETIME | TRACING) end-to-end execution.
    for (int mode = 1; mode <= 2; ++mode) {
        NCR_Handle ctx = 0, ic = 0, ir = 0, iu = 0;
        CHECK(r1->base.create(&ctx) == NCR_OK, "R9 create");
        CHECK(r3->load_framework(ctx, ncr_bytes(core_bytes), &ic) == NCR_OK, "R9 load core");
        CHECK(r3->load_framework(ctx, ncr_bytes(rt_bytes), &ir) == NCR_OK, "R9 load rt");
        CHECK(r1->load(ctx, ncr_bytes(user_bytes), &iu) == NCR_OK, "R9 load user");

        NCR_Profile prof{};
        prof.version = NCR_PROFILE_VERSION;
        prof.size = sizeof(prof);
        prof.capabilities = (mode == 1)
            ? NCR_CAP_RUNTIME_LIFETIME
            : (NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING);
        prof.max_tickets_per_wait = 64;
        prof.max_worker_steps = 2000000;
        prof.max_resources = (mode == 2) ? 64 : 0;

        NCR_TracingProvider tp{};
        tp.version = NCR_TRACING_PROVIDER_VERSION;
        tp.size = sizeof(tp);
        tp.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
        tp.max_transfer_bytes = 4096;
        tp.provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;
        tp.register_source = stub_reg;
        tp.set_metadata = stub_meta;
        tp.revoke_source = stub_revoke;
        tp.poll_quiescent = stub_poll;
        tp.release_source = stub_rel;
        tp.write_event = stub_write;
        CHECK_ST(r1, r9->seal_profile(ctx, &prof, mode == 2 ? &tp : nullptr), NCR_OK, "R9 seal_profile");

        auto call_i32 = [&](const char* name, std::int32_t arg, std::int32_t& out) {
            NCR_Handle m = 0;
            CHECK_ST(r1, r1->resolve(ctx, iu, ncr_text("Sample.W15.Probes"), ncr_text(name),
                                     ncr_text("i32(i32)"), &m), NCR_OK, name);
            return r1->invoke_i32(ctx, m, &arg, 1, &out);
        };

        std::int32_t out = 0;
        CHECK_ST(r1, call_i32("P1_Topology", 0, out), NCR_OK, "P1_Topology");
        CHECK(out == 11, "P1_Topology must return 11");
        CHECK_ST(r1, call_i32("P1_FinalizerThreadId", 0, out), NCR_OK, "P1_FinalizerThreadId");
        CHECK(out == 121, "P1_FinalizerThreadId must return 121");
        CHECK_ST(r1, call_i32("P1_GcMemoryInfo", 99, out), NCR_OK, "P1_GcMemoryInfo");
        CHECK(out == 0x3f, "P1_GcMemoryInfo must return 0x3f");
        CHECK_ST(r1, call_i32("P2_LockCore", -2, out), NCR_OK, "P2_LockCore");
        CHECK(out == 0xff, "P2_LockCore must return 0xff");
        CHECK_ST(r1, call_i32("P2_LockCrossThread", 0, out), NCR_OK, "P2_LockCrossThread(0)");
        CHECK(out == 215, "P2_LockCrossThread(0) must return 215");
        CHECK_ST(r1, call_i32("P3_EnvAndCulture", 42, out), NCR_OK, "P3_EnvAndCulture");
        CHECK(out == 0x1f, "P3_EnvAndCulture must return 0x1f");

        // ArrayPool<char>.Shared + DefaultInterpolatedStringHandler requires C2 (tracing); C1 refuses at 060039E8.
        if (mode == 1) {
            out = -1;
            CHECK_ST(r1, call_i32("P1_ArrayPoolAndInterp", 48, out), NCR_UNSUPPORTED, "R9 C1 ArrayPool");
            CHECK(out == -1, "R9 C1 (no tracing) must still refuse ArrayPoolEventSource");
        } else {
            CHECK_ST(r1, call_i32("P1_ArrayPoolAndInterp", 48, out), NCR_OK, "R9 C2 ArrayPool");
            CHECK(out == 0x3f, "R9 C2 ArrayPool must return 0x3f");
        }

        // Hard-closed negative controls remain refused in BOTH C1 and C2.
        for (const char* neg : {"Neg_SetEnv", "Neg_GetEnvs", "Neg_PageSize"}) {
            out = -77;
            const auto st = call_i32(neg, 5, out);
            CHECK(st == NCR_UNSUPPORTED && out == -77,
                  "Hard-closed env/system negative control must remain refused in R9");
        }

        close_r9_context(r9, ctx, true);
    }

    // 1C. Cross-thread blocking Lock contention in T2 -> FailContendedLockWait -> terminal NCR_CALLBACK_FAILED (zero deadlock!).
    {
        NCR_Handle ctx = 0, ic = 0, ir = 0, iu = 0;
        CHECK(r1->base.create(&ctx) == NCR_OK, "R9 contended create");
        CHECK(r3->load_framework(ctx, ncr_bytes(core_bytes), &ic) == NCR_OK, "R9 contended core");
        CHECK(r3->load_framework(ctx, ncr_bytes(rt_bytes), &ir) == NCR_OK, "R9 contended rt");
        CHECK(r1->load(ctx, ncr_bytes(user_bytes), &iu) == NCR_OK, "R9 contended user");
        NCR_Profile prof{};
        prof.version = NCR_PROFILE_VERSION;
        prof.size = sizeof(prof);
        prof.capabilities = NCR_CAP_RUNTIME_LIFETIME;
        prof.max_tickets_per_wait = 64;
        prof.max_worker_steps = 1000000;
        CHECK(r9->seal_profile(ctx, &prof, nullptr) == NCR_OK, "R9 contended seal_profile");
        NCR_Handle m = 0;
        CHECK(r1->resolve(ctx, iu, ncr_text("Sample.W15.Probes"), ncr_text("P2_LockCrossThread"),
                          ncr_text("i32(i32)"), &m) == NCR_OK, "R9 contended resolve");
        std::int32_t arg = 1, out = -55;
        const auto st = r1->invoke_i32(ctx, m, &arg, 1, &out);
        CHECK(st == NCR_CALLBACK_FAILED,
              "Contended blocking Lock.Enter on T2 must fail closed with NCR_CALLBACK_FAILED");
        close_r9_context(r9, ctx, false);
    }
}

class TestFinalizerRuntime final : public runtime::FinalizerRuntime {
public:
    types::MethodId approved_finalizer(types::TypeId) const noexcept override { return 0; }
    void suppress_finalize(gc::ObjectRef) override {}
    void reregister_finalize(gc::ObjectRef) override {}
    gc::CollectionStats collect(const runtime::ManagedStop&) override { return {}; }
    void wait_for_pending_finalizers(const runtime::ManagedStop&, std::uint64_t, bool,
                                     std::uint64_t& debit) override { debit = 0; }
    void check_active_finalizer(const gc::FinalizerWork&) const override {}
};

// Suite 2: Internal 4-gate anti-tamper, R6 AOT B-1 hard refusal, GC stress,
// Lock recursion overflow, direct execute checks, and SR anti-bypass controls.
void test_internal_security_and_stress(const File& core_bytes, const File& rt_bytes,
                                       const File& user_bytes, const File& spoof_bytes) {
    const loader::FrameworkInput core_fx(view(core_bytes), "win-x64");
    const loader::FrameworkInput rt_fx(view(rt_bytes), "win-x64");
    const metadata::CliImage user_img(view(user_bytes));
    const metadata::CliImage spoof_img(view(spoof_bytes));

    const types::BindingScope scope({&core_fx.image(), &rt_fx.image(), &user_img, &spoof_img},
                                    {&core_fx, &rt_fx});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts, 16u << 20, 65536u);
    TestFinalizerRuntime fin_rt;
    runtime::ManagedServices services{table, layouts, heap, true /* collect_at_stops */, &fin_rt, nullptr};

    const auto probes_td = scope.find_type(2u, "Sample.W15", "Probes");
    auto find_probe = [&](std::string_view name) {
        const auto& rows = user_img.tables();
        for (U32 rid = 1; rid <= rows.rows(6); ++rid) {
            const U32 tok = 0x06000000u | rid;
            const auto mi = user_img.method(tok);
            if (mi.owner == probes_td.token && mi.name == name) {
                return table.entry({2u, tok});
            }
        }
        CHECK(false, "missing probe method");
        return types::MethodId{0};
    };

    const auto m_topo = find_probe("P1_Topology");
    const auto m_gcinfo = find_probe("P1_GcMemoryInfo");
    const auto m_lock = find_probe("P2_LockCore");
    const auto m_env = find_probe("P3_EnvAndCulture");

    // 2A. Gate 1: allow_platform_sync=false rejects Pillars 1-3 even with allow_lifetime=true!
    expect_failure(Error::Unsupported, [&] {
        (void)prepare::plan_managed_lifetime(table, m_topo, {}, {}, {}, {}, false, {}, true, false);
    }, "gate1_topo_without_platform_sync");
    expect_failure(Error::Unsupported, [&] {
        (void)prepare::plan_managed_lifetime(table, m_lock, {}, {}, {}, {}, false, {}, true, false);
    }, "gate1_lock_without_platform_sync");
    expect_failure(Error::Unsupported, [&] {
        (void)prepare::plan_managed_lifetime(table, m_env, {}, {}, {}, {}, false, {}, true, false);
    }, "gate1_env_without_platform_sync");

    // 2B. Plan with allow_platform_sync=true, verify Gate 2, Gate 3 (R6 AOT B-1), and Gate 4!
    auto plan_topo = prepare::plan_managed_lifetime(table, m_topo, {}, {}, {}, {}, false, {}, true, true);
    auto plan_gcinfo = prepare::plan_managed_lifetime(table, m_gcinfo, {}, {}, {}, {}, false, {}, true, true);
    auto plan_lock = prepare::plan_managed_lifetime(table, m_lock, {}, {}, {}, {}, false, {}, true, true);
    auto plan_env = prepare::plan_managed_lifetime(table, m_env, {}, {}, {}, {}, false, {}, true, true);
    CHECK(plan_topo.platform_sync_enabled && plan_lock.platform_sync_enabled &&
          plan_env.platform_sync_enabled, "plans must record platform_sync_enabled");

    // Gate 2: validate_restricted_site MUST reject every 0x80000400u tag.
    bool saw_platform_sync_site = false;
    for (const auto& pm : plan_topo.methods) {
        for (const auto& s : pm.checked.sites) {
            if (bcl::net10::is_platform_sync_service_tag(s.binding.service)) {
                saw_platform_sync_site = true;
                expect_failure(Error::Unsupported, [&] {
                    bcl::net10::validate_restricted_site(table, pm.id, s, &pm.checked);
                }, "gate2_restricted_site_rejects_platform_sync");
            }
        }
    }
    CHECK(saw_platform_sync_site, "P1_Topology plan must contain platform/sync service sites");

    // Gate 3: R6 static AOT (aot::describe_mixed) MUST reject platform_sync_enabled AND raw 0x80000400u tags.
    expect_failure(Error::Unsupported, [&] {
        (void)aot::describe_mixed(plan_topo, table, aot::win_x64);
    }, "gate3_aot_rejects_platform_sync_plan");
    {
        auto forged = plan_topo;
        forged.lifetime_enabled = false;
        forged.tracing_enabled = false;
        forged.resources_enabled = false;
        forged.platform_sync_enabled = false;
        expect_failure(Error::Unsupported, [&] {
            (void)aot::describe_mixed(forged, table, aot::win_x64);
        }, "gate3_aot_rejects_forged_platform_sync_tags");
    }

    // Gate 4: compile_calls / compile_lifetime(..., false) / !plan.instances MUST reject!
    expect_failure(Error::Unsupported, [&] {
        (void)runtime::compile_calls(plan_topo, statics);
    }, "gate4_compile_calls_rejects");
    expect_failure(Error::Unsupported, [&] {
        (void)runtime::compile_lifetime(plan_topo, statics, false, true, false);
    }, "gate4_compile_lifetime_without_flag_rejects");
    {
        auto detached = plan_topo;
        detached.instances = nullptr;
        expect_failure(Error::Unsupported, [&] {
            (void)runtime::compile_lifetime(detached, statics, false, true, true);
        }, "gate4_detached_plan_rejects");
    }
    {
        // Tampered site: change service tag or il_offset -> rejected by valid_platform_sync_service_site & compile_lifetime
        auto tampered = plan_topo;
        bool patched = false;
        for (auto& pm : tampered.methods) {
            for (auto& s : pm.checked.sites) {
                if (bcl::net10::is_platform_sync_service_tag(s.binding.service)) {
                    s.il_offset += 1u;
                    patched = true;
                    break;
                }
            }
            if (patched) break;
        }
        CHECK(patched, "tampered offset");
        expect_failure(Error::InternalError, [&] {
            (void)runtime::compile_lifetime(tampered, statics, false, true, true);
        }, "gate4_tampered_offset_rejects");
    }

    // 2C. GC stress execution (collect_at_stops = true) across Pillars 1, 2, 3!
    auto run_stress = [&](const prepare::CallPlan& plan, std::int32_t arg) {
        const auto prog = runtime::compile_lifetime(plan, statics, false, true, true);
        CHECK(prog.needs_platform_sync(), "program must report needs_platform_sync");
        // Missing finalizer runtime must throw WrongState.
        runtime::ManagedServices no_fin{table, layouts, heap, false, nullptr, nullptr};
        expect_failure(Error::WrongState, [&] {
            interp::Execution ex{100000};
            (void)runtime::invoke_calls(prog, statics, &arg, 1, ex, {}, nullptr, &no_fin);
        }, "invoke_without_finalizer_runtime_rejects");
        interp::Execution ex{2000000};
        return runtime::invoke_calls(prog, statics, &arg, 1, ex, {}, nullptr, &services);
    };
    CHECK(run_stress(plan_topo, 0) == 11, "stress P1_Topology");
    CHECK(run_stress(plan_gcinfo, 99) == 0x3f, "stress P1_GcMemoryInfo");
    CHECK(run_stress(plan_lock, -2) == 0xff, "stress P2_LockCore");
    CHECK(run_stress(plan_env, 33) == 0x1f, "stress P3_EnvAndCulture");

    // 2D. Spoofed user assembly MUST NOT gain any platform/sync projection or service binding!
    {
        const auto spoof_td = scope.find_type(3u, "System", "Environment");
        const auto& rows = spoof_img.tables();
        for (U32 rid = 1; rid <= rows.rows(6); ++rid) {
            const U32 tok = 0x06000000u | rid;
            if (spoof_img.method(tok).owner == spoof_td.token) {
                const auto mid = table.entry({3u, tok});
                CHECK(!bcl::net10::prove_platform_sync_wrapper(table, mid).has_value(),
                      "spoof user assembly must never match platform/sync wrapper");
                CHECK(!bcl::net10::is_empty_environment_variable_method(scope, {3u, tok}),
                      "spoof user assembly must never fold as EmptyEnvironmentVariable");
                CHECK(bcl::net10::classify_platform_sync_service_at(scope, {3u, tok}, {3u, tok}) ==
                          bcl::net10::PlatformSyncService::None,
                      "spoof user assembly must never classify as platform/sync service");
            }
        }
    }

    // 2E. Direct Lock::SignalWaiterIfNecessary (0x06004033) fails closed with FailContendedLockWait.
    {
        const auto sig_id = table.entry({0u, 0x06004033u});
        const auto proof = bcl::net10::prove_platform_sync_wrapper(table, sig_id);
        CHECK(proof.has_value() && proof->bindings.size() == 1u &&
                  proof->bindings[0].binding.service ==
                      bcl::net10::platform_sync_service_tag(
                          bcl::net10::PlatformSyncService::FailContendedLockWait),
              "0x06004033 must project to FailContendedLockWait");
        ir::ManagedSite fake_site{};
        fake_site.op = ir::ManagedOp::Call;
        fake_site.il_offset = 0u;
        fake_site.binding = proof->bindings[0].binding;
        vm::CallStack cstack(16, 64);
        vm::ManagedValues vals(cstack, heap.heap(), 0u);
        bcl::net10::PlatformSyncCallContext ctx{fake_site, vals, heap, layouts, 1u};
        expect_failure(Error::Unsupported, [&] {
            bcl::net10::execute_platform_sync_service(ctx);
        }, "direct_fail_contended_lock_wait");
    }

    // 2F. Direct ThrowLockRecursion raises authentic LockRecursionException (HR 0x80131500).
    {
        ir::ManagedSite rec_site{};
        rec_site.op = ir::ManagedOp::Call;
        rec_site.binding.service =
            bcl::net10::platform_sync_service_tag(bcl::net10::PlatformSyncService::ThrowLockRecursion);
        vm::CallStack cstack(16, 64);
        vm::ManagedValues vals(cstack, heap.heap(), 0u);
        bcl::net10::PlatformSyncCallContext ctx{rec_site, vals, heap, layouts, 1u};
        bcl::net10::execute_platform_sync_service(ctx);
        CHECK(ctx.thrown_address != 0u && ctx.wrote_heap, "ThrowLockRecursion must raise exception");
        const gc::ObjectRef ex{ctx.thrown_address, ctx.thrown_generation};
        const auto pl = bcl::net10::verify_platform_sync_layouts(table, layouts);
        CHECK(heap.type_id(ex) == pl.lock_recursion_ex, "must be LockRecursionException");
        const auto hr = static_cast<U32>(
            vm::ManagedAccess::payload(heap.heap(), ex).slice(pl.ex_hresult, 4u).load_bits());
        CHECK(hr == 0x80131500u, "LockRecursionException HResult must be 0x80131500");
    }

    // 2G. Anti-bypass control: SR::UsingResourceKeys() (0x06001F55) MUST NOT activate
    //     ExperimentResourceKeysTrue, and SR::InternalGetResourceString (0x06001F53) MUST still
    //     stop honestly downstream!
    {
        const auto sr_keys = table.entry({0u, 0x06001f55u});
        const auto keys_plan = prepare::plan_managed_lifetime(
            table, sr_keys, {}, {}, {}, prepare::LifetimePlanOptions{false, false}, true, {}, true, true);
        CHECK(!keys_plan.resource_key_experiment, "resource_key_experiment must stay false");
        bool saw_sr_cctor = false;
        for (const auto& pm : keys_plan.methods) {
            if (pm.definition.token == 0x060023f3u) saw_sr_cctor = true;
            for (const auto& s : pm.checked.sites) {
                CHECK(s.binding.service !=
                          bcl::net10::lifetime_service_tag(
                              bcl::net10::LifetimeService::ExperimentResourceKeysTrue),
                      "SR::UsingResourceKeys() must never inject ExperimentResourceKeysTrue");
            }
        }
        CHECK(saw_sr_cctor, "SR::UsingResourceKeys() must retain original SR::.cctor");

        bool sr_refused_honestly = false;
        try {
            const auto sr_get = table.entry({0u, 0x06001f53u});
            (void)prepare::plan_managed_lifetime(
                table, sr_get, {}, {}, {}, prepare::LifetimePlanOptions{false, false}, true, {}, true, true);
        } catch (const Failure& f) {
            CHECK(f.code == Error::Unsupported, "SR::InternalGetResourceString must stay Unsupported");
            CHECK(f.token != 0x060000deu && f.token != 0x0600058au,
                  "SR::InternalGetResourceString must advance past 0x060000DE and 0x0600058A");
            sr_refused_honestly = true;
        }
        CHECK(sr_refused_honestly, "SR::InternalGetResourceString must not be bypassed");
    }
}

// Suite 3A: Dispatch-map regression tests (DEFECT-W15-DM1 & DEFECT-W15-DM2:
// variant generic interfaces, intermediate subclass reuse-slot MethodImpl,
// generic interface method, explicit Object::Finalize alias, and CWT+Enumerator
// positive control).
File build_dm_repro_assembly() {
    PeBuilder b("Sample.W15DmRepro");
    const U32 tr_obj = b.add_typeref("System", "Object");
    const U32 tr_idisp = b.add_typeref("System", "IDisposable");
    const U32 mr_obj_fin = b.add_memberref(mrp_typeref(tr_obj), "Finalize", {0x20u, 0x00u, 0x01u});

    Il ret_null; ret_null.ldnull(); ret_null.ret();
    Il ret_1; ret_1.i32(1); ret_1.ret();
    Il ret_2; ret_2.i32(2); ret_2.ret();
    Il ret_void; ret_void.ret();
    Il empty;

    // --- DM1: Covariant IOut<out T> ---
    const U32 td_iout = b.add_typedef(0x000000a1u, "Sample.Dm", "IOut`1", 0u);
    b.add_method("Get", 0x05c6u, {0x20u, 0x00u, 0x13u, 0x00u}, empty, 8, 0, {}, false);
    b.add_generic_param(0u, 0x0001u, tomd_typedef(td_iout), "T");  // covariant
    File ts_iout_str_sig{0x15u, 0x12u};
    put_compressed(ts_iout_str_sig, tdor_typedef(td_iout));
    ts_iout_str_sig.push_back(0x01u); ts_iout_str_sig.push_back(0x0eu);
    const U32 ts_iout_str = b.add_typespec(ts_iout_str_sig);

    const U32 td_dm1_base = b.add_typedef(0x00100101u, "Sample.Dm", "Dm1Base", tdor_typeref(tr_obj));
    const U32 md_dm1_base_get = b.add_method("Get", 0x01c6u, {0x20u, 0x00u, 0x0eu}, ret_null);
    b.add_interface_impl(td_dm1_base, tdor_typespec(ts_iout_str));

    const U32 td_dm1_der = b.add_typedef(0x00100101u, "Sample.Dm", "Dm1Derived", tdor_typedef(td_dm1_base));
    const U32 md_dm1_spoof = b.add_method("Spoof", 0x01c6u, {0x20u, 0x00u, 0x0eu}, ret_null);
    b.add_method_impl(td_dm1_der, mdor_methoddef(md_dm1_spoof), mdor_methoddef(md_dm1_base_get));

    // --- DM2: Intermediate subclass Mid : Base, IFoo + Leaf : Mid ---
    const U32 td_ifoo = b.add_typedef(0x000000a1u, "Sample.Dm", "IFoo", 0u);
    b.add_method("F", 0x05c6u, {0x20u, 0x00u, 0x08u}, empty, 8, 0, {}, false);

    const U32 td_dm2_base = b.add_typedef(0x00100101u, "Sample.Dm", "Dm2Base", tdor_typeref(tr_obj));
    const U32 md_dm2_base_f = b.add_method("F", 0x01c6u, {0x20u, 0x00u, 0x08u}, ret_1);
    b.add_interface_impl(td_dm2_base, tdor_typedef(td_ifoo));

    const U32 td_dm2_mid = b.add_typedef(0x00100101u, "Sample.Dm", "Dm2Mid", tdor_typedef(td_dm2_base));
    const U32 md_dm2_hijack = b.add_method("Hijack", 0x01c6u, {0x20u, 0x00u, 0x08u}, ret_2);
    b.add_method_impl(td_dm2_mid, mdor_methoddef(md_dm2_hijack), mdor_methoddef(md_dm2_base_f));

    b.add_typedef(0x00100101u, "Sample.Dm", "Dm2Leaf", tdor_typedef(td_dm2_mid));

    // --- DM3: Generic interface method IGen::G<T>() ---
    const U32 td_igen = b.add_typedef(0x000000a1u, "Sample.Dm", "IGen", 0u);
    const U32 md_igen_g = b.add_method("G", 0x05c6u, {0x30u, 0x01u, 0x00u, 0x08u}, empty, 8, 0, {}, false);
    b.add_generic_param(0u, 0x0000u, tomd_methoddef(md_igen_g), "T");

    const U32 td_dm3_base = b.add_typedef(0x00100101u, "Sample.Dm", "Dm3Base", tdor_typeref(tr_obj));
    const U32 md_dm3_base_g = b.add_method("G", 0x01c6u, {0x30u, 0x01u, 0x00u, 0x08u}, ret_1);
    b.add_generic_param(0u, 0x0000u, tomd_methoddef(md_dm3_base_g), "T");
    b.add_interface_impl(td_dm3_base, tdor_typedef(td_igen));

    const U32 td_dm3_der = b.add_typedef(0x00100101u, "Sample.Dm", "Dm3Derived", tdor_typedef(td_dm3_base));
    const U32 md_dm3_spoof = b.add_method("Spoof", 0x01c6u, {0x30u, 0x01u, 0x00u, 0x08u}, ret_2);
    b.add_generic_param(0u, 0x0000u, tomd_methoddef(md_dm3_spoof), "T");
    b.add_method_impl(td_dm3_der, mdor_methoddef(md_dm3_spoof), mdor_methoddef(md_dm3_base_g));

    // --- DM4: Interface IFin::Finalize() aliased to Object::Finalize ---
    const U32 td_ifin = b.add_typedef(0x000000a1u, "Sample.Dm", "IFin", 0u);
    b.add_method("Finalize", 0x05c6u, {0x20u, 0x00u, 0x01u}, empty, 8, 0, {}, false);

    const U32 td_dm4_base = b.add_typedef(0x00100101u, "Sample.Dm", "Dm4Base", tdor_typeref(tr_obj));
    // Reuse-slot virtual Finalize (0x00c6, NOT newslot 0x01c6) overrides Object::Finalize AND satisfies IFin.
    b.add_method("Finalize", 0x00c6u, {0x20u, 0x00u, 0x01u}, ret_void);
    b.add_interface_impl(td_dm4_base, tdor_typedef(td_ifin));

    const U32 td_dm4_der = b.add_typedef(0x00100101u, "Sample.Dm", "Dm4Derived", tdor_typedef(td_dm4_base));
    const U32 md_dm4_fin = b.add_method("FinBody", 0x01c4u, {0x20u, 0x00u, 0x01u}, ret_void);
    b.add_method_impl(td_dm4_der, mdor_methoddef(md_dm4_fin), mdor_memberref(mr_obj_fin));

    // --- DM5: Contravariant IIn<in T> ---
    const U32 td_iin = b.add_typedef(0x000000a1u, "Sample.Dm", "IIn`1", 0u);
    b.add_method("Put", 0x05c6u, {0x20u, 0x01u, 0x08u, 0x13u, 0x00u}, empty, 8, 0, {}, false);
    b.add_generic_param(0u, 0x0002u, tomd_typedef(td_iin), "T");  // contravariant
    File ts_iin_obj_sig{0x15u, 0x12u};
    put_compressed(ts_iin_obj_sig, tdor_typedef(td_iin));
    ts_iin_obj_sig.push_back(0x01u); ts_iin_obj_sig.push_back(0x1cu);
    const U32 ts_iin_obj = b.add_typespec(ts_iin_obj_sig);

    const U32 td_dm5_base = b.add_typedef(0x00100101u, "Sample.Dm", "Dm5Base", tdor_typeref(tr_obj));
    const U32 md_dm5_base_put = b.add_method("Put", 0x01c6u, {0x20u, 0x01u, 0x08u, 0x1cu}, ret_1);
    b.add_interface_impl(td_dm5_base, tdor_typespec(ts_iin_obj));

    const U32 td_dm5_der = b.add_typedef(0x00100101u, "Sample.Dm", "Dm5Derived", tdor_typedef(td_dm5_base));
    const U32 md_dm5_spoof = b.add_method("Spoof", 0x01c6u, {0x20u, 0x01u, 0x08u, 0x1cu}, ret_2);
    b.add_method_impl(td_dm5_der, mdor_methoddef(md_dm5_spoof), mdor_methoddef(md_dm5_base_put));

    // --- Positive control: CWT+Enumerator-like class with ~PosEnum (reuse-slot Finalize -> Object::Finalize) + newslot IDisposable::Dispose ---
    const U32 td_pos = b.add_typedef(0x00100101u, "Sample.Dm", "PosEnum", tdor_typeref(tr_obj));
    b.add_method("Dispose", 0x01e6u, {0x20u, 0x00u, 0x01u}, ret_void);  // newslot virtual final
    const U32 md_pos_fin = b.add_method("Finalize", 0x00c4u, {0x20u, 0x00u, 0x01u}, ret_void);
    b.add_interface_impl(td_pos, tdor_typeref(tr_idisp));
    b.add_method_impl(td_pos, mdor_methoddef(md_pos_fin), mdor_memberref(mr_obj_fin));

    return b.build();
}

void test_dispatch_map_dm1_to_dm5(const File& core_bytes) {
    const loader::FrameworkInput core_fx(view(core_bytes), "win-x64");
    const File dm_bytes = build_dm_repro_assembly();
    const metadata::CliImage dm_img(view(dm_bytes));
    const types::BindingScope scope({&core_fx.image(), &dm_img}, {&core_fx});
    types::InstantiationTable table(scope);

    const auto mod_dm = table.module_type(1u);
    const auto obj_t = table.primitive(0x1cu);
    const auto str_t = table.primitive(0x0eu);
    const auto i32_t = table.primitive(0x08u);

    auto find_td = [&](std::string_view name) {
        return scope.find_type(1u, "Sample.Dm", name).token;
    };
    auto find_md = [&](U32 td, std::string_view name) {
        const auto& rows = dm_img.tables();
        for (U32 rid = 1; rid <= rows.rows(6); ++rid) {
            const U32 tok = 0x06000000u | rid;
            const auto mi = dm_img.method(tok);
            if (mi.owner == td && mi.name == name) return tok;
        }
        CHECK(false, "missing dm repro method");
        return U32{0};
    };

    // DM1: IOut<object>::Get on Dm1Derived (implements IOut<string>) -> MUST reject.
    {
        const auto iout_open = table.bind_type_definition({1u, find_td("IOut`1")});
        const auto iout_obj = table.construct_unary(iout_open, obj_t);
        const auto slot = table.declared_method(iout_obj, find_md(find_td("IOut`1"), "Get"));
        const auto der = table.bind_type_in(mod_dm, find_td("Dm1Derived"));
        expect_failure(Error::Unsupported, [&] {
            (void)types::resolve_dispatch(table, slot, der, types::DispatchKind::Virtual);
        }, "dm1_covariant_methodimpl_rejects");
    }

    // DM2: IFoo::F on Dm2Mid and Dm2Leaf -> MUST reject.
    {
        const auto ifoo = table.bind_type_in(mod_dm, find_td("IFoo"));
        const auto slot = table.declared_method(ifoo, find_md(find_td("IFoo"), "F"));
        const auto mid = table.bind_type_in(mod_dm, find_td("Dm2Mid"));
        const auto leaf = table.bind_type_in(mod_dm, find_td("Dm2Leaf"));
        expect_failure(Error::Unsupported, [&] {
            (void)types::resolve_dispatch(table, slot, mid, types::DispatchKind::Virtual);
        }, "dm2_mid_methodimpl_rejects");
        expect_failure(Error::Unsupported, [&] {
            (void)types::resolve_dispatch(table, slot, leaf, types::DispatchKind::Virtual);
        }, "dm2_leaf_methodimpl_rejects");
    }

    // DM3: IGen::G<int>() on Dm3Derived -> MUST reject.
    {
        const auto igen = table.bind_type_in(mod_dm, find_td("IGen"));
        const auto slot = table.instantiate_method(igen, find_md(find_td("IGen"), "G"), {i32_t});
        const auto der = table.bind_type_in(mod_dm, find_td("Dm3Derived"));
        expect_failure(Error::Unsupported, [&] {
            (void)types::resolve_dispatch(table, slot, der, types::DispatchKind::Virtual);
        }, "dm3_generic_methodimpl_rejects");
    }

    // DM4: IFin::Finalize() on Dm4Derived (aliases Object::Finalize!) -> MUST reject.
    {
        const auto ifin = table.bind_type_in(mod_dm, find_td("IFin"));
        const auto slot = table.declared_method(ifin, find_md(find_td("IFin"), "Finalize"));
        const auto der = table.bind_type_in(mod_dm, find_td("Dm4Derived"));
        expect_failure(Error::Unsupported, [&] {
            (void)types::resolve_dispatch(table, slot, der, types::DispatchKind::Virtual);
        }, "dm4_finalize_alias_methodimpl_rejects");
    }

    // DM5: IIn<string>::Put on Dm5Derived (implements IIn<object>) -> MUST reject.
    {
        const auto iin_open = table.bind_type_definition({1u, find_td("IIn`1")});
        const auto iin_str = table.construct_unary(iin_open, str_t);
        const auto slot = table.declared_method(iin_str, find_md(find_td("IIn`1"), "Put"));
        const auto der = table.bind_type_in(mod_dm, find_td("Dm5Derived"));
        expect_failure(Error::Unsupported, [&] {
            (void)types::resolve_dispatch(table, slot, der, types::DispatchKind::Virtual);
        }, "dm5_contravariant_methodimpl_rejects");
    }

    // Positive control: PosEnum (~PosEnum -> Object::Finalize + newslot IDisposable::Dispose).
    {
        const auto idisp_def = scope.find_type(0u, "System", "IDisposable");
        const auto idisp = table.bind_type_in(table.module_type(0u), idisp_def.token);
        const auto& core_rows = core_fx.image().tables();
        U32 disp_tok = 0, fin_tok = 0;
        const auto obj_def = scope.find_type(0u, "System", "Object");
        for (U32 rid = 1; rid <= core_rows.rows(6); ++rid) {
            const U32 tok = 0x06000000u | rid;
            const auto mi = core_fx.image().method(tok);
            if (mi.owner == idisp_def.token && mi.name == "Dispose") disp_tok = tok;
            if (mi.owner == obj_def.token && mi.name == "Finalize") fin_tok = tok;
        }
        CHECK(disp_tok != 0u && fin_tok != 0u, "found CoreLib IDisposable::Dispose and Object::Finalize");
        const auto disp_slot = table.declared_method(idisp, disp_tok);
        const auto fin_slot = table.declared_method(obj_t, fin_tok);
        const auto pos_td = find_td("PosEnum");
        const auto pos_t = table.bind_type_in(mod_dm, pos_td);
        const auto r_disp = types::resolve_dispatch(table, disp_slot, pos_t, types::DispatchKind::Virtual);
        CHECK(table.method(r_disp.method).definition == (types::Definition{1u, find_md(pos_td, "Dispose")}),
              "PosEnum IDisposable::Dispose must resolve cleanly");
        const auto r_fin = types::resolve_dispatch(table, fin_slot, pos_t, types::DispatchKind::Virtual);
        CHECK(table.method(r_fin.method).definition == (types::Definition{1u, find_md(pos_td, "Finalize")}),
              "PosEnum Object::Finalize must resolve cleanly via explicit MethodImpl");
    }
}

std::string read_ascii_string(gc::PreciseHeap& gc_heap, gc::ObjectRef str_ref) {
    CHECK(str_ref.address != 0u, "expected non-null String");
    const auto units = vm::ManagedAccess::string_units(gc_heap, str_ref);
    const auto raw = gc_heap.data(str_ref);
    const auto* ptr = raw.data + units.offset_bytes();
    const std::uint32_t len = units.size_bytes() / 2u;
    std::string out;
    out.reserve(len);
    for (std::uint32_t i = 0; i < len; ++i) {
        out.push_back(static_cast<char>(ptr[i * 2u]));
    }
    return out;
}

gc::ObjectRef make_ascii_string(vm::ManagedHeap& heap, types::TypeId str_type,
                                std::string_view ascii) {
    std::vector<U8> utf16;
    utf16.reserve(ascii.size() * 2u);
    for (char ch : ascii) {
        utf16.push_back(static_cast<U8>(ch));
        utf16.push_back(0u);
    }
    return heap.allocate_string(str_type, {utf16.data(), static_cast<U32>(utf16.size())});
}

// Suite 3B: Remediation tests covering DEFECT-W15-LK1, LK2, and PS1..PS8.
void test_remediation_lk_and_ps(const File& core_bytes, const File& rt_bytes,
                                const File& user_bytes) {
    const loader::FrameworkInput core_fx(view(core_bytes), "win-x64");
    const loader::FrameworkInput rt_fx(view(rt_bytes), "win-x64");
    const metadata::CliImage user_img(view(user_bytes));
    const types::BindingScope scope({&core_fx.image(), &rt_fx.image(), &user_img}, {&core_fx, &rt_fx});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts, 16u << 20, 65536u);
    const auto pl = bcl::net10::verify_platform_sync_layouts(table, layouts);
    const auto read_ref = [&](gc::ObjectRef obj, std::uint32_t off) {
        return vm::ManagedAccess::payload(heap.heap(), obj).slice(off, pl.ref_bytes).load_reference();
    };
    const auto read_u32 = [&](gc::ObjectRef obj, std::uint32_t off) {
        return static_cast<U32>(vm::ManagedAccess::payload(heap.heap(), obj).slice(off, 4u).load_bits());
    };

    // LK1 + LK2 + PS7: ArgumentOutOfRangeException._actualValue boxing & exact .NET 10.0.14 messages.
    {
        auto exec_site = [&](bcl::net10::PlatformSyncService svc, U32 count,
                             auto setup_vals, types::MethodId sym = 0) {
            ir::ManagedSite site{};
            site.op = ir::ManagedOp::Call;
            site.source = 0u;
            site.count = count;
            site.binding.service = bcl::net10::platform_sync_service_tag(svc);
            site.binding.symbol = sym;
            vm::CallStack cstack(16, 64);
            cstack.enter_typed({0u, 0u, 8u, 0u});
            vm::ManagedValues vals(cstack, heap.heap(), 0u);
            vals.push();
            setup_vals(vals);
            bcl::net10::PlatformSyncCallContext ctx{site, vals, heap, layouts, 1u};
            bcl::net10::execute_platform_sync_service(ctx);
            CHECK(ctx.thrown_address != 0u && ctx.wrote_heap, "expected managed exception");
            return gc::ObjectRef{ctx.thrown_address, ctx.thrown_generation};
        };

        // LK1: ThrowIfNegativeInt32(-1, "minimumLength") -> boxed Int32(-1) + exact message
        {
            const auto pname = make_ascii_string(heap, pl.string_type, "minimumLength");
            const auto ex = exec_site(bcl::net10::PlatformSyncService::ThrowIfNegativeInt32, 2u,
                                      [&](vm::ManagedValues& v) {
                                          v.set_bits(0u, static_cast<U32>(-1));
                                          v.set_reference(1u, pname);
                                      });
            CHECK(heap.type_id(ex) == pl.argument_out_of_range_ex, "LK1 neg i32 type");
            CHECK(read_ascii_string(heap.heap(), read_ref(ex, pl.arg_ex_param_name)) == "minimumLength",
                  "LK1 neg i32 param");
            CHECK(read_ascii_string(heap.heap(), read_ref(ex, pl.ex_message)) ==
                      "minimumLength ('-1') must be a non-negative value.",
                  "LK1 neg i32 message");
            const auto actual = read_ref(ex, pl.arg_oor_actual_value);
            CHECK(actual.address != 0u && heap.type_id(actual) == pl.int32_type, "LK1 neg i32 boxed type");
            CHECK(static_cast<std::int32_t>(read_u32(actual, 0u)) == -1, "LK1 neg i32 boxed value");
        }

        // LK1: ThrowIfLessThanInt32(-2, -1, "millisecondsTimeout") -> boxed Int32(-2)
        {
            const auto pname = make_ascii_string(heap, pl.string_type, "millisecondsTimeout");
            const auto ex = exec_site(bcl::net10::PlatformSyncService::ThrowIfLessThanInt32, 3u,
                                      [&](vm::ManagedValues& v) {
                                          v.set_bits(0u, static_cast<U32>(-2));
                                          v.set_bits(1u, static_cast<U32>(-1));
                                          v.set_reference(2u, pname);
                                      });
            CHECK(read_ascii_string(heap.heap(), read_ref(ex, pl.ex_message)) ==
                      "millisecondsTimeout ('-2') must be greater than or equal to '-1'.",
                  "LK1 lt i32 message");
            const auto actual = read_ref(ex, pl.arg_oor_actual_value);
            CHECK(actual.address != 0u && heap.type_id(actual) == pl.int32_type, "LK1 lt i32 boxed type");
            CHECK(static_cast<std::int32_t>(read_u32(actual, 0u)) == -2, "LK1 lt i32 boxed value");
        }

        // LK1: ThrowIfLessThanInt64(-2LL, -1LL, "timeout") -> boxed Int64(-2)
        {
            const auto pname = make_ascii_string(heap, pl.string_type, "timeout");
            const auto ex = exec_site(bcl::net10::PlatformSyncService::ThrowIfLessThanInt64, 3u,
                                      [&](vm::ManagedValues& v) {
                                          v.set_bits(0u, static_cast<U64>(std::int64_t{-2}));
                                          v.set_bits(1u, static_cast<U64>(std::int64_t{-1}));
                                          v.set_reference(2u, pname);
                                      });
            CHECK(read_ascii_string(heap.heap(), read_ref(ex, pl.ex_message)) ==
                      "timeout ('-2') must be greater than or equal to '-1'.",
                  "LK1 lt i64 message");
            const auto actual = read_ref(ex, pl.arg_oor_actual_value);
            CHECK(actual.address != 0u && heap.type_id(actual) == pl.int64_type, "LK1 lt i64 boxed type");
            const auto v64 = static_cast<std::int64_t>(
                vm::ManagedAccess::payload(heap.heap(), actual).slice(0u, 8u).load_bits());
            CHECK(v64 == -2, "LK1 lt i64 boxed value");
        }

        // LK1: ThrowIfGreaterThanInt64(2147483648LL, 2147483647LL, "timeout") -> boxed Int64(2147483648)
        {
            const auto pname = make_ascii_string(heap, pl.string_type, "timeout");
            const auto ex = exec_site(bcl::net10::PlatformSyncService::ThrowIfGreaterThanInt64, 3u,
                                      [&](vm::ManagedValues& v) {
                                          v.set_bits(0u, 2147483648ull);
                                          v.set_bits(1u, 2147483647ull);
                                          v.set_reference(2u, pname);
                                      });
            CHECK(read_ascii_string(heap.heap(), read_ref(ex, pl.ex_message)) ==
                      "timeout ('2147483648') must be less than or equal to '2147483647'.",
                  "LK1 gt i64 message");
            const auto actual = read_ref(ex, pl.arg_oor_actual_value);
            CHECK(actual.address != 0u && heap.type_id(actual) == pl.int64_type, "LK1 gt i64 boxed type");
            const auto v64 = static_cast<std::int64_t>(
                vm::ManagedAccess::payload(heap.heap(), actual).slice(0u, 8u).load_bits());
            CHECK(v64 == 2147483648LL, "LK1 gt i64 boxed value");
        }

        // LK1 + PS7: ThrowGcKindOutOfRange keeps ActualValue == null and exact .NET 10.0.14 message.
        {
            const auto pname = make_ascii_string(heap, pl.string_type, "kind");
            const auto ex = exec_site(bcl::net10::PlatformSyncService::ThrowGcKindOutOfRange, 1u,
                                      [&](vm::ManagedValues& v) { v.set_reference(0u, pname); });
            CHECK(read_ref(ex, pl.arg_oor_actual_value).address == 0u, "ThrowGcKindOutOfRange ActualValue must be null");
            CHECK(read_ascii_string(heap.heap(), read_ref(ex, pl.ex_message)) ==
                      "Argument must be between Any and Background.",
                  "PS7 GcKind message");
        }

        // LK2: Exact .NET 10.0.14 messages on LockRecursionException & SynchronizationLockException.
        {
            const auto ex_rec = exec_site(bcl::net10::PlatformSyncService::ThrowLockRecursion, 0u,
                                          [](vm::ManagedValues&) {});
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_rec, pl.ex_message)) ==
                      "The lock has reached the limit of recursive enters.",
                  "LK2 ThrowLockRecursion message");
            const auto ex_un = exec_site(bcl::net10::PlatformSyncService::ThrowLockExitUnowned, 0u,
                                         [](vm::ManagedValues&) {});
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_un, pl.ex_message)) ==
                      "The calling thread does not hold the lock.",
                  "LK2 ThrowLockExitUnowned message");
        }

        // PS1: ThrowArrayPoolNull enum mapping (0x02->"array", 0x04->"key", 0x1a/other->BadArgument).
        {
            const auto ex_arr = exec_site(bcl::net10::PlatformSyncService::ThrowArrayPoolNull, 1u,
                                          [](vm::ManagedValues& v) { v.set_bits(0u, 0x02u); });
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_arr, pl.arg_ex_param_name)) == "array",
                  "PS1 0x02 -> array");
            const auto ex_key = exec_site(bcl::net10::PlatformSyncService::ThrowArrayPoolNull, 1u,
                                          [](vm::ManagedValues& v) { v.set_bits(0u, 0x04u); });
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_key, pl.arg_ex_param_name)) == "key",
                  "PS1 0x04 -> key");
            for (const U32 bad_enum : {0x1au, 0x00u, 0x99u}) {
                expect_failure(Error::BadArgument, [&] {
                    (void)exec_site(bcl::net10::PlatformSyncService::ThrowArrayPoolNull, 1u,
                                    [&](vm::ManagedValues& v) { v.set_bits(0u, bad_enum); });
                }, "ps1_bad_enum_rejects");
            }
        }

        // PS2: ThrowDestinationTooShort sets ParamName == "destination".
        {
            const auto ex_dst = exec_site(bcl::net10::PlatformSyncService::ThrowDestinationTooShort, 0u,
                                          [](vm::ManagedValues&) {});
            CHECK(heap.type_id(ex_dst) == pl.argument_ex && read_u32(ex_dst, pl.ex_hresult) == 0x80070057u,
                  "PS2 type & HR");
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_dst, pl.arg_ex_param_name)) == "destination",
                  "PS2 ParamName must be destination");
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_dst, pl.ex_message)) ==
                      "Destination is too short.",
                  "PS2 message");
        }

        // PS3: Non-String object passed as param_name MUST fail closed with Error::BadArgument.
        {
            const auto obj_ref = heap.allocate(table.primitive(0x1cu));
            expect_failure(Error::BadArgument, [&] {
                (void)exec_site(bcl::net10::PlatformSyncService::ThrowIfNullPlatformArg, 2u,
                                [&](vm::ManagedValues& v) {
                                    v.set_reference(0u, {});
                                    v.set_reference(1u, obj_ref);
                                });
            }, "ps3_non_string_param_throw_if_null");
            expect_failure(Error::BadArgument, [&] {
                (void)exec_site(bcl::net10::PlatformSyncService::ThrowIfNegativeInt32, 2u,
                                [&](vm::ManagedValues& v) {
                                    v.set_bits(0u, static_cast<U32>(-5));
                                    v.set_reference(1u, obj_ref);
                                });
            }, "ps3_non_string_param_throw_if_negative");
        }

        // PS7: ThrowMathMinMaxUInt32, ThrowInvalidOperation (all 3 tokens), ThrowOverflow (char/Int32/UInt64).
        {
            const auto ex_mm = exec_site(bcl::net10::PlatformSyncService::ThrowMathMinMaxUInt32, 2u,
                                         [](vm::ManagedValues& v) {
                                             v.set_bits(0u, 10u);
                                             v.set_bits(1u, 2u);
                                         });
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_mm, pl.ex_message)) ==
                      "'10' cannot be greater than 2.",
                  "PS7 MathMinMaxUInt32 message");

            const auto sym_2496 = table.entry({0u, 0x06002496u});
            const auto ex_io1 = exec_site(bcl::net10::PlatformSyncService::ThrowInvalidOperation, 0u,
                                          [](vm::ManagedValues&) {}, sym_2496);
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_io1, pl.ex_message)) ==
                      "Enumeration has either not started or has already finished.",
                  "PS7 0x06002496 message");

            const auto sym_2494 = table.entry({0u, 0x06002494u});
            const auto ex_io2 = exec_site(bcl::net10::PlatformSyncService::ThrowInvalidOperation, 1u,
                                          [](vm::ManagedValues& v) { v.set_bits(0u, 0u); }, sym_2494);
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_io2, pl.ex_message)) ==
                      "Enumeration has not started. Call MoveNext.",
                  "PS7 0x06002494(0) message");
            const auto ex_io3 = exec_site(bcl::net10::PlatformSyncService::ThrowInvalidOperation, 1u,
                                          [](vm::ManagedValues& v) { v.set_bits(0u, 1u); }, sym_2494);
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_io3, pl.ex_message)) ==
                      "Enumeration already finished.",
                  "PS7 0x06002494(1) message");

            const auto sym_2239 = table.entry({0u, 0x06002239u});
            const auto ex_io4 = exec_site(bcl::net10::PlatformSyncService::ThrowInvalidOperation, 0u,
                                          [](vm::ManagedValues&) {}, sym_2239);
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_io4, pl.ex_message)) ==
                      "Operations that change non-concurrent collections must have exclusive access. "
                      "A concurrent update was performed on this collection and corrupted its state. "
                      "The collection's state is no longer correct.",
                  "PS7 0x06002239 message");

            const auto sym_ef8 = table.entry({0u, 0x06000ef8u});
            const auto ex_ov1 = exec_site(bcl::net10::PlatformSyncService::ThrowOverflow, 0u,
                                          [](vm::ManagedValues&) {}, sym_ef8);
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_ov1, pl.ex_message)) ==
                      "Value was either too large or too small for a character.",
                  "PS7 0x06000ef8 message");
            const auto sym_efd = table.entry({0u, 0x06000efdu});
            const auto ex_ov2 = exec_site(bcl::net10::PlatformSyncService::ThrowOverflow, 0u,
                                          [](vm::ManagedValues&) {}, sym_efd);
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_ov2, pl.ex_message)) ==
                      "Value was either too large or too small for an Int32.",
                  "PS7 0x06000efd message");
            const auto sym_f00 = table.entry({0u, 0x06000f00u});
            const auto ex_ov3 = exec_site(bcl::net10::PlatformSyncService::ThrowOverflow, 0u,
                                          [](vm::ManagedValues&) {}, sym_f00);
            CHECK(read_ascii_string(heap.heap(), read_ref(ex_ov3, pl.ex_message)) ==
                      "Value was either too large or too small for a UInt64.",
                  "PS7 0x06000f00 message");
        }
    }

    // PS4: ClearArrayPoolBuffer charges 1 step per max_batch_bytes batch and enforces step limit.
    {
        const U32 buf_len = 4u * vm::ManagedAccess::max_batch_bytes;
        const auto byte_arr_t = table.szarray(table.primitive(0x05u));
        const auto arr = heap.allocate(byte_arr_t, buf_len);
        vm::ManagedAccess::elements(heap.heap(), arr, 0u, 1u).store_bits(0x5au);
        vm::ManagedAccess::elements(heap.heap(), arr, buf_len - 1u, 1u).store_bits(0xa5u);

        ir::ManagedSite clr_site{};
        clr_site.op = ir::ManagedOp::Call;
        clr_site.source = 0u;
        clr_site.count = 1u;
        clr_site.binding.service =
            bcl::net10::platform_sync_service_tag(bcl::net10::PlatformSyncService::ClearArrayPoolBuffer);
        vm::CallStack cstack(16, 64);
        cstack.enter_typed({0u, 0u, 8u, 0u});
        vm::ManagedValues vals(cstack, heap.heap(), 0u);
        vals.push();
        vals.set_reference(0u, arr);

        struct StepMeter { U64 charged = 0; U64 limit = 100; };
        StepMeter meter{};
        bcl::net10::PlatformSyncCallContext ctx{clr_site, vals, heap, layouts, 1u};
        ctx.charge_steps = [](void* p, U64 n) {
            auto* m = static_cast<StepMeter*>(p);
            if (m->charged + n > m->limit) {
                throw Failure{Error::LimitExceeded, "step budget exhausted"};
            }
            m->charged += n;
        };
        ctx.steps_ctx = &meter;
        bcl::net10::execute_platform_sync_service(ctx);
        CHECK(meter.charged == 4u && ctx.wrote_heap, "PS4 4-batch ClearArrayPoolBuffer must charge 4 steps");
        CHECK(vm::ManagedAccess::elements(heap.heap(), arr, 0u, 1u).load_bits() == 0u &&
              vm::ManagedAccess::elements(heap.heap(), arr, buf_len - 1u, 1u).load_bits() == 0u,
              "PS4 buffer must be zeroed");

        meter = {0u, 2u};
        expect_failure(Error::LimitExceeded, [&] {
            bcl::net10::execute_platform_sync_service(ctx);
        }, "ps4_step_limit_enforced");
    }

    // PS5: Multi-object GC headroom via before_alloc_batch reclaims garbage before 3-object raise.
    {
        vm::ManagedHeap small_heap(table, layouts, 1u << 20, 8u);  // object_limit = 8
        const auto obj_t = table.primitive(0x1cu);
        const auto pname = make_ascii_string(small_heap, pl.string_type, "minimumLength");
        for (int i = 0; i < 6; ++i) {
            (void)small_heap.allocate(obj_t);  // 6 unrooted garbage objects -> 7/8 used!
        }
        CHECK(small_heap.heap().live_objects() == 7u, "PS5 setup 7/8 objects live");

        struct BatchGcState {
            vm::ManagedHeap* heap;
            gc::ObjectRef rooted_param;
            U32 batch_calls = 0;
            U32 collections = 0;
        };
        BatchGcState st{&small_heap, pname, 0u, 0u};

        ir::ManagedSite site{};
        site.op = ir::ManagedOp::Call;
        site.source = 0u;
        site.count = 2u;
        site.binding.service =
            bcl::net10::platform_sync_service_tag(bcl::net10::PlatformSyncService::ThrowIfNegativeInt32);
        vm::CallStack cstack(16, 64);
        cstack.enter_typed({0u, 0u, 8u, 0u});
        vm::ManagedValues vals(cstack, small_heap.heap(), 0u);
        vals.push();
        vals.set_bits(0u, static_cast<U32>(-7));
        vals.set_reference(1u, pname);

        bcl::net10::PlatformSyncCallContext ctx{site, vals, small_heap, layouts, 1u};
        ctx.alloc_ctx = &st;
        ctx.before_alloc_batch = [](void* p, const bcl::net10::PlatformSyncCallContext::AllocItem* items,
                                    std::size_t count) {
            auto* s = static_cast<BatchGcState*>(p);
            ++s->batch_calls;
            std::vector<gc::PreciseHeap::AllocationRequest> reqs;
            reqs.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                reqs.push_back({&s->heap->descriptor(items[i].type), items[i].length});
            }
            if (s->heap->heap().should_collect_batch(reqs.data(), reqs.size())) {
                ++s->collections;
                const gc::ObjectRef roots[] = {s->rooted_param};
                (void)s->heap->heap().collect(roots, 1u);
            }
        };
        bcl::net10::execute_platform_sync_service(ctx);
        CHECK(st.batch_calls == 1u && st.collections == 1u,
              "PS5 before_alloc_batch must trigger pressure collection for 3-object raise");
        CHECK(ctx.thrown_address != 0u, "PS5 exception must allocate cleanly after GC");
        const gc::ObjectRef ex{ctx.thrown_address, ctx.thrown_generation};
        const auto actual = vm::ManagedAccess::payload(small_heap.heap(), ex)
                                .slice(pl.arg_oor_actual_value, pl.ref_bytes)
                                .load_reference();
        CHECK(actual.address != 0u && small_heap.type_id(actual) == pl.int32_type, "PS5 boxed actual");
    }

    // PS6: GcGetMemoryInfo clamps budget > INT64_MAX to INT64_MAX (never negative int64_t).
    {
        vm::ManagedHeap huge_heap(table, layouts, UINT64_MAX, 65536u);
        const auto data_obj = huge_heap.allocate(pl.gc_memory_info_data);
        ir::ManagedSite gc_site{};
        gc_site.op = ir::ManagedOp::Call;
        gc_site.source = 0u;
        gc_site.count = 2u;
        gc_site.binding.service =
            bcl::net10::platform_sync_service_tag(bcl::net10::PlatformSyncService::GcGetMemoryInfo);
        vm::CallStack cstack(16, 64);
        cstack.enter_typed({0u, 0u, 8u, 0u});
        vm::ManagedValues vals(cstack, huge_heap.heap(), 0u);
        vals.push();
        vals.set_reference(0u, data_obj);
        vals.set_bits(1u, 0u);
        bcl::net10::PlatformSyncCallContext ctx{gc_site, vals, huge_heap, layouts, 1u};
        bcl::net10::execute_platform_sync_service(ctx);
        const auto payload = vm::ManagedAccess::payload(huge_heap.heap(), data_obj);
        const auto avail = static_cast<std::int64_t>(payload.slice(pl.gc_total_available, 8u).load_bits());
        const auto thresh = static_cast<std::int64_t>(payload.slice(pl.gc_high_threshold, 8u).load_bits());
        CHECK(avail == INT64_MAX, "PS6 TotalAvailableMemoryBytes must clamp to INT64_MAX");
        CHECK(thresh > 0 && thresh <= INT64_MAX, "PS6 HighMemoryLoadThresholdBytes must stay positive <= INT64_MAX");
    }

    // PS8: FailCustomFormatter generic argument match + validate_platform_sync_wrapper tamper rejection.
    {
        const auto dish_t = table.bind_type_in(table.module_type(0u), core_fx.image().method(0x060082c7u).owner);
        const auto caller_i32 = table.instantiate_method(dish_t, 0x060082c7u, {table.primitive(0x08u)});
        const auto sink_str = table.instantiate_method(dish_t, 0x060082c7u, {table.primitive(0x0eu)});
        ir::ManagedSite fcf_site{};
        fcf_site.op = ir::ManagedOp::Call;
        fcf_site.il_offset = 0u;
        fcf_site.binding.service =
            bcl::net10::platform_sync_service_tag(bcl::net10::PlatformSyncService::FailCustomFormatter);
        fcf_site.binding.symbol = caller_i32;
        CHECK(bcl::net10::valid_platform_sync_service_site(table, caller_i32, fcf_site),
              "PS8 matching FailCustomFormatter<int32> must pass");
        fcf_site.binding.symbol = sink_str;
        CHECK(!bcl::net10::valid_platform_sync_service_site(table, caller_i32, fcf_site),
              "PS8 mismatched FailCustomFormatter<int32> vs <string> must fail");

        vm::StaticState statics;
        const auto probes_td = scope.find_type(2u, "Sample.W15", "Probes");
        auto find_probe = [&](std::string_view name) {
            const auto& rows = user_img.tables();
            for (U32 rid = 1; rid <= rows.rows(6); ++rid) {
                const U32 tok = 0x06000000u | rid;
                if (user_img.method(tok).owner == probes_td.token && user_img.method(tok).name == name) {
                    return table.entry({2u, tok});
                }
            }
            CHECK(false, "missing probe");
            return types::MethodId{0};
        };

        // PS8a: Structurally-consistent tamper of 0x0600417d (ProcessorNumberSpeedCheck) stripping
        //       ConstI32 + StoreStatic while keeping Call + Return valid -> validate_platform_sync_wrapper rejects!
        {
            auto plan = prepare::plan_managed_lifetime(
                table, find_probe("P1_Topology"), {}, {}, {}, {}, false, {}, true, true);
            bool tampered = false;
            for (auto& pm : plan.methods) {
                if (pm.definition.token == 0x0600417du) {
                    // Remove ConstI32 (idx 0) and StoreStatic (idx 1, site 0); shift remaining site indices down by 1.
                    CHECK(pm.checked.instructions.size() == 4u && pm.checked.sites.size() == 3u,
                          "PS8a expected 4 insns / 3 sites");
                    pm.checked.instructions.erase(pm.checked.instructions.begin(),
                                                  pm.checked.instructions.begin() + 2);
                    pm.checked.sites.erase(pm.checked.sites.begin());
                    for (auto& ins : pm.checked.instructions) {
                        if (ins.op == ir::Op::Managed) ins.y -= 1u;
                    }
                    pm.checked.blocks[0].count = static_cast<U32>(pm.checked.instructions.size());
                    tampered = true;
                }
            }
            CHECK(tampered, "PS8a stripped 0x0600417d StoreStatic cleanly");
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::compile_lifetime(plan, statics, false, true, true);
            }, "ps8_0600417d_stripped_stsfld_rejects");
        }

        // PS8b: Structurally-consistent tamper of 0x06000559 (GetEnvironmentVariable):
        //       (1) replace LoadString@0x01 with Null (stripped LoadString);
        //       (2) inject rogue NewArray site at il_offset 0x01 -> validate_platform_sync_wrapper rejects both!
        {
            auto base_plan = prepare::plan_managed_lifetime(
                table, find_probe("P3_EnvAndCulture"), {}, {}, {}, {}, false, {}, true, true);
            // (1) Replace LoadString@0x01 with ManagedOp::Null (still structurally valid in IR!)
            {
                auto plan = base_plan;
                bool stripped = false;
                for (auto& pm : plan.methods) {
                    if (pm.definition.token == 0x06000559u) {
                        for (auto& s : pm.checked.sites) {
                            if (s.op == ir::ManagedOp::LoadString) {
                                s.op = ir::ManagedOp::Null;
                                s.binding = {};
                                stripped = true;
                                break;
                            }
                        }
                    }
                }
                CHECK(stripped, "PS8b replaced 0x06000559 LoadString with Null");
                expect_failure(Error::Unsupported, [&] {
                    (void)runtime::compile_lifetime(plan, statics, false, true, true);
                }, "ps8_06000559_stripped_ldstr_rejects");
            }
            // (2) Replace LoadString@0x01 with rogue NewArray site -> validate_platform_sync_wrapper rejects!
            {
                auto plan = base_plan;
                bool injected = false;
                for (auto& pm : plan.methods) {
                    if (pm.definition.token == 0x06000559u) {
                        for (auto& s : pm.checked.sites) {
                            if (s.op == ir::ManagedOp::LoadString) {
                                s.op = ir::ManagedOp::NewArray;
                                injected = true;
                                break;
                            }
                        }
                    }
                }
                CHECK(injected, "PS8b injected rogue NewArray");
                expect_failure(Error::Unsupported, [&] {
                    (void)runtime::compile_lifetime(plan, statics, false, true, true);
                }, "ps8_06000559_injected_newarr_rejects");
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc >= 2, "expected framework directory argument");
        const std::filesystem::path fx(argv[1]);
        const auto core_bytes = read_file(fx / "System.Private.CoreLib.dll");
        const auto rt_bytes = read_file(fx / "System.Runtime.dll");
        const auto user_bytes = build_w15_probe_assembly();
        const auto spoof_bytes = build_spoof_assembly();

        test_public_abi(core_bytes, rt_bytes, user_bytes);
        test_internal_security_and_stress(core_bytes, rt_bytes, user_bytes, spoof_bytes);
        test_dispatch_map_dm1_to_dm5(core_bytes);
        test_remediation_lk_and_ps(core_bytes, rt_bytes, user_bytes);
        std::printf("wave15_r9_platform_sync_test PASS (Pillars 1-3 C1/C2, T1/T2 Lock/TID, ArrayPool+Interp, R5/R6/4-gate tamper, GC stress, SR anti-bypass, DM1-DM5, LK1-LK2, PS1-PS8)\n");
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "wave15_r9_platform_sync_test uncaught Failure: code=%d tok=0x%08x il=0x%x reason=%s\n",
                     static_cast<int>(f.code), f.token, f.il_offset, f.reason ? f.reason : "(null)");
        return 1;
    }
}
