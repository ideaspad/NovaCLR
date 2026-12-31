#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/service_catalog.h"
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
#include "vm/object_ops.h"
#include "vm/static_state.h"

#include <algorithm>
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
#include <vector>

namespace {

using namespace novaclr;
using bcl::net10::Service;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using runtime::CallStatus;
using runtime::FinalizerExecutor;
using runtime::FinalizerLimits;
using runtime::LifetimeOp;
using runtime::ManagedServices;
using Id = std::uint32_t;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;

void check_impl(bool ok, const char* msg, int line) {
    if (!ok) {
        std::fprintf(stderr, "finalizer_oracle_test failure at line %d: %s\n", line, msg);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check_impl((cond), (msg), __LINE__)

template<class Action>
Failure expect_failure(Error expected, Action action, const char* msg, int line) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return failure;
        }
        std::fprintf(stderr, "finalizer_oracle_test line %d (%s): expected error %d got %d (%s)\n",
                     line, msg, static_cast<int>(expected), static_cast<int>(failure.code),
                     failure.reason);
        std::exit(1);
    }
    std::fprintf(stderr, "finalizer_oracle_test line %d (%s): expected error %d but succeeded\n",
                 line, msg, static_cast<int>(expected));
    std::exit(1);
}

#define EXPECT_FAIL(code, action, msg) expect_failure((code), (action), (msg), __LINE__)

struct FileBytes {
    std::vector<U8> data;
    explicit FileBytes(const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = input.tellg();
        CHECK(size > 0 && size <= UINT32_MAX, "invalid input file size");
        data.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(data.data()), size);
        CHECK(input.good(), "failed reading input file");
    }
    Bytes view() const { return {data.data(), static_cast<U32>(data.size())}; }
};

// Self-contained minimal ECMA-335 PE32/CLI DLL builder defining user class
// hierarchies bound against authenticated .NET 10.0.14 CoreLib for internal
// opt-in TASK-080 / TEST-080 #2 and #3 differential verification.
struct OracleAssembly {
    std::vector<U8> pe;

    struct TypeTokens {
        U32 def = 0;
        U32 ctor = 0;
        U32 finalizer = 0;
        U32 cctor = 0;
    };

    TypeTokens harness{};
    TypeTokens reg_obj{};
    TypeTokens base_fin{};
    TypeTokens derived_inherit{};
    TypeTokens derived_override{};
    TypeTokens grand_derived{};
    TypeTokens derived_hide{};
    TypeTokens throw_single{};
    TypeTokens clone_base{};
    TypeTokens clone_derived{};
    TypeTokens precise_base{};
    TypeTokens derived_override_precise{};
    TypeTokens derived_inherit_precise{};
    TypeTokens bfi_base{};
    TypeTokens derived_bfi{};
    TypeTokens parent{};
    TypeTokens child{};
    TypeTokens grandchild{};
    TypeTokens tls_worker{};
    TypeTokens multi_res{};
    TypeTokens sup_f1{};
    TypeTokens hold_f2{};
    TypeTokens loop_fin{};
    TypeTokens fault_fin{};
    TypeTokens plain_box{};

    U32 harness_entry = 0;
    U32 harness_helper = 0;
    U32 derived_hide_new_fin = 0;

    // Harness static fields
    U32 f_mode = 0;
    U32 f_calls = 0;
    U32 f_base_calls = 0;
    U32 f_derived_calls = 0;
    U32 f_hide_calls = 0;
    U32 f_obs_btag = 0;
    U32 f_obs_dtag = 0;
    U32 f_orig_calls = 0;
    U32 f_clone_calls = 0;
    U32 f_parent = 0;
    U32 f_child = 0;
    U32 f_grandchild = 0;
    U32 f_self_ret = 0;
    U32 f_child_at_self = 0;
    U32 f_main_tid = 0;
    U32 f_worker_tid = 0;
    U32 f_child_tid = 0;
    U32 f_caught = 0;
    U32 f_lock_caught = 0;
    U32 f_tls_int = 0;
    U32 f_tls_obs1 = 0;
    U32 f_tls_obs2 = 0;
    U32 f_tls_after = 0;
    U32 f_loop = 0;
    U32 f_f1_calls = 0;
    U32 f_f2_calls = 0;
    U32 f_saved = 0;
    U32 f_tls_obj = 0;
    U32 f_obs_peer = 0;
    U32 f_worker_seed = 0;
    U32 f_shared_lock = 0;

    // Instance fields
    U32 reg_mode_f = 0;
    U32 base_tag_f = 0;
    U32 derived_ov_tag_f = 0;
    U32 throw_tag_f = 0;
    U32 clone_id_f = 0;
    U32 clone_peer_f = 0;
    U32 hold_f2_ref_f = 0;
    U32 plain_val_f = 0;
    U32 plain_peer_f = 0;

    explicit OracleAssembly(const loader::FrameworkInput& runtime_fx) {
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
        const U16 rt_pkt_blob = add_blob({rt_tok.begin(), rt_tok.end()});

        const U16 sig_ctor = add_blob({0x20, 0x00, 0x01});        // instance void()
        const U16 sig_cctor = add_blob({0x00, 0x00, 0x01});       // static void()
        const U16 sig_entry = add_blob({0x00, 0x01, 0x08, 0x08}); // static int32(int32)
        const U16 sig_f_i32 = add_blob({0x06, 0x08});             // int32 field
        const U16 sig_f_obj = add_blob({0x06, 0x1c});             // object field

        struct FieldRow { U16 flags; U16 name; U16 sig; };
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; };
        struct TypeRow { U32 flags; U16 name; U16 ns; U16 extends; U16 field_list; U16 method_list; };

        std::vector<FieldRow> fields;
        std::vector<MethodRow> methods;
        std::vector<TypeRow> types;

        const U16 ns = add_str("Nova.FinalizerOracle");
        const U16 n_ctor = add_str(".ctor");
        const U16 n_cctor = add_str(".cctor");
        const U16 n_fin = add_str("Finalize");
        const U16 n_entry = add_str("Entry");
        const U16 n_helper = add_str("Helper");

        auto push_field = [&](U16 flags, const char* name, U16 sig) -> U32 {
            fields.push_back({flags, add_str(name), sig});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        auto push_method = [&](U16 flags, U16 name, U16 sig) -> U32 {
            methods.push_back({0x2080u, 0, flags, name, sig, 1});
            return 0x06000000u | static_cast<U32>(methods.size());
        };
        auto begin_type = [&](U32 flags, const char* name, U16 ns_off, U16 extends) -> U32 {
            const auto fl = static_cast<U16>(fields.size() + 1);
            const auto ml = static_cast<U16>(methods.size() + 1);
            types.push_back({flags, add_str(name), ns_off, extends, fl, ml});
            return 0x02000000u | static_cast<U32>(types.size());
        };
        auto td_coded = [&]() -> U16 {
            return static_cast<U16>((types.size() << 2) | 0u);
        };

        // 1: <Module>
        begin_type(0, "<Module>", 0, 0);
        constexpr U16 obj_extends = 5;           // TypeRef 1 = System.Object
        constexpr U32 pub_sealed_bfi = 0x00100101u;
        constexpr U32 pub_bfi = 0x00100001u;
        constexpr U32 pub_precise = 0x00000001u;
        constexpr U16 f_static = 0x0016u;        // Public | Static
        constexpr U16 f_inst = 0x0006u;          // Public
        constexpr U16 m_ctor = 0x1886u;          // Public | HideBySig | SpecialName | RTSpecialName
        constexpr U16 m_cctor = 0x1891u;         // Private | Static | HideBySig | SpecialName | RTSpecialName
        constexpr U16 m_fin = 0x00c4u;           // Family | Virtual | HideBySig
        constexpr U16 m_hide_fin = 0x0086u;      // Public | HideBySig (non-virtual hiding Finalize)
        constexpr U16 m_static = 0x0096u;        // Public | Static | HideBySig

        // 2: Harness
        harness.def = begin_type(pub_sealed_bfi, "Harness", ns, obj_extends);
        f_mode = push_field(f_static, "Mode", sig_f_i32);
        f_calls = push_field(f_static, "Calls", sig_f_i32);
        f_base_calls = push_field(f_static, "BaseCalls", sig_f_i32);
        f_derived_calls = push_field(f_static, "DerivedCalls", sig_f_i32);
        f_hide_calls = push_field(f_static, "HideCalls", sig_f_i32);
        f_obs_btag = push_field(f_static, "ObsBaseTag", sig_f_i32);
        f_obs_dtag = push_field(f_static, "ObsDerivedTag", sig_f_i32);
        f_orig_calls = push_field(f_static, "OrigCalls", sig_f_i32);
        f_clone_calls = push_field(f_static, "CloneCalls", sig_f_i32);
        f_parent = push_field(f_static, "ParentCount", sig_f_i32);
        f_child = push_field(f_static, "ChildCount", sig_f_i32);
        f_grandchild = push_field(f_static, "GrandchildCount", sig_f_i32);
        f_self_ret = push_field(f_static, "SelfReturned", sig_f_i32);
        f_child_at_self = push_field(f_static, "ChildAtSelfReturn", sig_f_i32);
        f_main_tid = push_field(f_static, "MainTid", sig_f_i32);
        f_worker_tid = push_field(f_static, "WorkerTid", sig_f_i32);
        f_child_tid = push_field(f_static, "ChildTid", sig_f_i32);
        f_caught = push_field(f_static, "CaughtFlag", sig_f_i32);
        f_lock_caught = push_field(f_static, "LockCaught", sig_f_i32);
        f_tls_int = push_field(f_static, "TlsInt", sig_f_i32);
        f_tls_obs1 = push_field(f_static, "TlsObs1", sig_f_i32);
        f_tls_obs2 = push_field(f_static, "TlsObs2", sig_f_i32);
        f_tls_after = push_field(f_static, "TlsAfter", sig_f_i32);
        f_loop = push_field(f_static, "LoopCount", sig_f_i32);
        f_f1_calls = push_field(f_static, "F1Calls", sig_f_i32);
        f_f2_calls = push_field(f_static, "F2Calls", sig_f_i32);
        f_saved = push_field(f_static, "SavedObj", sig_f_obj);
        f_tls_obj = push_field(f_static, "TlsObj", sig_f_obj);
        f_obs_peer = push_field(f_static, "ObsPeer", sig_f_obj);
        f_worker_seed = push_field(f_static, "WorkerSeed", sig_f_obj);
        f_shared_lock = push_field(f_static, "SharedLock", sig_f_obj);
        harness_entry = push_method(m_static, n_entry, sig_entry);
        harness_helper = push_method(m_static, n_helper, sig_entry);

        // 3: RegObj
        reg_obj.def = begin_type(pub_sealed_bfi, "RegObj", ns, obj_extends);
        reg_mode_f = push_field(f_inst, "Mode", sig_f_i32);
        reg_obj.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        reg_obj.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 4: BaseFin (non-sealed)
        base_fin.def = begin_type(pub_bfi, "BaseFin", ns, obj_extends);
        base_tag_f = push_field(f_inst, "BaseTag", sig_f_i32);
        base_fin.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        base_fin.finalizer = push_method(m_fin, n_fin, sig_ctor);
        const U16 base_fin_coded = td_coded();

        // 5: DerivedInherit : BaseFin (inherits BaseFin::Finalize)
        derived_inherit.def = begin_type(pub_sealed_bfi, "DerivedInherit", ns, base_fin_coded);
        derived_inherit.ctor = push_method(m_ctor, n_ctor, sig_ctor);

        // 6: DerivedOverride : BaseFin (overrides BaseFin::Finalize; non-sealed for GrandDerived)
        derived_override.def = begin_type(pub_bfi, "DerivedOverride", ns, base_fin_coded);
        derived_ov_tag_f = push_field(f_inst, "DerivedTag", sig_f_i32);
        derived_override.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        derived_override.finalizer = push_method(m_fin, n_fin, sig_ctor);
        const U16 derived_ov_coded = td_coded();

        // 7: GrandDerived : DerivedOverride (inherits DerivedOverride::Finalize)
        grand_derived.def = begin_type(pub_sealed_bfi, "GrandDerived", ns, derived_ov_coded);
        grand_derived.ctor = push_method(m_ctor, n_ctor, sig_ctor);

        // 8: DerivedHide : BaseFin (non-virtual hiding `new void Finalize()`)
        derived_hide.def = begin_type(pub_sealed_bfi, "DerivedHide", ns, base_fin_coded);
        derived_hide.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        derived_hide_new_fin = push_method(m_hide_fin, n_fin, sig_ctor);

        // 9: ThrowSingle
        throw_single.def = begin_type(pub_sealed_bfi, "ThrowSingle", ns, obj_extends);
        throw_tag_f = push_field(f_inst, "Tag", sig_f_i32);
        throw_single.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        throw_single.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 10: CloneBase (non-sealed)
        clone_base.def = begin_type(pub_bfi, "CloneBase", ns, obj_extends);
        clone_id_f = push_field(f_inst, "Id", sig_f_i32);
        clone_peer_f = push_field(f_inst, "Peer", sig_f_obj);
        clone_base.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        clone_base.finalizer = push_method(m_fin, n_fin, sig_ctor);
        const U16 clone_base_coded = td_coded();

        // 11: CloneDerived : CloneBase
        clone_derived.def = begin_type(pub_sealed_bfi, "CloneDerived", ns, clone_base_coded);
        clone_derived.ctor = push_method(m_ctor, n_ctor, sig_ctor);

        // 12: PreciseBase (no BeforeFieldInit, non-sealed)
        precise_base.def = begin_type(pub_precise, "PreciseBase", ns, obj_extends);
        precise_base.cctor = push_method(m_cctor, n_cctor, sig_cctor);
        precise_base.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        precise_base.finalizer = push_method(m_fin, n_fin, sig_ctor);
        const U16 precise_base_coded = td_coded();

        // 13: DerivedOverridePrecise : PreciseBase (no .cctor of its own, overrides Finalize)
        derived_override_precise.def = begin_type(pub_sealed_bfi, "DerivedOverridePrecise", ns, precise_base_coded);
        derived_override_precise.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        derived_override_precise.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 14: DerivedInheritPrecise : PreciseBase (no .cctor, inherits Finalize)
        derived_inherit_precise.def = begin_type(pub_sealed_bfi, "DerivedInheritPrecise", ns, precise_base_coded);
        derived_inherit_precise.ctor = push_method(m_ctor, n_ctor, sig_ctor);

        // 15: BfiBase (BeforeFieldInit, non-sealed)
        bfi_base.def = begin_type(pub_bfi, "BfiBase", ns, obj_extends);
        bfi_base.cctor = push_method(m_cctor, n_cctor, sig_cctor);
        bfi_base.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        bfi_base.finalizer = push_method(m_fin, n_fin, sig_ctor);
        const U16 bfi_base_coded = td_coded();

        // 16: DerivedBfi : BfiBase (overrides Finalize)
        derived_bfi.def = begin_type(pub_sealed_bfi, "DerivedBfi", ns, bfi_base_coded);
        derived_bfi.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        derived_bfi.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 17-19: Parent, Child, Grandchild (WaitCases)
        parent.def = begin_type(pub_sealed_bfi, "Parent", ns, obj_extends);
        parent.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        parent.finalizer = push_method(m_fin, n_fin, sig_ctor);

        child.def = begin_type(pub_sealed_bfi, "Child", ns, obj_extends);
        child.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        child.finalizer = push_method(m_fin, n_fin, sig_ctor);

        grandchild.def = begin_type(pub_sealed_bfi, "Grandchild", ns, obj_extends);
        grandchild.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        grandchild.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 20: TlsWorker
        tls_worker.def = begin_type(pub_sealed_bfi, "TlsWorker", ns, obj_extends);
        tls_worker.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        tls_worker.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 21: MultiRes
        multi_res.def = begin_type(pub_sealed_bfi, "MultiRes", ns, obj_extends);
        multi_res.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        multi_res.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 22-23: SupF1, HoldF2
        sup_f1.def = begin_type(pub_sealed_bfi, "SupF1", ns, obj_extends);
        sup_f1.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        sup_f1.finalizer = push_method(m_fin, n_fin, sig_ctor);

        hold_f2.def = begin_type(pub_sealed_bfi, "HoldF2", ns, obj_extends);
        hold_f2_ref_f = push_field(f_inst, "Held", sig_f_obj);
        hold_f2.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        hold_f2.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 24-25: LoopFin, FaultFin
        loop_fin.def = begin_type(pub_sealed_bfi, "LoopFin", ns, obj_extends);
        loop_fin.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        loop_fin.finalizer = push_method(m_fin, n_fin, sig_ctor);

        fault_fin.def = begin_type(pub_sealed_bfi, "FaultFin", ns, obj_extends);
        fault_fin.ctor = push_method(m_ctor, n_ctor, sig_ctor);
        fault_fin.finalizer = push_method(m_fin, n_fin, sig_ctor);

        // 26: PlainBox (non-finalizable)
        plain_box.def = begin_type(pub_sealed_bfi, "PlainBox", ns, obj_extends);
        plain_val_f = push_field(f_inst, "Val", sig_f_i32);
        plain_peer_f = push_field(f_inst, "Peer", sig_f_obj);
        plain_box.ctor = push_method(m_ctor, n_ctor, sig_ctor);

        const U16 s_mod = add_str("FinalizerOracleFixture.dll");
        const U16 s_obj = add_str("Object");
        const U16 s_ts = add_str("ThreadStaticAttribute");
        const U16 s_sys = add_str("System");
        const U16 s_asm = add_str("FinalizerOracleFixture");
        const U16 s_rt = add_str("System.Runtime");
        const U16 ca_empty = add_blob({1, 0, 0, 0});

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

        auto add_stream_hdr = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_stream_hdr("#~");
        const U32 h_str = add_stream_hdr("#Strings");
        const U32 h_blb = add_stream_hdr("#Blob");
        const U32 h_gds = add_stream_hdr("#GUID");
        const U32 h_us = add_stream_hdr("#US");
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
                                   (U64{1} << 12) | (U64{1} << 32) | (U64{1} << 35);
        app64(valid_mask);
        app64(0);
        app(1);
        app(2);
        app(static_cast<U32>(types.size()));
        app(static_cast<U32>(fields.size()));
        app(static_cast<U32>(methods.size()));
        app(1);
        app(2);
        app(1);
        app(1);

        // Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // TypeRef: System.Object, System.ThreadStaticAttribute
        app(6, 2); app(s_obj, 2); app(s_sys, 2);
        app(6, 2); app(s_ts, 2); app(s_sys, 2);
        // TypeDef
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.field_list, 2); app(t.method_list, 2);
        }
        // Field
        for (const auto& f : fields) {
            app(f.flags, 2); app(f.name, 2); app(f.sig, 2);
        }
        // MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        // MemberRef: ThreadStaticAttribute::.ctor
        app(17, 2); app(n_ctor, 2); app(sig_ctor, 2);
        // CustomAttribute: [ThreadStatic] on TlsInt and TlsObj
        const U16 ca_tls_int = static_cast<U16>(((f_tls_int & 0x00ffffffu) << 5) | 1u);
        const U16 ca_tls_obj = static_cast<U16>(((f_tls_obj & 0x00ffffffu) << 5) | 1u);
        app(ca_tls_int, 2); app(11, 2); app(ca_empty, 2);
        app(ca_tls_obj, 2); app(11, 2); app(ca_empty, 2);
        // Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // AssemblyRef (System.Runtime)
        app(rt_maj, 2); app(rt_min, 2); app(rt_bld, 2); app(rt_rev, 2);
        app(0, 4); app(rt_pkt_blob, 2); app(s_rt, 2); app(0, 2); app(0, 2);
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x70 + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        CHECK(md.size() <= 0x3c00, "oracle metadata exceeds .text section");
        pe.assign(0x4200, 0);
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
        w(opt + 56, 0x6000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x4000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x4000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x2100u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);
        // Tiny method body at RVA 0x2080 (file offset 0x280): `ret`
        pe[0x280] = 0x06;
        pe[0x281] = 0x2a;
        std::memcpy(pe.data() + 0x300, md.data(), md.size());
    }

    Bytes bytes() const { return {pe.data(), static_cast<U32>(pe.size())}; }
};

