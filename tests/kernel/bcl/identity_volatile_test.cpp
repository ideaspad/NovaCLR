#include "aot/mixed_manifest.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/call_stack.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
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
using ir::Kind;
using ir::ManagedOp;
using ir::ManagedSite;
using ir::ValueType;

void check(bool ok, const char* detail) {
    if (!ok) {
        throw std::runtime_error(detail);
    }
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

template<class Action>
void rejects_stage8(Action action, const char* detail, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.steps == 0) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (got err=" +
                                 std::to_string(static_cast<int>(failure.code)) +
                                 " steps=" + std::to_string(failure.steps) + " " +
                                 (failure.reason ? failure.reason : "") + ")");
    }
    throw std::runtime_error(std::string("expected Stage 8 failure did not occur: ") + detail);
}

template<class Action>
void rejects_any_step(Action action, const char* detail, Error expected = Error::Unsupported,
                      const char* substr = nullptr) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected &&
            (!substr || (failure.reason && std::string_view(failure.reason).find(substr) != std::string_view::npos))) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (got err=" +
                                 std::to_string(static_cast<int>(failure.code)) + " " +
                                 (failure.reason ? failure.reason : "") + ")");
    }
    throw std::runtime_error(std::string("expected failure did not occur: ") + detail);
}

bool sig_hex(Bytes bytes, std::string_view hex) {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 || bytes.size != hex.size() / 2) return false;
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

Id find_method(const metadata::CliImage& image, Id type_token, std::string_view name,
               std::string_view expected_sig) {
    const auto& tables = image.tables();
    const Id row = type_token & 0x00ffffffu;
    const Id begin = tables.column(type_token, 5);
    const Id end = row < tables.rows(2) ? tables.column(type_token + 1, 5) : tables.rows(6) + 1;
    Id found = 0;
    for (Id i = begin; i < end; ++i) {
        const auto m = image.method(0x06000000u | i);
        if (m.name != name || !sig_hex(m.signature, expected_sig)) continue;
        check(!found, "ambiguous method lookup");
        found = m.token;
    }
    check(found != 0, "missing method lookup");
    return found;
}

std::vector<U8> enc_u32(U32 v) {
    if (v < 0x80u) return {static_cast<U8>(v)};
    if (v < 0x4000u) return {static_cast<U8>((v >> 8) | 0x80u), static_cast<U8>(v & 0xffu)};
    return {static_cast<U8>((v >> 24) | 0xc0u), static_cast<U8>((v >> 16) & 0xffu),
            static_cast<U8>((v >> 8) & 0xffu), static_cast<U8>(v & 0xffu)};
}

