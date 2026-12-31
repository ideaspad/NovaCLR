// TASK-080 / TEST-080.2 & TEST-080.3 internal opt-in finalizer override and
// external-access drain verification.
//
// BOUNDARY NOTE (ADR-0032 strictly Proposed):
//   - Default public hosts (`ncr_query`) MUST refuse finalizable types and
//     return NCR_UNSUPPORTED with steps=0, effects=0 (verified below).
//   - TEST-080.4 (real platform EventSource/ETW/EventPipe/SafeHandle
//     registration, early init failure, revoke, callback drain) remains
//     STRICTLY ADR-0032 BLOCKED and is NOT closed by internal heap/gate tests.

#include <novaclr/api.h>

#include "loader/framework_input.h"
#include "prepare/call_plan.h"
#include "runtime/call_driver.h"
#include "runtime/cooperative_driver.h"
#include "threading/callback_registry.h"
#include "threading/execution_gate.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using I32 = std::int32_t;
using Id = std::uint32_t;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using runtime::FinalizerExecutor;
using runtime::ManagedServices;

void check(bool ok, const char* msg, int line) {
    if (!ok) {
        std::fprintf(stderr, "finalizer_override_test.cpp:%d: %s\n", line, msg);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check((cond), (msg), __LINE__)

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = stream.tellg();
    CHECK(size > 0 && size <= 64 * 1024 * 1024, "invalid framework file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    CHECK(static_cast<bool>(stream.seekg(0).read(reinterpret_cast<char*>(data.data()), size)),
          "framework read failed");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

template<std::size_t N>
NCR_Bytes ctext(const char (&lit)[N]) {
    return {reinterpret_cast<const U8*>(lit), static_cast<U32>(N - 1)};
}

struct OverrideAssembly {
    std::vector<U8> pe;

    struct TypeTokens {
        U32 def = 0;
        U32 ctor = 0;
        U32 finalizer = 0;
    };

    TypeTokens harness{};
    TypeTokens base_type{};
    TypeTokens override_chain{};
    TypeTokens override_no_chain{};
    TypeTokens grand_override{};
    TypeTokens inherit_only{};

    U32 f_base_count = 0;
    U32 f_derived_count = 0;
    U32 f_no_chain_count = 0;
    U32 f_grand_count = 0;
    U32 f_order_trace = 0;
    U32 f_saved_obj = 0;
    U32 f_resurrect_once = 0;
    U32 m_alloc_override = 0;

    explicit OverrideAssembly(const loader::FrameworkInput& runtime_fx) {
        std::vector<U8> strings(1, 0);
        auto add_str = [&](const char* s) -> U16 {
            const auto off = static_cast<U16>(strings.size());
            while (*s) strings.push_back(static_cast<U8>(*s++));
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs(1, 0);
        auto add_blob = [&](const std::vector<U8>& data) -> U16 {
            const auto off = static_cast<U16>(blobs.size());
            CHECK(data.size() < 128, "blob too large");
            blobs.push_back(static_cast<U8>(data.size()));
            blobs.insert(blobs.end(), data.begin(), data.end());
            return off;
        };

        const auto& rt_tables = runtime_fx.image().tables();
        const U16 rt_maj = static_cast<U16>(rt_tables.column(0x20000001u, 1));
        const U16 rt_min = static_cast<U16>(rt_tables.column(0x20000001u, 2));
        const U16 rt_bld = static_cast<U16>(rt_tables.column(0x20000001u, 3));
        const U16 rt_rev = static_cast<U16>(rt_tables.column(0x20000001u, 4));
        const auto rt_tok = runtime_fx.token();
        const U16 rt_pkt = add_blob({rt_tok.begin(), rt_tok.end()});

        const U16 sig_ctor = add_blob({0x20, 0x00, 0x01});       // instance void()
        const U16 sig_entry = add_blob({0x00, 0x01, 0x08, 0x08}); // static int32(int32)
        const U16 sig_f_i32 = add_blob({0x06, 0x08});            // int32
        const U16 sig_f_obj = add_blob({0x06, 0x1c});            // object

        const U16 ns = add_str("Nova.OverrideTests");
        const U16 name_ctor = add_str(".ctor");
        const U16 name_fin = add_str("Finalize");
        const U16 name_alloc = add_str("AllocOverride");

        struct FieldRow { U16 flags; U16 name; U16 sig; };
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; };
        struct TypeRow { U32 flags; U16 name; U16 ns; U16 extends; U16 fl; U16 ml; };

        std::vector<FieldRow> fields;
        std::vector<MethodRow> methods;
        std::vector<TypeRow> types;

        auto push_field = [&](U16 flags, const char* name, U16 sig) -> U32 {
            fields.push_back({flags, add_str(name), sig});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        auto push_method = [&](U32 rva, U16 flags, U16 name, U16 sig) -> U32 {
            methods.push_back({rva, 0, flags, name, sig});
            return 0x06000000u | static_cast<U32>(methods.size());
        };
        auto begin_type = [&](U32 flags, const char* name, U16 ns_idx, U16 extends) -> U32 {
            const auto fl = static_cast<U16>(fields.size() + 1);
            const auto ml = static_cast<U16>(methods.size() + 1);
            types.push_back({flags, add_str(name), ns_idx, extends, fl, ml});
            return 0x02000000u | static_cast<U32>(types.size());
        };

        constexpr U16 obj_extends = 5;          // TypeRef 1 (System.Object) -> (1 << 2) | 1
        constexpr U32 pub_bfi = 0x00100001u;
        constexpr U32 pub_sealed_bfi = 0x00100101u;
        constexpr U16 f_static = 0x0016u;
        constexpr U16 m_ctor = 0x1886u;
        constexpr U16 m_fin = 0x00c4u;          // Family | Virtual | HideBySig
        constexpr U16 m_static = 0x0096u;

        // Body RVAs:
        //   0x2080: trivial `ret` (for stubbed finalizers)
        //   0x20a0: `ldarg.0; call Object::.ctor (MemberRef 1); ret` (for Base::.ctor)
        //   0x20c0: `ldarg.0; call Base::.ctor; ret` (for OverrideChaining::.ctor)
        //   0x20e0: `newobj OverrideChaining::.ctor; pop; ldarg.0; ret` (for AllocOverride)
        constexpr U32 rva_ret = 0x2080u;
        constexpr U32 rva_base_ctor = 0x20a0u;
        constexpr U32 rva_ovr_ctor = 0x20c0u;
        constexpr U32 rva_alloc_ovr = 0x20e0u;

        // 1: <Module>
        begin_type(0, "<Module>", 0, 0);

        // 2: Harness
        harness.def = begin_type(pub_sealed_bfi, "Harness", ns, obj_extends);
        f_base_count = push_field(f_static, "BaseCount", sig_f_i32);
        f_derived_count = push_field(f_static, "DerivedCount", sig_f_i32);
        f_no_chain_count = push_field(f_static, "NoChainCount", sig_f_i32);
        f_grand_count = push_field(f_static, "GrandCount", sig_f_i32);
        f_order_trace = push_field(f_static, "OrderTrace", sig_f_i32);
        f_resurrect_once = push_field(f_static, "ResurrectOnce", sig_f_i32);
        f_saved_obj = push_field(f_static, "SavedObj", sig_f_obj);
        m_alloc_override = push_method(rva_alloc_ovr, m_static, name_alloc, sig_entry);

        // 3: Base : System.Object (non-sealed, defines Finalize)
        base_type.def = begin_type(pub_bfi, "Base", ns, obj_extends);
        base_type.ctor = push_method(rva_base_ctor, m_ctor, name_ctor, sig_ctor);
        base_type.finalizer = push_method(rva_ret, m_fin, name_fin, sig_ctor);
        const U16 base_coded = static_cast<U16>((types.size() << 2) | 0u);

        // 4: OverrideChaining : Base (non-sealed, overrides Finalize and chains Base::Finalize)
        override_chain.def = begin_type(pub_bfi, "OverrideChaining", ns, base_coded);
        override_chain.ctor = push_method(rva_ovr_ctor, m_ctor, name_ctor, sig_ctor);
        override_chain.finalizer = push_method(rva_ret, m_fin, name_fin, sig_ctor);
        const U16 ovr_coded = static_cast<U16>((types.size() << 2) | 0u);

        // 5: OverrideNoChain : Base (sealed, overrides Finalize WITHOUT calling Base::Finalize)
        override_no_chain.def = begin_type(pub_sealed_bfi, "OverrideNoChain", ns, base_coded);
        override_no_chain.ctor = push_method(rva_ovr_ctor, m_ctor, name_ctor, sig_ctor);
        override_no_chain.finalizer = push_method(rva_ret, m_fin, name_fin, sig_ctor);

        // 6: GrandOverride : OverrideChaining (sealed, 3-level Finalize override chain)
        grand_override.def = begin_type(pub_sealed_bfi, "GrandOverride", ns, ovr_coded);
        grand_override.ctor = push_method(rva_ret, m_ctor, name_ctor, sig_ctor);
        grand_override.finalizer = push_method(rva_ret, m_fin, name_fin, sig_ctor);

        // 7: InheritOnly : OverrideChaining (sealed, inherits OverrideChaining::Finalize)
        inherit_only.def = begin_type(pub_sealed_bfi, "InheritOnly", ns, ovr_coded);
        inherit_only.ctor = push_method(rva_ret, m_ctor, name_ctor, sig_ctor);

        const U16 s_mod = add_str("OverrideFixture.dll");
        const U16 s_asm = add_str("OverrideFixture");
        const U16 s_rt = add_str("System.Runtime");
        const U16 s_sys = add_str("System");
        const U16 s_obj = add_str("Object");

        std::vector<U8> md;
        auto put = [&](U32 pos, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8 * i));
        };
        auto app = [&](U32 val, U32 width = 4) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + width);
            put(pos, val, width);
        };
        auto app64 = [&](U64 val) {
            app(static_cast<U32>(val), 4);
            app(static_cast<U32>(val >> 32), 4);
        };
        auto align4 = [&] { while (md.size() % 4) md.push_back(0); };

        md.resize(28, 0);
        put(0, 0x424a5342u);
        put(4, 1, 2);
        put(6, 1, 2);
        put(12, 8);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 5, 2);

        auto add_stream = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_stream("#~");
        const U32 h_str = add_stream("#Strings");
        const U32 h_blb = add_stream("#Blob");
        const U32 h_gds = add_stream("#GUID");
        const U32 h_us = add_stream("#US");
        auto close_stream = [&](U32 hdr, U32 start) {
            align4();
            put(hdr, start);
            put(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);
        app(0x01000002u, 4);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 32) | (U64{1} << 35);
        app64(valid_mask);
        app64(0);
        // Module(1), TypeRef(1), TypeDef(N), Field(F), MethodDef(M), MemberRef(1), Assembly(1), AssemblyRef(1)
        app(1);
        app(1);
        app(static_cast<U32>(types.size()));
        app(static_cast<U32>(fields.size()));
        app(static_cast<U32>(methods.size()));
        app(1);
        app(1);
        app(1);

        // Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // TypeRef 1: System.Object
        app(6, 2); app(s_obj, 2); app(s_sys, 2);
        // TypeDef
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.fl, 2); app(t.ml, 2);
        }
        // Field
        for (const auto& f : fields) {
            app(f.flags, 2); app(f.name, 2); app(f.sig, 2);
        }
        // MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(1, 2);
        }
        // MemberRef 1: System.Object::.ctor -> TypeRef 1 parent = (1 << 3) | 1 = 9
        app(9, 2); app(name_ctor, 2); app(sig_ctor, 2);
        // Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // AssemblyRef (System.Runtime)
        app(rt_maj, 2); app(rt_min, 2); app(rt_bld, 2); app(rt_rev, 2);
        app(0, 4); app(rt_pkt, 2); app(s_rt, 2); app(0, 2); app(0, 2);
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x61 + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        CHECK(md.size() <= 0x1a00u, "override fixture metadata overflow");
        pe.assign(0x2200, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8 * i));
        };
        w(0, 0x5a4du, 2);
        w(60, 0x80u, 4);
        w(0x80, 0x4550u, 4);
        w(0x84, 0x014cu, 2);
        w(0x86, 1, 2);
        w(0x94, 224, 2);
        w(0x96, 0x2002u, 2);
        constexpr U32 opt = 0x98;
        w(opt + 0, 0x010bu, 2);
        w(opt + 32, 0x2000u, 4);
        w(opt + 36, 0x0200u, 4);
        w(opt + 56, 0x4000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x2000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x2000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x2200u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);

        auto write_tiny = [&](U32 rva, const std::vector<U8>& il) {
            CHECK(il.size() < 64, "tiny body too big");
            const U32 off = 0x200u + (rva - 0x2000u);
            pe[off] = static_cast<U8>((il.size() << 2) | 2u);
            std::memcpy(pe.data() + off + 1, il.data(), il.size());
        };
        auto put_tok = [&](std::vector<U8>& il, U32 tok) {
            for (U32 i = 0; i < 4; ++i) il.push_back(static_cast<U8>(tok >> (8 * i)));
        };

        write_tiny(rva_ret, {0x2a});

        std::vector<U8> il_base_ctor = {0x02, 0x28};
        put_tok(il_base_ctor, 0x0a000001u); // Object::.ctor
        il_base_ctor.push_back(0x2a);
        write_tiny(rva_base_ctor, il_base_ctor);

        std::vector<U8> il_ovr_ctor = {0x02, 0x28};
        put_tok(il_ovr_ctor, base_type.ctor);
        il_ovr_ctor.push_back(0x2a);
        write_tiny(rva_ovr_ctor, il_ovr_ctor);

        std::vector<U8> il_alloc = {0x73}; // newobj OverrideChaining::.ctor
        put_tok(il_alloc, override_chain.ctor);
        il_alloc.push_back(0x26); // pop
        il_alloc.push_back(0x02); // ldarg.0
        il_alloc.push_back(0x2a); // ret
        write_tiny(rva_alloc_ovr, il_alloc);

        std::memcpy(pe.data() + 0x400, md.data(), md.size());
    }

    Bytes bytes() const { return {pe.data(), static_cast<U32>(pe.size())}; }
};

