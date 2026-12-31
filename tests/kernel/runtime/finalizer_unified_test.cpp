#include "gc/precise_heap.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/cooperative_driver.h"
#include "threading/execution_gate.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace novaclr;
using namespace std::chrono_literals;
using loader::FrameworkInput;
using loader::FrameworkRole;
using metadata::CliImage;
using prepare::LifetimePlanOptions;
using runtime::CallProgram;
using runtime::CallStatus;
using runtime::CooperativeDriver;
using runtime::Delivery;
using runtime::FinalizerExecutor;
using runtime::FinalizerLimits;
using runtime::ManagedServices;
using threading::CompletionAction;
using threading::CompletionQueue;
using threading::CompletionReport;
using threading::ExecutionGate;
using threading::Lease;
using threading::PumpResult;
using threading::ReturnMode;
using threading::RootBatch;
using types::BindingScope;
using types::InstantiationTable;
using types::LayoutTable;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;

void check_impl(bool ok, const char* msg, int line) {
    if (!ok) {
        std::fprintf(stderr, "finalizer_unified_test failure at line %d: %s\n", line, msg);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check_impl((cond), (msg), __LINE__)

template<class Action>
Failure expect_fail(Error expected, Action&& action, const char* msg, int line) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return failure;
        }
        std::fprintf(stderr, "finalizer_unified_test line %d (%s): expected error %u got %u (%s)\n",
                     line, msg, static_cast<unsigned>(expected),
                     static_cast<unsigned>(failure.code), failure.reason);
        std::exit(1);
    }
    std::fprintf(stderr, "finalizer_unified_test line %d (%s): expected error %u but succeeded\n",
                 line, msg, static_cast<unsigned>(expected));
    std::exit(1);
}

#define EXPECT_FAIL(code, action, msg) expect_fail((code), (action), (msg), __LINE__)

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    CHECK(size > 0 && size <= UINT32_MAX, "invalid input file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    CHECK(input.good(), "incomplete file read");
    return data;
}

Bytes bytes_view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

// ---------------------------------------------------------------------------
// Minimal self-contained ECMA-335 PE32+ builder referencing authenticated
// .NET 10.0.14 System.Private.CoreLib for Phase C1 unified driver testing.
// ---------------------------------------------------------------------------
void put_u16(std::vector<U8>& out, U16 v) {
    out.push_back(static_cast<U8>(v & 0xffu));
    out.push_back(static_cast<U8>((v >> 8) & 0xffu));
}

void put_u32(std::vector<U8>& out, U32 v) {
    for (U32 i = 0; i < 4; ++i) out.push_back(static_cast<U8>((v >> (8 * i)) & 0xffu));
}

void put_u64(std::vector<U8>& out, U64 v) {
    for (U32 i = 0; i < 8; ++i) out.push_back(static_cast<U8>((v >> (8 * i)) & 0xffu));
}

void put_compressed(std::vector<U8>& out, U32 v) {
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

U16 tdor_typedef(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 2) | 0u); }
U16 tdor_typeref(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 2) | 1u); }
U16 mrp_typeref(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 1u); }

struct Il {
    std::vector<U8> b;
    void op(U8 code) { b.push_back(code); }
    void tok(U8 code, U32 token) { op(code); put_u32(b, token); }
    void u8(U8 code, U8 v) { op(code); b.push_back(v); }
    void i32(std::int32_t v) {
        if (v >= 0 && v <= 8) {
            op(static_cast<U8>(0x16 + v));
        } else if (v == -1) {
            op(0x15u);
        } else if (v >= -128 && v <= 127) {
            op(0x1fu);
            b.push_back(static_cast<U8>(static_cast<std::int8_t>(v)));
        } else {
            op(0x20u);
            put_u32(b, static_cast<U32>(v));
        }
    }
    U32 here() const { return static_cast<U32>(b.size()); }
    void br_back_s(U8 code, U32 target) {
        op(code);
        const std::int32_t diff =
            static_cast<std::int32_t>(target) - static_cast<std::int32_t>(b.size() + 1);
        CHECK(diff >= -128 && diff <= 127, "short back-branch overflow");
        b.push_back(static_cast<U8>(static_cast<std::int8_t>(diff)));
    }
    void ldarg0() { op(0x02u); }
    void ldloc(U8 i) { if (i < 4) op(static_cast<U8>(0x06u + i)); else u8(0x11u, i); }
    void stloc(U8 i) { if (i < 4) op(static_cast<U8>(0x0au + i)); else u8(0x13u, i); }
    void ldnull() { op(0x14u); }
    void dup() { op(0x25u); }
    void pop() { op(0x26u); }
    void ret() { op(0x2au); }
    void add() { op(0x58u); }
    void mul() { op(0x5au); }
    void call(U32 t) { tok(0x28u, t); }
    void callvirt(U32 t) { tok(0x6fu, t); }
    void newobj(U32 t) { tok(0x73u, t); }
    void throw_op() { op(0x7au); }
    void ldfld(U32 t) { tok(0x7bu, t); }
    void stfld(U32 t) { tok(0x7du, t); }
    void ldsfld(U32 t) { tok(0x7eu, t); }
    void stsfld(U32 t) { tok(0x80u, t); }
};

struct SyntheticPe {
    std::vector<U8> strings{0};
    std::vector<U8> blobs{0};
    std::vector<U8> code;

    struct TypeRefRow { U16 scope, name, ns; };
    struct TypeDefRow { U32 flags; U16 name, ns, extends, fl, ml; };
    struct FieldRow { U16 flags, name, sig; };
    struct MethodRow { U32 rva; U16 impl, flags, name, sig, param; };
    struct MemberRefRow { U16 parent, name, sig; };
    struct StandAloneSigRow { U16 sig; };

    std::vector<TypeRefRow> type_refs;
    std::vector<TypeDefRow> type_defs;
    std::vector<FieldRow> fields;
    std::vector<MethodRow> methods;
    std::vector<MemberRefRow> member_refs;
    std::vector<StandAloneSigRow> stand_alone_sigs;

    static constexpr U32 kTextRva = 0x2000u;
    static constexpr U32 kCodeBaseOff = 0x80u;

    U16 str(std::string_view s) {
        if (s.empty()) return 0;
        const auto pos = static_cast<U16>(strings.size());
        strings.insert(strings.end(), s.begin(), s.end());
        strings.push_back(0);
        return pos;
    }

    U16 blob(const std::vector<U8>& data) {
        const auto pos = static_cast<U16>(blobs.size());
        put_compressed(blobs, static_cast<U32>(data.size()));
        blobs.insert(blobs.end(), data.begin(), data.end());
        return pos;
    }

    U32 add_typeref(std::string_view ns, std::string_view name) {
        type_refs.push_back({6u, str(name), str(ns)});
        return 0x01000000u | static_cast<U32>(type_refs.size());
    }

    U32 add_memberref(U32 parent_tok, std::string_view name, const std::vector<U8>& sig) {
        member_refs.push_back({mrp_typeref(parent_tok), str(name), blob(sig)});
        return 0x0a000000u | static_cast<U32>(member_refs.size());
    }

    U32 add_locals(const std::vector<U8>& sig) {
        stand_alone_sigs.push_back({blob(sig)});
        return 0x11000000u | static_cast<U32>(stand_alone_sigs.size());
    }

    U32 begin_type(U32 flags, std::string_view ns, std::string_view name, U16 extends_tdor) {
        type_defs.push_back({flags, str(name), str(ns), extends_tdor,
                             static_cast<U16>(fields.size() + 1),
                             static_cast<U16>(methods.size() + 1)});
        return 0x02000000u | static_cast<U32>(type_defs.size());
    }

    U32 add_field(U16 flags, std::string_view name, const std::vector<U8>& sig) {
        fields.push_back({flags, str(name), blob(sig)});
        return 0x04000000u | static_cast<U32>(fields.size());
    }

    U32 add_method(U16 flags, std::string_view name, const std::vector<U8>& sig) {
        methods.push_back({0, 0, flags, str(name), blob(sig), 1});
        return 0x06000000u | static_cast<U32>(methods.size());
    }

    void set_body(U32 method_tok, const Il& il, U32 locals_tok = 0, U16 maxstack = 8) {
        while (code.size() % 4u != 0u) code.push_back(0);
        const U32 rva = kTextRva + kCodeBaseOff + static_cast<U32>(code.size());
        if (locals_tok == 0 && il.b.size() < 64u && maxstack <= 8u) {
            code.push_back(static_cast<U8>((il.b.size() << 2) | 2u));
            code.insert(code.end(), il.b.begin(), il.b.end());
        } else {
            U16 flags = 0x3003u;
            if (locals_tok != 0) flags |= 0x0010u;
            put_u16(code, flags);
            put_u16(code, maxstack);
            put_u32(code, static_cast<U32>(il.b.size()));
            put_u32(code, locals_tok);
            code.insert(code.end(), il.b.begin(), il.b.end());
        }
        methods[(method_tok & 0x00ffffffu) - 1u].rva = rva;
    }