void append_bytes(std::vector<U8>& dst, std::initializer_list<U8> src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

void append_vec(std::vector<U8>& dst, const std::vector<U8>& src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

void append_u32(std::vector<U8>& dst, U32 v) {
    dst.push_back(static_cast<U8>(v & 0xffu));
    dst.push_back(static_cast<U8>((v >> 8) & 0xffu));
    dst.push_back(static_cast<U8>((v >> 16) & 0xffu));
    dst.push_back(static_cast<U8>((v >> 24) & 0xffu));
}

void append_u64(std::vector<U8>& dst, U64 v) {
    append_u32(dst, static_cast<U32>(v));
    append_u32(dst, static_cast<U32>(v >> 32));
}

std::int32_t run_i32(types::InstantiationTable& table, types::LayoutTable& layouts,
                     types::MethodId entry, std::int32_t arg, bool verify_aot = false) {
    const auto plan = prepare::plan_managed(table, entry);
    Id budget = 5000000;
    prepare::validate_obligations(table, plan, budget);
    for (const auto& m : plan.methods) {
        (void)interp::encode(m.checked);
    }
    if (verify_aot) {
        const auto desc = aot::describe_mixed(plan, table);
        check(!desc.words.empty(), "aot::describe_mixed returned empty manifest");
    }
    vm::StaticState statics;
    const auto program = runtime::compile_calls(plan, statics);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    runtime::CallStatus status{};
    interp::Execution execution{};
    execution.remaining = 500000;
    const auto res = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &status, &services);
    check(!status.faulted, "expected clean execution without fault");
    return res;
}

// ============================================================================
// Part 1: Catalog, CoreLib Planning, Runtime Contracts, & Tamper Matrix
// ============================================================================
void verify_catalog_and_corelib_plans(const types::BindingScope& scope, Id core) {
    const auto& image = scope.image(core);
    const auto vol_tok = scope.find_type(core, "System.Threading", "Volatile").token;
    const auto unsafe_tok = scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe").token;
    const auto me_tok = scope.find_type(core, "System", "MemoryExtensions").token;
    const auto buf_tok = scope.find_type(core, "System", "Buffer").token;

    check(static_cast<Id>(Service::IdentityByRef) > static_cast<Id>(Service::RuntimeTypeHandleChecked),
          "Service::IdentityByRef must be additive at end of enum");
    check(supports_service(Service::IdentityByRef), "supports_service(IdentityByRef)");
    check(supports_service(Service::VolatileBorrow), "supports_service(VolatileBorrow)");
    check(supports_service(Service::VolatileView), "supports_service(VolatileView)");

    // All 28 Volatile.{Read,Write} tokens (0x060042c1..0x060042dc) have writable/borrow grants;
    // Wave 14 A2 binds ReadBarrier (0x060042dd) and WriteBarrier (0x060042de) to AtomicBarrier,
    // while genuinely unbound self-forwarding stubs (e.g. StaticsHelpers.VolatileReadAsByref) refuse.
    const Id vol_rb = find_method(image, vol_tok, "ReadBarrier", "000001");
    const Id vol_wb = find_method(image, vol_tok, "WriteBarrier", "000001");
    check(classify_service(scope, {core, vol_rb}) == Service::AtomicBarrier, "Volatile.ReadBarrier");
    check(classify_service(scope, {core, vol_wb}) == Service::AtomicBarrier, "Volatile.WriteBarrier");
    const Id sh_tok = scope.find_type(core, "System.Runtime.CompilerServices", "StaticsHelpers").token;
    const Id sh_vread = find_method(image, sh_tok, "VolatileReadAsByref", "000110051018");
    rejects_stage8([&] { (void)classify_service(scope, {core, sh_vread}); }, "StaticsHelpers.VolatileReadAsByref");

    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    const auto check_core_plan = [&](types::MethodId mid, const char* label,
                                     bool require_identity_byref, bool forbid_readonly_bytes) {
        const auto plan = prepare::plan_managed(table, mid);
        check(!plan.methods.empty(), label);
        Id work = 1u << 24;
        prepare::validate_obligations(table, plan, work);
        bool saw_id = false;
        for (const auto& m : plan.methods) {
            const auto code = interp::encode(m.checked);
            check(!code.il_offsets.empty(), label);
            if (m.id == mid) {
                for (const auto& site : m.checked.sites) {
                    if (site.binding.service == static_cast<Id>(Service::IdentityByRef)) {
                        saw_id = true;
                        check(valid_identity_byref_view(table, m.id, site),
                              "valid_identity_byref_view failed on planned site");
                    }
                    if (forbid_readonly_bytes) {
                        check(site.binding.service != static_cast<Id>(Service::ReadonlyBytes),
                              "site must not downgrade writable ByRef to Service::ReadonlyBytes");
                    }
                }
            }
        }
        if (require_identity_byref) {
            check(saw_id, "expected Service::IdentityByRef on identity Unsafe.As<T, T>");
        }
    };

    // 1. All 26 non-generic Volatile.{Read,Write} overloads (0x060042c1..0x060042da) +
    //    generic Volatile.{Read,Write}<string> (0x060042db..0x060042dc).
    for (Id tok = 0x060042c1u; tok <= 0x060042dau; ++tok) {
        check(has_writable_reinterpret_grant(scope, {core, tok}), "Volatile overload missing grant");
        check_core_plan(table.entry({core, tok}), "Volatile overload plan failed", false, true);
    }
    const auto vol_owner = table.bind_type_in(table.module_type(core), vol_tok);
    const auto t_str = table.primitive(0x0e);
    check_core_plan(table.instantiate_method(vol_owner, 0x060042dbu, {t_str}), "Volatile.Read<string>", false, true);
    check_core_plan(table.instantiate_method(vol_owner, 0x060042dcu, {t_str}), "Volatile.Write<string>", false, true);

    // 2. MemoryExtensions.Replace<T>(Span<T>, T, T) (0x060019f7) for T = byte, ushort, int, long:
    //    each hits an identity Unsafe.As<T, T>, must bind Service::IdentityByRef (NOT ReadonlyBytes!).
    const auto me_owner = table.bind_type_in(table.module_type(core), me_tok);
    const Id replace_span_tok = 0x060019f7u;
    const auto replace_info = image.method(replace_span_tok);
    check(replace_info.name == "Replace" && replace_info.owner == me_tok, "unexpected 0x060019f7 method");
    for (U8 elem : {U8{0x05}, U8{0x07}, U8{0x08}, U8{0x0a}}) {
        const auto mid = table.instantiate_method(me_owner, replace_span_tok, {table.primitive(elem)});
        check_core_plan(mid, "MemoryExtensions.Replace<T> plan failed", true, true);
    }

    // 3. Tamper matrix on identity_byref_view, valid_identity_byref_view, validate_restricted_site,
    //    CallProgram::compile, and execute_service.
    const auto t_void = table.primitive(0x01);
    const auto t_u8 = table.primitive(0x05);
    const auto t_i16 = table.primitive(0x06);
    const auto t_i32 = table.primitive(0x08);
    const auto t_u32 = table.primitive(0x09);
    const auto t_i64 = table.primitive(0x0a);
    const auto t_u64 = table.primitive(0x0b);
    const auto t_f32 = table.primitive(0x0c);
    const auto t_typed = table.primitive(0x16);
    const auto t_obj = table.primitive(0x1c);

    const auto replace_int = table.instantiate_method(me_owner, replace_span_tok, {t_i32});
    auto replace_plan = prepare::plan_managed(table, replace_int);
    ManagedSite genuine_id_site{};
    bool found_id_site = false;
    for (const auto& m : replace_plan.methods) {
        if (m.id != replace_int) continue;
        for (const auto& s : m.checked.sites) {
            if (s.binding.service == static_cast<Id>(Service::IdentityByRef)) {
                genuine_id_site = s;
                found_id_site = true;
                break;
            }
        }
    }
    check(found_id_site, "missing IdentityByRef site in MemoryExtensions.Replace<int>");
    check(valid_identity_byref_view(table, replace_int, genuine_id_site), "genuine IdentityByRef valid");

    const auto unsafe_owner = table.bind_type_in(table.module_type(core), unsafe_tok);
    const Id as_tok = find_method(image, unsafe_tok, "As", "100201101e01101e00");
    const auto as_i32_u32 = table.instantiate_method(unsafe_owner, as_tok, {t_i32, t_u32});
    const auto as_i32_f32 = table.instantiate_method(unsafe_owner, as_tok, {t_i32, t_f32});
    const auto as_u8_i16 = table.instantiate_method(unsafe_owner, as_tok, {t_u8, t_i16});
    const auto as_obj_str = table.instantiate_method(unsafe_owner, as_tok, {t_obj, t_str});
    rejects_stage8([&] { (void)table.instantiate_method(unsafe_owner, as_tok, {t_typed, t_typed}); },
                   "TypedReference rejected as generic arg to Unsafe.As", Error::BadImage);
    const auto as_rah = table.instantiate_method(
        unsafe_owner, as_tok, {table.core_type("RuntimeArgumentHandle"), table.core_type("RuntimeArgumentHandle")});
    const auto as_argit = table.instantiate_method(
        unsafe_owner, as_tok, {table.core_type("ArgIterator"), table.core_type("ArgIterator")});

    // Tamper 1: non-identity from != to.
    {
        auto bad = genuine_id_site;
        bad.binding.symbol = as_i32_u32;
        bad.binding.value = {Kind::ByRef, t_u32};
        bad.result = bad.binding.value;
        check(!valid_identity_byref_view(table, replace_int, bad), "non-identity int->uint rejected");
        rejects_stage8([&] { validate_restricted_site(table, replace_int, bad); }, "restricted non-identity");
    }
    // Tamper 2: readonly_byref = true.
    {
        auto bad = genuine_id_site;
        bad.binding.parameters[0].readonly_byref = true;
        bad.binding.value.readonly_byref = true;
        bad.result.readonly_byref = true;
        check(!valid_identity_byref_view(table, replace_int, bad), "readonly_byref rejected");
        rejects_stage8([&] { validate_restricted_site(table, replace_int, bad); }, "restricted readonly_byref");
    }
    // Tamper 3: source != destination.
    {
        auto bad = genuine_id_site;
        bad.destination = bad.source + 1;
        check(!valid_identity_byref_view(table, replace_int, bad), "source != destination rejected");
        rejects_stage8([&] { validate_restricted_site(table, replace_int, bad); }, "restricted src!=dst");
    }
    // Tamper 4: wrong IL offset.
    {
        auto bad = genuine_id_site;
        bad.il_offset = 0;
        check(!valid_identity_byref_view(table, replace_int, bad), "wrong il_offset rejected");
        rejects_stage8([&] { validate_restricted_site(table, replace_int, bad); }, "restricted bad il_offset");
    }
    // Tamper 5: non-Call op.
    {
        auto bad = genuine_id_site;
        bad.op = ManagedOp::Copy;
        check(!valid_identity_byref_view(table, replace_int, bad), "non-Call op rejected");
    }
    // Tamper 6: restricted special types (RuntimeArgumentHandle, ArgIterator) and Void/TypedReference.
    for (auto bad_sym : {as_rah, as_argit}) {
        const auto elem = table.method(bad_sym).arguments[0];
        auto bad = genuine_id_site;
        bad.binding.symbol = bad_sym;
        bad.binding.parameters[0] = {Kind::ByRef, elem};
        bad.binding.value = {Kind::ByRef, elem};
        bad.result = bad.binding.value;
        check(!identity_byref_view(table, replace_int, bad.binding, bad.il_offset),
              "special stack token type must be rejected by identity_byref_view");
    }
    // Tamper 7: has_writable_reinterpret_grant caller (Buffer.Memmove / Volatile), BitCast,
    // and MemoryMarshal.Cast<T, T> (DEFECT-W11B-4: 0x06007bb2 / 0x06007bb3) excluded!
    {
        const auto vol_u64_w = table.entry({core, 0x060042d8u});
        const auto bitcast_i32 = table.instantiate_method(unsafe_owner, 0x06008369u, {t_i32, t_i32});
        const auto buf_owner = table.bind_type_in(table.module_type(core), buf_tok);
        const Id memmove_tok = find_method(image, buf_tok, "Memmove", "10010301101e00101e0019");
        const auto memmove_u8 = table.instantiate_method(buf_owner, memmove_tok, {t_u8});
        check(!identity_byref_view(table, vol_u64_w, genuine_id_site.binding, genuine_id_site.il_offset),
              "Volatile caller must not use IdentityByRef");
        check(!identity_byref_view(table, bitcast_i32, genuine_id_site.binding, genuine_id_site.il_offset),
              "BitCast caller must not use IdentityByRef");
        check(!identity_byref_view(table, memmove_u8, genuine_id_site.binding, genuine_id_site.il_offset),
              "Buffer.Memmove caller must not use IdentityByRef");

        // DEFECT-W11B-4: MemoryMarshal.Cast<T, T> (0x06007bb2 Span, 0x06007bb3 ReadOnlySpan)
        // must NEVER validate as Service::IdentityByRef (including GC-ref-bearing RuntimeTypeHandle).
        const auto mm_tok = scope.find_type(core, "System.Runtime.InteropServices", "MemoryMarshal").token;
        const auto mm_owner = table.bind_type_in(table.module_type(core), mm_tok);
        const auto t_rth = table.core_type("RuntimeTypeHandle");
        const auto cast_span_i32 = table.instantiate_method(mm_owner, 0x06007bb2u, {t_i32, t_i32});
        const auto cast_span_rth = table.instantiate_method(mm_owner, 0x06007bb2u, {t_rth, t_rth});
        const auto cast_ros_i32 = table.instantiate_method(mm_owner, 0x06007bb3u, {t_i32, t_i32});
        const auto as_i32_i32 = table.instantiate_method(unsafe_owner, as_tok, {t_i32, t_i32});
        const auto as_rth_rth = table.instantiate_method(unsafe_owner, as_tok, {t_rth, t_rth});
        const struct { types::MethodId caller; types::MethodId sym; types::TypeId elem; U32 il; } cast_cases[] = {
            {cast_span_i32, as_i32_i32, t_i32, 0x65u},
            {cast_span_rth, as_rth_rth, t_rth, 0x65u},
            {cast_ros_i32, as_i32_i32, t_i32, 0x64u},
        };
        for (const auto& cc : cast_cases) {
            ManagedSite forged{};
            forged.op = ManagedOp::Call;
            forged.il_offset = cc.il;
            forged.source = 0;
            forged.destination = 0;
            forged.count = 1;
            forged.binding.symbol = cc.sym;
            forged.binding.parameters = {{Kind::ByRef, cc.elem}};
            forged.binding.value = {Kind::ByRef, cc.elem};
            forged.binding.service = static_cast<Id>(Service::IdentityByRef);
            forged.result = forged.binding.value;
            forged.roots = {{0, {Kind::ByRef, cc.elem}}};
            check(!identity_byref_view(table, cc.caller, forged.binding, forged.il_offset),
                  "DEFECT-W11B-4: MemoryMarshal.Cast<T, T> must not match identity_byref_view");
            check(!valid_identity_byref_view(table, cc.caller, forged),
                  "DEFECT-W11B-4: MemoryMarshal.Cast<T, T> must not match valid_identity_byref_view");
            rejects_stage8([&] { validate_restricted_site(table, cc.caller, forged); },
                           "DEFECT-W11B-4: MemoryMarshal.Cast<T, T> validate_restricted_site");
        }
    }

    // Tamper 8 (DEFECT-W11B-1 Probe 1C / 2A-i / 2A-ii): site.roots validation on IdentityByRef.
    {
        // Missing root at site.source -> reject!
        auto no_root = genuine_id_site;
        no_root.roots.clear();
        check(!valid_identity_byref_view(table, replace_int, no_root), "1C/2A-i missing root rejected");
        rejects_stage8([&] { validate_restricted_site(table, replace_int, no_root); },
                       "1C/2A-i restricted missing root");

        // Wrong kind/type ({Kind::Ref, Object}) at site.source -> reject!
        auto ref_root = genuine_id_site;
        for (auto& r : ref_root.roots) {
            if (r.slot == ref_root.source) r.value = {Kind::Ref, t_obj};
        }
        check(!valid_identity_byref_view(table, replace_int, ref_root), "1C Ref root rejected");
        rejects_stage8([&] { validate_restricted_site(table, replace_int, ref_root); },
                       "1C restricted Ref root");

        // readonly_byref=true on site.roots[source] -> reject!
        auto ro_root = genuine_id_site;
        for (auto& r : ro_root.roots) {
            if (r.slot == ro_root.source) r.value.readonly_byref = true;
        }
        check(!valid_identity_byref_view(table, replace_int, ro_root), "2A-ii readonly root rejected");
        rejects_stage8([&] { validate_restricted_site(table, replace_int, ro_root); },
                       "2A-ii restricted readonly root");

        // Duplicate root entry at site.source -> reject!
        auto dup_root = genuine_id_site;
        dup_root.roots.push_back({dup_root.source, dup_root.binding.parameters[0]});
        check(!valid_identity_byref_view(table, replace_int, dup_root), "duplicate root rejected");
    }

    // DEFECT-W11B-2: CoreLib ReadOnlySpan<T> GetReference<T> (0x06007baf) + (optional Unsafe.Add) +
    // Unsafe.As<T, T> MUST bind Service::ReadonlyBytes (NEVER IdentityByRef) so verify_readonly_ref passes!
    {
        // (a) Direct predicate + publication tamper checks on exact CoreLib ReadOnlySpan<T> Unsafe.As<T, T> sites.
        const struct { Id tok; U8 el; Id as_offset; } direct_ros_sites[] = {
            {0x060019c9u, 0x05, 0x0021u},  // SequenceCompareTo<byte> first GetReference+As<byte,byte>
            {0x060019c9u, 0x05, 0x0033u},  // SequenceCompareTo<byte> second GetReference+As<byte,byte>
            {0x060019c9u, 0x03, 0x0066u},  // SequenceCompareTo<char> first GetReference+As<char,char>
            {0x060019c9u, 0x03, 0x0078u},  // SequenceCompareTo<char> second GetReference+As<char,char>
            {0x06001a0fu, 0x05, 0x0019u},  // Count<byte> GetReference+As<byte,byte>
            {0x06001a0fu, 0x06, 0x0040u},  // Count<short> GetReference+As<short,short>
            {0x06001a0fu, 0x08, 0x0067u},  // Count<int> GetReference+As<int,int>
            {0x06001a0fu, 0x0a, 0x008eu},  // Count<long> GetReference+As<long,long>
            {0x060019cfu, 0x05, 0x002au},  // EndsWith<byte> GetReference+Unsafe.Add+As<byte,byte>
            {0x060019cfu, 0x05, 0x0035u},  // EndsWith<byte> GetReference+As<byte,byte>
        };
        for (const auto& ds : direct_ros_sites) {
            const auto t_el = table.primitive(ds.el);
            const auto mid = table.instantiate_method(me_owner, ds.tok, {t_el});
            const auto as_sym = table.instantiate_method(unsafe_owner, as_tok, {t_el, t_el});
            ManagedSite ro_site{};
            ro_site.op = ManagedOp::Call;
            ro_site.il_offset = ds.as_offset;
            ro_site.count = 1;
            ro_site.source = 2;
            ro_site.destination = 2;
            ro_site.result = {Kind::ByRef, t_el};
            ro_site.roots = {{2, {Kind::ByRef, t_el}}};
            ro_site.binding = {as_sym, {}, {Kind::ByRef, t_el}, {{Kind::ByRef, t_el}},
                               static_cast<Id>(Service::ReadonlyBytes)};
            check(readonly_primitive_view(table, mid, ro_site.binding, ds.as_offset),
                  "DEFECT-W11B-2: GetReference(ROS)+As<T,T> must satisfy readonly_primitive_view");
            check(valid_readonly_byref_view(table, mid, ro_site),
                  "DEFECT-W11B-2: GetReference(ROS)+As<T,T> must validate as ReadonlyBytes");

            auto forged_id = ro_site;
            forged_id.binding.service = static_cast<Id>(Service::IdentityByRef);
            check(!identity_byref_view(table, mid, forged_id.binding, ds.as_offset),
                  "DEFECT-W11B-2: GetReference(ROS)+As<T,T> must be excluded from identity_byref_view");
            check(!valid_identity_byref_view(table, mid, forged_id),
                  "DEFECT-W11B-2: GetReference(ROS)+As<T,T> must reject forged IdentityByRef");
            rejects_stage8([&] { validate_restricted_site(table, mid, forged_id); },
                           "DEFECT-W11B-2 restricted forged IdentityByRef");
        }

        // (b) Live plan_managed checks confirming no early failure at Unsafe.As<T, T>:
        //     - 060019a7 IndexOf, 060019b4/19b6 IndexOfAny clear their own body completely (f.token != rm.tok).
        const struct { Id tok; std::vector<U8> elems; } ros_clear_methods[] = {
            {0x060019a7u, {0x05, 0x06, 0x08, 0x0a}},
            {0x060019b4u, {0x05, 0x06}},
            {0x060019b6u, {0x05, 0x06}},
        };
        for (const auto& rm : ros_clear_methods) {
            for (U8 el : rm.elems) {
                const auto mid = table.instantiate_method(me_owner, rm.tok, {table.primitive(el)});
                try {
                    const auto p = prepare::plan_managed(table, mid);
                    for (const auto& pm : p.methods) {
                        if (pm.id != mid) continue;
                        for (const auto& s : pm.checked.sites) {
                            check(s.binding.service != static_cast<Id>(Service::IdentityByRef),
                                  "DEFECT-W11B-2: ReadOnlySpan search must not bind IdentityByRef");
                        }
                    }
                } catch (const Failure& f) {
                    check(f.token != rm.tok,
                          "DEFECT-W11B-2: ReadOnlySpan<T> method failed inside own body!");
                }
            }
        }

        //     - 06001a0f Count & 060019cf EndsWith match non-identity peers at the exact same downstream call offset!
        const struct { Id tok; U8 id_el; U8 peer_el; Id expected_downstream; } peer_checks[] = {
            {0x06001a0fu, 0x05, 0x04, 0x002bu},  // Count<byte> == Count<sbyte> -> IL_002b CountValueType
            {0x06001a0fu, 0x06, 0x07, 0x0052u},  // Count<short> == Count<ushort> -> IL_0052 CountValueType
            {0x06001a0fu, 0x08, 0x09, 0x0079u},  // Count<int> == Count<uint> -> IL_0079 CountValueType
            {0x06001a0fu, 0x0a, 0x0b, 0x00a0u},  // Count<long> == Count<ulong> -> IL_00a0 CountValueType
            {0x060019cfu, 0x05, 0x04, 0x0044u},  // EndsWith<byte> == EndsWith<sbyte> -> IL_0044 SequenceEqual
        };
        for (const auto& pc : peer_checks) {
            const auto mid = table.instantiate_method(me_owner, pc.tok, {table.primitive(pc.id_el)});
            const auto peer = table.instantiate_method(me_owner, pc.tok, {table.primitive(pc.peer_el)});
            U32 id_tok = 0, id_il = UINT32_MAX, p_tok = 0, p_il = UINT32_MAX;
            try { (void)prepare::plan_managed(table, mid); } catch (const Failure& f) { id_tok = f.token; id_il = f.il_offset; }
            try { (void)prepare::plan_managed(table, peer); } catch (const Failure& f) { p_tok = f.token; p_il = f.il_offset; }
            check(id_tok == p_tok && id_il == p_il,
                  "DEFECT-W11B-2: identity type must match non-identity peer identically");
            if (id_tok == pc.tok) {
                check(id_il == pc.expected_downstream,
                      "DEFECT-W11B-2: identity type did not clear Unsafe.As<T,T> to downstream call");
            }
        }

        //     - 060019c9 SequenceCompareTo<byte/char> clear ALL Unsafe.As<T,T> sites (0x21/0x33, 0x66/0x78)
        //       and advance to the downstream SpanHelpers::SequenceCompareTo call (0x3f / 0x84)!
        const struct { U8 el; Id expected_call; } seq_cmp_checks[] = {
            {0x05, 0x003fu},  // byte fast-path: clears IL_0021 & IL_0033 -> reaches IL_003f
            {0x03, 0x0084u},  // char fast-path: clears IL_0066 & IL_0078 -> reaches IL_0084
        };
        for (const auto& sc : seq_cmp_checks) {
            const auto mid = table.instantiate_method(me_owner, 0x060019c9u, {table.primitive(sc.el)});
            try {
                (void)prepare::plan_managed(table, mid);
            } catch (const Failure& f) {
                check(f.token != 0x060019c9u || f.il_offset == sc.expected_call,
                      "DEFECT-W11B-2: SequenceCompareTo<byte/char> failed at Unsafe.As<T,T>!");
            }
        }
    }

    // DEFECT-W11B-3: valid_volatile_site positive & tamper checks (Probes 2B-i, 2B-ii, 2B-iii).
    {
        const auto vol_r_obj = table.instantiate_method(vol_owner, 0x060042dbu, {t_obj});
        const auto vol_r_i64 = table.entry({core, 0x060042cbu});
        const auto vol_w_u64 = table.entry({core, 0x060042d8u});
        for (auto vmid : {vol_r_obj, vol_r_i64, vol_w_u64}) {
            const auto vp = prepare::plan_managed(table, vmid);
            for (const auto& pm : vp.methods) {
                if (pm.id != vmid) continue;
                for (const auto& s : pm.checked.sites) {
                    const auto svc = static_cast<Service>(s.binding.service);
                    if (svc != Service::VolatileBorrow && svc != Service::VolatileView &&
                        svc != Service::VolatileResult) continue;
                    check(valid_volatile_site(table, vmid, s), "genuine Volatile* site must validate");
                    validate_restricted_site(table, vmid, s);

                    // Missing root at site.source -> reject!
                    auto no_root = s;
                    no_root.roots.clear();
                    check(!valid_volatile_site(table, vmid, no_root), "Volatile* missing root rejected");
                    rejects_stage8([&] { validate_restricted_site(table, vmid, no_root); },
                                   "Volatile* restricted missing root");

                    // Wrong IL offset -> reject!
                    auto bad_off = s;
                    bad_off.il_offset = 0;
                    check(!valid_volatile_site(table, vmid, bad_off), "Volatile* bad il_offset rejected");

                    // symbol = 0 (2B-iii) -> cleanly returns false & throws Error::Unsupported!
                    auto bad_sym = s;
                    bad_sym.binding.symbol = 0;
                    check(!valid_volatile_site(table, vmid, bad_sym), "2B-iii Volatile* symbol=0 rejected");
                    rejects_stage8([&] { validate_restricted_site(table, vmid, bad_sym); },
                                   "2B-iii Volatile* symbol=0 Error::Unsupported");

                    // 2B-i: VolatileResult forged result = {Ref, String} on Volatile.Read<object> -> reject!
                    if (svc == Service::VolatileResult) {
                        auto forged = s;
                        forged.result = {Kind::Ref, t_str};
                        check(!valid_volatile_site(table, vmid, forged), "2B-i VolatileResult forged result");
                        forged.binding.value = {Kind::Ref, t_str};
                        check(!valid_volatile_site(table, vmid, forged), "2B-i VolatileResult forged value");
                        rejects_stage8([&] { validate_restricted_site(table, vmid, forged); },
                                       "2B-i restricted VolatileResult");
                    }
                    // 2B-ii: VolatileBorrow forged result = {ByRef, double} on Volatile.Read(ref long) -> reject!
                    if (svc == Service::VolatileBorrow) {
                        const auto t_f64 = table.primitive(0x0d);
                        auto forged = s;
                        forged.result = {Kind::ByRef, t_f64};
                        check(!valid_volatile_site(table, vmid, forged), "2B-ii VolatileBorrow forged result");
                        forged.binding.value = {Kind::ByRef, t_f64};
                        check(!valid_volatile_site(table, vmid, forged), "2B-ii VolatileBorrow forged value");
                        rejects_stage8([&] { validate_restricted_site(table, vmid, forged); },
                                       "2B-ii restricted VolatileBorrow");
                    }
                }
            }
        }
    }

    // 4. Runtime execute_service unit tests for IdentityByRef & VolatileView/VolatileBorrow/VolatileResult.
    {
        vm::ManagedHeap heap(table, layouts);
        vm::CallStack stack{1, 16};
        vm::ManagedValues values(stack, heap.heap());
        stack.enter({0, 0x06000001, 8, 0}, nullptr, 0);
        values.push();

        const auto arr = heap.allocate(table.szarray(t_i32), 4);
        const auto elem0 = values.view(vm::ManagedAccess::elements(heap.heap(), arr, 0, 4)).slice(0, 4);
        elem0.store_bits(42);
        values.set_reference(5, arr);  // keep rooted

        // IdentityByRef preserves writable address!
        ManagedSite id_site = genuine_id_site;
        id_site.source = 0;
        id_site.destination = 0;
        values.set_address(0, elem0);
        execute_service(id_site, values, heap, layouts, nullptr, replace_int);
        check(values.address(0).writable_storage(), "IdentityByRef must preserve writable right");
        values.address(0).store_bits(99);
        check(elem0.load_bits() == 99, "IdentityByRef writable store took effect");

        // IdentityByRef accepts null_address() (empty Span<T>._reference)!
        values.set_address(0, values.null_address());
        execute_service(id_site, values, heap, layouts, nullptr, replace_int);
        check(values.address(0).is_null(), "IdentityByRef preserves null_address");

        // IdentityByRef preserves read-only address (NEVER escalates permissions!).
        values.set_address(0, elem0.read_only());
        execute_service(id_site, values, heap, layouts, nullptr, replace_int);
        check(!values.address(0).writable_storage(), "IdentityByRef must preserve read-only right");
        rejects_any_step([&] { values.address(0).store_bits(123); },
                         "write through read-only slot after IdentityByRef", Error::Unsupported,
                         "write through read-only slot");

        // DEFECT-W11B-1 Probe 1D: execute_service(IdentityByRef) rejects scalar, Ref, cleared slot,
        // and special stack-frame types RuntimeArgumentHandle / ArgIterator!
        values.set_bits(0, 0x12345678u);
        rejects_any_step([&] { execute_service(id_site, values, heap, layouts, nullptr, replace_int); },
                         "1D IdentityByRef rejects scalar slot", Error::Unsupported,
                         "expected managed address");
        values.set_reference(0, arr);
        rejects_any_step([&] { execute_service(id_site, values, heap, layouts, nullptr, replace_int); },
                         "1D IdentityByRef rejects Ref slot", Error::Unsupported,
                         "expected managed address");
        values.clear(0);
        rejects_any_step([&] { execute_service(id_site, values, heap, layouts, nullptr, replace_int); },
                         "1D IdentityByRef rejects cleared slot", Error::Unsupported,
                         "expected managed address");
        values.set_address(0, elem0);
        for (auto bad_sym : {as_i32_u32, as_i32_f32, as_u8_i16, as_obj_str, as_rah, as_argit}) {
            auto bad = id_site;
            bad.binding.symbol = bad_sym;
            bad.binding.parameters[0] = {Kind::ByRef, table.method(bad_sym).arguments[0]};
            bad.binding.value = {Kind::ByRef, table.method(bad_sym).arguments[1]};
            bad.result = bad.binding.value;
            rejects_any_step([&] { execute_service(bad, values, heap, layouts, nullptr, replace_int); },
                             "1D execute_service rejects tampered IdentityByRef", Error::InternalError);
        }
        {
            auto bad = id_site;
            bad.destination = 1;
            rejects_any_step([&] { execute_service(bad, values, heap, layouts, nullptr, replace_int); },
                             "execute_service rejects IdentityByRef src!=dst", Error::InternalError);
        }
        {
            auto bad = id_site;
            bad.binding.parameters[0] = {Kind::ByRef, t_void};
            bad.binding.value = {Kind::ByRef, t_void};
            bad.result = bad.binding.value;
            rejects_any_step([&] { execute_service(bad, values, heap, layouts, nullptr, replace_int); },
                             "execute_service rejects IdentityByRef Void", Error::InternalError);
        }

        // VolatileView / VolatileBorrow / VolatileResult runtime checks + DEFECT-W11B-3 tamper controls.
        const auto bytes = heap.allocate(table.szarray(t_u8), 16);
        const auto bbase = values.view(vm::ManagedAccess::elements(heap.heap(), bytes, 0, 16));
        values.set_reference(6, bytes);

        const auto as_u64_i64 = table.instantiate_method(unsafe_owner, as_tok, {t_u64, t_i64});
        const Id as_ref_tok = find_method(image, unsafe_tok, "AsRef", "100101101e00101e00");
        const auto as_ref_u64 = table.instantiate_method(unsafe_owner, as_ref_tok, {t_u64});
        const Id as_obj_tok = find_method(image, unsafe_tok, "As", "1001011e001c");
        const auto as_obj_obj = table.instantiate_method(unsafe_owner, as_obj_tok, {t_obj});

        ManagedSite vol_u64_site{};
        vol_u64_site.op = ManagedOp::Call;
        vol_u64_site.count = 1;
        vol_u64_site.source = 0;
        vol_u64_site.destination = 0;
        vol_u64_site.result = {Kind::ByRef, t_i64};
        vol_u64_site.binding = {as_u64_i64, {}, {Kind::ByRef, t_i64}, {{Kind::ByRef, t_u64}},
                                static_cast<Id>(Service::VolatileView)};

        // Writable aligned 8B stays writable; read-only aligned 8B stays read-only!
        values.set_address(0, bbase.slice(0, 8));
        execute_service(vol_u64_site, values, heap, layouts, nullptr, table.entry({core, 0x060042d8u}));
        check(values.address(0).writable_storage(), "VolatileView keeps writable right");

        values.set_address(0, bbase.slice(0, 8).read_only());
        execute_service(vol_u64_site, values, heap, layouts, nullptr, table.entry({core, 0x060042d8u}));
        check(!values.address(0).writable_storage(), "VolatileView keeps read-only right");
        rejects_any_step([&] { values.address(0).store_bits(1); },
                         "write through read-only slot after VolatileView", Error::Unsupported,
                         "write through read-only slot");

        // Genuine VolatileBorrow (Unsafe.AsRef<ulong>) enforces read-only!
        ManagedSite borrow_u64{};
        borrow_u64.op = ManagedOp::Call;
        borrow_u64.count = 1;
        borrow_u64.source = 0;
        borrow_u64.destination = 0;
        borrow_u64.result = {Kind::ByRef, t_u64};
        borrow_u64.binding = {as_ref_u64, {}, {Kind::ByRef, t_u64}, {{Kind::ByRef, t_u64}},
                              static_cast<Id>(Service::VolatileBorrow)};
        values.set_address(0, bbase.slice(0, 8));
        execute_service(borrow_u64, values, heap, layouts, nullptr, table.entry({core, 0x060042d7u}));
        check(!values.address(0).writable_storage(), "VolatileBorrow enforces read-only");

        // DEFECT-W11B-3 Probe 2B-ii runtime: mismatched VolatileBorrow (ulong -> double or 2-arg As) rejects!
        {
            auto bad_b = borrow_u64;
            bad_b.result = {Kind::ByRef, table.primitive(0x0d)};
            bad_b.binding.value = bad_b.result;
            values.set_address(0, bbase.slice(0, 8));
            rejects_any_step([&] { execute_service(bad_b, values, heap, layouts, nullptr,
                                                   table.entry({core, 0x060042d7u})); },
                             "2B-ii runtime VolatileBorrow type mismatch rejected", Error::InternalError);
            auto bad_b2 = vol_u64_site;
            bad_b2.binding.service = static_cast<Id>(Service::VolatileBorrow);
            rejects_any_step([&] { execute_service(bad_b2, values, heap, layouts, nullptr,
                                                   table.entry({core, 0x060042d7u})); },
                             "2B-ii runtime VolatileBorrow with 2-arg As rejected", Error::InternalError);
        }

        // DEFECT-W11B-3 Probe 2B-i runtime: VolatileResult forged object -> string rejected!
        {
            ManagedSite bad_res{};
            bad_res.op = ManagedOp::Call;
            bad_res.count = 1;
            bad_res.source = 0;
            bad_res.destination = 0;
            bad_res.result = {Kind::Ref, t_str};
            bad_res.binding = {as_obj_obj, {}, {Kind::Ref, t_obj}, {{Kind::Ref, t_obj}},
                               static_cast<Id>(Service::VolatileResult)};
            values.set_reference(0, arr);
            rejects_any_step([&] { execute_service(bad_res, values, heap, layouts, nullptr,
                                                   table.instantiate_method(vol_owner, 0x060042dbu, {t_obj})); },
                             "2B-i runtime VolatileResult forged result rejected", Error::InternalError);
            bad_res.binding.value = {Kind::Ref, t_str};
            rejects_any_step([&] { execute_service(bad_res, values, heap, layouts, nullptr,
                                                   table.instantiate_method(vol_owner, 0x060042dbu, {t_obj})); },
                             "2B-i runtime VolatileResult forged binding.value rejected", Error::InternalError);
        }

        // Misaligned 8B/2B and ref-overlap rejected by VolatileView!
        values.set_address(0, bbase.slice(4, 8));
        rejects_any_step([&] { execute_service(vol_u64_site, values, heap, layouts, nullptr,
                                               table.entry({core, 0x060042d8u})); },
                         "misaligned 8B VolatileView rejected");
        const auto as_i16_u16 = table.instantiate_method(unsafe_owner, as_tok, {t_i16, table.primitive(0x07)});
        ManagedSite vol_2b_site = vol_u64_site;
        vol_2b_site.binding.symbol = as_i16_u16;
        vol_2b_site.binding.parameters[0] = {Kind::ByRef, t_i16};
        vol_2b_site.binding.value = {Kind::ByRef, table.primitive(0x07)};
        vol_2b_site.result = vol_2b_site.binding.value;
        values.set_address(0, bbase.slice(1, 2));
        rejects_any_step([&] { execute_service(vol_2b_site, values, heap, layouts, nullptr,
                                               table.entry({core, 0x060042c8u})); },
                         "misaligned 2B VolatileView rejected");
        values.set_address(0, bbase.slice(2, 2));
        execute_service(vol_2b_site, values, heap, layouts, nullptr, table.entry({core, 0x060042c8u}));
        check(values.address(0).writable_storage(), "aligned 2B VolatileView accepted");

        // Ref overlap rejected by VolatileView!
        const auto objs = heap.allocate(table.szarray(t_obj), 2);
        values.set_reference(7, objs);
        values.set_address(0, values.view(vm::ManagedAccess::elements(heap.heap(), objs, 0, 2)).slice(0, 8));
        rejects_any_step([&] { execute_service(vol_u64_site, values, heap, layouts, nullptr,
                                               table.entry({core, 0x060042d8u})); },
                         "ref-overlap VolatileView rejected");
    }
}

// ============================================================================
// Part 2 & 3: Synthetic User Assembly for Live End-to-End CallDriver + AOT
// ============================================================================
struct SyntheticImage {
    std::vector<U8> pe;

    // Live Volatile.{Read,Write} methods (all 14 CLR types!)
    U32 m_vol_ulong_lo = 0;
    U32 m_vol_ulong_hi = 0;
    U32 m_vol_bool = 0;
    U32 m_vol_byte = 0;
    U32 m_vol_sbyte = 0;
    U32 m_vol_short = 0;
    U32 m_vol_ushort = 0;
    U32 m_vol_int = 0;
    U32 m_vol_uint = 0;
    U32 m_vol_long_lo = 0;
    U32 m_vol_long_hi = 0;
    U32 m_vol_nint = 0;
    U32 m_vol_nuint = 0;
    U32 m_vol_float_bits = 0;
    U32 m_vol_double_lo = 0;
    U32 m_vol_double_hi = 0;
    U32 m_vol_string = 0;

    // Live MemoryExtensions.Replace<T> (exact S00516 + byte/ushort/long!)
    U32 m_replace_int = 0;
    U32 m_replace_byte = 0;
    U32 m_replace_ushort = 0;
    U32 m_replace_long = 0;

    // Direct user Unsafe.As<T, T> positives & negatives
    U32 m_user_id_local = 0;
    U32 m_user_id_ret_arg_caller = 0;
    U32 m_user_id_ret_local = 0;
    U32 m_user_id_rospan_tostring = 0;
    U32 m_user_id_ro_byref_neg = 0;
    U32 m_user_nonid_i32_u32 = 0;
    U32 m_user_nonid_i32_f32 = 0;
    U32 m_user_nonid_u8_i16 = 0;
    U32 m_user_nonid_obj_str = 0;

    explicit SyntheticImage(const metadata::CliImage& core) {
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
            append_vec(blobs, enc_u32(static_cast<U32>(b.size())));
            blobs.insert(blobs.end(), b.begin(), b.end());
            return off;
        };
        auto add_blob_il = [&](std::initializer_list<U8> b) -> U16 {
            return add_blob(std::vector<U8>(b));
        };

        std::vector<U8> us_heap{0};
        auto add_us = [&](std::string_view ascii) -> U32 {
            const U32 off = static_cast<U32>(us_heap.size());
            const U32 byte_len = static_cast<U32>(ascii.size() * 2 + 1);
            append_vec(us_heap, enc_u32(byte_len));
            for (char ch : ascii) {
                us_heap.push_back(static_cast<U8>(ch));
                us_heap.push_back(0);
            }
            us_heap.push_back(0);
            return 0x70000000u | off;
        };

        const U32 us_alpha = add_us("alpha");
        const U32 us_omega = add_us("omega!");

        const U16 s_mod = add_str("IdVolCases.dll");
        const U16 s_asm = add_str("IdVolCases");
        const U16 s_core = add_str("System.Private.CoreLib");
        const U16 s_sys = add_str("System");
        const U16 s_thr = add_str("System.Threading");
        const U16 s_rcs = add_str("System.Runtime.CompilerServices");
        const U16 s_ns = add_str("IdVol");
        const U16 s_cases = add_str("Cases");

        const U16 b_core_pk = add_blob(std::vector<U8>(core_pk.data, core_pk.data + core_pk.size));

        // TypeRefs (ResolutionScope AssemblyRef 1 => coded (1<<2)|2 = 6)
        struct TypeRefRow { U16 scope; U16 name; U16 ns; };
        std::vector<TypeRefRow> type_refs;
        auto add_tref = [&](const char* name, U16 ns) -> U16 {
            type_refs.push_back({6, add_str(name), ns});
            return static_cast<U16>(type_refs.size());  // 1-based RID
        };
        const U16 rid_obj = add_tref("Object", s_sys);            // 1
        const U16 rid_vol = add_tref("Volatile", s_thr);          // 2
        const U16 rid_unsafe = add_tref("Unsafe", s_rcs);         // 3
        const U16 rid_me = add_tref("MemoryExtensions", s_sys);   // 4
        const U16 rid_span = add_tref("Span`1", s_sys);           // 5
        const U16 rid_rospan = add_tref("ReadOnlySpan`1", s_sys); // 6
        const U16 rid_bc = add_tref("BitConverter", s_sys);       // 7

        auto tdor_tref = [](U16 rid) -> U32 { return (static_cast<U32>(rid) << 2) | 1u; };
        auto mrp_tref = [](U16 rid) -> U16 { return static_cast<U16>((rid << 3) | 1u); };
        auto mrp_tspec = [](U16 rid) -> U16 { return static_cast<U16>((rid << 3) | 4u); };

        // TypeSpecs (0x1b)
        std::vector<U16> type_specs;
        auto add_tspec = [&](const std::vector<U8>& sig) -> U16 {
            type_specs.push_back(add_blob(sig));
            return static_cast<U16>(type_specs.size());  // 1-based RID
        };
        auto span_sig = [&](U16 span_rid, U8 elem) {
            std::vector<U8> v{0x15, 0x11};
            append_vec(v, enc_u32(tdor_tref(span_rid)));
            v.push_back(0x01);
            v.push_back(elem);
            return v;
        };
        const U16 ts_span_i32 = add_tspec(span_sig(rid_span, 0x08));
        const U16 ts_span_u8 = add_tspec(span_sig(rid_span, 0x05));
        const U16 ts_span_u16 = add_tspec(span_sig(rid_span, 0x07));
        const U16 ts_span_i64 = add_tspec(span_sig(rid_span, 0x0a));
        const U16 ts_rospan_char = add_tspec(span_sig(rid_rospan, 0x03));
        const U32 tok_ts_i32 = 0x1b000000u | add_tspec({0x08});
        const U32 tok_ts_char = 0x1b000000u | add_tspec({0x03});
        const U32 tok_ts_u8 = 0x1b000000u | add_tspec({0x05});
        const U32 tok_ts_u16 = 0x1b000000u | add_tspec({0x07});
        const U32 tok_ts_i64 = 0x1b000000u | add_tspec({0x0a});

        // MemberRefs (0x0a)
        struct MemberRefRow { U16 parent; U16 name; U16 sig; };
        std::vector<MemberRefRow> member_refs;
        auto add_mref = [&](U16 parent, const char* name, U16 sig) -> U32 {
            member_refs.push_back({parent, add_str(name), sig});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };

        auto add_vol_pair = [&](U8 elem) -> std::pair<U32, U32> {
            const U32 r = add_mref(mrp_tref(rid_vol), "Read", add_blob_il({0x00, 0x01, elem, 0x10, elem}));
            const U32 w = add_mref(mrp_tref(rid_vol), "Write", add_blob_il({0x00, 0x02, 0x01, 0x10, elem, elem}));
            return {r, w};
        };
        const auto [mr_vr_bool, mr_vw_bool] = add_vol_pair(0x02);
        const auto [mr_vr_sbyte, mr_vw_sbyte] = add_vol_pair(0x04);
        const auto [mr_vr_byte, mr_vw_byte] = add_vol_pair(0x05);
        const auto [mr_vr_short, mr_vw_short] = add_vol_pair(0x06);
        const auto [mr_vr_ushort, mr_vw_ushort] = add_vol_pair(0x07);
        const auto [mr_vr_int, mr_vw_int] = add_vol_pair(0x08);
        const auto [mr_vr_uint, mr_vw_uint] = add_vol_pair(0x09);
        const auto [mr_vr_long, mr_vw_long] = add_vol_pair(0x0a);
        const auto [mr_vr_ulong, mr_vw_ulong] = add_vol_pair(0x0b);
        const auto [mr_vr_float, mr_vw_float] = add_vol_pair(0x0c);
        const auto [mr_vr_double, mr_vw_double] = add_vol_pair(0x0d);
        const auto [mr_vr_nint, mr_vw_nint] = add_vol_pair(0x18);
        const auto [mr_vr_nuint, mr_vw_nuint] = add_vol_pair(0x19);

        const U32 mr_vr_gen = add_mref(mrp_tref(rid_vol), "Read", add_blob_il({0x10, 0x01, 0x01, 0x1e, 0x00, 0x10, 0x1e, 0x00}));
        const U32 mr_vw_gen = add_mref(mrp_tref(rid_vol), "Write", add_blob_il({0x10, 0x01, 0x02, 0x01, 0x10, 0x1e, 0x00, 0x1e, 0x00}));
        const U32 mr_unsafe_as = add_mref(mrp_tref(rid_unsafe), "As", add_blob_il({0x10, 0x02, 0x01, 0x10, 0x1e, 0x01, 0x10, 0x1e, 0x00}));

        // MemoryExtensions::Replace<T>(Span<T>, T, T)
        std::vector<U8> sig_me_replace{0x10, 0x01, 0x03, 0x01, 0x15, 0x11};
        append_vec(sig_me_replace, enc_u32(tdor_tref(rid_span)));
        append_bytes(sig_me_replace, {0x01, 0x1e, 0x00, 0x1e, 0x00, 0x1e, 0x00});
        const U32 mr_me_replace = add_mref(mrp_tref(rid_me), "Replace", add_blob(sig_me_replace));

        // Span<T>::.ctor(T[]) and ReadOnlySpan<T>::.ctor(T[])
        const U16 sig_span_ctor_arr = add_blob_il({0x20, 0x01, 0x01, 0x1d, 0x13, 0x00});
        const U32 mr_span_i32_ctor = add_mref(mrp_tspec(ts_span_i32), ".ctor", sig_span_ctor_arr);
        const U32 mr_span_u8_ctor = add_mref(mrp_tspec(ts_span_u8), ".ctor", sig_span_ctor_arr);
        const U32 mr_span_u16_ctor = add_mref(mrp_tspec(ts_span_u16), ".ctor", sig_span_ctor_arr);
        const U32 mr_span_i64_ctor = add_mref(mrp_tspec(ts_span_i64), ".ctor", sig_span_ctor_arr);
        const U32 mr_rospan_char_ctor = add_mref(mrp_tspec(ts_rospan_char), ".ctor", sig_span_ctor_arr);
        const U32 mr_rospan_char_tostr = add_mref(mrp_tspec(ts_rospan_char), "ToString",
                                                  add_blob_il({0x20, 0x00, 0x0e}));
        const U32 tok_ts_rospan_char = 0x1b000000u | ts_rospan_char;

        // BitConverter helpers
        const U32 mr_f32_to_i32 = add_mref(mrp_tref(rid_bc), "SingleToInt32Bits", add_blob_il({0x00, 0x01, 0x08, 0x0c}));
        const U32 mr_i32_to_f32 = add_mref(mrp_tref(rid_bc), "Int32BitsToSingle", add_blob_il({0x00, 0x01, 0x0c, 0x08}));
        const U32 mr_f64_to_i64 = add_mref(mrp_tref(rid_bc), "DoubleToInt64Bits", add_blob_il({0x00, 0x01, 0x0a, 0x0d}));
        const U32 mr_i64_to_f64 = add_mref(mrp_tref(rid_bc), "Int64BitsToDouble", add_blob_il({0x00, 0x01, 0x0d, 0x0a}));

        // String::get_Length
        const U16 rid_str = add_tref("String", s_sys);
        const U32 mr_str_len = add_mref(mrp_tref(rid_str), "get_Length", add_blob_il({0x20, 0x00, 0x08}));

        // MethodSpecs (0x2b)
        struct MethodSpecRow { U16 method; U16 sig; };
        std::vector<MethodSpecRow> method_specs;
        auto add_mspec = [&](U32 mref_tok, std::initializer_list<U8> sig) -> U32 {
            const U16 coded = static_cast<U16>(((mref_tok & 0x00ffffffu) << 1) | 1u);
            method_specs.push_back({coded, add_blob_il(sig)});
            return 0x2b000000u | static_cast<U32>(method_specs.size());
        };
        const U32 ms_vr_str = add_mspec(mr_vr_gen, {0x0a, 0x01, 0x0e});
        const U32 ms_vw_str = add_mspec(mr_vw_gen, {0x0a, 0x01, 0x0e});
        const U32 ms_replace_i32 = add_mspec(mr_me_replace, {0x0a, 0x01, 0x08});
        const U32 ms_replace_u8 = add_mspec(mr_me_replace, {0x0a, 0x01, 0x05});
        const U32 ms_replace_u16 = add_mspec(mr_me_replace, {0x0a, 0x01, 0x07});
        const U32 ms_replace_i64 = add_mspec(mr_me_replace, {0x0a, 0x01, 0x0a});
        const U32 ms_as_i32_i32 = add_mspec(mr_unsafe_as, {0x0a, 0x02, 0x08, 0x08});
        const U32 ms_as_i32_u32 = add_mspec(mr_unsafe_as, {0x0a, 0x02, 0x08, 0x09});
        const U32 ms_as_i32_f32 = add_mspec(mr_unsafe_as, {0x0a, 0x02, 0x08, 0x0c});
        const U32 ms_as_u8_i16 = add_mspec(mr_unsafe_as, {0x0a, 0x02, 0x05, 0x06});
        const U32 ms_as_obj_str = add_mspec(mr_unsafe_as, {0x0a, 0x02, 0x1c, 0x0e});

        // StandAloneSigs (0x11) for locals
        std::vector<U16> standalone_sigs;
        auto add_lsig = [&](std::initializer_list<U8> sig) -> U32 {
            standalone_sigs.push_back(add_blob_il(sig));
            return 0x11000000u | static_cast<U32>(standalone_sigs.size());
        };
        const U32 ls_bool = add_lsig({0x07, 0x01, 0x02});
        const U32 ls_sbyte = add_lsig({0x07, 0x01, 0x04});
        const U32 ls_byte = add_lsig({0x07, 0x01, 0x05});
        const U32 ls_short = add_lsig({0x07, 0x01, 0x06});
        const U32 ls_ushort = add_lsig({0x07, 0x01, 0x07});
        const U32 ls_int = add_lsig({0x07, 0x01, 0x08});
        const U32 ls_uint = add_lsig({0x07, 0x01, 0x09});
        const U32 ls_long = add_lsig({0x07, 0x01, 0x0a});
        const U32 ls_ulong = add_lsig({0x07, 0x01, 0x0b});
        const U32 ls_float = add_lsig({0x07, 0x01, 0x0c});
        const U32 ls_double = add_lsig({0x07, 0x01, 0x0d});
        const U32 ls_nint = add_lsig({0x07, 0x01, 0x18});
        const U32 ls_nuint = add_lsig({0x07, 0x01, 0x19});
        const U32 ls_str = add_lsig({0x07, 0x01, 0x0e});
        const U32 ls_obj = add_lsig({0x07, 0x01, 0x1c});
        const U32 ls_arr_i32 = add_lsig({0x07, 0x01, 0x1d, 0x08});
        const U32 ls_arr_u8 = add_lsig({0x07, 0x01, 0x1d, 0x05});
        const U32 ls_arr_u16 = add_lsig({0x07, 0x01, 0x1d, 0x07});
        const U32 ls_arr_i64 = add_lsig({0x07, 0x01, 0x1d, 0x0a});
        const U32 ls_rospan_char = add_lsig({0x07, 0x02, 0x1d, 0x03, 0x15, 0x11,
                                             static_cast<U8>(tdor_tref(rid_rospan)), 0x01, 0x03});

        // Methods
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; };
        std::vector<MethodRow> methods;
        std::vector<U8> code_area;
        constexpr U32 code_rva_base = 0x2080u;
        auto add_method = [&](const char* name, U16 sig, const std::vector<U8>& il, U32 lsig = 0) -> U32 {
            while (code_area.size() % 4) code_area.push_back(0);
            const U32 rva = code_rva_base + static_cast<U32>(code_area.size());
            // Always emit fat header (12B) with InitLocals | FatFormat, max_stack=8.
            const U16 hdr = 0x3013u;  // FatFormat (3) | InitLocals (0x10) | HeaderSize=3 (0x3000)
            code_area.push_back(static_cast<U8>(hdr & 0xffu));
            code_area.push_back(static_cast<U8>(hdr >> 8));
            code_area.push_back(8);
            code_area.push_back(0);
            append_u32(code_area, static_cast<U32>(il.size()));
            append_u32(code_area, lsig);
            code_area.insert(code_area.end(), il.begin(), il.end());
            methods.push_back({rva, 0, 0x0096u, add_str(name), sig, 1});
            return 0x06000000u | static_cast<U32>(methods.size());
        };

        const U16 sig_i32_i32 = add_blob_il({0x00, 0x01, 0x08, 0x08});
        const U16 sig_refi32_refi32 = add_blob_il({0x00, 0x01, 0x10, 0x08, 0x10, 0x08});

        // Helper for Volatile.Write(ref v, val); return Volatile.Read(ref v)
        auto add_vol_roundtrip = [&](const char* name, U32 lsig, const std::vector<U8>& push_val,
                                     U32 mr_w, U32 mr_r, const std::vector<U8>& to_i32) -> U32 {
            std::vector<U8> il{0x12, 0x00};  // ldloca.s 0
            append_vec(il, push_val);
            il.push_back(0x28); append_u32(il, mr_w);  // call Volatile.Write
            append_bytes(il, {0x12, 0x00, 0x28}); append_u32(il, mr_r);  // call Volatile.Read
            append_vec(il, to_i32);
            il.push_back(0x2a);  // ret
            return add_method(name, sig_i32_i32, il, lsig);
        };

        // 1. Exact S00423/S00424 + S00699/S00700 Volatile.Write/Read(ref ulong) (lo & hi!)
        //    value = 0xfedcba9800000000ULL | (uint)(x + 9)
        {
            std::vector<U8> push_u64{0x21}; append_u64(push_u64, 0xfedcba9800000000ull);
            append_bytes(push_u64, {0x02, 0x1f, 0x09, 0x58, 0x6e, 0x60});  // (x+9) -> conv.u8 -> or
            m_vol_ulong_lo = add_vol_roundtrip("VolUlongLo", ls_ulong, push_u64, mr_vw_ulong, mr_vr_ulong, {0x69});
            m_vol_ulong_hi = add_vol_roundtrip("VolUlongHi", ls_ulong, push_u64, mr_vw_ulong, mr_vr_ulong,
                                               {0x1f, 32, 0x64, 0x69});  // shr.un 32; conv.i4
        }
        // 2. All other 13 Volatile.{Read,Write} types!
        m_vol_bool = add_vol_roundtrip("VolBool", ls_bool, {0x02, 0x17, 0x5f}, mr_vw_bool, mr_vr_bool, {});
        m_vol_byte = add_vol_roundtrip("VolByte", ls_byte, {0x02, 0x20, 0xf0, 0x00, 0x00, 0x00, 0x58, 0xd2},
                                       mr_vw_byte, mr_vr_byte, {});
        m_vol_sbyte = add_vol_roundtrip("VolSbyte", ls_sbyte, {0x02, 0x1f, static_cast<U8>(-42), 0x58, 0x67},
                                        mr_vw_sbyte, mr_vr_sbyte, {});
        m_vol_short = add_vol_roundtrip("VolShort", ls_short, {0x02, 0x20, 0xc7, 0xcf, 0xff, 0xff, 0x58, 0x68},
                                        mr_vw_short, mr_vr_short, {});
        m_vol_ushort = add_vol_roundtrip("VolUshort", ls_ushort, {0x02, 0x20, 0xef, 0xbe, 0x00, 0x00, 0x58, 0xd1},
                                         mr_vw_ushort, mr_vr_ushort, {});
        m_vol_int = add_vol_roundtrip("VolInt", ls_int, {0x02, 0x20, 0x78, 0x56, 0x34, 0x12, 0x58},
                                      mr_vw_int, mr_vr_int, {});
        m_vol_uint = add_vol_roundtrip("VolUint", ls_uint, {0x02, 0x20, 0xef, 0xcd, 0xab, 0x89, 0x58},
                                       mr_vw_uint, mr_vr_uint, {});
        {
            std::vector<U8> push_i64{0x21}; append_u64(push_i64, 0x1122334455667780ull);
            append_bytes(push_i64, {0x02, 0x6a, 0x58});
            m_vol_long_lo = add_vol_roundtrip("VolLongLo", ls_long, push_i64, mr_vw_long, mr_vr_long, {0x69});
            m_vol_long_hi = add_vol_roundtrip("VolLongHi", ls_long, push_i64, mr_vw_long, mr_vr_long,
                                              {0x1f, 32, 0x64, 0x69});
        }
        m_vol_nint = add_vol_roundtrip("VolNint", ls_nint, {0x02, 0x20, 0x34, 0x12, 0x00, 0x00, 0x58, 0xd3},
                                       mr_vw_nint, mr_vr_nint, {0x69});
        m_vol_nuint = add_vol_roundtrip("VolNuint", ls_nuint, {0x02, 0x20, 0x78, 0x56, 0x00, 0x00, 0x58, 0xe0},
                                        mr_vw_nuint, mr_vr_nuint, {0x69});
        // float: pass raw IEEE-754 bits in arg0 -> Int32BitsToSingle -> Volatile.Write/Read -> SingleToInt32Bits!
        {
            std::vector<U8> push_f32{0x02, 0x28}; append_u32(push_f32, mr_i32_to_f32);
            std::vector<U8> back_i32{0x28}; append_u32(back_i32, mr_f32_to_i32);
            m_vol_float_bits = add_vol_roundtrip("VolFloatBits", ls_float, push_f32, mr_vw_float, mr_vr_float, back_i32);
        }
        // double: build 64-bit IEEE-754 pattern (arg0==0 -> -0.0 0x8000000000000000, else qNaN 0x7ff8000012345678)
        {
            const U32 vw_double = mr_vw_double;
            const U32 vr_double = mr_vr_double;
            auto make_dbl = [&](const char* name, bool hi) -> U32 {
                // long bits = (arg0 == 0) ? 0x8000000000000000 : 0x7ff8000012345678;
                // double v; Volatile.Write(ref v, Int64BitsToDouble(bits));
                // long out = DoubleToInt64Bits(Volatile.Read(ref v)); return hi ? (int)(out>>32) : (int)out;
                std::vector<U8> il{0x12, 0x00, 0x02, 0x2d, 0x0b, 0x21};
                append_u64(il, 0x8000000000000000ull);
                append_bytes(il, {0x2b, 0x09, 0x21});
                append_u64(il, 0x7ff8000012345678ull);
                il.push_back(0x28); append_u32(il, mr_i64_to_f64);
                il.push_back(0x28); append_u32(il, vw_double);
                append_bytes(il, {0x12, 0x00, 0x28}); append_u32(il, vr_double);
                il.push_back(0x28); append_u32(il, mr_f64_to_i64);
                if (hi) append_bytes(il, {0x1f, 32, 0x64});
                append_bytes(il, {0x69, 0x2a});
                return add_method(name, sig_i32_i32, il, ls_double);
            };
            m_vol_double_lo = make_dbl("VolDoubleLo", false);
            m_vol_double_hi = make_dbl("VolDoubleHi", true);
        }
        // string: Volatile.Write<string>(ref v, x == 0 ? "alpha" : "omega!"); return Volatile.Read<string>(ref v).Length;
        {
            std::vector<U8> il{0x12, 0x00, 0x02, 0x2d, 0x07, 0x72};
            append_u32(il, us_alpha);
            append_bytes(il, {0x2b, 0x05, 0x72});
            append_u32(il, us_omega);
            il.push_back(0x28); append_u32(il, ms_vw_str);
            append_bytes(il, {0x12, 0x00, 0x28}); append_u32(il, ms_vr_str);
            il.push_back(0x6f); append_u32(il, mr_str_len);  // callvirt String::get_Length
            il.push_back(0x2a);
            m_vol_string = add_method("VolString", sig_i32_i32, il, ls_str);
        }

        // 3. MemoryExtensions.Replace<T>(Span<T>, 1, 9) for T = int (exact S00516!), byte, ushort, long.
        //    Creates a = {1, 2, 1, 3}, calls Replace<T>(new Span<T>(a), 1, 9), returns a[arg0]!
        auto add_replace_case = [&](const char* name, U32 lsig, U32 elem_ts_tok, U8 stelem_op, U8 ldelem_op,
                                    U32 mr_span_ctor, U32 ms_replace, bool wide) -> U32 {
            std::vector<U8> il{0x1a, 0x8d};  // ldc.i4.4; newarr <T>
            append_u32(il, elem_ts_tok);
            il.push_back(0x0a);  // stloc.0
            const int init_vals[4] = {1, 2, 1, 3};
            for (int i = 0; i < 4; ++i) {
                il.push_back(0x06);  // ldloc.0
                il.push_back(static_cast<U8>(0x16 + i));  // ldc.i4.i
                il.push_back(static_cast<U8>(0x16 + init_vals[i]));
                if (wide) il.push_back(0x6a);  // conv.i8
                il.push_back(stelem_op);
            }
            il.push_back(0x06);  // ldloc.0
            il.push_back(0x73); append_u32(il, mr_span_ctor);  // newobj Span<T>(T[])
            il.push_back(0x17); if (wide) il.push_back(0x6a);  // old = 1
            append_bytes(il, {0x1f, 0x09}); if (wide) il.push_back(0x6a);  // new = 9
            il.push_back(0x28); append_u32(il, ms_replace);
            append_bytes(il, {0x06, 0x02, ldelem_op});  // a[arg0]
            if (wide) il.push_back(0x69);  // conv.i4
            il.push_back(0x2a);
            return add_method(name, sig_i32_i32, il, lsig);
        };
        m_replace_int = add_replace_case("ReplaceInt", ls_arr_i32, tok_ts_i32, 0x9e, 0x94,
                                         mr_span_i32_ctor, ms_replace_i32, false);
        m_replace_byte = add_replace_case("ReplaceByte", ls_arr_u8, tok_ts_u8, 0x9c, 0x91,
                                          mr_span_u8_ctor, ms_replace_u8, false);
        m_replace_ushort = add_replace_case("ReplaceUshort", ls_arr_u16, tok_ts_u16, 0x9d, 0x93,
                                            mr_span_u16_ctor, ms_replace_u16, false);
        m_replace_long = add_replace_case("ReplaceLong", ls_arr_i64, tok_ts_i64, 0x9f, 0x96,
                                          mr_span_i64_ctor, ms_replace_i64, true);

        // 4. Direct user Unsafe.As<T, T> positives & negatives:
        //    (a) Writable local: Unsafe.As<int, int>(ref v) = x + 100; return v;
        {
            std::vector<U8> il{0x12, 0x00, 0x28};
            append_u32(il, ms_as_i32_i32);
            append_bytes(il, {0x02, 0x1f, 100, 0x58, 0x54, 0x06, 0x2a});  // stind.i4; ldloc.0; ret
            m_user_id_local = add_method("UserIdLocal", sig_i32_i32, il, ls_int);
        }
        //    (b) Borrow helper: static ref int IdRef(ref int r) => ref Unsafe.As<int, int>(ref r);
        U32 m_id_ref_helper = 0;
        {
            std::vector<U8> il{0x02, 0x28};
            append_u32(il, ms_as_i32_i32);
            il.push_back(0x2a);
            m_id_ref_helper = add_method("IdRefHelper", sig_refi32_refi32, il);
        }
        {
            std::vector<U8> il{0x12, 0x00, 0x28};
            append_u32(il, m_id_ref_helper);
            append_bytes(il, {0x02, 0x1f, 55, 0x58, 0x54, 0x06, 0x2a});
            m_user_id_ret_arg_caller = add_method("UserIdRetArg", sig_i32_i32, il, ls_int);
        }
        //    (c) Negative borrow escape: static ref int BadEsc() { int v = 0; return ref Unsafe.As<int, int>(ref v); }
        {
            std::vector<U8> il{0x12, 0x00, 0x28};
            append_u32(il, ms_as_i32_i32);
            il.push_back(0x2a);
            m_user_id_ret_local = add_method("UserIdRetLocal", sig_refi32_refi32, il, ls_int);
        }
        //    (d) ReadOnlySpan<char>::ToString (0x06001ce8) live via IdentityByRef +
        //        static rejection of passing ReadOnlySpan<int>::get_Item (readonly_byref) into Unsafe.As<int, int>!
        {
            // char[] c = new char[2]; c[0] = 'A'; c[1] = (char)('B' + x);
            // ReadOnlySpan<char> ros = new ReadOnlySpan<char>(c); return ros.ToString().Length;
            std::vector<U8> il{0x18, 0x8d}; append_u32(il, tok_ts_char);  // new char[2]
            append_bytes(il, {0x0a, 0x06, 0x16, 0x1f, 65, 0x9d});         // c[0] = 'A'
            append_bytes(il, {0x06, 0x17, 0x1f, 66, 0x02, 0x58, 0x9d});   // c[1] = 'B' + x
            append_bytes(il, {0x06, 0x73}); append_u32(il, mr_rospan_char_ctor);
            append_bytes(il, {0x0b, 0x12, 0x01, 0xfe, 0x16}); append_u32(il, tok_ts_rospan_char);
            il.push_back(0x6f); append_u32(il, mr_rospan_char_tostr);     // constrained. callvirt ToString()
            il.push_back(0x6f); append_u32(il, mr_str_len);               // get_Length()
            il.push_back(0x2a);
            m_user_id_rospan_tostring = add_method("UserIdRoSpanToString", sig_i32_i32, il, ls_rospan_char);
        }
        {
            // Passing readonly ByRef (readonly. ldelema int) into Unsafe.As<int, int> MUST fail Stage 8!
            std::vector<U8> il{0x17, 0x8d}; append_u32(il, tok_ts_i32);   // new int[1]
            append_bytes(il, {0x16, 0xfe, 0x1e, 0x8f}); append_u32(il, tok_ts_i32);  // readonly. ldelema int
            il.push_back(0x28); append_u32(il, ms_as_i32_i32);
            append_bytes(il, {0x1f, 99, 0x54, 0x16, 0x2a});
            m_user_id_ro_byref_neg = add_method("UserIdRoByRefNeg", sig_i32_i32, il, 0);
        }

        //    (e) Non-identity user calls MUST fail cleanly at Stage 8!
        auto add_nonid_neg = [&](const char* name, U32 lsig, U32 mspec, U8 load_op) -> U32 {
            std::vector<U8> il{0x12, 0x00, 0x28};
            append_u32(il, mspec);
            append_bytes(il, {load_op, 0x2a});
            return add_method(name, sig_i32_i32, il, lsig);
        };
        m_user_nonid_i32_u32 = add_nonid_neg("UserNonIdI32U32", ls_int, ms_as_i32_u32, 0x4b);
        {
            std::vector<U8> il{0x12, 0x00, 0x28};
            append_u32(il, ms_as_i32_f32);
            append_bytes(il, {0x4e, 0x28}); append_u32(il, mr_f32_to_i32);
            il.push_back(0x2a);
            m_user_nonid_i32_f32 = add_method("UserNonIdI32F32", sig_i32_i32, il, ls_int);
        }
        m_user_nonid_u8_i16 = add_nonid_neg("UserNonIdU8I16", ls_byte, ms_as_u8_i16, 0x48);
        {
            std::vector<U8> il{0x12, 0x00, 0x28};
            append_u32(il, ms_as_obj_str);
            append_bytes(il, {0x50, 0x26, 0x16, 0x2a});  // ldind.ref; pop; ldc.i4.0; ret
            m_user_nonid_obj_str = add_method("UserNonIdObjStr", sig_i32_i32, il, ls_obj);
        }

        // TypeDefs: <Module>, IdVol.Cases
        struct TypeRow { U32 flags; U16 name; U16 ns; U16 extends; U16 flist; U16 mlist; };
        const std::vector<TypeRow> types = {
            {0x00000000u, add_str("<Module>"), 0, 0, 1, 1},
            {0x00100181u, s_cases, s_ns, static_cast<U16>(tdor_tref(rid_obj)), 1, 1},
        };

        // Build BSJB metadata root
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
        put(26, 5, 2);  // 5 streams: #~, #Strings, #US, #Blob, #GUID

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
        const U32 h_us = add_stream_hdr("#US");
        const U32 h_blb = add_stream_hdr("#Blob");
        const U32 h_gds = add_stream_hdr("#GUID");
        auto close_stream = [&](U32 hdr, U32 start) {
            align4();
            put(hdr, start);
            put(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        // Tables: 0 Module, 1 TypeRef, 2 TypeDef, 6 MethodDef, 10 MemberRef,
        //         17 StandAloneSig, 27 TypeSpec, 32 Assembly, 35 AssemblyRef, 43 MethodSpec.
        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);
        app(0x01000002u, 4);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 6) | (U64{1} << 10) | (U64{1} << 17) |
                                   (U64{1} << 27) | (U64{1} << 32) | (U64{1} << 35) |
                                   (U64{1} << 43);
        app64(valid_mask);
        app64(0);
        app(1);                                          // 0: Module
        app(static_cast<U32>(type_refs.size()));         // 1: TypeRef
        app(static_cast<U32>(types.size()));             // 2: TypeDef
        app(static_cast<U32>(methods.size()));           // 6: MethodDef
        app(static_cast<U32>(member_refs.size()));       // 10: MemberRef
        app(static_cast<U32>(standalone_sigs.size()));   // 17: StandAloneSig
        app(static_cast<U32>(type_specs.size()));        // 27: TypeSpec
        app(1);                                          // 32: Assembly
        app(1);                                          // 35: AssemblyRef
        app(static_cast<U32>(method_specs.size()));      // 43: MethodSpec

        // 0: Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // 1: TypeRef
        for (const auto& tr : type_refs) {
            app(tr.scope, 2); app(tr.name, 2); app(tr.ns, 2);
        }
        // 2: TypeDef
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.flist, 2); app(t.mlist, 2);
        }
        // 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        // 10: MemberRef
        for (const auto& r : member_refs) {
            app(r.parent, 2); app(r.name, 2); app(r.sig, 2);
        }
        // 17: StandAloneSig
        for (const auto sig : standalone_sigs) app(sig, 2);
        // 27: TypeSpec
        for (const auto sig : type_specs) app(sig, 2);
        // 32: Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // 35: AssemblyRef (System.Private.CoreLib)
        app(core_maj, 2); app(core_min, 2); app(core_bld, 2); app(core_rev, 2);
        app(core_flags, 4); app(b_core_pk, 2); app(s_core, 2); app(0, 2); app(0, 2);
        // 43: MethodSpec
        for (const auto& ms : method_specs) {
            app(ms.method, 2); app(ms.sig, 2);
        }
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.insert(md.end(), us_heap.begin(), us_heap.end());
        close_stream(h_us, us_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x60 + i));
        close_stream(h_gds, guid_start);

        check(code_area.size() <= 0x2580, "synthetic IL code area overflow");
        check(md.size() <= 0x2800, "synthetic metadata overflow");
        pe.assign(0x5200, 0);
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
        w(opt + 56, 0x8000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x5000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x5000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x4600u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);

        std::memcpy(pe.data() + 0x280, code_area.data(), code_area.size());
        std::memcpy(pe.data() + 0x2800, md.data(), md.size());
    }
};

