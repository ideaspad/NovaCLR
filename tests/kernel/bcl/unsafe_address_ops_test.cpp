#include "aot/mixed_manifest.h"
#include "bcl/net10/managed_services.h"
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

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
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
void rejects_stage8(Action action, const char* detail, Error expected = Error::Unsupported,
                    const char* substr = nullptr) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.steps == 0 &&
            (!substr || (failure.reason && std::string_view(failure.reason).find(substr) != std::string_view::npos))) {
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
// Part 1: Catalog, Direct Runtime Unit Contracts, Overflow & Disjoint Roots
// ============================================================================
void verify_catalog_and_runtime_units(const types::BindingScope& scope, Id core) {
    const auto& image = scope.image(core);
    const auto unsafe_tok = scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe").token;

    // 1. Additive enum placement & supports_service
    check(static_cast<Id>(Service::SubtractByRefInt32) > static_cast<Id>(Service::IdentityByRef) &&
          static_cast<Id>(Service::SubtractByRefNativeInt) > static_cast<Id>(Service::SubtractByRefInt32) &&
          static_cast<Id>(Service::SubtractByRefNativeUInt) > static_cast<Id>(Service::SubtractByRefNativeInt) &&
          static_cast<Id>(Service::AddressLessThan) > static_cast<Id>(Service::SubtractByRefNativeUInt) &&
          static_cast<Id>(Service::AddressGreaterThan) > static_cast<Id>(Service::AddressLessThan),
          "new W12-3 services must be additive at end of Service enum");
    for (auto svc : {Service::SubtractByRefInt32, Service::SubtractByRefNativeInt,
                     Service::SubtractByRefNativeUInt, Service::AddressLessThan,
                     Service::AddressGreaterThan}) {
        check(supports_service(svc), "supports_service missing W12-3 entry");
    }

    // 2. Exact .NET 10.0.14 CoreLib catalog classification + negative controls
    const Id add_i32 = find_method(image, unsafe_tok, "Add", "100102101e00101e0008");
    const Id add_nint = find_method(image, unsafe_tok, "Add", "100102101e00101e0018");
    const Id add_nuint = find_method(image, unsafe_tok, "Add", "100102101e00101e0019");
    const Id sub_i32 = find_method(image, unsafe_tok, "Subtract", "100102101e00101e0008");
    const Id sub_ptr = find_method(image, unsafe_tok, "Subtract", "1001020f010f0108");
    const Id sub_nint = find_method(image, unsafe_tok, "Subtract", "100102101e00101e0018");
    const Id sub_nuint = find_method(image, unsafe_tok, "Subtract", "100102101e00101e0019");
    const Id addr_lt = find_method(image, unsafe_tok, "IsAddressLessThan", "10010202101e00101e00");
    const Id addr_gt = find_method(image, unsafe_tok, "IsAddressGreaterThan", "10010202101e00101e00");
    const Id addr_ge = find_method(image, unsafe_tok, "IsAddressGreaterThanOrEqualTo", "10010202101e00101e00");
    const Id addr_le = find_method(image, unsafe_tok, "IsAddressLessThanOrEqualTo", "10010202101e00101e00");

    check(classify_service(scope, {core, sub_i32}) == Service::SubtractByRefInt32 &&
          classify_service(scope, {core, sub_i32}, {Service::SubtractByRefInt32}) == Service::SubtractByRefInt32,
          "Unsafe.Subtract(ref T, int) classification");
    check(classify_service(scope, {core, sub_nint}) == Service::SubtractByRefNativeInt &&
          classify_service(scope, {core, sub_nint}, {Service::SubtractByRefNativeInt}) == Service::SubtractByRefNativeInt,
          "Unsafe.Subtract(ref T, nint) classification");
    check(classify_service(scope, {core, sub_nuint}) == Service::SubtractByRefNativeUInt &&
          classify_service(scope, {core, sub_nuint}, {Service::SubtractByRefNativeUInt}) == Service::SubtractByRefNativeUInt,
          "Unsafe.Subtract(ref T, nuint) classification");
    check(classify_service(scope, {core, addr_lt}) == Service::AddressLessThan &&
          classify_service(scope, {core, addr_lt}, {Service::AddressLessThan}) == Service::AddressLessThan,
          "Unsafe.IsAddressLessThan classification");
    check(classify_service(scope, {core, addr_gt}) == Service::AddressGreaterThan &&
          classify_service(scope, {core, addr_gt}, {Service::AddressGreaterThan}) == Service::AddressGreaterThan,
          "Unsafe.IsAddressGreaterThan classification");

    // Raw pointer Subtract(void*, int) and real IL *OrEqualTo remain Managed (not silently bound).
    check(classify_service(scope, {core, sub_ptr}) == Service::Managed, "Subtract(void*, int) must remain Managed");
    check(classify_service(scope, {core, addr_ge}) == Service::Managed &&
          classify_service(scope, {core, addr_le}) == Service::Managed,
          "IsAddress{Greater,Less}ThanOrEqualTo must remain real managed IL");

    // Wrong explicit grant rejected; untrusted duplicate image gets zero service grants.
    rejects_stage8([&] { (void)classify_service(scope, {core, sub_i32}, {Service::AddInt32}); },
                   "wrong grant on Subtract");
    rejects_stage8([&] { (void)classify_service(scope, {core, addr_lt}, {Service::AddressGreaterThan}); },
                   "wrong grant on IsAddressLessThan");
    const metadata::CliImage dup(image.file(), metadata::PeMode::FrameworkIL);
    const types::BindingScope untrusted({&dup});
    for (Id tok : {sub_i32, sub_nint, sub_nuint, addr_lt, addr_gt}) {
        check(classify_service(untrusted, {0, tok}) == Service::Managed,
              "untrusted CoreLib clone must not inherit Unsafe service grants");
    }

    // 3. Direct execute_service unit matrix
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack{1, 24};
    vm::ManagedValues values(stack, heap.heap());
    stack.enter({0, 0x06000001, 16, 0}, nullptr, 0);
    values.push();

    const auto unsafe_owner = table.bind_type_in(table.module_type(core), unsafe_tok);
    const auto t_bool = table.primitive(0x02);
    const auto t_u8 = table.primitive(0x05);
    const auto t_i32 = table.primitive(0x08);
    const auto t_nint = table.primitive(0x18);
    const auto t_nuint = table.primitive(0x19);
    const auto t_obj = table.primitive(0x1c);
    const auto t_rah = table.core_type("RuntimeArgumentHandle");
    const auto t_argit = table.core_type("ArgIterator");
    const auto core_ctx = table.instantiate_method(unsafe_owner, sub_i32, {t_i32});
    const auto t_span_i32 = table.construct_unary(
        table.bind_type_token(core_ctx, scope.find_type(core, "System", "Span`1").token),
        t_i32);

    const auto make_sub = [&](Id tok, types::TypeId elem, Service svc, Kind off_kind, types::TypeId off_t) {
        const auto sym = table.instantiate_method(unsafe_owner, tok, {elem});
        ManagedSite s{};
        s.op = ManagedOp::Call;
        s.count = 2;
        s.source = 0;
        s.destination = 0;
        s.result = {Kind::ByRef, elem};
        s.binding = {sym, {}, s.result, {{Kind::ByRef, elem}, {off_kind, off_t}}, static_cast<Id>(svc)};
        return s;
    };
    const auto make_cmp = [&](Id tok, types::TypeId elem, Service svc) {
        const auto sym = table.instantiate_method(unsafe_owner, tok, {elem});
        ManagedSite s{};
        s.op = ManagedOp::Call;
        s.count = 2;
        s.source = 0;
        s.destination = 0;
        s.result = {Kind::I32, t_bool};
        s.binding = {sym, {}, s.result, {{Kind::ByRef, elem}, {Kind::ByRef, elem}}, static_cast<Id>(svc)};
        return s;
    };

    const auto s_sub_i32 = make_sub(sub_i32, t_i32, Service::SubtractByRefInt32, Kind::I32, t_i32);
    const auto s_sub_nint = make_sub(sub_nint, t_i32, Service::SubtractByRefNativeInt, Kind::NativeInt, t_nint);
    const auto s_sub_nuint = make_sub(sub_nuint, t_i32, Service::SubtractByRefNativeUInt, Kind::NativeInt, t_nuint);
    const auto s_sub_u8_i32 = make_sub(sub_i32, t_u8, Service::SubtractByRefInt32, Kind::I32, t_i32);
    const auto s_sub_u8_nint = make_sub(sub_nint, t_u8, Service::SubtractByRefNativeInt, Kind::NativeInt, t_nint);
    const auto s_sub_u8_nuint = make_sub(sub_nuint, t_u8, Service::SubtractByRefNativeUInt, Kind::NativeInt, t_nuint);
    const auto s_lt_i32 = make_cmp(addr_lt, t_i32, Service::AddressLessThan);
    const auto s_gt_i32 = make_cmp(addr_gt, t_i32, Service::AddressGreaterThan);

    const auto arr1 = heap.allocate(table.szarray(t_i32), 4);
    const auto arr2 = heap.allocate(table.szarray(t_i32), 4);
    const auto barr = heap.allocate(table.szarray(t_u8), 8);
    values.set_reference(8, arr1);
    values.set_reference(9, arr2);
    values.set_reference(10, barr);

    const auto base1 = values.view(vm::ManagedAccess::elements(heap.heap(), arr1, 0, 4));
    for (U32 i = 0; i < 4; ++i) {
        base1.slice(i * 4u, 4u).store_bits(100u + i);
    }
    const auto base2 = values.view(vm::ManagedAccess::elements(heap.heap(), arr2, 0, 4));
    const auto bbase = values.view(vm::ManagedAccess::elements(heap.heap(), barr, 0, 8));
    const auto past_end = base1.advance(16);

    // 3a. SubtractByRef{Int32,NativeInt,NativeUInt} positive rewind, one-past-end, zero, negative advance
    values.set_address(0, past_end);
    values.set_bits(1, 1);
    execute_service(s_sub_i32, values, heap, layouts);
    check(values.address(0).size_bytes() == 4 && values.address(0).slice(0, 4).load_bits() == 103u,
          "Subtract(int) from one-past-end");

    values.set_bits(1, 2);
    execute_service(s_sub_nint, values, heap, layouts);
    check(values.address(0).size_bytes() == 12 && values.address(0).slice(0, 4).load_bits() == 101u,
          "Subtract(nint) rewind");

    values.set_bits(1, 1);
    execute_service(s_sub_nuint, values, heap, layouts);
    check(values.address(0).size_bytes() == 16 && values.address(0).slice(0, 4).load_bits() == 100u,
          "Subtract(nuint) rewind to start");

    values.set_bits(1, 0);
    execute_service(s_sub_i32, values, heap, layouts);
    check(values.address(0).are_same(base1), "Subtract(int, 0) identity");

    // Subtracting negative signed int / nint advances forward!
    values.set_address(0, base1);
    values.set_bits(1, static_cast<U64>(static_cast<U32>(-2)));
    execute_service(s_sub_i32, values, heap, layouts);
    check(values.address(0).slice(0, 4).load_bits() == 102u, "Subtract(int, -2) advances forward");

    values.set_bits(1, static_cast<U64>(-1LL));
    execute_service(s_sub_nint, values, heap, layouts);
    check(values.address(0).slice(0, 4).load_bits() == 103u, "Subtract(nint, -1) advances forward");

    // 3b. Bounds + overflow guards (INT32_MIN, INT64_MIN, nuint > INT64_MAX, underflow, past-end, null)
    values.set_address(0, base1);
    values.set_bits(1, 1);
    rejects_any_step([&] { execute_service(s_sub_i32, values, heap, layouts); },
                     "Subtract before start rejects", Error::BadArgument);
    values.set_address(0, base1.slice(8, 8));
    values.set_bits(1, 1);
    rejects_any_step([&] { execute_service(s_sub_i32, values, heap, layouts); },
                     "Subtract before sub-slice start rejects", Error::BadArgument);
    values.set_address(0, past_end);
    values.set_bits(1, static_cast<U64>(static_cast<U32>(-1)));
    rejects_any_step([&] { execute_service(s_sub_i32, values, heap, layouts); },
                     "Subtract(-1) past one-past-end rejects", Error::BadArgument);

    // INT32_MIN: stride=4 rejects before multiplication (Unsupported); stride=1 rejects cleanly (BadArgument, zero UB!)
    values.set_address(0, base1.advance(8));
    values.set_bits(1, 0x80000000ull);
    rejects_any_step([&] { execute_service(s_sub_i32, values, heap, layouts); },
                     "INT32_MIN stride=4 overflow", Error::Unsupported);
    values.set_address(0, bbase.advance(4));
    values.set_bits(1, 0x80000000ull);
    rejects_any_step([&] { execute_service(s_sub_u8_i32, values, heap, layouts); },
                     "INT32_MIN stride=1 out-of-window", Error::BadArgument);

    // INT64_MIN on nint & nuint > INT64_MAX (and UINT64_MAX / > UINT32_MAX/stride) -> Unsupported!
    for (U64 huge : {U64{1} << 63, (U64{1} << 63) + 1u, UINT64_MAX, U64{0x100000000ull}}) {
        values.set_address(0, base1.advance(8));
        values.set_bits(1, huge);
        rejects_any_step([&] { execute_service(s_sub_nuint, values, heap, layouts); },
                         "nuint overflow stride=4", Error::Unsupported);
        values.set_address(0, bbase.advance(4));
        values.set_bits(1, huge);
        rejects_any_step([&] { execute_service(s_sub_u8_nuint, values, heap, layouts); },
                         "nuint overflow stride=1", Error::Unsupported);
    }
    values.set_address(0, base1.advance(8));
    values.set_bits(1, U64{1} << 63);
    rejects_any_step([&] { execute_service(s_sub_nint, values, heap, layouts); },
                     "INT64_MIN nint overflow stride=4", Error::Unsupported);
    values.set_address(0, bbase.advance(4));
    values.set_bits(1, U64{1} << 63);
    rejects_any_step([&] { execute_service(s_sub_u8_nint, values, heap, layouts); },
                     "INT64_MIN nint overflow stride=1", Error::Unsupported);

    // Null address rejects
    values.set_address(0, values.null_address());
    values.set_bits(1, 0);
    rejects_any_step([&] { execute_service(s_sub_i32, values, heap, layouts); },
                     "Subtract on null address", Error::Unsupported);

    // 3c. Read-only preservation across ALL 3 Subtract overloads (never escalates rights!)
    for (const auto& s : {s_sub_i32, s_sub_nint, s_sub_nuint}) {
        values.set_address(0, past_end.read_only());
        values.set_bits(1, 2);
        execute_service(s, values, heap, layouts);
        check(!values.address(0).writable_storage() && values.address(0).slice(0, 4).load_bits() == 102u,
              "Subtract must preserve read-only access right");
        rejects_any_step([&] { values.address(0).slice(0, 4).store_bits(999u); },
                         "write through read-only address after Subtract", Error::Unsupported,
                         "write through read-only slot");
    }

    // 3d. Malformed runtime sites rejected
    {
        auto bad = s_sub_i32;
        bad.binding.parameters[1].type = t_nuint;
        values.set_address(0, past_end);
        values.set_bits(1, 1);
        rejects_any_step([&] { execute_service(bad, values, heap, layouts); },
                         "wrong offset primitive type on SubtractByRefInt32", Error::InternalError);
    }
    for (auto special : {t_rah, t_argit}) {
        const auto bad_sub = make_sub(sub_i32, special, Service::SubtractByRefInt32, Kind::I32, t_i32);
        values.set_address(0, base1);
        values.set_bits(1, 0);
        rejects_any_step([&] { execute_service(bad_sub, values, heap, layouts); },
                         "special frame type on Subtract", Error::InternalError);
        const auto bad_cmp = make_cmp(addr_lt, special, Service::AddressLessThan);
        values.set_address(0, base1);
        values.set_address(1, base1);
        rejects_any_step([&] { execute_service(bad_cmp, values, heap, layouts); },
                         "special frame type on AddressLessThan", Error::InternalError);
    }
    // DEFECT-W12-3-2 defense-in-depth: ByRefLike (Span<int>) must reject in execute_service
    // across all SubtractByRef* and Add* element-offset services before layouts.storage().
    const std::tuple<Id, Service, Kind, types::TypeId> byref_like_ops[] = {
        {sub_i32, Service::SubtractByRefInt32, Kind::I32, t_i32},
        {sub_nint, Service::SubtractByRefNativeInt, Kind::NativeInt, t_nint},
        {sub_nuint, Service::SubtractByRefNativeUInt, Kind::NativeInt, t_nuint},
        {add_i32, Service::AddInt32, Kind::I32, t_i32},
        {add_nint, Service::AddNativeInt, Kind::NativeInt, t_nint},
        {add_nuint, Service::AddNativeUInt, Kind::NativeInt, t_nuint},
    };
    for (const auto& [tok, svc, off_k, off_t] : byref_like_ops) {
        const auto bad_byref_like = make_sub(tok, t_span_i32, svc, off_k, off_t);
        values.set_address(0, base1);
        values.set_bits(1, 0);
        rejects_any_step([&] { execute_service(bad_byref_like, values, heap, layouts); },
                         "ByRefLike element type on Unsafe Subtract/Add", Error::InternalError);
    }

    // 3e. AddressLessThan / AddressGreaterThan same-root ordering + read-only + one-past-end
    const auto run_cmp = [&](const ManagedSite& s, const vm::ManagedAddress& a, const vm::ManagedAddress& b) {
        values.set_address(0, a);
        values.set_address(1, b);
        execute_service(s, values, heap, layouts);
        return values.load_bits(0);
    };
    const auto e0 = base1.advance(0);
    const auto e1 = base1.advance(4);
    const auto e3 = base1.advance(12);
    check(run_cmp(s_lt_i32, e0, e3) == 1u && run_cmp(s_gt_i32, e0, e3) == 0u, "e0 < e3");
    check(run_cmp(s_lt_i32, e3, e0) == 0u && run_cmp(s_gt_i32, e3, e0) == 1u, "e3 > e0");
    check(run_cmp(s_lt_i32, e1, e1) == 0u && run_cmp(s_gt_i32, e1, e1) == 0u, "e1 == e1");
    check(run_cmp(s_lt_i32, e3, past_end) == 1u && run_cmp(s_gt_i32, e3, past_end) == 0u, "e3 < past_end");
    check(run_cmp(s_lt_i32, past_end, e3) == 0u && run_cmp(s_gt_i32, past_end, e3) == 1u, "past_end > e3");
    check(run_cmp(s_lt_i32, e0.read_only(), e3.read_only()) == 1u &&
          run_cmp(s_gt_i32, e3.read_only(), e0.read_only()) == 1u, "read-only same-root comparison");

    // Same local slot (interior fields at offset 0 vs 4 of a Guid value slot)
    const auto guid_t = table.bind_type_in(table.module_type(core),
                                           scope.find_type(core, "System", "Guid").token);
    values.set_value(11, layouts.stack(guid_t));
    const auto loc_f0 = values.borrow(11, 0, 4);
    const auto loc_f4 = values.borrow(11, 4, 4);
    check(run_cmp(s_lt_i32, loc_f0, loc_f4) == 1u && run_cmp(s_gt_i32, loc_f0, loc_f4) == 0u &&
          run_cmp(s_lt_i32, loc_f4, loc_f0) == 0u && run_cmp(s_gt_i32, loc_f4, loc_f0) == 1u &&
          run_cmp(s_lt_i32, loc_f0, loc_f0) == 0u && run_cmp(s_gt_i32, loc_f0, loc_f0) == 0u,
          "same-local interior ordering");

    // 3f. CRITICAL SECURITY INVARIANT: Disjoint roots, cross-storage, null, staged/zero-only MUST fail closed!
    values.set_bits(12, 1);
    values.set_bits(13, 2);
    const auto loc_a = values.local(12, layouts.storage(t_i32));
    const auto loc_b = values.local(13, layouts.storage(t_i32));
    const auto obj_arr = heap.allocate(table.szarray(t_obj), 2);
    values.set_reference(14, obj_arr);
    const auto obase = values.view(vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 2));
    const auto null_ref = values.null_address();
    const auto staged = base1.stage_byte_window(layouts.storage(t_u8));
    const auto zwin = obase.zero_window(layouts.storage(t_obj), 2);

    const std::pair<vm::ManagedAddress, vm::ManagedAddress> forbidden_pairs[] = {
        {e0, base2},        // disjoint heap arrays
        {base2, e0},        // disjoint heap arrays reversed
        {loc_a, loc_b},     // disjoint locals
        {loc_b, loc_a},     // disjoint locals reversed
        {e0, loc_a},        // heap vs local
        {loc_a, e0},        // local vs heap
        {null_ref, e0},     // null vs heap
        {e0, null_ref},     // heap vs null
        {null_ref, null_ref}, // null vs null
        {staged, e0},       // staged_zero_window
        {e0, staged},       // staged_zero_window
        {zwin, e0},         // zero_only_
        {e0, zwin},         // zero_only_
    };
    for (const auto& [lhs, rhs] : forbidden_pairs) {
        rejects_any_step([&] { (void)run_cmp(s_lt_i32, lhs, rhs); },
                         "disjoint/invalid AddressLessThan must fail closed", Error::Unsupported);
        rejects_any_step([&] { (void)run_cmp(s_gt_i32, lhs, rhs); },
                         "disjoint/invalid AddressGreaterThan must fail closed", Error::Unsupported);
    }
}

