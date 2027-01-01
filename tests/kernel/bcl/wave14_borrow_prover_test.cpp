#include "aot/mixed_manifest.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Id = std::uint32_t;

void check(bool ok, const char* detail) {
    if (!ok) throw std::runtime_error(detail);
}

std::vector<U8> read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    check(static_cast<bool>(in), path);
    std::vector<U8> data(std::istreambuf_iterator<char>{in}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid image size");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

struct MinimalFinalizers final : runtime::FinalizerRuntime {
    types::MethodId approved_finalizer(types::TypeId) const noexcept override { return 0; }
    void suppress_finalize(gc::ObjectRef) override {}
    void reregister_finalize(gc::ObjectRef) override {}
    gc::CollectionStats collect(const runtime::ManagedStop&) override { return {}; }
    void wait_for_pending_finalizers(const runtime::ManagedStop&, U64, bool, U64& debit) override { debit = 0; }
    void check_active_finalizer(const gc::FinalizerWork&) const override {}
};

template<class Action>
void rejects_stage8(Action action, const char* detail, Error expected = Error::Unsupported,
                    const char* substr = nullptr) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.steps == 0 &&
            (!substr || (failure.reason &&
                         std::string_view(failure.reason).find(substr) != std::string_view::npos))) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (got err=" +
                                 std::to_string(static_cast<int>(failure.code)) +
                                 " steps=" + std::to_string(failure.steps) + " " +
                                 (failure.reason ? failure.reason : "") + ")");
    }
    throw std::runtime_error(std::string("expected Stage 8 rejection did not occur: ") + detail);
}

std::vector<U8> enc_u32(U32 v) {
    if (v < 0x80u) return {static_cast<U8>(v)};
    if (v < 0x4000u) return {static_cast<U8>((v >> 8) | 0x80u), static_cast<U8>(v & 0xffu)};
    return {static_cast<U8>((v >> 24) | 0xc0u), static_cast<U8>((v >> 16) & 0xffu),
            static_cast<U8>((v >> 8) & 0xffu), static_cast<U8>(v & 0xffu)};
}

