#include "aot/mixed_manifest.h"
#include "bcl/net10/atomic_view.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/span_address_ops.h"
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
#include "vm/object_ops.h"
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
void rejects_any(Action action, const char* detail, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (got err=" +
                                 std::to_string(static_cast<int>(failure.code)) + " " +
                                 (failure.reason ? failure.reason : "") + ")");
    }
    throw std::runtime_error(std::string("expected failure did not occur: ") + detail);
}

template<class Action>
void rejects_tamper(Action action, const char* detail) {
    try {
        action();
    } catch (const Failure& failure) {
        if ((failure.code == Error::Unsupported || failure.code == Error::BadArgument ||
             failure.code == Error::BadImage || failure.code == Error::InternalError) &&
            failure.steps == 0) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (got err=" +
                                 std::to_string(static_cast<int>(failure.code)) +
                                 " steps=" + std::to_string(failure.steps) + " " +
                                 (failure.reason ? failure.reason : "") + ")");
    }
    throw std::runtime_error(std::string("expected tamper rejection did not occur: ") + detail);
}

template<class Action>
void rejects_null_fault(Action action, const char* detail) {
    try {
        action();
    } catch (const vm::ObjectFault& fault) {
        if (fault.kind == vm::FaultKind::NullReference) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (wrong ObjectFault kind)");
    }
    throw std::runtime_error(std::string("expected NullReference ObjectFault: ") + detail);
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
    const Id end = row < tables.rows(2) ? tables.column(type_token + 1u, 5) : tables.rows(6) + 1u;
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
                     types::MethodId entry, std::int32_t arg,
                     bool gc_stress = false, bool verify_aot = false) {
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
    services.collect_at_stops = gc_stress;
    runtime::CallStatus status{};
    interp::Execution execution{};
    execution.remaining = 500000;
    const auto res = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &status, &services);
    check(!status.faulted, "expected clean execution without fault");
    return res;
}