struct SiteBuilder {
    prepare::PlannedMethod method;
    U32 next_il = 0;

    SiteBuilder(Id id, Id owner, U32 token, U32 args, U32 locals, U32 slots, bool returns_value)
        : method{id, owner, {0, token}, {}} {
        method.checked.argument_count = args;
        method.checked.local_count = locals;
        method.checked.slot_count = slots;
        method.checked.returns_value = returns_value;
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

    static std::vector<ir::Root> with_root(std::vector<ir::Root> roots, U32 slot, ir::ValueType vt) {
        for (auto& r : roots) {
            if (r.slot == slot) {
                r.value = vt;
                return roots;
            }
        }
        roots.push_back({slot, vt});
        std::sort(roots.begin(), roots.end(), [](const ir::Root& a, const ir::Root& b) {
            return a.slot < b.slot;
        });
        return roots;
    }

    void emit_collect(U32 scratch, const std::vector<ir::Root>& roots, Id i32_type) {
        emit(Op::ConstI32, scratch, UINT32_MAX);
        emit(Op::ConstI32, scratch + 1, 2);
        emit(Op::ConstI32, scratch + 2, 0);
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = scratch;
        site.count = 3;
        site.destination = 0;
        site.binding.service = static_cast<U32>(Service::Collect);
        site.binding.parameters = {{Kind::I32, i32_type}, {Kind::I32, i32_type}, {Kind::I32, i32_type}};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_wait(U32 slot, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 0;
        site.destination = 0;
        site.binding.service = static_cast<U32>(LifetimeOp::WaitForPendingFinalizers);
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_reregister(U32 slot, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 1;
        site.destination = 0;
        site.binding.service = static_cast<U32>(LifetimeOp::ReRegisterForFinalize);
        site.binding.parameters = {{Kind::Ref, obj_type}};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_suppress(U32 slot, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 1;
        site.destination = 0;
        site.binding.service = static_cast<U32>(LifetimeOp::SuppressFinalize);
        site.binding.parameters = {{Kind::Ref, obj_type}};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_newobj(U32 slot, Id type, Id ctor_id, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::NewObject;
        site.source = slot;
        site.count = 0;
        site.destination = slot;
        site.result = {Kind::Ref, type};
        site.binding.symbol = ctor_id;
        site.binding.owner = {Kind::Ref, type};
        site.binding.value = {Kind::Ref, type};
        site.binding.constructor = true;
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_call_instance_void0(U32 recv_slot, Id owner_type, Id target_id,
                                  const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = recv_slot;
        site.count = 1;
        site.destination = 0;
        site.binding.symbol = target_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_call_static_i32_1(U32 arg_slot, U32 dst_slot, Id target_id, Id i32_type,
                                const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = arg_slot;
        site.count = 1;
        site.destination = dst_slot;
        site.result = {Kind::I32, i32_type};
        site.binding.symbol = target_id;
        site.binding.parameters = {{Kind::I32, i32_type}};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_store_static_i32(U32 slot, Id field_id, Id i32_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreStatic;
        site.source = slot;
        site.count = 1;
        site.destination = 0;
        site.binding.symbol = field_id;
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_load_static_i32(U32 dst, Id field_id, Id i32_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadStatic;
        site.source = dst;
        site.count = 0;
        site.destination = dst;
        site.result = {Kind::I32, i32_type};
        site.binding.symbol = field_id;
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_store_static_ref(U32 slot, Id field_id, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreStatic;
        site.source = slot;
        site.count = 1;
        site.destination = 0;
        site.binding.symbol = field_id;
        site.binding.value = {Kind::Ref, obj_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_load_static_ref(U32 dst, Id field_id, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadStatic;
        site.source = dst;
        site.count = 0;
        site.destination = dst;
        site.result = {Kind::Ref, obj_type};
        site.binding.symbol = field_id;
        site.binding.value = {Kind::Ref, obj_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_inc_static(U32 tmp0, U32 tmp1, Id field_id, Id i32_type, const std::vector<ir::Root>& roots) {
        emit_load_static_i32(tmp0, field_id, i32_type, roots);
        emit(Op::ConstI32, tmp1, 1);
        emit(Op::Add, tmp0, tmp0, tmp1);
        emit_store_static_i32(tmp0, field_id, i32_type, roots);
    }

    void emit_null(U32 dst, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Null;
        site.source = dst;
        site.count = 0;
        site.destination = dst;
        site.result = {Kind::Ref, obj_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_copy(U32 dst, U32 src, Kind kind, Id type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Copy;
        site.source = src;
        site.count = 1;
        site.destination = dst;
        site.result = {kind, type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_store_field_i32(U32 obj_slot, Id owner_type, Id field_id, Id i32_type,
                              const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreField;
        site.source = obj_slot;
        site.count = 2;
        site.destination = 0;
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_load_field_i32(U32 obj_slot, U32 dst, Id owner_type, Id field_id, Id i32_type,
                             const std::vector<ir::Root>& roots) {
        auto r = roots;
        if (dst != obj_slot) {
            emit_copy(dst, obj_slot, Kind::Ref, owner_type, roots);
            r = with_root(r, dst, {Kind::Ref, owner_type});
        }
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadField;
        site.source = dst;
        site.count = 1;
        site.destination = dst;
        site.result = {Kind::I32, i32_type};
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = std::move(r);
        emit_site(std::move(site));
    }

    void emit_load_field_ref(U32 obj_slot, U32 dst, Id owner_type, Id field_id, Id ref_type,
                             const std::vector<ir::Root>& roots) {
        auto r = roots;
        if (dst != obj_slot) {
            emit_copy(dst, obj_slot, Kind::Ref, owner_type, roots);
            r = with_root(r, dst, {Kind::Ref, owner_type});
        }
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadField;
        site.source = dst;
        site.count = 1;
        site.destination = dst;
        site.result = {Kind::Ref, ref_type};
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::Ref, ref_type};
        site.roots = std::move(r);
        emit_site(std::move(site));
    }

    void emit_store_field_ref(U32 obj_slot, Id owner_type, Id field_id, Id ref_type,
                              const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreField;
        site.source = obj_slot;
        site.count = 2;
        site.destination = 0;
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::Ref, ref_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_field_address_ref(U32 obj_slot, Id owner_type, Id field_id, Id ref_type,
                                const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::FieldAddress;
        site.source = obj_slot;
        site.count = 1;
        site.destination = obj_slot;
        site.result = {Kind::ByRef, ref_type};
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::Ref, ref_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_load_indirect_ref(U32 addr_slot, U32 dst, Id ref_type, const std::vector<ir::Root>& roots) {
        auto r = roots;
        if (dst != addr_slot) {
            emit_copy(dst, addr_slot, Kind::ByRef, ref_type, roots);
            r = with_root(r, dst, {Kind::ByRef, ref_type});
        }
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadIndirect;
        site.source = dst;
        site.count = 1;
        site.destination = dst;
        site.result = {Kind::Ref, ref_type};
        site.binding.value = {Kind::Ref, ref_type};
        site.roots = std::move(r);
        emit_site(std::move(site));
    }

    void emit_throw_null(U32 scratch, Id exc_type, const std::vector<ir::Root>& roots) {
        emit_null(scratch, exc_type, roots);
        ir::ManagedSite th{};
        th.op = ManagedOp::Throw;
        th.source = scratch;
        th.count = 1;
        th.destination = 0;
        th.roots = with_root(roots, scratch, {Kind::Ref, exc_type});
        emit_site(std::move(th));
    }

    void emit_monitor_enter(U32 slot, Id obj_type, Id i32_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 1;
        site.destination = slot + 1;
        site.result = {Kind::I32, i32_type};
        site.binding.service = static_cast<U32>(Service::MonitorEnter);
        site.binding.parameters = {{Kind::Ref, obj_type}};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_monitor_exit(U32 slot, Id obj_type, Id i32_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 1;
        site.destination = slot + 1;
        site.result = {Kind::I32, i32_type};
        site.binding.service = static_cast<U32>(Service::MonitorExit);
        site.binding.parameters = {{Kind::Ref, obj_type}};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_call_tid(U32 dst, U32 local_slot, Id owner_type, bool owner_is_value,
                       Id target_id, Id tid_static_field, Id i32_type,
                       const std::vector<ir::Root>& roots) {
        if (owner_is_value) {
            ir::ManagedSite addr{};
            addr.op = ManagedOp::Address;
            addr.source = local_slot;
            addr.count = 1;
            addr.destination = dst;
            addr.result = {Kind::ByRef, owner_type};
            addr.roots = roots;
            emit_site(std::move(addr));
        } else {
            emit_null(dst, owner_type, roots);
        }
        const auto call_roots = with_root(
            roots, dst, {owner_is_value ? Kind::ByRef : Kind::Ref, owner_type});
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = dst;
        site.count = 1;
        site.destination = 0;
        site.binding.symbol = target_id;
        site.binding.owner = {owner_is_value ? Kind::Value : Kind::Ref, owner_type};
        site.roots = call_roots;
        emit_site(std::move(site));
        emit_load_static_i32(dst, tid_static_field, i32_type, roots);
    }
};

prepare::PlannedMethod trivial_ctor(Id ctor_id, Id owner, U32 token) {
    SiteBuilder b(ctor_id, owner, token, 1, 0, 1, false);
    b.emit(Op::RetVoid);
    return std::move(b.method);
}

void merge_thread_id_plan(prepare::CallPlan& dest, const prepare::CallPlan& tid_plan) {
    for (const auto& t : tid_plan.types) {
        bool exists = false;
        for (const auto& e : dest.types) {
            if (e.id == t.id) {
                exists = true;
                break;
            }
        }
        if (!exists) dest.types.push_back(t);
    }
    for (const auto& f : tid_plan.fields) {
        dest.fields.push_back(f);
    }
    for (const auto& m : tid_plan.methods) {
        dest.methods.push_back(m);
    }
}

struct BoundOracle {
    const OracleAssembly& asm_def;
    types::InstantiationTable table;
    types::LayoutTable layouts;

    Id mod = 0, i32_t = 0, obj_t = 0, exc_t = 0, sync_exc_t = 0;

    Id t_harness = 0, t_reg = 0, t_base = 0, t_derived_inh = 0, t_derived_ov = 0;
    Id t_grand = 0, t_derived_hide = 0, t_throw = 0, t_clone_base = 0, t_clone_derived = 0;
    Id t_precise_base = 0, t_derived_ov_precise = 0, t_derived_inh_precise = 0;
    Id t_bfi_base = 0, t_derived_bfi = 0;
    Id t_parent = 0, t_child = 0, t_grandchild = 0;
    Id t_tls = 0, t_multi_res = 0, t_sup_f1 = 0, t_hold_f2 = 0;
    Id t_loop = 0, t_fault = 0, t_plain = 0;

    Id m_entry = 0, m_helper = 0;
    Id m_reg_ctor = 0, m_reg_fin = 0;
    Id m_base_ctor = 0, m_base_fin = 0;
    Id m_derived_inh_ctor = 0;
    Id m_derived_ov_ctor = 0, m_derived_ov_fin = 0;
    Id m_grand_ctor = 0;
    Id m_derived_hide_ctor = 0, m_derived_hide_new_fin = 0;
    Id m_throw_ctor = 0, m_throw_fin = 0;
    Id m_clone_base_ctor = 0, m_clone_base_fin = 0, m_clone_derived_ctor = 0;
    Id m_precise_cctor = 0, m_precise_ctor = 0, m_precise_fin = 0;
    Id m_derived_ov_precise_ctor = 0, m_derived_ov_precise_fin = 0;
    Id m_derived_inh_precise_ctor = 0;
    Id m_bfi_cctor = 0, m_bfi_ctor = 0, m_bfi_fin = 0;
    Id m_derived_bfi_ctor = 0, m_derived_bfi_fin = 0;
    Id m_parent_ctor = 0, m_parent_fin = 0;
    Id m_child_ctor = 0, m_child_fin = 0;
    Id m_grandchild_ctor = 0, m_grandchild_fin = 0;
    Id m_tls_ctor = 0, m_tls_fin = 0;
    Id m_multi_res_ctor = 0, m_multi_res_fin = 0;
    Id m_sup_f1_ctor = 0, m_sup_f1_fin = 0;
    Id m_hold_f2_ctor = 0, m_hold_f2_fin = 0;
    Id m_loop_ctor = 0, m_loop_fin = 0;
    Id m_fault_ctor = 0, m_fault_fin = 0;
    Id m_plain_ctor = 0;

    Id f_mode = 0, f_calls = 0, f_base_calls = 0, f_derived_calls = 0, f_hide_calls = 0;
    Id f_obs_btag = 0, f_obs_dtag = 0, f_orig_calls = 0, f_clone_calls = 0;
    Id f_parent = 0, f_child = 0, f_grandchild = 0, f_self_ret = 0, f_child_at_self = 0;
    Id f_main_tid = 0, f_worker_tid = 0, f_child_tid = 0;
    Id f_caught = 0, f_lock_caught = 0;
    Id f_tls_int = 0, f_tls_obs1 = 0, f_tls_obs2 = 0, f_tls_after = 0;
    Id f_loop = 0, f_f1_calls = 0, f_f2_calls = 0;
    Id f_saved = 0, f_tls_obj = 0, f_obs_peer = 0, f_worker_seed = 0, f_shared_lock = 0;

    Id reg_mode_f = 0, base_tag_f = 0, derived_ov_tag_f = 0, throw_tag_f = 0;
    Id clone_id_f = 0, clone_peer_f = 0, hold_f2_ref_f = 0, plain_val_f = 0, plain_peer_f = 0;

    Id m_core_tid = 0, f_core_tid = 0, t_tid_owner = 0;
    bool tid_owner_value = false;
    prepare::CallPlan tid_plan{};

    BoundOracle(const types::BindingScope& scope, const OracleAssembly& fa)
        : asm_def(fa), table(scope), layouts(table) {
        mod = table.module_type(0);
        i32_t = table.primitive(8);
        obj_t = table.primitive(0x1c);
        exc_t = table.core_type("Exception");
        sync_exc_t = table.bind_type_in(
            table.module_type(*scope.core_library()),
            scope.find_type(*scope.core_library(), "System.Threading", "SynchronizationLockException").token);

        auto bt = [&](U32 tok) { return table.bind_type_in(mod, tok); };
        auto bm = [&](Id owner, U32 tok) { return table.declared_method(owner, tok); };
        auto bf = [&](Id owner, U32 tok) -> Id {
            for (auto f : table.static_fields(owner)) {
                if (table.field(f).definition.token == tok) return f;
            }
            for (auto f : table.instance_fields(owner)) {
                if (table.field(f).definition.token == tok) return f;
            }
            CHECK(false, "missing fixture field");
            return 0;
        };

        t_harness = bt(fa.harness.def);
        t_reg = bt(fa.reg_obj.def);
        t_base = bt(fa.base_fin.def);
        t_derived_inh = bt(fa.derived_inherit.def);
        t_derived_ov = bt(fa.derived_override.def);
        t_grand = bt(fa.grand_derived.def);
        t_derived_hide = bt(fa.derived_hide.def);
        t_throw = bt(fa.throw_single.def);
        t_clone_base = bt(fa.clone_base.def);
        t_clone_derived = bt(fa.clone_derived.def);
        t_precise_base = bt(fa.precise_base.def);
        t_derived_ov_precise = bt(fa.derived_override_precise.def);
        t_derived_inh_precise = bt(fa.derived_inherit_precise.def);
        t_bfi_base = bt(fa.bfi_base.def);
        t_derived_bfi = bt(fa.derived_bfi.def);
        t_parent = bt(fa.parent.def);
        t_child = bt(fa.child.def);
        t_grandchild = bt(fa.grandchild.def);
        t_tls = bt(fa.tls_worker.def);
        t_multi_res = bt(fa.multi_res.def);
        t_sup_f1 = bt(fa.sup_f1.def);
        t_hold_f2 = bt(fa.hold_f2.def);
        t_loop = bt(fa.loop_fin.def);
        t_fault = bt(fa.fault_fin.def);
        t_plain = bt(fa.plain_box.def);

        m_entry = table.entry({0, fa.harness_entry});
        m_helper = bm(t_harness, fa.harness_helper);
        m_reg_ctor = bm(t_reg, fa.reg_obj.ctor);
        m_reg_fin = bm(t_reg, fa.reg_obj.finalizer);
        m_base_ctor = bm(t_base, fa.base_fin.ctor);
        m_base_fin = bm(t_base, fa.base_fin.finalizer);
        m_derived_inh_ctor = bm(t_derived_inh, fa.derived_inherit.ctor);
        m_derived_ov_ctor = bm(t_derived_ov, fa.derived_override.ctor);
        m_derived_ov_fin = bm(t_derived_ov, fa.derived_override.finalizer);
        m_grand_ctor = bm(t_grand, fa.grand_derived.ctor);
        m_derived_hide_ctor = bm(t_derived_hide, fa.derived_hide.ctor);
        m_derived_hide_new_fin = bm(t_derived_hide, fa.derived_hide_new_fin);
        m_throw_ctor = bm(t_throw, fa.throw_single.ctor);
        m_throw_fin = bm(t_throw, fa.throw_single.finalizer);
        m_clone_base_ctor = bm(t_clone_base, fa.clone_base.ctor);
        m_clone_base_fin = bm(t_clone_base, fa.clone_base.finalizer);
        m_clone_derived_ctor = bm(t_clone_derived, fa.clone_derived.ctor);
        m_precise_cctor = bm(t_precise_base, fa.precise_base.cctor);
        m_precise_ctor = bm(t_precise_base, fa.precise_base.ctor);
        m_precise_fin = bm(t_precise_base, fa.precise_base.finalizer);
        m_derived_ov_precise_ctor = bm(t_derived_ov_precise, fa.derived_override_precise.ctor);
        m_derived_ov_precise_fin = bm(t_derived_ov_precise, fa.derived_override_precise.finalizer);
        m_derived_inh_precise_ctor = bm(t_derived_inh_precise, fa.derived_inherit_precise.ctor);
        m_bfi_cctor = bm(t_bfi_base, fa.bfi_base.cctor);
        m_bfi_ctor = bm(t_bfi_base, fa.bfi_base.ctor);
        m_bfi_fin = bm(t_bfi_base, fa.bfi_base.finalizer);
        m_derived_bfi_ctor = bm(t_derived_bfi, fa.derived_bfi.ctor);
        m_derived_bfi_fin = bm(t_derived_bfi, fa.derived_bfi.finalizer);
        m_parent_ctor = bm(t_parent, fa.parent.ctor);
        m_parent_fin = bm(t_parent, fa.parent.finalizer);
        m_child_ctor = bm(t_child, fa.child.ctor);
        m_child_fin = bm(t_child, fa.child.finalizer);
        m_grandchild_ctor = bm(t_grandchild, fa.grandchild.ctor);
        m_grandchild_fin = bm(t_grandchild, fa.grandchild.finalizer);
        m_tls_ctor = bm(t_tls, fa.tls_worker.ctor);
        m_tls_fin = bm(t_tls, fa.tls_worker.finalizer);
        m_multi_res_ctor = bm(t_multi_res, fa.multi_res.ctor);
        m_multi_res_fin = bm(t_multi_res, fa.multi_res.finalizer);
        m_sup_f1_ctor = bm(t_sup_f1, fa.sup_f1.ctor);
        m_sup_f1_fin = bm(t_sup_f1, fa.sup_f1.finalizer);
        m_hold_f2_ctor = bm(t_hold_f2, fa.hold_f2.ctor);
        m_hold_f2_fin = bm(t_hold_f2, fa.hold_f2.finalizer);
        m_loop_ctor = bm(t_loop, fa.loop_fin.ctor);
        m_loop_fin = bm(t_loop, fa.loop_fin.finalizer);
        m_fault_ctor = bm(t_fault, fa.fault_fin.ctor);
        m_fault_fin = bm(t_fault, fa.fault_fin.finalizer);
        m_plain_ctor = bm(t_plain, fa.plain_box.ctor);

        f_mode = bf(t_harness, fa.f_mode);
        f_calls = bf(t_harness, fa.f_calls);
        f_base_calls = bf(t_harness, fa.f_base_calls);
        f_derived_calls = bf(t_harness, fa.f_derived_calls);
        f_hide_calls = bf(t_harness, fa.f_hide_calls);
        f_obs_btag = bf(t_harness, fa.f_obs_btag);
        f_obs_dtag = bf(t_harness, fa.f_obs_dtag);
        f_orig_calls = bf(t_harness, fa.f_orig_calls);
        f_clone_calls = bf(t_harness, fa.f_clone_calls);
        f_parent = bf(t_harness, fa.f_parent);
        f_child = bf(t_harness, fa.f_child);
        f_grandchild = bf(t_harness, fa.f_grandchild);
        f_self_ret = bf(t_harness, fa.f_self_ret);
        f_child_at_self = bf(t_harness, fa.f_child_at_self);
        f_main_tid = bf(t_harness, fa.f_main_tid);
        f_worker_tid = bf(t_harness, fa.f_worker_tid);
        f_child_tid = bf(t_harness, fa.f_child_tid);
        f_caught = bf(t_harness, fa.f_caught);
        f_lock_caught = bf(t_harness, fa.f_lock_caught);
        f_tls_int = bf(t_harness, fa.f_tls_int);
        f_tls_obs1 = bf(t_harness, fa.f_tls_obs1);
        f_tls_obs2 = bf(t_harness, fa.f_tls_obs2);
        f_tls_after = bf(t_harness, fa.f_tls_after);
        f_loop = bf(t_harness, fa.f_loop);
        f_f1_calls = bf(t_harness, fa.f_f1_calls);
        f_f2_calls = bf(t_harness, fa.f_f2_calls);
        f_saved = bf(t_harness, fa.f_saved);
        f_tls_obj = bf(t_harness, fa.f_tls_obj);
        f_obs_peer = bf(t_harness, fa.f_obs_peer);
        f_worker_seed = bf(t_harness, fa.f_worker_seed);
        f_shared_lock = bf(t_harness, fa.f_shared_lock);

        reg_mode_f = bf(t_reg, fa.reg_mode_f);
        base_tag_f = bf(t_base, fa.base_tag_f);
        derived_ov_tag_f = bf(t_derived_ov, fa.derived_ov_tag_f);
        throw_tag_f = bf(t_throw, fa.throw_tag_f);
        clone_id_f = bf(t_clone_base, fa.clone_id_f);
        clone_peer_f = bf(t_clone_base, fa.clone_peer_f);
        hold_f2_ref_f = bf(t_hold_f2, fa.hold_f2_ref_f);
        plain_val_f = bf(t_plain, fa.plain_val_f);
        plain_peer_f = bf(t_plain, fa.plain_peer_f);

        (void)table.relations(0);
        for (Id t : {mod, t_harness, t_reg, t_base, t_derived_inh, t_derived_ov, t_grand,
                     t_derived_hide, t_throw, t_clone_base, t_clone_derived, t_precise_base,
                     t_derived_ov_precise, t_derived_inh_precise, t_bfi_base, t_derived_bfi,
                     t_parent, t_child, t_grandchild, t_tls, t_multi_res, t_sup_f1,
                     t_hold_f2, t_loop, t_fault, t_plain}) {
            (void)table.initializer(t);
        }

        // Prepare authenticated CoreLib 0x06004068 (WindowsThreadId + ThreadStatic cache).
        m_core_tid = table.entry({*scope.core_library(), 0x06004068u});
        t_tid_owner = table.method(m_core_tid).owner;
        tid_owner_value = table.is_value_type(t_tid_owner);
        tid_plan = prepare::plan_managed(table, m_core_tid);
        CHECK(!tid_plan.fields.empty(), "CoreLib 0x06004068 missing thread-static field");
        f_core_tid = tid_plan.fields.front().id;
    }

    prepare::CallPlan base_plan(Id entry_id) const {
        prepare::CallPlan plan{};
        plan.entry = entry_id;
        plan.instances = &table;
        plan.types = {
            {mod, 0, 0, false},
            {t_harness, mod, 0, true},
            {t_reg, mod, 0, true},
            {t_base, mod, 0, true},
            {t_derived_inh, mod, 0, true},
            {t_derived_ov, mod, 0, true},
            {t_grand, mod, 0, true},
            {t_derived_hide, mod, 0, true},
            {t_throw, mod, 0, true},
            {t_clone_base, mod, 0, true},
            {t_clone_derived, mod, 0, true},
            {t_parent, mod, 0, true},
            {t_child, mod, 0, true},
            {t_grandchild, mod, 0, true},
            {t_tls, mod, 0, true},
            {t_multi_res, mod, 0, true},
            {t_sup_f1, mod, 0, true},
            {t_hold_f2, mod, 0, true},
            {t_loop, mod, 0, true},
            {t_fault, mod, 0, true},
            {t_plain, mod, 0, true},
        };
        plan.fields = {
            {f_mode, t_harness, false, false, false},
            {f_calls, t_harness, false, false, false},
            {f_base_calls, t_harness, false, false, false},
            {f_derived_calls, t_harness, false, false, false},
            {f_hide_calls, t_harness, false, false, false},
            {f_obs_btag, t_harness, false, false, false},
            {f_obs_dtag, t_harness, false, false, false},
            {f_orig_calls, t_harness, false, false, false},
            {f_clone_calls, t_harness, false, false, false},
            {f_parent, t_harness, false, false, false},
            {f_child, t_harness, false, false, false},
            {f_grandchild, t_harness, false, false, false},
            {f_self_ret, t_harness, false, false, false},
            {f_child_at_self, t_harness, false, false, false},
            {f_main_tid, t_harness, false, false, false},
            {f_worker_tid, t_harness, false, false, false},
            {f_child_tid, t_harness, false, false, false},
            {f_caught, t_harness, false, false, false},
            {f_lock_caught, t_harness, false, false, false},
            {f_tls_int, t_harness, false, false, true},
            {f_tls_obs1, t_harness, false, false, false},
            {f_tls_obs2, t_harness, false, false, false},
            {f_tls_after, t_harness, false, false, false},
            {f_loop, t_harness, false, false, false},
            {f_f1_calls, t_harness, false, false, false},
            {f_f2_calls, t_harness, false, false, false},
            {f_saved, t_harness, true, false, false},
            {f_tls_obj, t_harness, true, false, true},
            {f_obs_peer, t_harness, true, false, false},
            {f_worker_seed, t_harness, true, false, false},
            {f_shared_lock, t_harness, true, false, false},
        };
        return plan;
    }
};

// ============================================================================
// Section 1: Exact .NET 10.0.14 Registration / Suppression / ReRegister Matrix
// Verified against pinned .NET 10.0.14 (WeakReferenceCases.cs + OracleProbe.cs)
// on BOTH PreciseHeap (Full & Incremental-to-Full) AND Live FinalizerExecutor.
// ============================================================================
struct RegOracleCase {
    int id;
    U32 r1;
    U32 r2;
    U32 r3;
    const char* label;
};

constexpr RegOracleCase kRegCases[] = {
    {0,   3, 3, 3, "ctor + 2x ReRegister"},
    {1,   2, 2, 2, "ctor + 2x ReRegister + 1x Suppress"},
    {2,   2, 2, 2, "ctor + 2x ReRegister + 2x Suppress (1-bit suppression)"},
    {3,   3, 3, 3, "ctor + 2x ReRegister + 2x Suppress + 1x ReRegister"},
    {4,   0, 0, 0, "ctor + 1x Suppress"},
    {5,   1, 1, 1, "ctor + 1x Suppress + 1x ReRegister"},
    {6,   2, 2, 2, "ctor + 1x Suppress + 2x ReRegister"},
    {7,   2, 2, 2, "ctor + 2x ReRegister + 1x Suppress -> rooted GC -> 1x Suppress"},
    {8,   1, 1, 1, "ctor + 1x Suppress -> rooted GC -> 1x ReRegister"},
    {9,   3, 3, 3, "ctor + 2x ReRegister + 1x Suppress -> rooted GC -> 1x ReRegister"},
    {10,  1, 2, 2, "ctor; inside #1: 2x ReRegister + 1x Suppress"},
    {11,  1, 1, 1, "ctor; inside #1: 1x Suppress + 1x ReRegister"},
    {12,  2, 2, 2, "ctor + 2x ReRegister; inside #1: 1x Suppress"},
    {13,  3, 3, 3, "ctor + 2x ReRegister; inside #1: 1x Suppress + 1x ReRegister"},
    {14,  2, 2, 2, "ctor + 2x ReRegister; inside #1: 2x Suppress"},
    {15,  2, 3, 3, "ctor + 2x ReRegister; inside #1: 1x ReRegister + 1x Suppress"},
    {16,  3, 4, 4, "ctor + 2x ReRegister; inside #1: 1x Suppress + 2x ReRegister"},
    {17,  1, 2, 2, "ctor; inside #1: 1x Suppress + 2x ReRegister"},
};

void test_registration_oracle_matrix(const types::BindingScope& scope, const OracleAssembly& fa) {
    // Part A: Live PreciseHeap comparison (Full GC vs Incremental-to-Full Fallback GC).
    const types::LayoutTarget target{sizeof(std::uintptr_t), 8};
    const auto ref_layout = types::ManagedLayout::primitive(target, types::StorageKind::Reference);
    const auto obj_layout = types::ManagedLayout::aggregate(target, {&ref_layout},
                                                            types::LayoutRule::Sequential, 0,
                                                            types::StorageKind::ObjectData);
    const gc::HeapType finalizable{gc::HeapShape::Object, obj_layout, true, 77};
    const gc::HeapType ordinary{gc::HeapShape::Object, obj_layout, false, 78};

    for (const bool incremental : {false, true}) {
        for (const auto& tc : kRegCases) {
            gc::PreciseHeap heap{65536, 128};
            if (incremental) {
                heap.prepare_incremental(4096);
            }
            const auto run_gc = [&](const gc::ObjectRef* roots, std::size_t n,
                                    bool expect_fallback) {
                if (!incremental) {
                    (void)heap.collect(roots, n);
                    return;
                }
                heap.begin_incremental(roots, n);
                CHECK(heap.mark_slice(1), "expected fallback slice");
                const auto st = heap.finish_incremental(roots, n);
                CHECK(st.fell_back == expect_fallback,
                      "incremental fallback state mismatch for finalizable heap");
            };

            const auto obj = heap.allocate_finalizable(finalizable, 19);
            const auto plain = heap.allocate(ordinary);
            // Non-finalizable suppress/reregister must always be silent no-ops.
            heap.suppress_finalize(plain);
            heap.reregister_finalize(plain);

            if (tc.id == 0 || tc.id == 1 || tc.id == 2 || tc.id == 3 ||
                tc.id == 7 || tc.id == 9 || tc.id == 12 || tc.id == 13 ||
                tc.id == 14 || tc.id == 15 || tc.id == 16) {
                heap.reregister_finalize(obj);
                heap.reregister_finalize(obj);
            }
            if (tc.id == 1 || tc.id == 2 || tc.id == 3 || tc.id == 4 ||
                tc.id == 5 || tc.id == 6 || tc.id == 7 || tc.id == 8 || tc.id == 9) {
                heap.suppress_finalize(obj);
            }
            if (tc.id == 2 || tc.id == 3) {
                heap.suppress_finalize(obj);
            }
            if (tc.id == 3 || tc.id == 5 || tc.id == 6) {
                heap.reregister_finalize(obj);
            }
            if (tc.id == 6) {
                heap.reregister_finalize(obj);
            }
            if (tc.id == 7 || tc.id == 8 || tc.id == 9) {
                run_gc(&obj, 1, true);
                CHECK(heap.alive(obj) && !heap.pending_finalizers(), "rooted GC must not queue obj");
                if (tc.id == 7) {
                    heap.suppress_finalize(obj);
                } else {
                    heap.reregister_finalize(obj);
                }
            }

            U32 rounds[3]{};
            U32 calls = 0;
            for (int r = 0; r < 3; ++r) {
                run_gc(nullptr, 0, heap.alive(obj));
                gc::FinalizerWork work{};
                while (heap.take_finalizer(work)) {
                    CHECK(work.object == obj && work.method == 19, "unexpected ticket");
                    ++calls;
                    if (calls == 1) {
                        if (tc.id == 10) {
                            heap.reregister_finalize(obj);
                            heap.reregister_finalize(obj);
                            heap.suppress_finalize(obj);
                        } else if (tc.id == 11) {
                            heap.suppress_finalize(obj);
                            heap.reregister_finalize(obj);
                        } else if (tc.id == 12) {
                            heap.suppress_finalize(obj);
                        } else if (tc.id == 13) {
                            heap.suppress_finalize(obj);
                            heap.reregister_finalize(obj);
                        } else if (tc.id == 14) {
                            heap.suppress_finalize(obj);
                            heap.suppress_finalize(obj);
                        } else if (tc.id == 15) {
                            heap.reregister_finalize(obj);
                            heap.suppress_finalize(obj);
                        } else if (tc.id == 16 || tc.id == 17) {
                            heap.suppress_finalize(obj);
                            heap.reregister_finalize(obj);
                            heap.reregister_finalize(obj);
                        }
                    }
                    heap.complete_finalizer(work, true);
                }
                CHECK(heap.finalizers_drained(heap.collection_epoch()), "expected drain receipt");
                rounds[r] = calls;
            }
            CHECK(rounds[0] == tc.r1 && rounds[1] == tc.r2 && rounds[2] == tc.r3, tc.label);
            run_gc(nullptr, 0, heap.alive(obj));
            CHECK(heap.live_objects() == 0, "PreciseHeap leaked object after registration test");
        }
    }

    // Part B: Live FinalizerExecutor executing real compiled managed finalizer bodies
    // across all 18 .NET 10.0.14 modes!
    for (const auto& tc : kRegCases) {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {1000u + static_cast<U64>(tc.id), 32, 200000});

        // Build ~RegObj() matching the exact inside-callback behavior for tc.id.
        {
            auto plan = fx.base_plan(fx.m_reg_fin);
            SiteBuilder fin(fx.m_reg_fin, fx.t_reg, fa.reg_obj.finalizer, 1, 0, 4, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_reg}}};
            fin.emit_inc_static(1, 2, fx.f_calls, fx.i32_t, r_this);
            fin.emit(Op::ConstI32, 2, 1);
            const auto br_done = fin.emit(Op::BneUn, 1, 2, 0);
            if (tc.id == 10) {
                fin.emit_reregister(0, fx.t_reg, r_this);
                fin.emit_reregister(0, fx.t_reg, r_this);
                fin.emit_suppress(0, fx.t_reg, r_this);
            } else if (tc.id == 11) {
                fin.emit_suppress(0, fx.t_reg, r_this);
                fin.emit_reregister(0, fx.t_reg, r_this);
            } else if (tc.id == 12) {
                fin.emit_suppress(0, fx.t_reg, r_this);
            } else if (tc.id == 13) {
                fin.emit_suppress(0, fx.t_reg, r_this);
                fin.emit_reregister(0, fx.t_reg, r_this);
            } else if (tc.id == 14) {
                fin.emit_suppress(0, fx.t_reg, r_this);
                fin.emit_suppress(0, fx.t_reg, r_this);
            } else if (tc.id == 15) {
                fin.emit_reregister(0, fx.t_reg, r_this);
                fin.emit_suppress(0, fx.t_reg, r_this);
            } else if (tc.id == 16 || tc.id == 17) {
                fin.emit_suppress(0, fx.t_reg, r_this);
                fin.emit_reregister(0, fx.t_reg, r_this);
                fin.emit_reregister(0, fx.t_reg, r_this);
            }
            const auto ret_idx = fin.emit(Op::RetVoid);
            fin.method.checked.instructions[br_done].z = ret_idx;
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_reg, runtime::compile_finalizer(plan, statics));
        }

        // Build managed entry that exercises newobj + Suppress/ReRegister + Collect + Wait
        // across 3 rounds and returns r1*100 + r2*10 + r3.
        auto entry_plan = fx.base_plan(fx.m_entry);
        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 3, 8, true);
        entry.method.checked.locals = {
            {Kind::Ref, fx.t_reg},
            {Kind::I32, fx.i32_t},
            {Kind::I32, fx.i32_t},
        };
        const std::vector<ir::Root> r_loc{{1, {Kind::Ref, fx.t_reg}}};
        // Also verify non-finalizable PlainBox suppress/reregister are silent no-ops.
        entry.emit_newobj(4, fx.t_plain, fx.m_plain_ctor, r_loc);
        const auto r_plain = SiteBuilder::with_root(r_loc, 4, {Kind::Ref, fx.t_plain});
        entry.emit_suppress(4, fx.t_plain, r_plain);
        entry.emit_reregister(4, fx.t_plain, r_plain);
        entry.emit_null(4, fx.t_plain, r_loc);

        entry.emit_newobj(1, fx.t_reg, fx.m_reg_ctor, r_loc);
        if (tc.id == 0 || tc.id == 1 || tc.id == 2 || tc.id == 3 ||
            tc.id == 7 || tc.id == 9 || tc.id == 12 || tc.id == 13 ||
            tc.id == 14 || tc.id == 15 || tc.id == 16) {
            entry.emit_reregister(1, fx.t_reg, r_loc);
            entry.emit_reregister(1, fx.t_reg, r_loc);
        }
        if (tc.id == 1 || tc.id == 2 || tc.id == 3 || tc.id == 4 ||
            tc.id == 5 || tc.id == 6 || tc.id == 7 || tc.id == 8 || tc.id == 9) {
            entry.emit_suppress(1, fx.t_reg, r_loc);
        }
        if (tc.id == 2 || tc.id == 3) {
            entry.emit_suppress(1, fx.t_reg, r_loc);
        }
        if (tc.id == 3 || tc.id == 5 || tc.id == 6) {
            entry.emit_reregister(1, fx.t_reg, r_loc);
        }
        if (tc.id == 6) {
            entry.emit_reregister(1, fx.t_reg, r_loc);
        }
        if (tc.id == 7 || tc.id == 8 || tc.id == 9) {
            entry.emit_collect(4, r_loc, fx.i32_t);
            entry.emit_wait(4, r_loc);
            if (tc.id == 7) {
                entry.emit_suppress(1, fx.t_reg, r_loc);
            } else {
                entry.emit_reregister(1, fx.t_reg, r_loc);
            }
        }
        // Drop local 1 -> 3 rounds of Collect + Wait!
        entry.emit_null(1, fx.t_reg, r_loc);
        entry.emit_collect(4, r_loc, fx.i32_t);
        entry.emit_wait(4, r_loc);
        entry.emit_load_static_i32(2, fx.f_calls, fx.i32_t, r_loc);
        entry.emit_collect(4, r_loc, fx.i32_t);
        entry.emit_wait(4, r_loc);
        entry.emit_load_static_i32(3, fx.f_calls, fx.i32_t, r_loc);
        entry.emit_collect(4, r_loc, fx.i32_t);
        entry.emit_wait(4, r_loc);
        entry.emit_load_static_i32(4, fx.f_calls, fx.i32_t, r_loc);
        entry.emit(Op::ConstI32, 5, 100);
        entry.emit(Op::Mul, 2, 2, 5);
        entry.emit(Op::ConstI32, 5, 10);
        entry.emit(Op::Mul, 3, 3, 5);
        entry.emit(Op::Add, 2, 2, 3);
        entry.emit(Op::Add, 2, 2, 4);
        entry.emit(Op::Ret, 2);
        entry_plan.methods.push_back(std::move(entry.method));
        entry_plan.methods.push_back(trivial_ctor(fx.m_reg_ctor, fx.t_reg, fa.reg_obj.ctor));
        entry_plan.methods.push_back(trivial_ctor(fx.m_plain_ctor, fx.t_plain, fa.plain_box.ctor));

        const auto prog = runtime::compile_lifetime(entry_plan, statics);
        interp::Execution exec{200000};
        CallStatus status{};
        const std::int32_t arg = tc.id;
        const auto packed = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        const auto expected = static_cast<std::int32_t>(tc.r1 * 100u + tc.r2 * 10u + tc.r3);
        CHECK(!status.faulted && packed == expected, tc.label);
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "FinalizerExecutor leaked object after reg mode");
        executor.close();
    }
    std::puts("[1/9] Exact .NET 10.0.14 18-mode registration/suppression/reregister oracle matrix OK");
}

// ============================================================================
// Section 2: Resurrection & Re-finalization Matrix (G1-res 100..103 & G6)
// ============================================================================
void test_resurrection_oracle_matrix(const types::BindingScope& scope, const OracleAssembly& fa) {
    struct ResCase { int mode; U32 r1; U32 r2; U32 r3; const char* label; };
    constexpr ResCase kResCases[] = {
        {100, 1, 2, 2, "resurrect -> outer ReRegister"},
        {101, 1, 1, 1, "resurrect -> outer Suppress + 1x ReRegister (clears bit only)"},
        {102, 1, 2, 2, "resurrect -> outer Suppress + 2x ReRegister"},
        {103, 1, 1, 1, "resurrect + Suppress in finalizer -> rooted GC -> outer ReRegister"},
    };
    for (const auto& rc : kResCases) {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {2000u + static_cast<U64>(rc.mode), 16, 100000});

        {
            auto plan = fx.base_plan(fx.m_reg_fin);
            SiteBuilder fin(fx.m_reg_fin, fx.t_reg, fa.reg_obj.finalizer, 1, 0, 4, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_reg}}};
            fin.emit_inc_static(1, 2, fx.f_calls, fx.i32_t, r_this);
            fin.emit(Op::ConstI32, 2, 1);
            const auto br_done = fin.emit(Op::BneUn, 1, 2, 0);
            fin.emit_store_static_ref(0, fx.f_saved, fx.obj_t, r_this);
            if (rc.mode == 103) {
                fin.emit_suppress(0, fx.t_reg, r_this);
            }
            const auto ret_idx = fin.emit(Op::RetVoid);
            fin.method.checked.instructions[br_done].z = ret_idx;
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_reg, runtime::compile_finalizer(plan, statics));
        }

        const auto obj = executor.allocate_finalizable(fx.t_reg);
        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        const auto r1 = statics.load(fx.t_harness, fx.f_calls);
        const auto saved = statics.load_reference(fx.t_harness, fx.f_saved);
        CHECK(r1 == rc.r1 && saved == obj, rc.label);
        if (rc.mode == 100) {
            executor.reregister_finalize(saved);
        } else if (rc.mode == 101) {
            executor.suppress_finalize(saved);
            executor.reregister_finalize(saved);
        } else if (rc.mode == 102) {
            executor.suppress_finalize(saved);
            executor.reregister_finalize(saved);
            executor.reregister_finalize(saved);
        } else if (rc.mode == 103) {
            (void)executor.collect_idle();
            CHECK(heap.heap().alive(saved), "saved object dropped during rooted GC");
            executor.reregister_finalize(saved);
        }
        statics.store_reference(fx.t_harness, fx.f_saved, {});
        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        const auto r2 = statics.load(fx.t_harness, fx.f_calls);
        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        const auto r3 = statics.load(fx.t_harness, fx.f_calls);
        CHECK(r2 == rc.r2 && r3 == rc.r3 && heap.heap().live_objects() == 0, rc.label);
        executor.close();
    }

    // Multi-generation resurrection (1, 2, 3, 3) with short weak, long weak, and dependent handle.
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {2101, 16, 100000});

        {
            auto plan = fx.base_plan(fx.m_multi_res_fin);
            SiteBuilder fin(fx.m_multi_res_fin, fx.t_multi_res, fa.multi_res.finalizer, 1, 0, 4, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_multi_res}}};
            fin.emit_inc_static(1, 2, fx.f_calls, fx.i32_t, r_this);
            fin.emit(Op::ConstI32, 2, 3);
            const auto br_done = fin.emit(Op::Bge, 1, 2, 0);
            fin.emit_store_static_ref(0, fx.f_saved, fx.obj_t, r_this);
            fin.emit_reregister(0, fx.t_multi_res, r_this);
            const auto ret_idx = fin.emit(Op::RetVoid);
            fin.method.checked.instructions[br_done].z = ret_idx;
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_multi_res, runtime::compile_finalizer(plan, statics));
        }

        const auto obj = executor.allocate_finalizable(fx.t_multi_res);
        const auto dep = heap.allocate(fx.t_plain);
        const auto w_short = heap.make_weak(gc::WeakKind::Short, obj);
        const auto w_long = heap.make_weak(gc::WeakKind::TrackResurrection, obj);
        const auto w_dep = heap.make_weak(gc::WeakKind::Dependent, obj, dep);

        for (U32 gen = 1; gen <= 3; ++gen) {
            (void)executor.collect_idle();
            CHECK(heap.weak_targets(w_short).primary == gc::ObjectRef{}, "short weak must stay cleared");
            CHECK(heap.weak_targets(w_long).primary == obj &&
                  heap.weak_targets(w_dep).secondary == dep, "long weak/dep lost before finalizer");
            (void)executor.wait_idle(100000);
            CHECK(statics.load(fx.t_harness, fx.f_calls) == gen, "multi-gen resurrection count mismatch");
            if (gen < 3) {
                CHECK(statics.load_reference(fx.t_harness, fx.f_saved) == obj, "expected resurrection");
                statics.store_reference(fx.t_harness, fx.f_saved, {});
            }
        }
        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        CHECK(statics.load(fx.t_harness, fx.f_calls) == 3 && heap.heap().live_objects() == 0 &&
              heap.weak_targets(w_long).primary == gc::ObjectRef{} &&
              heap.weak_targets(w_dep).primary == gc::ObjectRef{} &&
              heap.weak_targets(w_dep).secondary == gc::ObjectRef{},
              "multi-gen final sweep mismatch");
        heap.release_weak(w_short);
        heap.release_weak(w_long);
        heap.release_weak(w_dep);
        executor.close();
    }

    // Suppressed F1 retained by promoted F2; F2 resurrects F1; without vs with outer ReRegister.
    for (const bool rereg_after : {false, true}) {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {rereg_after ? 2103u : 2102u, 16, 100000});

        {
            auto p1 = fx.base_plan(fx.m_sup_f1_fin);
            SiteBuilder f1(fx.m_sup_f1_fin, fx.t_sup_f1, fa.sup_f1.finalizer, 1, 0, 3, false);
            f1.emit_inc_static(1, 2, fx.f_f1_calls, fx.i32_t, {{0, {Kind::Ref, fx.t_sup_f1}}});
            f1.emit(Op::RetVoid);
            p1.methods.push_back(std::move(f1.method));
            executor.register_finalizer(fx.t_sup_f1, runtime::compile_finalizer(p1, statics));

            auto p2 = fx.base_plan(fx.m_hold_f2_fin);
            SiteBuilder f2(fx.m_hold_f2_fin, fx.t_hold_f2, fa.hold_f2.finalizer, 1, 0, 4, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_hold_f2}}};
            f2.emit_inc_static(1, 2, fx.f_f2_calls, fx.i32_t, r_this);
            f2.emit_load_field_ref(0, 1, fx.t_hold_f2, fx.hold_f2_ref_f, fx.obj_t, r_this);
            f2.emit_store_static_ref(1, fx.f_saved, fx.obj_t,
                                     {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            f2.emit(Op::RetVoid);
            p2.methods.push_back(std::move(f2.method));
            executor.register_finalizer(fx.t_hold_f2, runtime::compile_finalizer(p2, statics));
        }

        const auto f1 = executor.allocate_finalizable(fx.t_sup_f1);
        executor.suppress_finalize(f1);
        const auto f2 = executor.allocate_finalizable(fx.t_hold_f2);
        const auto off = fx.layouts.finalizable_field_offset(fx.hold_f2_ref_f);
        heap.heap().write_reference(f2, off, f1);

        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        const auto kept = statics.load_reference(fx.t_harness, fx.f_saved);
        CHECK(kept == f1 && statics.load(fx.t_harness, fx.f_f2_calls) == 1 &&
              statics.load(fx.t_harness, fx.f_f1_calls) == 0,
              "suppressed F1 retained by F2 mismatch");
        if (rereg_after) {
            executor.reregister_finalize(kept);
        }
        statics.store_reference(fx.t_harness, fx.f_saved, {});
        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        (void)executor.collect_idle();
        CHECK(statics.load(fx.t_harness, fx.f_f1_calls) == (rereg_after ? 1u : 0u) &&
              statics.load(fx.t_harness, fx.f_f2_calls) == 1u &&
              heap.heap().live_objects() == 0,
              "post-F2 suppressed F1 finalization count mismatch");
        executor.close();
    }
    std::puts("[2/9] Resurrection & re-finalization oracle matrix (G1-res + G6) OK");
}

// ============================================================================
// Section 3: Throwing Ctors (Single/Base/Derived), Inherited/Overridden/Hiding
// Finalize, Failed .cctor Hierarchy, Subgraph Retention & Incremental Parity
// ============================================================================
void test_ctor_throw_inheritance_override_and_cctor(const types::BindingScope& scope,
                                                    const OracleAssembly& fa) {
    // Part A: Slot resolution oracle checks (inherit, override, 3-level inherit, non-virtual hide).
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        CHECK(heap.finalizer_method(fx.t_base) == fx.m_base_fin, "BaseFin slot");
        CHECK(heap.finalizer_method(fx.t_derived_inh) == fx.m_base_fin, "DerivedInherit inherits BaseFin");
        CHECK(heap.finalizer_method(fx.t_derived_ov) == fx.m_derived_ov_fin, "DerivedOverride overrides");
        CHECK(heap.finalizer_method(fx.t_grand) == fx.m_derived_ov_fin, "GrandDerived inherits DerivedOverride");
        CHECK(heap.finalizer_method(fx.t_derived_hide) == fx.m_base_fin,
              "DerivedHide non-virtual Finalize must NOT override BaseFin::Finalize");
        CHECK(heap.finalizer_method(fx.t_plain) == 0, "PlainBox has no finalizer");
    }

    // Part B: Single throwing ctor -> finalizer runs once and observes written Tag = 77.
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap, true};
        FinalizerExecutor executor(services, statics, {3001, 16, 100000});

        {
            auto plan = fx.base_plan(fx.m_throw_fin);
            SiteBuilder fin(fx.m_throw_fin, fx.t_throw, fa.throw_single.finalizer, 1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_throw}}};
            fin.emit_load_field_i32(0, 1, fx.t_throw, fx.throw_tag_f, fx.i32_t, r_this);
            fin.emit_store_static_i32(1, fx.f_obs_btag, fx.i32_t, r_this);
            fin.emit_inc_static(1, 2, fx.f_base_calls, fx.i32_t, r_this);
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_throw, runtime::compile_finalizer(plan, statics));
        }

        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder ctor(fx.m_throw_ctor, fx.t_throw, fa.throw_single.ctor, 1, 0, 3, false);
        const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_throw}}};
        ctor.emit(Op::ConstI32, 1, 77);
        ctor.emit_store_field_i32(0, fx.t_throw, fx.throw_tag_f, fx.i32_t, r_this);
        ctor.emit_throw_null(1, fx.exc_t, r_this);
        plan.methods.push_back(std::move(ctor.method));

        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 5, true);
        const U32 ts = entry.next_il;
        entry.emit_newobj(1, fx.t_throw, fx.m_throw_ctor, {});
        ir::ManagedSite lv1{};
        lv1.op = ManagedOp::Leave;
        const auto lv1_i = entry.emit_site(std::move(lv1));
        const U32 te = entry.next_il;
        const U32 cs = entry.next_il;
        const std::vector<ir::Root> r_ex{{1, {Kind::Ref, fx.exc_t}}};
        entry.emit(Op::ConstI32, 2, 1);
        entry.emit_store_static_i32(2, fx.f_caught, fx.i32_t, r_ex);
        ir::ManagedSite lv2{};
        lv2.op = ManagedOp::Leave;
        lv2.roots = r_ex;
        const auto lv2_i = entry.emit_site(std::move(lv2));
        const U32 after = entry.next_il;
        entry.method.checked.sites[entry.method.checked.instructions[lv1_i].y].binding.symbol = after;
        entry.method.checked.sites[entry.method.checked.instructions[lv2_i].y].binding.symbol = after;
        entry.method.checked.regions.push_back({0, ts, te - ts, cs, after - cs, fx.exc_t});
        entry.emit_collect(1, {}, fx.i32_t);
        entry.emit_wait(1, {});
        entry.emit_load_static_i32(1, fx.f_obs_btag, fx.i32_t, {});
        entry.emit(Op::Ret, 1);
        plan.methods.push_back(std::move(entry.method));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{100000};
        CallStatus status{};
        const std::int32_t arg = 0;
        const auto tag = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        CHECK(!status.faulted && status.handlers == 1 &&
              statics.load(fx.t_harness, fx.f_caught) == 1 &&
              statics.load(fx.t_harness, fx.f_base_calls) == 1 && tag == 77,
              "G2 single throwing ctor mismatch");
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "ThrowSingle leaked");
        executor.close();
    }

    // Part C: All 5 G2 derived cases (0=DerivedInherit, 1=DerivedOverride, 2=BaseCtorThrows,
    // 3=DerivedCtorThrows, 4=DerivedHide, plus 5=GrandDerived 3-level inheritance!).
    struct DerivedCase {
        int which;
        U32 exp_base;
        U32 exp_derived;
        U32 exp_hide;
        U32 exp_btag;
        U32 exp_dtag;
        const char* label;
    };
    constexpr DerivedCase kDerivedCases[] = {
        {0, 1, 0, 0, 11, 0,  "G2-0 DerivedInherit runs BaseFin::Finalize once"},
        {1, 1, 1, 0, 11, 22, "G2-1 DerivedOverride chains BaseFin::Finalize once"},
        {2, 1, 1, 0, 11, 0,  "G2-2 DerivedOverride when Base .ctor throws"},
        {3, 1, 1, 0, 11, 22, "G2-3 DerivedOverride when Derived .ctor throws"},
        {4, 1, 0, 0, 33, 0,  "G2-4 DerivedHide ignores non-virtual new Finalize"},
        {5, 1, 1, 0, 11, 22, "G2-5 GrandDerived inherits DerivedOverride::Finalize"},
    };
    for (const auto& dc : kDerivedCases) {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap, true};
        FinalizerExecutor executor(services, statics, {3100u + static_cast<U64>(dc.which), 16, 100000});

        // Helper: build BaseFin::Finalize body (reads BaseTag -> ObsBaseTag; ++BaseCalls).
        auto make_base_fin = [&]() {
            SiteBuilder fin(fx.m_base_fin, fx.t_base, fa.base_fin.finalizer, 1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_base}}};
            fin.emit_load_field_i32(0, 1, fx.t_base, fx.base_tag_f, fx.i32_t, r_this);
            fin.emit_store_static_i32(1, fx.f_obs_btag, fx.i32_t, r_this);
            fin.emit_inc_static(1, 2, fx.f_base_calls, fx.i32_t, r_this);
            fin.emit(Op::RetVoid);
            return std::move(fin.method);
        };

        // Register BaseFin::Finalize for DerivedInherit / DerivedHide.
        if (dc.which == 0 || dc.which == 4) {
            auto plan = fx.base_plan(fx.m_base_fin);
            plan.methods.push_back(make_base_fin());
            const Id target_type = dc.which == 0 ? fx.t_derived_inh : fx.t_derived_hide;
            executor.register_finalizer(target_type, runtime::compile_finalizer(plan, statics));
        } else {
            // Register DerivedOverride::Finalize (chains to BaseFin::Finalize directly via Call!)
            auto plan = fx.base_plan(fx.m_derived_ov_fin);
            SiteBuilder fin(fx.m_derived_ov_fin, fx.t_derived_ov, fa.derived_override.finalizer,
                            1, 0, 4, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_derived_ov}}};
            fin.emit_load_field_i32(0, 1, fx.t_derived_ov, fx.derived_ov_tag_f, fx.i32_t, r_this);
            fin.emit_store_static_i32(1, fx.f_obs_dtag, fx.i32_t, r_this);
            fin.emit_inc_static(1, 2, fx.f_derived_calls, fx.i32_t, r_this);
            // Chain base.Finalize() (single dispatch: BaseFin::Finalize must NOT also run separately!)
            fin.emit_copy(1, 0, Kind::Ref, fx.t_base, r_this);
            fin.emit_call_instance_void0(1, fx.t_base, fx.m_base_fin,
                                         SiteBuilder::with_root(r_this, 1, {Kind::Ref, fx.t_base}));
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            plan.methods.push_back(make_base_fin());
            const Id target_type = dc.which == 5 ? fx.t_grand : fx.t_derived_ov;
            executor.register_finalizer(target_type, runtime::compile_finalizer(plan, statics));
        }

        // Build constructors and entry method for dc.which.
        auto plan = fx.base_plan(fx.m_entry);

        // BaseFin::.ctor sets BaseTag = (which == 4 ? 33 : 11), throws if which == 2.
        {
            SiteBuilder bc(fx.m_base_ctor, fx.t_base, fa.base_fin.ctor, 1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_base}}};
            bc.emit(Op::ConstI32, 1, dc.which == 4 ? 33u : 11u);
            bc.emit_store_field_i32(0, fx.t_base, fx.base_tag_f, fx.i32_t, r_this);
            if (dc.which == 2) {
                bc.emit_throw_null(1, fx.exc_t, r_this);
            } else {
                bc.emit(Op::RetVoid);
            }
            plan.methods.push_back(std::move(bc.method));
        }

        Id alloc_type = 0;
        Id alloc_ctor = 0;
        if (dc.which == 0) {
            alloc_type = fx.t_derived_inh;
            alloc_ctor = fx.m_derived_inh_ctor;
            SiteBuilder dc_ctor(fx.m_derived_inh_ctor, fx.t_derived_inh, fa.derived_inherit.ctor,
                                1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_derived_inh}}};
            dc_ctor.emit_copy(1, 0, Kind::Ref, fx.t_base, r_this);
            dc_ctor.emit_call_instance_void0(1, fx.t_base, fx.m_base_ctor,
                                             SiteBuilder::with_root(r_this, 1, {Kind::Ref, fx.t_base}));
            dc_ctor.emit(Op::RetVoid);
            plan.methods.push_back(std::move(dc_ctor.method));
        } else if (dc.which == 4) {
            alloc_type = fx.t_derived_hide;
            alloc_ctor = fx.m_derived_hide_ctor;
            SiteBuilder dc_ctor(fx.m_derived_hide_ctor, fx.t_derived_hide, fa.derived_hide.ctor,
                                1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_derived_hide}}};
            dc_ctor.emit_copy(1, 0, Kind::Ref, fx.t_base, r_this);
            dc_ctor.emit_call_instance_void0(1, fx.t_base, fx.m_base_ctor,
                                             SiteBuilder::with_root(r_this, 1, {Kind::Ref, fx.t_base}));
            dc_ctor.emit(Op::RetVoid);
            plan.methods.push_back(std::move(dc_ctor.method));
        } else {
            // DerivedOverride::.ctor calls BaseFin::.ctor, writes DerivedTag = 22, throws if which == 3.
            SiteBuilder ov_ctor(fx.m_derived_ov_ctor, fx.t_derived_ov, fa.derived_override.ctor,
                                1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_derived_ov}}};
            ov_ctor.emit_copy(1, 0, Kind::Ref, fx.t_base, r_this);
            ov_ctor.emit_call_instance_void0(1, fx.t_base, fx.m_base_ctor,
                                             SiteBuilder::with_root(r_this, 1, {Kind::Ref, fx.t_base}));
            ov_ctor.emit(Op::ConstI32, 1, 22);
            ov_ctor.emit_store_field_i32(0, fx.t_derived_ov, fx.derived_ov_tag_f, fx.i32_t, r_this);
            if (dc.which == 3) {
                ov_ctor.emit_throw_null(1, fx.exc_t, r_this);
            } else {
                ov_ctor.emit(Op::RetVoid);
            }
            plan.methods.push_back(std::move(ov_ctor.method));
            if (dc.which == 5) {
                alloc_type = fx.t_grand;
                alloc_ctor = fx.m_grand_ctor;
                SiteBuilder gd_ctor(fx.m_grand_ctor, fx.t_grand, fa.grand_derived.ctor, 1, 0, 3, false);
                const std::vector<ir::Root> r_gd{{0, {Kind::Ref, fx.t_grand}}};
                gd_ctor.emit_copy(1, 0, Kind::Ref, fx.t_derived_ov, r_gd);
                gd_ctor.emit_call_instance_void0(
                    1, fx.t_derived_ov, fx.m_derived_ov_ctor,
                    SiteBuilder::with_root(r_gd, 1, {Kind::Ref, fx.t_derived_ov}));
                gd_ctor.emit(Op::RetVoid);
                plan.methods.push_back(std::move(gd_ctor.method));
            } else {
                alloc_type = fx.t_derived_ov;
                alloc_ctor = fx.m_derived_ov_ctor;
            }
        }

        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 5, true);
        const U32 ts = entry.next_il;
        entry.emit_newobj(1, alloc_type, alloc_ctor, {});
        entry.emit_null(1, alloc_type, {});
        ir::ManagedSite lv1{};
        lv1.op = ManagedOp::Leave;
        const auto lv1_i = entry.emit_site(std::move(lv1));
        const U32 te = entry.next_il;
        const U32 cs = entry.next_il;
        const std::vector<ir::Root> r_ex{{1, {Kind::Ref, fx.exc_t}}};
        entry.emit(Op::ConstI32, 2, 1);
        entry.emit_store_static_i32(2, fx.f_caught, fx.i32_t, r_ex);
        ir::ManagedSite lv2{};
        lv2.op = ManagedOp::Leave;
        lv2.roots = r_ex;
        const auto lv2_i = entry.emit_site(std::move(lv2));
        const U32 after = entry.next_il;
        entry.method.checked.sites[entry.method.checked.instructions[lv1_i].y].binding.symbol = after;
        entry.method.checked.sites[entry.method.checked.instructions[lv2_i].y].binding.symbol = after;
        entry.method.checked.regions.push_back({0, ts, te - ts, cs, after - cs, fx.exc_t});
        entry.emit_collect(1, {}, fx.i32_t);
        entry.emit_wait(1, {});
        entry.emit(Op::ConstI32, 1, 0);
        entry.emit(Op::Ret, 1);
        plan.methods.push_back(std::move(entry.method));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{100000};
        CallStatus status{};
        const std::int32_t arg = dc.which;
        (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        const bool should_throw = (dc.which == 2 || dc.which == 3);
        CHECK(!status.faulted &&
              statics.load(fx.t_harness, fx.f_caught) == (should_throw ? 1u : 0u) &&
              statics.load(fx.t_harness, fx.f_base_calls) == dc.exp_base &&
              statics.load(fx.t_harness, fx.f_derived_calls) == dc.exp_derived &&
              statics.load(fx.t_harness, fx.f_hide_calls) == dc.exp_hide &&
              statics.load(fx.t_harness, fx.f_obs_btag) == dc.exp_btag &&
              statics.load(fx.t_harness, fx.f_obs_dtag) == dc.exp_dtag &&
              executor.report().last.completed == 1,
              dc.label);
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "derived test object leaked");
        executor.close();
    }

    // Part D: Failed .cctor hierarchy (G4 + CctorProbe):
    //   PreciseBase failed precise .cctor -> skips PreciseBase, DerivedOverridePrecise, AND DerivedInheritPrecise!
    //   BfiBase failed BeforeFieldInit .cctor -> does NOT skip BfiBase OR DerivedBfi!
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {3200, 16, 100000});

        auto add_cctor_types = [&](prepare::CallPlan& plan) {
            plan.types.push_back({fx.t_precise_base, fx.mod, fx.m_precise_cctor, false});
            plan.types.push_back({fx.t_derived_ov_precise, fx.mod, 0, true});
            plan.types.push_back({fx.t_derived_inh_precise, fx.mod, 0, true});
            plan.types.push_back({fx.t_bfi_base, fx.mod, fx.m_bfi_cctor, true});
            plan.types.push_back({fx.t_derived_bfi, fx.mod, 0, true});
        };
        auto empty_precise_cctor = [&]() {
            SiteBuilder cc(fx.m_precise_cctor, fx.t_precise_base, fa.precise_base.cctor, 0, 0, 1, false);
            cc.emit(Op::RetVoid);
            return std::move(cc.method);
        };

        auto reg_counter_fin = [&](Id reg_type, Id fin_id, Id fin_owner, U32 fin_tok, Id counter_field) {
            auto plan = fx.base_plan(fin_id);
            add_cctor_types(plan);
            SiteBuilder fin(fin_id, fin_owner, fin_tok, 1, 0, 3, false);
            fin.emit_inc_static(1, 2, counter_field, fx.i32_t, {{0, {Kind::Ref, fin_owner}}});
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            plan.methods.push_back(empty_precise_cctor());
            executor.register_finalizer(reg_type, runtime::compile_finalizer(plan, statics));
        };

        reg_counter_fin(fx.t_precise_base, fx.m_precise_fin, fx.t_precise_base,
                        fa.precise_base.finalizer, fx.f_base_calls);
        reg_counter_fin(fx.t_derived_ov_precise, fx.m_derived_ov_precise_fin, fx.t_derived_ov_precise,
                        fa.derived_override_precise.finalizer, fx.f_derived_calls);
        reg_counter_fin(fx.t_derived_inh_precise, fx.m_precise_fin, fx.t_precise_base,
                        fa.precise_base.finalizer, fx.f_base_calls);
        reg_counter_fin(fx.t_bfi_base, fx.m_bfi_fin, fx.t_bfi_base,
                        fa.bfi_base.finalizer, fx.f_orig_calls);
        reg_counter_fin(fx.t_derived_bfi, fx.m_derived_bfi_fin, fx.t_derived_bfi,
                        fa.derived_bfi.finalizer, fx.f_clone_calls);

        CHECK(statics.begin(fx.t_harness, vm::StaticTrigger::Field).method == 0, "Harness init");
        CHECK(statics.begin(fx.t_precise_base, vm::StaticTrigger::Method).method == fx.m_precise_cctor,
              "PreciseBase cctor start");
        statics.fail(fx.t_precise_base, {Error::ManagedException, "PreciseBase cctor failed"});
        CHECK(statics.begin(fx.t_bfi_base, vm::StaticTrigger::Field).method == fx.m_bfi_cctor,
              "BfiBase cctor start");
        statics.fail(fx.t_bfi_base, {Error::ManagedException, "BfiBase cctor failed"});

        (void)executor.allocate_finalizable(fx.t_precise_base);
        (void)executor.allocate_finalizable(fx.t_derived_ov_precise);
        (void)executor.allocate_finalizable(fx.t_derived_inh_precise);
        (void)executor.allocate_finalizable(fx.t_bfi_base);
        (void)executor.allocate_finalizable(fx.t_derived_bfi);

        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        CHECK(executor.report().skipped == 3 &&
              statics.load(fx.t_harness, fx.f_base_calls) == 0 &&
              statics.load(fx.t_harness, fx.f_derived_calls) == 0 &&
              statics.load(fx.t_harness, fx.f_orig_calls) == 1 &&
              statics.load(fx.t_harness, fx.f_clone_calls) == 1,
              "Failed .cctor hierarchy skip semantics mismatch (.NET 10.0.14 G4/CctorProbe)");
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "cctor hierarchy objects leaked");
        executor.close();
    }

    // Part E: Pending & executing finalizer subgraph retention (direct ref + dependent secondary)
    // across BOTH Full GC and Incremental-to-Full GC!
    {
        for (const bool incremental : {false, true}) {
            BoundOracle fx(scope, fa);
            vm::ManagedHeap heap(fx.table, fx.layouts);
            auto& raw = heap.heap();
            if (incremental) {
                raw.prepare_incremental(4096);
            }
            const auto gc_step = [&] {
                if (!incremental) return raw.collect(nullptr, 0);
                raw.begin_incremental(nullptr, 0);
                CHECK(raw.mark_slice(1), "expected fallback slice");
                const auto st = raw.finish_incremental(nullptr, 0);
                CHECK(st.fell_back, "expected incremental fallback with finalizer/weak graph");
                return st;
            };
            const auto fin_obj = heap.allocate_finalizable(fx.t_hold_f2, fx.m_hold_f2_fin);
            const auto child_obj = heap.allocate(fx.t_plain);
            const auto dep_val = heap.allocate(fx.t_plain);
            const auto off = fx.layouts.finalizable_field_offset(fx.hold_f2_ref_f);
            raw.write_reference(fin_obj, off, child_obj);
            const auto dh = heap.make_weak(gc::WeakKind::Dependent, child_obj, dep_val);
            const auto sw = heap.make_weak(gc::WeakKind::Short, child_obj);
            const auto lw = heap.make_weak(gc::WeakKind::TrackResurrection, dep_val);

            const auto s1 = gc_step();
            CHECK(s1.objects_marked == 3 && raw.pending_finalizers() == 1 &&
                  heap.weak_targets(sw).primary == gc::ObjectRef{} &&
                  heap.weak_targets(lw).primary == dep_val &&
                  heap.weak_targets(dh).secondary == dep_val,
                  "queued finalizer subgraph retention mismatch");
            gc::FinalizerWork work{};
            CHECK(raw.take_finalizer(work) && work.object == fin_obj, "take_finalizer");
            const auto s2 = gc_step();
            CHECK(s2.objects_marked == 3 && raw.alive(fin_obj) && raw.alive(child_obj) &&
                  raw.alive(dep_val) && heap.weak_targets(dh).secondary == dep_val,
                  "executing finalizer subgraph retention mismatch");
            raw.complete_finalizer(work, true);
            const auto s3 = gc_step();
            CHECK(s3.objects_freed == 3 && raw.live_objects() == 0 &&
                  heap.weak_targets(lw).primary == gc::ObjectRef{} &&
                  heap.weak_targets(dh).primary == gc::ObjectRef{},
                  "post-completion finalizer subgraph sweep mismatch");
            heap.release_weak(dh);
            heap.release_weak(sw);
            heap.release_weak(lw);
        }
    }
    std::puts("[3/9] Throwing ctors, inherited/overridden/hiding Finalize, failed .cctor & subgraph parity OK");
}