struct SiteBuilder {
    prepare::PlannedMethod method;
    U32 next_il = 0;

    SiteBuilder(Id id, Id owner, U32 token, U32 args, U32 locals, U32 slots)
        : method{id, owner, {0, token}, {}} {
        method.checked.argument_count = args;
        method.checked.local_count = locals;
        method.checked.slot_count = slots;
        method.checked.returns_value = false;
    }

    U32 emit(Op op, U32 x = 0, U32 y = 0, U32 z = 0) {
        const auto idx = static_cast<U32>(method.checked.instructions.size());
        method.checked.instructions.push_back({op, x, y, z, next_il});
        next_il += 4;
        return idx;
    }

    U32 emit_site(ir::ManagedSite site) {
        const auto il = next_il;
        next_il += 4;
        site.il_offset = il;
        const auto site_idx = static_cast<U32>(method.checked.sites.size());
        method.checked.sites.push_back(std::move(site));
        const auto ins_idx = static_cast<U32>(method.checked.instructions.size());
        method.checked.instructions.push_back({Op::Managed, site.source, site_idx, site.count, il});
        return ins_idx;
    }

    void emit_load_static_i32(U32 dst, Id field_id, Id i32_t, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadStatic;
        site.destination = dst;
        site.result = {Kind::I32, i32_t};
        site.binding.symbol = field_id;
        site.binding.value = {Kind::I32, i32_t};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_store_static_i32(U32 src, Id field_id, Id i32_t, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreStatic;
        site.source = src;
        site.count = 1;
        site.binding.symbol = field_id;
        site.binding.value = {Kind::I32, i32_t};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_inc_static(U32 s1, U32 s2, Id field_id, Id i32_t, const std::vector<ir::Root>& roots) {
        emit_load_static_i32(s1, field_id, i32_t, roots);
        emit(Op::ConstI32, s2, 1);
        emit(Op::Add, s1, s1, s2);
        emit_store_static_i32(s1, field_id, i32_t, roots);
    }

    void emit_append_trace(U32 s1, U32 s2, Id trace_field, U32 digit, Id i32_t,
                           const std::vector<ir::Root>& roots) {
        emit_load_static_i32(s1, trace_field, i32_t, roots);
        emit(Op::ConstI32, s2, 10);
        emit(Op::Mul, s1, s1, s2);
        emit(Op::ConstI32, s2, digit);
        emit(Op::Add, s1, s1, s2);
        emit_store_static_i32(s1, trace_field, i32_t, roots);
    }

    void emit_direct_call_void(U32 arg_slot, Id target_id, Id owner_type,
                               const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = arg_slot;
        site.count = 1;
        site.binding.symbol = target_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_store_static_obj(U32 src, Id field_id, Id obj_t, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreStatic;
        site.source = src;
        site.count = 1;
        site.binding.symbol = field_id;
        site.binding.value = {Kind::Ref, obj_t};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_reregister(U32 src, Id obj_t, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = src;
        site.count = 1;
        site.binding.service = static_cast<U32>(runtime::LifetimeOp::ReRegisterForFinalize);
        site.binding.parameters = {{Kind::Ref, obj_t}};
        site.roots = roots;
        emit_site(std::move(site));
    }
};

struct Bound {
    types::InstantiationTable table;
    types::LayoutTable layouts;

    Id i32_t = 0;
    Id obj_t = 0;
    Id t_module = 0;
    Id t_harness = 0;
    Id t_base = 0;
    Id t_ovr_chain = 0;
    Id t_ovr_no_chain = 0;
    Id t_grand = 0;
    Id t_inherit = 0;

    Id f_base = 0;
    Id f_derived = 0;
    Id f_no_chain = 0;
    Id f_grand = 0;
    Id f_order = 0;
    Id f_resurrect = 0;
    Id f_saved = 0;

    Id m_base_fin = 0;
    Id m_ovr_chain_fin = 0;
    Id m_ovr_no_chain_fin = 0;
    Id m_grand_fin = 0;

    Bound(const types::BindingScope& scope, const OverrideAssembly& fa)
        : table(scope), layouts(table) {
        const auto mod = table.module_type(0);
        t_module = mod;
        i32_t = table.primitive(0x08);
        obj_t = table.core_type("Object");
        t_harness = table.bind_type_in(mod, fa.harness.def);
        t_base = table.bind_type_in(mod, fa.base_type.def);
        t_ovr_chain = table.bind_type_in(mod, fa.override_chain.def);
        t_ovr_no_chain = table.bind_type_in(mod, fa.override_no_chain.def);
        t_grand = table.bind_type_in(mod, fa.grand_override.def);
        t_inherit = table.bind_type_in(mod, fa.inherit_only.def);

        const auto harness_fields = table.static_fields(t_harness);
        auto find_field = [&](U32 tok) -> Id {
            for (const Id fid : harness_fields) {
                if (table.field(fid).definition.token == tok) {
                    return fid;
                }
            }
            CHECK(false, "missing harness static field");
            return 0;
        };
        f_base = find_field(fa.f_base_count);
        f_derived = find_field(fa.f_derived_count);
        f_no_chain = find_field(fa.f_no_chain_count);
        f_grand = find_field(fa.f_grand_count);
        f_order = find_field(fa.f_order_trace);
        f_resurrect = find_field(fa.f_resurrect_once);
        f_saved = find_field(fa.f_saved_obj);

        m_base_fin = table.declared_method(t_base, fa.base_type.finalizer);
        m_ovr_chain_fin = table.declared_method(t_ovr_chain, fa.override_chain.finalizer);
        m_ovr_no_chain_fin = table.declared_method(t_ovr_no_chain, fa.override_no_chain.finalizer);
        m_grand_fin = table.declared_method(t_grand, fa.grand_override.finalizer);

        (void)table.relations(0);
        for (const Id t : {t_module, t_harness, t_base, t_ovr_chain, t_ovr_no_chain, t_grand, t_inherit}) {
            (void)table.initializer(t);
        }
    }

    prepare::CallPlan base_plan(Id entry_method) const {
        prepare::CallPlan plan{};
        plan.entry = entry_method;
        plan.instances = &table;
        const Id mod = t_module;
        plan.types.push_back({mod, 0, 0, false, false});
        plan.types.push_back({t_harness, mod, 0, true, false});
        plan.types.push_back({t_base, mod, 0, true, false});
        plan.types.push_back({t_ovr_chain, mod, 0, true, false});
        plan.types.push_back({t_ovr_no_chain, mod, 0, true, false});
        plan.types.push_back({t_grand, mod, 0, true, false});
        plan.types.push_back({t_inherit, mod, 0, true, false});
        for (const Id f : {f_base, f_derived, f_no_chain, f_grand, f_order, f_resurrect}) {
            plan.fields.push_back({f, t_harness, false, false, false});
        }
        plan.fields.push_back({f_saved, t_harness, true, false, false});
        return plan;
    }

    prepare::PlannedMethod build_base_fin(const OverrideAssembly& fa) const {
        SiteBuilder sb(m_base_fin, t_base, fa.base_type.finalizer, 1, 0, 3);
        const std::vector<ir::Root> roots = {{0, {Kind::Ref, t_base}}};
        sb.emit_inc_static(1, 2, f_base, i32_t, roots);
        sb.emit_append_trace(1, 2, f_order, 1u, i32_t, roots);
        sb.emit(Op::RetVoid);
        return std::move(sb.method);
    }

    prepare::PlannedMethod build_ovr_chain_fin(const OverrideAssembly& fa, bool allow_resurrect) const {
        SiteBuilder sb(m_ovr_chain_fin, t_ovr_chain, fa.override_chain.finalizer, 1, 0, 4);
        const std::vector<ir::Root> roots = {{0, {Kind::Ref, t_ovr_chain}}};
        sb.emit_inc_static(1, 2, f_derived, i32_t, roots);
        sb.emit_append_trace(1, 2, f_order, 2u, i32_t, roots);
        if (allow_resurrect) {
            // If ResurrectOnce == 1: set ResurrectOnce = 0, SavedObj = this, ReRegisterForFinalize(this).
            sb.emit_load_static_i32(1, f_resurrect, i32_t, roots);
            const U32 br_skip = sb.emit(Op::Brfalse, 1, 0, 0);
            sb.emit(Op::ConstI32, 2, 0);
            sb.emit_store_static_i32(2, f_resurrect, i32_t, roots);
            sb.emit_store_static_obj(0, f_saved, obj_t, roots);
            sb.emit_reregister(0, obj_t, roots);
            const U32 after = static_cast<U32>(sb.method.checked.instructions.size());
            sb.method.checked.instructions[br_skip].z = after;
        }
        // Standard C# ~OverrideChaining() chains base.Finalize() via direct non-virtual call.
        sb.emit_direct_call_void(0, m_base_fin, t_base, roots);
        sb.emit(Op::RetVoid);
        return std::move(sb.method);
    }

    prepare::PlannedMethod build_ovr_no_chain_fin(const OverrideAssembly& fa) const {
        SiteBuilder sb(m_ovr_no_chain_fin, t_ovr_no_chain, fa.override_no_chain.finalizer, 1, 0, 3);
        const std::vector<ir::Root> roots = {{0, {Kind::Ref, t_ovr_no_chain}}};
        sb.emit_inc_static(1, 2, f_no_chain, i32_t, roots);
        sb.emit_append_trace(1, 2, f_order, 4u, i32_t, roots);
        sb.emit(Op::RetVoid);
        return std::move(sb.method);
    }

    prepare::PlannedMethod build_grand_fin(const OverrideAssembly& fa) const {
        SiteBuilder sb(m_grand_fin, t_grand, fa.grand_override.finalizer, 1, 0, 3);
        const std::vector<ir::Root> roots = {{0, {Kind::Ref, t_grand}}};
        sb.emit_inc_static(1, 2, f_grand, i32_t, roots);
        sb.emit_append_trace(1, 2, f_order, 3u, i32_t, roots);
        sb.emit_direct_call_void(0, m_ovr_chain_fin, t_ovr_chain, roots);
        sb.emit(Op::RetVoid);
        return std::move(sb.method);
    }
};

void test_default_public_host_refusal(const types::BindingScope& scope) {
    // ADR-0032 stays strictly Proposed: public C ABI must refuse allocating
    // OverrideChaining before execution with zero steps and zero effects.
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK &&
          base && base->size >= sizeof(NCR_ApiR3), "R3 query failed");
    const auto& r3 = *reinterpret_cast<const NCR_ApiR3*>(base);
    const auto& r1 = r3.base;

    NCR_Handle ctx = 0, user_img = 0, core_img = 0, rt_img = 0, method = 0;
    CHECK(base->create(&ctx) == NCR_OK, "create");
    const auto u = scope.image(0).file();
    const auto c = scope.image(1).file();
    const auto r = scope.image(2).file();
    CHECK(r1.load(ctx, {u.data, u.size}, &user_img) == NCR_OK, "load user");
    CHECK(r3.load_framework(ctx, {c.data, c.size}, &core_img) == NCR_OK, "load core");
    CHECK(r3.load_framework(ctx, {r.data, r.size}, &rt_img) == NCR_OK, "load runtime");
    CHECK(r1.seal(ctx) == NCR_OK, "seal");
    CHECK(r1.resolve(ctx, user_img, ctext("Nova.OverrideTests.Harness"),
                     ctext("AllocOverride"), ctext("i32(i32)"), &method) == NCR_OK, "resolve");

    I32 arg = 7, out = -999;
    CHECK(r1.invoke_i32(ctx, method, &arg, 1, &out) == NCR_UNSUPPORTED && out == -999,
          "default public host did not refuse finalizable allocation");
    NCR_FailureInfo info{};
    U32 needed = 0;
    CHECK(r1.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
          info.status == NCR_UNSUPPORTED && info.stage == NCR_STAGE_PREPARE &&
          info.steps == 0 && info.effects == 0,
          "public host refusal did not fail cleanly at prepare with 0 steps/effects");
    CHECK(base->close(ctx) == NCR_OK, "close");
}

void test_override_hierarchy_and_lifecycle(const types::BindingScope& scope,
                                           const OverrideAssembly& fa) {
    Bound fx(scope, fa);
    vm::ManagedHeap heap(fx.table, fx.layouts);
    vm::StaticState statics;
    ManagedServices services{fx.table, fx.layouts, heap, true};

    // 1. Metadata finalizer slot resolution across inheritance + override hierarchy.
    CHECK(heap.finalizer_method(fx.t_base) == fx.m_base_fin, "Base finalizer slot");
    CHECK(heap.finalizer_method(fx.t_ovr_chain) == fx.m_ovr_chain_fin, "OverrideChaining slot");
    CHECK(heap.finalizer_method(fx.t_ovr_no_chain) == fx.m_ovr_no_chain_fin, "OverrideNoChain slot");
    CHECK(heap.finalizer_method(fx.t_grand) == fx.m_grand_fin, "GrandOverride slot");
    CHECK(heap.finalizer_method(fx.t_inherit) == fx.m_ovr_chain_fin, "InheritOnly slot");

    FinalizerExecutor executor(services, statics, {801, 16, 100000});

    // Register all four override shapes.
    {
        auto p = fx.base_plan(fx.m_ovr_chain_fin);
        p.methods.push_back(fx.build_ovr_chain_fin(fa, true));
        p.methods.push_back(fx.build_base_fin(fa));
        executor.register_finalizer(fx.t_ovr_chain, runtime::compile_finalizer(p, statics));
        executor.register_finalizer(fx.t_inherit, runtime::compile_finalizer(p, statics));
    }
    {
        auto p = fx.base_plan(fx.m_ovr_no_chain_fin);
        p.methods.push_back(fx.build_ovr_no_chain_fin(fa));
        executor.register_finalizer(fx.t_ovr_no_chain, runtime::compile_finalizer(p, statics));
    }
    {
        auto p = fx.base_plan(fx.m_grand_fin);
        p.methods.push_back(fx.build_grand_fin(fa));
        p.methods.push_back(fx.build_ovr_chain_fin(fa, false));
        p.methods.push_back(fx.build_base_fin(fa));
        executor.register_finalizer(fx.t_grand, runtime::compile_finalizer(p, statics));
    }

    auto reset_counters = [&] {
        (void)statics.begin(fx.t_harness, vm::StaticTrigger::Field);
        for (const Id f : {fx.f_base, fx.f_derived, fx.f_no_chain, fx.f_grand, fx.f_order, fx.f_resurrect}) {
            statics.store(fx.t_harness, f, 0);
        }
        statics.store_reference(fx.t_harness, fx.f_saved, {});
    };

    // 2. OverrideChaining: runs Derived (2) -> chains Base (1) => OrderTrace == 21.
    reset_counters();
    {
        const auto obj = executor.allocate_finalizable(fx.t_ovr_chain);
        CHECK(heap.heap().finalizer_method(obj) == fx.m_ovr_chain_fin, "allocated OverrideChaining slot");
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        CHECK(statics.load(fx.t_harness, fx.f_derived) == 1 &&
              statics.load(fx.t_harness, fx.f_base) == 1 &&
              statics.load(fx.t_harness, fx.f_order) == 21,
              "OverrideChaining did not execute derived->base chain exactly once");
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "OverrideChaining leaked");
    }

    // 3. OverrideNoChain: runs ONLY OverrideNoChain (4), BaseCount MUST remain 0!
    //    Proves runtime dispatches only the most-derived override, never double-running Base::Finalize.
    reset_counters();
    {
        const auto obj = executor.allocate_finalizable(fx.t_ovr_no_chain);
        CHECK(heap.heap().finalizer_method(obj) == fx.m_ovr_no_chain_fin, "allocated OverrideNoChain slot");
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        CHECK(statics.load(fx.t_harness, fx.f_no_chain) == 1 &&
              statics.load(fx.t_harness, fx.f_base) == 0 &&
              statics.load(fx.t_harness, fx.f_order) == 4,
              "OverrideNoChain unexpectedly ran Base::Finalize or miscounted");
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "OverrideNoChain leaked");
    }

    // 4. GrandOverride (3-level chain): Grand (3) -> Derived (2) -> Base (1) => OrderTrace == 321.
    reset_counters();
    {
        const auto obj = executor.allocate_finalizable(fx.t_grand);
        CHECK(heap.heap().finalizer_method(obj) == fx.m_grand_fin, "allocated GrandOverride slot");
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        CHECK(statics.load(fx.t_harness, fx.f_grand) == 1 &&
              statics.load(fx.t_harness, fx.f_derived) == 1 &&
              statics.load(fx.t_harness, fx.f_base) == 1 &&
              statics.load(fx.t_harness, fx.f_order) == 321,
              "GrandOverride 3-level chain mismatch");
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "GrandOverride leaked");
    }