void app_bytes(std::vector<U8>& dst, std::initializer_list<U8> src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

void app_u32(std::vector<U8>& dst, U32 v) {
    for (U32 i = 0; i < 4; ++i) dst.push_back(static_cast<U8>(v >> (8 * i)));
}

void verify_plan_checks(const types::InstantiationTable& table, const prepare::CallPlan& plan,
                        bool check_aot) {
    Id ob = 1u << 24;
    prepare::validate_obligations(table, plan, ob);
    Id nb = 1u << 24;
    prepare::validate_null_borrows(table, plan, nb);
    for (const auto& m : plan.methods) (void)interp::encode(m.checked);
    if (check_aot) {
        const auto desc = aot::describe_mixed(plan, table);
        check(!desc.words.empty(), "aot::describe_mixed returned empty manifest");
    }
}

std::int32_t run_ordinary(types::InstantiationTable& table, types::MethodId entry,
                          std::int32_t arg, bool gc_stress, bool verify_aot) {
    const auto plan = prepare::plan_managed(table, entry);
    verify_plan_checks(table, plan, verify_aot);
    vm::StaticState statics;
    const auto program = runtime::compile_calls(plan, statics);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    services.collect_at_stops = gc_stress;
    runtime::CallStatus status{};
    interp::Execution exec{};
    exec.remaining = 2000000;
    const auto res = runtime::invoke_calls(program, statics, &arg, 1, exec, {}, &status, &services);
    check(!status.faulted, "expected clean execution without managed fault");
    return res;
}

std::int32_t run_rk_lifetime(types::InstantiationTable& table, types::MethodId entry,
                             std::int32_t arg, bool gc_stress) {
    const auto plan = prepare::plan_managed_lifetime(table, entry, {}, {}, {}, {true, false}, false, {}, false);
    verify_plan_checks(table, plan, false);
    vm::StaticState statics;
    const auto program = runtime::compile_lifetime(plan, statics, false, false);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    MinimalFinalizers fin;
    runtime::ManagedServices services{table, layouts, heap};
    services.collect_at_stops = gc_stress;
    services.finalizers = &fin;
    runtime::CallStatus status{};
    interp::Execution exec{};
    exec.remaining = 2000000;
    const auto res = runtime::invoke_calls(program, statics, &arg, 1, exec, {}, &status, &services);
    check(!status.faulted, "expected clean execution without managed fault");
    return res;
}

// ============================================================================
// Part 1: Direct Live .NET 10.0.14 CoreLib Verification (A6 / A7 / A8 / #7)
// ============================================================================
void verify_corelib_direct(const loader::FrameworkInput& core_fw) {
    const types::BindingScope scope({&core_fw.image()}, {&core_fw});
    // #7: Char::System.ISpanFormattable.TryFormat (06000E23) returns bool (non-byref-like),
    // so it plans directly as an ordinary top-level entrypoint with static AOT manifest.
    types::InstantiationTable table(scope);
    const auto char_t = table.primitive(0x03);
    const auto plan = prepare::plan_managed(table, table.instantiate_method(char_t, 0x06000e23u, {}));
    verify_plan_checks(table, plan, true);
}

// ============================================================================
// Part 2: Self-Contained Synthetic ECMA-335 PE32+ Fixture (A6/A7/A8/#7 + Negs)
// ============================================================================
struct Wave14Image {
    std::vector<U8> pe;

    U32 m_a6_create_span = 0;
    U32 m_a6_custom_empty = 0;
    U32 m_a6_memory_get_span = 0;
    U32 m_a6_neg_nonzero_nullref = 0;
    U32 m_a6_neg_local_zero = 0;
    U32 m_a6_exploit_direct_null_nonzero = 0;
    U32 m_a6_exploit_dynamic_null_len = 0;
    U32 m_a6_exploit_mixed_zero_nonzero = 0;
    U32 m_a6_exploit_rospan_null_nonzero = 0;
    U32 m_a6_exploit_ternary_null_custom = 0;
    U32 m_a6_positive_nonnull_and_zeronull = 0;
    U32 m_a6_exploit_nonvirt_empty = 0;
    U32 m_a6_exploit_nonvirt_local = 0;
    U32 m_a6_exploit_zeroargs_poison_int = 0;
    U32 m_a6_exploit_zeroargs_poison_roint = 0;
    U32 m_a6_positive_multihop_nullzero = 0;
    U32 m_a8_ctor_order_zeroarg = 0;

    U32 m_a7_custom_nonescaping = 0;
    U32 m_a7_corelib_trim_elem = 0;
    U32 m_a7_neg_capture_ref = 0;
    U32 m_a7_neg_write_rospan = 0;

    U32 m_a8_custom_ctor_enum = 0;
    U32 m_a8_corelib_asspan_slice = 0;
    U32 m_a8_corelib_arrseg_asspan = 0;
    U32 m_a8_virtual_span = 0;
    U32 m_a8_neg_virtual_empty = 0;
    U32 m_a8_neg_ctor_local = 0;

    U32 m_h7_char_format = 0;
    U32 m_h7_struct_format = 0;
    U32 m_h7_class_hierarchy = 0;
    U32 m_h7_neg_struct_missing = 0;
    U32 m_h7_neg_struct_reads = 0;
    U32 m_h7_neg_class_one_bad = 0;
    U32 m_h7_neg_uninit_this = 0;

    explicit Wave14Image(const metadata::CliImage& core) {
        const auto& ct = core.tables();
        const U16 core_maj = static_cast<U16>(ct.column(0x20000001u, 1));
        const U16 core_min = static_cast<U16>(ct.column(0x20000001u, 2));
        const U16 core_bld = static_cast<U16>(ct.column(0x20000001u, 3));
        const U16 core_rev = static_cast<U16>(ct.column(0x20000001u, 4));
        const U32 core_flags = ct.column(0x20000001u, 5);
        const auto core_pk = ct.blob(ct.column(0x20000001u, 6));

        std::vector<U8> strings{0};
        auto add_str = [&](const char* s) -> U16 {
            const U16 off = static_cast<U16>(strings.size());
            while (*s) strings.push_back(static_cast<U8>(*s++));
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs{0};
        auto add_blob = [&](const std::vector<U8>& b) -> U16 {
            const U16 off = static_cast<U16>(blobs.size());
            const auto len = enc_u32(static_cast<U32>(b.size()));
            blobs.insert(blobs.end(), len.begin(), len.end());
            blobs.insert(blobs.end(), b.begin(), b.end());
            return off;
        };
        auto add_blob_raw = [&](Bytes b) -> U16 {
            return add_blob(std::vector<U8>(b.data, b.data + b.size));
        };

        struct TypeRefRow { U16 scope, name, ns; };
        struct TypeDefRow { U32 flags; U16 name, ns, extends, flist, mlist; };
        struct FieldRow { U16 flags, name, sig; };
        struct MethodRow { U32 rva; U16 impl, flags, name, sig, param; };
        struct IfaceRow { U16 cls, iface; };
        struct MemberRefRow { U16 parent, name, sig; };
        struct CaRow { U16 parent, type, value; };
        struct GenParamRow { U16 number, flags, owner, name; };
        struct MethodSpecRow { U16 method, sig; };

        std::vector<TypeRefRow> type_refs;
        std::vector<TypeDefRow> types;
        std::vector<FieldRow> fields;
        std::vector<MethodRow> methods;
        std::vector<IfaceRow> ifaces;
        std::vector<MemberRefRow> mrefs;
        std::vector<CaRow> cas;
        std::vector<U16> standalones;
        std::vector<U16> tspecs;
        std::vector<GenParamRow> gparams;
        std::vector<MethodSpecRow> mspecs;

        auto add_tr = [&](const char* ns, const char* name) -> U32 {
            // ResolutionScope coded index: AssemblyRef 1 = (1 << 2) | 2 = 6
            type_refs.push_back({6, add_str(name), add_str(ns)});
            return 0x01000000u | static_cast<U32>(type_refs.size());
        };
        auto td_or_ref = [](U32 tok) -> U16 {
            const U32 row = tok & 0x00ffffffu;
            const U32 tbl = tok >> 24;
            if (tbl == 0x02u) return static_cast<U16>((row << 2) | 0u);
            if (tbl == 0x01u) return static_cast<U16>((row << 2) | 1u);
            return static_cast<U16>((row << 2) | 2u);
        };
        auto mr_parent = [](U32 tok) -> U16 {
            const U32 row = tok & 0x00ffffffu;
            const U32 tbl = tok >> 24;
            if (tbl == 0x02u) return static_cast<U16>((row << 3) | 0u);
            if (tbl == 0x01u) return static_cast<U16>((row << 3) | 1u);
            return static_cast<U16>((row << 3) | 4u);
        };
        auto add_mr = [&](U32 parent_tok, const char* name, const std::vector<U8>& sig) -> U32 {
            mrefs.push_back({mr_parent(parent_tok), add_str(name), add_blob(sig)});
            return 0x0a000000u | static_cast<U32>(mrefs.size());
        };
        auto add_ts = [&](const std::vector<U8>& sig) -> U32 {
            tspecs.push_back(add_blob(sig));
            return 0x1b000000u | static_cast<U32>(tspecs.size());
        };
        auto add_ms = [&](U32 method_tok, const std::vector<U8>& sig) -> U32 {
            const U32 row = method_tok & 0x00ffffffu;
            const U16 coded = static_cast<U16>((row << 1) | ((method_tok >> 24) == 0x0au ? 1u : 0u));
            mspecs.push_back({coded, add_blob(sig)});
            return 0x2b000000u | static_cast<U32>(mspecs.size());
        };
        auto add_lsig = [&](const std::vector<U8>& sig) -> U32 {
            standalones.push_back(add_blob(sig));
            return 0x11000000u | static_cast<U32>(standalones.size());
        };

        // CoreLib TypeRefs
        const U32 tr_obj = add_tr("System", "Object");                               // 1
        const U32 tr_vt = add_tr("System", "ValueType");                             // 2
        const U32 tr_i32 = add_tr("System", "Int32");                                // 3
        const U32 tr_char = add_tr("System", "Char");                                // 4
        const U32 tr_span = add_tr("System", "Span`1");                              // 5
        const U32 tr_rospan = add_tr("System", "ReadOnlySpan`1");                    // 6
        const U32 tr_unsafe = add_tr("System.Runtime.CompilerServices", "Unsafe");   // 7
        const U32 tr_mm = add_tr("System.Runtime.InteropServices", "MemoryMarshal"); // 8
        const U32 tr_byreflike = add_tr("System.Runtime.CompilerServices", "IsByRefLikeAttribute"); // 9
        const U32 tr_isf = add_tr("System", "ISpanFormattable");                     // 10
        const U32 tr_ifp = add_tr("System", "IFormatProvider");                      // 11
        const U32 tr_gc = add_tr("System", "GC");                                    // 12
        const U32 tr_memext = add_tr("System", "MemoryExtensions");                  // 13
        const U32 tr_arrseg = add_tr("System", "ArraySegment`1");                    // 14
        const U32 tr_memory = add_tr("System", "Memory`1");                          // 15
        const U32 tr_in_attr = add_tr("System.Runtime.InteropServices", "InAttribute"); // 16

        // Encoded TypeDefOrRef tokens for signatures
        auto sig_type = [&](U8 kind, U32 tok) {
            std::vector<U8> out{kind};
            const auto e = enc_u32(td_or_ref(tok));
            out.insert(out.end(), e.begin(), e.end());
            return out;
        };
        auto sig_gen = [&](U8 kind, U32 tok, const std::vector<U8>& arg) {
            std::vector<U8> out{0x15, kind};
            const auto e = enc_u32(td_or_ref(tok));
            out.insert(out.end(), e.begin(), e.end());
            out.push_back(0x01);
            out.insert(out.end(), arg.begin(), arg.end());
            return out;
        };

        const auto st_span_i32 = sig_gen(0x11, tr_span, {0x08});
        const auto st_span_char = sig_gen(0x11, tr_span, {0x03});
        const auto st_rospan_i32 = sig_gen(0x11, tr_rospan, {0x08});
        const auto st_rospan_char = sig_gen(0x11, tr_rospan, {0x03});
        const auto st_arrseg_i32 = sig_gen(0x11, tr_arrseg, {0x08});
        const auto st_memory_i32 = sig_gen(0x11, tr_memory, {0x08});
        const auto st_ifp = sig_type(0x12, tr_ifp);

        const U32 ts_span_i32 = add_ts(st_span_i32);
        const U32 ts_span_char = add_ts(st_span_char);
        const U32 ts_rospan_i32 = add_ts(st_rospan_i32);
        const U32 ts_rospan_char = add_ts(st_rospan_char);
        const U32 ts_arrseg_i32 = add_ts(st_arrseg_i32);
        const U32 ts_memory_i32 = add_ts(st_memory_i32);
        const U32 ts_mvar0 = add_ts({0x1e, 0x00});
        const U32 ts_char = add_ts({0x03});

        // CoreLib MemberRefs
        const U32 mr_obj_ctor = add_mr(tr_obj, ".ctor", {0x20, 0x00, 0x01});
        const U32 mr_byreflike_ctor = add_mr(tr_byreflike, ".ctor", {0x20, 0x00, 0x01});
        const U32 mr_gc_collect = add_mr(tr_gc, "Collect", {0x00, 0x00, 0x01});
        const U32 mr_nullref = add_mr(tr_unsafe, "NullRef", {0x10, 0x01, 0x00, 0x10, 0x1e, 0x00});
        const U32 ms_nullref_i32 = add_ms(mr_nullref, {0x0a, 0x01, 0x08});
        std::vector<U8> sig_createspan{0x10, 0x01, 0x02};
        const auto st_span_m0 = sig_gen(0x11, tr_span, {0x1e, 0x00});
        sig_createspan.insert(sig_createspan.end(), st_span_m0.begin(), st_span_m0.end());
        app_bytes(sig_createspan, {0x10, 0x1e, 0x00, 0x08});
        const U32 mr_createspan = add_mr(tr_mm, "CreateSpan", sig_createspan);
        const U32 ms_createspan_i32 = add_ms(mr_createspan, {0x0a, 0x01, 0x08});
        const auto st_rospan_m0 = sig_gen(0x11, tr_rospan, {0x1e, 0x00});
        std::vector<U8> sig_createrospan{0x10, 0x01, 0x02};
        sig_createrospan.insert(sig_createrospan.end(), st_rospan_m0.begin(), st_rospan_m0.end());
        app_bytes(sig_createrospan, {0x10, 0x1e, 0x00, 0x08});
        const U32 mr_createrospan = add_mr(tr_mm, "CreateReadOnlySpan", sig_createrospan);
        const U32 ms_createrospan_i32 = add_ms(mr_createrospan, {0x0a, 0x01, 0x08});
        std::vector<U8> sig_getref{0x10, 0x01, 0x01, 0x10, 0x1e, 0x00};
        sig_getref.insert(sig_getref.end(), st_span_m0.begin(), st_span_m0.end());
        const U32 mr_getref = add_mr(tr_mm, "GetReference", sig_getref);
        const U32 ms_getref_i32 = add_ms(mr_getref, {0x0a, 0x01, 0x08});
        const U32 ms_getref_char = add_ms(mr_getref, {0x0a, 0x01, 0x03});
        const U32 mr_span_i32_len = add_mr(ts_span_i32, "get_Length", {0x20, 0x00, 0x08});
        const U32 mr_span_i32_item = add_mr(ts_span_i32, "get_Item", {0x20, 0x01, 0x10, 0x13, 0x00, 0x08});
        const U32 mr_span_char_ctor_arr = add_mr(ts_span_char, ".ctor", {0x20, 0x01, 0x01, 0x1d, 0x13, 0x00});
        const U32 mr_rospan_i32_ctor_arr = add_mr(ts_rospan_i32, ".ctor", {0x20, 0x01, 0x01, 0x1d, 0x13, 0x00});
        const U32 mr_rospan_i32_len = add_mr(ts_rospan_i32, "get_Length", {0x20, 0x00, 0x08});
        std::vector<U8> sig_rospan_item{0x20, 0x01, 0x1f};
        const auto in_enc = enc_u32(td_or_ref(tr_in_attr));
        sig_rospan_item.insert(sig_rospan_item.end(), in_enc.begin(), in_enc.end());
        app_bytes(sig_rospan_item, {0x10, 0x13, 0x00, 0x08});
        const U32 mr_rospan_i32_item = add_mr(ts_rospan_i32, "get_Item", sig_rospan_item);
        // MemoryExtensions::Trim<T>(ReadOnlySpan<T>, T) -> ReadOnlySpan<T>
        std::vector<U8> sig_trim_elem{0x10, 0x01, 0x02};
        sig_trim_elem.insert(sig_trim_elem.end(), st_rospan_m0.begin(), st_rospan_m0.end());
        sig_trim_elem.insert(sig_trim_elem.end(), st_rospan_m0.begin(), st_rospan_m0.end());
        app_bytes(sig_trim_elem, {0x1e, 0x00});
        const U32 mr_trim_elem = add_mr(tr_memext, "Trim", sig_trim_elem);
        const U32 ms_trim_i32 = add_ms(mr_trim_elem, {0x0a, 0x01, 0x08});
        // MemoryExtensions::AsSpan<T>(T[], int, int) -> Span<T>
        std::vector<U8> sig_asspan_slice{0x10, 0x01, 0x03};
        sig_asspan_slice.insert(sig_asspan_slice.end(), st_span_m0.begin(), st_span_m0.end());
        app_bytes(sig_asspan_slice, {0x1d, 0x1e, 0x00, 0x08, 0x08});
        const U32 mr_asspan_slice = add_mr(tr_memext, "AsSpan", sig_asspan_slice);
        const U32 ms_asspan_i32 = add_ms(mr_asspan_slice, {0x0a, 0x01, 0x08});
        // ArraySegment<int>::.ctor(int[], int, int) & MemoryExtensions::AsSpan<T>(ArraySegment<T>) -> Span<T>
        const U32 mr_arrseg_ctor = add_mr(ts_arrseg_i32, ".ctor", {0x20, 0x03, 0x01, 0x1d, 0x13, 0x00, 0x08, 0x08});
        const auto st_arrseg_m0 = sig_gen(0x11, tr_arrseg, {0x1e, 0x00});
        std::vector<U8> sig_memext_arrseg{0x10, 0x01, 0x01};
        sig_memext_arrseg.insert(sig_memext_arrseg.end(), st_span_m0.begin(), st_span_m0.end());
        sig_memext_arrseg.insert(sig_memext_arrseg.end(), st_arrseg_m0.begin(), st_arrseg_m0.end());
        const U32 mr_memext_arrseg = add_mr(tr_memext, "AsSpan", sig_memext_arrseg);
        const U32 ms_memext_arrseg_i32 = add_ms(mr_memext_arrseg, {0x0a, 0x01, 0x08});
        // Memory<int>::.ctor(int[]) & get_Span() -> Span<int>
        std::vector<U8> sig_ret_span_var0{0x20, 0x00};
        const auto st_span_var0 = sig_gen(0x11, tr_span, {0x13, 0x00});
        sig_ret_span_var0.insert(sig_ret_span_var0.end(), st_span_var0.begin(), st_span_var0.end());
        const U32 mr_memory_ctor = add_mr(ts_memory_i32, ".ctor", {0x20, 0x01, 0x01, 0x1d, 0x13, 0x00});
        const U32 mr_memory_span = add_mr(ts_memory_i32, "get_Span", sig_ret_span_var0);
        std::vector<U8> sig_tryformat{0x20, 0x04, 0x02};
        sig_tryformat.insert(sig_tryformat.end(), st_span_char.begin(), st_span_char.end());
        app_bytes(sig_tryformat, {0x10, 0x08});
        sig_tryformat.insert(sig_tryformat.end(), st_rospan_char.begin(), st_rospan_char.end());
        sig_tryformat.insert(sig_tryformat.end(), st_ifp.begin(), st_ifp.end());
        const U32 mr_isf_tryformat = add_mr(tr_isf, "TryFormat", sig_tryformat);

        // Planned TypeDef numbers (1-indexed):
        // 1: <Module>
        // 2: CustomSpan (ref struct: ref int _r; int _len)
        // 3: CustomEnum (ref struct: CustomSpan _span; int _index)
        // 4: SpanProv (abstract class)
        // 5: ArraySpanProv (: SpanProv)
        // 6: EmptySpanProv (: SpanProv)
        // 7: GoodFmt (struct : ISpanFormattable)
        // 8: BadFmtMissing (struct : ISpanFormattable)
        // 9: BadFmtReadsOut (struct : ISpanFormattable)
        // 10: FmtBase (abstract class : ISpanFormattable)
        // 11: FmtClassA (: FmtBase)
        // 12: FmtClassB (: FmtBase)
        // 13: MixedBase (abstract class : ISpanFormattable)
        // 14: MixedGood (: MixedBase)
        // 15: MixedBad (: MixedBase)
        // 16: ZeroArgSpan (ref struct with 0-arg .ctor())
        // 17: NonVirtProv (concrete class with non-virtual GetSpan methods)
        // 18: Tests (static class)
        constexpr U32 td_cspan = 0x02000002u;
        constexpr U32 td_cenum = 0x02000003u;
        constexpr U32 td_sprov = 0x02000004u;
        constexpr U32 td_gfmt = 0x02000007u;
        constexpr U32 td_bfmt_miss = 0x02000008u;
        constexpr U32 td_bfmt_read = 0x02000009u;
        constexpr U32 td_fbase = 0x0200000au;
        constexpr U32 td_mbase = 0x0200000du;
        constexpr U32 td_zspan = 0x02000010u;
        constexpr U32 td_nvprov = 0x02000011u;

        const auto st_cspan = sig_type(0x11, td_cspan);
        const auto st_cenum = sig_type(0x11, td_cenum);
        const auto st_sprov = sig_type(0x12, td_sprov);
        const auto st_gfmt = sig_type(0x11, td_gfmt);
        const auto st_bfmt_miss = sig_type(0x11, td_bfmt_miss);
        const auto st_bfmt_read = sig_type(0x11, td_bfmt_read);
        const auto st_fbase = sig_type(0x12, td_fbase);
        const auto st_mbase = sig_type(0x12, td_mbase);
        const auto st_zspan = sig_type(0x11, td_zspan);
        const auto st_nvprov = sig_type(0x12, td_nvprov);
        const U32 ts_zspan = add_ts(st_zspan);

        // IL section layout (RVA 0x2000)
        std::vector<U8> code;
        auto emit_method = [&](const std::vector<U8>& il, U16 max_stack, U32 lsig, bool init_locals) -> U32 {
            while (code.size() % 4) code.push_back(0);
            const U32 rva = 0x2000u + static_cast<U32>(code.size());
            if (il.size() < 64 && max_stack <= 8 && lsig == 0 && init_locals) {
                code.push_back(static_cast<U8>((il.size() << 2) | 0x02u));
                code.insert(code.end(), il.begin(), il.end());
            } else {
                const U16 flags = static_cast<U16>(0x3003u | (init_locals ? 0x0010u : 0x0000u));
                code.push_back(static_cast<U8>(flags & 0xffu));
                code.push_back(static_cast<U8>(flags >> 8));
                code.push_back(static_cast<U8>(max_stack & 0xffu));
                code.push_back(static_cast<U8>(max_stack >> 8));
                app_u32(code, static_cast<U32>(il.size()));
                app_u32(code, lsig);
                code.insert(code.end(), il.begin(), il.end());
            }
            return rva;
        };

        auto begin_type = [&](U32 flags, const char* name, U32 extends_tok) {
            types.push_back({flags, add_str(name), add_str(""),
                             extends_tok ? td_or_ref(extends_tok) : U16{0},
                             static_cast<U16>(fields.size() + 1),
                             static_cast<U16>(methods.size() + 1)});
        };
        auto add_field = [&](U16 flags, const char* name, const std::vector<U8>& sig) -> U32 {
            fields.push_back({flags, add_str(name), add_blob(sig)});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        auto add_method = [&](U16 flags, const char* name, const std::vector<U8>& sig,
                              const std::vector<U8>& il, U16 max_stack = 8, U32 lsig = 0,
                              bool init_locals = true) -> U32 {
            const U32 rva = il.empty() ? 0u : emit_method(il, max_stack, lsig, init_locals);
            methods.push_back({rva, 0, flags, add_str(name), add_blob(sig), 1});
            return 0x06000000u | static_cast<U32>(methods.size());
        };

        // Signature builders
        auto sig_ctor_void = [&](std::initializer_list<U8> p, U8 n) {
            std::vector<U8> s{0x20, n, 0x01};
            s.insert(s.end(), p.begin(), p.end());
            return s;
        };
        const std::vector<U8> sig_i32_i32{0x00, 0x01, 0x08, 0x08};

        // Local sigs
        const U32 lsig_i32 = add_lsig({0x07, 0x01, 0x08});
        const U32 lsig_span_i32 = add_lsig([&] {
            std::vector<U8> s{0x07, 0x01};
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }());
        const U32 lsig_cspan = add_lsig([&] {
            std::vector<U8> s{0x07, 0x01};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            return s;
        }());
        const U32 lsig_arr_cspan = add_lsig([&] {
            std::vector<U8> s{0x07, 0x02, 0x1d, 0x08};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            return s;
        }());
        const U32 lsig_arr_cenum_i32 = add_lsig([&] {
            std::vector<U8> s{0x07, 0x03, 0x1d, 0x08};
            s.insert(s.end(), st_cenum.begin(), st_cenum.end());
            s.push_back(0x08);
            return s;
        }());
        const U32 lsig_arr_rospan = add_lsig([&] {
            std::vector<U8> s{0x07, 0x02, 0x1d, 0x08};
            s.insert(s.end(), st_rospan_i32.begin(), st_rospan_i32.end());
            return s;
        }());
        const U32 lsig_fmt_generic = add_lsig([&] {
            // locals: char[] buf (0), int written (1), ReadOnlySpan<char> empty (2), int acc (3), int i (4)
            std::vector<U8> s{0x07, 0x05, 0x1d, 0x03, 0x08};
            s.insert(s.end(), st_rospan_char.begin(), st_rospan_char.end());
            app_bytes(s, {0x08, 0x08});
            return s;
        }());
        const U32 lsig_uninit_this = add_lsig([&] {
            // locals: !!0 val (0), char[] buf (1), int written (2), ReadOnlySpan<char> empty (3)
            std::vector<U8> s{0x07, 0x04, 0x1e, 0x00, 0x1d, 0x03, 0x08};
            s.insert(s.end(), st_rospan_char.begin(), st_rospan_char.end());
            return s;
        }());
        const U32 lsig_gfmt = add_lsig([&] {
            std::vector<U8> s{0x07, 0x01};
            s.insert(s.end(), st_gfmt.begin(), st_gfmt.end());
            return s;
        }());
        const U32 lsig_bfmt_miss = add_lsig([&] {
            std::vector<U8> s{0x07, 0x01};
            s.insert(s.end(), st_bfmt_miss.begin(), st_bfmt_miss.end());
            return s;
        }());
        const U32 lsig_bfmt_read = add_lsig([&] {
            std::vector<U8> s{0x07, 0x01};
            s.insert(s.end(), st_bfmt_read.begin(), st_bfmt_read.end());
            return s;
        }());
        const U32 lsig_sprov_span = add_lsig([&] {
            std::vector<U8> s{0x07, 0x02};
            s.insert(s.end(), st_sprov.begin(), st_sprov.end());
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }());
        const U32 lsig_arr_span = add_lsig([&] {
            std::vector<U8> s{0x07, 0x02, 0x1d, 0x08};
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }());
        const U32 lsig_arrseg_span = add_lsig([&] {
            std::vector<U8> s{0x07, 0x03, 0x1d, 0x08};
            s.insert(s.end(), st_arrseg_i32.begin(), st_arrseg_i32.end());
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }());
        const U32 lsig_memory_span = add_lsig([&] {
            std::vector<U8> s{0x07, 0x02};
            s.insert(s.end(), st_memory_i32.begin(), st_memory_i32.end());
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }());
        const U32 lsig_rospan_i32 = add_lsig([&] {
            std::vector<U8> s{0x07, 0x01};
            s.insert(s.end(), st_rospan_i32.begin(), st_rospan_i32.end());
            return s;
        }());
        const U32 lsig_two_spans = add_lsig([&] {
            std::vector<U8> s{0x07, 0x02};
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }());
        const U32 lsig_arr_two_spans = add_lsig([&] {
            std::vector<U8> s{0x07, 0x03, 0x1d, 0x08};
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }());
        const U32 lsig_ref_i32 = add_lsig({0x07, 0x01, 0x10, 0x08});
        const U32 lsig_zspan_pair = add_lsig([&] {
            std::vector<U8> s{0x07, 0x02};
            s.insert(s.end(), st_zspan.begin(), st_zspan.end());
            s.insert(s.end(), st_zspan.begin(), st_zspan.end());
            return s;
        }());
        const U32 lsig_nvprov_span = add_lsig([&] {
            std::vector<U8> s{0x07, 0x02};
            s.insert(s.end(), st_nvprov.begin(), st_nvprov.end());
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }());

        // TypeDef 1: <Module>
        begin_type(0x00000000u, "<Module>", 0);

        // TypeDef 2: CustomSpan (ref struct: ref int _r; int _len)
        begin_type(0x00000109u, "CustomSpan", tr_vt);
        const U32 f_cspan_r = add_field(0x0006u, "_r", {0x06, 0x10, 0x08});
        const U32 f_cspan_len = add_field(0x0006u, "_len", {0x06, 0x08});
        // CustomSpan::.ctor(ref int r, int len)
        const U32 m_cspan_ctor_ref = add_method(0x1886u, ".ctor", sig_ctor_void({0x10, 0x08, 0x08}, 2), [&] {
            std::vector<U8> il{0x02, 0x03, 0x7d}; app_u32(il, f_cspan_r);
            app_bytes(il, {0x02, 0x04, 0x7d}); app_u32(il, f_cspan_len);
            il.push_back(0x2a);
            return il;
        }());
        // CustomSpan::.ctor(int[] arr, int start) -- non-trivial ctor_body using ldelema!
        const U32 m_cspan_ctor_arr = add_method(0x1886u, ".ctor", sig_ctor_void({0x1d, 0x08, 0x08}, 2), [&] {
            // this._r = ref arr[start]; this._len = arr.Length - start;
            std::vector<U8> il{0x02, 0x03, 0x04, 0x8f}; app_u32(il, tr_i32);
            il.push_back(0x7d); app_u32(il, f_cspan_r);
            app_bytes(il, {0x02, 0x03, 0x8e, 0x69, 0x04, 0x59, 0x7d}); app_u32(il, f_cspan_len);
            il.push_back(0x2a);
            return il;
        }());
        // CustomSpan::.ctor(int x) -- NEGATIVE: stores local address into this._r!
        const U32 m_cspan_ctor_badlocal = add_method(0x1886u, ".ctor", sig_ctor_void({0x08}, 1), [&] {
            std::vector<U8> il{0x03, 0x0a, 0x02, 0x12, 0x00, 0x7d}; app_u32(il, f_cspan_r);
            app_bytes(il, {0x02, 0x17, 0x7d}); app_u32(il, f_cspan_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_i32);
        // CustomSpan::get_Length() -> int
        const U32 m_cspan_len = add_method(0x0886u, "get_Length", {0x20, 0x00, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x7b}; app_u32(il, f_cspan_len); il.push_back(0x2a);
            return il;
        }());
        // CustomSpan::get_First() -> ref int
        const U32 m_cspan_first = add_method(0x0886u, "get_First", {0x20, 0x00, 0x10, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x7b}; app_u32(il, f_cspan_r); il.push_back(0x2a);
            return il;
        }());

        // TypeDef 3: CustomEnum (ref struct: readonly CustomSpan _span; int _index)
        begin_type(0x00000109u, "CustomEnum", tr_vt);
        const U32 f_cenum_span = add_field(0x0026u, "_span", [&] {
            std::vector<U8> s{0x06}; s.insert(s.end(), st_cspan.begin(), st_cspan.end()); return s;
        }());
        const U32 f_cenum_idx = add_field(0x0006u, "_index", {0x06, 0x08});
        const U32 m_cenum_ctor = add_method(0x1886u, ".ctor", [&] {
            std::vector<U8> s{0x20, 0x01, 0x01};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            return s;
        }(), [&] {
            std::vector<U8> il{0x02, 0x03, 0x7d}; app_u32(il, f_cenum_span);
            app_bytes(il, {0x02, 0x15, 0x7d}); app_u32(il, f_cenum_idx); // _index = -1
            il.push_back(0x2a);
            return il;
        }());
        const U32 m_cenum_movenext = add_method(0x0086u, "MoveNext", {0x20, 0x00, 0x02}, [&] {
            // int n = _index + 1; if (n < _span._len) { _index = n; return true; } return false;
            std::vector<U8> il{0x02, 0x7b}; app_u32(il, f_cenum_idx);
            app_bytes(il, {0x17, 0x58, 0x0a, 0x06, 0x02, 0x7c}); app_u32(il, f_cenum_span);
            il.push_back(0x28); app_u32(il, m_cspan_len);
            app_bytes(il, {0x34, 0x09}); // bge.s +9 -> return 0
            app_bytes(il, {0x02, 0x06, 0x7d}); app_u32(il, f_cenum_idx);
            app_bytes(il, {0x17, 0x2a, 0x16, 0x2a});
            return il;
        }(), 4, lsig_i32);
        const U32 m_cenum_current = add_method(0x0886u, "get_Current", {0x20, 0x00, 0x10, 0x08}, [&] {
            // return ref _span.First;
            std::vector<U8> il{0x02, 0x7c}; app_u32(il, f_cenum_span);
            il.push_back(0x28); app_u32(il, m_cspan_first);
            il.push_back(0x2a);
            return il;
        }());

        // TypeDef 4: SpanProv (abstract class)
        begin_type(0x00100081u, "SpanProv", tr_obj);
        const U32 m_sprov_ctor = add_method(0x1886u, ".ctor", {0x20, 0x00, 0x01}, [&] {
            std::vector<U8> il{0x02, 0x28}; app_u32(il, mr_obj_ctor); il.push_back(0x2a);
            return il;
        }());
        const auto sig_ret_span_i32 = [&] {
            std::vector<U8> s{0x20, 0x00};
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            return s;
        }();
        const U32 m_sprov_get = add_method(0x05c6u, "GetSpan", sig_ret_span_i32, {});

        // TypeDef 5: ArraySpanProv (: SpanProv)
        begin_type(0x00100001u, "ArraySpanProv", td_sprov);
        const U32 f_asprov_arr = add_field(0x0006u, "_arr", {0x06, 0x1d, 0x08});
        const U32 m_asprov_ctor = add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x1d, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x28}; app_u32(il, m_sprov_ctor);
            app_bytes(il, {0x02, 0x03, 0x7d}); app_u32(il, f_asprov_arr);
            il.push_back(0x2a);
            return il;
        }());
        (void)add_method(0x00c6u, "GetSpan", sig_ret_span_i32, [&] {
            // return MemoryMarshal.CreateSpan(ref _arr[0], _arr.Length);
            std::vector<U8> il{0x02, 0x7b}; app_u32(il, f_asprov_arr);
            app_bytes(il, {0x16, 0x8f}); app_u32(il, tr_i32);
            app_bytes(il, {0x02, 0x7b}); app_u32(il, f_asprov_arr);
            app_bytes(il, {0x8e, 0x69, 0x28}); app_u32(il, ms_createspan_i32);
            il.push_back(0x2a);
            return il;
        }());

        // TypeDef 6: EmptySpanProv (: SpanProv) -- NEGATIVE: returns default(Span<int>)
        begin_type(0x00100001u, "EmptySpanProv", td_sprov);
        const U32 m_esprov_ctor = add_method(0x1886u, ".ctor", {0x20, 0x00, 0x01}, [&] {
            std::vector<U8> il{0x02, 0x28}; app_u32(il, m_sprov_ctor); il.push_back(0x2a);
            return il;
        }());
        (void)add_method(0x00c6u, "GetSpan", sig_ret_span_i32, [&] {
            std::vector<U8> il{0x12, 0x00, 0xfe, 0x15}; app_u32(il, ts_span_i32);
            app_bytes(il, {0x06, 0x2a});
            return il;
        }(), 4, lsig_span_i32);

        // TypeDef 7: GoodFmt (struct : ISpanFormattable) -- writes out on both branches
        begin_type(0x00000109u, "GoodFmt", tr_vt);
        const U32 f_gfmt_v = add_field(0x0006u, "V", {0x06, 0x08});
        (void)add_method(0x01e6u, "TryFormat", sig_tryformat, [&] {
            // if (dst.Length < 1) { charsWritten = 0; return false; }
            // dst[0] = (char)('A' + (V & 15)); charsWritten = 1; return true;
            std::vector<U8> il{0x0f, 0x01, 0x28}; app_u32(il, mr_span_i32_len);
            // Wait: use Span<char>::get_Length!
            return il;
        }());
        // Fixup GoodFmt TryFormat properly using Span<char>::get_Length & get_Item
        methods.pop_back();
        const U32 mr_span_char_len = add_mr(ts_span_char, "get_Length", {0x20, 0x00, 0x08});
        auto make_tryformat_il = [&](U32 field_v, U8 base_ch, bool write_false, bool read_before_write) {
            std::vector<U8> il;
            if (read_before_write) {
                // int tmp = charsWritten; (reads uninitialized out before writing!)
                app_bytes(il, {0x04, 0x4a, 0x26});
            }
            // if (dst.Length < 1) -> false branch
            app_bytes(il, {0x0f, 0x01, 0x28}); app_u32(il, mr_span_char_len);
            app_bytes(il, {0x17, 0x35, 0x00}); // bge.s -> patched
            const std::size_t br_ok = il.size() - 1;
            const std::size_t after_br = il.size();
            if (write_false) {
                app_bytes(il, {0x04, 0x16, 0x54}); // charsWritten = 0
            }
            app_bytes(il, {0x16, 0x2a}); // return false
            il[br_ok] = static_cast<U8>(il.size() - after_br);
            // MemoryMarshal.GetReference(dst) = (char)(base_ch + (this.V & 15))
            app_bytes(il, {0x03, 0x28}); app_u32(il, ms_getref_char);
            app_bytes(il, {0x1f, base_ch, 0x02, 0x7b}); app_u32(il, field_v);
            app_bytes(il, {0x1f, 0x0f, 0x5f, 0x58, 0xd1, 0x53}); // add; conv.u2; stind.i2
            app_bytes(il, {0x04, 0x17, 0x54, 0x17, 0x2a});       // charsWritten = 1; return true
            return il;
        };
        (void)add_method(0x01e6u, "TryFormat", sig_tryformat,
                         make_tryformat_il(f_gfmt_v, 'A', true, false));

        // TypeDef 8: BadFmtMissing (struct : ISpanFormattable) -- forgets out write on false branch
        begin_type(0x00000109u, "BadFmtMissing", tr_vt);
        const U32 f_bfmt_miss_v = add_field(0x0006u, "V", {0x06, 0x08});
        (void)add_method(0x01e6u, "TryFormat", sig_tryformat,
                         make_tryformat_il(f_bfmt_miss_v, 'A', false, false));

        // TypeDef 9: BadFmtReadsOut (struct : ISpanFormattable) -- reads out before writing
        begin_type(0x00000109u, "BadFmtReadsOut", tr_vt);
        const U32 f_bfmt_read_v = add_field(0x0006u, "V", {0x06, 0x08});
        (void)add_method(0x01e6u, "TryFormat", sig_tryformat,
                         make_tryformat_il(f_bfmt_read_v, 'A', true, true));

        // TypeDef 10: FmtBase (abstract class : ISpanFormattable)
        begin_type(0x00100081u, "FmtBase", tr_obj);
        const U32 f_fbase_v = add_field(0x0006u, "V", {0x06, 0x08});
        const U32 m_fbase_ctor = add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x28}; app_u32(il, mr_obj_ctor);
            app_bytes(il, {0x02, 0x03, 0x7d}); app_u32(il, f_fbase_v);
            il.push_back(0x2a);
            return il;
        }());
        (void)add_method(0x05c6u, "TryFormat", sig_tryformat, {});

        // TypeDef 11: FmtClassA (: FmtBase) -- writes 'a' + (V & 15)
        begin_type(0x00100001u, "FmtClassA", td_fbase);
        const U32 m_fclsa_ctor = add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x03, 0x28}; app_u32(il, m_fbase_ctor); il.push_back(0x2a);
            return il;
        }());
        (void)add_method(0x00c6u, "TryFormat", sig_tryformat,
                         make_tryformat_il(f_fbase_v, 'a', true, false));

        // TypeDef 12: FmtClassB (: FmtBase) -- writes 'K' + (V & 15)
        begin_type(0x00100001u, "FmtClassB", td_fbase);
        const U32 m_fclsb_ctor = add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x03, 0x28}; app_u32(il, m_fbase_ctor); il.push_back(0x2a);
            return il;
        }());
        (void)add_method(0x00c6u, "TryFormat", sig_tryformat,
                         make_tryformat_il(f_fbase_v, 'K', true, false));

        // TypeDef 13: MixedBase (abstract class : ISpanFormattable)
        begin_type(0x00100081u, "MixedBase", tr_obj);
        const U32 f_mbase_v = add_field(0x0006u, "V", {0x06, 0x08});
        const U32 m_mbase_ctor = add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x28}; app_u32(il, mr_obj_ctor);
            app_bytes(il, {0x02, 0x03, 0x7d}); app_u32(il, f_mbase_v);
            il.push_back(0x2a);
            return il;
        }());
        (void)add_method(0x05c6u, "TryFormat", sig_tryformat, {});

        // TypeDef 14: MixedGood (: MixedBase)
        begin_type(0x00100001u, "MixedGood", td_mbase);
        const U32 m_mgood_ctor = add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x03, 0x28}; app_u32(il, m_mbase_ctor); il.push_back(0x2a);
            return il;
        }());
        (void)add_method(0x00c6u, "TryFormat", sig_tryformat,
                         make_tryformat_il(f_mbase_v, 'a', true, false));

        // TypeDef 15: MixedBad (: MixedBase) -- forgets out write on false branch!
        begin_type(0x00100001u, "MixedBad", td_mbase);
        const U32 m_mbad_ctor = add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x03, 0x28}; app_u32(il, m_mbase_ctor); il.push_back(0x2a);
            return il;
        }());
        (void)add_method(0x00c6u, "TryFormat", sig_tryformat,
                         make_tryformat_il(f_mbase_v, 'a', false, false));

        // TypeDef 16: ZeroArgSpan (ref struct with 0-arg .ctor() for DEFECT-W14-T4-4)
        begin_type(0x00000109u, "ZeroArgSpan", tr_vt);
        const U32 f_zspan_r = add_field(0x0006u, "_r", {0x06, 0x10, 0x08});
        const U32 f_zspan_tag = add_field(0x0006u, "_tag", {0x06, 0x08});
        (void)f_zspan_r;
        const U32 m_zspan_ctor = add_method(0x1886u, ".ctor", {0x20, 0x00, 0x01}, [&] {
            // *this = default(ZeroArgSpan); this._tag = 7;
            std::vector<U8> il{0x02, 0xfe, 0x15}; app_u32(il, ts_zspan);
            app_bytes(il, {0x02, 0x1d, 0x7d}); app_u32(il, f_zspan_tag);
            il.push_back(0x2a);
            return il;
        }());
        const U32 m_zspan_tag = add_method(0x0886u, "get_Tag", {0x20, 0x00, 0x08}, [&] {
            std::vector<U8> il{0x02, 0x7b}; app_u32(il, f_zspan_tag); il.push_back(0x2a);
            return il;
        }());

        // TypeDef 17: NonVirtProv (concrete class with NON-VIRTUAL GetSpan for DEFECT-W14-T4-2)
        begin_type(0x00100001u, "NonVirtProv", tr_obj);
        const U32 m_nvprov_ctor = add_method(0x1886u, ".ctor", {0x20, 0x00, 0x01}, [&] {
            std::vector<U8> il{0x02, 0x28}; app_u32(il, mr_obj_ctor); il.push_back(0x2a);
            return il;
        }());
        // Flags 0x0086: Public | HideBySig (NOT Virtual 0x0040!)
        const U32 m_nvprov_empty = add_method(0x0086u, "GetSpanEmpty", sig_ret_span_i32, [&] {
            std::vector<U8> il{0x12, 0x00, 0xfe, 0x15}; app_u32(il, ts_span_i32);
            app_bytes(il, {0x06, 0x2a});
            return il;
        }(), 4, lsig_span_i32);
        const U32 m_nvprov_local = add_method(0x0086u, "GetSpanLocal", sig_ret_span_i32, [&] {
            // int local = 42; return MemoryMarshal.CreateSpan(ref local, 1);
            std::vector<U8> il{0x1f, 0x2a, 0x0a, 0x12, 0x00, 0x17, 0x28};
            app_u32(il, ms_createspan_i32);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_i32);

        // TypeDef 18: Tests (static class)
        begin_type(0x00100181u, "Tests", tr_obj);

        // Helpers inside Tests
        // CustomHelperLen(CustomSpan s, int k) -> int
        const U32 m_helper_len = add_method(0x0096u, "HelperLen", [&] {
            std::vector<U8> s{0x00, 0x02, 0x08};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            s.push_back(0x08);
            return s;
        }(), [&] {
            std::vector<U8> il{0x0f, 0x00, 0x28}; app_u32(il, m_cspan_len);
            app_bytes(il, {0x03, 0x58, 0x2a});
            return il;
        }());
        // CustomTrim(CustomSpan s) -> CustomSpan (calls scalar HelperLen(s, 1), returns s)
        const U32 m_custom_trim = add_method(0x0096u, "CustomTrim", [&] {
            std::vector<U8> s{0x00, 0x01};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            return s;
        }(), [&] {
            std::vector<U8> il{0x02, 0x17, 0x28}; app_u32(il, m_helper_len);
            app_bytes(il, {0x26, 0x02, 0x2a});
            return il;
        }());
        // BadCaptureHelper(CustomSpan s, ref CustomSpan sink) -> int
        const U32 m_bad_capture_helper = add_method(0x0096u, "BadCapture", [&] {
            std::vector<U8> s{0x00, 0x02, 0x08};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            s.push_back(0x10);
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            return s;
        }(), {0x16, 0x2a});
        // BadTrimCapture(CustomSpan s) -> CustomSpan (calls BadCapture(s, ref local)) -> NEGATIVE!
        const U32 m_bad_trim_capture = add_method(0x0096u, "BadTrimCapture", [&] {
            std::vector<U8> s{0x00, 0x01};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            return s;
        }(), [&] {
            std::vector<U8> il{0x02, 0x12, 0x00, 0x28}; app_u32(il, m_bad_capture_helper);
            app_bytes(il, {0x26, 0x02, 0x2a});
            return il;
        }(), 4, lsig_cspan);

        // Generic FormatOne<T>(T value) -> int  [!init_locals = false! Tests #7 uninitialized out!]
        const U32 m_format_one = add_method(0x0096u, "FormatOne", {0x10, 0x01, 0x01, 0x08, 0x1e, 0x00}, [&] {
            std::vector<U8> il;
            // loc0 = new char[8];
            app_bytes(il, {0x1f, 0x08, 0x8d}); app_u32(il, tr_char);
            il.push_back(0x0a);
            // loc2 = default(ReadOnlySpan<char>)
            app_bytes(il, {0x12, 0x02, 0xfe, 0x15}); app_u32(il, ts_rospan_char);
            // GC.Collect() before constrained call (loc1 `written` is UNINITIALIZED!)
            il.push_back(0x28); app_u32(il, mr_gc_collect);
            // ldarga.s 0; new Span<char>(loc0); ldloca.s 1 (uninit out!); ldloc.2; ldnull;
            // constrained. !!0; callvirt ISpanFormattable::TryFormat
            app_bytes(il, {0x0f, 0x00, 0x06, 0x73}); app_u32(il, mr_span_char_ctor_arr);
            app_bytes(il, {0x12, 0x01, 0x08, 0x14, 0xfe, 0x16}); app_u32(il, ts_mvar0);
            il.push_back(0x6f); app_u32(il, mr_isf_tryformat);
            // brfalse.s -> return -1 (12 bytes: 0x07 + 0x20 u32 + 0x5a + 0x06 + 0x16 + 0x93 + 0x58 + 0x2a)
            app_bytes(il, {0x2c, 0x0c});
            // return loc1 * 1000 + loc0[0]
            app_bytes(il, {0x07, 0x20}); app_u32(il, 1000u);
            app_bytes(il, {0x5a, 0x06, 0x16, 0x93, 0x58, 0x2a}); // ldelem.u2; add; ret
            app_bytes(il, {0x15, 0x2a}); // return -1
            return il;
        }(), 8, lsig_fmt_generic, false); // init_locals = FALSE!

        // Generic BadUninitThis<T>() -> int [!init_locals = false! Uninit `this` to constrained callvirt!]
        const U32 m_bad_uninit_this = add_method(0x0096u, "BadUninitThis", {0x10, 0x01, 0x00, 0x08}, [&] {
            std::vector<U8> il;
            app_bytes(il, {0x1f, 0x08, 0x8d}); app_u32(il, tr_char);
            il.push_back(0x0b); // loc1 = new char[8]
            app_bytes(il, {0x12, 0x03, 0xfe, 0x15}); app_u32(il, ts_rospan_char);
            // ldloca.s 0 (UNINITIALIZED !!0 `this`!)
            app_bytes(il, {0x12, 0x00, 0x07, 0x73}); app_u32(il, mr_span_char_ctor_arr);
            app_bytes(il, {0x12, 0x02, 0x09, 0x14, 0xfe, 0x16}); app_u32(il, ts_mvar0);
            il.push_back(0x6f); app_u32(il, mr_isf_tryformat);
            il.push_back(0x2a);
            return il;
        }(), 8, lsig_uninit_this, false);

        // MethodSpecs for FormatOne<T>
        const U32 ms_fmt_char = add_ms(m_format_one, {0x0a, 0x01, 0x03});
        const U32 ms_fmt_gfmt = add_ms(m_format_one, [&] {
            std::vector<U8> s{0x0a, 0x01}; s.insert(s.end(), st_gfmt.begin(), st_gfmt.end()); return s;
        }());
        const U32 ms_fmt_fbase = add_ms(m_format_one, [&] {
            std::vector<U8> s{0x0a, 0x01}; s.insert(s.end(), st_fbase.begin(), st_fbase.end()); return s;
        }());
        const U32 ms_fmt_bfmt_miss = add_ms(m_format_one, [&] {
            std::vector<U8> s{0x0a, 0x01}; s.insert(s.end(), st_bfmt_miss.begin(), st_bfmt_miss.end()); return s;
        }());
        const U32 ms_fmt_bfmt_read = add_ms(m_format_one, [&] {
            std::vector<U8> s{0x0a, 0x01}; s.insert(s.end(), st_bfmt_read.begin(), st_bfmt_read.end()); return s;
        }());
        const U32 ms_fmt_mbase = add_ms(m_format_one, [&] {
            std::vector<U8> s{0x0a, 0x01}; s.insert(s.end(), st_mbase.begin(), st_mbase.end()); return s;
        }());
        const U32 ms_bad_uninit_gfmt = add_ms(m_bad_uninit_this, [&] {
            std::vector<U8> s{0x0a, 0x01}; s.insert(s.end(), st_gfmt.begin(), st_gfmt.end()); return s;
        }());

        // --- A6 Entrypoints ---
        m_a6_create_span = add_method(0x0096u, "A6_EmptyCreateSpan", sig_i32_i32, [&] {
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x16, 0x28}); app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x02, 0x58, 0x2a});
            return il;
        }(), 4, lsig_span_i32);

        m_a6_custom_empty = add_method(0x0096u, "A6_CustomEmptyNullRef", sig_i32_i32, [&] {
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x16, 0x73}); app_u32(il, m_cspan_ctor_ref);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x28}); app_u32(il, m_cspan_len);
            app_bytes(il, {0x02, 0x58, 0x2a});
            return il;
        }(), 4, lsig_cspan);

        m_a6_memory_get_span = add_method(0x0096u, "A6_MemoryGetSpan", sig_i32_i32, [&] {
            std::vector<U8> il{0x18, 0x8d}; app_u32(il, tr_i32);
            il.push_back(0x73); app_u32(il, mr_memory_ctor);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x28}); app_u32(il, mr_memory_span);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x02, 0x58, 0x2a});
            return il;
        }(), 4, lsig_memory_span);

        // MakeEmpty helper returning CustomSpan (triggers verify_borrow_return!)
        const U32 m_bad_nonzero_helper = add_method(0x0096u, "BadNonZeroNullRefHelper", [&] {
            std::vector<U8> s{0x00, 0x00}; s.insert(s.end(), st_cspan.begin(), st_cspan.end()); return s;
        }(), [&] {
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x17, 0x73}); app_u32(il, m_cspan_ctor_ref); // length = 1!
            il.push_back(0x2a);
            return il;
        }());
        m_a6_neg_nonzero_nullref = add_method(0x0096u, "A6_NegNonZeroNullRef", sig_i32_i32, [&] {
            std::vector<U8> il{0x28}; app_u32(il, m_bad_nonzero_helper);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x28}); app_u32(il, m_cspan_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_cspan);

        const U32 m_bad_local_zero_helper = add_method(0x0096u, "BadLocalZeroHelper", [&] {
            std::vector<U8> s{0x00, 0x00}; s.insert(s.end(), st_cspan.begin(), st_cspan.end()); return s;
        }(), [&] {
            std::vector<U8> il{0x12, 0x00, 0x16, 0x73}; app_u32(il, m_cspan_ctor_ref); // ldloca 0, len 0!
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_i32);
        m_a6_neg_local_zero = add_method(0x0096u, "A6_NegLocalZero", sig_i32_i32, [&] {
            std::vector<U8> il{0x28}; app_u32(il, m_bad_local_zero_helper);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x28}); app_u32(il, m_cspan_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_cspan);

        // Stage 14.2B A6/A8 adversarial entrypoints (DEFECT-W14-T4-1, -2, -4)
        m_a6_exploit_direct_null_nonzero = add_method(0x0096u, "A6_ExploitDirectNullNonZero", sig_i32_i32, [&] {
            // Span<int> s = MemoryMarshal.CreateSpan(ref Unsafe.NullRef<int>(), 10); return s[0];
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x1f, 0x0a, 0x28}); app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x16, 0x28}); app_u32(il, mr_span_i32_item);
            app_bytes(il, {0x4a, 0x2a});
            return il;
        }(), 4, lsig_span_i32);

        m_a6_exploit_dynamic_null_len = add_method(0x0096u, "A6_ExploitDynamicNullLen", sig_i32_i32, [&] {
            // Span<int> s = MemoryMarshal.CreateSpan(ref Unsafe.NullRef<int>(), x); return s.Length;
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x02, 0x28}); app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x28}); app_u32(il, mr_span_i32_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_span_i32);

        m_a6_exploit_mixed_zero_nonzero = add_method(0x0096u, "A6_ExploitMixedZeroNonZero", sig_i32_i32, [&] {
            // Span<int> s0 = CreateSpan(NullRef, 0); Span<int> s1 = CreateSpan(NullRef, 10); return s0.Length + s1.Length;
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x16, 0x28}); app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0a, 0x28}); app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x1f, 0x0a, 0x28}); app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0b, 0x12, 0x00, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x12, 0x01, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x58, 0x2a});
            return il;
        }(), 4, lsig_two_spans);

        m_a6_exploit_rospan_null_nonzero = add_method(0x0096u, "A6_ExploitRoSpanNullNonZero", sig_i32_i32, [&] {
            // ReadOnlySpan<int> ros = MemoryMarshal.CreateReadOnlySpan(ref Unsafe.NullRef<int>(), 10); return ros[0];
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x1f, 0x0a, 0x28}); app_u32(il, ms_createrospan_i32);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x16, 0x28}); app_u32(il, mr_rospan_i32_item);
            app_bytes(il, {0x4a, 0x2a});
            return il;
        }(), 4, lsig_rospan_i32);

        m_a6_positive_nonnull_and_zeronull = add_method(0x0096u, "A6_PositiveNonNullAndZeroNull", sig_i32_i32, [&] {
            // arr = new int[2]; arr[0] = x;
            // s1 = CreateSpan(ref arr[0], 2); s0 = CreateSpan(ref NullRef, 0);
            // return (s1.Length + s0.Length) * 100 + s1[0];
            std::vector<U8> il{0x18, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x16, 0x02, 0x9e});
            app_bytes(il, {0x06, 0x16, 0x8f}); app_u32(il, tr_i32);
            app_bytes(il, {0x18, 0x28}); app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0b, 0x28}); app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x16, 0x28}); app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0c, 0x12, 0x01, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x12, 0x02, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x58, 0x1f, 0x64, 0x5a, 0x12, 0x01, 0x16, 0x28}); app_u32(il, mr_span_i32_item);
            app_bytes(il, {0x4a, 0x58, 0x2a});
            return il;
        }(), 6, lsig_arr_two_spans);

        const U32 m_make_mixed_custom = add_method(0x0096u, "MakeMixedCustom", [&] {
            std::vector<U8> s{0x00, 0x02};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            app_bytes(s, {0x1d, 0x08, 0x08});
            return s;
        }(), [&] {
            // ref int r = ref (c != 0 ? ref a[0] : ref Unsafe.NullRef<int>()); return new CustomSpan(ref r, 10);
            std::vector<U8> il{0x03, 0x2c, 0x0a};
            app_bytes(il, {0x02, 0x16, 0x8f}); app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x2b, 0x06, 0x28}); app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x0a, 0x06, 0x1f, 0x0a, 0x73}); app_u32(il, m_cspan_ctor_ref);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_ref_i32);
        m_a6_exploit_ternary_null_custom = add_method(0x0096u, "A6_ExploitTernaryNullCustom", sig_i32_i32, [&] {
            std::vector<U8> il{0x17, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x02, 0x28}); app_u32(il, m_make_mixed_custom);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, m_cspan_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_arr_cspan);

        const U32 m_call_nonvirt_empty = add_method(0x0096u, "CallNonVirtEmpty", [&] {
            std::vector<U8> s{0x00, 0x01};
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            s.insert(s.end(), st_nvprov.begin(), st_nvprov.end());
            return s;
        }(), [&] {
            std::vector<U8> il{0x02, 0x6f}; app_u32(il, m_nvprov_empty); il.push_back(0x2a);
            return il;
        }());
        m_a6_exploit_nonvirt_empty = add_method(0x0096u, "A6_ExploitNonVirtEmpty", sig_i32_i32, [&] {
            std::vector<U8> il{0x73}; app_u32(il, m_nvprov_ctor);
            app_bytes(il, {0x0a, 0x06, 0x28}); app_u32(il, m_call_nonvirt_empty);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, mr_span_i32_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_nvprov_span);

        const U32 m_call_nonvirt_local = add_method(0x0096u, "CallNonVirtLocal", [&] {
            std::vector<U8> s{0x00, 0x01};
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            s.insert(s.end(), st_nvprov.begin(), st_nvprov.end());
            return s;
        }(), [&] {
            std::vector<U8> il{0x02, 0x6f}; app_u32(il, m_nvprov_local); il.push_back(0x2a);
            return il;
        }());
        m_a6_exploit_nonvirt_local = add_method(0x0096u, "A6_ExploitNonVirtLocal", sig_i32_i32, [&] {
            std::vector<U8> il{0x73}; app_u32(il, m_nvprov_ctor);
            app_bytes(il, {0x0a, 0x06, 0x28}); app_u32(il, m_call_nonvirt_local);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, mr_span_i32_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_nvprov_span);

        // Stage 14.3B DEFECT-W14-T4-5 regressions: conditional zero_args must NEVER poison fresh NullRef
        const std::vector<U8> sig_refi32_i32_to_i32{0x00, 0x02, 0x08, 0x10, 0x08, 0x08};
        const U32 m_poison_zeroargs_int = add_method(0x0096u, "PoisonZeroArgs_Int", sig_refi32_i32_to_i32, [&] {
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x03, 0x28}); app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x16, 0x28}); app_u32(il, mr_span_i32_item);
            app_bytes(il, {0x4a, 0x2a});
            return il;
        }(), 4, lsig_span_i32);
        m_a6_exploit_zeroargs_poison_int = add_method(0x0096u, "A6_ExploitZeroArgsPoisonInt", sig_i32_i32, [&] {
            std::vector<U8> il{0x17, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x02, 0x16, 0x2f, 0x0c, 0x28}); app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x16, 0x28}); app_u32(il, m_poison_zeroargs_int);
            app_bytes(il, {0x2a, 0x06, 0x16, 0x8f}); app_u32(il, tr_i32);
            app_bytes(il, {0x1f, 0x0a, 0x28}); app_u32(il, m_poison_zeroargs_int);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_arr_span);

        const U32 m_poison_zeroargs_roint = add_method(0x0096u, "PoisonZeroArgs_RoInt", sig_refi32_i32_to_i32, [&] {
            std::vector<U8> il{0x28}; app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x03, 0x28}); app_u32(il, ms_createrospan_i32);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x16, 0x28}); app_u32(il, mr_rospan_i32_item);
            app_bytes(il, {0x4a, 0x2a});
            return il;
        }(), 4, lsig_rospan_i32);
        m_a6_exploit_zeroargs_poison_roint = add_method(0x0096u, "A6_ExploitZeroArgsPoisonRoInt", sig_i32_i32, [&] {
            std::vector<U8> il{0x17, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x02, 0x16, 0x2f, 0x0c, 0x28}); app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x16, 0x28}); app_u32(il, m_poison_zeroargs_roint);
            app_bytes(il, {0x2a, 0x06, 0x16, 0x8f}); app_u32(il, tr_i32);
            app_bytes(il, {0x1f, 0x0a, 0x28}); app_u32(il, m_poison_zeroargs_roint);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_arr_span);

        const U32 m_hop2 = add_method(0x0096u, "Hop2NullZero", sig_refi32_i32_to_i32, [&] {
            std::vector<U8> il{0x02, 0x03, 0x28}; app_u32(il, ms_createspan_i32);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x28}); app_u32(il, mr_span_i32_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_span_i32);
        const U32 m_hop1 = add_method(0x0096u, "Hop1NullZero", sig_refi32_i32_to_i32, [&] {
            std::vector<U8> il{0x02, 0x03, 0x28}; app_u32(il, m_hop2);
            il.push_back(0x2a);
            return il;
        }());
        m_a6_positive_multihop_nullzero = add_method(0x0096u, "A6_PositiveMultiHopNullZero", sig_i32_i32, [&] {
            std::vector<U8> il{0x18, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x16, 0x8f}); app_u32(il, tr_i32);
            app_bytes(il, {0x18, 0x28}); app_u32(il, m_hop1);
            il.push_back(0x28); app_u32(il, ms_nullref_i32);
            app_bytes(il, {0x16, 0x28}); app_u32(il, m_hop1);
            app_bytes(il, {0x58, 0x02, 0x58, 0x2a});
            return il;
        }(), 6, lsig_arr_span);

        const U32 m_wrap_zspan = add_method(0x0096u, "WrapZeroArgSpan", [&] {
            std::vector<U8> s{0x00, 0x00};
            s.insert(s.end(), st_zspan.begin(), st_zspan.end());
            return s;
        }(), [&] {
            std::vector<U8> il{0x73}; app_u32(il, m_zspan_ctor); il.push_back(0x2a);
            return il;
        }());
        m_a8_ctor_order_zeroarg = add_method(0x0096u, "A8_CtorOrderZeroArg", sig_i32_i32, [&] {
            // Visit 0-arg ZeroArgSpan::.ctor() at depth 1 BEFORE WrapZeroArgSpan asks for borrow proof!
            std::vector<U8> il{0x73}; app_u32(il, m_zspan_ctor);
            app_bytes(il, {0x0a, 0x28}); app_u32(il, m_wrap_zspan);
            app_bytes(il, {0x0b, 0x12, 0x00, 0x28}); app_u32(il, m_zspan_tag);
            app_bytes(il, {0x12, 0x01, 0x28}); app_u32(il, m_zspan_tag);
            app_bytes(il, {0x58, 0x02, 0x58, 0x2a});
            return il;
        }(), 4, lsig_zspan_pair);

        // --- A7 Entrypoints ---
        m_a7_custom_nonescaping = add_method(0x0096u, "A7_CustomNonEscaping", sig_i32_i32, [&] {
            // arr = new int[2]; arr[0] = x; s = CustomTrim(new CustomSpan(ref arr[0], 2)); return s.Length*100 + s.First;
            std::vector<U8> il{0x18, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x16, 0x02, 0x9e}); // arr[0] = x
            app_bytes(il, {0x06, 0x16, 0x8f}); app_u32(il, tr_i32);
            app_bytes(il, {0x18, 0x73}); app_u32(il, m_cspan_ctor_ref);
            il.push_back(0x28); app_u32(il, m_custom_trim);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, m_cspan_len);
            app_bytes(il, {0x1f, 0x64, 0x5a, 0x12, 0x01, 0x28}); app_u32(il, m_cspan_first);
            app_bytes(il, {0x4a, 0x58, 0x2a});
            return il;
        }(), 6, lsig_arr_cspan);

        m_a7_corelib_trim_elem = add_method(0x0096u, "A7_CoreLibTrimElem", sig_i32_i32, [&] {
            // arr = new int[4] { 0, x, 7, 0 }; ros = MemoryExtensions.Trim(new ROS(arr), 0);
            // return ros.Length * 100 + ros[0];  (2 * 100 + x = 205 for x=5)
            std::vector<U8> il{0x1a, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x17, 0x02, 0x9e, 0x06, 0x18, 0x1d, 0x9e});
            app_bytes(il, {0x06, 0x73}); app_u32(il, mr_rospan_i32_ctor_arr);
            app_bytes(il, {0x16, 0x28}); app_u32(il, ms_trim_i32);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, mr_rospan_i32_len);
            app_bytes(il, {0x1f, 0x64, 0x5a, 0x12, 0x01, 0x16, 0x28}); app_u32(il, mr_rospan_i32_item);
            app_bytes(il, {0x4a, 0x58, 0x2a});
            return il;
        }(), 6, lsig_arr_rospan);

        m_a7_neg_capture_ref = add_method(0x0096u, "A7_NegCaptureRef", sig_i32_i32, [&] {
            std::vector<U8> il{0x18, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x16, 0x8f}); app_u32(il, tr_i32);
            app_bytes(il, {0x18, 0x73}); app_u32(il, m_cspan_ctor_ref);
            il.push_back(0x28); app_u32(il, m_bad_trim_capture);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, m_cspan_len);
            il.push_back(0x2a);
            return il;
        }(), 6, lsig_arr_cspan);

        m_a7_neg_write_rospan = add_method(0x0096u, "A7_NegWriteRoSpan", sig_i32_i32, [&] {
            // ReadOnlySpan<int> ros = new ReadOnlySpan<int>(new int[1]); ros[0] = 99; -> BadImage!
            std::vector<U8> il{0x17, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x73}); app_u32(il, mr_rospan_i32_ctor_arr);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x16, 0x28}); app_u32(il, mr_rospan_i32_item);
            app_bytes(il, {0x1f, 0x63, 0x54, 0x16, 0x2a});
            return il;
        }(), 4, lsig_arr_rospan);

        // --- A8 Entrypoints ---
        // WrapArray(int[] arr, int start) -> CustomSpan (uses ctor_body m_cspan_ctor_arr via BorrowReview!)
        const U32 m_wrap_arr = add_method(0x0096u, "WrapArray", [&] {
            std::vector<U8> s{0x00, 0x02};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            app_bytes(s, {0x1d, 0x08, 0x08});
            return s;
        }(), [&] {
            std::vector<U8> il{0x02, 0x03, 0x73}; app_u32(il, m_cspan_ctor_arr); il.push_back(0x2a);
            return il;
        }());
        m_a8_custom_ctor_enum = add_method(0x0096u, "A8_CustomCtorAndEnum", sig_i32_i32, [&] {
            // arr = new int[3]; arr[1] = x; var e = new CustomEnum(WrapArray(arr, 1));
            // int sum = 0; while (e.MoveNext()) sum += e.Current; return sum;  (2 iterations * x)
            std::vector<U8> il{0x19, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x17, 0x02, 0x9e}); // arr[1] = x
            app_bytes(il, {0x06, 0x17, 0x28}); app_u32(il, m_wrap_arr);
            il.push_back(0x73); app_u32(il, m_cenum_ctor);
            app_bytes(il, {0x0b, 0x16, 0x0c}); // loc1 = e; loc2 = 0
            // loop: if (!e.MoveNext()) break; loc2 += e.Current; goto loop
            const std::size_t loop_top = il.size();
            app_bytes(il, {0x12, 0x01, 0x28}); app_u32(il, m_cenum_movenext);
            app_bytes(il, {0x2c, 0x00}); // brfalse.s -> exit
            const std::size_t br_exit = il.size() - 1;
            const std::size_t after_exit = il.size();
            app_bytes(il, {0x08, 0x12, 0x01, 0x28}); app_u32(il, m_cenum_current);
            app_bytes(il, {0x4a, 0x58, 0x0c, 0x2b});
            const auto back = static_cast<std::int8_t>(static_cast<int>(loop_top) - static_cast<int>(il.size() + 1));
            il.push_back(static_cast<U8>(back));
            il[br_exit] = static_cast<U8>(il.size() - after_exit);
            app_bytes(il, {0x08, 0x2a});
            return il;
        }(), 6, lsig_arr_cenum_i32);

        m_a8_corelib_asspan_slice = add_method(0x0096u, "A8_CoreLibAsSpanSlice", sig_i32_i32, [&] {
            // arr = new int[5]; arr[2] = x; s = MemoryExtensions.AsSpan(arr, 1, 3); return s.Length*100 + s[1];
            std::vector<U8> il{0x1b, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x18, 0x02, 0x9e});
            app_bytes(il, {0x06, 0x17, 0x19, 0x28}); app_u32(il, ms_asspan_i32);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x1f, 0x64, 0x5a, 0x12, 0x01, 0x17, 0x28}); app_u32(il, mr_span_i32_item);
            app_bytes(il, {0x4a, 0x58, 0x2a});
            return il;
        }(), 6, lsig_arr_span);

        m_a8_corelib_arrseg_asspan = add_method(0x0096u, "A8_CoreLibArrSegAsSpan", sig_i32_i32, [&] {
            // arr = new int[5]; arr[2] = x; seg = new ArraySegment<int>(arr, 1, 3); s = MemoryExtensions.AsSpan(seg); return s.Length*100 + s[1];
            std::vector<U8> il{0x1b, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x0a, 0x06, 0x18, 0x02, 0x9e});
            app_bytes(il, {0x06, 0x17, 0x19, 0x73}); app_u32(il, mr_arrseg_ctor);
            app_bytes(il, {0x0b, 0x07, 0x28}); app_u32(il, ms_memext_arrseg_i32);
            app_bytes(il, {0x0c, 0x12, 0x02, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x1f, 0x64, 0x5a, 0x12, 0x02, 0x17, 0x28}); app_u32(il, mr_span_i32_item);
            app_bytes(il, {0x4a, 0x58, 0x2a});
            return il;
        }(), 6, lsig_arrseg_span);

        // CallGetSpan(SpanProv p) -> Span<int> (exercises callvirt returning byref-like Span<int>!)
        const U32 m_call_getspan = add_method(0x0096u, "CallGetSpan", [&] {
            std::vector<U8> s{0x00, 0x01};
            s.insert(s.end(), st_span_i32.begin(), st_span_i32.end());
            s.insert(s.end(), st_sprov.begin(), st_sprov.end());
            return s;
        }(), [&] {
            std::vector<U8> il{0x02, 0x6f}; app_u32(il, m_sprov_get); il.push_back(0x2a);
            return il;
        }());
        m_a8_virtual_span = add_method(0x0096u, "A8_VirtualSpanProv", sig_i32_i32, [&] {
            // arr = new int[2]; arr[0] = x; SpanProv p = new ArraySpanProv(arr);
            // Span<int> s = CallGetSpan(p); return s.Length * 100 + MemoryMarshal.GetReference(s);
            std::vector<U8> il{0x18, 0x8d}; app_u32(il, tr_i32);
            app_bytes(il, {0x25, 0x16, 0x02, 0x9e, 0x73}); app_u32(il, m_asprov_ctor);
            app_bytes(il, {0x0a, 0x06, 0x28}); app_u32(il, m_call_getspan);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, mr_span_i32_len);
            app_bytes(il, {0x1f, 0x64, 0x5a, 0x07, 0x28}); app_u32(il, ms_getref_i32);
            app_bytes(il, {0x4a, 0x58, 0x2a});
            return il;
        }(), 6, lsig_sprov_span);

        m_a8_neg_virtual_empty = add_method(0x0096u, "A8_NegVirtualEmpty", sig_i32_i32, [&] {
            std::vector<U8> il{0x73}; app_u32(il, m_esprov_ctor);
            app_bytes(il, {0x0a, 0x06, 0x28}); app_u32(il, m_call_getspan);
            app_bytes(il, {0x0b, 0x12, 0x01, 0x28}); app_u32(il, mr_span_i32_len);
            il.push_back(0x2a);
            return il;
        }(), 6, lsig_sprov_span);

        const U32 m_bad_ctor_wrap = add_method(0x0096u, "BadCtorWrap", [&] {
            std::vector<U8> s{0x00, 0x01};
            s.insert(s.end(), st_cspan.begin(), st_cspan.end());
            s.push_back(0x08);
            return s;
        }(), [&] {
            std::vector<U8> il{0x02, 0x73}; app_u32(il, m_cspan_ctor_badlocal); il.push_back(0x2a);
            return il;
        }());
        m_a8_neg_ctor_local = add_method(0x0096u, "A8_NegCtorLocal", sig_i32_i32, [&] {
            std::vector<U8> il{0x02, 0x28}; app_u32(il, m_bad_ctor_wrap);
            app_bytes(il, {0x0a, 0x12, 0x00, 0x28}); app_u32(il, m_cspan_len);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_cspan);

        // --- #7 Entrypoints ---
        m_h7_char_format = add_method(0x0096u, "H7_CharFormat", sig_i32_i32, [&] {
            std::vector<U8> il{0x1f, 'A', 0x02, 0x1f, 0x0f, 0x5f, 0x58, 0xd1, 0x28};
            app_u32(il, ms_fmt_char);
            il.push_back(0x2a);
            return il;
        }());

        m_h7_struct_format = add_method(0x0096u, "H7_StructFormat", sig_i32_i32, [&] {
            std::vector<U8> il{0x12, 0x00, 0x02, 0x7d}; app_u32(il, f_gfmt_v);
            app_bytes(il, {0x06, 0x28}); app_u32(il, ms_fmt_gfmt);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_gfmt);

        m_h7_class_hierarchy = add_method(0x0096u, "H7_ClassHierarchy", sig_i32_i32, [&] {
            // FmtBase obj = (x & 1) == 0 ? (FmtBase)new FmtClassA(x) : new FmtClassB(x); return FormatOne(obj);
            std::vector<U8> il{0x02, 0x17, 0x5f, 0x2d, 0x08}; // brtrue.s -> ClassB
            app_bytes(il, {0x02, 0x73}); app_u32(il, m_fclsa_ctor);
            app_bytes(il, {0x2b, 0x06});
            app_bytes(il, {0x02, 0x73}); app_u32(il, m_fclsb_ctor);
            il.push_back(0x28); app_u32(il, ms_fmt_fbase);
            il.push_back(0x2a);
            return il;
        }());

        m_h7_neg_struct_missing = add_method(0x0096u, "H7_NegStructMissing", sig_i32_i32, [&] {
            std::vector<U8> il{0x12, 0x00, 0x02, 0x7d}; app_u32(il, f_bfmt_miss_v);
            app_bytes(il, {0x06, 0x28}); app_u32(il, ms_fmt_bfmt_miss);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_bfmt_miss);

        m_h7_neg_struct_reads = add_method(0x0096u, "H7_NegStructReads", sig_i32_i32, [&] {
            std::vector<U8> il{0x12, 0x00, 0x02, 0x7d}; app_u32(il, f_bfmt_read_v);
            app_bytes(il, {0x06, 0x28}); app_u32(il, ms_fmt_bfmt_read);
            il.push_back(0x2a);
            return il;
        }(), 4, lsig_bfmt_read);

        m_h7_neg_class_one_bad = add_method(0x0096u, "H7_NegClassOneBad", sig_i32_i32, [&] {
            std::vector<U8> il{0x02, 0x17, 0x5f, 0x2d, 0x08};
            app_bytes(il, {0x02, 0x73}); app_u32(il, m_mgood_ctor);
            app_bytes(il, {0x2b, 0x06});
            app_bytes(il, {0x02, 0x73}); app_u32(il, m_mbad_ctor);
            il.push_back(0x28); app_u32(il, ms_fmt_mbase);
            il.push_back(0x2a);
            return il;
        }());

        m_h7_neg_uninit_this = add_method(0x0096u, "H7_NegUninitThis", sig_i32_i32, [&] {
            std::vector<U8> il{0x28}; app_u32(il, ms_bad_uninit_gfmt); il.push_back(0x2a);
            return il;
        }());

        // InterfaceImpls (sorted by Class TypeDef row)
        const U16 isf_coded = td_or_ref(tr_isf);
        for (U32 td : {td_gfmt, td_bfmt_miss, td_bfmt_read, td_fbase, td_mbase}) {
            ifaces.push_back({static_cast<U16>(td & 0x00ffffffu), isf_coded});
        }

        // CustomAttributes: [IsByRefLike] on CustomSpan (row 2), CustomEnum (row 3), ZeroArgSpan (row 16)
        // HasCustomAttribute coded: TypeDef = (row << 5) | 3
        // CustomAttributeType coded: MemberRef = (row << 3) | 3
        const U16 ca_type = static_cast<U16>(((mr_byreflike_ctor & 0x00ffffffu) << 3) | 3u);
        const U16 ca_val = add_blob({0x01, 0x00, 0x00, 0x00});
        cas.push_back({static_cast<U16>((2u << 5) | 3u), ca_type, ca_val});
        cas.push_back({static_cast<U16>((3u << 5) | 3u), ca_type, ca_val});
        cas.push_back({static_cast<U16>((16u << 5) | 3u), ca_type, ca_val});

        // GenericParams (TypeOrMethodDef coded: MethodDef = (row << 1) | 1, sorted by Owner)
        const U16 s_t = add_str("T");
        gparams.push_back({0, 0, static_cast<U16>(((m_format_one & 0x00ffffffu) << 1) | 1u), s_t});
        gparams.push_back({0, 0, static_cast<U16>(((m_bad_uninit_this & 0x00ffffffu) << 1) | 1u), s_t});

        const U16 s_mod = add_str("Wave14BorrowProver.dll");
        const U16 s_asm = add_str("Wave14BorrowProver");
        const U16 s_core = add_str("System.Private.CoreLib");
        const U16 b_core_pk = add_blob_raw(core_pk);

        // Build CLI metadata root
        std::vector<U8> md;
        auto app = [&](U32 v, U32 w = 4) {
            for (U32 i = 0; i < w; ++i) md.push_back(static_cast<U8>(v >> (8 * i)));
        };
        auto app64 = [&](U64 v) {
            app(static_cast<U32>(v), 4);
            app(static_cast<U32>(v >> 32), 4);
        };
        auto pad4 = [&] { while (md.size() % 4) md.push_back(0); };

        app(0x424a5342u);
        app(1, 2); app(1, 2); app(0);
        const char ver[] = "v4.0.30319\0\0";
        app(12);
        md.insert(md.end(), ver, ver + 12);
        app(0, 2);
        app(5, 2);

        auto add_stream_hdr = [&](const char* name) -> std::size_t {
            const std::size_t pos = md.size();
            app(0); app(0);
            for (const char* p = name; *p; ++p) md.push_back(static_cast<U8>(*p));
            md.push_back(0);
            pad4();
            return pos;
        };
        const auto h_til = add_stream_hdr("#~");
        const auto h_str = add_stream_hdr("#Strings");
        const auto h_us = add_stream_hdr("#US");
        const auto h_blb = add_stream_hdr("#Blob");
        const auto h_gds = add_stream_hdr("#GUID");

        auto close_stream = [&](std::size_t hdr_pos, U32 start) {
            pad4();
            const U32 size = static_cast<U32>(md.size()) - start;
            for (U32 i = 0; i < 4; ++i) {
                md[hdr_pos + i] = static_cast<U8>(start >> (8 * i));
                md[hdr_pos + 4 + i] = static_cast<U8>(size >> (8 * i));
            }
        };

        const U32 til_start = static_cast<U32>(md.size());
        app(0);
        md.push_back(2); md.push_back(0); md.push_back(0); md.push_back(1);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 9) |
                                   (U64{1} << 10) | (U64{1} << 12) | (U64{1} << 17) |
                                   (U64{1} << 27) | (U64{1} << 32) | (U64{1} << 35) |
                                   (U64{1} << 42) | (U64{1} << 43);
        app64(valid_mask);
        app64(0);
        app(1);                                      // 0 Module
        app(static_cast<U32>(type_refs.size()));     // 1 TypeRef
        app(static_cast<U32>(types.size()));         // 2 TypeDef
        app(static_cast<U32>(fields.size()));        // 4 Field
        app(static_cast<U32>(methods.size()));       // 6 MethodDef
        app(static_cast<U32>(ifaces.size()));        // 9 InterfaceImpl
        app(static_cast<U32>(mrefs.size()));         // 10 MemberRef
        app(static_cast<U32>(cas.size()));           // 12 CustomAttribute
        app(static_cast<U32>(standalones.size()));   // 17 StandAloneSig
        app(static_cast<U32>(tspecs.size()));        // 27 TypeSpec
        app(1);                                      // 32 Assembly
        app(1);                                      // 35 AssemblyRef
        app(static_cast<U32>(gparams.size()));       // 42 GenericParam
        app(static_cast<U32>(mspecs.size()));        // 43 MethodSpec

        // 0: Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // 1: TypeRef
        for (const auto& tr : type_refs) { app(tr.scope, 2); app(tr.name, 2); app(tr.ns, 2); }
        // 2: TypeDef
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.flist, 2); app(t.mlist, 2);
        }
        // 4: Field
        for (const auto& f : fields) { app(f.flags, 2); app(f.name, 2); app(f.sig, 2); }
        // 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        // 9: InterfaceImpl
        for (const auto& ii : ifaces) { app(ii.cls, 2); app(ii.iface, 2); }
        // 10: MemberRef
        for (const auto& r : mrefs) { app(r.parent, 2); app(r.name, 2); app(r.sig, 2); }
        // 12: CustomAttribute
        for (const auto& c : cas) { app(c.parent, 2); app(c.type, 2); app(c.value, 2); }
        // 17: StandAloneSig
        for (const auto s : standalones) app(s, 2);
        // 27: TypeSpec
        for (const auto s : tspecs) app(s, 2);
        // 32: Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // 35: AssemblyRef
        app(core_maj, 2); app(core_min, 2); app(core_bld, 2); app(core_rev, 2);
        app(core_flags, 4); app(b_core_pk, 2); app(s_core, 2); app(0, 2); app(0, 2);
        // 42: GenericParam
        for (const auto& g : gparams) { app(g.number, 2); app(g.flags, 2); app(g.owner, 2); app(g.name, 2); }
        // 43: MethodSpec
        for (const auto& ms : mspecs) { app(ms.method, 2); app(ms.sig, 2); }
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 gds_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x41u + i));
        close_stream(h_gds, gds_start);

        // Emit minimal PE32+ image with single .text section at RVA 0x2000 (file offset 0x200)
        while (code.size() % 16) code.push_back(0);
        const U32 cli_rva = 0x2000u + static_cast<U32>(code.size());
        const U32 md_rva = cli_rva + 72u;
        const U32 raw_size = ((static_cast<U32>(code.size()) + 72u + static_cast<U32>(md.size()) + 0x1ffu) & ~0x1ffu);
        pe.assign(0x200u + raw_size, 0);

        auto wr = [&](U32 off, U32 val, U32 w = 4) {
            for (U32 i = 0; i < w; ++i) pe[off + i] = static_cast<U8>(val >> (8 * i));
        };
        pe[0] = 'M'; pe[1] = 'Z';
        wr(0x3c, 0x80);
        pe[0x80] = 'P'; pe[0x81] = 'E';
        wr(0x84, 0x8664u, 2); // AMD64
        wr(0x86, 1, 2);       // 1 section
        wr(0x94, 0xf0u, 2);   // OptionalHeader size
        wr(0x96, 0x2022u, 2); // DLL | Executable
        const U32 opt = 0x98u;
        wr(opt + 0, 0x020bu, 2); // PE32+
        wr(opt + 24, 0x10000000u);
        wr(opt + 32, 0x2000u);  // SectionAlignment
        wr(opt + 36, 0x200u);   // FileAlignment
        wr(opt + 56, 0x2000u + ((raw_size + 0x1fffu) & ~0x1fffu)); // SizeOfImage
        wr(opt + 60, 0x200u);   // SizeOfHeaders
        wr(opt + 68, 3, 2);     // Subsystem CUI
        wr(opt + 108, 16);      // NumberOfRvaAndSizes
        wr(opt + 112 + 14 * 8, cli_rva);
        wr(opt + 112 + 14 * 8 + 4, 72);
        const U32 sec = opt + 0xf0u;
        std::memcpy(pe.data() + sec, ".text", 5);
        wr(sec + 8, static_cast<U32>(code.size()) + 72u + static_cast<U32>(md.size()));
        wr(sec + 12, 0x2000u);
        wr(sec + 16, raw_size);
        wr(sec + 20, 0x200u);
        wr(sec + 36, 0x60000020u);

        std::memcpy(pe.data() + 0x200u, code.data(), code.size());
        const U32 cli_off = 0x200u + static_cast<U32>(code.size());
        wr(cli_off + 0, 72);
        wr(cli_off + 4, 2, 2);
        wr(cli_off + 6, 5, 2);
        wr(cli_off + 8, md_rva);
        wr(cli_off + 12, static_cast<U32>(md.size()));
        wr(cli_off + 16, 1); // ILONLY
        std::memcpy(pe.data() + cli_off + 72u, md.data(), md.size());
        (void)ts_char;
    }
};