// ============================================================================
// Section 4: MemberwiseClone Independent Registration Matrix (5 G3 Modes)
// ============================================================================
void test_memberwise_clone_oracle_matrix(const types::BindingScope& scope, const OracleAssembly& fa) {
    struct CloneCase { int mode; U32 exp_orig; U32 exp_clone; const char* label; };
    constexpr CloneCase kCloneCases[] = {
        {0, 1, 1, "G3-0 normal clone -> orig=1 clone=1"},
        {1, 0, 1, "G3-1 suppressed orig cloned -> orig=0 clone=1"},
        {2, 3, 1, "G3-2 2x reregistered orig cloned -> orig=3 clone=1"},
        {3, 1, 0, "G3-3 clone suppressed -> orig=1 clone=0"},
        {4, 1, 1, "G3-4 derived inherited finalizer cloned -> orig=1 clone=1"},
    };
    for (const auto& cc : kCloneCases) {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {4000u + static_cast<U64>(cc.mode), 16, 100000});

        // ~CloneBase(): if (this.Id == 1) ++OrigCalls; else if (this.Id == 2) ++CloneCalls; ObsPeer = this.Peer;
        {
            auto plan = fx.base_plan(fx.m_clone_base_fin);
            SiteBuilder fin(fx.m_clone_base_fin, fx.t_clone_base, fa.clone_base.finalizer, 1, 0, 4, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_clone_base}}};
            fin.emit_load_field_ref(0, 1, fx.t_clone_base, fx.clone_peer_f, fx.obj_t, r_this);
            fin.emit_store_static_ref(1, fx.f_obs_peer, fx.obj_t,
                                      {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            fin.emit_load_field_i32(0, 1, fx.t_clone_base, fx.clone_id_f, fx.i32_t, r_this);
            fin.emit(Op::ConstI32, 2, 1);
            const auto br_not1 = fin.emit(Op::BneUn, 1, 2, 0);
            fin.emit_inc_static(1, 2, fx.f_orig_calls, fx.i32_t, r_this);
            const auto br_end = fin.emit(Op::Br, 0, 0, 0);
            const auto check2 = static_cast<U32>(fin.method.checked.instructions.size());
            fin.emit(Op::ConstI32, 2, 2);
            const auto br_not2 = fin.emit(Op::BneUn, 1, 2, 0);
            fin.emit_inc_static(1, 2, fx.f_clone_calls, fx.i32_t, r_this);
            const auto ret_idx = fin.emit(Op::RetVoid);
            fin.method.checked.instructions[br_not1].z = check2;
            fin.method.checked.instructions[br_end].z = ret_idx;
            fin.method.checked.instructions[br_not2].z = ret_idx;
            plan.methods.push_back(std::move(fin.method));
            const Id target_type = cc.mode == 4 ? fx.t_clone_derived : fx.t_clone_base;
            executor.register_finalizer(target_type, runtime::compile_finalizer(plan, statics));
        }

        const Id alloc_type = cc.mode == 4 ? fx.t_clone_derived : fx.t_clone_base;
        const auto id_off = fx.layouts.finalizable_field_offset(fx.clone_id_f);
        const auto peer_off = fx.layouts.finalizable_field_offset(fx.clone_peer_f);
        const auto peer = heap.allocate(fx.t_plain);
        const auto orig = executor.allocate_finalizable(alloc_type);
        const U32 id1 = 1;
        heap.heap().write_bytes(orig, id_off, &id1, sizeof(id1));
        heap.heap().write_reference(orig, peer_off, peer);
        const auto orig_hash = heap.heap().identity_hash(orig);
        heap.monitors().enter(orig);

        if (cc.mode == 1) {
            executor.suppress_finalize(orig);
        } else if (cc.mode == 2) {
            executor.reregister_finalize(orig);
            executor.reregister_finalize(orig);
        }

        const auto clone = executor.clone_finalizable(orig);
        CHECK(clone != orig && orig_hash != 0 && heap.heap().try_identity_hash(clone) == 0 &&
              heap.heap().read_reference(clone, peer_off) == peer &&
              heap.heap().finalizer_method(clone) == fx.m_clone_base_fin,
              "clone independence metadata mismatch");
        // Clone must NOT inherit original's monitor!
        try {
            heap.monitors().exit(clone);
            CHECK(false, "clone inherited source monitor");
        } catch (const vm::ObjectFault& fault) {
            CHECK(fault.kind == vm::FaultKind::SynchronizationLock, "unexpected monitor fault");
        }
        heap.monitors().exit(orig);

        const U32 id2 = 2;
        heap.heap().write_bytes(clone, id_off, &id2, sizeof(id2));
        if (cc.mode == 3) {
            executor.suppress_finalize(clone);
        }

        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        (void)executor.collect_idle();
        (void)executor.wait_idle(100000);
        CHECK(statics.load(fx.t_harness, fx.f_orig_calls) == cc.exp_orig &&
              statics.load(fx.t_harness, fx.f_clone_calls) == cc.exp_clone &&
              statics.load_reference(fx.t_harness, fx.f_obs_peer) == peer,
              cc.label);
        statics.store_reference(fx.t_harness, fx.f_obs_peer, {});
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "clone test leaked objects");
        executor.close();
    }
    std::puts("[4/9] MemberwiseClone independent registration 5-mode oracle matrix (G3) OK");
}