    std::vector<U8> finalize() {
        const U16 s_mod = str("UnifiedFinalizer.dll");
        const U16 s_asm = str("UnifiedFinalizer");
        const U16 s_core = str("System.Private.CoreLib");
        const U16 b_pkt = blob({0x7c, 0xec, 0x85, 0xd7, 0xbe, 0xa7, 0x79, 0x8e});

        std::vector<U8> md;
        auto patch32 = [&](U32 pos, U32 v) {
            for (U32 i = 0; i < 4; ++i) md[pos + i] = static_cast<U8>((v >> (8 * i)) & 0xffu);
        };
        auto align4 = [&] { while (md.size() % 4u != 0u) md.push_back(0); };

        md.resize(28, 0);
        patch32(0, 0x424a5342u);
        md[4] = 1;
        md[6] = 1;
        patch32(12, 8);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        md[26] = 5;

        auto add_hdr = [&](const char* name) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_hdr("#~");
        const U32 h_str = add_hdr("#Strings");
        const U32 h_blb = add_hdr("#Blob");
        const U32 h_gid = add_hdr("#GUID");
        const U32 h_us = add_hdr("#US");
        auto close = [&](U32 hdr, U32 start) {
            align4();
            patch32(hdr, start);
            patch32(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        const U32 til_start = static_cast<U32>(md.size());
        put_u32(md, 0);
        put_u32(md, 0x01000002u);
        constexpr U64 valid = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                              (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                              (U64{1} << 17) | (U64{1} << 32) | (U64{1} << 35);
        put_u64(md, valid);
        put_u64(md, 0);
        put_u32(md, 1);
        put_u32(md, static_cast<U32>(type_refs.size()));
        put_u32(md, static_cast<U32>(type_defs.size()));
        put_u32(md, static_cast<U32>(fields.size()));
        put_u32(md, static_cast<U32>(methods.size()));
        put_u32(md, static_cast<U32>(member_refs.size()));
        put_u32(md, static_cast<U32>(stand_alone_sigs.size()));
        put_u32(md, 1);
        put_u32(md, 1);

        put_u16(md, 0); put_u16(md, s_mod); put_u16(md, 1); put_u16(md, 0); put_u16(md, 0);
        for (const auto& r : type_refs) { put_u16(md, r.scope); put_u16(md, r.name); put_u16(md, r.ns); }
        for (const auto& t : type_defs) {
            put_u32(md, t.flags); put_u16(md, t.name); put_u16(md, t.ns);
            put_u16(md, t.extends); put_u16(md, t.fl); put_u16(md, t.ml);
        }
        for (const auto& f : fields) { put_u16(md, f.flags); put_u16(md, f.name); put_u16(md, f.sig); }
        for (const auto& m : methods) {
            put_u32(md, m.rva); put_u16(md, m.impl); put_u16(md, m.flags);
            put_u16(md, m.name); put_u16(md, m.sig); put_u16(md, m.param);
        }
        for (const auto& m : member_refs) { put_u16(md, m.parent); put_u16(md, m.name); put_u16(md, m.sig); }
        for (const auto& s : stand_alone_sigs) { put_u16(md, s.sig); }
        put_u32(md, 0x8004u);
        put_u16(md, 1); put_u16(md, 0); put_u16(md, 0); put_u16(md, 0);
        put_u32(md, 0); put_u16(md, 0); put_u16(md, s_asm); put_u16(md, 0);
        put_u16(md, 10); put_u16(md, 0); put_u16(md, 0); put_u16(md, 0);
        put_u32(md, 0); put_u16(md, b_pkt); put_u16(md, s_core); put_u16(md, 0); put_u16(md, 0);
        close(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close(h_blb, blb_start);

        const U32 gid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x50u + i));
        close(h_gid, gid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close(h_us, us_start);

        while (code.size() % 16u != 0u) code.push_back(0);
        const U32 md_off = kCodeBaseOff + static_cast<U32>(code.size());
        const U32 md_rva = kTextRva + md_off;
        const U32 text_vsize = md_off + static_cast<U32>(md.size());
        const U32 text_raw = (text_vsize + 0x1ffu) & ~0x1ffu;
        const U32 image_size = kTextRva + ((text_vsize + 0x1fffu) & ~0x1fffu);

        std::vector<U8> pe(0x200u + text_raw, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>((val >> (8 * i)) & 0xffu);
        };
        w(0, 0x5a4du, 2);
        w(60, 0x80u, 4);
        w(0x80, 0x00004550u, 4);
        w(0x84, 0x014cu, 2);
        w(0x86, 1u, 2);
        w(0x94, 0xe0u, 2);
        w(0x96, 0x2022u, 2);
        w(0x98, 0x010bu, 2);
        w(0x9a, 0x30u, 1);
        w(0x9c, text_raw, 4);
        w(0xac, kTextRva, 4);
        w(0xb4, 0x10000000u, 4);
        w(0xb8, 0x2000u, 4);
        w(0xbc, 0x0200u, 4);
        w(0xc0, 4u, 2);
        w(0xc8, 4u, 2);
        w(0xd0, image_size, 4);
        w(0xd4, 0x200u, 4);
        w(0xdc, 3u, 2);
        w(0xde, 0x8540u, 2);
        w(0xe0, 0x100000u, 4);
        w(0xe4, 0x1000u, 4);
        w(0xe8, 0x100000u, 4);
        w(0xec, 0x1000u, 4);
        w(0xf4, 16u, 4);
        w(0x168, kTextRva, 4);
        w(0x16c, 0x48u, 4);
        std::memcpy(pe.data() + 0x178, ".text\0\0\0", 8);
        w(0x180, text_vsize, 4);
        w(0x184, kTextRva, 4);
        w(0x188, text_raw, 4);
        w(0x18c, 0x200u, 4);
        w(0x19c, 0x60000020u, 4);
        w(0x200, 0x48u, 4);
        w(0x204, 2u, 2);
        w(0x206, 5u, 2);
        w(0x208, md_rva, 4);
        w(0x20c, static_cast<U32>(md.size()), 4);
        w(0x210, 1u, 4);
        std::memcpy(pe.data() + 0x200u + kCodeBaseOff, code.data(), code.size());
        std::memcpy(pe.data() + 0x200u + md_off, md.data(), md.size());
        return pe;
    }
};

std::vector<U8> sig_class(U16 tdor) {
    std::vector<U8> s{0x12u};
    put_compressed(s, tdor);
    return s;
}

struct UnifiedFixture {
    std::vector<U8> pe;
    U32 t_tracked = 0;
    U32 m_tracked_ctor = 0;
    U32 m_tracked_fin = 0;
    U32 t_sub_tracked = 0;
    U32 m_sub_ctor = 0;
    U32 t_slow = 0;
    U32 m_slow_ctor = 0;
    U32 m_slow_fin = 0;
    U32 t_faulty = 0;
    U32 m_faulty_ctor = 0;
    U32 m_faulty_fin = 0;
    U32 t_looping = 0;
    U32 m_looping_ctor = 0;
    U32 m_looping_fin = 0;
    U32 t_runner_base = 0;
    U32 t_runner_a = 0;
    U32 t_runner_b = 0;
    U32 t_virtual_fin = 0;
    U32 m_virtual_fin = 0;
    U32 m_run_sync = 0;
    U32 m_run_sub = 0;
    U32 m_run_slow = 0;
    U32 m_run_faulty = 0;
    U32 m_run_looping = 0;
    U32 m_run_alloc_no_wait = 0;
    U32 m_run_virtual_midcall = 0;
    U32 m_run_scalar = 0;
    U32 m_read_fin_count = 0;
    U32 m_read_fin_sum = 0;

    UnifiedFixture() {
        SyntheticPe b;
        const U32 tr_obj = b.add_typeref("System", "Object");
        const U32 tr_gc = b.add_typeref("System", "GC");
        const U32 tr_ex = b.add_typeref("System", "Exception");

        const U32 mr_obj_ctor = b.add_memberref(tr_obj, ".ctor", {0x20, 0x00, 0x01});
        const U32 mr_ex_ctor = b.add_memberref(tr_ex, ".ctor", {0x20, 0x00, 0x01});
        const U32 mr_gc_collect = b.add_memberref(tr_gc, "Collect", {0x00, 0x00, 0x01});
        const U32 mr_gc_wait = b.add_memberref(tr_gc, "WaitForPendingFinalizers", {0x00, 0x00, 0x01});

        const U16 obj_base = tdor_typeref(tr_obj);
        b.begin_type(0x00000000u, "", "<Module>", 0);

        constexpr U32 kPubClass = 0x00100001u;
        constexpr U16 kCtor = 0x1886u;
        constexpr U16 kFin = 0x00c4u;    // Family | Virtual | HideBySig
        constexpr U16 kVirt = 0x01c6u;   // Public | Virtual | NewSlot | HideBySig
        constexpr U16 kOver = 0x00c6u;   // Public | Virtual | HideBySig
        constexpr U16 kStat = 0x0096u;   // Public | Static | HideBySig

        // 1. Tracked
        t_tracked = b.begin_type(kPubClass, "Unified", "Tracked", obj_base);
        const U32 f_id = b.add_field(0x0006u, "Id", {0x06, 0x08});
        const U32 f_fin_count = b.add_field(0x0016u, "FinCount", {0x06, 0x08});
        const U32 f_fin_sum = b.add_field(0x0016u, "FinSum", {0x06, 0x08});
        m_tracked_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});
        m_tracked_fin = b.add_method(kFin, "Finalize", {0x20, 0x00, 0x01});

        // 2. SubTracked : Tracked (inherits Tracked::Finalize)
        t_sub_tracked = b.begin_type(kPubClass, "Unified", "SubTracked", tdor_typedef(t_tracked));
        m_sub_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});