// ============================================================================
// Part 1: Catalog, Additive Enum, Layout Parity ({8,8}/{4,8}), Unit Guards
// ============================================================================
void verify_catalog_and_units(const types::BindingScope& scope, Id core) {
    const auto& image = scope.image(core);

    // 1. Additive enum placement & supports_service contract
    check(static_cast<Id>(Service::GuidReadonlyView) > static_cast<Id>(Service::MatrixReadonlyImplView) &&
          static_cast<Id>(Service::GuidReadonlyIntView) > static_cast<Id>(Service::GuidReadonlyView) &&
          static_cast<Id>(Service::GuidReadonlyAddInt) > static_cast<Id>(Service::GuidReadonlyIntView) &&
          static_cast<Id>(Service::SameRootByteOffset) > static_cast<Id>(Service::GuidReadonlyAddInt) &&
          static_cast<Id>(Service::ReadonlySpanGetReference) > static_cast<Id>(Service::SameRootByteOffset) &&
          static_cast<Id>(Service::ArrayRawDataReference) > static_cast<Id>(Service::ReadonlySpanGetReference),
          "Wave 14 A5 services must be additive at end of Service enum");

    check(is_guid_view_service(Service::GuidReadonlyView) &&
          is_guid_view_service(Service::GuidReadonlyIntView) &&
          is_guid_view_service(Service::GuidReadonlyAddInt) &&
          !is_guid_view_service(Service::SameRootByteOffset) &&
          !is_guid_view_service(Service::Managed),
          "is_guid_view_service classification");

    // GuidReadonlyView is FieldAddress-only (must NOT be in supports_service for Call dispatch).
    check(!supports_service(Service::GuidReadonlyView),
          "GuidReadonlyView must remain FieldAddress-only");
    for (auto svc : {Service::GuidReadonlyIntView, Service::GuidReadonlyAddInt,
                     Service::SameRootByteOffset, Service::ReadonlySpanGetReference,
                     Service::ArrayRawDataReference, Service::AtomicBarrier}) {
        check(supports_service(svc), "supports_service missing Wave 14 service");
    }

    // 2. A2: Volatile.ReadBarrier / WriteBarrier -> Service::AtomicBarrier
    const Id vol_tok = scope.find_type(core, "System.Threading", "Volatile").token;
    const Id vol_rb = find_method(image, vol_tok, "ReadBarrier", "000001");
    const Id vol_wb = find_method(image, vol_tok, "WriteBarrier", "000001");
    check(classify_service(scope, {core, vol_rb}) == Service::AtomicBarrier &&
          classify_service(scope, {core, vol_wb}) == Service::AtomicBarrier,
          "Volatile ReadBarrier/WriteBarrier must classify as AtomicBarrier");

    // 3. A2: Interlocked.Read / And / Or standalone plans + Wasm32 pointer_bytes=4 checks
    const Id interlocked_tok = scope.find_type(core, "System.Threading", "Interlocked").token;
    const Id read_i64 = find_method(image, interlocked_tok, "Read", "00010a100a");
    const Id read_u64 = find_method(image, interlocked_tok, "Read", "00010b100b");
    const Id and_u32 = find_method(image, interlocked_tok, "And", "000209100909");
    const Id and_u64 = find_method(image, interlocked_tok, "And", "00020b100b0b");
    const Id or_u32 = find_method(image, interlocked_tok, "Or", "000209100909");
    const Id or_u64 = find_method(image, interlocked_tok, "Or", "00020b100b0b");
    check(atomic_read_caller(scope, {core, read_i64}) &&
          atomic_read_caller(scope, {core, read_u64}) &&
          !atomic_read_caller(scope, {core, and_u32}),
          "atomic_read_caller authentication");
    {
        types::InstantiationTable table(scope);
        for (Id tok : {read_i64, read_u64, and_u32, and_u64, or_u32, or_u64}) {
            const auto mid = table.entry({core, tok});
            const auto plan = prepare::plan_managed(table, mid);
            Id budget = 1u << 22;
            prepare::validate_obligations(table, plan, budget);
            for (const auto& m : plan.methods) {
                validate_atomic_views(table, m.id, m.checked, 8);
                validate_atomic_views(table, m.id, m.checked, 4);
                (void)interp::encode(m.checked);
            }
            // Tamper Interlocked.Read comparand (0 -> 1) and readonly_byref -> must reject.
            if (tok == read_i64 || tok == read_u64) {
                for (auto m : plan.methods) {
                    if (m.id != mid) continue;
                    auto bad_const = m.checked;
                    bad_const.instructions[2].y = 1u;
                    rejects_stage8([&] { validate_atomic_views(table, m.id, bad_const, 8); },
                                   "Interlocked.Read non-zero comparand tamper");
                    auto bad_ro = m.checked;
                    for (auto& s : bad_ro.sites) {
                        if (s.binding.service == static_cast<Id>(Service::AtomicIntegerView)) {
                            s.binding.parameters[0].readonly_byref = false;
                        }
                    }
                    rejects_stage8([&] { validate_atomic_views(table, m.id, bad_ro, 8); },
                                   "Interlocked.Read stripped readonly_byref tamper");
                }
            }
        }
    }

    // 4. A5: Guid layout parity on Win-x64 {8,8} and Wasm32 {4,8}
    const Id guid_tok = scope.find_type(core, "System", "Guid").token;
    const Id guid_eq_core = find_method(image, guid_tok, "EqualsCore", "0002021011855410118554");
    const Id mm_tok = scope.find_type(core, "System.Runtime.InteropServices", "MemoryMarshal").token;
    const Id mm_get_ref = find_method(image, mm_tok, "GetReference", "100101101e0015118700011e00");
    const Id mm_arr_ref = find_method(image, mm_tok, "GetArrayDataReference", "000110051281d0");
    check(is_guid_equals_core(scope, {core, guid_eq_core}), "Guid.EqualsCore auth");
    check(is_readonly_span_get_reference(scope, {core, mm_get_ref}), "MM.GetReference(ROS) auth");
    check(is_array_raw_data_reference(scope, {core, mm_arr_ref}), "MM.GetArrayDataReference(Array) auth");
    {
        types::InstantiationTable table(scope);
        types::LayoutTable x64_layouts(table, types::LayoutTarget{8, 8});
        types::LayoutTable wasm_layouts(table, types::LayoutTarget{4, 8});
        const auto guid_id = table.bind_type_in(table.module_type(core), guid_tok);
        check(valid_guid_layout(table, x64_layouts, guid_id) &&
              valid_guid_layout(table, wasm_layouts, guid_id),
              "Guid layout must validate identically on {8,8} and {4,8}");
    }

    // 5. Untrusted duplicate CoreLib clone gets ZERO grants
    const metadata::CliImage dup(image.file(), metadata::PeMode::FrameworkIL);
    const types::BindingScope untrusted({&dup});
    check(classify_service(untrusted, {0, vol_rb}) == Service::Managed &&
          classify_service(untrusted, {0, vol_wb}) == Service::Managed &&
          !atomic_read_caller(untrusted, {0, read_i64}) &&
          !atomic_read_caller(untrusted, {0, read_u64}) &&
          !is_guid_equals_core(untrusted, {0, guid_eq_core}) &&
          !is_readonly_span_get_reference(untrusted, {0, mm_get_ref}) &&
          !is_array_raw_data_reference(untrusted, {0, mm_arr_ref}),
          "untrusted CoreLib clone must inherit zero Wave 14 grants");

    // 6. Direct execute_service unit tests: null / only_zero / staged_zero_window /
    //    disjoint root / readonly / misaligned / ref-overlap / Wasm32 width checks.
    {
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        vm::CallStack stack{1, 32};
        vm::ManagedValues values(stack, heap.heap());
        stack.enter({0, 0x06000001, 20, 0}, nullptr, 0);
        values.push();

        const auto i32 = table.primitive(0x08);
        const auto i64 = table.primitive(0x0a);
        const auto u8 = table.primitive(0x05);
        const auto nint = table.primitive(0x18);
        const auto obj = table.primitive(0x1c);
        const auto arr_i32 = table.szarray(i32);
        const auto arr_i64 = table.szarray(i64);
        const auto arr_obj = table.szarray(obj);
        const auto arr_base = table.core_type("Array");

        // 6a. AtomicCompareExchange: only_zero & staged_zero_window rejected BEFORE null;
        //     null -> NullReference; readonly -> Unsupported; misaligned -> Unsupported.
        const Id cas_i64_tok = find_method(image, interlocked_tok, "CompareExchange", "00030a100a0a0a");
        const auto cas_i64_mid = table.entry({core, cas_i64_tok});
        ManagedSite cas_site{};
        cas_site.op = ManagedOp::Call;
        cas_site.source = 0;
        cas_site.count = 3;
        cas_site.destination = 0;
        cas_site.result = {Kind::I64, i64};
        cas_site.binding.symbol = cas_i64_mid;
        cas_site.binding.service = static_cast<Id>(Service::AtomicCompareExchange);
        cas_site.binding.parameters = {{Kind::ByRef, i64}, {Kind::I64, i64}, {Kind::I64, i64}};
        cas_site.binding.value = {Kind::I64, i64};

        values.set_address(0, values.null_address());
        values.set_bits(1, 0);
        values.set_bits(2, 0);
        rejects_null_fault([&] { execute_service(cas_site, values, heap, layouts); },
                           "AtomicCompareExchange(null) must raise NullReference");

        const auto a64 = heap.allocate(arr_i64, 4);
        const auto elem64 = values.view(vm::ManagedAccess::elements(heap.heap(), a64, 0, 4));
        const auto aobj = heap.allocate(arr_obj, 2);
        const auto elemobj = values.view(vm::ManagedAccess::elements(heap.heap(), aobj, 0, 2));
        values.set_address(0, elemobj.zero_window(layouts.storage(obj), 1));
        rejects_any([&] { execute_service(cas_site, values, heap, layouts); },
                    "AtomicCompareExchange(only_zero) must refuse before null");
        values.set_address(0, elemobj.stage_zero_window(layouts.storage(obj)));
        rejects_any([&] { execute_service(cas_site, values, heap, layouts); },
                    "AtomicCompareExchange(staged_zero_window) must refuse before null");
        values.set_address(0, elem64.read_only());
        rejects_any([&] { execute_service(cas_site, values, heap, layouts); },
                    "AtomicCompareExchange(readonly) must refuse");
        values.set_address(0, elem64.slice(1, 8));
        rejects_any([&] { execute_service(cas_site, values, heap, layouts); },
                    "AtomicCompareExchange(misaligned) must refuse");
        values.set_address(0, elemobj);
        rejects_any([&] { execute_service(cas_site, values, heap, layouts); },
                    "AtomicCompareExchange(ref overlap) must refuse");

        // 6b. SameRootByteOffset direct unit tests
        const Id unsafe_tok = scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe").token;
        const auto unsafe_owner = table.bind_type_in(table.module_type(core), unsafe_tok);
        const Id bo_tok = find_method(image, unsafe_tok, "ByteOffset", "10010218101e00101e00");
        const auto bo_i32 = table.instantiate_method(unsafe_owner, bo_tok, {i32});
        ManagedSite bo_site{};
        bo_site.op = ManagedOp::Call;
        bo_site.source = 0;
        bo_site.count = 2;
        bo_site.destination = 0;
        bo_site.result = {Kind::NativeInt, nint};
        bo_site.binding.symbol = bo_i32;
        bo_site.binding.service = static_cast<Id>(Service::SameRootByteOffset);
        bo_site.binding.parameters = {{Kind::ByRef, i32, true}, {Kind::ByRef, i32, true}};
        bo_site.binding.value = {Kind::NativeInt, nint};

        const auto a1 = heap.allocate(arr_i32, 4);
        const auto a2 = heap.allocate(arr_i32, 4);
        const auto e1 = values.view(vm::ManagedAccess::elements(heap.heap(), a1, 0, 4));
        const auto e2 = values.view(vm::ManagedAccess::elements(heap.heap(), a2, 0, 4));
        values.set_address(0, e1.slice(0, 4));
        values.set_address(1, e1.slice(12, 4));
        execute_service(bo_site, values, heap, layouts);
        check(values.load_bits(0) == 12u, "SameRootByteOffset forward");
        values.set_address(0, e1.slice(12, 4));
        values.set_address(1, e1.slice(4, 4));
        execute_service(bo_site, values, heap, layouts);
        check(values.load_bits(0) == static_cast<U64>(std::int64_t{-8}), "SameRootByteOffset backward");
        values.set_address(0, e1.slice(4, 4).read_only());
        values.set_address(1, e1.slice(4, 4).read_only());
        execute_service(bo_site, values, heap, layouts);
        check(values.load_bits(0) == 0u, "SameRootByteOffset zero/readonly");
        // Disjoint heap roots -> refused
        values.set_address(0, e1.slice(0, 4));
        values.set_address(1, e2.slice(0, 4));
        rejects_any([&] { execute_service(bo_site, values, heap, layouts); },
                    "SameRootByteOffset disjoint heap arrays");
        // Null & zero-window addresses -> refused
        values.set_address(0, values.null_address());
        values.set_address(1, e1.slice(0, 4));
        rejects_any([&] { execute_service(bo_site, values, heap, layouts); },
                    "SameRootByteOffset null origin");
        values.set_address(0, elemobj.zero_window(layouts.storage(obj), 1));
        values.set_address(1, elemobj.slice(0, layouts.storage(obj).size_bytes()));
        rejects_any([&] { execute_service(bo_site, values, heap, layouts); },
                    "SameRootByteOffset only_zero");
        values.set_address(0, elemobj.stage_zero_window(layouts.storage(obj)));
        values.set_address(1, elemobj.slice(0, layouts.storage(obj).size_bytes()));
        rejects_any([&] { execute_service(bo_site, values, heap, layouts); },
                    "SameRootByteOffset staged_zero_window");

        // 6c. ArrayRawDataReference direct unit tests
        const auto arr_ref_mid = table.entry({core, mm_arr_ref});
        ManagedSite ar_site{};
        ar_site.op = ManagedOp::Call;
        ar_site.source = 0;
        ar_site.count = 1;
        ar_site.destination = 0;
        ar_site.result = {Kind::ByRef, u8, true};
        ar_site.binding.symbol = arr_ref_mid;
        ar_site.binding.service = static_cast<Id>(Service::ArrayRawDataReference);
        ar_site.binding.parameters = {{Kind::Ref, arr_base}};
        ar_site.binding.value = {Kind::ByRef, u8, true};

        e1.slice(0, 4).store_bits(0x11223344u);
        values.set_reference(0, a1);
        execute_service(ar_site, values, heap, layouts);
        const auto raw_view = values.address(0);
        check(!raw_view.writable_storage() && raw_view.slice(0, 1).load_bits() == 0x44u,
              "ArrayRawDataReference read-only byte view");
        values.set_reference(0, {});
        rejects_null_fault([&] { execute_service(ar_site, values, heap, layouts); },
                           "ArrayRawDataReference(null) must raise NullReference");
        values.set_reference(0, aobj);
        rejects_any([&] { execute_service(ar_site, values, heap, layouts); },
                    "ArrayRawDataReference(object[]) must refuse");

        // 6d. GuidReadonlyAddInt bounds check (only offset 1..3 inside 16B view)
        const Id add_i32_tok = find_method(image, unsafe_tok, "Add", "100102101e00101e0008");
        const auto add_i32_mid = table.instantiate_method(unsafe_owner, add_i32_tok, {i32});
        ManagedSite gadd_site{};
        gadd_site.op = ManagedOp::Call;
        gadd_site.source = 0;
        gadd_site.count = 2;
        gadd_site.destination = 0;
        gadd_site.result = {Kind::ByRef, i32, true};
        gadd_site.binding.symbol = add_i32_mid;
        gadd_site.binding.service = static_cast<Id>(Service::GuidReadonlyAddInt);
        gadd_site.binding.parameters = {{Kind::ByRef, i32, true}, {Kind::I32, i32}};
        gadd_site.binding.value = {Kind::ByRef, i32, true};

        values.set_address(0, e1.slice(0, 16).read_only());
        values.set_bits(1, 3);
        execute_service(gadd_site, values, heap, layouts);
        check(!values.address(0).writable_storage() && values.address(0).size_bytes() == 4u,
              "GuidReadonlyAddInt(3) must land at offset 12 readonly");
        values.set_address(0, e1.slice(0, 16).read_only());
        values.set_bits(1, 4);
        rejects_any([&] { execute_service(gadd_site, values, heap, layouts); },
                    "GuidReadonlyAddInt(4) out of range");
        values.set_address(0, e1.slice(0, 16).read_only());
        values.set_bits(1, 0);
        rejects_any([&] { execute_service(gadd_site, values, heap, layouts); },
                    "GuidReadonlyAddInt(0) out of range");
        values.set_address(0, e1.slice(0, 8).read_only());
        values.set_bits(1, 1);
        rejects_any([&] { execute_service(gadd_site, values, heap, layouts); },
                    "GuidReadonlyAddInt short view");
        values.set_address(0, values.null_address());
        values.set_bits(1, 1);
        rejects_null_fault([&] { execute_service(gadd_site, values, heap, layouts); },
                           "GuidReadonlyAddInt(null) must raise NullReference");

        // 6e. [P2-A] PROBE-3C: VolatileBorrow & VolatileView reject only_zero/staged_zero_window
        //     with Unsupported and raise ObjectFault{NullReference} on null address.
        const Id asref_tok = find_method(image, unsafe_tok, "AsRef", "100101101e00101e00");
        const Id as_tok = find_method(image, unsafe_tok, "As", "100201101e01101e00");
        const auto asref_i32 = table.instantiate_method(unsafe_owner, asref_tok, {i32});
        const auto as_i32_u32 = table.instantiate_method(unsafe_owner, as_tok, {i32, table.primitive(0x09)});
        const auto only_zero_addr = elemobj.zero_window(layouts.storage(obj), 1);
        const auto staged_zero = elemobj.stage_zero_window(layouts.storage(obj));
        for (bool is_borrow : {true, false}) {
            ManagedSite vs{};
            vs.op = ManagedOp::Call;
            vs.source = 0;
            vs.count = 1;
            vs.destination = 0;
            vs.binding.symbol = is_borrow ? asref_i32 : as_i32_u32;
            vs.binding.service = static_cast<Id>(is_borrow ? Service::VolatileBorrow : Service::VolatileView);
            vs.binding.parameters = {{Kind::ByRef, i32, is_borrow}};
            vs.binding.value = {Kind::ByRef, is_borrow ? i32 : table.primitive(0x09), false};
            vs.result = vs.binding.value;

            values.set_address(0, values.null_address());
            rejects_null_fault([&] { execute_service(vs, values, heap, layouts); },
                               is_borrow ? "PROBE-3C VolatileBorrow(null) -> NullReference"
                                         : "PROBE-3C VolatileView(null) -> NullReference");
            values.set_address(0, only_zero_addr);
            rejects_any([&] { execute_service(vs, values, heap, layouts); },
                        is_borrow ? "PROBE-3C VolatileBorrow(only_zero) -> Unsupported"
                                  : "PROBE-3C VolatileView(only_zero) -> Unsupported");
            values.set_address(0, staged_zero);
            rejects_any([&] { execute_service(vs, values, heap, layouts); },
                        is_borrow ? "PROBE-3C VolatileBorrow(staged_zero) -> Unsupported"
                                  : "PROBE-3C VolatileView(staged_zero) -> Unsupported");
        }

        // 6f. [P1] DEFECT-W14-T2-4: Interlocked.Read direct execute_service on read-only 8B storage
        //     must read cleanly without mutating, reject only_zero / non-zero comparand, and fault on null.
        const auto read_i64_mid = table.entry({core, read_i64});
        const auto asref_i64 = table.instantiate_method(unsafe_owner, asref_tok, {i64});
        const auto a_i64 = heap.allocate(table.szarray(i64), 2);
        values.set_reference(15, a_i64);
        const auto ro_cell = values.view(vm::ManagedAccess::elements(heap.heap(), a_i64, 0, 2))
                                 .slice(0, 8u);
        ro_cell.store_bits(0x1122334455667788ULL);

        ManagedSite aiv_read{};
        aiv_read.op = ManagedOp::Call;
        aiv_read.source = 0;
        aiv_read.count = 1;
        aiv_read.destination = 0;
        aiv_read.binding.symbol = asref_i64;
        aiv_read.binding.service = static_cast<Id>(Service::AtomicIntegerView);
        aiv_read.binding.parameters = {{Kind::ByRef, i64, true}};
        aiv_read.binding.value = {Kind::ByRef, i64, false};
        aiv_read.result = aiv_read.binding.value;

        values.set_address(0, ro_cell.read_only());
        execute_service(aiv_read, values, heap, layouts, nullptr, read_i64_mid);
        check(!values.address(0).writable_storage(),
              "AtomicIntegerView inside Interlocked.Read must keep address read-only");
        values.set_address(0, only_zero_addr);
        rejects_any([&] { execute_service(aiv_read, values, heap, layouts, nullptr, read_i64_mid); },
                    "AtomicIntegerView(only_zero) inside Interlocked.Read");

        ManagedSite cas_read{};
        cas_read.op = ManagedOp::Call;
        cas_read.source = 0;
        cas_read.count = 3;
        cas_read.destination = 0;
        cas_read.binding.symbol = cas_i64_mid;
        cas_read.binding.service = static_cast<Id>(Service::AtomicCompareExchange);
        cas_read.binding.parameters = {{Kind::ByRef, i64, false}, {Kind::I64, i64}, {Kind::I64, i64}};
        cas_read.binding.value = {Kind::I64, i64};
        cas_read.result = cas_read.binding.value;

        values.set_address(0, ro_cell.read_only());
        values.set_bits(1, 0u);
        values.set_bits(2, 0u);
        execute_service(cas_read, values, heap, layouts, nullptr, read_i64_mid);
        check(values.load_bits(0) == 0x1122334455667788ULL &&
              ro_cell.load_bits() == 0x1122334455667788ULL,
              "Interlocked.Read CAS dispatch must read readonly 8B storage without writing");
        values.set_address(0, ro_cell.read_only());
        values.set_bits(1, 1u);
        values.set_bits(2, 0u);
        rejects_any([&] { execute_service(cas_read, values, heap, layouts, nullptr, read_i64_mid); },
                    "Interlocked.Read CAS dispatch with non-zero arg1 must refuse", Error::InternalError);
        values.set_address(0, values.null_address());
        values.set_bits(1, 0u);
        values.set_bits(2, 0u);
        rejects_null_fault([&] { execute_service(cas_read, values, heap, layouts, nullptr, read_i64_mid); },
                           "Interlocked.Read CAS dispatch(null) -> NullReference");

        // 6g. [P0] DEFECT-W14-T2-1 VM defense-in-depth in vm::execute_object:
        //     scalar LoadIndirect/StoreIndirect must reject contains_function(), and
        //     Kind::Function LoadIndirect/StoreIndirect must require is_exact_function_slot().
        const auto fn_sig = table.function_pointer(i32, {i32});
        const auto fn_arr = heap.allocate(table.szarray(fn_sig), 2);
        values.set_reference(16, fn_arr);
        const auto fn_slot = values.view(vm::ManagedAccess::elements(heap.heap(), fn_arr, 0, 2))
                                 .slice(0, static_cast<Id>(sizeof(std::uintptr_t)));
        check(fn_slot.contains_function() && fn_slot.is_exact_function_slot(),
              "fn_arr element must be exact function slot");

        // Positive control: Kind::Function StoreIndirect + LoadIndirect on exact function slot.
        {
            ManagedSite st_fn{};
            st_fn.op = ManagedOp::StoreIndirect;
            st_fn.source = 0;
            st_fn.count = 2;
            st_fn.binding.value = {Kind::Function, fn_sig};
            values.set_address(0, fn_slot);
            values.set_bits(1, read_i64_mid);
            vm::execute_object(st_fn, values, heap, layouts);

            ManagedSite ld_fn{};
            ld_fn.op = ManagedOp::LoadIndirect;
            ld_fn.source = 0;
            ld_fn.count = 1;
            ld_fn.destination = 2;
            ld_fn.binding.value = {Kind::Function, fn_sig};
            ld_fn.result = {Kind::Function, fn_sig};
            values.set_address(0, fn_slot);
            vm::execute_object(ld_fn, values, heap, layouts);
            check(values.load_bits(2) == read_i64_mid, "exact Kind::Function round-trip failed");
        }
        // Negative controls: scalar LoadIndirect/StoreIndirect against function slot must reject!
        for (ir::ValueType bad_scalar : {ir::ValueType{Kind::I64, i64},
                                         ir::ValueType{Kind::NativeInt, nint},
                                         ir::ValueType{Kind::I32, i32},
                                         ir::ValueType{Kind::F32, table.primitive(0x0c)},
                                         ir::ValueType{Kind::F64, table.primitive(0x0d)}}) {
            ManagedSite ld_bad{};
            ld_bad.op = ManagedOp::LoadIndirect;
            ld_bad.source = 0;
            ld_bad.count = 1;
            ld_bad.destination = 2;
            ld_bad.binding.value = bad_scalar;
            ld_bad.result = bad_scalar;
            values.set_address(0, fn_slot);
            rejects_any([&] { vm::execute_object(ld_bad, values, heap, layouts); },
                        "VM LoadIndirect scalar on Function slot must reject");

            ManagedSite st_bad{};
            st_bad.op = ManagedOp::StoreIndirect;
            st_bad.source = 0;
            st_bad.count = 2;
            st_bad.binding.value = bad_scalar;
            values.set_address(0, fn_slot);
            values.set_bits(1, 0xdeadbeefULL);
            rejects_any([&] { vm::execute_object(st_bad, values, heap, layouts); },
                        "VM StoreIndirect scalar into Function slot must reject");
        }
        // Negative control: Kind::Function LoadIndirect/StoreIndirect on non-function i64 slot must reject!
        {
            ManagedSite forge_ld{};
            forge_ld.op = ManagedOp::LoadIndirect;
            forge_ld.source = 0;
            forge_ld.count = 1;
            forge_ld.destination = 2;
            forge_ld.binding.value = {Kind::Function, fn_sig};
            forge_ld.result = {Kind::Function, fn_sig};
            values.set_address(0, ro_cell);
            rejects_any([&] { vm::execute_object(forge_ld, values, heap, layouts); },
                        "VM LoadIndirect Function on non-function i64 slot must reject");

            ManagedSite forge_st{};
            forge_st.op = ManagedOp::StoreIndirect;
            forge_st.source = 0;
            forge_st.count = 2;
            forge_st.binding.value = {Kind::Function, fn_sig};
            values.set_address(0, ro_cell);
            values.set_bits(1, read_i64_mid);
            rejects_any([&] { vm::execute_object(forge_st, values, heap, layouts); },
                        "VM StoreIndirect Function into non-function i64 slot must reject");
        }
    }

    // 7. [P0] DEFECT-W14-T2-3: All 28 CoreLib Volatile::{Read, Write} wrappers (0x060042c1..0x060042dc)
    //    pass valid_volatile_body and out-of-vector site identity rejects.
    {
        types::InstantiationTable table(scope);
        const auto vol_owner = table.bind_type_in(table.module_type(core), vol_tok);
        const auto t_str = table.primitive(0x0e);
        for (Id tok = 0x060042c1u; tok <= 0x060042dcu; ++tok) {
            check(is_volatile_wrapper(scope, {core, tok}), "is_volatile_wrapper must cover all 28 overloads");
            const auto mid = (tok == 0x060042dbu || tok == 0x060042dcu)
                ? table.instantiate_method(vol_owner, tok, {t_str})
                : table.entry({core, tok});
            const auto plan = prepare::plan_managed(table, mid);
            Id budget = 1u << 22;
            prepare::validate_obligations(table, plan, budget, validate_restricted_site);
            for (const auto& m : plan.methods) {
                if (m.id != mid) continue;
                check(valid_volatile_body(table, m.id, m.definition, m.checked),
                      "valid_volatile_body must pass on genuine Volatile wrapper");
                for (const auto& s : m.checked.sites) {
                    const auto svc = static_cast<Service>(s.binding.service);
                    if (svc == Service::VolatileBorrow || svc == Service::VolatileView ||
                        svc == Service::VolatileResult) {
                        check(valid_volatile_site(table, m.id, s, &m.checked),
                              "valid_volatile_site in-vector identity");
                        ManagedSite copy = s;
                        check(!valid_volatile_site(table, m.id, copy, &m.checked),
                              "valid_volatile_site must reject out-of-vector site copy");
                    }
                }
            }
        }
    }
}

// ============================================================================
// Part 2: Synthetic CLI PE Builder for Live CoreLib E2E + Negative Controls
// ============================================================================
struct SyntheticAssembly {
    std::vector<U8> pe;
    // Positive A2
    U32 m_volatile_barriers = 0;
    U32 m_volatile_read_i32 = 0;
    U32 m_volatile_write_i32 = 0;
    U32 m_interlocked_read_i64 = 0;
    U32 m_interlocked_read_u64 = 0;
    U32 m_interlocked_read_ro_i64 = 0;
    U32 m_interlocked_read_ro_u64 = 0;
    U32 m_interlocked_and_u32 = 0;
    U32 m_interlocked_and_u64 = 0;
    U32 m_interlocked_or_u32 = 0;
    U32 m_interlocked_or_u64 = 0;
    U32 m_interlocked_read_null_catch = 0;
    // Positive A5
    U32 m_guid_eq_neq = 0;
    U32 m_guid_equals_guid = 0;
    U32 m_guid_equals_obj = 0;
    U32 m_byte_offset_lo = 0;
    U32 m_byte_offset_hi = 0;
    U32 m_byte_offset_rev = 0;
    U32 m_byte_offset_str = 0;
    U32 m_mm_get_ref_i32 = 0;
    U32 m_mm_get_ref_empty_catch = 0;
    U32 m_mm_get_ref_empty_str = 0;
    U32 m_mm_get_ref_end_str = 0;
    U32 m_mm_get_ref_mid_zero_str = 0;
    U32 m_mm_get_ref_empty_char_catch = 0;
    U32 m_ascii_valid_bytes = 0;
    U32 m_ascii_valid_chars = 0;
    U32 m_mm_arr_data_i32 = 0;
    U32 m_mm_arr_data_null_catch = 0;
    // Negative controls
    U32 m_neg_cas_ro_i64 = 0;
    U32 m_neg_b7_asref = 0;
    U32 m_neg_b7_as = 0;
    U32 m_neg_b7_read_unaligned = 0;
    U32 m_neg_b7_write_unaligned = 0;
    U32 m_neg_b7_add_byte_offset = 0;
    U32 m_neg_bo_disjoint_heap = 0;
    U32 m_neg_bo_disjoint_locals = 0;
    U32 m_neg_bo_null = 0;
    U32 m_neg_mm_get_ref_write = 0;
    U32 m_neg_mm_get_ref_escape = 0;
    U32 m_neg_mm_get_ref_zero_arr = 0;
    U32 m_neg_mm_get_ref_zero_char_arr = 0;
    U32 m_neg_mm_arr_write = 0;
    U32 m_neg_mm_arr_escape = 0;
    U32 m_neg_mm_arr_obj = 0;
    U32 m_neg_mm_arr_str = 0;
    U32 m_neg_mm_arr_padded = 0;
    U32 m_neg_mm_arr_zero = 0;
    // Tamper helper
    U32 m_harmless_i32 = 0;
    U32 m_ro_holder_ctor = 0;