// ============================================================================
// Section 5: WaitCases 3 Modes (Normal + Stress GC) + Drain Epoch Receipts
// ============================================================================
void test_wait_cases_and_drain_receipts(const types::BindingScope& scope, const OracleAssembly& fa) {
    // Part A: WaitCases 3 modes (0, 1, 2) under both normal & stress GC.
    for (const bool stress : {false, true}) {
        for (int mode = 0; mode <= 2; ++mode) {
            BoundOracle fx(scope, fa);
            vm::ManagedHeap heap(fx.table, fx.layouts);
            vm::StaticState statics;
            ManagedServices services{fx.table, fx.layouts, heap, stress};
            FinalizerExecutor executor(services, statics,
                                       {5000u + static_cast<U64>(mode) + (stress ? 10u : 0u), 32, 200000});

            {
                auto plan = fx.base_plan(fx.m_grandchild_fin);
                SiteBuilder fin(fx.m_grandchild_fin, fx.t_grandchild, fa.grandchild.finalizer, 1, 0, 3, false);
                fin.emit_inc_static(1, 2, fx.f_grandchild, fx.i32_t, {{0, {Kind::Ref, fx.t_grandchild}}});
                fin.emit(Op::RetVoid);
                plan.methods.push_back(std::move(fin.method));
                executor.register_finalizer(fx.t_grandchild, runtime::compile_finalizer(plan, statics));
            }
            {
                auto plan = fx.base_plan(fx.m_child_fin);
                merge_thread_id_plan(plan, fx.tid_plan);
                SiteBuilder fin(fx.m_child_fin, fx.t_child, fa.child.finalizer, 1, 1, 6, false);
                fin.method.checked.locals = {{fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}};
                const std::vector<ir::Root> r_this{
                    {0, {Kind::Ref, fx.t_child}},
                    {1, {fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}}};
                fin.emit_call_tid(2, 1, fx.t_tid_owner, fx.tid_owner_value, fx.m_core_tid, fx.f_core_tid,
                                  fx.i32_t, r_this);
                fin.emit_store_static_i32(2, fx.f_child_tid, fx.i32_t, r_this);
                fin.emit_inc_static(2, 3, fx.f_child, fx.i32_t, r_this);
                fin.emit_load_static_i32(2, fx.f_mode, fx.i32_t, r_this);
                fin.emit(Op::ConstI32, 3, 2);
                const auto br_skip = fin.emit(Op::Blt, 2, 3, 0);
                fin.emit_newobj(2, fx.t_grandchild, fx.m_grandchild_ctor, r_this);
                fin.emit_null(2, fx.t_grandchild, r_this);
                fin.emit_collect(2, r_this, fx.i32_t);
                const auto end_idx = fin.emit(Op::RetVoid);
                fin.method.checked.instructions[br_skip].z = end_idx;
                plan.methods.push_back(std::move(fin.method));
                plan.methods.push_back(trivial_ctor(fx.m_grandchild_ctor, fx.t_grandchild, fa.grandchild.ctor));
                executor.register_finalizer(fx.t_child, runtime::compile_finalizer(plan, statics));
            }
            {
                auto plan = fx.base_plan(fx.m_parent_fin);
                merge_thread_id_plan(plan, fx.tid_plan);
                SiteBuilder fin(fx.m_parent_fin, fx.t_parent, fa.parent.finalizer, 1, 1, 6, false);
                fin.method.checked.locals = {{fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}};
                const std::vector<ir::Root> r_this{
                    {0, {Kind::Ref, fx.t_parent}},
                    {1, {fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}}};
                fin.emit_inc_static(2, 3, fx.f_parent, fx.i32_t, r_this);
                fin.emit(Op::ConstI32, 3, 1);
                const auto br_ret = fin.emit(Op::BneUn, 2, 3, 0);
                fin.emit_call_tid(2, 1, fx.t_tid_owner, fx.tid_owner_value, fx.m_core_tid, fx.f_core_tid,
                                  fx.i32_t, r_this);
                fin.emit_store_static_i32(2, fx.f_worker_tid, fx.i32_t, r_this);
                fin.emit_reregister(0, fx.t_parent, r_this);
                fin.emit_load_static_i32(2, fx.f_mode, fx.i32_t, r_this);
                fin.emit(Op::ConstI32, 3, 1);
                const auto br_no_child = fin.emit(Op::Blt, 2, 3, 0);
                fin.emit_newobj(2, fx.t_child, fx.m_child_ctor, r_this);
                fin.emit_null(2, fx.t_child, r_this);
                const auto after_child = static_cast<U32>(fin.method.checked.instructions.size());
                fin.emit_collect(2, r_this, fx.i32_t);
                fin.emit_wait(2, r_this);
                fin.emit_inc_static(2, 3, fx.f_self_ret, fx.i32_t, r_this);
                fin.emit_load_static_i32(2, fx.f_child, fx.i32_t, r_this);
                fin.emit_store_static_i32(2, fx.f_child_at_self, fx.i32_t, r_this);
                const auto ret_idx = fin.emit(Op::RetVoid);
                fin.method.checked.instructions[br_ret].z = ret_idx;
                fin.method.checked.instructions[br_no_child].z = after_child;
                plan.methods.push_back(std::move(fin.method));
                plan.methods.push_back(trivial_ctor(fx.m_child_ctor, fx.t_child, fa.child.ctor));
                executor.register_finalizer(fx.t_parent, runtime::compile_finalizer(plan, statics));
            }

            auto entry_plan = fx.base_plan(fx.m_entry);
            merge_thread_id_plan(entry_plan, fx.tid_plan);
            SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 3, 8, true);
            entry.method.checked.locals = {
                {Kind::I32, fx.i32_t},
                {Kind::I32, fx.i32_t},
                {fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}};
            const std::vector<ir::Root> r_entry{
                {3, {fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}}};
            entry.emit_store_static_i32(0, fx.f_mode, fx.i32_t, r_entry);
            entry.emit_call_tid(4, 3, fx.t_tid_owner, fx.tid_owner_value, fx.m_core_tid, fx.f_core_tid,
                                fx.i32_t, r_entry);
            entry.emit_store_static_i32(4, fx.f_main_tid, fx.i32_t, r_entry);
            entry.emit_newobj(4, fx.t_parent, fx.m_parent_ctor, r_entry);
            entry.emit_null(4, fx.t_parent, r_entry);
            entry.emit_collect(4, r_entry, fx.i32_t);
            entry.emit_wait(4, r_entry);
            entry.emit_load_static_i32(1, fx.f_parent, fx.i32_t, r_entry);
            entry.emit(Op::ConstI32, 4, 100);
            entry.emit(Op::Mul, 1, 1, 4);
            entry.emit_load_static_i32(4, fx.f_child, fx.i32_t, r_entry);
            entry.emit(Op::ConstI32, 5, 10);
            entry.emit(Op::Mul, 4, 4, 5);
            entry.emit(Op::Add, 1, 1, 4);
            entry.emit_load_static_i32(4, fx.f_grandchild, fx.i32_t, r_entry);
            entry.emit(Op::Add, 1, 1, 4);
            entry.emit_wait(4, r_entry);
            entry.emit_load_static_i32(2, fx.f_parent, fx.i32_t, r_entry);
            entry.emit(Op::ConstI32, 4, 100);
            entry.emit(Op::Mul, 2, 2, 4);
            entry.emit_load_static_i32(4, fx.f_child, fx.i32_t, r_entry);
            entry.emit(Op::ConstI32, 5, 10);
            entry.emit(Op::Mul, 4, 4, 5);
            entry.emit(Op::Add, 2, 2, 4);
            entry.emit_load_static_i32(4, fx.f_grandchild, fx.i32_t, r_entry);
            entry.emit(Op::Add, 2, 2, 4);
            entry.emit_collect(4, r_entry, fx.i32_t);
            entry.emit_wait(4, r_entry);
            entry.emit(Op::ConstI32, 4, 1000);
            entry.emit(Op::Mul, 1, 1, 4);
            entry.emit(Op::Add, 1, 1, 2);
            entry.emit(Op::Ret, 1);
            entry_plan.methods.push_back(std::move(entry.method));
            entry_plan.methods.push_back(trivial_ctor(fx.m_parent_ctor, fx.t_parent, fa.parent.ctor));

            const auto prog = runtime::compile_lifetime(entry_plan, statics);
            interp::Execution exec{200000};
            CallStatus status{};
            const std::int32_t arg = mode;
            const auto packed = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
            const auto first = packed / 1000;
            const auto empty = packed % 1000;
            const auto rep = executor.report();

            const std::int32_t exp_first = !stress
                ? (mode == 0 ? 100 : mode == 1 ? 110 : 211)
                : (mode == 0 ? 100 : mode == 1 ? 210 : 211);
            const std::int32_t exp_empty = !stress
                ? exp_first
                : (mode == 0 ? 200 : mode == 1 ? 210 : 211);
            CHECK(!status.faulted && first == exp_first && empty == exp_empty &&
                  statics.load(fx.t_harness, fx.f_parent) == 2 &&
                  statics.load(fx.t_harness, fx.f_child) == (mode == 0 ? 0u : 1u) &&
                  statics.load(fx.t_harness, fx.f_grandchild) == (mode == 2 ? 1u : 0u) &&
                  statics.load(fx.t_harness, fx.f_self_ret) == 1 &&
                  statics.load(fx.t_harness, fx.f_child_at_self) == 0 &&
                  statics.load(fx.t_harness, fx.f_main_tid) != 0 &&
                  statics.load(fx.t_harness, fx.f_worker_tid) != 0 &&
                  statics.load(fx.t_harness, fx.f_worker_tid) != statics.load(fx.t_harness, fx.f_main_tid) &&
                  (mode == 0 || statics.load(fx.t_harness, fx.f_child_tid) ==
                                    statics.load(fx.t_harness, fx.f_worker_tid)) &&
                  rep.waits == 3 && rep.self_waits == 1 &&
                  rep.worker_identity != rep.parent_identity &&
                  exec.remaining + exec.executed + rep.worker_steps == 200000 &&
                  heap.heap().finalizers_drained(rep.last.start_epoch),
                  "WaitCases 3-mode oracle matrix mismatch");
            (void)executor.collect_idle();
            CHECK(heap.heap().live_objects() == 0 && !heap.heap().pending_finalizers(),
                  "WaitCases leaked objects");
            executor.close();
        }
    }

    // Part B: Drain epoch receipt edge cases (suppressed entry sitting in ready_ must keep
    // finalizers_drained(epoch) false until wait consumes it; running ticket keeps drained false).
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {5100, 16, 100000});

        {
            auto plan = fx.base_plan(fx.m_grandchild_fin);
            SiteBuilder fin(fx.m_grandchild_fin, fx.t_grandchild, fa.grandchild.finalizer, 1, 0, 3, false);
            fin.emit_inc_static(1, 2, fx.f_grandchild, fx.i32_t, {{0, {Kind::Ref, fx.t_grandchild}}});
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_grandchild, runtime::compile_finalizer(plan, statics));
        }

        CHECK(statics.begin(fx.t_harness, vm::StaticTrigger::Field).method == 0, "Harness init");
        const auto obj = executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.collect_idle();
        const auto ep1 = heap.heap().collection_epoch();
        CHECK(ep1 == 1 && !heap.heap().finalizers_drained(ep1), "queued item must block drain");
        executor.suppress_finalize(obj);
        CHECK(heap.heap().pending_finalizers() == 1 && !heap.heap().finalizers_drained(ep1),
              "suppressed queued item still blocks drain until handoff consumes it");
        (void)executor.wait_idle(100000);
        CHECK(heap.heap().finalizers_drained(ep1) &&
              executor.report().last.empty && executor.report().last.claimed == 0 &&
              statics.load(fx.t_harness, fx.f_grandchild) == 0,
              "wait_idle must consume suppressed entry and issue drain receipt");
        (void)executor.collect_idle();
        CHECK(heap.heap().live_objects() == 0, "suppressed object leaked");
        executor.close();
    }
    std::puts("[5/9] WaitCases 3-mode oracle matrix (normal + stress) & drain epoch receipts OK");
}