        // 3. SlowFinalizer (40 managed safepoints inside Finalize)
        t_slow = b.begin_type(kPubClass, "Unified", "SlowFinalizer", obj_base);
        const U32 f_slow_count = b.add_field(0x0016u, "SlowCount", {0x06, 0x08});
        m_slow_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});
        m_slow_fin = b.add_method(kFin, "Finalize", {0x20, 0x00, 0x01});

        // 4. Faulty (throws unhandled System.Exception in Finalize)
        t_faulty = b.begin_type(kPubClass, "Unified", "Faulty", obj_base);
        m_faulty_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});
        m_faulty_fin = b.add_method(kFin, "Finalize", {0x20, 0x00, 0x01});

        // 5. Looping (reregisters self + GC.Collect in Finalize -> hits ticket cap)
        t_looping = b.begin_type(kPubClass, "Unified", "Looping", obj_base);
        m_looping_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});
        m_looping_fin = b.add_method(kFin, "Finalize", {0x20, 0x00, 0x01});

        // 6. RunnerBase / RunnerA / RunnerB + VirtualFinalizer
        t_runner_base = b.begin_type(kPubClass, "Unified", "RunnerBase", obj_base);
        const U32 m_rb_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});
        const U32 m_rb_run = b.add_method(kVirt, "Run", {0x20, 0x00, 0x08});

        t_runner_a = b.begin_type(kPubClass, "Unified", "RunnerA", tdor_typedef(t_runner_base));
        const U32 m_ra_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});
        const U32 m_ra_run = b.add_method(kOver, "Run", {0x20, 0x00, 0x08});

        t_runner_b = b.begin_type(kPubClass, "Unified", "RunnerB", tdor_typedef(t_runner_base));
        const U32 m_rb2_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});
        const U32 m_rb2_run = b.add_method(kOver, "Run", {0x20, 0x00, 0x08});

        t_virtual_fin = b.begin_type(kPubClass, "Unified", "VirtualFinalizer", obj_base);
        const auto runner_sig = sig_class(tdor_typedef(t_runner_base));
        std::vector<U8> f_target_sig{0x06};
        f_target_sig.insert(f_target_sig.end(), runner_sig.begin(), runner_sig.end());
        const U32 f_target = b.add_field(0x0006u, "Target", f_target_sig);
        const U32 f_vsum = b.add_field(0x0016u, "VSum", {0x06, 0x08});
        const U32 m_vf_ctor = b.add_method(kCtor, ".ctor", {0x20, 0x00, 0x01});
        m_virtual_fin = b.add_method(kFin, "Finalize", {0x20, 0x00, 0x01});

        // 7. Harness
        b.begin_type(kPubClass, "Unified", "Harness", obj_base);
        m_run_sync = b.add_method(kStat, "RunSyncAndWait", {0x00, 0x01, 0x08, 0x08});
        m_run_sub = b.add_method(kStat, "RunSubAlias", {0x00, 0x01, 0x08, 0x08});
        m_run_slow = b.add_method(kStat, "RunSlowWait", {0x00, 0x01, 0x08, 0x08});
        m_run_faulty = b.add_method(kStat, "RunFaulty", {0x00, 0x01, 0x08, 0x08});
        m_run_looping = b.add_method(kStat, "RunLooping", {0x00, 0x01, 0x08, 0x08});
        m_run_alloc_no_wait = b.add_method(kStat, "RunAllocNoWait", {0x00, 0x01, 0x08, 0x08});
        m_run_virtual_midcall = b.add_method(kStat, "RunVirtualMidCall", {0x00, 0x01, 0x08, 0x08});
        m_run_scalar = b.add_method(kStat, "RunScalarLoop", {0x00, 0x01, 0x08, 0x08});
        m_read_fin_count = b.add_method(kStat, "ReadFinCount", {0x00, 0x01, 0x08, 0x08});
        m_read_fin_sum = b.add_method(kStat, "ReadFinSum", {0x00, 0x01, 0x08, 0x08});

        // --- Method bodies ---
        auto simple_ctor = [&](U32 base_ctor) {
            Il il;
            il.ldarg0(); il.call(base_ctor); il.ret();
            return il;
        };
        b.set_body(m_tracked_ctor, simple_ctor(mr_obj_ctor));
        b.set_body(m_sub_ctor, simple_ctor(m_tracked_ctor));
        b.set_body(m_slow_ctor, simple_ctor(mr_obj_ctor));
        b.set_body(m_faulty_ctor, simple_ctor(mr_obj_ctor));
        b.set_body(m_looping_ctor, simple_ctor(mr_obj_ctor));
        b.set_body(m_rb_ctor, simple_ctor(mr_obj_ctor));
        b.set_body(m_ra_ctor, simple_ctor(m_rb_ctor));
        b.set_body(m_rb2_ctor, simple_ctor(m_rb_ctor));
        b.set_body(m_vf_ctor, simple_ctor(mr_obj_ctor));

        // Tracked::Finalize: FinCount += 1; FinSum += this.Id; GC.Collect();
        {
            Il il;
            il.ldsfld(f_fin_count); il.i32(1); il.add(); il.stsfld(f_fin_count);
            il.ldsfld(f_fin_sum); il.ldarg0(); il.ldfld(f_id); il.add(); il.stsfld(f_fin_sum);
            il.newobj(mr_obj_ctor); il.pop();
            il.call(mr_gc_collect);
            il.ret();
            b.set_body(m_tracked_fin, il);
        }

        // SlowFinalizer::Finalize: for (int i = 0; i < 40; ++i) { new object(); } SlowCount += 1;
        {
            const U32 loc = b.add_locals({0x07, 0x01, 0x08});
            Il il;
            il.i32(0); il.stloc(0);
            const U32 loop = il.here();
            il.newobj(mr_obj_ctor); il.pop();
            il.ldloc(0); il.i32(1); il.add(); il.dup(); il.stloc(0);
            il.i32(40); il.br_back_s(0x32u, loop);  // blt.s loop
            il.ldsfld(f_slow_count); il.i32(1); il.add(); il.stsfld(f_slow_count);
            il.ret();
            b.set_body(m_slow_fin, il, loc);
        }

        // Faulty::Finalize: throw new Exception();
        {
            Il il;
            il.newobj(mr_ex_ctor); il.throw_op();
            b.set_body(m_faulty_fin, il);
        }

        // Looping::Finalize: new Looping(); GC.Collect(); -> hits max_tickets_per_wait cap
        {
            Il il;
            il.newobj(m_looping_ctor); il.pop();
            il.call(mr_gc_collect);
            il.ret();
            b.set_body(m_looping_fin, il);
        }

        // Runner*::Run()
        {
            Il il; il.i32(1); il.ret(); b.set_body(m_rb_run, il);
        }
        {
            Il il; il.i32(10); il.ret(); b.set_body(m_ra_run, il);
        }
        {
            Il il; il.i32(20); il.ret(); b.set_body(m_rb2_run, il);
        }

        // VirtualFinalizer::Finalize: VSum += Target.Run();
        {
            Il il;
            il.ldsfld(f_vsum);
            il.ldarg0(); il.ldfld(f_target); il.callvirt(m_rb_run);
            il.add();
            il.stsfld(f_vsum);
            il.ret();
            b.set_body(m_virtual_fin, il);
        }

        const auto tracked_sig = sig_class(tdor_typedef(t_tracked));
        std::vector<U8> loc_two_tracked{0x07, 0x02};
        loc_two_tracked.insert(loc_two_tracked.end(), tracked_sig.begin(), tracked_sig.end());
        loc_two_tracked.insert(loc_two_tracked.end(), tracked_sig.begin(), tracked_sig.end());
        const U32 sig_loc_two_tracked = b.add_locals(loc_two_tracked);

        // RunSyncAndWait(int id):
        //   Tracked live = new Tracked { Id = id + 100 };
        //   Tracked dead = new Tracked { Id = id };
        //   dead = null;
        //   GC.Collect(); GC.WaitForPendingFinalizers();
        //   return FinSum * 1000 + live.Id;
        {
            Il il;
            il.newobj(m_tracked_ctor); il.stloc(0);
            il.ldloc(0); il.ldarg0(); il.i32(100); il.add(); il.stfld(f_id);
            il.newobj(m_tracked_ctor); il.stloc(1);
            il.ldloc(1); il.ldarg0(); il.stfld(f_id);
            il.ldnull(); il.stloc(1);
            il.call(mr_gc_collect);
            il.call(mr_gc_wait);
            il.ldsfld(f_fin_sum); il.i32(1000); il.mul();
            il.ldloc(0); il.ldfld(f_id); il.add();
            il.ret();
            b.set_body(m_run_sync, il, sig_loc_two_tracked);
        }

        // RunSubAlias(int id): allocate SubTracked, set Id, drop, Collect+Wait, return FinSum
        {
            const auto sub_sig = sig_class(tdor_typedef(t_sub_tracked));
            std::vector<U8> loc_sub{0x07, 0x01};
            loc_sub.insert(loc_sub.end(), sub_sig.begin(), sub_sig.end());
            const U32 l = b.add_locals(loc_sub);
            Il il;
            il.newobj(m_sub_ctor); il.stloc(0);
            il.ldloc(0); il.ldarg0(); il.stfld(f_id);
            il.ldnull(); il.stloc(0);
            il.call(mr_gc_collect);
            il.call(mr_gc_wait);
            il.ldsfld(f_fin_sum);
            il.ret();
            b.set_body(m_run_sub, il, l);
        }

        // RunSlowWait(int id): live Tracked + dropped SlowFinalizer -> Collect + Wait -> SlowCount*100 + live.Id
        {
            const auto slow_sig = sig_class(tdor_typedef(t_slow));
            std::vector<U8> loc_slow{0x07, 0x02};
            loc_slow.insert(loc_slow.end(), tracked_sig.begin(), tracked_sig.end());
            loc_slow.insert(loc_slow.end(), slow_sig.begin(), slow_sig.end());
            const U32 l = b.add_locals(loc_slow);
            Il il;
            il.newobj(m_tracked_ctor); il.stloc(0);
            il.ldloc(0); il.ldarg0(); il.stfld(f_id);
            il.newobj(m_slow_ctor); il.stloc(1);
            il.ldnull(); il.stloc(1);
            il.call(mr_gc_collect);
            il.call(mr_gc_wait);
            il.ldsfld(f_slow_count); il.i32(100); il.mul();
            il.ldloc(0); il.ldfld(f_id); il.add();
            il.ret();
            b.set_body(m_run_slow, il, l);
        }

        // RunFaulty(int): new Faulty; drop; Collect; Wait; return 0
        {
            Il il;
            il.newobj(m_faulty_ctor); il.pop();
            il.call(mr_gc_collect);
            il.call(mr_gc_wait);
            il.i32(0); il.ret();
            b.set_body(m_run_faulty, il);
        }

        // RunLooping(int): new Looping; drop; Collect; Wait; return 0
        {
            Il il;
            il.newobj(m_looping_ctor); il.pop();
            il.call(mr_gc_collect);
            il.call(mr_gc_wait);
            il.i32(0); il.ret();
            b.set_body(m_run_looping, il);
        }

        // RunAllocNoWait(int id): new Tracked { Id = id }; drop; GC.Collect(); return FinCount
        {
            std::vector<U8> loc1{0x07, 0x01};
            loc1.insert(loc1.end(), tracked_sig.begin(), tracked_sig.end());
            const U32 l = b.add_locals(loc1);
            Il il;
            il.newobj(m_tracked_ctor); il.stloc(0);
            il.ldloc(0); il.ldarg0(); il.stfld(f_id);
            il.ldnull(); il.stloc(0);
            il.call(mr_gc_collect);
            il.ldsfld(f_fin_count);
            il.ret();
            b.set_body(m_run_alloc_no_wait, il, l);
        }

        // RunVirtualMidCall(int): new VirtualFinalizer { Target = new RunnerB() }; drop; Collect; Wait; return VSum
        {
            const auto vf_sig = sig_class(tdor_typedef(t_virtual_fin));
            std::vector<U8> loc_vf{0x07, 0x01};
            loc_vf.insert(loc_vf.end(), vf_sig.begin(), vf_sig.end());
            const U32 l = b.add_locals(loc_vf);
            Il il;
            il.newobj(m_vf_ctor); il.stloc(0);
            il.ldloc(0); il.newobj(m_rb2_ctor); il.stfld(f_target);
            il.ldnull(); il.stloc(0);
            il.call(mr_gc_collect);
            il.call(mr_gc_wait);
            il.ldsfld(f_vsum);
            il.ret();
            b.set_body(m_run_virtual_midcall, il, l);
        }

        // RunScalarLoop(int n): pure scalar loop returning sum 0..n-1
        {
            const U32 loc = b.add_locals({0x07, 0x02, 0x08, 0x08});
            Il il;
            il.i32(0); il.stloc(0);
            il.i32(0); il.stloc(1);
            const U32 loop = il.here();
            il.ldloc(0); il.ldloc(1); il.add(); il.stloc(0);
            il.ldloc(1); il.i32(1); il.add(); il.dup(); il.stloc(1);
            il.ldarg0(); il.br_back_s(0x32u, loop);
            il.ldloc(0); il.ret();
            b.set_body(m_run_scalar, il, loc);
        }

        {
            Il il; il.ldsfld(f_fin_count); il.ret();
            b.set_body(m_read_fin_count, il);
        }
        {
            Il il; il.ldsfld(f_fin_sum); il.ret();
            b.set_body(m_read_fin_sum, il);
        }

        pe = b.finalize();
    }
};