    explicit SyntheticAssembly(const metadata::CliImage& core_img) {
        const auto& ct = core_img.tables();
        const U16 core_maj = static_cast<U16>(ct.column(0x20000001u, 1));
        const U16 core_min = static_cast<U16>(ct.column(0x20000001u, 2));
        const U16 core_bld = static_cast<U16>(ct.column(0x20000001u, 3));
        const U16 core_rev = static_cast<U16>(ct.column(0x20000001u, 4));
        const U32 core_flags = ct.column(0x20000001u, 5);
        const Bytes core_pk = ct.blob(ct.column(0x20000001u, 6));

        std::vector<U8> strings{0};
        auto add_str = [&](std::string_view s) -> U16 {
            const U16 off = static_cast<U16>(strings.size());
            strings.insert(strings.end(), s.begin(), s.end());
            strings.push_back(0);
            return off;
        };

        std::vector<U8> blobs{0};
        auto add_blob = [&](const std::vector<U8>& b) -> U16 {
            const U16 off = static_cast<U16>(blobs.size());
            append_vec(blobs, enc_u32(static_cast<U32>(b.size())));
            append_vec(blobs, b);
            return off;
        };
        auto add_blob_il = [&](std::initializer_list<U8> b) -> U16 {
            return add_blob(std::vector<U8>(b));
        };

        std::vector<U8> us_heap{0};
        auto add_us16 = [&](std::initializer_list<U16> units) -> U32 {
            const U32 off = static_cast<U32>(us_heap.size());
            const U32 byte_len = static_cast<U32>(units.size() * 2 + 1);
            append_vec(us_heap, enc_u32(byte_len));
            U8 high_flag = 0;
            for (U16 ch : units) {
                us_heap.push_back(static_cast<U8>(ch & 0xffu));
                us_heap.push_back(static_cast<U8>(ch >> 8));
                if (ch >= 0x80u) high_flag = 1;
            }
            us_heap.push_back(high_flag);
            return 0x70000000u | off;
        };

        const U32 us_ascii = add_us16({'H', 'e', 'l', 'l', 'o', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0'});
        const U32 us_non_ascii = add_us16({'H', 'e', 'l', 'l', 'o', 0x0080, 'W', 'o', 'r', 'l', 'd'});
        const U32 us_empty = add_us16({});

        const U16 s_mod = add_str("Wave14Cases.dll");
        const U16 s_asm = add_str("Wave14Cases");
        const U16 s_core = add_str("System.Private.CoreLib");
        const U16 s_sys = add_str("System");
        const U16 s_thr = add_str("System.Threading");
        const U16 s_txt = add_str("System.Text");
        const U16 s_rcs = add_str("System.Runtime.CompilerServices");
        const U16 s_ris = add_str("System.Runtime.InteropServices");
        const U16 s_ns = add_str("Wave14");
        const U16 s_cases = add_str("Cases");
        const U16 s_padded = add_str("PaddedStruct");
        const U16 s_ro_holder = add_str("ReadonlyHolder");

        const U16 b_core_pk = add_blob(std::vector<U8>(core_pk.data, core_pk.data + core_pk.size));

        struct TypeRefRow { U16 scope; U16 name; U16 ns; };
        std::vector<TypeRefRow> type_refs;
        auto add_tref = [&](const char* name, U16 ns) -> U16 {
            type_refs.push_back({6, add_str(name), ns});
            return static_cast<U16>(type_refs.size());
        };
        const U16 rid_obj = add_tref("Object", s_sys);                  // 1
        const U16 rid_valtype = add_tref("ValueType", s_sys);           // 2
        const U16 rid_vol = add_tref("Volatile", s_thr);                // 3
        const U16 rid_inter = add_tref("Interlocked", s_thr);           // 4
        const U16 rid_guid = add_tref("Guid", s_sys);                   // 5
        const U16 rid_unsafe = add_tref("Unsafe", s_rcs);               // 6
        const U16 rid_mm = add_tref("MemoryMarshal", s_ris);            // 7
        const U16 rid_ros = add_tref("ReadOnlySpan`1", s_sys);          // 8
        const U16 rid_ascii = add_tref("Ascii", s_txt);                 // 9
        const U16 rid_arr = add_tref("Array", s_sys);                   // 10
        const U16 rid_me = add_tref("MemoryExtensions", s_sys);         // 11
        const U16 rid_nre = add_tref("NullReferenceException", s_sys);  // 12

        auto tdor_tdef = [](U16 rid) -> U32 { return static_cast<U32>(rid) << 2; };
        auto tdor_tref = [](U16 rid) -> U32 { return (static_cast<U32>(rid) << 2) | 1u; };
        auto mrp_tref = [](U16 rid) -> U16 { return static_cast<U16>((rid << 3) | 1u); };
        auto mrp_tspec = [](U16 rid) -> U16 { return static_cast<U16>((rid << 3) | 4u); };

        auto ros_sig = [&](U8 elem) {
            std::vector<U8> v{0x15, 0x11};
            append_vec(v, enc_u32(tdor_tref(rid_ros)));
            v.push_back(0x01);
            v.push_back(elem);
            return v;
        };
        auto guid_vt_sig = [&]() {
            std::vector<U8> v{0x11};
            append_vec(v, enc_u32(tdor_tref(rid_guid)));
            return v;
        };

        // TypeSpecs (0x1b)
        std::vector<U16> type_specs;
        auto add_tspec = [&](const std::vector<U8>& sig) -> U16 {
            type_specs.push_back(add_blob(sig));
            return static_cast<U16>(type_specs.size());
        };
        const U16 ts_ros_i32 = add_tspec(ros_sig(0x08));
        const U16 ts_ros_u8 = add_tspec(ros_sig(0x05));
        const U16 ts_ros_ch = add_tspec(ros_sig(0x03));
        const U32 tok_ts_i32 = 0x1b000000u | add_tspec({0x08});
        const U32 tok_ts_u8 = 0x1b000000u | add_tspec({0x05});
        const U32 tok_ts_ch = 0x1b000000u | add_tspec({0x03});
        const U32 tok_ts_obj = 0x1b000000u | add_tspec({0x1c});
        const U32 tok_ts_str = 0x1b000000u | add_tspec({0x0e});
        const U32 tok_tref_guid = 0x01000000u | rid_guid;
        const U32 tok_tref_nre = 0x01000000u | rid_nre;
        const U32 tok_tdef_padded = 0x02000003u;
        const U32 tok_fdef_ro_i64 = 0x04000003u;
        const U32 tok_fdef_ro_u64 = 0x04000004u;

        // MemberRefs (0x0a)
        struct MemberRefRow { U16 parent; U16 name; U16 sig; };
        std::vector<MemberRefRow> member_refs;
        auto add_mref = [&](U16 parent, const char* name, U16 sig) -> U32 {
            member_refs.push_back({parent, add_str(name), sig});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };

        // A2 MemberRefs
        const U32 mr_obj_ctor = add_mref(mrp_tref(rid_obj), ".ctor", add_blob_il({0x20, 0x00, 0x01}));
        const U32 mr_vol_rb = add_mref(mrp_tref(rid_vol), "ReadBarrier", add_blob_il({0x00, 0x00, 0x01}));
        const U32 mr_vol_wb = add_mref(mrp_tref(rid_vol), "WriteBarrier", add_blob_il({0x00, 0x00, 0x01}));
        const U32 mr_vol_read_i32 = add_mref(mrp_tref(rid_vol), "Read", add_blob_il({0x00, 0x01, 0x08, 0x10, 0x08}));
        const U32 mr_vol_write_i32 = add_mref(mrp_tref(rid_vol), "Write", add_blob_il({0x00, 0x02, 0x01, 0x10, 0x08, 0x08}));
        const U32 mr_read_i64 = add_mref(mrp_tref(rid_inter), "Read", add_blob_il({0x00, 0x01, 0x0a, 0x10, 0x0a}));
        const U32 mr_read_u64 = add_mref(mrp_tref(rid_inter), "Read", add_blob_il({0x00, 0x01, 0x0b, 0x10, 0x0b}));
        const U32 mr_cas_i64 = add_mref(mrp_tref(rid_inter), "CompareExchange",
            add_blob_il({0x00, 0x03, 0x0a, 0x10, 0x0a, 0x0a, 0x0a}));
        const U32 mr_and_u32 = add_mref(mrp_tref(rid_inter), "And", add_blob_il({0x00, 0x02, 0x09, 0x10, 0x09, 0x09}));
        const U32 mr_and_u64 = add_mref(mrp_tref(rid_inter), "And", add_blob_il({0x00, 0x02, 0x0b, 0x10, 0x0b, 0x0b}));
        const U32 mr_or_u32 = add_mref(mrp_tref(rid_inter), "Or", add_blob_il({0x00, 0x02, 0x09, 0x10, 0x09, 0x09}));
        const U32 mr_or_u64 = add_mref(mrp_tref(rid_inter), "Or", add_blob_il({0x00, 0x02, 0x0b, 0x10, 0x0b, 0x0b}));

        // A5 Guid MemberRefs
        const U32 mr_guid_ctor = add_mref(mrp_tref(rid_guid), ".ctor",
            add_blob_il({0x20, 0x0b, 0x01, 0x08, 0x06, 0x06, 0x05, 0x05, 0x05, 0x05, 0x05, 0x05, 0x05, 0x05}));
        std::vector<U8> sig_guid_eq{0x00, 0x02, 0x02};
        append_vec(sig_guid_eq, guid_vt_sig());
        append_vec(sig_guid_eq, guid_vt_sig());
        const U16 b_guid_eq = add_blob(sig_guid_eq);
        const U32 mr_guid_op_eq = add_mref(mrp_tref(rid_guid), "op_Equality", b_guid_eq);
        const U32 mr_guid_op_neq = add_mref(mrp_tref(rid_guid), "op_Inequality", b_guid_eq);
        std::vector<U8> sig_guid_equals{0x20, 0x01, 0x02};
        append_vec(sig_guid_equals, guid_vt_sig());
        const U32 mr_guid_equals_guid = add_mref(mrp_tref(rid_guid), "Equals", add_blob(sig_guid_equals));
        const U32 mr_guid_equals_obj = add_mref(mrp_tref(rid_guid), "Equals", add_blob_il({0x20, 0x01, 0x02, 0x1c}));

        // A5 Unsafe / MemoryMarshal / ReadOnlySpan / Ascii MemberRefs
        const U32 mr_byte_offset = add_mref(mrp_tref(rid_unsafe), "ByteOffset",
            add_blob_il({0x10, 0x01, 0x02, 0x18, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00}));
        const U32 mr_null_ref = add_mref(mrp_tref(rid_unsafe), "NullRef",
            add_blob_il({0x10, 0x01, 0x00, 0x10, 0x1e, 0x00}));
        const U32 mr_as_ref = add_mref(mrp_tref(rid_unsafe), "AsRef",
            add_blob_il({0x10, 0x01, 0x01, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00}));
        const U32 mr_as = add_mref(mrp_tref(rid_unsafe), "As",
            add_blob_il({0x10, 0x02, 0x01, 0x10, 0x1e, 0x01, 0x10, 0x1e, 0x00}));
        const U32 mr_read_unaligned = add_mref(mrp_tref(rid_unsafe), "ReadUnaligned",
            add_blob_il({0x10, 0x01, 0x01, 0x1e, 0x00, 0x10, 0x05}));
        const U32 mr_write_unaligned = add_mref(mrp_tref(rid_unsafe), "WriteUnaligned",
            add_blob_il({0x10, 0x01, 0x02, 0x01, 0x10, 0x05, 0x1e, 0x00}));
        const U32 mr_add_byte_offset = add_mref(mrp_tref(rid_unsafe), "AddByteOffset",
            add_blob_il({0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x19}));

        std::vector<U8> sig_mm_get_ref{0x10, 0x01, 0x01, 0x10, 0x1e, 0x00, 0x15, 0x11};
        append_vec(sig_mm_get_ref, enc_u32(tdor_tref(rid_ros)));
        append_bytes(sig_mm_get_ref, {0x01, 0x1e, 0x00});
        const U32 mr_mm_get_ref = add_mref(mrp_tref(rid_mm), "GetReference", add_blob(sig_mm_get_ref));

        std::vector<U8> sig_mm_arr_ref{0x00, 0x01, 0x10, 0x05, 0x12};
        append_vec(sig_mm_arr_ref, enc_u32(tdor_tref(rid_arr)));
        const U32 mr_mm_arr_ref = add_mref(mrp_tref(rid_mm), "GetArrayDataReference", add_blob(sig_mm_arr_ref));

        const U16 b_ros_ctor_arr = add_blob_il({0x20, 0x01, 0x01, 0x1d, 0x13, 0x00});
        const U32 mr_ros_i32_ctor = add_mref(mrp_tspec(ts_ros_i32), ".ctor", b_ros_ctor_arr);
        const U32 mr_ros_u8_ctor = add_mref(mrp_tspec(ts_ros_u8), ".ctor", b_ros_ctor_arr);
        const U32 mr_ros_ch_ctor = add_mref(mrp_tspec(ts_ros_ch), ".ctor", b_ros_ctor_arr);

        std::vector<U8> sig_ascii_u8{0x00, 0x01, 0x02};
        append_vec(sig_ascii_u8, ros_sig(0x05));
        const U32 mr_ascii_u8 = add_mref(mrp_tref(rid_ascii), "IsValid", add_blob(sig_ascii_u8));

        std::vector<U8> sig_ascii_ch{0x00, 0x01, 0x02};
        append_vec(sig_ascii_ch, ros_sig(0x03));
        const U32 mr_ascii_ch = add_mref(mrp_tref(rid_ascii), "IsValid", add_blob(sig_ascii_ch));

        std::vector<U8> sig_me_asspan_str{0x00, 0x01};
        append_vec(sig_me_asspan_str, ros_sig(0x03));
        sig_me_asspan_str.push_back(0x0e);
        const U32 mr_me_asspan_str = add_mref(mrp_tref(rid_me), "AsSpan", add_blob(sig_me_asspan_str));

        std::vector<U8> sig_me_asspan_str_sl{0x00, 0x03};
        append_vec(sig_me_asspan_str_sl, ros_sig(0x03));
        append_bytes(sig_me_asspan_str_sl, {0x0e, 0x08, 0x08});
        const U32 mr_me_asspan_str_sl = add_mref(mrp_tref(rid_me), "AsSpan", add_blob(sig_me_asspan_str_sl));

        // MethodSpecs (0x2b)
        struct MethodSpecRow { U16 method; U16 sig; };
        std::vector<MethodSpecRow> method_specs;
        auto add_mspec = [&](U32 mref_tok, std::initializer_list<U8> sig) -> U32 {
            const U16 coded = static_cast<U16>(((mref_tok & 0x00ffffffu) << 1) | 1u);
            method_specs.push_back({coded, add_blob_il(sig)});
            return 0x2b000000u | static_cast<U32>(method_specs.size());
        };
        const U32 ms_bo_i32 = add_mspec(mr_byte_offset, {0x0a, 0x01, 0x08});
        const U32 ms_bo_str = add_mspec(mr_byte_offset, {0x0a, 0x01, 0x0e});
        const U32 ms_null_i64 = add_mspec(mr_null_ref, {0x0a, 0x01, 0x0a});
        const U32 ms_null_i32 = add_mspec(mr_null_ref, {0x0a, 0x01, 0x08});
        const U32 ms_mm_get_ref_i32 = add_mspec(mr_mm_get_ref, {0x0a, 0x01, 0x08});
        const U32 ms_mm_get_ref_ch = add_mspec(mr_mm_get_ref, {0x0a, 0x01, 0x03});
        const U32 ms_asref_i32 = add_mspec(mr_as_ref, {0x0a, 0x01, 0x08});
        const U32 ms_as_i32_f32 = add_mspec(mr_as, {0x0a, 0x02, 0x08, 0x0c});
        const U32 ms_read_unaligned_i32 = add_mspec(mr_read_unaligned, {0x0a, 0x01, 0x08});
        const U32 ms_write_unaligned_i32 = add_mspec(mr_write_unaligned, {0x0a, 0x01, 0x08});
        const U32 ms_add_byte_offset_i32 = add_mspec(mr_add_byte_offset, {0x0a, 0x01, 0x08});

        // StandAloneSigs (0x11)
        std::vector<U16> standalone_sigs;
        auto add_lsig_vec = [&](const std::vector<U8>& sig) -> U32 {
            standalone_sigs.push_back(add_blob(sig));
            return 0x11000000u | static_cast<U32>(standalone_sigs.size());
        };
        auto add_lsig = [&](std::initializer_list<U8> sig) -> U32 {
            return add_lsig_vec(std::vector<U8>(sig));
        };
        const U32 ls_i64 = add_lsig({0x07, 0x01, 0x0a});
        const U32 ls_u64 = add_lsig({0x07, 0x01, 0x0b});
        const U32 ls_u32_u32 = add_lsig({0x07, 0x02, 0x09, 0x09});
        const U32 ls_u64_u64 = add_lsig({0x07, 0x02, 0x0b, 0x0b});
        const U32 ls_i32 = add_lsig({0x07, 0x01, 0x08});
        const U32 ls_two_i32 = add_lsig({0x07, 0x02, 0x08, 0x08});
        const U32 ls_u8 = add_lsig({0x07, 0x01, 0x05});
        const U32 ls_arr_i32 = add_lsig({0x07, 0x01, 0x1d, 0x08});
        const U32 ls_two_arr_i32 = add_lsig({0x07, 0x02, 0x1d, 0x08, 0x1d, 0x08});
        const U32 ls_arr_str = add_lsig({0x07, 0x01, 0x1d, 0x0e});
        const U32 ls_arr_u8 = add_lsig({0x07, 0x01, 0x1d, 0x05});
        const U32 ls_ref_i32 = add_lsig({0x07, 0x01, 0x10, 0x08});
        const U32 ls_ref_u8 = add_lsig({0x07, 0x01, 0x10, 0x05});
        std::vector<U8> lsig_two_guids{0x07, 0x02};
        append_vec(lsig_two_guids, guid_vt_sig());
        append_vec(lsig_two_guids, guid_vt_sig());
        const U32 ls_two_guids = add_lsig_vec(lsig_two_guids);
        std::vector<U8> lsig_ros_i32_i32{0x07, 0x02};
        append_vec(lsig_ros_i32_i32, ros_sig(0x08));
        lsig_ros_i32_i32.push_back(0x08);
        const U32 ls_ros_i32_i32 = add_lsig_vec(lsig_ros_i32_i32);
        std::vector<U8> lsig_ros_ch_i32{0x07, 0x02};
        append_vec(lsig_ros_ch_i32, ros_sig(0x03));
        lsig_ros_ch_i32.push_back(0x08);
        const U32 ls_ros_ch_i32 = add_lsig_vec(lsig_ros_ch_i32);

        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; };
        std::vector<MethodRow> methods;
        std::vector<U8> code_area;
        constexpr U32 code_rva_base = 0x2080u;
        struct EhClause { U32 try_off; U32 try_len; U32 hdl_off; U32 hdl_len; U32 tok; };
        auto add_method = [&](const char* name, U16 sig, const std::vector<U8>& il, U32 lsig = 0,
                              const EhClause* eh = nullptr, U16 flags = 0x0096u) -> U32 {
            while (code_area.size() % 4) code_area.push_back(0);
            const U32 rva = code_rva_base + static_cast<U32>(code_area.size());
            const U16 hdr = eh ? 0x301bu : 0x3013u;
            code_area.push_back(static_cast<U8>(hdr & 0xffu));
            code_area.push_back(static_cast<U8>(hdr >> 8));
            code_area.push_back(16);
            code_area.push_back(0);
            append_u32(code_area, static_cast<U32>(il.size()));
            append_u32(code_area, lsig);
            code_area.insert(code_area.end(), il.begin(), il.end());
            if (eh) {
                while (code_area.size() % 4) code_area.push_back(0);
                // Fat EH section (flags = 0x41, size = 4 + 24 = 28)
                code_area.push_back(0x41);
                code_area.push_back(28);
                code_area.push_back(0);
                code_area.push_back(0);
                append_u32(code_area, 0u);  // COR_ILEXCEPTION_CLAUSE_NONE (catch)
                append_u32(code_area, eh->try_off);
                append_u32(code_area, eh->try_len);
                append_u32(code_area, eh->hdl_off);
                append_u32(code_area, eh->hdl_len);
                append_u32(code_area, eh->tok);
            }
            methods.push_back({rva, 0, flags, add_str(name), sig, 1});
            return 0x06000000u | static_cast<U32>(methods.size());
        };

        const U16 sig_i32_i32 = add_blob_il({0x00, 0x01, 0x08, 0x08});

        auto emit_i32 = [](std::vector<U8>& il, U32 val) {
            il.push_back(0x20);
            append_u32(il, val);
        };
        auto emit_i64 = [](std::vector<U8>& il, U64 val) {
            il.push_back(0x21);
            append_u64(il, val);
        };
        auto emit_op_tok = [](std::vector<U8>& il, U8 op, U32 tok) {
            il.push_back(op);
            append_u32(il, tok);
        };

        // 1. Volatile.ReadBarrier() + Volatile.WriteBarrier(), return x + 7
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x28, mr_vol_rb);
            emit_op_tok(il, 0x28, mr_vol_wb);
            il.push_back(0x02);
            emit_i32(il, 7);
            il.push_back(0x58);
            il.push_back(0x2a);
            m_volatile_barriers = add_method("VolatileBarriers", sig_i32_i32, il);
        }