// ============================================================================
// Part 2: Synthetic User Assembly for Live .NET 10.0.14 E2E + GC-Stress + Tamper
// ============================================================================
struct SyntheticImage {
    std::vector<U8> pe;

    // 5 final14-surface Reverse entries + reference-array Reverse
    U32 m_memext_reverse_int = 0;       // S01167: MemoryExtensions.Reverse<int>(Span<int>)
    U32 m_memext_reverse_odd = 0;       // MemoryExtensions.Reverse<int>(Span<int>) odd length 5
    U32 m_memext_reverse_str = 0;       // MemoryExtensions.Reverse<string>(Span<string>)
    U32 m_array_reverse_gen = 0;        // S00676: Array.Reverse<int>(int[])
    U32 m_array_reverse_gen_range = 0;  // S00629: Array.Reverse<int>(int[], int, int)
    U32 m_array_reverse_arr = 0;        // S00628: Array.Reverse(Array)
    U32 m_array_reverse_arr_range = 0;  // S00565: Array.Reverse(Array, int, int)

    // Direct user Unsafe.Subtract (int / nint / nuint, negative, overflow, underflow, ldelema isolation)
    U32 m_sub_int = 0;
    U32 m_sub_nint = 0;
    U32 m_sub_nuint = 0;
    U32 m_sub_int_min_ovf = 0;
    U32 m_sub_nuint_max_ovf = 0;
    U32 m_sub_underflow = 0;
    U32 m_sub_ldelema_reject = 0;