struct RuntimeEnv {
    const BindingScope& scope;
    const UnifiedFixture& fx;
    InstantiationTable table;
    LayoutTable layouts;
    vm::ManagedHeap heap;
    vm::StaticState statics;
    ManagedServices services;

    types::TypeId tid_tracked = 0;
    types::TypeId tid_sub = 0;
    types::TypeId tid_slow = 0;
    types::TypeId tid_faulty = 0;
    types::TypeId tid_looping = 0;
    types::TypeId tid_runner_a = 0;
    types::TypeId tid_runner_b = 0;
    types::TypeId tid_vf = 0;

    types::MethodId mid_tracked_fin = 0;
    types::MethodId mid_slow_fin = 0;
    types::MethodId mid_faulty_fin = 0;
    types::MethodId mid_looping_fin = 0;
    types::MethodId mid_vf_fin = 0;

    RuntimeEnv(const BindingScope& s, const UnifiedFixture& f)
        : scope(s), fx(f), table(s), layouts(table), heap(table, layouts),
          services{table, layouts, heap} {
        const auto mod = table.module_type(0);
        tid_tracked = table.bind_type_in(mod, fx.t_tracked);
        tid_sub = table.bind_type_in(mod, fx.t_sub_tracked);
        tid_slow = table.bind_type_in(mod, fx.t_slow);
        tid_faulty = table.bind_type_in(mod, fx.t_faulty);
        tid_looping = table.bind_type_in(mod, fx.t_looping);
        tid_runner_a = table.bind_type_in(mod, fx.t_runner_a);
        tid_runner_b = table.bind_type_in(mod, fx.t_runner_b);
        tid_vf = table.bind_type_in(mod, fx.t_virtual_fin);

        mid_tracked_fin = table.declared_method(tid_tracked, fx.m_tracked_fin);
        mid_slow_fin = table.declared_method(tid_slow, fx.m_slow_fin);
        mid_faulty_fin = table.declared_method(tid_faulty, fx.m_faulty_fin);
        mid_looping_fin = table.declared_method(tid_looping, fx.m_looping_fin);
        mid_vf_fin = table.declared_method(tid_vf, fx.m_virtual_fin);
    }