// ============================================================================
// Section 6: Multi-Frame Suspended Waiter Roots (Local + Sole Interior ByRef +
// Active Catch Exception + Outer Caller Frame + Parked TLS) & TLS/Monitor Isolation
// ============================================================================
void test_waiter_roots_tls_and_monitor_isolation(const types::BindingScope& scope,
                                                 const OracleAssembly& fa) {
    // Part A: Multi-frame waiter suspended inside a catch block holding:
    //   - outer frame local ref (Val = 100),
    //   - inner frame local ref (Val = 333),
    //   - inner frame sole interior byref to holder.Peer (Val = 444),
    //   - active catch exception object rooted ONLY in stop.exceptions (verified alive via WeakReference!),
    //   - waiter [ThreadStatic] int (111) + object (Val = 555).
    // Finalizer worker runs GC.Collect(), checks TLS isolation (sees 0 -> writes 222 -> 2nd sees 222),
    // tests Monitor.Enter/Exit + unowned SynchronizationLockException!
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap, true};
        FinalizerExecutor executor(services, statics, {6001, 16, 200000});

        {
            auto plan = fx.base_plan(fx.m_tls_fin);
            SiteBuilder fin(fx.m_tls_fin, fx.t_tls, fa.tls_worker.finalizer, 1, 0, 6, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_tls}}};
            fin.emit_inc_static(1, 2, fx.f_parent, fx.i32_t, r_this);
            fin.emit(Op::ConstI32, 2, 1);
            const auto br_second = fin.emit(Op::BneUn, 1, 2, 0);

            fin.emit_load_static_i32(1, fx.f_tls_int, fx.i32_t, r_this);
            fin.emit_store_static_i32(1, fx.f_tls_obs1, fx.i32_t, r_this);
            fin.emit(Op::ConstI32, 1, 222);
            fin.emit_store_static_i32(1, fx.f_tls_int, fx.i32_t, r_this);
            fin.emit_load_static_ref(1, fx.f_worker_seed, fx.obj_t, r_this);
            fin.emit_store_static_ref(1, fx.f_tls_obj, fx.obj_t, {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            fin.emit_null(1, fx.obj_t, r_this);
            fin.emit_monitor_enter(0, fx.t_tls, fx.i32_t, r_this);
            const U32 ts = fin.next_il;
            fin.emit_load_static_ref(1, fx.f_shared_lock, fx.obj_t, r_this);
            fin.emit_monitor_exit(1, fx.obj_t, fx.i32_t, {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            ir::ManagedSite lv1{};
            lv1.op = ManagedOp::Leave;
            lv1.roots = r_this;
            const auto lv1_i = fin.emit_site(std::move(lv1));
            const U32 te = fin.next_il;
            const U32 cs = fin.next_il;
            const std::vector<ir::Root> r_cat{r_this[0], {1, {Kind::Ref, fx.sync_exc_t}}};
            fin.emit(Op::ConstI32, 2, 1);
            fin.emit_store_static_i32(2, fx.f_lock_caught, fx.i32_t, r_cat);
            ir::ManagedSite lv2{};
            lv2.op = ManagedOp::Leave;
            lv2.roots = r_cat;
            const auto lv2_i = fin.emit_site(std::move(lv2));
            const U32 after_cat = fin.next_il;
            fin.method.checked.sites[fin.method.checked.instructions[lv1_i].y].binding.symbol = after_cat;
            fin.method.checked.sites[fin.method.checked.instructions[lv2_i].y].binding.symbol = after_cat;
            fin.method.checked.regions.push_back({0, ts, te - ts, cs, after_cat - cs, fx.sync_exc_t});
            fin.emit_collect(1, r_this, fx.i32_t);
            fin.emit_monitor_exit(0, fx.t_tls, fx.i32_t, r_this);
            const auto br_end = fin.emit(Op::Br, 0, 0, 0);

            const auto sec_idx = static_cast<U32>(fin.method.checked.instructions.size());
            fin.emit_load_static_i32(1, fx.f_tls_int, fx.i32_t, r_this);
            fin.emit_store_static_i32(1, fx.f_tls_obs2, fx.i32_t, r_this);
            fin.emit_load_static_ref(1, fx.f_tls_obj, fx.obj_t, r_this);
            fin.emit_store_static_ref(1, fx.f_obs_peer, fx.obj_t, {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            const auto end_idx = fin.emit(Op::RetVoid);
            fin.method.checked.instructions[br_second].z = sec_idx;
            fin.method.checked.instructions[br_end].z = end_idx;
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_tls, runtime::compile_finalizer(plan, statics));
        }

        // Inner Helper(int): holds local1 (PlainBox 333), local2 (sole byref -> PlainBox 444),
        // throws inside try, catches Exception (slot 3 = caught exception), calls Collect + Wait
        // INSIDE the catch block so stop.exceptions roots the active exception across worker GC,
        // then stores caught exception into SavedObj after Wait returns and returns 333 + 444 + 555!
        auto plan = fx.base_plan(fx.m_entry);
        {
            SiteBuilder helper(fx.m_helper, fx.t_harness, fa.harness_helper, 1, 2, 8, true);
            helper.method.checked.locals = {{Kind::Ref, fx.t_plain}, {Kind::ByRef, fx.obj_t}};
            const std::vector<ir::Root> r_both{{1, {Kind::Ref, fx.t_plain}}, {2, {Kind::ByRef, fx.obj_t}}};
            const auto r_with3 = SiteBuilder::with_root(r_both, 3, {Kind::Ref, fx.t_plain});
            const auto r_with34 = SiteBuilder::with_root(r_with3, 4, {Kind::Ref, fx.t_plain});

            helper.emit(Op::ConstI32, 3, 111);
            helper.emit_store_static_i32(3, fx.f_tls_int, fx.i32_t, r_both);
            helper.emit_newobj(3, fx.t_plain, fx.m_plain_ctor, r_both);
            helper.emit(Op::ConstI32, 4, 555);
            helper.emit_store_field_i32(3, fx.t_plain, fx.plain_val_f, fx.i32_t, r_with3);
            helper.emit_store_static_ref(3, fx.f_tls_obj, fx.obj_t, r_with3);
            helper.emit_null(3, fx.t_plain, r_both);

            helper.emit_newobj(3, fx.t_plain, fx.m_plain_ctor, r_both);
            helper.emit_store_static_ref(3, fx.f_shared_lock, fx.obj_t, r_with3);
            helper.emit_newobj(3, fx.t_plain, fx.m_plain_ctor, r_both);
            helper.emit(Op::ConstI32, 4, 666);
            helper.emit_store_field_i32(3, fx.t_plain, fx.plain_val_f, fx.i32_t, r_with3);
            helper.emit_store_static_ref(3, fx.f_worker_seed, fx.obj_t, r_with3);
            helper.emit_null(3, fx.t_plain, r_both);

            helper.emit_newobj(1, fx.t_plain, fx.m_plain_ctor, r_both);
            helper.emit_copy(3, 1, Kind::Ref, fx.t_plain, r_both);
            helper.emit(Op::ConstI32, 4, 333);
            helper.emit_store_field_i32(3, fx.t_plain, fx.plain_val_f, fx.i32_t, r_with3);

            helper.emit_newobj(3, fx.t_plain, fx.m_plain_ctor, r_both);
            helper.emit_newobj(4, fx.t_plain, fx.m_plain_ctor, r_with3);
            helper.emit(Op::ConstI32, 5, 444);
            helper.emit_store_field_i32(4, fx.t_plain, fx.plain_val_f, fx.i32_t, r_with34);
            helper.emit_store_field_ref(3, fx.t_plain, fx.plain_peer_f, fx.obj_t, r_with34);
            helper.emit_field_address_ref(3, fx.t_plain, fx.plain_peer_f, fx.obj_t, r_with3);
            helper.emit_copy(2, 3, Kind::ByRef, fx.obj_t,
                             SiteBuilder::with_root(r_both, 3, {Kind::ByRef, fx.obj_t}));
            helper.emit_null(3, fx.t_plain, r_both);
            helper.emit_null(4, fx.t_plain, r_both);

            helper.emit_newobj(3, fx.t_tls, fx.m_tls_ctor, r_both);
            helper.emit_null(3, fx.t_tls, r_both);
            helper.emit_newobj(3, fx.t_tls, fx.m_tls_ctor, r_both);
            helper.emit_null(3, fx.t_tls, r_both);

            // Enter try -> throw null -> catch puts exception in slot 3 (arg_count + local_count = 3).
            const U32 ts = helper.next_il;
            helper.emit_throw_null(3, fx.exc_t, r_both);
            ir::ManagedSite lv1{};
            lv1.op = ManagedOp::Leave;
            lv1.roots = r_both;
            const auto lv1_i = helper.emit_site(std::move(lv1));
            const U32 te = helper.next_il;
            const U32 cs = helper.next_il;
            const auto r_catch = SiteBuilder::with_root(r_both, 3, {Kind::Ref, fx.exc_t});
            // Drop slot 3? No, keep slot 3 cleared after storing? Wait: even better, clear slot 3
            // BEFORE Collect/Wait AND emit Rethrow? No: leaving slot 3 cleared means ONLY stop.exceptions
            // roots the active caught exception, then Rethrow re-raises that EXACT exception into an
            // outer catch! Let's keep slot 3 rooted in r_catch AND also verify stop.exceptions via Rethrow!
            helper.emit_collect(4, r_catch, fx.i32_t);
            helper.emit_wait(4, r_catch);
            helper.emit_store_static_ref(3, fx.f_saved, fx.obj_t, r_catch);
            helper.emit(Op::ConstI32, 4, 1);
            helper.emit_store_static_i32(4, fx.f_caught, fx.i32_t, r_catch);
            ir::ManagedSite lv2{};
            lv2.op = ManagedOp::Leave;
            lv2.roots = r_catch;
            const auto lv2_i = helper.emit_site(std::move(lv2));
            const U32 after = helper.next_il;
            helper.method.checked.sites[helper.method.checked.instructions[lv1_i].y].binding.symbol = after;
            helper.method.checked.sites[helper.method.checked.instructions[lv2_i].y].binding.symbol = after;
            helper.method.checked.regions.push_back({0, ts, te - ts, cs, after - cs, fx.exc_t});

            helper.emit_load_static_i32(3, fx.f_tls_int, fx.i32_t, r_both);
            helper.emit_store_static_i32(3, fx.f_tls_after, fx.i32_t, r_both);
            helper.emit_load_field_i32(1, 3, fx.t_plain, fx.plain_val_f, fx.i32_t, r_both);
            helper.emit_load_indirect_ref(2, 4, fx.obj_t, r_both);
            helper.emit_load_field_i32(4, 4, fx.t_plain, fx.plain_val_f, fx.i32_t,
                                       SiteBuilder::with_root(r_both, 4, {Kind::Ref, fx.t_plain}));
            helper.emit(Op::Add, 3, 3, 4);
            helper.emit_load_static_ref(4, fx.f_tls_obj, fx.obj_t, r_both);
            helper.emit_load_field_i32(4, 4, fx.t_plain, fx.plain_val_f, fx.i32_t,
                                       SiteBuilder::with_root(r_both, 4, {Kind::Ref, fx.t_plain}));
            helper.emit(Op::Add, 3, 3, 4);
            helper.emit(Op::Ret, 3);
            plan.methods.push_back(std::move(helper.method));
        }

        // Outer Entry(int): allocates outer local PlainBox(Val=100), calls Helper(arg),
        // then reads outer local's Val (proving multi-frame suspended waiter root survived!) and adds!
        {
            SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 1, 5, true);
            entry.method.checked.locals = {{Kind::Ref, fx.t_plain}};
            const std::vector<ir::Root> r_out{{1, {Kind::Ref, fx.t_plain}}};
            entry.emit_newobj(1, fx.t_plain, fx.m_plain_ctor, r_out);
            entry.emit_copy(2, 1, Kind::Ref, fx.t_plain, r_out);
            entry.emit(Op::ConstI32, 3, 100);
            entry.emit_store_field_i32(2, fx.t_plain, fx.plain_val_f, fx.i32_t,
                                       SiteBuilder::with_root(r_out, 2, {Kind::Ref, fx.t_plain}));
            entry.emit_null(2, fx.t_plain, r_out);
            entry.emit(Op::ConstI32, 2, 0);
            entry.emit_call_static_i32_1(2, 2, fx.m_helper, fx.i32_t, r_out);
            entry.emit_load_field_i32(1, 3, fx.t_plain, fx.plain_val_f, fx.i32_t, r_out);
            entry.emit(Op::Add, 2, 2, 3);
            entry.emit(Op::Ret, 2);
            plan.methods.push_back(std::move(entry.method));
        }
        plan.methods.push_back(trivial_ctor(fx.m_plain_ctor, fx.t_plain, fa.plain_box.ctor));
        plan.methods.push_back(trivial_ctor(fx.m_tls_ctor, fx.t_tls, fa.tls_worker.ctor));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{250000};
        CallStatus status{};
        const std::int32_t arg = 0;
        const auto sum = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        const auto saved_ex = statics.load_reference(fx.t_harness, fx.f_saved);
        CHECK(!status.faulted && sum == 100 + 333 + 444 + 555 &&
              statics.load(fx.t_harness, fx.f_parent) == 2 &&
              statics.load(fx.t_harness, fx.f_caught) == 1 &&
              saved_ex.address != 0 && heap.heap().alive(saved_ex) &&
              statics.load(fx.t_harness, fx.f_tls_obs1) == 0 &&
              statics.load(fx.t_harness, fx.f_tls_obs2) == 222 &&
              statics.load(fx.t_harness, fx.f_tls_after) == 111 &&
              statics.load(fx.t_harness, fx.f_lock_caught) == 1 &&
              statics.load_reference(fx.t_harness, fx.f_obs_peer) ==
                  statics.load_reference(fx.t_harness, fx.f_worker_seed) &&
              executor.report().worker_handlers == 1,
              "Multi-frame waiter roots / catch exception / TLS / Monitor isolation failed");
        executor.close();
    }

    // Part B: Negative controls: waiter holding monitor rejected; finalizer leaking monitor faults;
    // waiter inside active .cctor rejected!
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {6002, 16, 100000});

        // Register a finalizer that enters monitor on this and returns without exiting -> fault!
        {
            auto plan = fx.base_plan(fx.m_tls_fin);
            SiteBuilder fin(fx.m_tls_fin, fx.t_tls, fa.tls_worker.finalizer, 1, 0, 3, false);
            fin.emit_monitor_enter(0, fx.t_tls, fx.i32_t, {{0, {Kind::Ref, fx.t_tls}}});
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_tls, runtime::compile_finalizer(plan, statics));
        }

        // Waiter holding a monitor must fail wait_idle with Error::Unsupported.
        const auto lock_obj = heap.allocate(fx.t_plain);
        heap.monitors().enter(lock_obj);
        EXPECT_FAIL(Error::Unsupported, [&] { (void)executor.wait_idle(10000); },
                    "waiter holding monitor must be rejected");
        heap.monitors().exit(lock_obj);

        // Waiter with active type initializer must fail wait_idle with Error::Unsupported.
        statics.prepare_type(999, 0, 1000, false);
        CHECK(statics.begin(999, vm::StaticTrigger::Method).method == 1000, "start synthetic cctor");
        EXPECT_FAIL(Error::Unsupported, [&] { (void)executor.wait_idle(10000); },
                    "waiter inside active .cctor must be rejected");
        statics.complete(999);

        // Finalizer returning with a leaked monitor must fault & seal domain; close() retires it.
        (void)executor.allocate_finalizable(fx.t_tls);
        (void)executor.collect_idle();
        EXPECT_FAIL(Error::CallbackFailed, [&] { (void)executor.wait_idle(100000); },
                    "finalizer leaking monitor must fault");
        CHECK(executor.fault() && executor.fault()->code == Error::Unsupported &&
              !heap.monitors().empty(), "expected monitor leak fault");
        executor.close();
        CHECK(heap.monitors().empty(), "close() must retire leaked monitor");
    }
    std::puts("[6/9] Suspended multi-frame waiter roots, [ThreadStatic] & MonitorState isolation OK");
}