    // Borrow provenance + local escape rejection via Unsafe.Subtract
    U32 m_sub_arg_int_caller = 0;
    U32 m_sub_arg_nint_caller = 0;
    U32 m_sub_arg_nuint_caller = 0;
    U32 m_escape_local_sub_int = 0;
    U32 m_escape_local_sub_nint = 0;
    U32 m_escape_local_sub_nuint = 0;
    U32 m_escape_transitive_sub_int = 0;

    // Direct user Unsafe.IsAddress{Less,Greater}Than[OrEqualTo] (same-root & disjoint)
    U32 m_cmp_same_root = 0;
    U32 m_cmp_same_root_str = 0;
    U32 m_cmp_disjoint_lt = 0;
    U32 m_cmp_disjoint_gt = 0;
    U32 m_cmp_disjoint_le = 0;
    U32 m_cmp_disjoint_ge = 0;
    U32 m_cmp_disjoint_locals = 0;

    // DEFECT-W12-3-1 regressions: PoC-1A / PoC-1B harmless callers for CallPlan forgery
    U32 m_harmless_bool = 0;
    U32 m_call_harmless_bool = 0;
    U32 m_harmless_ref_i32 = 0;
    U32 m_call_harmless_ref_i32 = 0;
    U32 m_harmless_ref_nint = 0;
    U32 m_call_harmless_ref_nint = 0;
    U32 m_harmless_ref_nuint = 0;
    U32 m_call_harmless_ref_nuint = 0;

    // DEFECT-W12-3-2 regressions: ByRefLike (Span<int> + user ref struct) Stage-8 rejection
    U32 m_sub_span_i32 = 0;
    U32 m_sub_span_i32_call_il = 0;
    U32 m_sub_span_nint = 0;
    U32 m_sub_span_nuint = 0;
    U32 m_add_span_i32 = 0;
    U32 m_add_span_nint = 0;
    U32 m_add_span_nuint = 0;
    U32 m_sub_myrefstruct_i32 = 0;
    U32 m_add_myrefstruct_i32 = 0;
    U32 m_sub_span_return_caller = 0;
    U32 m_cmp_span_same_root = 0;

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

        const U32 us_a = add_us("a");
        const U32 us_bb = add_us("bb");
        const U32 us_ccc = add_us("ccc");
        const U32 us_dddd = add_us("dddd");

        const U16 s_mod = add_str("UnsafeAddrOps.dll");
        const U16 s_asm = add_str("UnsafeAddrOps");
        const U16 s_core = add_str("System.Private.CoreLib");
        const U16 s_sys = add_str("System");
        const U16 s_rcs = add_str("System.Runtime.CompilerServices");
        const U16 s_ris = add_str("System.Runtime.InteropServices");
        const U16 s_ns = add_str("UnsafeAddr");
        const U16 s_cases = add_str("Cases");

        const U16 b_core_pk = add_blob(std::vector<U8>(core_pk.data, core_pk.data + core_pk.size));

        // TypeRefs (ResolutionScope AssemblyRef 1 => coded (1<<2)|2 = 6)
        struct TypeRefRow { U16 scope; U16 name; U16 ns; };
        std::vector<TypeRefRow> type_refs;
        auto add_tref = [&](const char* name, U16 ns) -> U16 {
            type_refs.push_back({6, add_str(name), ns});
            return static_cast<U16>(type_refs.size());
        };
        const U16 rid_obj = add_tref("Object", s_sys);            // 1
        const U16 rid_unsafe = add_tref("Unsafe", s_rcs);         // 2
        const U16 rid_me = add_tref("MemoryExtensions", s_sys);   // 3
        const U16 rid_span = add_tref("Span`1", s_sys);           // 4
        const U16 rid_arr = add_tref("Array", s_sys);             // 5
        const U16 rid_str = add_tref("String", s_sys);            // 6
        const U16 rid_mm = add_tref("MemoryMarshal", s_ris);      // 7
        const U16 rid_valtype = add_tref("ValueType", s_sys);     // 8
        const U16 rid_byreflike = add_tref("IsByRefLikeAttribute", s_rcs); // 9

        auto tdor_tdef = [](U16 rid) -> U32 { return static_cast<U32>(rid) << 2; };
        auto tdor_tref = [](U16 rid) -> U32 { return (static_cast<U32>(rid) << 2) | 1u; };
        auto mrp_tref = [](U16 rid) -> U16 { return static_cast<U16>((rid << 3) | 1u); };
        auto mrp_tspec = [](U16 rid) -> U16 { return static_cast<U16>((rid << 3) | 4u); };

        // TypeSpecs (0x1b)
        std::vector<U16> type_specs;
        auto add_tspec = [&](const std::vector<U8>& sig) -> U16 {
            type_specs.push_back(add_blob(sig));
            return static_cast<U16>(type_specs.size());
        };
        auto span_sig = [&](U8 elem) {
            std::vector<U8> v{0x15, 0x11};
            append_vec(v, enc_u32(tdor_tref(rid_span)));
            v.push_back(0x01);
            v.push_back(elem);
            return v;
        };
        const U16 ts_span_i32 = add_tspec(span_sig(0x08));
        const U16 ts_span_str = add_tspec(span_sig(0x0e));
        const U32 tok_ts_i32 = 0x1b000000u | add_tspec({0x08});
        const U32 tok_ts_str = 0x1b000000u | add_tspec({0x0e});

        // MemberRefs (0x0a)
        struct MemberRefRow { U16 parent; U16 name; U16 sig; };
        std::vector<MemberRefRow> member_refs;
        auto add_mref = [&](U16 parent, const char* name, U16 sig) -> U32 {
            member_refs.push_back({parent, add_str(name), sig});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };

        const U32 mr_add_i32 = add_mref(mrp_tref(rid_unsafe), "Add",
                                        add_blob_il({0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x08}));
        const U32 mr_add_nint = add_mref(mrp_tref(rid_unsafe), "Add",
                                         add_blob_il({0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x18}));
        const U32 mr_add_nuint = add_mref(mrp_tref(rid_unsafe), "Add",
                                          add_blob_il({0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x19}));
        const U32 mr_sub_i32 = add_mref(mrp_tref(rid_unsafe), "Subtract",
                                        add_blob_il({0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x08}));
        const U32 mr_byreflike_ctor = add_mref(mrp_tref(rid_byreflike), ".ctor",
                                               add_blob_il({0x20, 0x00, 0x01}));
        const U32 mr_mm_arr_data = add_mref(mrp_tref(rid_mm), "GetArrayDataReference",
                                            add_blob_il({0x10, 0x01, 0x01, 0x10, 0x1e, 0x00, 0x1d, 0x1e, 0x00}));
        const U32 mr_sub_nint = add_mref(mrp_tref(rid_unsafe), "Subtract",
                                         add_blob_il({0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x18}));
        const U32 mr_sub_nuint = add_mref(mrp_tref(rid_unsafe), "Subtract",
                                          add_blob_il({0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x19}));
        const U32 mr_addr_lt = add_mref(mrp_tref(rid_unsafe), "IsAddressLessThan",
                                        add_blob_il({0x10, 0x01, 0x02, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00}));
        const U32 mr_addr_gt = add_mref(mrp_tref(rid_unsafe), "IsAddressGreaterThan",
                                        add_blob_il({0x10, 0x01, 0x02, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00}));
        const U32 mr_addr_ge = add_mref(mrp_tref(rid_unsafe), "IsAddressGreaterThanOrEqualTo",
                                        add_blob_il({0x10, 0x01, 0x02, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00}));
        const U32 mr_addr_le = add_mref(mrp_tref(rid_unsafe), "IsAddressLessThanOrEqualTo",
                                        add_blob_il({0x10, 0x01, 0x02, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00}));

        std::vector<U8> sig_me_rev{0x10, 0x01, 0x01, 0x01, 0x15, 0x11};
        append_vec(sig_me_rev, enc_u32(tdor_tref(rid_span)));
        append_bytes(sig_me_rev, {0x01, 0x1e, 0x00});
        const U32 mr_me_rev = add_mref(mrp_tref(rid_me), "Reverse", add_blob(sig_me_rev));

        const U16 sig_span_ctor_arr = add_blob_il({0x20, 0x01, 0x01, 0x1d, 0x13, 0x00});
        const U32 mr_span_i32_ctor = add_mref(mrp_tspec(ts_span_i32), ".ctor", sig_span_ctor_arr);
        const U32 mr_span_str_ctor = add_mref(mrp_tspec(ts_span_str), ".ctor", sig_span_ctor_arr);