    CallProgram compile_entry(U32 token) {
        const auto id = table.entry({0, token});
        const auto plan = prepare::plan_managed_lifetime(
            table, id, {}, heap.delegate_targets(), heap.known_receivers(),
            LifetimePlanOptions{false, false});
        return runtime::compile_lifetime(plan, statics);
    }

    CallProgram compile_fin(types::MethodId mid) {
        const auto plan = prepare::plan_managed_lifetime(
            table, mid, {}, heap.delegate_targets(), heap.known_receivers(),
            LifetimePlanOptions{false, false});
        return runtime::compile_finalizer(plan, statics);
    }

    void register_standard_finalizers(FinalizerExecutor& exec) {
        exec.register_finalizer(tid_tracked, compile_fin(mid_tracked_fin));
        exec.register_finalizer_alias(tid_sub, mid_tracked_fin);
        exec.register_finalizer(tid_slow, compile_fin(mid_slow_fin));
        exec.register_finalizer(tid_faulty, compile_fin(mid_faulty_fin));
        exec.register_finalizer(tid_looping, compile_fin(mid_looping_fin));
    }
};

// [1/8] ExecutionGate::{enter_when_idle, resume_when_idle} + request_close wake + executing==0 lock
void test_execution_gate_helpers() {
    // 1a. enter_when_idle waits for PausePhase::Idle and acquires once scan finishes.
    {
        ExecutionGate gate(101, 2);
        std::promise<void> in_scan;
        std::promise<void> release_scan;
        auto release_future = release_scan.get_future().share();
        struct ScanState {
            std::promise<void>* entered;
            std::shared_future<void> release;
        } state{&in_scan, release_future};

        std::thread scanner([&] {
            const bool ok = gate.pause_for(5s, [](const RootBatch*, std::size_t, void* data) {
                auto& s = *static_cast<ScanState*>(data);
                s.entered->set_value();
                CHECK(s.release.wait_for(5s) == std::future_status::ready, "release wait");
            }, &state);
            CHECK(ok, "pause_for should succeed while gate is idle");
        });

        CHECK(in_scan.get_future().wait_for(5s) == std::future_status::ready, "entered scan");
        std::atomic<bool> entered{false};
        Lease sync_lease{};
        std::thread entrant([&] {
            CHECK(gate.enter_when_idle(sync_lease), "enter_when_idle should succeed after scan");
            entered.store(true);
            // Enforces status_.executing == 0 even from another thread!
            std::thread rival([&] {
                Lease bad{};
                CHECK(!gate.enter_when_idle(bad), "enter_when_idle must fail when executing != 0");
            });
            rival.join();
            gate.leave(sync_lease);
        });
        std::this_thread::sleep_for(20ms);
        CHECK(!entered.load(), "enter_when_idle must wait during Scanning");
        release_scan.set_value();
        scanner.join();
        entrant.join();
        CHECK(entered.load(), "entrant acquired lease");
        gate.request_close();
        CHECK(gate.try_finish_close(), "gate closed cleanly");
    }

    // 1b. enter_when_idle wakes immediately on request_close() and returns false.
    {
        ExecutionGate gate(102, 2);
        std::promise<void> in_scan;
        std::promise<void> release_scan;
        auto release_future = release_scan.get_future().share();
        struct ScanState {
            std::promise<void>* entered;
            std::shared_future<void> release;
        } state{&in_scan, release_future};
        std::thread scanner([&] {
            (void)gate.pause_for(5s, [](const RootBatch*, std::size_t, void* data) {
                auto& s = *static_cast<ScanState*>(data);
                s.entered->set_value();
                (void)s.release.wait_for(5s);
            }, &state);
        });
        CHECK(in_scan.get_future().wait_for(5s) == std::future_status::ready, "scan started");
        std::promise<bool> result;
        std::thread entrant([&] {
            Lease l{};
            result.set_value(gate.enter_when_idle(l));
        });
        std::this_thread::sleep_for(15ms);
        gate.request_close();
        CHECK(result.get_future().wait_for(5s) == std::future_status::ready,
              "request_close must wake enter_when_idle immediately");
        release_scan.set_value();
        scanner.join();
        entrant.join();
        CHECK(gate.try_finish_close(), "gate closed after request_close wake");
    }

    // 1c. resume_when_idle waits during Scanning, returns false cleanly on Continue after fault,
    // and succeeds on Cleanup fallback without spinning.
    {
        ExecutionGate gate(103, 2);
        Lease lease{};
        CHECK(gate.try_enter(lease), "initial enter");
        lease = gate.block(lease, {});

        std::promise<void> in_scan;
        std::promise<void> release_scan;
        auto release_future = release_scan.get_future().share();
        struct ScanState {
            std::promise<void>* entered;
            std::shared_future<void> release;
        } state{&in_scan, release_future};
        std::thread scanner([&] {
            (void)gate.pause_for(5s, [](const RootBatch*, std::size_t, void* data) {
                auto& s = *static_cast<ScanState*>(data);
                s.entered->set_value();
                (void)s.release.wait_for(5s);
            }, &state);
        });
        CHECK(in_scan.get_future().wait_for(5s) == std::future_status::ready, "scan started");
        std::promise<bool> cont_res;
        std::thread resumer([&] {
            const bool c = gate.resume_when_idle(lease, ReturnMode::Continue);
            cont_res.set_value(c);
            CHECK(!c, "Continue must fail cleanly after fault");
            CHECK(gate.resume_when_idle(lease, ReturnMode::Cleanup),
                  "Cleanup fallback must succeed after fault");
            gate.leave(lease);
        });
        std::this_thread::sleep_for(15ms);
        gate.fault();
        release_scan.set_value();
        scanner.join();
        resumer.join();
        CHECK(!cont_res.get_future().get(), "Continue returned false");
        gate.request_close();
        CHECK(gate.try_finish_close(), "gate closed after resume_when_idle cleanup");
    }
    std::puts("[1/8] ExecutionGate::{enter_when_idle, resume_when_idle, request_close} OK");
}

// [2/8] Unified SyncScope (managed + non-managed scalar), alias registration, host_roots, idle helpers
void test_unified_sync_scope(const BindingScope& scope, const UnifiedFixture& fx) {
    RuntimeEnv env(scope, fx);
    CooperativeDriver driver(201, 1, env.statics, &env.services, 1);
    FinalizerExecutor exec(driver, env.services, env.statics, {201, 64, 1000000, false});
    CHECK(exec.supports_cooperative_stop(), "unified executor must report supports_cooperative_stop");
    CHECK(!exec.allow_tracing(), "allow_tracing must be false when unset");
    env.register_standard_finalizers(exec);
    CHECK(exec.has_program(env.mid_tracked_fin), "has_program true for Tracked::Finalize");
    CHECK(exec.approved_finalizer(env.tid_sub) == env.mid_tracked_fin,
          "SubTracked alias resolves to Tracked::Finalize");

    // 2a. Managed SyncScope: dead Tracked(7) finalized, live Tracked(107) kept rooted across worker GC.
    const auto prog_sync = env.compile_entry(fx.m_run_sync);
    const std::int32_t arg7 = 7;
    CallStatus st{};
    std::int32_t res = 0;
    {
        CooperativeDriver::SyncScope sync(driver, prog_sync.needs_managed());
        interp::Execution ex{100000};
        runtime::CallLimits limits{};
        sync.bind(ex, limits);
        res = runtime::invoke_calls(prog_sync, env.statics, &arg7, 1, ex, limits, &st, &env.services);
    }
    CHECK(res == 7107, "expected FinSum(7)*1000 + live(107) == 7107");
    CHECK(exec.report().waits == 1 && exec.report().last.completed == 1, "one finalizer completed");

    // 2b. Subclass alias via SyncScope: dead SubTracked(9) finalized -> FinSum = 16.
    const auto prog_sub = env.compile_entry(fx.m_run_sub);
    const std::int32_t arg9 = 9;
    {
        CooperativeDriver::SyncScope sync(driver, prog_sub.needs_managed());
        interp::Execution ex{100000};
        runtime::CallLimits limits{};
        sync.bind(ex, limits);
        res = runtime::invoke_calls(prog_sub, env.statics, &arg9, 1, ex, limits, &st, &env.services);
    }
    // Both previous live(107) from 2a (now unreachable!) AND SubTracked(9) finalize -> 7 + 107 + 9 = 123.
    CHECK(res == 123, "expected FinSum == 123 after prior live(107) + SubTracked(9) finalize");

    // 2c. Non-managed scalar SyncScope (attach_stack, zero claim_ dereference).
    const auto prog_scalar = env.compile_entry(fx.m_run_scalar);
    CHECK(!prog_scalar.needs_managed(), "RunScalarLoop must be non-managed");
    const std::int32_t arg10 = 10;
    {
        CooperativeDriver::SyncScope sync(driver, prog_scalar.needs_managed());
        interp::Execution ex{100000};
        runtime::CallLimits limits{};
        sync.bind(ex, limits);
        res = runtime::invoke_calls(prog_scalar, env.statics, &arg10, 1, ex, limits, &st, &env.services);
    }
    CHECK(res == 45, "scalar loop sum 0..9 == 45");

    // 2d. Host strong root (host_roots_) keeps finalizable object alive across collect_idle/wait_idle
    // until host_release, then finalizes on next collect_idle/wait_idle!
    const auto held = exec.allocate_finalizable(env.tid_tracked);
    const auto h = env.heap.host_reserve();
    CHECK(env.heap.host_publish(h, held), "host_publish finalizable");
    (void)exec.collect_idle();
    (void)exec.wait_idle(100000);
    CHECK(env.heap.heap().alive(held), "host_roots_ must keep finalizable object alive");
    env.heap.host_release(h);
    (void)exec.collect_idle();
    (void)exec.wait_idle(100000);
    (void)exec.collect_idle();
    CHECK(!env.heap.heap().alive(held), "finalizable object collected after host_release + wait_idle");

    // Clean unified shutdown
    driver.request_close();
    exec.request_close();
    exec.close();
    Delivery ignored{};
    CompletionReport final_rep{};
    CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, ignored, &final_rep,
                         sizeof(final_rep)) == PumpResult::Closed,
          "unified driver close after SyncScope");
    CHECK(!final_rep.faulted, "clean shutdown has no fault");
    std::puts("[2/8] Unified SyncScope (managed + scalar + alias + host_roots + idle) OK");
}