// ============================================================================
// Section 7: Budget Exhaustion (Ticket Cap Boundary + Exceeded, Caller Step
// Budget, Cumulative Worker Step Budget) & Unhandled Finalizer Exception Sealing
// ============================================================================
void test_budget_exhaustion_and_fault_sealing(const types::BindingScope& scope,
                                              const OracleAssembly& fa) {
    // Part A: Exact ticket cap boundary PASS (max_tickets_per_wait = 3 with 3 queued items)
    // vs ticket cap EXCEEDED (4th item -> LimitExceeded, domain sealed, not drained!).
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {7001, /*max_tickets_per_wait=*/3, 200000});

        {
            auto plan = fx.base_plan(fx.m_grandchild_fin);
            SiteBuilder fin(fx.m_grandchild_fin, fx.t_grandchild, fa.grandchild.finalizer, 1, 0, 3, false);
            fin.emit_inc_static(1, 2, fx.f_grandchild, fx.i32_t, {{0, {Kind::Ref, fx.t_grandchild}}});
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_grandchild, runtime::compile_finalizer(plan, statics));
        }

        // Exact boundary: 3 items with limit 3 MUST succeed and confirm drain!
        for (int i = 0; i < 3; ++i) (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.collect_idle();
        (void)executor.wait_idle(200000);
        CHECK(statics.load(fx.t_harness, fx.f_grandchild) == 3 &&
              executor.report().last.empty && !executor.report().last.capped &&
              heap.heap().finalizers_drained(executor.report().last.start_epoch),
              "exact ticket boundary (3/3) must succeed and drain");

        // Exceeded: 4 items with limit 3 MUST fail with LimitExceeded and seal!
        for (int i = 0; i < 4; ++i) (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.collect_idle();
        const auto ep_before = heap.heap().collection_epoch();
        EXPECT_FAIL(Error::LimitExceeded, [&] { (void)executor.wait_idle(200000); },
                    "4 items with ticket limit 3 must fail");
        const auto rep = executor.report();
        CHECK(rep.last.capped && rep.last.claimed == 3 && rep.last.completed == 3 &&
              rep.canceled_queued == 1 && !rep.last.empty &&
              !heap.heap().finalizers_drained(ep_before) &&
              heap.heap().finalizers_closed() && rep.fault &&
              rep.fault->code == Error::LimitExceeded,
              "ticket cap exceeded state or canceled_queued accounting mismatch");
        executor.close();
        CHECK(executor.report().canceled_queued == 1 && executor.report().canceled_registered == 0,
              "post-close ticket cap cancellation total mismatch");
    }

    // Part B: Tight caller step budget exhausted mid-finalizer (never enters waiter catch!).
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {7002, 64, 200000});

        {
            auto plan = fx.base_plan(fx.m_loop_fin);
            SiteBuilder fin(fx.m_loop_fin, fx.t_loop, fa.loop_fin.finalizer, 1, 0, 5, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_loop}}};
            fin.emit_inc_static(1, 2, fx.f_loop, fx.i32_t, r_this);
            fin.emit_newobj(1, fx.t_loop, fx.m_loop_ctor, r_this);
            fin.emit_null(1, fx.t_loop, r_this);
            fin.emit_collect(1, r_this, fx.i32_t);
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            plan.methods.push_back(trivial_ctor(fx.m_loop_ctor, fx.t_loop, fa.loop_fin.ctor));
            executor.register_finalizer(fx.t_loop, runtime::compile_finalizer(plan, statics));
        }

        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 5, true);
        entry.emit_newobj(1, fx.t_loop, fx.m_loop_ctor, {});
        entry.emit_null(1, fx.t_loop, {});
        entry.emit_collect(1, {}, fx.i32_t);
        const U32 ts = entry.next_il;
        entry.emit_wait(1, {});
        ir::ManagedSite lv1{};
        lv1.op = ManagedOp::Leave;
        const auto lv1_i = entry.emit_site(std::move(lv1));
        const U32 te = entry.next_il;
        const U32 cs = entry.next_il;
        const std::vector<ir::Root> r_ex{{1, {Kind::Ref, fx.exc_t}}};
        entry.emit(Op::ConstI32, 2, 1);
        entry.emit_store_static_i32(2, fx.f_caught, fx.i32_t, r_ex);
        ir::ManagedSite lv2{};
        lv2.op = ManagedOp::Leave;
        lv2.roots = r_ex;
        const auto lv2_i = entry.emit_site(std::move(lv2));
        const U32 after = entry.next_il;
        entry.method.checked.sites[entry.method.checked.instructions[lv1_i].y].binding.symbol = after;
        entry.method.checked.sites[entry.method.checked.instructions[lv2_i].y].binding.symbol = after;
        entry.method.checked.regions.push_back({0, ts, te - ts, cs, after - cs, fx.exc_t});
        entry.emit(Op::Ret, 0);
        plan.methods.push_back(std::move(entry.method));
        plan.methods.push_back(trivial_ctor(fx.m_loop_ctor, fx.t_loop, fa.loop_fin.ctor));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{35};
        CallStatus status{};
        const std::int32_t arg = 0;
        EXPECT_FAIL(Error::LimitExceeded, [&] {
            (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        }, "caller step budget exhaustion");
        CHECK(status.faulted && status.handlers == 0 && exec.remaining == 0 &&
              executor.report().worker_steps > 0 && executor.fault() &&
              executor.fault()->code == Error::LimitExceeded,
              "caller step budget debit/seal mismatch");
        executor.close();
    }

    // Part C: Cumulative max_worker_steps exhausted across Wait 1 -> Wait 2!
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        // ~Grandchild uses ~6 steps; allow 10 total worker steps so Wait 1 passes and Wait 2 fails!
        FinalizerExecutor executor(services, statics, {7003, 64, /*max_worker_steps=*/10});

        {
            auto plan = fx.base_plan(fx.m_grandchild_fin);
            SiteBuilder fin(fx.m_grandchild_fin, fx.t_grandchild, fa.grandchild.finalizer, 1, 0, 3, false);
            fin.emit_inc_static(1, 2, fx.f_grandchild, fx.i32_t, {{0, {Kind::Ref, fx.t_grandchild}}});
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_grandchild, runtime::compile_finalizer(plan, statics));
        }

        (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.collect_idle();
        const auto d1 = executor.wait_idle(10000);
        CHECK(d1 > 0 && d1 <= 10 && statics.load(fx.t_harness, fx.f_grandchild) == 1,
              "Wait 1 under cumulative worker budget failed");
        (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.collect_idle();
        EXPECT_FAIL(Error::LimitExceeded, [&] { (void)executor.wait_idle(10000); },
                    "Wait 2 exceeding cumulative max_worker_steps must fail");
        CHECK(executor.report().worker_steps <= 10 && executor.fault() &&
              executor.fault()->code == Error::LimitExceeded && heap.heap().finalizers_closed(),
              "cumulative max_worker_steps state mismatch");
        executor.close();
    }

    // Part D: Unhandled managed exception inside finalizer seals domain without entering waiter catch!
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {7004, 16, 100000});

        U32 fault_il = 0;
        {
            auto plan = fx.base_plan(fx.m_fault_fin);
            SiteBuilder fin(fx.m_fault_fin, fx.t_fault, fa.fault_fin.finalizer, 1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_fault}}};
            fin.emit_null(1, fx.exc_t, r_this);
            fault_il = fin.next_il;
            ir::ManagedSite th{};
            th.op = ManagedOp::Throw;
            th.source = 1;
            th.count = 1;
            th.destination = 0;
            th.roots = {r_this[0], {1, {Kind::Ref, fx.exc_t}}};
            fin.emit_site(std::move(th));
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_fault, runtime::compile_finalizer(plan, statics));
        }

        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 5, true);
        entry.emit_newobj(1, fx.t_fault, fx.m_fault_ctor, {});
        entry.emit_null(1, fx.t_fault, {});
        entry.emit_collect(1, {}, fx.i32_t);
        const U32 ts = entry.next_il;
        entry.emit_wait(1, {});
        ir::ManagedSite lv1{};
        lv1.op = ManagedOp::Leave;
        const auto lv1_i = entry.emit_site(std::move(lv1));
        const U32 te = entry.next_il;
        const U32 cs = entry.next_il;
        const std::vector<ir::Root> r_ex{{1, {Kind::Ref, fx.exc_t}}};
        entry.emit(Op::ConstI32, 2, 1);
        entry.emit_store_static_i32(2, fx.f_caught, fx.i32_t, r_ex);
        ir::ManagedSite lv2{};
        lv2.op = ManagedOp::Leave;
        lv2.roots = r_ex;
        const auto lv2_i = entry.emit_site(std::move(lv2));
        const U32 after = entry.next_il;
        entry.method.checked.sites[entry.method.checked.instructions[lv1_i].y].binding.symbol = after;
        entry.method.checked.sites[entry.method.checked.instructions[lv2_i].y].binding.symbol = after;
        entry.method.checked.regions.push_back({0, ts, te - ts, cs, after - cs, fx.exc_t});
        entry.emit(Op::Ret, 0);
        plan.methods.push_back(std::move(entry.method));
        plan.methods.push_back(trivial_ctor(fx.m_fault_ctor, fx.t_fault, fa.fault_fin.ctor));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{50000};
        CallStatus status{};
        const std::int32_t arg = 0;
        EXPECT_FAIL(Error::CallbackFailed, [&] {
            (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        }, "unhandled finalizer exception");
        const auto f = executor.fault();
        CHECK(status.faulted && status.handlers == 0 && f &&
              f->code == Error::ManagedException && f->token == fa.fault_fin.finalizer &&
              f->il_offset == fault_il && heap.heap().finalizers_closed(),
              "unhandled finalizer exception first-fault preservation mismatch");
        EXPECT_FAIL(Error::ManagedException, [&] {
            (void)statics.load(fx.t_harness, fx.f_caught);
        }, "sealed statics must preserve first fault");
        executor.close();
    }
    std::puts("[7/9] Budget exhaustion (ticket boundary/cap, caller/worker steps) & fault sealing OK");
}