        const U32 mr_arr_rev_gen = add_mref(mrp_tref(rid_arr), "Reverse",
                                            add_blob_il({0x10, 0x01, 0x01, 0x01, 0x1d, 0x1e, 0x00}));
        const U32 mr_arr_rev_gen_rng = add_mref(mrp_tref(rid_arr), "Reverse",
                                                add_blob_il({0x10, 0x01, 0x03, 0x01, 0x1d, 0x1e, 0x00, 0x08, 0x08}));
        std::vector<U8> sig_arr_rev{0x00, 0x01, 0x01, 0x12};
        append_vec(sig_arr_rev, enc_u32(tdor_tref(rid_arr)));
        const U32 mr_arr_rev = add_mref(mrp_tref(rid_arr), "Reverse", add_blob(sig_arr_rev));

        std::vector<U8> sig_arr_rev_rng{0x00, 0x03, 0x01, 0x12};
        append_vec(sig_arr_rev_rng, enc_u32(tdor_tref(rid_arr)));
        append_bytes(sig_arr_rev_rng, {0x08, 0x08});
        const U32 mr_arr_rev_rng = add_mref(mrp_tref(rid_arr), "Reverse", add_blob(sig_arr_rev_rng));

        const U32 mr_str_len = add_mref(mrp_tref(rid_str), "get_Length", add_blob_il({0x20, 0x00, 0x08}));

        // MethodSpecs (0x2b)
        struct MethodSpecRow { U16 method; U16 sig; };
        std::vector<MethodSpecRow> method_specs;
        auto add_mspec_vec = [&](U32 mref_tok, const std::vector<U8>& sig) -> U32 {
            const U16 coded = static_cast<U16>(((mref_tok & 0x00ffffffu) << 1) | 1u);
            method_specs.push_back({coded, add_blob(sig)});
            return 0x2b000000u | static_cast<U32>(method_specs.size());
        };
        auto add_mspec = [&](U32 mref_tok, std::initializer_list<U8> sig) -> U32 {
            return add_mspec_vec(mref_tok, std::vector<U8>(sig));
        };
        const U32 ms_add_i32_int = add_mspec(mr_add_i32, {0x0a, 0x01, 0x08});
        const U32 ms_mm_arr_int = add_mspec(mr_mm_arr_data, {0x0a, 0x01, 0x08});
        const U32 ms_sub_i32_int = add_mspec(mr_sub_i32, {0x0a, 0x01, 0x08});
        const U32 ms_sub_nint_int = add_mspec(mr_sub_nint, {0x0a, 0x01, 0x08});
        const U32 ms_sub_nuint_int = add_mspec(mr_sub_nuint, {0x0a, 0x01, 0x08});
        const U32 ms_lt_int = add_mspec(mr_addr_lt, {0x0a, 0x01, 0x08});
        const U32 ms_gt_int = add_mspec(mr_addr_gt, {0x0a, 0x01, 0x08});
        const U32 ms_ge_int = add_mspec(mr_addr_ge, {0x0a, 0x01, 0x08});
        const U32 ms_le_int = add_mspec(mr_addr_le, {0x0a, 0x01, 0x08});
        const U32 ms_lt_str = add_mspec(mr_addr_lt, {0x0a, 0x01, 0x0e});
        const U32 ms_gt_str = add_mspec(mr_addr_gt, {0x0a, 0x01, 0x0e});
        const U32 ms_me_rev_int = add_mspec(mr_me_rev, {0x0a, 0x01, 0x08});
        const U32 ms_me_rev_str = add_mspec(mr_me_rev, {0x0a, 0x01, 0x0e});
        const U32 ms_arr_rev_int = add_mspec(mr_arr_rev_gen, {0x0a, 0x01, 0x08});
        const U32 ms_arr_rev_int_rng = add_mspec(mr_arr_rev_gen_rng, {0x0a, 0x01, 0x08});

        // MethodSpecs over ByRefLike types: Span<int> and user-defined ref struct MyRefStruct (TypeDef 3)
        std::vector<U8> msig_span_i32{0x0a, 0x01};
        append_vec(msig_span_i32, span_sig(0x08));
        const U32 ms_sub_i32_span_i32 = add_mspec_vec(mr_sub_i32, msig_span_i32);
        const U32 ms_sub_nint_span_i32 = add_mspec_vec(mr_sub_nint, msig_span_i32);
        const U32 ms_sub_nuint_span_i32 = add_mspec_vec(mr_sub_nuint, msig_span_i32);
        const U32 ms_add_i32_span_i32 = add_mspec_vec(mr_add_i32, msig_span_i32);
        const U32 ms_add_nint_span_i32 = add_mspec_vec(mr_add_nint, msig_span_i32);
        const U32 ms_add_nuint_span_i32 = add_mspec_vec(mr_add_nuint, msig_span_i32);
        const U32 ms_lt_span_i32 = add_mspec_vec(mr_addr_lt, msig_span_i32);

        std::vector<U8> myrefstruct_sig{0x11};
        append_vec(myrefstruct_sig, enc_u32(tdor_tdef(3)));
        std::vector<U8> msig_myrefstruct{0x0a, 0x01};
        append_vec(msig_myrefstruct, myrefstruct_sig);
        const U32 ms_sub_i32_myrefstruct = add_mspec_vec(mr_sub_i32, msig_myrefstruct);
        const U32 ms_add_i32_myrefstruct = add_mspec_vec(mr_add_i32, msig_myrefstruct);

        // StandAloneSigs (0x11)
        std::vector<U16> standalone_sigs;
        auto add_lsig_vec = [&](const std::vector<U8>& sig) -> U32 {
            standalone_sigs.push_back(add_blob(sig));
            return 0x11000000u | static_cast<U32>(standalone_sigs.size());
        };
        auto add_lsig = [&](std::initializer_list<U8> sig) -> U32 {
            return add_lsig_vec(std::vector<U8>(sig));
        };
        const U32 ls_int = add_lsig({0x07, 0x01, 0x08});
        const U32 ls_two_ints = add_lsig({0x07, 0x02, 0x08, 0x08});
        const U32 ls_arr_i32 = add_lsig({0x07, 0x01, 0x1d, 0x08});
        const U32 ls_two_arr_i32 = add_lsig({0x07, 0x02, 0x1d, 0x08, 0x1d, 0x08});
        const U32 ls_arr_str = add_lsig({0x07, 0x01, 0x1d, 0x0e});
        std::vector<U8> lsig_span_i32_bytes{0x07, 0x01};
        append_vec(lsig_span_i32_bytes, span_sig(0x08));
        const U32 ls_span_i32 = add_lsig_vec(lsig_span_i32_bytes);
        std::vector<U8> lsig_myrefstruct_bytes{0x07, 0x01};
        append_vec(lsig_myrefstruct_bytes, myrefstruct_sig);
        const U32 ls_myrefstruct = add_lsig_vec(lsig_myrefstruct_bytes);