// [3/8] Timer continuation calling GC.WaitForPendingFinalizers() while preserving job.roots
void test_timer_continuation_preserves_job_roots(const BindingScope& scope, const UnifiedFixture& fx) {
    RuntimeEnv env(scope, fx);
    CooperativeDriver driver(301, 1, env.statics, &env.services);
    FinalizerExecutor exec(driver, env.services, env.statics, {301, 64, 1000000, false});
    env.register_standard_finalizers(exec);

    // Allocate an otherwise-unreachable Tracked object rooted ONLY in job.roots!
    const auto job_rooted = exec.allocate_finalizable(env.tid_tracked);
    const auto prog_sync = env.compile_entry(fx.m_run_sync);

    const auto ticket = driver.submit(30101, prog_sync, 100000, {&job_rooted, 1});
    {
        auto visit = driver.completions().enter(ticket);
        CHECK(static_cast<bool>(visit), "enter visit");
        CHECK(visit.complete(13), "complete job with arg 13");
    }
    CHECK(driver.completions().confirm_stopped(ticket), "confirm_stopped");

    Delivery out{};
    const auto r1 = driver.advance(std::chrono::steady_clock::now() + 5s, out);
    CHECK(r1 == PumpResult::Work && out.action == CompletionAction::Resume && !out.failure,
          "timer continuation running WaitForPendingFinalizers succeeded");
    // Dead Tracked(13) finalized, live Tracked(113) rooted in parent stack, job_rooted stayed ALIVE!
    CHECK(out.result.has_value() && *out.result == 13113, "expected 13*1000 + 113 == 13113");
    CHECK(env.heap.heap().alive(job_rooted),
          "job.roots MUST survive parent->worker->parent WaitForPendingFinalizers handoff!");

    // Release job (drops job.roots), then verify job_rooted DOES finalize now.
    const auto r2 = driver.advance(std::chrono::steady_clock::now() + 5s, out);
    CHECK(r2 == PumpResult::Work && out.action == CompletionAction::Release, "job released");
    const auto before_waits = exec.report().last.completed;
    (void)before_waits;
    (void)exec.collect_idle();
    (void)exec.wait_idle(100000);
    (void)exec.collect_idle();
    CHECK(!env.heap.heap().alive(job_rooted), "job_rooted collected once job released");

    driver.request_close();
    exec.request_close();
    exec.close();
    CompletionReport final_rep{};
    CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &final_rep,
                         sizeof(final_rep)) == PumpResult::Closed && !final_rep.faulted,
          "clean close after timer continuation");
    std::puts("[3/8] Timer continuation WaitForPendingFinalizers + job.roots preservation OK");
}

// [4/8] External collect_for(Full) & incremental collect_for(Begin->Finish, fell_back==true)
//       while idle AND while SlowFinalizer is executing on the worker thread!
void test_external_gc_and_incremental_fallback(const BindingScope& scope, const UnifiedFixture& fx) {
    RuntimeEnv env(scope, fx);
    env.heap.heap().prepare_incremental(64 * 1024);
    CooperativeDriver driver(401, 1, env.statics, &env.services, 1);
    FinalizerExecutor exec(driver, env.services, env.statics, {401, 64, 1000000, false});
    env.register_standard_finalizers(exec);

    // 4a. External collect_for while idle (no idle lease deadlock, no StaticState::check_owner throw!).
    {
        gc::CollectionStats idle_stats{};
        std::thread ext([&] {
            CHECK(driver.collect_for(5s, idle_stats), "external collect_for when idle must succeed");
        });
        ext.join();
    }

    // 4b. External collect_for(Full) + incremental Begin->Finish WHILE SlowFinalizer is running!
    struct SyncGate {
        std::promise<void> worker_started;
        std::promise<void> ext_done;
        std::atomic<bool> notified{false};
    } sync_gate;
    exec.observe_work([](void* data, const gc::FinalizerWork&) {
        auto& g = *static_cast<SyncGate*>(data);
        if (!g.notified.exchange(true)) {
            g.worker_started.set_value();
            // Do NOT block worker here -- worker enters SlowFinalizer::Finalize() and hits 40 safepoints
            // while external thread performs collect_for(Full) and incremental Begin->Finish!
        }
    }, &sync_gate);

    const auto job_rooted = exec.allocate_finalizable(env.tid_tracked);
    const auto prog_slow = env.compile_entry(fx.m_run_slow);
    const auto ticket = driver.submit(40101, prog_slow, 200000, {&job_rooted, 1});
    {
        auto visit = driver.completions().enter(ticket);
        CHECK(visit && visit.complete(55), "complete slow job");
    }
    CHECK(driver.completions().confirm_stopped(ticket), "confirm_stopped slow job");

    gc::CollectionStats ext_full{};
    gc::CollectionStats ext_begin{};
    gc::CollectionStats ext_finish{};
    std::atomic<bool> ext_ok{false};
    std::thread ext([&] {
        CHECK(sync_gate.worker_started.get_future().wait_for(5s) == std::future_status::ready,
              "worker started SlowFinalizer");
        auto collect_after_unpark = [&](gc::CollectionStats& out_stats,
                                        gc::CollectionPhase phase,
                                        std::uint32_t budget = 1) {
            const auto deadline = std::chrono::steady_clock::now() + 5s;
            while (driver.gate().progress().parked != 0) {
                CHECK(std::chrono::steady_clock::now() < deadline, "worker did not unpark");
                std::this_thread::yield();
            }
            return driver.collect_for(5s, out_stats, phase, budget);
        };
        // External full stop while worker is running SlowFinalizer (parent saved_stop_ + worker_stop_ + job.roots!)
        const bool ok1 = collect_after_unpark(ext_full, gc::CollectionPhase::Full);
        // External incremental Begin -> Finish while finalizable objects exist (DESIGN-036 sec 8 fell_back==true!)
        const bool ok2 = collect_after_unpark(ext_begin, gc::CollectionPhase::Begin, 1);
        const bool ok3 = collect_after_unpark(ext_finish, gc::CollectionPhase::Finish);
        ext_ok.store(ok1 && ok2 && ok3 && ext_finish.fell_back);
    });

    Delivery out{};
    const auto r1 = driver.advance(std::chrono::steady_clock::now() + 5s, out);
    ext.join();
    CHECK(ext_ok.load(),
          "external Full + incremental Begin->Finish (fell_back==true) must succeed during finalizer run");
    CHECK(r1 == PumpResult::Work && out.action == CompletionAction::Resume && !out.failure,
          "slow timer job completed cleanly");
    CHECK(out.result.has_value() && *out.result == 155, "expected SlowCount(1)*100 + live(55) == 155");
    CHECK(env.heap.heap().alive(job_rooted), "job_rooted survived external Full + incremental GC");

    const auto r2 = driver.advance(std::chrono::steady_clock::now() + 5s, out);
    CHECK(r2 == PumpResult::Work && out.action == CompletionAction::Release, "slow job released");
    driver.request_close();
    exec.request_close();
    exec.close();
    CompletionReport final_rep{};
    CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &final_rep,
                         sizeof(final_rep)) == PumpResult::Closed && !final_rep.faulted,
          "clean close after external GC");
    std::puts("[4/8] External collect_for(Full + Incremental fell_back) during running finalizer OK");
}