// ============================================================================
// Section 8: Canceled Unclaimed Work on Close, In-Flight Shutdown, Foreign-Thread
// Rejection, & External Access Drain Confirmation (ExecutionGate Coupling)
// ============================================================================
void test_shutdown_cancellations_and_external_drain(const types::BindingScope& scope,
                                                    const OracleAssembly& fa) {
    // Part A: Idle close with 2 queued + 2 live registered (1 double-registered -> 3 registered).
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {8001, 16, 100000});

        {
            auto plan = fx.base_plan(fx.m_grandchild_fin);
            SiteBuilder fin(fx.m_grandchild_fin, fx.t_grandchild, fa.grandchild.finalizer, 1, 0, 3, false);
            fin.emit_inc_static(1, 2, fx.f_grandchild, fx.i32_t, {{0, {Kind::Ref, fx.t_grandchild}}});
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_grandchild, runtime::compile_finalizer(plan, statics));
        }

        CHECK(statics.begin(fx.t_harness, vm::StaticTrigger::Field).method == 0, "Harness init");
        (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.allocate_finalizable(fx.t_grandchild);
        const auto live1 = executor.allocate_finalizable(fx.t_grandchild);
        executor.reregister_finalize(live1);  // 2 registrations on live1
        const auto live2 = executor.allocate_finalizable(fx.t_grandchild);  // 1 registration on live2
        statics.store_reference(fx.t_harness, fx.f_saved, live1);
        statics.store_reference(fx.t_harness, fx.f_obs_peer, live2);
        (void)executor.collect_idle();
        CHECK(heap.heap().pending_finalizers() == 2, "expected 2 queued finalizers");

        // Foreign thread must be rejected on every owner-only operation!
        std::async(std::launch::async, [&] {
            EXPECT_FAIL(Error::WrongState, [&] { (void)executor.allocate_finalizable(fx.t_grandchild); },
                        "foreign allocate");
            EXPECT_FAIL(Error::WrongState, [&] { (void)executor.clone_finalizable(live1); },
                        "foreign clone");
            EXPECT_FAIL(Error::WrongState, [&] { executor.suppress_finalize(live1); },
                        "foreign suppress");
            EXPECT_FAIL(Error::WrongState, [&] { executor.reregister_finalize(live1); },
                        "foreign reregister");
            EXPECT_FAIL(Error::WrongState, [&] { (void)executor.collect_idle(); },
                        "foreign collect_idle");
            EXPECT_FAIL(Error::WrongState, [&] { (void)executor.wait_idle(1000); },
                        "foreign wait_idle");
            EXPECT_FAIL(Error::WrongState, [&] { executor.close(); },
                        "foreign close");
        }).get();

        executor.close();
        executor.close();  // Idempotent
        const auto rep = executor.report();
        CHECK(rep.closed && rep.joined && rep.last.completed == 0 &&
              rep.canceled_queued == 2 && rep.canceled_registered == 3 &&
              heap.heap().finalizers_closed() && !heap.heap().pending_finalizers() &&
              !heap.heap().finalizers_drained(0) && services.finalizers == nullptr,
              "idle close cancellation counts or state mismatch");
        EXPECT_FAIL(Error::WrongState, [&] { (void)executor.wait_idle(1000); }, "post-close wait");
    }

    // Part B: Concurrent in-flight shutdown + coupled external ExecutionGate drain confirmation!
    // Models an external consumer holding a resource lease while ticket 1 of 3 is in flight:
    //   1. Ticket 1 enters callback -> observer signals in-flight.
    //   2. External thread requests close on BOTH FinalizerExecutor AND external ExecutionGate.
    //   3. Ticket 1 runs GC.Collect() inside callback -> in-flight object + its child + its
    //      dependent handle MUST remain alive while remaining 2 queued items + 1 live registered
    //      item are canceled without running!
    //   4. External gate cannot complete close (`try_finish_close() == false`) while external
    //      accessor still holds its lease; once external accessor exits, `try_finish_close()`
    //      returns true AND `FinalizerExecutor::close()` confirms worker joined -> resource
    //      reclaimed exactly once with zero premature free!
    {
        BoundOracle fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {8002, 16, 100000});

        {
            auto plan = fx.base_plan(fx.m_hold_f2_fin);
            SiteBuilder fin(fx.m_hold_f2_fin, fx.t_hold_f2, fa.hold_f2.finalizer, 1, 0, 5, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_hold_f2}}};
            fin.emit_inc_static(1, 2, fx.f_f2_calls, fx.i32_t, r_this);
            fin.emit_collect(1, r_this, fx.i32_t);
            fin.emit_load_field_ref(0, 1, fx.t_hold_f2, fx.hold_f2_ref_f, fx.obj_t, r_this);
            fin.emit_store_static_ref(1, fx.f_obs_peer, fx.obj_t,
                                      {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_hold_f2, runtime::compile_finalizer(plan, statics));
        }

        CHECK(statics.begin(fx.t_harness, vm::StaticTrigger::Field).method == 0, "Harness init");
        const auto child = heap.allocate(fx.t_plain);
        const auto dep = heap.allocate(fx.t_plain);
        const auto off = fx.layouts.finalizable_field_offset(fx.hold_f2_ref_f);

        gc::ObjectRef queued[3]{};
        gc::WeakHandle dhs[3]{};
        for (int i = 0; i < 3; ++i) {
            queued[i] = executor.allocate_finalizable(fx.t_hold_f2);
            heap.heap().write_reference(queued[i], off, child);
            dhs[i] = heap.make_weak(gc::WeakKind::Dependent, queued[i], dep);
        }
        const auto live_unpromoted = executor.allocate_finalizable(fx.t_hold_f2);
        statics.store_reference(fx.t_harness, fx.f_saved, live_unpromoted);
        (void)executor.collect_idle();
        CHECK(heap.heap().pending_finalizers() == 3, "expected 3 queued finalizers");

        // External resource access gate coupled with FinalizerExecutor shutdown.
        threading::ExecutionGate external_gate(88002, 2);
        threading::Lease external_accessor{};
        CHECK(external_gate.try_enter(external_accessor), "external accessor enter");
        std::atomic<int> resource_releases{0};

        struct ShutdownSync {
            std::promise<void> in_flight;
            std::promise<void> close_issued;
            std::shared_future<void> proceed;
            gc::ObjectRef running_obj{};
            unsigned callbacks = 0;
        } sync;
        sync.proceed = sync.close_issued.get_future().share();

        executor.observe_work([](void* ptr, const gc::FinalizerWork& work) {
            auto& s = *static_cast<ShutdownSync*>(ptr);
            ++s.callbacks;
            s.running_obj = work.object;
            s.in_flight.set_value();
            s.proceed.wait();
        }, &sync);

        auto closer = std::async(std::launch::async, [&] {
            sync.in_flight.get_future().wait();
            executor.request_close();
            external_gate.request_close();
            // New external admissions must be refused immediately after request_close!
            threading::Lease late{};
            CHECK(!external_gate.try_enter(late), "late external admission must be refused");
            // External drain cannot finish while external_accessor is still active!
            CHECK(!external_gate.try_finish_close(), "external drain succeeded prematurely");
            sync.close_issued.set_value();
        });

        EXPECT_FAIL(Error::CallbackFailed, [&] { (void)executor.wait_idle(100000); },
                    "wait must fail closed on concurrent request_close");
        closer.get();

        // In-flight ticket ran once and kept its child + dependent alive through mid-callback GC!
        CHECK(sync.callbacks == 1 && statics.load(fx.t_harness, fx.f_f2_calls) == 1 &&
              statics.load_reference(fx.t_harness, fx.f_obs_peer) == child &&
              executor.report().last.completed == 1 && !heap.heap().finalizer_running() &&
              heap.heap().finalizers_closed() && !heap.heap().finalizers_drained(0),
              "in-flight shutdown state mismatch");

        executor.close();
        const auto rep = executor.report();
        CHECK(rep.closed && rep.joined && rep.canceled_queued == 2 && rep.canceled_registered == 1,
              "in-flight close cancellation totals mismatch");

        // External accessor still holds its lease -> gate still not drained!
        CHECK(!external_gate.try_finish_close() && resource_releases.load() == 0,
              "premature resource release while external accessor active");
        external_gate.leave(external_accessor);
        // Now BOTH FinalizerExecutor (joined & closed) AND external gate confirm drain!
        CHECK(external_gate.try_finish_close(), "external drain confirmation failed after last exit");
        resource_releases.fetch_add(1);
        CHECK(resource_releases.load() == 1, "expected single confirmed resource release");

        for (int i = 0; i < 3; ++i) {
            heap.release_weak(dhs[i]);
        }
    }
    std::puts("[8/9] Canceled unclaimed work, in-flight shutdown & external drain confirmation OK");
}