void verify_synthetic_e2e(const loader::FrameworkInput& core_fw) {
    const Wave14Image syn(core_fw.image());
    const metadata::CliImage app_img(view(syn.pe));
    const types::BindingScope scope({&core_fw.image(), &app_img}, {&core_fw});

    auto check_live = [&](U32 tok, std::int32_t arg, std::int32_t expected, const char* label) {
        types::InstantiationTable table(scope);
        const auto mid = table.entry({1, tok});
        const auto r0 = run_ordinary(table, mid, arg, false, true);
        check(r0 == expected, label);
        const auto r1 = run_ordinary(table, mid, arg, true, false);
        check(r1 == expected, label);
    };

    // Suite 1 (A6): Empty CreateSpan + CustomSpan(NullRef, 0) + Memory<int>::get_Span IL=212/139 check
    // + negative controls + InlineBorrow tamper
    check_live(syn.m_a6_create_span, 5, 5, "A6_EmptyCreateSpan");
    check_live(syn.m_a6_custom_empty, 7, 7, "A6_CustomEmptyNullRef");
    {
        types::InstantiationTable table(scope);
        try {
            (void)prepare::plan_managed_lifetime(
                table, table.entry({1, syn.m_a6_memory_get_span}), {}, {}, {}, {true, false}, false, {}, false);
        } catch (const Failure& f) {
            check(!(f.token == 0x0600193fu && (f.il_offset == 212u || f.il_offset == 139u)),
                  "Memory<int>::get_Span must not regress at IL=212 or IL=139");
        }
    }
    {
        types::InstantiationTable table(scope);
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a6_neg_nonzero_nullref})); },
                       "A6 non-zero NullRef span must reject");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a6_neg_local_zero})); },
                       "A6 local ref span with length 0 must reject");
        rejects_stage8([&] {
            (void)prepare::plan_managed_lifetime(
                table, table.entry({1, syn.m_a6_exploit_direct_null_nonzero}), {}, {}, {}, {true, false}, false, {}, false);
        }, "DEFECT-W14-T4-1(a) direct CreateSpan(NullRef, 10) + s[0] must reject at Stage 8",
           Error::Unsupported, "Unproven null borrow consumer");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a6_exploit_dynamic_null_len})); },
                       "DEFECT-W14-T4-1(a) dynamic CreateSpan(NullRef, x) must reject at Stage 8",
                       Error::Unsupported, "Unproven null borrow consumer");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a6_exploit_mixed_zero_nonzero})); },
                       "DEFECT-W14-T4-1(a) mixed CreateSpan(NullRef, 0) + CreateSpan(NullRef, 10) must reject at Stage 8",
                       Error::Unsupported, "Unproven null borrow consumer");
        rejects_stage8([&] {
            (void)prepare::plan_managed_lifetime(
                table, table.entry({1, syn.m_a6_exploit_rospan_null_nonzero}), {}, {}, {}, {true, false}, false, {}, false);
        }, "DEFECT-W14-T4-1(a) CreateReadOnlySpan(NullRef, 10) + ros[0] must reject at Stage 8",
           Error::Unsupported, "Unproven null borrow consumer");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a6_exploit_ternary_null_custom})); },
                       "DEFECT-W14-T4-1(b) ternary NullRef + CustomSpan len 10 must reject at Stage 8");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a6_exploit_nonvirt_empty})); },
                       "DEFECT-W14-T4-2 non-virtual callvirt returning empty Span must reject at Stage 8",
                       Error::Unsupported, "Incompatible virtual borrow declaration");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a6_exploit_nonvirt_local})); },
                       "DEFECT-W14-T4-2 non-virtual callvirt returning local Span must reject at Stage 8",
                       Error::Unsupported, "Incompatible virtual borrow declaration");
        rejects_stage8([&] {
            (void)prepare::plan_managed_lifetime(
                table, table.entry({1, syn.m_a6_exploit_zeroargs_poison_int}), {}, {}, {}, {true, false}, false, {}, false);
        }, "DEFECT-W14-T4-5 zero_args must not poison fresh NullRef Span<int>",
           Error::Unsupported, "Unproven null borrow consumer");
        rejects_stage8([&] {
            (void)prepare::plan_managed_lifetime(
                table, table.entry({1, syn.m_a6_exploit_zeroargs_poison_roint}), {}, {}, {}, {true, false}, false, {}, false);
        }, "DEFECT-W14-T4-5 zero_args must not poison fresh NullRef ReadOnlySpan<int>",
           Error::Unsupported, "Unproven null borrow consumer");
    }
    check_live(syn.m_a6_positive_multihop_nullzero, 5, 7, "A6_PositiveMultiHopNullZero");
    {
        types::InstantiationTable table(scope);
        check(run_rk_lifetime(table, table.entry({1, syn.m_a6_positive_nonnull_and_zeronull}), 5, true) == 205,
              "A6_PositiveNonNullAndZeroNull live GC stress");
    }
    check_live(syn.m_a8_ctor_order_zeroarg, 5, 19, "A8_CtorOrderZeroArg");
    // Anti-tamper TAMPER 1 (DEFECT-W14-T4-3): forging readonly_byref=true on StoreField to mutable Span._reference
    {
        types::InstantiationTable table(scope);
        auto plan = prepare::plan_managed(table, table.entry({1, syn.m_a6_create_span}));
        bool tampered = false;
        for (auto& m : plan.methods) {
            for (auto& site : m.checked.sites) {
                if (site.op == ir::ManagedOp::StoreField &&
                    site.binding.value.kind == ir::Kind::ByRef &&
                    !site.binding.value.readonly_byref) {
                    site.binding.value.readonly_byref = true;
                    for (auto& root : site.roots) {
                        if (root.slot == site.source + 1 && root.value.kind == ir::Kind::ByRef) {
                            root.value.readonly_byref = true;
                        }
                    }
                    tampered = true;
                    break;
                }
            }
            if (tampered) break;
        }
        check(tampered, "missing mutable ByRef StoreField site in A6_EmptyCreateSpan");
        rejects_stage8([&] {
            Id nb = 1u << 24;
            prepare::validate_null_borrows(table, plan, nb);
        }, "TAMPER 1 forged readonly_byref on mutable Span._reference must fail validate_null_borrows",
           Error::Unsupported, "Unproven null borrow consumer");
        vm::StaticState statics;
        rejects_stage8([&] { (void)runtime::compile_calls(plan, statics); },
                       "TAMPER 1 forged readonly_byref on mutable Span._reference must fail compile_calls");
    }
    // Anti-tamper [P2-A]: Call site with binding.constructor=true must fail aot::describe_mixed
    {
        types::InstantiationTable table(scope);
        auto plan = prepare::plan_managed(table, table.entry({1, syn.m_a8_custom_ctor_enum}));
        bool tampered = false;
        for (auto& m : plan.methods) {
            const auto bc = plan.borrow_calls.find(m.id);
            if (bc == plan.borrow_calls.end()) continue;
            for (auto& site : m.checked.sites) {
                if (site.op == ir::ManagedOp::NewObject && site.binding.constructor &&
                    bc->second.count(site.il_offset)) {
                    site.op = ir::ManagedOp::Call;
                    tampered = true;
                    break;
                }
            }
            if (tampered) break;
        }
        check(tampered, "missing NewObject borrow_call site in A8_CustomCtorAndEnum");
        rejects_stage8([&] { (void)aot::describe_mixed(plan, table); },
                       "[P2-A] Call + binding.constructor=true must fail aot::describe_mixed",
                       Error::BadImage, "Mixed borrow call proof mismatch");
    }
    // Anti-tamper on Service::InlineBorrow inside A6_EmptyCreateSpan
    {
        types::InstantiationTable table(scope);
        auto plan = prepare::plan_managed(table, table.entry({1, syn.m_a6_create_span}));
        bool tampered = false;
        for (auto& m : plan.methods) {
            for (auto& site : m.checked.sites) {
                if (site.binding.service == static_cast<Id>(Service::InlineBorrow)) {
                    site.result.type = table.primitive(0x0a); // tamper int32& -> int64&
                    tampered = true;
                    break;
                }
            }
            if (tampered) break;
        }
        check(tampered, "missing Service::InlineBorrow site in A6_EmptyCreateSpan");
        rejects_stage8([&] {
            Id nb = 1u << 24;
            prepare::validate_null_borrows(table, plan, nb);
        }, "tampered InlineBorrow must fail validate_null_borrows", Error::Unsupported, "Unproven null borrow consumer");
        vm::StaticState statics;
        rejects_stage8([&] { (void)runtime::compile_calls(plan, statics); },
                       "tampered InlineBorrow must fail compile_calls");
    }

    // Suite 2 (A7): Non-escaping ref struct arg to scalar helper + live CoreLib Trim + negatives
    check_live(syn.m_a7_custom_nonescaping, 5, 205, "A7_CustomNonEscaping");
    {
        types::InstantiationTable table(scope);
        check(run_rk_lifetime(table, table.entry({1, syn.m_a7_corelib_trim_elem}), 5, true) == 205,
              "A7_CoreLibTrimElem live GC stress");
    }
    {
        types::InstantiationTable table(scope);
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a7_neg_capture_ref})); },
                       "A7 mutable ref CustomSpan capture must reject");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a7_neg_write_rospan})); },
                       "A7 write through ReadOnlySpan::get_Item must reject", Error::BadImage);
    }

    // Suite 3 (A8): ctor_body + CustomEnum + live CoreLib AsSpan/ArraySegment + virtual Span<int> + negatives
    check_live(syn.m_a8_custom_ctor_enum, 9, 18, "A8_CustomCtorAndEnum");
    check_live(syn.m_a8_virtual_span, 5, 205, "A8_VirtualSpanProv");
    {
        types::InstantiationTable table(scope);
        check(run_rk_lifetime(table, table.entry({1, syn.m_a8_corelib_asspan_slice}), 5, true) == 305,
              "A8_CoreLibAsSpanSlice live GC stress");
        types::InstantiationTable table2(scope);
        check(run_rk_lifetime(table2, table2.entry({1, syn.m_a8_corelib_arrseg_asspan}), 5, true) == 305,
              "A8_CoreLibArrSegAsSpan live GC stress");
    }
    {
        types::InstantiationTable table(scope);
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a8_neg_virtual_empty})); },
                       "A8 virtual Span provider returning empty_value must reject",
                       Error::Unsupported, "Virtual borrow return violates lifetime bounds");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_a8_neg_ctor_local})); },
                       "A8 byref-like ctor capturing local address must reject");
    }

    // Suite 4 (#7): Constrained callvirt with uninitialized out param (CoreLib char, custom struct,
    // closed 2-class hierarchy, + 4 adversarial negatives)
    check_live(syn.m_h7_char_format, 5, 1070, "H7_CharFormat");        // 1*1000 + 'F'(70)
    check_live(syn.m_h7_struct_format, 5, 1070, "H7_StructFormat");    // 1*1000 + 'F'(70)
    check_live(syn.m_h7_class_hierarchy, 4, 1101, "H7_ClassHierarchy A"); // 'a'+4 = 101 -> 1101
    check_live(syn.m_h7_class_hierarchy, 5, 1080, "H7_ClassHierarchy B"); // 'K'+5 = 80  -> 1080
    {
        types::InstantiationTable table(scope);
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_h7_neg_struct_missing})); },
                       "#7 value type missing out write on false branch must reject");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_h7_neg_struct_reads})); },
                       "#7 value type reading out before write must reject");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_h7_neg_class_one_bad})); },
                       "#7 closed ref hierarchy with one bad subclass must reject");
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_h7_neg_uninit_this})); },
                       "#7 uninitialized this on constrained callvirt must reject");
    }
}