        // Methods
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; };
        std::vector<MethodRow> methods;
        std::vector<U8> code_area;
        constexpr U32 code_rva_base = 0x2080u;
        auto add_method = [&](const char* name, U16 sig, const std::vector<U8>& il, U32 lsig = 0) -> U32 {
            while (code_area.size() % 4) code_area.push_back(0);
            const U32 rva = code_rva_base + static_cast<U32>(code_area.size());
            const U16 hdr = 0x3013u;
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
        const U16 sig_ref_i32_i32 = add_blob_il({0x00, 0x02, 0x10, 0x08, 0x10, 0x08, 0x08});
        const U16 sig_ref_i32_nint = add_blob_il({0x00, 0x02, 0x10, 0x08, 0x10, 0x08, 0x18});
        const U16 sig_ref_i32_nuint = add_blob_il({0x00, 0x02, 0x10, 0x08, 0x10, 0x08, 0x19});
        const U16 sig_ref_i32_from_i32 = add_blob_il({0x00, 0x01, 0x10, 0x08, 0x08});

        auto emit_i32 = [](std::vector<U8>& il, U32 val) {
            il.push_back(0x20);
            append_u32(il, val);
        };
        auto emit_op_tok = [](std::vector<U8>& il, U8 op, U32 tok) {
            il.push_back(op);
            append_u32(il, tok);
        };

        // Helper: allocate int[]{10, 20, 30, 40} into loc.0 (size 4)
        auto emit_arr4_int = [&](std::vector<U8>& il) {
            il.push_back(0x1a);  // ldc.i4.4
            emit_op_tok(il, 0x8d, tok_ts_i32);  // newarr int
            for (U32 i = 0; i < 4; ++i) {
                il.push_back(0x25);  // dup
                il.push_back(static_cast<U8>(0x16 + i));
                emit_i32(il, (i + 1u) * 10u);
                il.push_back(0x9e);  // stelem.i4
            }
            il.push_back(0x0a);  // stloc.0
        };

        // 1. S01167: MemoryExtensions.Reverse<int>(new Span<int>(a)), return a[arg0]
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            il.push_back(0x06);  // ldloc.0
            emit_op_tok(il, 0x73, mr_span_i32_ctor);
            emit_op_tok(il, 0x28, ms_me_rev_int);
            il.push_back(0x06);  // ldloc.0
            il.push_back(0x02);  // ldarg.0
            il.push_back(0x94);  // ldelem.i4
            il.push_back(0x2a);
            m_memext_reverse_int = add_method("MemExtReverseInt", sig_i32_i32, il, ls_arr_i32);
        }

        // 2. Odd-length (5) MemoryExtensions.Reverse<int>: {1,2,3,4,5} -> {5,4,3,2,1}, return a[arg0]
        {
            std::vector<U8> il;
            il.push_back(0x1b);  // ldc.i4.5
            emit_op_tok(il, 0x8d, tok_ts_i32);
            for (U32 i = 0; i < 5; ++i) {
                il.push_back(0x25);
                il.push_back(static_cast<U8>(0x16 + i));
                il.push_back(static_cast<U8>(0x17 + i));
                il.push_back(0x9e);
            }
            il.push_back(0x0a);
            il.push_back(0x06);
            emit_op_tok(il, 0x73, mr_span_i32_ctor);
            emit_op_tok(il, 0x28, ms_me_rev_int);
            il.push_back(0x06);
            il.push_back(0x02);
            il.push_back(0x94);
            il.push_back(0x2a);
            m_memext_reverse_odd = add_method("MemExtReverseOdd", sig_i32_i32, il, ls_arr_i32);
        }

        // 3. Reference-element MemoryExtensions.Reverse<string>: {"a","bb","ccc","dddd"} -> return a[arg0].Length
        {
            std::vector<U8> il;
            il.push_back(0x1a);
            emit_op_tok(il, 0x8d, tok_ts_str);
            const U32 strs[4] = {us_a, us_bb, us_ccc, us_dddd};
            for (U32 i = 0; i < 4; ++i) {
                il.push_back(0x25);
                il.push_back(static_cast<U8>(0x16 + i));
                emit_op_tok(il, 0x72, strs[i]);
                il.push_back(0xa2);  // stelem.ref
            }
            il.push_back(0x0a);
            il.push_back(0x06);
            emit_op_tok(il, 0x73, mr_span_str_ctor);
            emit_op_tok(il, 0x28, ms_me_rev_str);
            il.push_back(0x06);
            il.push_back(0x02);
            il.push_back(0x9a);  // ldelem.ref
            emit_op_tok(il, 0x6f, mr_str_len);
            il.push_back(0x2a);
            m_memext_reverse_str = add_method("MemExtReverseStr", sig_i32_i32, il, ls_arr_str);
        }

        // 4. S00676: Array.Reverse<int>(a), return a[arg0]
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            il.push_back(0x06);
            emit_op_tok(il, 0x28, ms_arr_rev_int);
            il.push_back(0x06);
            il.push_back(0x02);
            il.push_back(0x94);
            il.push_back(0x2a);
            m_array_reverse_gen = add_method("ArrayReverseGen", sig_i32_i32, il, ls_arr_i32);
        }

        // 5. S00629: Array.Reverse<int>(a, 1, 2), return a[arg0]
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            il.push_back(0x06);
            il.push_back(0x17);  // 1
            il.push_back(0x18);  // 2
            emit_op_tok(il, 0x28, ms_arr_rev_int_rng);
            il.push_back(0x06);
            il.push_back(0x02);
            il.push_back(0x94);
            il.push_back(0x2a);
            m_array_reverse_gen_range = add_method("ArrayReverseGenRange", sig_i32_i32, il, ls_arr_i32);
        }

        // 6. S00628: Array.Reverse((Array)a), return a[arg0]
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            il.push_back(0x06);
            emit_op_tok(il, 0x28, mr_arr_rev);
            il.push_back(0x06);
            il.push_back(0x02);
            il.push_back(0x94);
            il.push_back(0x2a);
            m_array_reverse_arr = add_method("ArrayReverseArr", sig_i32_i32, il, ls_arr_i32);
        }

        // 7. S00565: Array.Reverse((Array)a, 1, 2), return a[arg0]
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            il.push_back(0x06);
            il.push_back(0x17);  // 1
            il.push_back(0x18);  // 2
            emit_op_tok(il, 0x28, mr_arr_rev_rng);
            il.push_back(0x06);
            il.push_back(0x02);
            il.push_back(0x94);
            il.push_back(0x2a);
            m_array_reverse_arr_range = add_method("ArrayReverseArrRange", sig_i32_i32, il, ls_arr_i32);
        }

        // Helper: push full-array interior ref positioned at index `idx` via GetArrayDataReference + Unsafe.Add
        auto emit_arr_ref_at = [&](std::vector<U8>& il, U8 idx) {
            il.push_back(0x06);  // ldloc.0
            emit_op_tok(il, 0x28, ms_mm_arr_int);
            if (idx != 0) {
                il.push_back(static_cast<U8>(0x16 + idx));
                emit_op_tok(il, 0x28, ms_add_i32_int);
            }
        };

        // 8-10. Direct user Unsafe.Subtract(ref data[3], arg0) for int / nint / nuint
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02);  // ldarg.0
            emit_op_tok(il, 0x28, ms_sub_i32_int);
            il.push_back(0x4a);  // ldind.i4
            il.push_back(0x2a);
            m_sub_int = add_method("SubInt", sig_i32_i32, il, ls_arr_i32);
        }
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02);
            il.push_back(0xd3);  // conv.i
            emit_op_tok(il, 0x28, ms_sub_nint_int);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_nint = add_method("SubNint", sig_i32_i32, il, ls_arr_i32);
        }
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02);
            il.push_back(0xe0);  // conv.u
            emit_op_tok(il, 0x28, ms_sub_nuint_int);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_nuint = add_method("SubNuint", sig_i32_i32, il, ls_arr_i32);
        }

        // 11-13b. Runtime overflow, underflow & single-element ldelema bounds isolation via Unsafe.Subtract
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 2);
            emit_i32(il, 0x80000000u);
            emit_op_tok(il, 0x28, ms_sub_i32_int);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_int_min_ovf = add_method("SubIntMinOvf", sig_i32_i32, il, ls_arr_i32);
        }
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 2);
            il.push_back(0x15);  // ldc.i4.m1 -> sign-extends with conv.i -> 0xffffffffffffffff
            il.push_back(0xd3);  // conv.i (UINT64_MAX when read as nuint!)
            emit_op_tok(il, 0x28, ms_sub_nuint_int);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_nuint_max_ovf = add_method("SubNuintMaxOvf", sig_i32_i32, il, ls_arr_i32);
        }
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 0);
            il.push_back(0x17);  // subtract 1 -> before start!
            emit_op_tok(il, 0x28, ms_sub_i32_int);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_underflow = add_method("SubUnderflow", sig_i32_i32, il, ls_arr_i32);
        }
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            il.push_back(0x06);
            il.push_back(0x19);  // ldelema a[3] (single-element authorized window!)
            emit_op_tok(il, 0x8f, tok_ts_i32);
            il.push_back(0x17);  // subtract 1 -> must NOT escape single-element window!
            emit_op_tok(il, 0x28, ms_sub_i32_int);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_ldelema_reject = add_method("SubLdelemaReject", sig_i32_i32, il, ls_arr_i32);
        }

        // 14-16. Borrow-returning helpers & valid callers (int, nint, nuint)
        const U32 m_sub_arg_int = add_method("SubArgInt", sig_ref_i32_i32, [&] {
            std::vector<U8> il{0x02, 0x03};
            emit_op_tok(il, 0x28, ms_sub_i32_int);
            il.push_back(0x2a);
            return il;
        }());
        const U32 m_sub_arg_nint = add_method("SubArgNint", sig_ref_i32_nint, [&] {
            std::vector<U8> il{0x02, 0x03};
            emit_op_tok(il, 0x28, ms_sub_nint_int);
            il.push_back(0x2a);
            return il;
        }());
        const U32 m_sub_arg_nuint = add_method("SubArgNuint", sig_ref_i32_nuint, [&] {
            std::vector<U8> il{0x02, 0x03};
            emit_op_tok(il, 0x28, ms_sub_nuint_int);
            il.push_back(0x2a);
            return il;
        }());
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02);
            emit_op_tok(il, 0x28, m_sub_arg_int);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_arg_int_caller = add_method("SubArgIntCaller", sig_i32_i32, il, ls_arr_i32);
        }
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02);
            il.push_back(0xd3);
            emit_op_tok(il, 0x28, m_sub_arg_nint);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_arg_nint_caller = add_method("SubArgNintCaller", sig_i32_i32, il, ls_arr_i32);
        }
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02);
            il.push_back(0xe0);
            emit_op_tok(il, 0x28, m_sub_arg_nuint);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_sub_arg_nuint_caller = add_method("SubArgNuintCaller", sig_i32_i32, il, ls_arr_i32);
        }

        // 17-20. Local borrow escape negative controls (direct + transitive),
        //        wrapped in int(int) entries so the callee runs verify_borrow_return!
        auto wrap_ref_callee = [&](const char* name, U32 callee_tok) -> U32 {
            std::vector<U8> il{0x02};
            emit_op_tok(il, 0x28, callee_tok);
            il.push_back(0x4a);  // ldind.i4
            il.push_back(0x2a);
            return add_method(name, sig_i32_i32, il);
        };
        {
            std::vector<U8> il{0x02, 0x0a, 0x12, 0x00, 0x16};
            emit_op_tok(il, 0x28, ms_sub_i32_int);
            il.push_back(0x2a);
            const U32 bad = add_method("EscapeLocalSubIntCallee", sig_ref_i32_from_i32, il, ls_int);
            m_escape_local_sub_int = wrap_ref_callee("EscapeLocalSubInt", bad);
        }
        {
            std::vector<U8> il{0x02, 0x0a, 0x12, 0x00, 0x16, 0xd3};
            emit_op_tok(il, 0x28, ms_sub_nint_int);
            il.push_back(0x2a);
            const U32 bad = add_method("EscapeLocalSubNintCallee", sig_ref_i32_from_i32, il, ls_int);
            m_escape_local_sub_nint = wrap_ref_callee("EscapeLocalSubNint", bad);
        }
        {
            std::vector<U8> il{0x02, 0x0a, 0x12, 0x00, 0x16, 0xe0};
            emit_op_tok(il, 0x28, ms_sub_nuint_int);
            il.push_back(0x2a);
            const U32 bad = add_method("EscapeLocalSubNuintCallee", sig_ref_i32_from_i32, il, ls_int);
            m_escape_local_sub_nuint = wrap_ref_callee("EscapeLocalSubNuint", bad);
        }
        {
            std::vector<U8> il{0x02, 0x0a, 0x12, 0x00, 0x16};
            emit_op_tok(il, 0x28, m_sub_arg_int);
            il.push_back(0x2a);
            const U32 bad = add_method("EscapeTransitiveSubIntCallee", sig_ref_i32_from_i32, il, ls_int);
            m_escape_transitive_sub_int = wrap_ref_callee("EscapeTransitiveSubInt", bad);
        }

        // 21. Same-root IsAddress{Less,Greater}Than[OrEqualTo] bitmask over (a[arg0], a[1]):
        //     bit0 = LT, bit1 = GT, bit2 = LE, bit3 = GE
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            auto emit_bit = [&](U32 mspec, U8 shift) {
                il.push_back(0x06);
                il.push_back(0x02);  // arg0
                emit_op_tok(il, 0x8f, tok_ts_i32);
                il.push_back(0x06);
                il.push_back(0x17);  // index 1
                emit_op_tok(il, 0x8f, tok_ts_i32);
                emit_op_tok(il, 0x28, mspec);
                if (shift) {
                    il.push_back(static_cast<U8>(0x16 + shift));
                    il.push_back(0x62);  // shl
                    il.push_back(0x60);  // or
                }
            };
            emit_bit(ms_lt_int, 0);
            emit_bit(ms_gt_int, 1);
            emit_bit(ms_le_int, 2);
            emit_bit(ms_ge_int, 3);
            il.push_back(0x2a);
            m_cmp_same_root = add_method("CmpSameRoot", sig_i32_i32, il, ls_arr_i32);
        }

        // 22. Same-root IsAddress{Less,Greater}Than on string[] (reference-element array + GC stress)
        {
            std::vector<U8> il;
            il.push_back(0x1a);
            emit_op_tok(il, 0x8d, tok_ts_str);
            il.push_back(0x0a);
            il.push_back(0x06);
            il.push_back(0x02);
            emit_op_tok(il, 0x8f, tok_ts_str);
            il.push_back(0x06);
            il.push_back(0x17);
            emit_op_tok(il, 0x8f, tok_ts_str);
            emit_op_tok(il, 0x28, ms_lt_str);
            il.push_back(0x06);
            il.push_back(0x02);
            emit_op_tok(il, 0x8f, tok_ts_str);
            il.push_back(0x06);
            il.push_back(0x17);
            emit_op_tok(il, 0x8f, tok_ts_str);
            emit_op_tok(il, 0x28, ms_gt_str);
            il.push_back(0x17);
            il.push_back(0x62);
            il.push_back(0x60);
            il.push_back(0x2a);
            m_cmp_same_root_str = add_method("CmpSameRootStr", sig_i32_i32, il, ls_arr_str);
        }

        // 23-26. Disjoint heap arrays fail closed on all 4 ordering methods
        auto add_disjoint_cmp = [&](const char* name, U32 mspec) -> U32 {
            std::vector<U8> il;
            il.push_back(0x18);
            emit_op_tok(il, 0x8d, tok_ts_i32);
            il.push_back(0x0a);  // loc.0 = new int[2]
            il.push_back(0x18);
            emit_op_tok(il, 0x8d, tok_ts_i32);
            il.push_back(0x0b);  // loc.1 = new int[2]
            il.push_back(0x06);
            il.push_back(0x16);
            emit_op_tok(il, 0x8f, tok_ts_i32);
            il.push_back(0x07);
            il.push_back(0x16);
            emit_op_tok(il, 0x8f, tok_ts_i32);
            emit_op_tok(il, 0x28, mspec);
            il.push_back(0x2a);
            return add_method(name, sig_i32_i32, il, ls_two_arr_i32);
        };
        m_cmp_disjoint_lt = add_disjoint_cmp("CmpDisjointLt", ms_lt_int);
        m_cmp_disjoint_gt = add_disjoint_cmp("CmpDisjointGt", ms_gt_int);
        m_cmp_disjoint_le = add_disjoint_cmp("CmpDisjointLe", ms_le_int);
        m_cmp_disjoint_ge = add_disjoint_cmp("CmpDisjointGe", ms_ge_int);

        // 27. Disjoint local variables fail closed
        {
            std::vector<U8> il{0x12, 0x00, 0x12, 0x01};
            emit_op_tok(il, 0x28, ms_lt_int);
            il.push_back(0x2a);
            m_cmp_disjoint_locals = add_method("CmpDisjointLocals", sig_i32_i32, il, ls_two_ints);
        }

        // 28-35. DEFECT-W12-3-1: HarmlessBool / HarmlessRef* callers for forged CallPlan PoC-1A / PoC-1B
        const U16 sig_bool_ref_ref = add_blob_il({0x00, 0x02, 0x02, 0x10, 0x08, 0x10, 0x08});
        m_harmless_bool = add_method("HarmlessBool", sig_bool_ref_ref, {0x16, 0x2a});
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            il.push_back(0x06); il.push_back(0x16); emit_op_tok(il, 0x8f, tok_ts_i32);
            il.push_back(0x06); il.push_back(0x17); emit_op_tok(il, 0x8f, tok_ts_i32);
            emit_op_tok(il, 0x28, m_harmless_bool);
            il.push_back(0x2a);
            m_call_harmless_bool = add_method("CallHarmlessBool", sig_i32_i32, il, ls_arr_i32);
        }
        m_harmless_ref_i32 = add_method("HarmlessRefInt", sig_ref_i32_i32, {0x02, 0x2a});
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02);
            emit_op_tok(il, 0x28, m_harmless_ref_i32);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_call_harmless_ref_i32 = add_method("CallHarmlessRefInt", sig_i32_i32, il, ls_arr_i32);
        }
        m_harmless_ref_nint = add_method("HarmlessRefNint", sig_ref_i32_nint, {0x02, 0x2a});
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02); il.push_back(0xd3);
            emit_op_tok(il, 0x28, m_harmless_ref_nint);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_call_harmless_ref_nint = add_method("CallHarmlessRefNint", sig_i32_i32, il, ls_arr_i32);
        }
        m_harmless_ref_nuint = add_method("HarmlessRefNuint", sig_ref_i32_nuint, {0x02, 0x2a});
        {
            std::vector<U8> il;
            emit_arr4_int(il);
            emit_arr_ref_at(il, 3);
            il.push_back(0x02); il.push_back(0xe0);
            emit_op_tok(il, 0x28, m_harmless_ref_nuint);
            il.push_back(0x4a);
            il.push_back(0x2a);
            m_call_harmless_ref_nuint = add_method("CallHarmlessRefNuint", sig_i32_i32, il, ls_arr_i32);
        }

        // 36-45. DEFECT-W12-3-2: ByRefLike (Span<int> + user ref struct) Unsafe Subtract/Add Stage-8 rejection
        auto add_byref_like_offset_call = [&](const char* name, U32 mspec, U32 lsig, U8 conv_op = 0,
                                              U32* call_il_out = nullptr) -> U32 {
            std::vector<U8> il{0x12, 0x00, 0x16};  // ldloca.s 0; ldc.i4.0
            if (conv_op) il.push_back(conv_op);
            if (call_il_out) *call_il_out = static_cast<U32>(il.size());
            emit_op_tok(il, 0x28, mspec);
            il.push_back(0x26);  // pop
            il.push_back(0x16);  // ldc.i4.0
            il.push_back(0x2a);  // ret
            return add_method(name, sig_i32_i32, il, lsig);
        };
        m_sub_span_i32 = add_byref_like_offset_call("SubSpanInt", ms_sub_i32_span_i32, ls_span_i32, 0,
                                                    &m_sub_span_i32_call_il);
        m_sub_span_nint = add_byref_like_offset_call("SubSpanNint", ms_sub_nint_span_i32, ls_span_i32, 0xd3);
        m_sub_span_nuint = add_byref_like_offset_call("SubSpanNuint", ms_sub_nuint_span_i32, ls_span_i32, 0xe0);
        m_add_span_i32 = add_byref_like_offset_call("AddSpanInt", ms_add_i32_span_i32, ls_span_i32);
        m_add_span_nint = add_byref_like_offset_call("AddSpanNint", ms_add_nint_span_i32, ls_span_i32, 0xd3);
        m_add_span_nuint = add_byref_like_offset_call("AddSpanNuint", ms_add_nuint_span_i32, ls_span_i32, 0xe0);
        m_sub_myrefstruct_i32 = add_byref_like_offset_call("SubMyRefStructInt", ms_sub_i32_myrefstruct, ls_myrefstruct);
        m_add_myrefstruct_i32 = add_byref_like_offset_call("AddMyRefStructInt", ms_add_i32_myrefstruct, ls_myrefstruct);

        // Borrow-returning ref Span<int> via Unsafe.Subtract<Span<int>> (tests borrow_operation guard too!)
        {
            std::vector<U8> sig_ref_span{0x00, 0x01, 0x10};
            append_vec(sig_ref_span, span_sig(0x08));
            sig_ref_span.push_back(0x10);
            append_vec(sig_ref_span, span_sig(0x08));
            std::vector<U8> callee_il{0x02, 0x16};
            emit_op_tok(callee_il, 0x28, ms_sub_i32_span_i32);
            callee_il.push_back(0x2a);
            const U32 m_sub_span_ret = add_method("SubSpanRef", add_blob(sig_ref_span), callee_il);
            std::vector<U8> il{0x12, 0x00};
            emit_op_tok(il, 0x28, m_sub_span_ret);
            il.push_back(0x26);
            il.push_back(0x16);
            il.push_back(0x2a);
            m_sub_span_return_caller = add_method("CallSubSpanRef", sig_i32_i32, il, ls_span_i32);
        }

        // Positive control: IsAddressLessThan<Span<int>>(ref s, ref s) does not need layouts.storage()
        {
            std::vector<U8> il{0x12, 0x00, 0x12, 0x00};
            emit_op_tok(il, 0x28, ms_lt_span_i32);
            il.push_back(0x2a);
            m_cmp_span_same_root = add_method("CmpSpanSameRoot", sig_i32_i32, il, ls_span_i32);
        }

        // Fields (0x04): 1 field `public int X` owned by TypeDef 3 (MyRefStruct)
        const U16 s_myrefstruct = add_str("MyRefStruct");
        const U16 s_field_x = add_str("X");
        const U16 b_field_i32 = add_blob_il({0x06, 0x08});
        const U16 b_ca_empty = add_blob_il({0x01, 0x00, 0x00, 0x00});

        // TypeDefs
        struct TypeDefRow { U32 flags; U16 name; U16 ns; U16 extends; U16 flist; U16 mlist; };
        const std::vector<TypeDefRow> types{
            {0x00000000u, add_str("<Module>"), 0, 0, 1, 1},
            {0x00100181u, s_cases, s_ns, static_cast<U16>(tdor_tref(rid_obj)), 1, 1},
            {0x00100109u, s_myrefstruct, s_ns, static_cast<U16>(tdor_tref(rid_valtype)), 1,
             static_cast<U16>(methods.size() + 1)},
        };

        // Metadata Root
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
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 12) | (U64{1} << 17) | (U64{1} << 27) |
                                   (U64{1} << 32) | (U64{1} << 35) | (U64{1} << 43);
        app64(valid_mask);
        app64(0);
        app(1);
        app(static_cast<U32>(type_refs.size()));
        app(static_cast<U32>(types.size()));
        app(1);  // Field (table 4)
        app(static_cast<U32>(methods.size()));
        app(static_cast<U32>(member_refs.size()));
        app(1);  // CustomAttribute (table 12)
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
        // Field table (0x04): public int X on MyRefStruct
        app(0x0006u, 2); app(s_field_x, 2); app(b_field_i32, 2);
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        for (const auto& r : member_refs) {
            app(r.parent, 2); app(r.name, 2); app(r.sig, 2);
        }
        // CustomAttribute table (0x0c): [IsByRefLike] on TypeDef 3 (MyRefStruct)
        app((3u << 5) | 3u, 2);
        app(((mr_byreflike_ctor & 0x00ffffffu) << 3) | 3u, 2);
        app(b_ca_empty, 2);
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
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x70 + i));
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