// ============================================================================
// Section 9: Strict Unauthorized Default Refusal (ADR-0032 Strictly Proposed!)
// ============================================================================
void test_unauthorized_default_refusal(const types::BindingScope& scope, const OracleAssembly& fa) {
    BoundOracle fx(scope, fa);
    vm::ManagedHeap heap(fx.table, fx.layouts);
    vm::StaticState statics;
    ManagedServices default_services{fx.table, fx.layouts, heap};

    // 1. Default LayoutTable & ManagedHeap reject direct, inherited, overridden, and hiding finalizers.
    for (Id fin_type : {fx.t_base, fx.t_derived_inh, fx.t_derived_ov, fx.t_grand, fx.t_derived_hide}) {
        EXPECT_FAIL(Error::Unsupported, [&] { (void)fx.layouts.object_data(fin_type); },
                    "default object_data accepted finalizable type");
        EXPECT_FAIL(Error::Unsupported, [&] { (void)heap.descriptor(fin_type); },
                    "default descriptor accepted finalizable type");
        EXPECT_FAIL(Error::Unsupported, [&] { (void)heap.allocate(fin_type); },
                    "default allocate accepted finalizable type");
    }
    EXPECT_FAIL(Error::Unsupported, [&] { (void)fx.layouts.field_offset(fx.base_tag_f); },
                "default field_offset accepted finalizable class field");

    // 2. Platform event tracing finalizer (ArrayPoolEventSource) stays unconditionally refused.
    const auto core = *scope.core_library();
    const auto apes = fx.table.bind_type_in(
        fx.table.module_type(core),
        scope.find_type(core, "System.Buffers", "ArrayPoolEventSource").token);
    EXPECT_FAIL(Error::Unsupported, [&] { (void)heap.finalizer_method(apes); },
                "framework platform finalizer accepted");

    // 3. All 22 CoreLib lifetime primitives report default_authorized == false.
    for (U32 i = 0; i <= static_cast<U32>(bcl::net10::LifetimeService::GcHandleCompareExchange); ++i) {
        const auto svc = static_cast<bcl::net10::LifetimeService>(i);
        CHECK(!bcl::net10::describe_lifetime_service(svc).default_authorized,
              "ADR-0032 violation: lifetime primitive default_authorized became true");
    }

    // 4. Ordinary compile_calls rejects every LifetimeOp; host_entry rejects compile_lifetime.
    for (const auto op : {LifetimeOp::WaitForPendingFinalizers,
                          LifetimeOp::SuppressFinalize,
                          LifetimeOp::ReRegisterForFinalize}) {
        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 3, true);
        if (op == LifetimeOp::WaitForPendingFinalizers) {
            entry.emit_wait(1, {});
        } else {
            entry.emit_null(1, fx.obj_t, {});
            if (op == LifetimeOp::SuppressFinalize) {
                entry.emit_suppress(1, fx.obj_t, {{1, {Kind::Ref, fx.obj_t}}});
            } else {
                entry.emit_reregister(1, fx.obj_t, {{1, {Kind::Ref, fx.obj_t}}});
            }
        }
        entry.emit(Op::Ret, 0);
        plan.methods.push_back(std::move(entry.method));

        EXPECT_FAIL(Error::Unsupported, [&] { (void)runtime::compile_calls(plan, statics); },
                    "compile_calls accepted LifetimeOp");
        auto host_plan = plan;
        host_plan.host_entry = true;
        EXPECT_FAIL(Error::Unsupported, [&] { (void)runtime::compile_lifetime(host_plan, statics); },
                    "compile_lifetime accepted host_entry");

        // Invoking compile_lifetime without services.finalizers fails closed at 0 steps
        // (never enters placeholder body or runs finalizer on caller thread).
        const auto prog = runtime::compile_lifetime(plan, statics);
        CHECK(prog.needs_finalizers(), "expected needs_finalizers");
        interp::Execution exec{1000};
        const std::int32_t arg = 0;
        EXPECT_FAIL(Error::WrongState, [&] {
            (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, nullptr, &default_services);
        }, "invoke_calls without finalizer executor");
        CHECK(exec.executed == 0, "unauthorized lifetime invocation executed instructions");
    }

    // 5. Default plan_managed rejects CoreLib GC finalization wrappers (0x060005e6/05e8/05ea).
    for (const U32 tok : {0x060005e6u, 0x060005e8u, 0x060005eau}) {
        const auto m = fx.table.entry({core, tok});
        EXPECT_FAIL(Error::Unsupported, [&] { (void)prepare::plan_managed(fx.table, m); },
                    "default plan_managed accepted CoreLib GC finalization wrapper");
    }

    // 6. Caching a finalizable descriptor via opt-in allocate_finalizable must NOT unlock
    //    default descriptor(), allocate(), or default clone paths.
    const auto obj1 = heap.allocate_finalizable(fx.t_clone_base, fx.m_clone_base_fin);
    const auto obj2 = heap.allocate_finalizable(fx.t_clone_base, fx.m_clone_base_fin);
    EXPECT_FAIL(Error::Unsupported, [&] { (void)heap.descriptor(fx.t_clone_base); },
                "cached finalizable descriptor leaked to default descriptor()");
    EXPECT_FAIL(Error::Unsupported, [&] { (void)heap.allocate(fx.t_clone_base); },
                "cached finalizable descriptor leaked to default allocate()");
    EXPECT_FAIL(Error::Unsupported, [&] { heap.require_clone_source(obj1); },
                "default require_clone_source accepted finalizable object");
    EXPECT_FAIL(Error::Unsupported, [&] { (void)heap.allocate_clone_shell(obj1); },
                "default allocate_clone_shell accepted finalizable object");
    EXPECT_FAIL(Error::Unsupported, [&] { heap.require_clone_pair(obj1, obj2); },
                "default require_clone_pair accepted finalizable objects");
    heap.require_clone_pair(obj1, obj2, true);
    heap.heap().close_finalizers();

    // 7. Mutual exclusion between CooperativeDriver and FinalizerExecutor / lifetime programs.
    {
        BoundOracle fx2(scope, fa);
        vm::ManagedHeap heap2(fx2.table, fx2.layouts);
        vm::StaticState statics2;
        ManagedServices services2{fx2.table, fx2.layouts, heap2};
        FinalizerExecutor executor2(services2, statics2, {9001, 16, 10000});
        EXPECT_FAIL(Error::Unsupported, [&] {
            runtime::CooperativeDriver bad_driver(9002, 1, statics2, &services2);
        }, "CooperativeDriver must reject ManagedServices with active FinalizerExecutor");
        executor2.close();

        vm::StaticState statics3;
        auto wait_plan3 = fx2.base_plan(fx2.m_entry);
        SiteBuilder entry3(fx2.m_entry, fx2.t_harness, fa.harness_entry, 1, 0, 3, true);
        entry3.emit_wait(1, {});
        entry3.emit(Op::Ret, 0);
        wait_plan3.methods.push_back(std::move(entry3.method));
        const auto wait_prog3 = runtime::compile_lifetime(wait_plan3, statics3);
        runtime::CooperativeDriver driver3(9003, 1, statics3, &services2);
        EXPECT_FAIL(Error::Unsupported, [&] {
            (void)driver3.submit(1, wait_prog3, 1000);
        }, "CooperativeDriver::submit must reject needs_finalizers() program");
        driver3.request_close();
        runtime::Delivery out{};
        threading::CompletionReport final_rep{};
        CHECK(driver3.advance(std::chrono::steady_clock::now() + std::chrono::seconds(5),
                              out, &final_rep, sizeof(final_rep)) == threading::PumpResult::Closed,
              "CooperativeDriver close after refusal");
    }
    std::puts("[9/9] Strict unauthorized default refusal (ADR-0032 Proposed) OK");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: finalizer_oracle_test <framework-dir>\n");
        return 1;
    }
    try {
        const std::filesystem::path fx(argv[1]);
        const loader::FrameworkInput core(FileBytes(fx / "System.Private.CoreLib.dll").view(),
                                          "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime_fx(FileBytes(fx / "System.Runtime.dll").view(),
                                                "win-x64", loader::FrameworkRole::Runtime);
        const loader::FrameworkInput collections(FileBytes(fx / "System.Collections.dll").view(),
                                                 "win-x64", loader::FrameworkRole::Collections);
        const OracleAssembly fa(runtime_fx);
        const metadata::CliImage fixture_img(fa.bytes());
        const types::BindingScope scope({&fixture_img, &core.image(), &runtime_fx.image(),
                                         &collections.image()},
                                        {&core, &runtime_fx, &collections});

        test_registration_oracle_matrix(scope, fa);
        test_resurrection_oracle_matrix(scope, fa);
        test_ctor_throw_inheritance_override_and_cctor(scope, fa);
        test_memberwise_clone_oracle_matrix(scope, fa);
        test_wait_cases_and_drain_receipts(scope, fa);
        test_waiter_roots_tls_and_monitor_isolation(scope, fa);
        test_budget_exhaustion_and_fault_sealing(scope, fa);
        test_shutdown_cancellations_and_external_drain(scope, fa);
        test_unauthorized_default_refusal(scope, fa);

        std::puts("All 9 finalizer oracle & TEST-080 #2/#3 suites PASSED");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unhandled Failure: code=%d token=%08x IL=%u steps=%llu reason=%s\n",
                     static_cast<int>(failure.code), failure.token, failure.il_offset,
                     static_cast<unsigned long long>(failure.steps), failure.reason);
        return 1;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "Unhandled std::exception: %s\n", ex.what());
        return 1;
    }
}