// ============================================================================
// Part 3 (Optional 2-arg mode): Live Roslyn C# 14 Probe.dll Verification
// ============================================================================
void verify_probe_dll(const loader::FrameworkInput& core_fw, const char* probe_path) {
    const auto app_bytes = read_file(probe_path);
    const metadata::CliImage app_img(view(app_bytes));
    const types::BindingScope scope({&core_fw.image(), &app_img}, {&core_fw});
    const auto& tabs = app_img.tables();

    const struct { const char* name; std::int32_t expected; } cases[] = {
        {"A6_EmptyNullRefSpan", 5},
        {"A6_CustomEmptyNullRef", 5},
        {"A6_CondNullRefSpan", 23},
        {"A7_CustomTrimHelper", 205},
        {"A7_CoreLibTrimElem", 205},
        {"A7_CoreLibTrimSpan", 253},
        {"A7_CoreLibTrimSpanElems", 105},
        {"A8_AsSpanSlice", 305},
        {"A8_AsSpanIndex", 305},
        {"A8_AsSpanRange", 305},
        {"A8_StringAsSpanRange", 399},
        {"A8_ArraySegmentAsSpan", 305},
        {"A8_ArraySegmentImplicit", 305},
        {"A8_SpanEnumerator", 8},
        {"A8_ReadOnlySpanEnumerator", 12},
        {"A8_CustomEnumerator", 35},
        {"A8_EnumerateRunes", 136},
        {"H7_CharFormat", 1070},
        {"H7_CustomStructFormat", 2118},
        {"H7_CustomClassFormat", 1102},
    };
    for (const auto& c : cases) {
        types::InstantiationTable table(scope);
        Id tok = 0;
        for (Id i = 1; i <= tabs.rows(6); ++i) {
            const auto m = app_img.method(0x06000000u | i);
            if (m.name == c.name) { tok = m.token; break; }
        }
        check(tok != 0, c.name);
        const auto actual = run_rk_lifetime(table, table.entry({1, tok}), 5, true);
        check(actual == c.expected, c.name);
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 3,
              "usage: kernel_wave14_borrow_prover <System.Private.CoreLib.dll> [Probe.dll]");
        const auto core_bytes = read_file(argv[1]);
        const loader::FrameworkInput core_fw(view(core_bytes), "win-x64", loader::FrameworkRole::CoreLib);

        verify_corelib_direct(core_fw);
        verify_synthetic_e2e(core_fw);
        if (argc == 3) {
            verify_probe_dll(core_fw, argv[2]);
            std::puts("Wave 14 borrow prover + constrained out CoreLib + synthetic + C# 14 E2E passed");
        } else {
            std::puts("Wave 14 borrow prover + constrained out CoreLib + synthetic E2E passed");
        }
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "Failure err=%d tok=0x%08x il=%u: %s\n",
                     static_cast<int>(f.code), f.token, f.il_offset, f.reason ? f.reason : "");
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }
}