// [5/8] Layer 2 unlocked RefreshPrograms callback + stale_finalizer_methods + replace_finalizer_program
//       AND Layer 3 fail-closed when RefreshPrograms is not installed.
void test_dispatch_freshness_refresh(const BindingScope& scope, const UnifiedFixture& fx) {
    // 5a. With RefreshPrograms callback: mid-call RunnerB allocation refreshes VirtualFinalizer::Finalize!
    {
        RuntimeEnv env(scope, fx);
        CooperativeDriver driver(501, 1, env.statics, &env.services, 1);
        FinalizerExecutor exec(driver, env.services, env.statics, {501, 64, 1000000, false});

        // Seed known_receivers with RunnerA ONLY before compiling VirtualFinalizer::Finalize.
        (void)env.heap.allocate(env.tid_runner_a);
        exec.register_finalizer(env.tid_vf, env.compile_fin(env.mid_vf_fin));
        CHECK(exec.stale_finalizer_methods().empty(), "freshly registered finalizer is not stale");

        struct RefreshCtx {
            RuntimeEnv& env;
            FinalizerExecutor& exec;
            std::uint32_t refreshes = 0;
        } rctx{env, exec, 0};

        exec.set_refresh_callback([](void* data) {
            auto& ctx = *static_cast<RefreshCtx*>(data);
            const auto stale = ctx.exec.stale_finalizer_methods();
            for (const auto mid : stale) {
                auto refreshed = ctx.env.compile_fin(mid);
                (void)ctx.exec.replace_finalizer_program(mid, std::move(refreshed));
                ++ctx.refreshes;
            }
        }, &rctx);

        const auto prog_v = env.compile_entry(fx.m_run_virtual_midcall);
        const std::int32_t arg = 0;
        std::int32_t res = 0;
        {
            CooperativeDriver::SyncScope sync(driver, prog_v.needs_managed());
            interp::Execution ex{100000};
            runtime::CallLimits limits{};
            sync.bind(ex, limits);
            res = runtime::invoke_calls(prog_v, env.statics, &arg, 1, ex, limits, nullptr, &env.services);
        }
        CHECK(rctx.refreshes == 1, "Layer 2 RefreshPrograms callback must refresh stale finalizer once");
        CHECK(res == 20, "refreshed VirtualFinalizer::Finalize dispatched to RunnerB::Run == 20");

        driver.request_close();
        exec.request_close();
        exec.close();
        Delivery out{};
        CompletionReport final_rep{};
        CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &final_rep,
                             sizeof(final_rep)) == PumpResult::Closed && !final_rep.faulted,
              "clean close after refresh");
    }

    // 5b. Without RefreshPrograms callback: Layer 3 fails closed cleanly in drain() -> CallbackFailed!
    {
        RuntimeEnv env(scope, fx);
        CooperativeDriver driver(502, 1, env.statics, &env.services, 1);
        FinalizerExecutor exec(driver, env.services, env.statics, {502, 64, 1000000, false});
        (void)env.heap.allocate(env.tid_runner_a);
        exec.register_finalizer(env.tid_vf, env.compile_fin(env.mid_vf_fin));

        const auto prog_v = env.compile_entry(fx.m_run_virtual_midcall);
        const std::int32_t arg = 0;
        EXPECT_FAIL(Error::CallbackFailed, [&] {
            CooperativeDriver::SyncScope sync(driver, prog_v.needs_managed());
            interp::Execution ex{100000};
            runtime::CallLimits limits{};
            sync.bind(ex, limits);
            (void)runtime::invoke_calls(prog_v, env.statics, &arg, 1, ex, limits, nullptr, &env.services);
        }, "stale finalizer dispatch without refresh must fail closed as CallbackFailed");
        CHECK(driver.completions().report().faulted &&
              driver.completions().report().error == Error::CallbackFailed,
              "stale dispatch fault recorded in CompletionQueue");

        driver.request_close();
        exec.request_close();
        exec.close();
        Delivery out{};
        CompletionReport final_rep{};
        CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &final_rep,
                             sizeof(final_rep)) == PumpResult::Closed &&
              final_rep.faulted && final_rep.error == Error::CallbackFailed,
              "stale dispatch fault delivered in final CompletionReport");
    }
    std::puts("[5/8] Layer 2 RefreshPrograms + Layer 3 fail-closed dispatch freshness OK");
}

// [6/8] Terminal finalizer faults (unhandled exception -> CallbackFailed; ticket cap -> LimitExceeded)
//       latched into CompletionQueue & delivered via final CompletionReport.
void test_terminal_finalizer_fault_reports(const BindingScope& scope, const UnifiedFixture& fx) {
    // 6a. Unhandled exception inside Finalize -> Error::CallbackFailed (never ManagedException!)
    {
        RuntimeEnv env(scope, fx);
        CooperativeDriver driver(601, 1, env.statics, &env.services, 1);
        FinalizerExecutor exec(driver, env.services, env.statics, {601, 64, 1000000, false});
        env.register_standard_finalizers(exec);

        const auto prog = env.compile_entry(fx.m_run_faulty);
        const std::int32_t arg = 0;
        EXPECT_FAIL(Error::CallbackFailed, [&] {
            CooperativeDriver::SyncScope sync(driver, prog.needs_managed());
            interp::Execution ex{100000};
            runtime::CallLimits limits{};
            sync.bind(ex, limits);
            (void)runtime::invoke_calls(prog, env.statics, &arg, 1, ex, limits, nullptr, &env.services);
        }, "unhandled finalizer exception must throw CallbackFailed");
        CHECK(exec.phase() == FinalizerExecutor::Phase::Unwinding, "executor in Unwinding");
        CHECK(driver.completions().report().faulted &&
              driver.completions().report().error == Error::CallbackFailed,
              "CompletionQueue recorded CallbackFailed");
        CHECK(!driver.gate().progress().closing,
              "finalizer fault in unified mode must not prematurely set gate_.closing");
        {
            Delivery pre_out{};
            CompletionReport pre_rep{};
            CHECK(driver.advance(std::chrono::steady_clock::now() + 2ms, pre_out, &pre_rep,
                                 sizeof(pre_rep)) != PumpResult::Closed,
                  "advance before host request_close must not prematurely close faulted domain");
        }

        driver.request_close();
        exec.request_close();
        exec.close();
        Delivery out{};
        CompletionReport final_rep{};
        CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &final_rep,
                             sizeof(final_rep)) == PumpResult::Closed &&
              final_rep.faulted && final_rep.error == Error::CallbackFailed,
              "CompletionReport delivered CallbackFailed");
    }

    // 6b. Infinite reregister hitting max_tickets_per_wait=3 -> Error::LimitExceeded
    {
        RuntimeEnv env(scope, fx);
        CooperativeDriver driver(602, 1, env.statics, &env.services, 1);
        FinalizerExecutor exec(driver, env.services, env.statics, {602, 3, 1000000, false});
        env.register_standard_finalizers(exec);

        const auto prog = env.compile_entry(fx.m_run_looping);
        const std::int32_t arg = 0;
        EXPECT_FAIL(Error::LimitExceeded, [&] {
            CooperativeDriver::SyncScope sync(driver, prog.needs_managed());
            interp::Execution ex{100000};
            runtime::CallLimits limits{};
            sync.bind(ex, limits);
            (void)runtime::invoke_calls(prog, env.statics, &arg, 1, ex, limits, nullptr, &env.services);
        }, "infinite reregister must throw LimitExceeded");
        CHECK(exec.report().last.capped && exec.report().last.claimed == 3, "ticket cap enforced");
        CHECK(driver.completions().report().faulted &&
              driver.completions().report().error == Error::LimitExceeded,
              "CompletionQueue recorded LimitExceeded");
        CHECK(!driver.gate().progress().closing,
              "limit fault in unified mode must not prematurely set gate_.closing");

        driver.request_close();
        exec.request_close();
        exec.close();
        Delivery out{};
        CompletionReport final_rep{};
        CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &final_rep,
                             sizeof(final_rep)) == PumpResult::Closed &&
              final_rep.faulted && final_rep.error == Error::LimitExceeded,
              "CompletionReport delivered LimitExceeded");
    }
    std::puts("[6/8] Terminal finalizer faults -> CompletionReport delivery OK");
}