void verify_tamper_matrix(types::InstantiationTable& table, const prepare::CallPlan& original_plan,
                          Service target_svc, const char* label) {
    bool found = false;
    // 1. Untampered compiles cleanly
    {
        vm::StaticState statics;
        (void)runtime::compile_calls(original_plan, statics);
    }
    // 2. !plan.instances MUST reject
    {
        auto no_table = original_plan;
        no_table.instances = nullptr;
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(no_table, statics); },
                         label, Error::Unsupported);
    }
    const auto t_obj = table.primitive(0x1c);
    const auto is_cmp = target_svc == Service::AddressLessThan || target_svc == Service::AddressGreaterThan;
    const auto check_reject = [&](const prepare::CallPlan& tampered, Id caller_id, const ManagedSite& bad_site,
                                  const char* detail) {
        rejects_stage8([&] { validate_restricted_site(table, caller_id, bad_site); }, detail);
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(tampered, statics); }, detail, Error::Unsupported);
    };

    auto plan = original_plan;
    for (auto& m : plan.methods) {
        for (std::size_t site_idx = 0; site_idx < m.checked.sites.size(); ++site_idx) {
            auto& site = m.checked.sites[site_idx];
            if (site.binding.service != static_cast<Id>(target_svc)) continue;
            found = true;
            const auto saved = site;

            // DEFECT-W12-3-1: reserve_restricted_site must charge exact 2 * 3 * il_bytes
            {
                const auto def = table.method(m.id).definition;
                const Id il_size = table.scope().image(def.image).body(def.token).il.size;
                const Id expected_charge = 2u * 3u * il_size;
                check(expected_charge > 0, "non-empty caller IL for scan budget test");
                Id budget = expected_charge - 1u;
                rejects_stage8([&] { reserve_restricted_site(table, m.id, site, budget); },
                               "reserve_restricted_site budget - 1 must fail", Error::LimitExceeded);
                budget = expected_charge;
                reserve_restricted_site(table, m.id, site, budget);
                check(budget == 0, "reserve_restricted_site must consume exact 2 * 3 * il_size");
            }

            // DEFECT-W12-3-1: shifted site.il_offset (even keeping ins.il_offset synced!) fails call_operand
            auto set_synced_offset = [&](Id new_off) {
                site.il_offset = new_off;
                for (auto& ins : m.checked.instructions) {
                    if (ins.op == ir::Op::Managed && ins.y == site_idx) {
                        ins.il_offset = new_off;
                    }
                }
            };
            set_synced_offset(saved.il_offset + 1u);
            check_reject(plan, m.id, site, "shifted il_offset (+1)");
            set_synced_offset(saved.il_offset + 2u);
            check_reject(plan, m.id, site, "shifted il_offset (+2)");
            if (saved.il_offset != 0) {
                site.il_offset = 0;
                rejects_stage8([&] { validate_restricted_site(table, m.id, site); }, "shifted il_offset (0)");
            }
            set_synced_offset(saved.il_offset);
            site = saved;

            // Missing all roots (validate_restricted_site rejects Unsupported; compile_calls rejects)
            site.roots.clear();
            rejects_stage8([&] { validate_restricted_site(table, m.id, site); }, "missing all roots");
            {
                vm::StaticState statics;
                bool rejected = false;
                try {
                    (void)runtime::compile_calls(plan, statics);
                } catch (const Failure& f) {
                    rejected = (f.code == Error::Unsupported || f.code == Error::InternalError) && f.steps == 0;
                }
                check(rejected, "missing all roots at compile_calls");
            }
            site = saved;

            // Missing left (arg0) root only
            site.roots.erase(std::remove_if(site.roots.begin(), site.roots.end(),
                [&](const ir::Root& r) { return r.slot == site.source; }), site.roots.end());
            check_reject(plan, m.id, site, "missing arg0 root");
            site = saved;

            if (is_cmp) {
                // Missing right (arg1) root only
                site.roots.erase(std::remove_if(site.roots.begin(), site.roots.end(),
                    [&](const ir::Root& r) { return r.slot == site.source + 1; }), site.roots.end());
                check_reject(plan, m.id, site, "missing arg1 root");
                site = saved;

                // Wrong root kind at arg1
                for (auto& r : site.roots) {
                    if (r.slot == site.source + 1) r.value = {Kind::Ref, t_obj};
                }
                check_reject(plan, m.id, site, "wrong arg1 root type");
                site = saved;
            } else {
                // Stray root on integer offset slot (arg1) of SubtractByRef*
                site.roots.push_back({site.source + 1, site.binding.parameters[0]});
                check_reject(plan, m.id, site, "stray root on offset slot");
                site = saved;
            }

            // Wrong root kind at arg0
            for (auto& r : site.roots) {
                if (r.slot == site.source) r.value = {Kind::Ref, t_obj};
            }
            check_reject(plan, m.id, site, "wrong arg0 root type");
            site = saved;

            // Forged readonly_byref on root
            for (auto& r : site.roots) {
                if (r.slot == site.source) r.value.readonly_byref = true;
            }
            check_reject(plan, m.id, site, "forged readonly root");
            site = saved;

            // Duplicate root at arg0
            site.roots.push_back({site.source, site.binding.parameters[0]});
            rejects_stage8([&] { validate_restricted_site(table, m.id, site); }, "duplicate root");
            site = saved;

            // result != binding.value
            site.result = {Kind::Ref, t_obj};
            check_reject(plan, m.id, site, "result != binding.value");
            site = saved;

            // source != destination
            site.destination = site.source + 1;
            check_reject(plan, m.id, site, "source != destination");
            site = saved;

            // binding.symbol == 0
            site.binding.symbol = 0;
            check_reject(plan, m.id, site, "symbol == 0");
            site = saved;

            // Stray static_call flag
            site.binding.writes_last_argument = true;
            check_reject(plan, m.id, site, "stray writes_last_argument flag");
            site = saved;

            // Mismatched service vs symbol
            site.binding.service = static_cast<Id>(
                target_svc == Service::AddressLessThan ? Service::AddressGreaterThan
                : target_svc == Service::AddressGreaterThan ? Service::AddressLessThan
                : target_svc == Service::SubtractByRefInt32 ? Service::SubtractByRefNativeInt
                : Service::SubtractByRefInt32);
            check_reject(plan, m.id, site, "mismatched service/symbol");
            site = saved;

            // Mismatched caller definition at compile_calls
            const auto saved_def = m.definition;
            m.definition.token ^= 1u;
            {
                vm::StaticState statics;
                rejects_any_step([&] { (void)runtime::compile_calls(plan, statics); },
                                 "mismatched caller definition", Error::Unsupported);
            }
            m.definition = saved_def;
            break;
        }
        if (found) break;
    }
    check(found, label);
}