void verify_live_execution_and_user_controls(const loader::FrameworkInput& core) {
    const SyntheticImage syn(core.image());
    const metadata::CliImage user_img(view(syn.pe));
    const types::BindingScope scope({&core.image(), &user_img}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    // 1. Live Volatile.{Write,Read} across ALL 14 CLR types (including exact ulong reproducer + AOT!).
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_ulong_lo}), 0, true) == 9, "VolUlongLo(0)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_ulong_lo}), 5) == 14, "VolUlongLo(5)");
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_ulong_hi}), 0, true)) == 0xfedcba98u,
          "VolUlongHi");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_bool}), 0) == 0, "VolBool(0)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_bool}), 1) == 1, "VolBool(1)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_byte}), 5) == 0xf5, "VolByte(5)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_sbyte}), 2) == -40, "VolSbyte(2)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_short}), 5) == -12340, "VolShort(5)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_ushort}), 0) == 0xbeef, "VolUshort(0)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_int}), 2) == 0x1234567a, "VolInt(2)");
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_uint}), 1)) == 0x89abcdf0u,
          "VolUint(1)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_long_lo}), 8) == 0x55667788, "VolLongLo");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_long_hi}), 8) == 0x11223344, "VolLongHi");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_nint}), 3) == 0x1237, "VolNint(3)");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_nuint}), 4) == 0x567c, "VolNuint(4)");
    // float: bit-exact -0.0f, 1.5f, and distinct quiet NaN payload!
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_float_bits}),
                                   static_cast<std::int32_t>(0x80000000u), true)) == 0x80000000u,
          "VolFloat -0.0f bit-exact");
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_float_bits}),
                                   static_cast<std::int32_t>(0x3fc00000u))) == 0x3fc00000u,
          "VolFloat 1.5f bit-exact");
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_float_bits}),
                                   static_cast<std::int32_t>(0x7fc01234u))) == 0x7fc01234u,
          "VolFloat qNaN payload preserved");
    // double: bit-exact -0.0 and distinct quiet NaN payload!
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_double_lo}), 0)) == 0x00000000u,
          "VolDouble -0.0 lo");
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_double_hi}), 0)) == 0x80000000u,
          "VolDouble -0.0 hi");
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_double_lo}), 1)) == 0x12345678u,
          "VolDouble qNaN lo");
    check(static_cast<U32>(run_i32(table, layouts, table.entry({1, syn.m_vol_double_hi}), 1)) == 0x7ff80000u,
          "VolDouble qNaN hi");
    // string reference round-trip!
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_string}), 0) == 5, "VolString alpha");
    check(run_i32(table, layouts, table.entry({1, syn.m_vol_string}), 1) == 6, "VolString omega!");

    // 2. Live MemoryExtensions.Replace<T>(Span<T>, 1, 9) for int (exact S00516!), byte, ushort, long!
    const int expected_replaced[4] = {9, 2, 9, 3};
    for (U32 mtok : {syn.m_replace_int, syn.m_replace_byte, syn.m_replace_ushort, syn.m_replace_long}) {
        const auto mid = table.entry({1, mtok});
        for (int idx = 0; idx < 4; ++idx) {
            const auto got = run_i32(table, layouts, mid, idx, mtok == syn.m_replace_int && idx == 0);
            check(got == expected_replaced[idx], "MemoryExtensions.Replace<T> element mismatch");
        }
    }

    // 2b. CallProgram::compile anti-tamper on the complete live Replace<int> CallPlan:
    //     untampered compiles cleanly; !table CallPlan and forged non-identity symbol MUST reject!
    {
        auto live_plan = prepare::plan_managed(table, table.entry({1, syn.m_replace_int}));
        {
            vm::StaticState s;
            const auto ok = runtime::compile_calls(live_plan, s);
            check(ok.entry().id == table.entry({1, syn.m_replace_int}), "untampered live Replace<int> compiles");
        }
        {
            auto no_table = live_plan;
            no_table.instances = nullptr;
            vm::StaticState s;
            rejects_any_step([&] { (void)runtime::compile_calls(no_table, s); },
                             "!table IdentityByRef CallPlan must reject");
        }
        const auto core_img = scope.core_library().value();
        const auto unsafe_tok = scope.find_type(core_img, "System.Runtime.CompilerServices", "Unsafe").token;
        const auto unsafe_owner = table.bind_type_in(table.module_type(core_img), unsafe_tok);
        const Id as_tok = find_method(core.image(), unsafe_tok, "As", "100201101e01101e00");
        const auto t_i32 = table.primitive(0x08);
        const auto t_u32 = table.primitive(0x09);
        const auto as_i32_u32 = table.instantiate_method(unsafe_owner, as_tok, {t_i32, t_u32});
        bool tampered = false;
        for (auto& m : live_plan.methods) {
            for (auto& site : m.checked.sites) {
                if (site.binding.service != static_cast<Id>(Service::IdentityByRef)) continue;
                tampered = true;
                const auto saved = site;

                // Non-identity forgery
                site.binding.symbol = as_i32_u32;
                site.binding.value = {Kind::ByRef, t_u32};
                site.result = site.binding.value;
                {
                    vm::StaticState s;
                    rejects_stage8([&] { (void)runtime::compile_calls(live_plan, s); },
                                   "tampered non-identity CallProgram::compile");
                }
                site = saved;

                // DEFECT-W11B-1 Probe 2A-i: stripped site.roots[source] MUST reject at compile_calls!
                site.roots.clear();
                {
                    vm::StaticState s;
                    rejects_stage8([&] { (void)runtime::compile_calls(live_plan, s); },
                                   "2A-i stripped root CallProgram::compile");
                }
                site = saved;

                // DEFECT-W11B-1 Probe 2A-ii: forged readonly_byref=true on site.roots[source] MUST reject!
                for (auto& r : site.roots) {
                    if (r.slot == site.source) r.value.readonly_byref = true;
                }
                {
                    vm::StaticState s;
                    rejects_stage8([&] { (void)runtime::compile_calls(live_plan, s); },
                                   "2A-ii readonly root CallProgram::compile");
                }
                site = saved;
            }
        }
        check(tampered, "expected IdentityByRef site in live Replace<int> CallPlan");
    }

    // 2c. DEFECT-W11B-3 CallProgram::compile anti-tamper on live Volatile plans (Probes 2B-i, 2B-ii, 2B-iii)!
    {
        // Probe 2B-i: Volatile.Read<string> -> tamper VolatileResult & stripped root -> MUST reject!
        auto vol_str_plan = prepare::plan_managed(table, table.entry({1, syn.m_vol_string}));
        bool saw_vol_res = false;
        const auto t_obj = table.primitive(0x1c);
        for (auto& m : vol_str_plan.methods) {
            for (auto& site : m.checked.sites) {
                if (site.binding.service != static_cast<Id>(Service::VolatileResult)) continue;
                saw_vol_res = true;
                const auto saved = site;
                site.result = {Kind::Ref, t_obj};
                site.roots.clear();
                {
                    vm::StaticState s;
                    rejects_stage8([&] { (void)runtime::compile_calls(vol_str_plan, s); },
                                   "2B-i VolatileResult forged result + stripped root");
                }
                site = saved;
            }
        }
        check(saw_vol_res, "expected VolatileResult in live VolString CallPlan");

        // Probe 2B-ii & 2B-iii: Volatile.Write/Read(ref ulong) -> tamper VolatileBorrow & VolatileView symbol=0!
        auto vol_u64_plan = prepare::plan_managed(table, table.entry({1, syn.m_vol_ulong_lo}));
        bool saw_borrow = false, saw_view = false;
        for (auto& m : vol_u64_plan.methods) {
            for (auto& site : m.checked.sites) {
                const auto svc = static_cast<Service>(site.binding.service);
                if (svc == Service::VolatileBorrow) {
                    saw_borrow = true;
                    const auto saved = site;
                    site.result = {Kind::ByRef, table.primitive(0x0d)};
                    site.roots.clear();
                    {
                        vm::StaticState s;
                        rejects_stage8([&] { (void)runtime::compile_calls(vol_u64_plan, s); },
                                       "2B-ii VolatileBorrow forged double + stripped root");
                    }
                    site = saved;
                } else if (svc == Service::VolatileView) {
                    saw_view = true;
                    const auto saved = site;
                    site.binding.symbol = 0;
                    {
                        vm::StaticState s;
                        rejects_stage8([&] { (void)runtime::compile_calls(vol_u64_plan, s); },
                                       "2B-iii VolatileView symbol=0 cleanly Error::Unsupported");
                    }
                    site = saved;
                }
            }
        }
        check(saw_borrow && saw_view, "expected VolatileBorrow and VolatileView in live VolUlongLo CallPlan");
    }

    // 3. Direct user Unsafe.As<T, T>: writable local, returning arg ref, borrow escape, read-only propagation, non-id!
    check(run_i32(table, layouts, table.entry({1, syn.m_user_id_local}), 7, true) == 107, "UserIdLocal");
    check(run_i32(table, layouts, table.entry({1, syn.m_user_id_ret_arg_caller}), 10, true) == 65, "UserIdRetArg");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_user_id_ret_local})); },
                   "returning local ByRef through Unsafe.As<int, int> must fail Stage 8 borrow check");

    check(run_i32(table, layouts, table.entry({1, syn.m_user_id_rospan_tostring}), 0, true) == 2,
          "ReadOnlySpan<char>::ToString via IdentityByRef");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_user_id_ro_byref_neg})); },
                   "readonly ByRef into Unsafe.As<int, int> must fail Stage 8", Error::BadImage);

    // Non-identity user Unsafe.As<TFrom, TTo> MUST fail cleanly at Stage 8!
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_user_nonid_i32_u32})); },
                   "user Unsafe.As<int, uint>");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_user_nonid_i32_f32})); },
                   "user Unsafe.As<int, float>");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_user_nonid_u8_i16})); },
                   "user Unsafe.As<byte, short>");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_user_nonid_obj_str})); },
                   "user Unsafe.As<object, string>");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: kernel_identity_volatile <System.Private.CoreLib.dll>");
        const auto core_bytes = read_file(argv[1]);
        const loader::FrameworkInput core_fw(view(core_bytes), "win-x64", loader::FrameworkRole::CoreLib);
        const types::BindingScope scope({&core_fw.image()}, {&core_fw});
        const auto core = scope.core_library().value();

        verify_catalog_and_corelib_plans(scope, core);
        verify_live_execution_and_user_controls(core_fw);

        std::printf("Service::IdentityByRef + Volatile.{Read,Write} (14 CLR types) + Replace<T> verified!\n");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure err=%d tok=0x%08x il=%u: %s\n",
                     static_cast<int>(failure.code), failure.token, failure.il_offset, failure.reason);
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Error: %s\n", error.what());
        return 1;
    }
}