    // 5. InheritOnly: inherits OverrideChaining::Finalize -> OrderTrace == 21.
    reset_counters();
    {
        const auto obj = executor.allocate_finalizable(fx.t_inherit);
        CHECK(heap.heap().finalizer_method(obj) == fx.m_ovr_chain_fin, "InheritOnly slot");
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        CHECK(statics.load(fx.t_harness, fx.f_derived) == 1 &&
              statics.load(fx.t_harness, fx.f_base) == 1 &&
              statics.load(fx.t_harness, fx.f_order) == 21,
              "InheritOnly finalizer execution mismatch");
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "InheritOnly leaked");
    }

    // 6. Suppress + MemberwiseClone independence + Resurrection + ReRegisterForFinalize on OverrideChaining.
    reset_counters();
    {
        const auto orig = executor.allocate_finalizable(fx.t_ovr_chain);
        executor.suppress_finalize(orig);
        const auto clone = executor.clone_finalizable(orig);
        CHECK(clone != orig && heap.heap().finalizer_method(clone) == fx.m_ovr_chain_fin,
              "clone of suppressed OverrideChaining lost finalizer");
        // Enable one resurrection + re-registration inside OverrideChaining::Finalize.
        statics.store(fx.t_harness, fx.f_resurrect, 1);

        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        CHECK(!heap.heap().alive(orig) &&
              statics.load(fx.t_harness, fx.f_derived) == 1 &&
              statics.load(fx.t_harness, fx.f_base) == 1 &&
              statics.load(fx.t_harness, fx.f_order) == 21 &&
              statics.load_reference(fx.t_harness, fx.f_saved) == clone,
              "suppressed original ran or clone resurrection/reregister failed");

        // Drop resurrected clone -> second collection runs OverrideChaining->Base again!
        statics.store_reference(fx.t_harness, fx.f_saved, {});
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        CHECK(statics.load(fx.t_harness, fx.f_derived) == 2 &&
              statics.load(fx.t_harness, fx.f_base) == 2 &&
              statics.load(fx.t_harness, fx.f_order) == 2121,
              "re-registered resurrected OverrideChaining did not run second time");
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "resurrected clone leaked");
    }

    executor.close();
}