// [7/8] Unified shutdown: NeedSpace retry -> finalizers.close() (0 user finalizers run!) -> Closed
void test_shutdown_revokes_without_running_finalizers(const BindingScope& scope,
                                                      const UnifiedFixture& fx) {
    RuntimeEnv env(scope, fx);
    CooperativeDriver driver(701, 1, env.statics, &env.services, 1);
    FinalizerExecutor exec(driver, env.services, env.statics, {701, 64, 1000000, false});
    env.register_standard_finalizers(exec);

    // Queue a Tracked object into the ready queue WITHOUT draining!
    const auto prog = env.compile_entry(fx.m_run_alloc_no_wait);
    const std::int32_t arg = 42;
    std::int32_t count_before = -1;
    {
        CooperativeDriver::SyncScope sync(driver, prog.needs_managed());
        interp::Execution ex{100000};
        runtime::CallLimits limits{};
        sync.bind(ex, limits);
        count_before = runtime::invoke_calls(prog, env.statics, &arg, 1, ex, limits, nullptr, &env.services);
    }
    CHECK(count_before == 0 && env.heap.heap().pending_finalizers() == 1,
          "one queued finalizer pending before close");

    driver.request_close();
    exec.request_close();

    // Short report buffer returns NeedSpace without committing close!
    Delivery out{};
    CompletionReport rep{};
    CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &rep, 0) == PumpResult::NeedSpace,
          "short buffer must return NeedSpace before close commits");

    // Unified close() revokes queued finalizer without running it and leaves shared gate open for driver.advance()!
    exec.close();
    CHECK(exec.phase() == FinalizerExecutor::Phase::Closed, "executor closed");
    CHECK(exec.report().closed && exec.report().joined, "worker joined");
    CHECK(exec.report().canceled_queued == 1 && exec.report().worker_steps == 0,
          "queued finalizer revoked with 0 worker steps (no sync user finalizer run on close!)");
    CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &rep, sizeof(rep)) == PumpResult::Closed,
          "driver.advance commits Closed cleanly after unified exec.close()");
    CHECK(!rep.faulted, "graceful close has no fault");
    std::puts("[7/8] Unified shutdown (NeedSpace retry + 0 user finalizers run + join) OK");
}

// [8/8] Negative & isolation controls
void test_negative_controls(const BindingScope& scope, const UnifiedFixture& fx) {
    // 8a. Standalone FinalizerExecutor + CooperativeDriver still refused; foreign managed_stop refused!
    {
        RuntimeEnv env(scope, fx);
        FinalizerExecutor standalone(env.services, env.statics, {801, 16, 100000, false});
        CHECK(!standalone.supports_cooperative_stop(), "standalone must NOT support cooperative stop");
        EXPECT_FAIL(Error::Unsupported, [&] {
            CooperativeDriver bad(802, 1, env.statics, &env.services);
        }, "CooperativeDriver must reject standalone FinalizerExecutor");

        // Foreign managed_stop passed to invoke_calls on standalone executor must fail closed at 0 steps!
        env.register_standard_finalizers(standalone);
        const auto prog = env.compile_entry(fx.m_run_sync);
        const std::int32_t arg = 1;
        interp::Execution ex{100000};
        runtime::CallLimits bad_limits{};
        bad_limits.managed_stop = [](void*, const runtime::ManagedStop&, gc::CollectionStats*) {};
        EXPECT_FAIL(Error::Unsupported, [&] {
            (void)runtime::invoke_calls(prog, env.statics, &arg, 1, ex, bad_limits, nullptr, &env.services);
        }, "foreign managed_stop on standalone FinalizerExecutor must be refused");
        CHECK(ex.executed == 0, "refused at 0 steps");
        standalone.close();
    }

    // 8b. CooperativeDriver without unified FinalizerExecutor still rejects needs_finalizers()!
    {
        RuntimeEnv env(scope, fx);
        const auto prog = env.compile_entry(fx.m_run_sync);
        CooperativeDriver driver(803, 1, env.statics, &env.services);
        EXPECT_FAIL(Error::Unsupported, [&] {
            (void)driver.submit(1, prog, 100000);
        }, "CooperativeDriver without unified FinalizerExecutor must reject finalizer program");
        driver.request_close();
        Delivery out{};
        CompletionReport rep{};
        CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &rep,
                             sizeof(rep)) == PumpResult::Closed,
              "driver closed");
    }

    // 8c. allow_tracing=true in FinalizerLimits stays fail-closed when services.tracing == nullptr!
    {
        RuntimeEnv env(scope, fx);
        CooperativeDriver driver(804, 1, env.statics, &env.services, 1);
        FinalizerExecutor exec(driver, env.services, env.statics, {804, 16, 100000, true});
        CHECK(!exec.allow_tracing(),
              "allow_tracing() must stay false while ManagedServices::tracing == nullptr");
        driver.request_close();
        exec.request_close();
        exec.close();
        Delivery out{};
        CompletionReport rep{};
        CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &rep,
                             sizeof(rep)) == PumpResult::Closed,
              "driver closed");
    }

    // 8d. Detached lifetime state on an OPEN domain stays refused, while closing teardown succeeds!
    {
        RuntimeEnv env(scope, fx);
        CooperativeDriver driver(805, 1, env.statics, &env.services, 1);
        FinalizerExecutor exec(driver, env.services, env.statics, {805, 16, 100000, false});
        env.register_standard_finalizers(exec);
        const auto obj = exec.allocate_finalizable(env.tid_tracked);
        CHECK(env.heap.heap().alive(obj), "finalizable object allocated");
        // Close executor while driver is still OPEN (not closing) -> lifetime state remains detached!
        exec.request_close();
        exec.close();
        const auto prog_scalar = env.compile_entry(fx.m_run_scalar);
        EXPECT_FAIL(Error::Unsupported, [&] {
            CooperativeDriver::SyncScope sync(driver, false);
        }, "open domain must reject SyncScope when finalizer detached with lifetime state");
        EXPECT_FAIL(Error::Unsupported, [&] {
            (void)driver.submit(1, prog_scalar, 100000);
        }, "open domain must reject submit when finalizer detached with lifetime state");
        gc::CollectionStats detached_stats{};
        EXPECT_FAIL(Error::Unsupported, [&] {
            (void)driver.collect_for(1s, detached_stats);
        }, "collect_for must reject detached lifetime state");
        // Now request_close() -> final closing teardown commits Closed cleanly!
        driver.request_close();
        Delivery out{};
        CompletionReport rep{};
        CHECK(driver.advance(std::chrono::steady_clock::now() + 5s, out, &rep,
                             sizeof(rep)) == PumpResult::Closed && !rep.faulted,
              "closing teardown must succeed after unified finalizer detach");
    }
    std::puts("[8/8] Negative & isolation controls OK");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: finalizer_unified_test <framework-dir>\n");
        return 1;
    }
    try {
        const std::filesystem::path fx_dir(argv[1]);
        const auto core_bytes = read_file(fx_dir / "System.Private.CoreLib.dll");
        const auto runtime_bytes = read_file(fx_dir / "System.Runtime.dll");
        const auto collections_bytes = read_file(fx_dir / "System.Collections.dll");
        const FrameworkInput core(bytes_view(core_bytes), "win-x64", FrameworkRole::CoreLib);
        const FrameworkInput runtime_fx(bytes_view(runtime_bytes), "win-x64", FrameworkRole::Runtime);
        const FrameworkInput collections(bytes_view(collections_bytes), "win-x64",
                                         FrameworkRole::Collections);

        const UnifiedFixture fixture;
        const CliImage user_img(bytes_view(fixture.pe));
        const BindingScope scope({&user_img, &core.image(), &runtime_fx.image(), &collections.image()},
                                 {&core, &runtime_fx, &collections});

        test_execution_gate_helpers();
        test_unified_sync_scope(scope, fixture);
        test_timer_continuation_preserves_job_roots(scope, fixture);
        test_external_gc_and_incremental_fallback(scope, fixture);
        test_dispatch_freshness_refresh(scope, fixture);
        test_terminal_finalizer_fault_reports(scope, fixture);
        test_shutdown_revokes_without_running_finalizers(scope, fixture);
        test_negative_controls(scope, fixture);

        std::puts("ALL 8/8 FINALIZER UNIFIED PHASE C1 TESTS PASSED");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unhandled Failure: code=%u tok=0x%08x il=0x%08x reason=%s\n",
                     static_cast<unsigned>(failure.code), failure.token, failure.il_offset,
                     failure.reason);
        return 1;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "Unhandled std::exception: %s\n", ex.what());
        return 1;
    }
}