void verify_live_e2e_and_tamper(const loader::FrameworkInput& core) {
    const SyntheticImage syn(core.image());
    const metadata::CliImage user_img(view(syn.pe));
    const types::BindingScope scope({&core.image(), &user_img}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    // 1. All 5 final14-surface Reverse entries (+ odd length + string[] ref array) under normal + GC stress!
    const int full_rev[4] = {40, 30, 20, 10};
    const int rng_rev[4] = {10, 30, 20, 40};
    for (bool gc : {false, true}) {
        for (int i = 0; i < 4; ++i) {
            check(run_i32(table, layouts, table.entry({1, syn.m_memext_reverse_int}), i, gc, !gc && i == 0) == full_rev[i],
                  "S01167 MemoryExtensions.Reverse<int>");
            check(run_i32(table, layouts, table.entry({1, syn.m_array_reverse_gen}), i, gc, !gc && i == 0) == full_rev[i],
                  "S00676 Array.Reverse<int>(int[])");
            check(run_i32(table, layouts, table.entry({1, syn.m_array_reverse_gen_range}), i, gc, !gc && i == 0) == rng_rev[i],
                  "S00629 Array.Reverse<int>(int[], int, int)");
            check(run_i32(table, layouts, table.entry({1, syn.m_array_reverse_arr}), i, gc, !gc && i == 0) == full_rev[i],
                  "S00628 Array.Reverse(Array)");
            check(run_i32(table, layouts, table.entry({1, syn.m_array_reverse_arr_range}), i, gc, !gc && i == 0) == rng_rev[i],
                  "S00565 Array.Reverse(Array, int, int)");
            check(run_i32(table, layouts, table.entry({1, syn.m_memext_reverse_str}), i, gc) == (4 - i),
                  "MemoryExtensions.Reverse<string> under GC stress");
        }
        for (int i = 0; i < 5; ++i) {
            check(run_i32(table, layouts, table.entry({1, syn.m_memext_reverse_odd}), i, gc) == (5 - i),
                  "MemoryExtensions.Reverse<int> odd length");
        }
    }

    // 2. Direct user Unsafe.Subtract (int, nint, nuint) + overflow/underflow E2E
    for (int d = 0; d < 4; ++d) {
        const int want = (4 - d) * 10;
        check(run_i32(table, layouts, table.entry({1, syn.m_sub_int}), d, true, d == 1) == want, "SubInt");
        check(run_i32(table, layouts, table.entry({1, syn.m_sub_nint}), d, true, d == 1) == want, "SubNint");
        check(run_i32(table, layouts, table.entry({1, syn.m_sub_nuint}), d, true, d == 1) == want, "SubNuint");
    }
    rejects_any_step([&] { (void)run_i32(table, layouts, table.entry({1, syn.m_sub_int_min_ovf}), 0); },
                     "E2E Subtract INT32_MIN overflow", Error::Unsupported);
    rejects_any_step([&] { (void)run_i32(table, layouts, table.entry({1, syn.m_sub_nuint_max_ovf}), 0); },
                     "E2E Subtract nuint MAX overflow", Error::Unsupported);
    rejects_any_step([&] { (void)run_i32(table, layouts, table.entry({1, syn.m_sub_underflow}), 0); },
                     "E2E Subtract before start underflow", Error::BadArgument);
    rejects_any_step([&] { (void)run_i32(table, layouts, table.entry({1, syn.m_sub_ldelema_reject}), 0); },
                     "E2E Subtract cannot escape single-element ldelema window", Error::BadArgument);

    // 3. Borrow provenance through Unsafe.Subtract (valid arg propagation + Stage-8 local escape rejection)
    check(run_i32(table, layouts, table.entry({1, syn.m_sub_arg_int_caller}), 2, true) == 20, "SubArgIntCaller");
    check(run_i32(table, layouts, table.entry({1, syn.m_sub_arg_nint_caller}), 2, true) == 20, "SubArgNintCaller");
    check(run_i32(table, layouts, table.entry({1, syn.m_sub_arg_nuint_caller}), 2, true) == 20, "SubArgNuintCaller");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_escape_local_sub_int})); },
                   "local escape via Unsafe.Subtract(int)");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_escape_local_sub_nint})); },
                   "local escape via Unsafe.Subtract(nint)");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_escape_local_sub_nuint})); },
                   "local escape via Unsafe.Subtract(nuint)");
    rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_escape_transitive_sub_int})); },
                   "transitive local escape via SubArgInt");

    // 4. Direct user Unsafe.IsAddress{Less,Greater}Than[OrEqualTo]: same-root + GC stress + disjoint fail-closed!
    //    bit0=LT, bit1=GT, bit2=LE, bit3=GE against index 1
    for (bool gc : {false, true}) {
        check(run_i32(table, layouts, table.entry({1, syn.m_cmp_same_root}), 0, gc, !gc) == (1 | 4),
              "idx 0 vs 1: LT+LE");
        check(run_i32(table, layouts, table.entry({1, syn.m_cmp_same_root}), 1, gc) == (4 | 8),
              "idx 1 vs 1: LE+GE");
        check(run_i32(table, layouts, table.entry({1, syn.m_cmp_same_root}), 2, gc) == (2 | 8),
              "idx 2 vs 1: GT+GE");
        check(run_i32(table, layouts, table.entry({1, syn.m_cmp_same_root_str}), 0, gc) == 1,
              "string[] idx 0 < 1");
        check(run_i32(table, layouts, table.entry({1, syn.m_cmp_same_root_str}), 1, gc) == 0,
              "string[] idx 1 == 1");
        check(run_i32(table, layouts, table.entry({1, syn.m_cmp_same_root_str}), 2, gc) == 2,
              "string[] idx 2 > 1");
    }
    for (U32 bad_tok : {syn.m_cmp_disjoint_lt, syn.m_cmp_disjoint_gt,
                        syn.m_cmp_disjoint_le, syn.m_cmp_disjoint_ge,
                        syn.m_cmp_disjoint_locals}) {
        rejects_any_step([&] { (void)run_i32(table, layouts, table.entry({1, bad_tok}), 0); },
                         "disjoint root address ordering must fail closed", Error::Unsupported);
    }

    // 5. Full publication-time tamper matrix across ALL 5 new services!
    const auto rev_plan = prepare::plan_managed(table, table.entry({1, syn.m_memext_reverse_int}));
    verify_tamper_matrix(table, rev_plan, Service::SubtractByRefInt32, "tamper SubtractByRefInt32");
    verify_tamper_matrix(table, rev_plan, Service::AddressLessThan, "tamper AddressLessThan");
    verify_tamper_matrix(table, prepare::plan_managed(table, table.entry({1, syn.m_sub_nint})),
                         Service::SubtractByRefNativeInt, "tamper SubtractByRefNativeInt");
    verify_tamper_matrix(table, prepare::plan_managed(table, table.entry({1, syn.m_sub_nuint})),
                         Service::SubtractByRefNativeUInt, "tamper SubtractByRefNativeUInt");
    verify_tamper_matrix(table, prepare::plan_managed(table, table.entry({1, syn.m_cmp_same_root})),
                         Service::AddressGreaterThan, "tamper AddressGreaterThan");

    // 6. DEFECT-W12-3-1: Exact PoC-1A and PoC-1B forged CallPlan rejections!
    {
        const auto core_idx = scope.core_library().value();
        const auto& core_img = scope.image(core_idx);
        const auto unsafe_tok = scope.find_type(core_idx, "System.Runtime.CompilerServices", "Unsafe").token;
        const auto unsafe_owner = table.bind_type_in(table.module_type(core_idx), unsafe_tok);
        const auto t_i32 = table.primitive(0x08);
        const Id tok_lt = find_method(core_img, unsafe_tok, "IsAddressLessThan", "10010202101e00101e00");
        const Id tok_gt = find_method(core_img, unsafe_tok, "IsAddressGreaterThan", "10010202101e00101e00");
        const Id tok_sub_i32 = find_method(core_img, unsafe_tok, "Subtract", "100102101e00101e0008");
        const Id tok_sub_nint = find_method(core_img, unsafe_tok, "Subtract", "100102101e00101e0018");
        const Id tok_sub_nuint = find_method(core_img, unsafe_tok, "Subtract", "100102101e00101e0019");

        const auto forge_and_verify_rejected = [&](U32 caller_tok, U32 callee_tok,
                                                   Id forged_unsafe_tok, Service forged_svc,
                                                   const char* detail) {
            auto forged_plan = prepare::plan_managed(table, table.entry({1, caller_tok}));
            const auto forged_sym = table.instantiate_method(unsafe_owner, forged_unsafe_tok, {t_i32});
            bool patched = false;
            for (auto& m : forged_plan.methods) {
                if (m.definition.image != 1 || m.definition.token != caller_tok) continue;
                for (auto& site : m.checked.sites) {
                    if (site.op != ManagedOp::Call || !site.binding.symbol) continue;
                    const auto target_def = table.method(site.binding.symbol).definition;
                    if (target_def.image != 1 || target_def.token != callee_tok) continue;
                    site.binding.symbol = forged_sym;
                    site.binding.service = static_cast<Id>(forged_svc);
                    rejects_stage8([&] { validate_restricted_site(table, m.id, site); }, detail);
                    patched = true;
                    break;
                }
            }
            check(patched, detail);
            vm::StaticState statics;
            rejects_any_step([&] { (void)runtime::compile_calls(forged_plan, statics); },
                             detail, Error::Unsupported);
        };

        // PoC-1A: HarmlessBool(ref int, ref int) forged to IsAddress{Less,Greater}Than<int>
        forge_and_verify_rejected(syn.m_call_harmless_bool, syn.m_harmless_bool,
                                  tok_lt, Service::AddressLessThan,
                                  "PoC-1A forged HarmlessBool -> AddressLessThan");
        forge_and_verify_rejected(syn.m_call_harmless_bool, syn.m_harmless_bool,
                                  tok_gt, Service::AddressGreaterThan,
                                  "PoC-1A forged HarmlessBool -> AddressGreaterThan");
        // PoC-1B: HarmlessRef*(ref int, int/nint/nuint) forged to SubtractByRef{Int32,NativeInt,NativeUInt}
        forge_and_verify_rejected(syn.m_call_harmless_ref_i32, syn.m_harmless_ref_i32,
                                  tok_sub_i32, Service::SubtractByRefInt32,
                                  "PoC-1B forged HarmlessRefInt -> SubtractByRefInt32");
        forge_and_verify_rejected(syn.m_call_harmless_ref_nint, syn.m_harmless_ref_nint,
                                  tok_sub_nint, Service::SubtractByRefNativeInt,
                                  "PoC-1B forged HarmlessRefNint -> SubtractByRefNativeInt");
        forge_and_verify_rejected(syn.m_call_harmless_ref_nuint, syn.m_harmless_ref_nuint,
                                  tok_sub_nuint, Service::SubtractByRefNativeUInt,
                                  "PoC-1B forged HarmlessRefNuint -> SubtractByRefNativeUInt");
    }

    // 7. DEFECT-W12-3-2: ByRefLike (C# 14 `allows ref struct`) Stage-8 rejection + defense-in-depth!
    for (U32 bad_byref_like_entry : {syn.m_sub_span_i32, syn.m_sub_span_nint, syn.m_sub_span_nuint,
                                     syn.m_add_span_i32, syn.m_add_span_nint, syn.m_add_span_nuint,
                                     syn.m_sub_myrefstruct_i32, syn.m_add_myrefstruct_i32,
                                     syn.m_sub_span_return_caller}) {
        rejects_stage8([&] { (void)prepare::plan_managed(table, table.entry({1, bad_byref_like_entry})); },
                       "ByRefLike Unsafe Subtract/Add must reject at Stage 8 (steps=0)",
                       Error::Unsupported, "non-byref-like");
    }
    // Positive control: IsAddressLessThan<Span<int>> on same-root local does not compute element stride
    check(run_i32(table, layouts, table.entry({1, syn.m_cmp_span_same_root}), 0, true, true) == 0,
          "same-root IsAddressLessThan<Span<int>> returns false");
    // Direct validate_restricted_site check on genuine IL offset for Subtract<Span<int>>:
    // call_operand matches the real MethodSpec in SubSpanInt, proving is_byref_like rejects independently!
    {
        const auto core_idx = scope.core_library().value();
        const auto& core_img = scope.image(core_idx);
        const auto unsafe_tok = scope.find_type(core_idx, "System.Runtime.CompilerServices", "Unsafe").token;
        const auto unsafe_owner = table.bind_type_in(table.module_type(core_idx), unsafe_tok);
        const auto t_i32 = table.primitive(0x08);
        const Id tok_sub_i32 = find_method(core_img, unsafe_tok, "Subtract", "100102101e00101e0008");
        const auto core_ctx = table.instantiate_method(unsafe_owner, tok_sub_i32, {t_i32});
        const auto t_span_i32 = table.construct_unary(
            table.bind_type_token(core_ctx,
                                  scope.find_type(core_idx, "System", "Span`1").token),
            t_i32);
        const auto caller_id = table.entry({1, syn.m_sub_span_i32});
        const auto sym = table.instantiate_method(unsafe_owner, tok_sub_i32, {t_span_i32});
        ManagedSite crafted{};
        crafted.op = ManagedOp::Call;
        crafted.il_offset = syn.m_sub_span_i32_call_il;
        crafted.count = 2;
        crafted.source = 2;
        crafted.destination = 2;
        crafted.result = {Kind::ByRef, t_span_i32};
        crafted.binding = {sym, {}, crafted.result,
                           {{Kind::ByRef, t_span_i32}, {Kind::I32, t_i32}},
                           static_cast<Id>(Service::SubtractByRefInt32)};
        crafted.roots.push_back({crafted.source, {Kind::ByRef, t_span_i32}});
        rejects_stage8([&] { validate_restricted_site(table, caller_id, crafted); },
                       "validate_restricted_site must reject SubtractByRefInt32<Span<int>> even with valid IL");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: kernel_unsafe_address_ops <System.Private.CoreLib.dll>");
        const auto core_bytes = read_file(argv[1]);
        const loader::FrameworkInput core_fw(view(core_bytes), "win-x64", loader::FrameworkRole::CoreLib);
        const types::BindingScope scope({&core_fw.image()}, {&core_fw});
        const auto core = scope.core_library().value();

        verify_catalog_and_runtime_units(scope, core);
        verify_live_e2e_and_tamper(core_fw);

        std::printf("Unsafe.Subtract* + IsAddress{Less,Greater}Than[OrEqualTo] + Reverse* verified!\n");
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