void reject_event(void*, U64) {
    CHECK(false, "revoked callback should not dispatch");
}

void test_external_access_drain_with_finalizer_shutdown(const types::BindingScope& scope,
                                                        const OverrideAssembly& fa) {
    // TEST-080.3: Couple ExecutionGate + CallbackRegistry external-access drain
    // confirmation with FinalizerExecutor in-flight shutdown draining and
    // cancellation of uncollected finalizable registrations.
    Bound fx(scope, fa);
    vm::ManagedHeap heap(fx.table, fx.layouts);
    vm::StaticState statics;
    ManagedServices services{fx.table, fx.layouts, heap, true};
    FinalizerExecutor executor(services, statics, {802, 16, 100000});

    {
        auto p = fx.base_plan(fx.m_ovr_chain_fin);
        p.methods.push_back(fx.build_ovr_chain_fin(fa, false));
        p.methods.push_back(fx.build_base_fin(fa));
        executor.register_finalizer(fx.t_ovr_chain, runtime::compile_finalizer(p, statics));
    }

    // Part A: External access holds the sole root to a finalizable OverrideChaining object.
    // While external access is not yet confirmed retired, GC must preserve ext_obj
    // (NOT queue or run its finalizer) and ExecutionGate must refuse closing.
    const auto ext_obj = executor.allocate_finalizable(fx.t_ovr_chain);
    gc::ObjectRef published = ext_obj;
    ExecutionGate ext_gate(902, 1);
    CallbackRegistry ext_reg(902, 1);
    Lease ext_lease{};
    CHECK(ext_gate.try_reserve({&published, 1}, ext_lease), "reserve external root lease");
    const auto token = ext_reg.reserve({ext_lease.serial, 1, CallbackOwnership::Borrowed, true,
                                        reject_event, nullptr});
    CHECK(ext_reg.finish_registration(token, true), "finish external registration");

    ext_reg.request_close();
    ext_gate.request_close();
    const auto revoke = ext_reg.claim_work();
    CHECK(revoke && revoke->action == CallbackAction::Revoke, "claim external revoke");

    struct ScanState {
        ExecutionGate& gate;
        vm::ManagedHeap& heap;
        vm::StaticState& statics;
        std::promise<void> started;
        std::promise<void> release;
    } scan{ext_gate, heap, statics, {}, {}};

    std::thread pause_thread([&] {
        CHECK(ext_gate.pause_for(10s, [](const RootBatch* batches, std::size_t count, void* data) {
            auto& s = *static_cast<ScanState*>(data);
            CHECK(count == 1 && batches[0].count == 1, "missing external published root batch");
            s.started.set_value();
            CHECK(s.release.get_future().wait_for(10s) == std::future_status::ready, "scan resume timeout");
            ExecutionGate::Access access(s.gate);
            CHECK(static_cast<bool>(access), "gate scan access");
            const auto stats = s.heap.heap().collect(static_cast<const gc::ObjectRef*>(batches[0].data),
                                                     batches[0].count);
            CHECK(stats.roots == 1 && stats.objects_marked == 1 && stats.objects_freed == 0,
                  "external root scan did not preserve ext_obj");
        }, &scan), "external pause_for failed");
    });

    CHECK(scan.started.get_future().wait_for(10s) == std::future_status::ready, "scan start timeout");
    CHECK(!ext_reg.dispatch(token, 1), "dispatched revoked external callback");
    CHECK(ext_reg.confirm_revoked(token), "confirm external revoke");
    const auto retire = ext_reg.claim_work();
    CHECK(retire && retire->action == CallbackAction::RetireRoot && retire->root_id == ext_lease.serial,
          "claim external RetireRoot");
    // Cannot retire external root or finish closing while scan holds the gate!
    CHECK(!ext_gate.try_resume(ext_lease, ReturnMode::Cleanup), "retired external root during pause");
    CHECK(!ext_gate.try_finish_close(), "closed gate before external drain");
    scan.release.set_value();
    pause_thread.join();

    // ext_obj survived and was NOT queued for finalization while external access lived.
    CHECK(heap.heap().alive(ext_obj) && heap.heap().pending_finalizers() == 0,
          "externally rooted object was prematurely finalized");

    // Complete external-access drain confirmation.
    CHECK(ext_gate.try_resume(ext_lease, ReturnMode::Cleanup), "resume cleanup after pause");
    published = {};
    CHECK(ext_reg.confirm_retired(token) && ext_reg.progress().drained(), "external registry drained");
    CHECK(!ext_gate.try_finish_close(), "closed before leave");
    ext_gate.leave(ext_lease);
    CHECK(ext_gate.try_finish_close(), "external gate did not confirm drain completion");

    // Part B: Now ext_obj is unrooted; collect it (queued -> in-flight on worker) while
    // also holding an uncollected object in static root; trigger concurrent request_close()
    // while ext_obj's finalizer is in flight. In-flight finalizer must drain cleanly,
    // uncollected registration must be canceled without executing.
    const auto uncollected = executor.allocate_finalizable(fx.t_ovr_chain);
    (void)statics.begin(fx.t_harness, vm::StaticTrigger::Field);
    statics.store_reference(fx.t_harness, fx.f_saved, uncollected);
    (void)executor.collect_idle();
    CHECK(heap.heap().pending_finalizers() == 1, "expected ext_obj queued and uncollected live");

    struct InFlightHook {
        std::promise<void> entered;
        std::promise<void> release;
        bool seen = false;
    } hook;

    executor.observe_work([](void* state, const gc::FinalizerWork&) {
        auto& h = *static_cast<InFlightHook*>(state);
        if (!h.seen) {
            h.seen = true;
            h.entered.set_value();
            CHECK(h.release.get_future().wait_for(10s) == std::future_status::ready,
                  "in-flight finalizer release timeout");
        }
    }, &hook);

    std::thread closer([&] {
        CHECK(hook.entered.get_future().wait_for(10s) == std::future_status::ready,
              "finalizer never reached worker");
        executor.request_close();
        hook.release.set_value();
    });

    bool closed_during_wait = false;
    try {
        (void)executor.wait_idle(50000);
    } catch (const Failure& failure) {
        closed_during_wait = (failure.code == Error::CallbackFailed);
    }
    closer.join();
    CHECK(closed_during_wait, "wait_idle did not report Error::CallbackFailed on concurrent request_close");
    CHECK(statics.load(fx.t_harness, fx.f_derived) == 1 &&
          statics.load(fx.t_harness, fx.f_base) == 1 &&
          statics.load(fx.t_harness, fx.f_order) == 21,
          "in-flight OverrideChaining finalizer did not drain cleanly");
    executor.close();

    const auto rep = executor.report();
    CHECK(rep.closed && rep.joined && !rep.fault.has_value(),
          "executor did not close/join cleanly after in-flight drain");
    CHECK(rep.canceled_registered >= 1,
          "uncollected finalizable registration was not canceled on shutdown");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2, "usage: finalizer_override_test <framework-dir>");
        const std::filesystem::path fx(argv[1]);
        const loader::FrameworkInput core(view(read_file(fx / "System.Private.CoreLib.dll")),
                                          "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput rt(view(read_file(fx / "System.Runtime.dll")),
                                        "win-x64", loader::FrameworkRole::Runtime);
        const OverrideAssembly fixture(rt);
        const metadata::CliImage user(fixture.bytes());
        const types::BindingScope scope({&user, &core.image(), &rt.image()}, {&core, &rt});

        test_default_public_host_refusal(scope);
        test_override_hierarchy_and_lifecycle(scope, fixture);
        test_external_access_drain_with_finalizer_shutdown(scope, fixture);

        std::puts("Finalizer override (chaining/no-chain/3-level/inherit/clone/resurrect) and external-access drain OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure code=%d image=%u token=%08X IL=%u: %s\n",
                     static_cast<int>(failure.code), failure.image_index, failure.token,
                     failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