        // 2. Interlocked.Read(ref long): v = (long)x * 0x100000001L + 10L; return (int)(Read(ref v) ^ (Read(ref v) >> 32))
        {
            std::vector<U8> il;
            il.push_back(0x02);  // ldarg.0
            il.push_back(0x6a);  // conv.i8
            emit_i64(il, 0x0000000100000001ULL);
            il.push_back(0x5a);  // mul
            emit_i64(il, 10ULL);
            il.push_back(0x58);  // add
            il.push_back(0x0a);  // stloc.0
            il.push_back(0x12); il.push_back(0x00);  // ldloca.s 0
            emit_op_tok(il, 0x28, mr_read_i64);
            il.push_back(0x25);  // dup
            emit_i32(il, 32);
            il.push_back(0x64);  // shr.un
            il.push_back(0x61);  // xor
            il.push_back(0x69);  // conv.i4
            il.push_back(0x2a);
            m_interlocked_read_i64 = add_method("InterlockedReadI64", sig_i32_i32, il, ls_i64);
        }

        // 3. Interlocked.Read(ref ulong): v = 0xFEDCBA9800000000UL | (uint)x; return (int)((r >> 32) ^ r)
        {
            std::vector<U8> il;
            emit_i64(il, 0xFEDCBA9800000000ULL);
            il.push_back(0x02);
            il.push_back(0x6e);  // conv.u8
            il.push_back(0x60);  // or
            il.push_back(0x0a);  // stloc.0
            il.push_back(0x12); il.push_back(0x00);
            emit_op_tok(il, 0x28, mr_read_u64);
            il.push_back(0x25);
            emit_i32(il, 32);
            il.push_back(0x64);  // shr.un
            il.push_back(0x61);  // xor
            il.push_back(0x69);  // conv.i4
            il.push_back(0x2a);
            m_interlocked_read_u64 = add_method("InterlockedReadU64", sig_i32_i32, il, ls_u64);
        }

        // 4. Interlocked.And(ref uint, uint): v = 0xF0F0A5A5u; old = And(ref v, (uint)x); return old * 31 + v
        {
            std::vector<U8> il;
            emit_i32(il, 0xF0F0A5A5u);
            il.push_back(0x0a);  // stloc.0 (v)
            il.push_back(0x12); il.push_back(0x00);
            il.push_back(0x02);
            emit_op_tok(il, 0x28, mr_and_u32);
            il.push_back(0x0b);  // stloc.1 (old)
            il.push_back(0x07);
            emit_i32(il, 31);
            il.push_back(0x5a);
            il.push_back(0x06);
            il.push_back(0x58);
            il.push_back(0x2a);
            m_interlocked_and_u32 = add_method("InterlockedAndU32", sig_i32_i32, il, ls_u32_u32);
        }

        // 5. Interlocked.And(ref ulong, ulong)
        {
            std::vector<U8> il;
            emit_i64(il, 0xF0F0A5A512345678ULL);
            il.push_back(0x0a);  // stloc.0 (v)
            il.push_back(0x12); il.push_back(0x00);
            emit_i64(il, 0x0FF0FFFF0F0F0F0FULL);
            il.push_back(0x02);
            il.push_back(0x6e);  // conv.u8
            il.push_back(0x60);  // or
            emit_op_tok(il, 0x28, mr_and_u64);
            il.push_back(0x0b);  // stloc.1 (old)
            il.push_back(0x07);
            emit_i64(il, 31ULL);
            il.push_back(0x5a);
            il.push_back(0x06);
            il.push_back(0x58);
            il.push_back(0x25);
            emit_i32(il, 32);
            il.push_back(0x64);
            il.push_back(0x61);
            il.push_back(0x69);
            il.push_back(0x2a);
            m_interlocked_and_u64 = add_method("InterlockedAndU64", sig_i32_i32, il, ls_u64_u64);
        }

        // 6. Interlocked.Or(ref uint, uint)
        {
            std::vector<U8> il;
            emit_i32(il, 0x12000034u);
            il.push_back(0x0a);
            il.push_back(0x12); il.push_back(0x00);
            il.push_back(0x02);
            emit_op_tok(il, 0x28, mr_or_u32);
            il.push_back(0x0b);
            il.push_back(0x07);
            emit_i32(il, 31);
            il.push_back(0x5a);
            il.push_back(0x06);
            il.push_back(0x58);
            il.push_back(0x2a);
            m_interlocked_or_u32 = add_method("InterlockedOrU32", sig_i32_i32, il, ls_u32_u32);
        }

        // 7. Interlocked.Or(ref ulong, ulong)
        {
            std::vector<U8> il;
            emit_i64(il, 0x1200003400000000ULL);
            il.push_back(0x0a);
            il.push_back(0x12); il.push_back(0x00);
            emit_i64(il, 0x00AB000080000000ULL);
            il.push_back(0x02);
            il.push_back(0x6e);
            il.push_back(0x60);
            emit_op_tok(il, 0x28, mr_or_u64);
            il.push_back(0x0b);
            il.push_back(0x07);
            emit_i64(il, 31ULL);
            il.push_back(0x5a);
            il.push_back(0x06);
            il.push_back(0x58);
            il.push_back(0x25);
            emit_i32(il, 32);
            il.push_back(0x64);
            il.push_back(0x61);
            il.push_back(0x69);
            il.push_back(0x2a);
            m_interlocked_or_u64 = add_method("InterlockedOrU64", sig_i32_i32, il, ls_u64_u64);
        }

        // 8. Interlocked.Read(ref Unsafe.NullRef<long>()) caught as NullReferenceException -> returns 77
        {
            std::vector<U8> il;
            const U32 try_off = 0;
            emit_op_tok(il, 0x28, ms_null_i64);
            emit_op_tok(il, 0x28, mr_read_i64);
            il.push_back(0x69);  // conv.i4
            il.push_back(0x0a);  // stloc.0
            il.push_back(0xde);  // leave.s
            const std::size_t leave1_pos = il.size();
            il.push_back(0);
            const U32 hdl_off = static_cast<U32>(il.size());
            il.push_back(0x26);  // pop exception
            emit_i32(il, 77);
            il.push_back(0x0a);  // stloc.0
            il.push_back(0xde);  // leave.s 0
            il.push_back(0);
            const U32 after_off = static_cast<U32>(il.size());
            il[leave1_pos] = static_cast<U8>(after_off - (leave1_pos + 1));
            il.push_back(0x06);  // ldloc.0
            il.push_back(0x2a);  // ret
            const EhClause eh{try_off, hdl_off - try_off, hdl_off, after_off - hdl_off, tok_tref_nre};
            m_interlocked_read_null_catch = add_method("InterlockedReadNullCatch", sig_i32_i32, il, ls_i32, &eh);
        }

        // Helper: emit new Guid(a, b, c, d, e, f, g, h, i, j, k)
        auto emit_new_guid = [&](std::vector<U8>& il, U32 a, U32 b, U32 c,
                                 U32 d, U32 e, U32 f, U32 g, U32 h, U32 ii, U32 j, U32 k,
                                 int add_arg0_to = -1) {
            const U32 vals[11] = {a, b, c, d, e, f, g, h, ii, j, k};
            for (int idx = 0; idx < 11; ++idx) {
                emit_i32(il, vals[idx]);
                if (idx == add_arg0_to) {
                    il.push_back(0x02);  // ldarg.0
                    il.push_back(0x58);  // add
                }
            }
            emit_op_tok(il, 0x73, mr_guid_ctor);
        };

        // 9. Guid op_Equality & op_Inequality: arg0 selects diff field (-1=equal, 0=_a, 1=_b, 2=_c, 3=_d, 10=_k)
        //    Returns (eq ? 1 : 0) | ((neq ? 1 : 0) << 1)
        {
            std::vector<U8> il;
            // Construct g1 in loc.0 with _a = 0x11223344 + (arg0==0?1:0), ..., _k = 8 + (arg0==10?1:0)
            // Simpler: g1 = new Guid(1 + x, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 + (x >> 8)), g2 = new Guid(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)
            emit_i32(il, 1); il.push_back(0x02); il.push_back(0x20); append_u32(il, 0xffu); il.push_back(0x5f); il.push_back(0x58);
            emit_i32(il, 2); emit_i32(il, 3); emit_i32(il, 4); emit_i32(il, 5);
            emit_i32(il, 6); emit_i32(il, 7); emit_i32(il, 8); emit_i32(il, 9); emit_i32(il, 10);
            emit_i32(il, 11); il.push_back(0x02); emit_i32(il, 8); il.push_back(0x64); il.push_back(0x58);
            emit_op_tok(il, 0x73, mr_guid_ctor);
            il.push_back(0x0a);  // stloc.0
            emit_new_guid(il, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11);
            il.push_back(0x0b);  // stloc.1
            il.push_back(0x06); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_guid_op_eq);
            il.push_back(0x06); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_guid_op_neq);
            il.push_back(0x17); il.push_back(0x62); il.push_back(0x60);
            il.push_back(0x2a);
            m_guid_eq_neq = add_method("GuidEqNeq", sig_i32_i32, il, ls_two_guids);
        }

        // 10. Guid.Equals(Guid)
        {
            std::vector<U8> il;
            emit_new_guid(il, 0x11223344, 0x5566, 0x7788, 1, 2, 3, 4, 5, 6, 7, 8, 10);
            il.push_back(0x0a);
            emit_new_guid(il, 0x11223344, 0x5566, 0x7788, 1, 2, 3, 4, 5, 6, 7, 8);
            il.push_back(0x0b);
            il.push_back(0x12); il.push_back(0x00);
            il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_guid_equals_guid);
            il.push_back(0x2a);
            m_guid_equals_guid = add_method("GuidEqualsGuid", sig_i32_i32, il, ls_two_guids);
        }

        // 11. Guid.Equals(object): arg0==0 -> equal boxed Guid; arg0==1 -> different boxed Guid; arg0==2 -> null; arg0==3 -> boxed int
        {
            std::vector<U8> il;
            emit_new_guid(il, 10, 20, 30, 1, 2, 3, 4, 5, 6, 7, 8);
            il.push_back(0x0a);  // loc.0 = g1
            emit_new_guid(il, 10, 20, 30, 1, 2, 3, 4, 5, 6, 7, 8, 0);
            il.push_back(0x0b);  // loc.1 = g2 (a = 10 + arg0)
            il.push_back(0x12); il.push_back(0x00);  // ldloca.s 0
            il.push_back(0x02);
            emit_i32(il, 2);
            il.push_back(0x33);  // bne.un.s not_null
            il.push_back(3);
            il.push_back(0x14);  // ldnull
            il.push_back(0x2b);  // br.s do_call
            const std::size_t br1 = il.size();
            il.push_back(0);
            il.push_back(0x07);  // ldloc.1
            emit_op_tok(il, 0x8c, tok_tref_guid);  // box Guid
            const U32 call_off = static_cast<U32>(il.size());
            il[br1] = static_cast<U8>(call_off - (br1 + 1));
            emit_op_tok(il, 0x28, mr_guid_equals_obj);
            il.push_back(0x2a);
            m_guid_equals_obj = add_method("GuidEqualsObj", sig_i32_i32, il, ls_two_guids);
        }

        // Helper: allocate int[]{10, 20, 30, 40} into loc.0
        auto emit_arr4_i32 = [&](std::vector<U8>& il) {
            il.push_back(0x1a);
            emit_op_tok(il, 0x8d, tok_ts_i32);
            for (U32 i = 0; i < 4; ++i) {
                il.push_back(0x25);
                il.push_back(static_cast<U8>(0x16 + i));
                emit_i32(il, (i + 1u) * 10u);
                il.push_back(0x9e);
            }
            il.push_back(0x0a);
        };

        // 12. S01101: Unsafe.ByteOffset<int>(ref a[0], ref a[x]) -> int
        {
            std::vector<U8> il;
            emit_arr4_i32(il);
            il.push_back(0x06); il.push_back(0x16); emit_op_tok(il, 0x8f, tok_ts_i32);
            il.push_back(0x06); il.push_back(0x02); emit_op_tok(il, 0x8f, tok_ts_i32);
            emit_op_tok(il, 0x28, ms_bo_i32);
            il.push_back(0x69);
            il.push_back(0x2a);
            m_byte_offset_lo = add_method("ByteOffsetLo", sig_i32_i32, il, ls_arr_i32);
        }

        // 13. S01102: (int)((ulong)Unsafe.ByteOffset<int>(ref a[2], ref a[x]) >> 32)
        {
            std::vector<U8> il;
            emit_arr4_i32(il);
            il.push_back(0x06); il.push_back(0x18); emit_op_tok(il, 0x8f, tok_ts_i32);
            il.push_back(0x06); il.push_back(0x02); emit_op_tok(il, 0x8f, tok_ts_i32);
            emit_op_tok(il, 0x28, ms_bo_i32);
            il.push_back(0x6a);  // conv.i8
            emit_i32(il, 32);
            il.push_back(0x64);  // shr.un
            il.push_back(0x69);  // conv.i4
            il.push_back(0x2a);
            m_byte_offset_hi = add_method("ByteOffsetHi", sig_i32_i32, il, ls_arr_i32);
        }

        // 14. Reverse ByteOffset: Unsafe.ByteOffset<int>(ref a[3], ref a[x]) -> int
        {
            std::vector<U8> il;
            emit_arr4_i32(il);
            il.push_back(0x06); il.push_back(0x19); emit_op_tok(il, 0x8f, tok_ts_i32);
            il.push_back(0x06); il.push_back(0x02); emit_op_tok(il, 0x8f, tok_ts_i32);
            emit_op_tok(il, 0x28, ms_bo_i32);
            il.push_back(0x69);
            il.push_back(0x2a);
            m_byte_offset_rev = add_method("ByteOffsetRev", sig_i32_i32, il, ls_arr_i32);
        }

        // 15. ByteOffset on string[] (reference elements under GC stress)
        {
            std::vector<U8> il;
            il.push_back(0x1a);
            emit_op_tok(il, 0x8d, tok_ts_str);
            il.push_back(0x0a);
            il.push_back(0x06); il.push_back(0x16); emit_op_tok(il, 0x8f, tok_ts_str);
            il.push_back(0x06); il.push_back(0x02); emit_op_tok(il, 0x8f, tok_ts_str);
            emit_op_tok(il, 0x28, ms_bo_str);
            il.push_back(0x69);
            il.push_back(0x2a);
            m_byte_offset_str = add_method("ByteOffsetStr", sig_i32_i32, il, ls_arr_str);
        }

        // 16. S01025: MemoryMarshal.GetReference<int>(new ReadOnlySpan<int>(new int[] { 10 + x, 20, 30, 40 }))
        {
            std::vector<U8> il;
            il.push_back(0x1a);
            emit_op_tok(il, 0x8d, tok_ts_i32);
            il.push_back(0x25); il.push_back(0x16); emit_i32(il, 10); il.push_back(0x02); il.push_back(0x58); il.push_back(0x9e);
            il.push_back(0x25); il.push_back(0x17); emit_i32(il, 20); il.push_back(0x9e);
            emit_op_tok(il, 0x73, mr_ros_i32_ctor);
            emit_op_tok(il, 0x28, ms_mm_get_ref_i32);
            il.push_back(0x4a);  // ldind.i4
            il.push_back(0x2a);
            m_mm_get_ref_i32 = add_method("MmGetRefI32", sig_i32_i32, il);
        }

        // 17. MemoryMarshal.GetReference<int>(default(ReadOnlySpan<int>)) -> catches NullReferenceException -> 88
        {
            std::vector<U8> il;
            il.push_back(0x12); il.push_back(0x00);
            // Emit FE 15 <TypeSpec>
            il.push_back(0xfe); il.push_back(0x15); append_u32(il, 0x1b000000u | ts_ros_i32);
            const U32 try_off = static_cast<U32>(il.size());
            il.push_back(0x06);  // ldloc.0 (default ROS<int>)
            emit_op_tok(il, 0x28, ms_mm_get_ref_i32);
            il.push_back(0x4a);  // ldind.i4 -> NullReferenceException
            il.push_back(0x0b);  // stloc.1
            il.push_back(0xde);
            const std::size_t leave1 = il.size();
            il.push_back(0);
            const U32 hdl_off = static_cast<U32>(il.size());
            il.push_back(0x26);
            emit_i32(il, 88);
            il.push_back(0x0b);
            il.push_back(0xde); il.push_back(0);
            const U32 after_off = static_cast<U32>(il.size());
            il[leave1] = static_cast<U8>(after_off - (leave1 + 1));
            il.push_back(0x07);
            il.push_back(0x2a);
            const EhClause eh{try_off, hdl_off - try_off, hdl_off, after_off - hdl_off, tok_tref_nre};
            m_mm_get_ref_empty_catch = add_method("MmGetRefEmptyCatch", sig_i32_i32, il, ls_ros_i32_i32, &eh);
        }

        // 18. S01180: Ascii.IsValid(new ReadOnlySpan<byte>(b)) where b has length (arg0 & 0xff) and b[len-1] = (arg0 >> 8)
        {
            std::vector<U8> il;
            // len = arg0 & 0xff; arr = new byte[len]; fill with 'A'; if (len > 0) arr[len-1] = (byte)(arg0 >> 8)
            il.push_back(0x02); emit_i32(il, 0xff); il.push_back(0x5f);  // len
            emit_op_tok(il, 0x8d, tok_ts_u8);
            il.push_back(0x0a);  // loc.0 = arr
            // Fill elements via simple loop? Simpler: fixed 20-byte array if arg0==100, else 3-byte array {65, 66+arg0, 32}
            // Even better: if arg0 < 0 -> empty; else if arg0 < 256 -> 3B {65, (byte)arg0, 32}; else -> 20B all 'A' with last = (byte)(arg0 >> 8)
            il.clear();
            // Mode: arg0 == -1 => empty; arg0 in [0..255] => 3 bytes {65, (byte)arg0, 32};
            //       arg0 >= 256 => 20 bytes all 65 with b[19] = (byte)(arg0 - 256)
            il.push_back(0x02); il.push_back(0x16);
            il.push_back(0x32);  // blt.s empty_branch
            const std::size_t b_empty = il.size(); il.push_back(0);
            il.push_back(0x02); emit_i32(il, 256);
            il.push_back(0x2f);  // bge.s long_branch
            const std::size_t b_long = il.size(); il.push_back(0);
            // 3-byte branch (S01180 exact shape)
            il.push_back(0x19);  // ldc.i4.3
            emit_op_tok(il, 0x8d, tok_ts_u8);
            il.push_back(0x25); il.push_back(0x16); emit_i32(il, 65); il.push_back(0x9c);
            il.push_back(0x25); il.push_back(0x17); il.push_back(0x02); il.push_back(0xd2); il.push_back(0x9c);
            il.push_back(0x25); il.push_back(0x18); emit_i32(il, 32); il.push_back(0x9c);
            il.push_back(0x38);  // br off_call
            const std::size_t b_call1 = il.size(); append_u32(il, 0);
            // empty branch
            const U32 off_empty = static_cast<U32>(il.size());
            il[b_empty] = static_cast<U8>(off_empty - (b_empty + 1));
            il.push_back(0x16);  // ldc.i4.0
            emit_op_tok(il, 0x8d, tok_ts_u8);
            il.push_back(0x38);  // br off_call
            const std::size_t b_call2 = il.size(); append_u32(il, 0);
            // 20-byte branch (exercises 4B/8B/16B loops inside IsValidCore<byte>)
            const U32 off_long = static_cast<U32>(il.size());
            il[b_long] = static_cast<U8>(off_long - (b_long + 1));
            emit_i32(il, 20);
            emit_op_tok(il, 0x8d, tok_ts_u8);
            for (U32 i = 0; i < 19; ++i) {
                il.push_back(0x25); emit_i32(il, i); emit_i32(il, 65); il.push_back(0x9c);
            }
            il.push_back(0x25); emit_i32(il, 19); il.push_back(0x02); emit_i32(il, 256); il.push_back(0x59); il.push_back(0xd2); il.push_back(0x9c);
            const U32 off_call = static_cast<U32>(il.size());
            const auto patch_br32 = [&](std::size_t pos) {
                const U32 rel = off_call - static_cast<U32>(pos + 4);
                il[pos + 0] = static_cast<U8>(rel & 0xffu);
                il[pos + 1] = static_cast<U8>((rel >> 8) & 0xffu);
                il[pos + 2] = static_cast<U8>((rel >> 16) & 0xffu);
                il[pos + 3] = static_cast<U8>((rel >> 24) & 0xffu);
            };
            patch_br32(b_call1);
            patch_br32(b_call2);
            emit_op_tok(il, 0x73, mr_ros_u8_ctor);
            emit_op_tok(il, 0x28, mr_ascii_u8);
            il.push_back(0x2a);
            m_ascii_valid_bytes = add_method("AsciiValidBytes", sig_i32_i32, il, ls_arr_u8);
        }

        // 19. Ascii.IsValid(ReadOnlySpan<char>): arg0==0 -> "Hello1234567890" (true), arg0!=0 -> "Hello\u0080World" (false)
        {
            std::vector<U8> il;
            il.push_back(0x02);
            il.push_back(0x2d);  // brtrue.s non_ascii
            il.push_back(7);
            emit_op_tok(il, 0x72, us_ascii);
            il.push_back(0x2b);
            il.push_back(5);
            emit_op_tok(il, 0x72, us_non_ascii);
            emit_op_tok(il, 0x28, mr_me_asspan_str);
            emit_op_tok(il, 0x28, mr_ascii_ch);
            il.push_back(0x2a);
            m_ascii_valid_chars = add_method("AsciiValidChars", sig_i32_i32, il);
        }

        // 20. S00081: (int)MemoryMarshal.GetArrayDataReference((Array)new int[] { 10 + x, 20, 30, 40 })
        {
            std::vector<U8> il;
            il.push_back(0x1a);
            emit_op_tok(il, 0x8d, tok_ts_i32);
            il.push_back(0x25); il.push_back(0x16); emit_i32(il, 10); il.push_back(0x02); il.push_back(0x58); il.push_back(0x9e);
            il.push_back(0x25); il.push_back(0x17); emit_i32(il, 20); il.push_back(0x9e);
            emit_op_tok(il, 0x28, mr_mm_arr_ref);
            il.push_back(0x47);  // ldind.u1
            il.push_back(0x2a);
            m_mm_arr_data_i32 = add_method("MmArrDataI32", sig_i32_i32, il);
        }

        // 21. MemoryMarshal.GetArrayDataReference((Array)null) -> catches NullReferenceException -> 99
        {
            std::vector<U8> il;
            const U32 try_off = 0;
            il.push_back(0x14);  // ldnull
            emit_op_tok(il, 0x28, mr_mm_arr_ref);
            il.push_back(0x47);  // ldind.u1
            il.push_back(0x0a);
            il.push_back(0xde);
            const std::size_t leave1 = il.size(); il.push_back(0);
            const U32 hdl_off = static_cast<U32>(il.size());
            il.push_back(0x26);
            emit_i32(il, 99);
            il.push_back(0x0a);
            il.push_back(0xde); il.push_back(0);
            const U32 after_off = static_cast<U32>(il.size());
            il[leave1] = static_cast<U8>(after_off - (leave1 + 1));
            il.push_back(0x06);
            il.push_back(0x2a);
            const EhClause eh{try_off, hdl_off - try_off, hdl_off, after_off - hdl_off, tok_tref_nre};
            m_mm_arr_data_null_catch = add_method("MmArrDataNullCatch", sig_i32_i32, il, ls_i32, &eh);
        }

        // ---- Negative controls ----
        // B7: direct user Unsafe::{AsRef, As, ReadUnaligned, WriteUnaligned, AddByteOffset}
        {
            std::vector<U8> il{0x0f, 0x00};
            emit_op_tok(il, 0x28, ms_asref_i32);
            il.push_back(0x4a); il.push_back(0x2a);
            m_neg_b7_asref = add_method("NegB7AsRef", sig_i32_i32, il);
        }
        {
            std::vector<U8> il{0x0f, 0x00};
            emit_op_tok(il, 0x28, ms_as_i32_f32);
            il.push_back(0x4e); il.push_back(0x69); il.push_back(0x2a);
            m_neg_b7_as = add_method("NegB7As", sig_i32_i32, il);
        }
        {
            std::vector<U8> il{0x12, 0x00};
            emit_op_tok(il, 0x28, ms_read_unaligned_i32);
            il.push_back(0x2a);
            m_neg_b7_read_unaligned = add_method("NegB7ReadUnaligned", sig_i32_i32, il, ls_u8);
        }
        {
            std::vector<U8> il{0x12, 0x00, 0x02};
            emit_op_tok(il, 0x28, ms_write_unaligned_i32);
            il.push_back(0x16); il.push_back(0x2a);
            m_neg_b7_write_unaligned = add_method("NegB7WriteUnaligned", sig_i32_i32, il, ls_u8);
        }
        {
            std::vector<U8> il{0x0f, 0x00, 0x17, 0xe0};
            emit_op_tok(il, 0x28, ms_add_byte_offset_i32);
            il.push_back(0x4a); il.push_back(0x2a);
            m_neg_b7_add_byte_offset = add_method("NegB7AddByteOffset", sig_i32_i32, il);
        }

        // Cross-root & null ByteOffset
        {
            std::vector<U8> il;
            il.push_back(0x18); emit_op_tok(il, 0x8d, tok_ts_i32); il.push_back(0x0a);
            il.push_back(0x18); emit_op_tok(il, 0x8d, tok_ts_i32); il.push_back(0x0b);
            il.push_back(0x06); il.push_back(0x16); emit_op_tok(il, 0x8f, tok_ts_i32);
            il.push_back(0x07); il.push_back(0x16); emit_op_tok(il, 0x8f, tok_ts_i32);
            emit_op_tok(il, 0x28, ms_bo_i32);
            il.push_back(0x69); il.push_back(0x2a);
            m_neg_bo_disjoint_heap = add_method("NegBoDisjointHeap", sig_i32_i32, il, ls_two_arr_i32);
        }
        {
            std::vector<U8> il{0x12, 0x00, 0x12, 0x01};
            emit_op_tok(il, 0x28, ms_bo_i32);
            il.push_back(0x69); il.push_back(0x2a);
            m_neg_bo_disjoint_locals = add_method("NegBoDisjointLocals", sig_i32_i32, il, ls_two_i32);
        }
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x28, ms_null_i32);
            il.push_back(0x0f); il.push_back(0x00);
            emit_op_tok(il, 0x28, ms_bo_i32);
            il.push_back(0x69); il.push_back(0x2a);
            m_neg_bo_null = add_method("NegBoNull", sig_i32_i32, il);
        }

        // MM.GetReference(ROS<int>) write / escape / zero-len array
        {
            std::vector<U8> il;
            il.push_back(0x18); emit_op_tok(il, 0x8d, tok_ts_i32);
            emit_op_tok(il, 0x73, mr_ros_i32_ctor);
            emit_op_tok(il, 0x28, ms_mm_get_ref_i32);
            il.push_back(0x02);
            il.push_back(0x54);  // stind.i4 (MUST REJECT at Stage 8!)
            il.push_back(0x16); il.push_back(0x2a);
            m_neg_mm_get_ref_write = add_method("NegMmGetRefWrite", sig_i32_i32, il);
        }
        {
            std::vector<U8> il;
            il.push_back(0x18); emit_op_tok(il, 0x8d, tok_ts_i32);
            emit_op_tok(il, 0x73, mr_ros_i32_ctor);
            emit_op_tok(il, 0x28, ms_mm_get_ref_i32);
            il.push_back(0x0a);  // stloc.0 (escape to local MUST REJECT at Stage 8!)
            il.push_back(0x06); il.push_back(0x4a); il.push_back(0x2a);
            m_neg_mm_get_ref_escape = add_method("NegMmGetRefEscape", sig_i32_i32, il, ls_ref_i32);
        }
        {
            std::vector<U8> il;
            il.push_back(0x16); emit_op_tok(il, 0x8d, tok_ts_i32);  // new int[0]
            emit_op_tok(il, 0x73, mr_ros_i32_ctor);
            emit_op_tok(il, 0x28, ms_mm_get_ref_i32);
            il.push_back(0x4a);  // OOB on 0-len array!
            il.push_back(0x2a);
            m_neg_mm_get_ref_zero_arr = add_method("NegMmGetRefZeroArr", sig_i32_i32, il);
        }

        // MM.GetArrayDataReference(Array) write / escape / object[] / string[] / PaddedStruct[] / int[0]
        {
            std::vector<U8> il;
            il.push_back(0x18); emit_op_tok(il, 0x8d, tok_ts_i32);
            emit_op_tok(il, 0x28, mr_mm_arr_ref);
            il.push_back(0x17);
            il.push_back(0x52);  // stind.i1 (MUST REJECT at Stage 8!)
            il.push_back(0x16); il.push_back(0x2a);
            m_neg_mm_arr_write = add_method("NegMmArrWrite", sig_i32_i32, il);
        }
        {
            std::vector<U8> il;
            il.push_back(0x18); emit_op_tok(il, 0x8d, tok_ts_i32);
            emit_op_tok(il, 0x28, mr_mm_arr_ref);
            il.push_back(0x0a);  // stloc.0 (escape MUST REJECT at Stage 8!)
            il.push_back(0x06); il.push_back(0x47); il.push_back(0x2a);
            m_neg_mm_arr_escape = add_method("NegMmArrEscape", sig_i32_i32, il, ls_ref_u8);
        }
        auto add_mm_arr_case = [&](const char* name, U32 elem_tok, U8 len_op) -> U32 {
            std::vector<U8> il{len_op};
            emit_op_tok(il, 0x8d, elem_tok);
            emit_op_tok(il, 0x28, mr_mm_arr_ref);
            il.push_back(0x47);
            il.push_back(0x2a);
            return add_method(name, sig_i32_i32, il);
        };
        m_neg_mm_arr_obj = add_mm_arr_case("NegMmArrObj", tok_ts_obj, 0x18);
        m_neg_mm_arr_str = add_mm_arr_case("NegMmArrStr", tok_ts_str, 0x18);
        m_neg_mm_arr_padded = add_mm_arr_case("NegMmArrPadded", tok_tdef_padded, 0x18);
        m_neg_mm_arr_zero = add_mm_arr_case("NegMmArrZero", tok_ts_i32, 0x16);

        // Harmless helper for tamper injection
        m_harmless_i32 = add_method("HarmlessI32", sig_i32_i32, {0x02, 0x2a});

        // Volatile.Read(in local_i32) & Volatile.Write(ref local_i32, arg0)
        {
            std::vector<U8> il{0x02, 0x0a, 0x12, 0x00};
            emit_op_tok(il, 0x28, mr_vol_read_i32);
            il.push_back(0x2a);
            m_volatile_read_i32 = add_method("VolatileReadI32", sig_i32_i32, il, ls_i32);
        }
        {
            std::vector<U8> il{0x12, 0x00, 0x02};
            emit_op_tok(il, 0x28, mr_vol_write_i32);
            il.push_back(0x06);
            il.push_back(0x2a);
            m_volatile_write_i32 = add_method("VolatileWriteI32", sig_i32_i32, il, ls_i32);
        }

        // DEFECT-W14-T2-5: MemoryMarshal.GetReference("".AsSpan()), "Hello..." .AsSpan(15,0), .AsSpan(1,0),
        // default(ReadOnlySpan<char>) -> NRE, and new char[0].AsSpan() -> OOB BadArgument.
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x72, us_empty);
            emit_op_tok(il, 0x28, mr_me_asspan_str);
            emit_op_tok(il, 0x28, ms_mm_get_ref_ch);
            il.push_back(0x49);  // ldind.u2
            il.push_back(0x2a);
            m_mm_get_ref_empty_str = add_method("MmGetRefEmptyStr", sig_i32_i32, il);
        }
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x72, us_ascii);
            emit_i32(il, 15);
            il.push_back(0x16);  // ldc.i4.0
            emit_op_tok(il, 0x28, mr_me_asspan_str_sl);
            emit_op_tok(il, 0x28, ms_mm_get_ref_ch);
            il.push_back(0x49);  // ldind.u2
            il.push_back(0x2a);
            m_mm_get_ref_end_str = add_method("MmGetRefEndStr", sig_i32_i32, il);
        }
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x72, us_ascii);
            il.push_back(0x17);  // ldc.i4.1
            il.push_back(0x16);  // ldc.i4.0
            emit_op_tok(il, 0x28, mr_me_asspan_str_sl);
            emit_op_tok(il, 0x28, ms_mm_get_ref_ch);
            il.push_back(0x49);  // ldind.u2
            il.push_back(0x2a);
            m_mm_get_ref_mid_zero_str = add_method("MmGetRefMidZeroStr", sig_i32_i32, il);
        }
        {
            std::vector<U8> il;
            il.push_back(0x12); il.push_back(0x00);
            il.push_back(0xfe); il.push_back(0x15); append_u32(il, 0x1b000000u | ts_ros_ch);
            const U32 try_off = static_cast<U32>(il.size());
            il.push_back(0x06);
            emit_op_tok(il, 0x28, ms_mm_get_ref_ch);
            il.push_back(0x49);  // ldind.u2 -> NRE
            il.push_back(0x0b);
            il.push_back(0xde);
            const std::size_t leave1 = il.size(); il.push_back(0);
            const U32 hdl_off = static_cast<U32>(il.size());
            il.push_back(0x26);
            emit_i32(il, 89);
            il.push_back(0x0b);
            il.push_back(0xde); il.push_back(0);
            const U32 after_off = static_cast<U32>(il.size());
            il[leave1] = static_cast<U8>(after_off - (leave1 + 1));
            il.push_back(0x07);
            il.push_back(0x2a);
            const EhClause eh{try_off, hdl_off - try_off, hdl_off, after_off - hdl_off, tok_tref_nre};
            m_mm_get_ref_empty_char_catch = add_method("MmGetRefEmptyCharCatch", sig_i32_i32, il, ls_ros_ch_i32, &eh);
        }
        {
            std::vector<U8> il;
            il.push_back(0x16); emit_op_tok(il, 0x8d, tok_ts_ch);  // new char[0]
            emit_op_tok(il, 0x73, mr_ros_ch_ctor);
            emit_op_tok(il, 0x28, ms_mm_get_ref_ch);
            il.push_back(0x49);  // OOB on 0-len char[]!
            il.push_back(0x2a);
            m_neg_mm_get_ref_zero_char_arr = add_method("NegMmGetRefZeroCharArr", sig_i32_i32, il);
        }

        // Reserve MethodDef token for ReadonlyHolder..ctor (placed right after the 3 methods below).
        const U32 tok_ro_holder_ctor = 0x06000000u | static_cast<U32>(methods.size() + 4u);

        // DEFECT-W14-T2-4: Interlocked.Read(in readonlyLong), Interlocked.Read(in readonlyULong),
        // and negative Interlocked.CompareExchange(ref readonlyLong, 1, 0) -> BadImage at Stage 8.
        {
            std::vector<U8> il;
            il.push_back(0x02); il.push_back(0x6a);  // (long)arg0
            emit_i64(il, 0x0000000100000001ULL); il.push_back(0x5a);
            emit_i64(il, 10ULL); il.push_back(0x58);
            emit_i64(il, 0ULL);
            emit_op_tok(il, 0x73, tok_ro_holder_ctor);
            emit_op_tok(il, 0x7c, tok_fdef_ro_i64);  // ldflda readonly long
            emit_op_tok(il, 0x28, mr_read_i64);
            il.push_back(0x25); emit_i32(il, 32); il.push_back(0x64); il.push_back(0x61); il.push_back(0x69);
            il.push_back(0x2a);
            m_interlocked_read_ro_i64 = add_method("InterlockedReadRoI64", sig_i32_i32, il);
        }
        {
            std::vector<U8> il;
            emit_i64(il, 0ULL);
            emit_i64(il, 0xFEDCBA9800000000ULL);
            il.push_back(0x02); il.push_back(0x6e); il.push_back(0x60);
            emit_op_tok(il, 0x73, tok_ro_holder_ctor);
            emit_op_tok(il, 0x7c, tok_fdef_ro_u64);  // ldflda readonly ulong
            emit_op_tok(il, 0x28, mr_read_u64);
            il.push_back(0x25); emit_i32(il, 32); il.push_back(0x64); il.push_back(0x61); il.push_back(0x69);
            il.push_back(0x2a);
            m_interlocked_read_ro_u64 = add_method("InterlockedReadRoU64", sig_i32_i32, il);
        }
        {
            std::vector<U8> il;
            emit_i64(il, 10ULL);
            emit_i64(il, 0ULL);
            emit_op_tok(il, 0x73, tok_ro_holder_ctor);
            emit_op_tok(il, 0x7c, tok_fdef_ro_i64);  // ldflda readonly long -> writable ref CAS MUST REJECT!
            emit_i64(il, 1ULL);
            emit_i64(il, 10ULL);
            emit_op_tok(il, 0x28, mr_cas_i64);
            il.push_back(0x69); il.push_back(0x2a);
            m_neg_cas_ro_i64 = add_method("NegCasRoI64", sig_i32_i32, il);
        }

        // ReadonlyHolder..ctor(long, ulong) (first method of TypeDef 4)
        const U16 ro_holder_mlist = static_cast<U16>(methods.size() + 1u);
        {
            const U16 sig_ro_ctor = add_blob_il({0x20, 0x02, 0x01, 0x0a, 0x0b});
            std::vector<U8> il;
            il.push_back(0x02); emit_op_tok(il, 0x28, mr_obj_ctor);
            il.push_back(0x02); il.push_back(0x03); emit_op_tok(il, 0x7d, tok_fdef_ro_i64);
            il.push_back(0x02); il.push_back(0x04); emit_op_tok(il, 0x7d, tok_fdef_ro_u64);
            il.push_back(0x2a);
            m_ro_holder_ctor = add_method(".ctor", sig_ro_ctor, il, 0, nullptr, 0x1886u);
            check(m_ro_holder_ctor == tok_ro_holder_ctor, "ReadonlyHolder .ctor token mismatch");
        }

        // Fields on PaddedStruct (TypeDef 3, SequentialLayout): byte A, int B
        // Fields on ReadonlyHolder (TypeDef 4): readonly long ReadOnlyI64, readonly ulong ReadOnlyU64
        const U16 s_fa = add_str("A");
        const U16 s_fb = add_str("B");
        const U16 s_fro_i64 = add_str("ReadOnlyI64");
        const U16 s_fro_u64 = add_str("ReadOnlyU64");
        const U16 b_fu8 = add_blob_il({0x06, 0x05});
        const U16 b_fi32 = add_blob_il({0x06, 0x08});
        const U16 b_fi64 = add_blob_il({0x06, 0x0a});
        const U16 b_fu64 = add_blob_il({0x06, 0x0b});

        struct TypeDefRow { U32 flags; U16 name; U16 ns; U16 extends; U16 flist; U16 mlist; };
        const std::vector<TypeDefRow> types{
            {0x00000000u, add_str("<Module>"), 0, 0, 1, 1},
            {0x00100181u, s_cases, s_ns, static_cast<U16>(tdor_tref(rid_obj)), 1, 1},
            {0x00100109u, s_padded, s_ns, static_cast<U16>(tdor_tref(rid_valtype)), 1, ro_holder_mlist},
            {0x00100001u, s_ro_holder, s_ns, static_cast<U16>(tdor_tref(rid_obj)), 3, ro_holder_mlist},
        };

        // Metadata Root
        std::vector<U8> md;
        auto app = [&](U32 v, U32 w = 4) {
            for (U32 i = 0; i < w; ++i) md.push_back(static_cast<U8>(v >> (8 * i)));
        };
        auto app64 = [&](U64 v) { app(static_cast<U32>(v)); app(static_cast<U32>(v >> 32)); };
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
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 17) | (U64{1} << 27) |
                                   (U64{1} << 32) | (U64{1} << 35) | (U64{1} << 43);
        app64(valid_mask);
        app64(0);
        app(1);
        app(static_cast<U32>(type_refs.size()));
        app(static_cast<U32>(types.size()));
        app(4);  // Field table (2 fields on PaddedStruct + 2 readonly fields on ReadonlyHolder)
        app(static_cast<U32>(methods.size()));
        app(static_cast<U32>(member_refs.size()));
        app(static_cast<U32>(standalone_sigs.size()));
        app(static_cast<U32>(type_specs.size()));
        app(1);
        app(1);
        app(static_cast<U32>(method_specs.size()));

        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        for (const auto& tr : type_refs) {
            app(tr.scope, 2); app(tr.name, 2); app(tr.ns, 2);
        }
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.flist, 2); app(t.mlist, 2);
        }
        // Field table (0x04): PaddedStruct.{A,B}, ReadonlyHolder.{ReadOnlyI64,ReadOnlyU64}
        app(0x0006u, 2); app(s_fa, 2); app(b_fu8, 2);
        app(0x0006u, 2); app(s_fb, 2); app(b_fi32, 2);
        app(0x0026u, 2); app(s_fro_i64, 2); app(b_fi64, 2);
        app(0x0026u, 2); app(s_fro_u64, 2); app(b_fu64, 2);
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        for (const auto& r : member_refs) {
            app(r.parent, 2); app(r.name, 2); app(r.sig, 2);
        }
        for (const auto sig : standalone_sigs) app(sig, 2);
        for (const auto sig : type_specs) app(sig, 2);
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        app(core_maj, 2); app(core_min, 2); app(core_bld, 2); app(core_rev, 2);
        app(core_flags, 4); app(b_core_pk, 2); app(s_core, 2); app(0, 2); app(0, 2);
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
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x90 + i));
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

// ============================================================================
// Part 3: Full E2E + Differential Oracle Parity + GC Stress + AOT + Tamper
// ============================================================================
void verify_e2e_and_tamper(const loader::FrameworkInput& core_fw) {
    SyntheticAssembly synth(core_fw.image());
    metadata::CliImage user_img(view(synth.pe), metadata::PeMode::Ordinary);
    types::BindingScope scope({&user_img, &core_fw.image()}, {&core_fw});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    auto run_both = [&](U32 tok, std::int32_t arg, std::int32_t expected, const char* label,
                        bool test_aot = true) {
        const auto mid = table.entry({0, tok});
        const auto normal = run_i32(table, layouts, mid, arg, false, test_aot);
        if (normal != expected) {
            throw std::runtime_error(std::string(label) + ": expected " + std::to_string(expected) +
                                     " got " + std::to_string(normal));
        }
        const auto stress = run_i32(table, layouts, mid, arg, true, false);
        if (stress != expected) {
            throw std::runtime_error(std::string(label) + " (GC stress): expected " +
                                     std::to_string(expected) + " got " + std::to_string(stress));
        }
    };

    // --- A2 Positive Parity ---
    run_both(synth.m_volatile_barriers, 35, 42, "Volatile.Read/WriteBarrier");
    run_both(synth.m_volatile_read_i32, 0x12340007, 0x12340007, "Volatile.Read(in int)");
    run_both(synth.m_volatile_write_i32, 0x12345607, 0x12345607, "Volatile.Write(ref int, int)");
    for (std::int32_t x : {0, 1, -1, 123456, -987654}) {
        const U64 v = static_cast<U64>(static_cast<std::int64_t>(x) * 0x0000000100000001LL + 10LL);
        const auto exp_i64 = static_cast<std::int32_t>(static_cast<U32>(v ^ (v >> 32)));
        run_both(synth.m_interlocked_read_i64, x, exp_i64, "Interlocked.Read(long)");
        run_both(synth.m_interlocked_read_ro_i64, x, exp_i64, "DEFECT-W14-T2-4 Interlocked.Read(in readonlyLong)");
    }
    for (std::int32_t x : {0, 42, 0x12345678, -1}) {
        const U64 v = 0xFEDCBA9800000000ULL | static_cast<U64>(static_cast<U32>(x));
        const auto exp_u64 = static_cast<std::int32_t>(static_cast<U32>(v ^ (v >> 32)));
        run_both(synth.m_interlocked_read_u64, x, exp_u64, "Interlocked.Read(ulong)");
        run_both(synth.m_interlocked_read_ro_u64, x, exp_u64, "DEFECT-W14-T2-4 Interlocked.Read(in readonlyULong)");
    }
    rejects_any([&] { (void)prepare::plan_managed(table, table.entry({0, synth.m_neg_cas_ro_i64})); },
                "Interlocked.CompareExchange(ref readonlyLong) must stay rejected at Stage 8",
                Error::BadImage);
    {
        const U32 mask = 0x0FF0FFFFu;
        const U32 old_v = 0xF0F0A5A5u;
        const U32 new_v = old_v & mask;
        run_both(synth.m_interlocked_and_u32, static_cast<std::int32_t>(mask),
                 static_cast<std::int32_t>(old_v * 31u + new_v), "Interlocked.And(uint)");
    }
    {
        const U64 old_v = 0xF0F0A5A512345678ULL;
        const U64 mask = 0x0FF0FFFF0F0F0F0FULL | 0x33u;
        const U64 new_v = old_v & mask;
        const U64 comb = old_v * 31ULL + new_v;
        run_both(synth.m_interlocked_and_u64, 0x33,
                 static_cast<std::int32_t>(static_cast<U32>(comb ^ (comb >> 32))),
                 "Interlocked.And(ulong)");
    }
    {
        const U32 mask = 0x00AB0001u;
        const U32 old_v = 0x12000034u;
        const U32 new_v = old_v | mask;
        run_both(synth.m_interlocked_or_u32, static_cast<std::int32_t>(mask),
                 static_cast<std::int32_t>(old_v * 31u + new_v), "Interlocked.Or(uint)");
    }
    {
        const U64 old_v = 0x1200003400000000ULL;
        const U64 mask = 0x00AB000080000000ULL | 0x01u;
        const U64 new_v = old_v | mask;
        const U64 comb = old_v * 31ULL + new_v;
        run_both(synth.m_interlocked_or_u64, 0x01,
                 static_cast<std::int32_t>(static_cast<U32>(comb ^ (comb >> 32))),
                 "Interlocked.Or(ulong)");
    }
    // Interlocked.Read(in Unsafe.NullRef<long>()) is rejected fail-closed by null_borrows
    // (matching Interlocked.CompareExchange(ref Unsafe.NullRef<long>(), ...));
    // runtime null-address and staged_zero_window -> NullReference are verified directly in Part 1.
    rejects_any([&] { (void)run_i32(table, layouts, table.entry({0, synth.m_interlocked_read_null_catch}), 0); },
                "Interlocked.Read(NullRef) rejected fail-closed by null_borrows", Error::Unsupported);

    // --- A5 Positive Parity ---
    run_both(synth.m_guid_eq_neq, 0, 1, "Guid eq=true neq=false");
    run_both(synth.m_guid_eq_neq, 1, 2, "Guid diff _a eq=false neq=true");
    run_both(synth.m_guid_eq_neq, 256, 2, "Guid diff _k eq=false neq=true");
    run_both(synth.m_guid_equals_guid, 0, 1, "Guid.Equals(Guid) true");
    run_both(synth.m_guid_equals_guid, 1, 0, "Guid.Equals(Guid) false");
    run_both(synth.m_guid_equals_obj, 0, 1, "Guid.Equals(object) equal");
    run_both(synth.m_guid_equals_obj, 1, 0, "Guid.Equals(object) unequal");
    run_both(synth.m_guid_equals_obj, 2, 0, "Guid.Equals(null) false");

    run_both(synth.m_byte_offset_lo, 0, 0, "ByteOffset 0->0");
    run_both(synth.m_byte_offset_lo, 1, 4, "ByteOffset 0->1");
    run_both(synth.m_byte_offset_lo, 3, 12, "ByteOffset 0->3");
    run_both(synth.m_byte_offset_hi, 3, 0, "ByteOffset hi forward");
    run_both(synth.m_byte_offset_hi, 0, -1, "ByteOffset hi backward");
    run_both(synth.m_byte_offset_rev, 0, -12, "ByteOffset 3->0");
    run_both(synth.m_byte_offset_str, 2, static_cast<std::int32_t>(2 * sizeof(std::uintptr_t)),
             "ByteOffset string[] GC stress");

    run_both(synth.m_mm_get_ref_i32, 0, 10, "MM.GetReference(ROS<int>)");
    run_both(synth.m_mm_get_ref_i32, 5, 15, "MM.GetReference(ROS<int>) +5");
    run_both(synth.m_mm_get_ref_empty_catch, 0, 88, "MM.GetReference(ROS.Empty) catches NRE");
    run_both(synth.m_mm_get_ref_empty_str, 0, 0, "DEFECT-W14-T2-5 MM.GetReference(\"\".AsSpan()) == '\\0'");
    run_both(synth.m_mm_get_ref_end_str, 0, 0, "DEFECT-W14-T2-5 MM.GetReference(str.AsSpan(len, 0)) == '\\0'");
    run_both(synth.m_mm_get_ref_mid_zero_str, 0, 'e', "DEFECT-W14-T2-5 MM.GetReference(str.AsSpan(1, 0)) == 'e'");
    run_both(synth.m_mm_get_ref_empty_char_catch, 0, 89, "MM.GetReference(default(ROS<char>)) catches NRE");

    run_both(synth.m_ascii_valid_bytes, -1, 1, "Ascii.IsValid(empty byte ROS)");
    run_both(synth.m_ascii_valid_bytes, 66, 1, "Ascii.IsValid(3B ascii)");
    run_both(synth.m_ascii_valid_bytes, 0x80, 0, "Ascii.IsValid(3B non-ascii)");
    run_both(synth.m_ascii_valid_bytes, 256 + 65, 1, "Ascii.IsValid(20B ascii)");
    run_both(synth.m_ascii_valid_bytes, 256 + 0x80, 0, "Ascii.IsValid(20B non-ascii tail)");
    run_both(synth.m_ascii_valid_chars, 0, 1, "Ascii.IsValid(char ROS ascii)");
    run_both(synth.m_ascii_valid_chars, 1, 0, "Ascii.IsValid(char ROS non-ascii)");

    run_both(synth.m_mm_arr_data_i32, 0, 10, "MM.GetArrayDataReference(int[])");
    run_both(synth.m_mm_arr_data_i32, 5, 15, "MM.GetArrayDataReference(int[]) +5");
    run_both(synth.m_mm_arr_data_null_catch, 0, 99, "MM.GetArrayDataReference(null) catches NRE");

    // --- Negative Controls ---
    // B7 user Unsafe refusal at Stage 8
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({0, synth.m_neg_b7_asref})); },
                   "B7 direct user Unsafe.AsRef must refuse at Stage 8");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({0, synth.m_neg_b7_as})); },
                   "B7 direct user Unsafe.As must refuse at Stage 8");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({0, synth.m_neg_b7_read_unaligned})); },
                   "B7 direct user Unsafe.ReadUnaligned must refuse at Stage 8");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({0, synth.m_neg_b7_write_unaligned})); },
                   "B7 direct user Unsafe.WriteUnaligned must refuse at Stage 8");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({0, synth.m_neg_b7_add_byte_offset})); },
                   "B7 direct user Unsafe.AddByteOffset<int> must refuse at Stage 8");
    // MM.GetReference / MM.GetArrayDataReference write (BadImage: Write through a controlled address)
    // and local escape (Unsupported: immediate LoadIndirect consumer required) refused at Stage 8 (0 steps)
    for (U32 tok : {synth.m_neg_mm_get_ref_write, synth.m_neg_mm_arr_write}) {
        rejects_any([&] { (void)prepare::plan_managed(table, table.entry({0, tok})); },
                    "readonly span/array ref write must refuse with BadImage at Stage 8", Error::BadImage);
    }
    for (U32 tok : {synth.m_neg_mm_get_ref_escape, synth.m_neg_mm_arr_escape}) {
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({0, tok})); },
                       "readonly span/array ref local escape must refuse at Stage 8");
    }
    // Cross-root / null ByteOffset refused at runtime
    for (U32 tok : {synth.m_neg_bo_disjoint_heap, synth.m_neg_bo_disjoint_locals, synth.m_neg_bo_null}) {
        rejects_any([&] { (void)run_i32(table, layouts, table.entry({0, tok}), 0); },
                    "disjoint/null ByteOffset must refuse");
    }
    // MM.GetArrayDataReference on ref/padded arrays refused at runtime
    for (U32 tok : {synth.m_neg_mm_arr_obj, synth.m_neg_mm_arr_str, synth.m_neg_mm_arr_padded}) {
        rejects_any([&] { (void)run_i32(table, layouts, table.entry({0, tok}), 0); },
                    "MM.GetArrayDataReference on reference or padded array must refuse");
    }
    // Zero-length arrays OOB refused at runtime (BadArgument)
    for (U32 tok : {synth.m_neg_mm_get_ref_zero_arr, synth.m_neg_mm_get_ref_zero_char_arr,
                    synth.m_neg_mm_arr_zero}) {
        rejects_any([&] { (void)run_i32(table, layouts, table.entry({0, tok}), 0); },
                    "zero-length array dereference must fail OOB", Error::BadArgument);
    }

    // --- Anti-Tamper Matrix across ALL 4 gates ([P2-B] + P0/P1 audit exploits) ---
    auto rejects_all_four_gates = [&](const prepare::CallPlan& bad_plan, const char* label) {
        {
            Id budget = 1u << 22;
            rejects_tamper([&] { prepare::validate_obligations(table, bad_plan, budget); },
                           label);
        }
        {
            Id budget = 1u << 22;
            rejects_tamper([&] {
                prepare::validate_obligations(table, bad_plan, budget, validate_restricted_site);
            }, label);
        }
        rejects_tamper([&] { (void)aot::describe_mixed(bad_plan, table); }, label);
        {
            vm::StaticState st;
            rejects_tamper([&] { (void)runtime::compile_calls(bad_plan, st); }, label);
        }
    };
    // 1. Guid.EqualsCore body & site tamper matrix
    {
        const auto plan = prepare::plan_managed(table, table.entry({0, synth.m_guid_eq_neq}));
        {
            auto no_table = plan;
            no_table.instances = nullptr;
            vm::StaticState st;
            rejects_tamper([&] { (void)runtime::compile_calls(no_table, st); }, "Guid !plan.instances");
        }
        bool found_guid_core = false;
        for (std::size_t mi = 0; mi < plan.methods.size(); ++mi) {
            if (!is_guid_equals_core(table, plan.methods[mi].id)) continue;
            found_guid_core = true;
            // Strip readonly_byref from local 0 (inconsistent -> frame root check)
            {
                auto bad = plan;
                bad.methods[mi].checked.locals[0].readonly_byref = false;
                vm::StaticState st;
                rejects_tamper([&] { (void)runtime::compile_calls(bad, st); }, "Guid local readonly strip");
            }
            // Consistent strip of local 0 + its roots (must STILL be caught by valid_guid_equals_body)
            {
                auto bad = plan;
                bad.methods[mi].checked.locals[0].readonly_byref = false;
                for (auto& s : bad.methods[mi].checked.sites) {
                    for (auto& r : s.roots) {
                        if (r.slot == 2u) r.value.readonly_byref = false;
                    }
                }
                vm::StaticState st;
                rejects_tamper([&] { (void)runtime::compile_calls(bad, st); }, "Guid consistent local readonly strip");
            }
            // Strip readonly_byref from GuidReadonlyView / GuidReadonlyIntView / GuidReadonlyAddInt
            for (std::size_t si = 0; si < plan.methods[mi].checked.sites.size(); ++si) {
                const auto svc = static_cast<Service>(plan.methods[mi].checked.sites[si].binding.service);
                if (!is_guid_view_service(svc)) continue;
                auto bad = plan;
                bad.methods[mi].checked.sites[si].result.readonly_byref = false;
                bad.methods[mi].checked.sites[si].binding.value.readonly_byref = false;
                vm::StaticState st;
                rejects_tamper([&] { (void)runtime::compile_calls(bad, st); }, "Guid site readonly strip");

                auto bad_off = plan;
                bad_off.methods[mi].checked.sites[si].il_offset += 1u;
                vm::StaticState st2;
                rejects_tamper([&] { (void)runtime::compile_calls(bad_off, st2); }, "Guid site il_offset tamper");

                // Out-of-vector site identity check
                ManagedSite copy = plan.methods[mi].checked.sites[si];
                check(!valid_guid_equals_site(table, plan.methods[mi].id, plan.methods[mi].definition,
                                              copy, &plan.methods[mi].checked),
                      "valid_guid_equals_site must reject out-of-vector site copy");
            }
            // [P0] DEFECT-W14-T2-2: EXPLOIT-2A-GuidDelete-Clean (delete ALL Guid* sites, return true)
            {
                auto bad = plan;
                auto& ch = bad.methods[mi].checked;
                ch.instructions = {
                    {ir::Op::ConstI32, 2u, 1u, 0u, 0u},
                    {ir::Op::Ret, 2u, 0u, 0u, 1u},
                };
                ch.sites.clear();
                ch.blocks = {{0u, 2u, 0u}};
                ch.proofs.clear();
                ch.locals.clear();
                ch.local_count = 0u;
                ch.slot_count = 3u;
                rejects_all_four_gates(bad, "EXPLOIT-2A-GuidDelete-Clean");
            }
            // [P0] DEFECT-W14-T2-2: EXPLOIT-2A-GuidSilentMutate (replace body with empty/false return)
            {
                auto bad = plan;
                auto& ch = bad.methods[mi].checked;
                ch.instructions = {
                    {ir::Op::ConstI32, 2u, 0u, 0u, 0u},
                    {ir::Op::Ret, 2u, 0u, 0u, 1u},
                };
                ch.sites.clear();
                ch.blocks = {{0u, 2u, 0u}};
                ch.proofs.clear();
                ch.locals.clear();
                ch.local_count = 0u;
                ch.slot_count = 3u;
                rejects_all_four_gates(bad, "EXPLOIT-2A-GuidSilentMutate");
            }
            // [P0] DEFECT-W14-T2-2: EXPLOIT-2B-1-GuidConstFlip (ConstI32 1 -> 0 at pc=16)
            {
                auto bad = plan;
                bad.methods[mi].checked.instructions[16].y = 0u;
                rejects_all_four_gates(bad, "EXPLOIT-2B-1-GuidConstFlip");
            }
            // [P0] DEFECT-W14-T2-2: EXPLOIT-2B-2-GuidCopySwap (src=1 -> src=0 at pc=6)
            {
                auto bad = plan;
                bad.methods[mi].checked.instructions[6].x = 0u;
                bad.methods[mi].checked.sites[5].source = 0u;
                rejects_all_four_gates(bad, "EXPLOIT-2B-2-GuidCopySwap");
            }
            // [P0] DEFECT-W14-T2-2: EXPLOIT-2B-3-GuidSkipWord3 (ConstI32 3 -> 2 at pc=34 & Ceq -> ConstI32 1)
            {
                auto bad = plan;
                bad.methods[mi].checked.instructions[34].y = 2u;
                rejects_all_four_gates(bad, "EXPLOIT-2B-3-GuidSkipWord3");
            }
            {
                auto bad = plan;
                bad.methods[mi].checked.instructions[41] = {ir::Op::ConstI32, 4u, 1u, 0u, 0x75u};
                rejects_all_four_gates(bad, "EXPLOIT-2B-3-GuidForceCeqTrue");
            }
        }
        check(found_guid_core, "expected Guid.EqualsCore in GuidEqNeq plan");
    }

    // 2. SameRootByteOffset tamper matrix
    {
        const auto plan = prepare::plan_managed(table, table.entry({0, synth.m_byte_offset_lo}));
        auto no_table = plan;
        no_table.instances = nullptr;
        vm::StaticState st;
        rejects_tamper([&] { (void)runtime::compile_calls(no_table, st); }, "ByteOffset !plan.instances");

        bool found = false;
        for (std::size_t mi = 0; mi < plan.methods.size(); ++mi) {
            for (std::size_t si = 0; si < plan.methods[mi].checked.sites.size(); ++si) {
                if (plan.methods[mi].checked.sites[si].binding.service !=
                    static_cast<Id>(Service::SameRootByteOffset)) continue;
                found = true;
                auto bad_roots = plan;
                bad_roots.methods[mi].checked.sites[si].roots.clear();
                vm::StaticState st2;
                rejects_tamper([&] { (void)runtime::compile_calls(bad_roots, st2); }, "ByteOffset empty roots");

                auto bad_sym = plan;
                bad_sym.methods[mi].checked.sites[si].binding.symbol = table.entry({0, synth.m_harmless_i32});
                vm::StaticState st3;
                rejects_tamper([&] { (void)runtime::compile_calls(bad_sym, st3); }, "ByteOffset wrong symbol");
            }
        }
        check(found, "expected SameRootByteOffset site");
    }

    // 3. ReadonlySpanGetReference & ArrayRawDataReference tamper matrix
    for (U32 tok : {synth.m_mm_get_ref_i32, synth.m_mm_arr_data_i32}) {
        const auto expected_svc = tok == synth.m_mm_get_ref_i32
            ? Service::ReadonlySpanGetReference : Service::ArrayRawDataReference;
        const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
        auto no_table = plan;
        no_table.instances = nullptr;
        vm::StaticState st;
        rejects_tamper([&] { (void)runtime::compile_calls(no_table, st); }, "Span/ArrayRef !plan.instances");

        bool found = false;
        for (std::size_t mi = 0; mi < plan.methods.size(); ++mi) {
            for (std::size_t si = 0; si < plan.methods[mi].checked.sites.size(); ++si) {
                if (plan.methods[mi].checked.sites[si].binding.service !=
                    static_cast<Id>(expected_svc)) continue;
                found = true;
                // Strip readonly_byref
                auto bad_ro = plan;
                bad_ro.methods[mi].checked.sites[si].result.readonly_byref = false;
                bad_ro.methods[mi].checked.sites[si].binding.value.readonly_byref = false;
                vm::StaticState st2;
                rejects_tamper([&] { (void)runtime::compile_calls(bad_ro, st2); }, "Span/ArrayRef readonly strip");

                // Replace immediate LoadIndirect consumer with Copy (escape attempt)
                auto bad_cons = plan;
                for (auto& s : bad_cons.methods[mi].checked.sites) {
                    if (s.op == ManagedOp::LoadIndirect) {
                        s.op = ManagedOp::Copy;
                        break;
                    }
                }
                rejects_all_four_gates(bad_cons, "Span/ArrayRef consumer tamper");

                // [P0] DEFECT-W14-T2-1: EXPLOIT-1A-FnPtrExfil / EXPLOIT-1A-ByteToI64 (type/width confusion on LoadIndirect)
                {
                    auto bad_i64 = plan;
                    const auto t_i64 = table.primitive(0x0a);
                    for (auto& s : bad_i64.methods[mi].checked.sites) {
                        if (s.op == ManagedOp::LoadIndirect) {
                            s.binding.value = {Kind::I64, t_i64};
                            s.result = {Kind::I64, t_i64};
                            break;
                        }
                    }
                    rejects_all_four_gates(bad_i64, tok == synth.m_mm_get_ref_i32
                        ? "EXPLOIT-1A-FnPtrExfil" : "EXPLOIT-1A-ByteToI64");
                }
                // [P0] DEFECT-W14-T2-1: EXPLOIT-1A-ForgeFnPtr (forged Kind::Function LoadIndirect)
                {
                    auto bad_fn = plan;
                    const auto fn_sig = table.function_pointer(table.primitive(0x08), {table.primitive(0x08)});
                    for (auto& s : bad_fn.methods[mi].checked.sites) {
                        if (s.op == ManagedOp::LoadIndirect) {
                            s.binding.value = {Kind::Function, fn_sig};
                            s.result = {Kind::Function, fn_sig};
                            break;
                        }
                    }
                    rejects_all_four_gates(bad_fn, "EXPLOIT-1A-ForgeFnPtr");
                }
                // [P0] DEFECT-W14-T2-1: Tampered LoadIndirect root / destination / unaligned prefix
                {
                    auto bad_root = plan;
                    for (auto& s : bad_root.methods[mi].checked.sites) {
                        if (s.op == ManagedOp::LoadIndirect) {
                            s.roots.clear();
                            break;
                        }
                    }
                    rejects_all_four_gates(bad_root, "DEFECT-W14-T2-1 LoadIndirect missing root");
                }
                {
                    auto bad_unalign = plan;
                    for (auto& s : bad_unalign.methods[mi].checked.sites) {
                        if (s.op == ManagedOp::LoadIndirect) {
                            s.binding.unaligned = 1u;
                            break;
                        }
                    }
                    rejects_all_four_gates(bad_unalign, "DEFECT-W14-T2-1 LoadIndirect forged unaligned");
                }
            }
        }
        check(found, "expected ReadonlySpanGetReference/ArrayRawDataReference site");
    }

    // 4. [P0] DEFECT-W14-T2-3: Volatile::Read anti-tamper (EXPLOIT-3A-1 & EXPLOIT-3A-2) across ALL 4 gates
    {
        const auto plan = prepare::plan_managed(table, table.entry({0, synth.m_volatile_read_i32}));
        bool found_vol = false;
        for (std::size_t mi = 0; mi < plan.methods.size(); ++mi) {
            if (!is_volatile_wrapper(scope, plan.methods[mi].definition)) continue;
            found_vol = true;
            // EXPLOIT-3A-1-VolatileSilentWrite: keep VolatileBorrow+VolatileView intact, mutate LoadField -> StoreField
            {
                auto bad = plan;
                bool mutated = false;
                for (auto& s : bad.methods[mi].checked.sites) {
                    if (s.op == ManagedOp::LoadField) {
                        s.op = ManagedOp::StoreField;
                        mutated = true;
                        break;
                    }
                }
                check(mutated, "expected LoadField in Volatile.Read(in int)");
                rejects_all_four_gates(bad, "EXPLOIT-3A-1-VolatileSilentWrite");
            }
            // EXPLOIT-3A-2-VolatileDeleteBorrow: delete VolatileBorrow/VolatileView entirely
            {
                auto bad = plan;
                auto& ch = bad.methods[mi].checked;
                ch.instructions = {
                    {ir::Op::ConstI32, 1u, 42u, 0u, 0u},
                    {ir::Op::Ret, 1u, 0u, 0u, 1u},
                };
                ch.sites.clear();
                ch.blocks = {{0u, 2u, 0u}};
                ch.proofs.clear();
                ch.slot_count = 2u;
                rejects_all_four_gates(bad, "EXPLOIT-3A-2-VolatileDeleteBorrow");
            }
            // [P2] NEW-HUNT-V2: tamper LoadField binding.value {I32, Int32} -> {I32, Byte}
            {
                auto bad = plan;
                bool mutated = false;
                for (auto& s : bad.methods[mi].checked.sites) {
                    if (s.op == ManagedOp::LoadField) {
                        s.binding.value = {Kind::I32, table.primitive(0x05)};
                        s.result = s.binding.value;
                        mutated = true;
                        break;
                    }
                }
                check(mutated, "expected LoadField in Volatile.Read(in int) for NEW-HUNT-V2");
                rejects_all_four_gates(bad, "NEW-HUNT-V2-VolatileReadLoadFieldTypeTrunc");
            }
        }
        check(found_vol, "expected Volatile.Read wrapper in VolatileReadI32 plan");
    }

    // 4b. [P2] Volatile::Write anti-tamper (NEW-HUNT-V1 & NEW-HUNT-V4) across ALL 4 gates
    {
        const auto plan = prepare::plan_managed(table, table.entry({0, synth.m_volatile_write_i32}));
        bool found_vol_w = false;
        for (std::size_t mi = 0; mi < plan.methods.size(); ++mi) {
            if (!is_volatile_wrapper(scope, plan.methods[mi].definition)) continue;
            found_vol_w = true;
            // NEW-HUNT-V1: mutate ldarg.1 Op::Move -> Op::ConvU1 (and ConvI2 / Move64) in Volatile.Write(ref int, int)
            for (ir::Op bad_op : {ir::Op::ConvU1, ir::Op::ConvI2, ir::Op::Move64}) {
                auto bad = plan;
                check(bad.methods[mi].checked.instructions.size() == 5u &&
                      bad.methods[mi].checked.instructions[2].op == ir::Op::Move,
                      "expected Op::Move at ins2 of Volatile.Write(ref int, int)");
                bad.methods[mi].checked.instructions[2].op = bad_op;
                rejects_all_four_gates(bad, "NEW-HUNT-V1-VolatileWriteLdargOpTrunc");
            }
            // NEW-HUNT-V4: tamper StoreField binding.value {I32, Int32} -> {I32, Byte}
            {
                auto bad = plan;
                bool mutated = false;
                for (auto& s : bad.methods[mi].checked.sites) {
                    if (s.op == ManagedOp::StoreField) {
                        s.binding.value = {Kind::I32, table.primitive(0x05)};
                        mutated = true;
                        break;
                    }
                }
                check(mutated, "expected StoreField in Volatile.Write(ref int, int) for NEW-HUNT-V4");
                rejects_all_four_gates(bad, "NEW-HUNT-V4-VolatileWriteStoreFieldTypeTamper");
            }
        }
        check(found_vol_w, "expected Volatile.Write wrapper in VolatileWriteI32 plan");
    }

    // 5. [P1] DEFECT-W14-T2-4: EXPLOIT-4A & EXPLOIT-4A-2 (deleted AtomicIntegerView & tail tamper) across ALL 4 gates
    for (U32 tok : {synth.m_interlocked_read_ro_i64, synth.m_interlocked_read_ro_u64, synth.m_interlocked_and_u32}) {
        const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
        bool found_il = false;
        for (std::size_t mi = 0; mi < plan.methods.size(); ++mi) {
            bool has_aiv = false;
            for (const auto& s : plan.methods[mi].checked.sites) {
                if (s.binding.service == static_cast<Id>(Service::AtomicIntegerView)) {
                    has_aiv = true;
                    break;
                }
            }
            if (!has_aiv) continue;
            found_il = true;
            // Delete AtomicIntegerView entirely -> must reject unconditionally via interlocked_requires_view!
            {
                auto bad = plan;
                auto& ch = bad.methods[mi].checked;
                const Id ret_slot = ch.argument_count;
                ch.instructions = {
                    {ir::Op::ConstI32, ret_slot, 0u, 0u, 0u},
                    {ir::Op::Ret, ret_slot, 0u, 0u, 1u},
                };
                ch.sites.clear();
                ch.blocks = {{0u, 2u, 0u}};
                ch.proofs.clear();
                ch.slot_count = ret_slot + 1u;
                rejects_all_four_gates(bad, tok == synth.m_interlocked_and_u32
                    ? "EXPLOIT-4A-2-InterlockedAndDeleteView" : "EXPLOIT-4A-InterlockedReadDeleteView");
            }
            // Tail tamper on Interlocked.And(ref uint, uint): inject extra ConstI32 before Ret
            if (tok == synth.m_interlocked_and_u32) {
                auto bad = plan;
                auto& ch = bad.methods[mi].checked;
                const auto ret_ins = ch.instructions.back();
                ch.instructions.back() = {ir::Op::ConstI32, ret_ins.x, 99u, 0u, ret_ins.il_offset};
                ch.instructions.push_back(ret_ins);
                ch.blocks[0].count = static_cast<Id>(ch.instructions.size());
                rejects_all_four_gates(bad, "DEFECT-W14-T2-4 Interlocked.And tail tamper");
            }
        }
        check(found_il, "expected Interlocked AtomicIntegerView wrapper");
    }

    // 6. AtomicBarrier tamper
    {
        const auto plan = prepare::plan_managed(table, table.entry({0, synth.m_volatile_barriers}));
        bool found = false;
        for (std::size_t mi = 0; mi < plan.methods.size(); ++mi) {
            for (std::size_t si = 0; si < plan.methods[mi].checked.sites.size(); ++si) {
                if (plan.methods[mi].checked.sites[si].binding.service !=
                    static_cast<Id>(Service::AtomicBarrier)) continue;
                found = true;
                auto bad = plan;
                bad.methods[mi].checked.sites[si].result = {Kind::I32, table.primitive(0x08)};
                bad.methods[mi].checked.sites[si].binding.value = {Kind::I32, table.primitive(0x08)};
                vm::StaticState st;
                rejects_tamper([&] { (void)runtime::compile_calls(bad, st); }, "AtomicBarrier non-void tamper");
            }
        }
        check(found, "expected AtomicBarrier site");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: kernel_wave14_atomic_address <System.Private.CoreLib.dll>");
        const auto core_bytes = read_file(argv[1]);
        loader::FrameworkInput core_fw(view(core_bytes), "win-x64", loader::FrameworkRole::CoreLib);
        types::BindingScope scope({&core_fw.image()}, {&core_fw});
        const auto core = scope.core_library().value();

        verify_catalog_and_units(scope, core);
        verify_e2e_and_tamper(core_fw);

        std::puts("Wave 14 A2+A5 (Interlocked/Volatile + Guid/ByteOffset/GetReference/Ascii/GetArrayDataReference) OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure err=%d tok=0x%08x il=%u: %s\n",
                     static_cast<int>(failure.code), failure.token, failure.il_offset,
                     failure.reason ? failure.reason : "");
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Error: %s\n", error.what());
        return 1;
    }
}
