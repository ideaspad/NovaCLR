#include "base/kernel.h"
#include "interp/slot_code.h"

#include <cstdio>
#include <cstdlib>

namespace {

using novaclr::interp::decode;
using novaclr::interp::encode;
using novaclr::interp::pc_for_il;
using novaclr::interp::SlotCode;
using novaclr::interp::verify_encoding;
using novaclr::ir::CheckedMethod;
using novaclr::ir::Op;
using std::uint32_t;

void require(bool ok, const char* description) {
    if (!ok) {
        std::fprintf(stderr, "encoding test failed: %s\n", description);
        std::exit(1);
    }
}

template<class Action>
void expect_rejection(Action action, uint32_t il) {
    try {
        action();
    } catch (const novaclr::Failure& failure) {
        require(failure.code == novaclr::Error::InternalError, "encoding error classification");
        require(failure.il_offset == il, "first mismatched IL location");
        return;
    }
    require(false, "corrupt slot artifact was accepted");
}

// Synthetic checked instructions isolate physical layout from IL decoding.
// Use distinct IL offsets so an instruction number cannot stand in for one.
CheckedMethod make_body(uint32_t count) {
    CheckedMethod method;
    method.argument_count = 1;
    method.slot_count = 1;
    method.instructions.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        method.instructions.push_back({Op::Nop, 0, 0, 0, 3 * i});
    }
    method.instructions.back() = {Op::Ret, 0, 0, 0, 3 * (count - 1)};
    return method;
}

void test_forward_limits() {
    for (uint32_t delta : {32767u, 32768u}) {
        auto method = make_body(delta + 2);
        method.instructions[0] = {Op::Brtrue, 0, 0, delta + 1, 0};
        const SlotCode code = encode(method);
        const auto branch = decode(code, 0);
        const uint32_t length = delta == 32767 ? 1u : 2u;
        require(branch.next == length && branch.z == length + delta, "forward limit");
        require(code.il_offsets[branch.z] == 3 * (delta + 1), "forward target IL");
        const auto bits = length == 1 ? code.units[0] >> 48 : code.units[1] >> 32;
        require(bits == delta, "forward displacement from next unit");
    }
}

void test_backward_limits() {
    for (uint32_t distance : {32768u, 32769u}) {
        auto method = make_body(distance + 1);
        const uint32_t index = distance - 1;
        method.instructions[index] = {Op::Brtrue, 0, 0, 0, 3 * index};
        const SlotCode code = encode(method);
        const auto branch = decode(code, index);
        const bool short_form = distance == 32768;
        require(branch.next == index + (short_form ? 1u : 2u) && branch.z == 0, "backward limit");
        // Expanding the source itself moves the next PC one unit farther.
        if (short_form) {
            require((code.units[index] >> 48) == 0x8000, "encoded -32768");
            method.slot_count = 65537;
            method.instructions[index].x = 65536;
            const auto wide = encode(method);
            require((wide.units[index + 1] >> 32) == 0xffff7fffu, "encoded -32769");
        } else {
            require((code.units[index + 1] >> 32) == 0xffff7ffeu, "recompute after widening");
        }
    }
}

void test_wide_integer_operations() {
    for (const auto op : {Op::Bge64, Op::Bgt64, Op::Ble64, Op::Blt64}) {
        auto method = make_body(4);
        method.slot_count = 65537;
        method.instructions[0] = {op, 1, 2, 3, 0};
        method.instructions[1] = {Op::Move, 65536, 0, 0, 3};
        method.instructions[2] = {op, 65536, 1, 0, 6};
        const auto code = encode(method);
        const auto forward = decode(code, 0), backward = decode(code, 3);
        require(forward.op == op && forward.z == 5 && backward.op == op && backward.z == 0,
                "signed 64-bit branches must relocate across wide records");
        require((code.units[0] >> 48) == 4 && (code.units[4] >> 32) == 0xfffffffbu,
                "signed 64-bit branch displacements");
    }
    for (const auto op : {Op::Cgt64, Op::Clt64, Op::Shl64, Op::Shr64, Op::ShrUn64,
                          Op::AddNativeI32, Op::SubNativeI32, Op::RemUn64}) {
        auto method = make_body(2);
        method.slot_count = 65537;
        method.instructions[0] = {op, 0, 1, 65536, 0};
        const auto code = encode(method);
        const auto compare = decode(code, 0);
        require(compare.op == op && compare.z == 65536 && compare.next == 2,
                "64-bit binary operand interpreted as branch");
    }
}

void test_cascade() {
    auto method = make_body(32771);
    // B overflows first. Its extra unit pushes A from +32767 to +32768.
    method.instructions[0] = {Op::Brtrue, 0, 0, 32768, 0};
    method.instructions[1] = {Op::Brfalse, 0, 0, 32770, 3};
    const SlotCode code = encode(method);
    require(code.units.size() == 32773, "exactly two branches widened");
    const auto a = decode(code, 0), b = decode(code, 2);
    require(a.next == 2 && a.z == 32770 && b.next == 4 && b.z == 32772, "cascade targets");
    require(code.il_offsets[1] == novaclr::unknown_offset &&
            code.il_offsets[3] == novaclr::unknown_offset, "wide tails have no IL position");
}

void test_bounded_relaxation() {
    // Each span includes the next branch, but ends at (and excludes the
    // length of) the one after it. Only the last branch starts out too far.
    constexpr uint32_t stride = 16384, last = 17 * stride;
    constexpr uint32_t end = last + 2 * stride + 1;
    auto method = make_body(end + 2);
    for (uint32_t i = 0; i <= last; i += stride) {
        const uint32_t target = i == last ? end : i + 2 * stride;
        method.instructions[i] = {Op::Brtrue, 0, 0, target, 3 * i};
    }
    // The work cap forces even this independent, zero-distance jump wide.
    method.instructions[end] = {Op::Br, 0, 0, end + 1, 3 * end};
    const auto code = encode(method);
    require(code.units.size() == method.instructions.size() + 19, "bounded relaxation fallback");
    const auto last_jump = decode(code, end + 18);
    require(last_jump.z == end + 20 && last_jump.next == last_jump.z, "fallback displacement");
}

void test_index_and_constant_limits() {
    auto method = make_body(7);
    method.slot_count = 65537;
    method.instructions[0] = {Op::Move, 65535, 0, 0, 0};
    method.instructions[1] = {Op::Move, 65536, 65535, 0, 3};
    method.instructions[2] = {Op::ConstI32, 0, 0xffff8000u, 0, 6};
    method.instructions[3] = {Op::ConstI32, 0, 32767, 0, 9};
    method.instructions[4] = {Op::ConstI32, 0, 0xffff7fffu, 0, 12};
    method.instructions[5] = {Op::ConstI32, 0, 32768, 0, 15};
    const auto code = encode(method);
    require(decode(code, 0).next == 1 && decode(code, 1).next == 3, "slot index 65535/65536");
    require((code.units[1] >> 32) == 65536 && code.units[2] == 65535, "wide operand order");
    require(code.constants.size() == 2 && code.constants[0] == 0xffff7fffu &&
            code.constants[1] == 32768, "large constants preserve raw bits");
    require(decode(code, 3).y == 0xffff8000u && decode(code, 4).y == 32767, "signed immediate");

    auto many = make_body(65538);
    for (uint32_t i = 0; i <= 65536; ++i) {
        many.instructions[i] = {Op::ConstI32, 0, 0x80000000u + i, 0, 3 * i};
    }
    const auto pooled = encode(many);
    require(decode(pooled, 65535).next == 65536 && decode(pooled, 65536).next == 65538,
            "pool index 65535/65536");
    require(decode(pooled, 65536).y == 0x80010000u, "wide pool lookup");

    auto repeated = make_body(3);
    repeated.instructions[0] = {Op::ConstI32, 0, 50000, 0, 0};
    repeated.instructions[1] = {Op::ConstI32, 0, 50000, 0, 3};
    auto aliased = encode(repeated);
    aliased.units[1] = aliased.units[0];
    expect_rejection([&] { verify_encoding(repeated, aliased); }, 3);
}

void test_single_unit_layout() {
    auto method = make_body(32768);
    method.slot_count = 65537;
    method.instructions.front() = {Op::Brtrue, 0, 0, 32767, 0};
    method.instructions.back() = {Op::Br, 0, 0, 0, 3 * 32767};
    const auto code = encode(method);
    require(code.units.size() == 32768 && decode(code, 0).z == 32767 &&
            decode(code, 32767).z == 0, "single-unit backward endpoint");

    // Equal word and instruction counts alone do not certify any boundary.
    auto broken = code;
    broken.units[32766] |= 0x8000u;
    expect_rejection([&] { verify_encoding(method, broken); }, 3 * 32767);
    broken = code;
    broken.units.back() ^= std::uint64_t{1} << 48;
    expect_rejection([&] { verify_encoding(method, broken); }, 3 * 32767);

    // One wide operand near the end makes the final backward jump widen too.
    method.instructions[32766] = {Op::Move, 65536, 0, 0, 3 * 32766};
    const auto wide = encode(method);
    require(wide.units.size() == 32770 && decode(wide, 0).z == 32768 &&
            decode(wide, 32768).z == 0 && decode(wide, 32768).next == 32770,
            "wide operand invalidates single-unit bounds");
}

void test_bad_artifacts() {
    auto method = make_body(4);
    method.slot_count = 65537;
    method.instructions[0] = {Op::Brfalse, 0, 0, 3, 0};
    method.instructions[1] = {Op::ConstI32, 0, 0x80000000u, 0, 3};
    method.instructions[2] = {Op::Move, 65536, 0, 0, 6};
    method.instructions[3] = {Op::Ret, 65536, 0, 0, 9};
    const auto pristine = encode(method);
    auto broken = pristine;
    const auto reject = [&](uint32_t il) {
        expect_rejection([&] { verify_encoding(method, broken); }, il);
        broken = pristine;
    };
    broken.units[0] -= std::uint64_t{1} << 48; // Next PC 1 plus two units lands in a wide tail.
    reject(0);
    broken.units[0] -= std::uint64_t{2} << 48; // A legal header, but the wrong target.
    reject(0);
    broken.units[1] |= std::uint64_t{1} << 32;
    reject(3);
    broken.constants[0] ^= 1;
    reject(3);
    broken.units[2] |= 0x10000u;
    reject(6);
    broken.units[3] = 65537;
    reject(6);
    broken.il_offsets[3] = 6;
    reject(6);
    broken.il_offsets[4] = 90;
    reject(9);
    broken.units.pop_back();
    broken.il_offsets.pop_back();
    reject(9);
    broken.units[0] |= 0x7000;
    reject(0);
    broken.argument_count = 0;
    reject(0);
    verify_encoding(method, pristine);

    method.instructions[0].z = 4;
    expect_rejection([&] { encode(method); }, 0);
    method.instructions[0].z = 3;
    method.instructions[2].y = method.slot_count;
    expect_rejection([&] { encode(method); }, 6);
}

void test_static_calls_and_fields() {
    auto method = make_body(5);
    method.slot_count = 2;
    method.instructions[0] = {Op::LoadStatic, 1, 65535, 0, 0};
    method.instructions[1] = {Op::Call, 0, 65536, 2, 3};
    method.instructions[2] = {Op::StoreStatic, 0, UINT32_MAX, 0, 6};
    method.instructions[3] = {Op::Call, 2, 7, 0, 9};
    const auto code = encode(method);
    const auto load = decode(code, 0);
    const auto call = decode(code, 1);
    const auto store = decode(code, 3);
    const auto notify = decode(code, 5);
    require(load.op == Op::LoadStatic && load.x == 1 && load.y == 65535 && load.next == 1,
            "narrow static load");
    require(call.op == Op::Call && call.x == 0 && call.y == 65536 && call.z == 2 && call.next == 3,
            "wide direct call id and raw argument count");
    require(store.op == Op::StoreStatic && store.y == UINT32_MAX && store.next == 5,
            "wide static store");
    require(notify.op == Op::Call && notify.x == 2 && notify.y == 7 && notify.z == 0,
            "zero arguments and no result need no frame storage");
    require(code.constants.empty() && code.returns_value, "method ids are not literals");
    auto broken = code;
    broken.units[2] ^= 1;
    expect_rejection([&] { verify_encoding(method, broken); }, 3);
    broken = code;
    broken.units[4] ^= 1;
    expect_rejection([&] { verify_encoding(method, broken); }, 6);
    method.instructions[1].x = 1;
    expect_rejection([&] { encode(method); }, 3);
    method.instructions[1].x = UINT32_MAX;
    expect_rejection([&] { encode(method); }, 3);
    method.instructions[1].x = 0;
    method.instructions[2].z = 1;
    expect_rejection([&] { encode(method); }, 6);
}

void test_void_method() {
    CheckedMethod method;
    method.returns_value = false;
    method.instructions = {{Op::Call, 0, 0, 0, 0}, {Op::RetVoid, 0, 0, 0, 5}};
    auto code = encode(method);
    require(!code.returns_value && decode(code, 1).op == Op::RetVoid, "void method");
    code.returns_value = true;
    expect_rejection([&] { verify_encoding(method, code); }, 0);
    method.returns_value = true;
    expect_rejection([&] { encode(method); }, 5);
    method.returns_value = false;
    method.slot_count = 1;
    method.instructions[1].op = Op::Ret;
    expect_rejection([&] { encode(method); }, 5);
}

void test_exact_resume_positions() {
    // Exhaustively combine short and wide records so binary search can land
    // on a header, a tail, or the upper end of the method.
    for (uint32_t mask = 0; mask < 256; ++mask) {
        auto method = make_body(9);
        method.slot_count = 65537;
        for (uint32_t i = 0; i < 8; ++i) {
            if (mask & (1u << i)) {
                method.instructions[i] = {Op::Move, 65536, 0, 0, 3 * i};
            }
        }
        const auto code = encode(method);
        uint32_t pc = 0;
        for (uint32_t i = 0; i < 9; ++i) {
            require(pc_for_il(code, 3 * i) == pc, "exact IL to unit lookup");
            pc += (mask & (1u << i)) ? 2u : 1u;
        }
        expect_rejection([&] { pc_for_il(code, 10); }, 10);
        expect_rejection([&] { pc_for_il(code, 25); }, 25);
    }
    auto duplicate = make_body(2);
    duplicate.instructions.back().il_offset = 0;
    expect_rejection([&] { encode(duplicate); }, 0);
}

void test_frame_replacement() {
    using namespace novaclr::ir;
    using T = CallTransfer;
    const ValueType i32{Kind::I32, 8};
    for (const auto transfer : {T::Jump, T::Tail}) {
        for (const bool returns : {false, true}) {
            CheckedMethod method;
            method.argument_count = 2;
            method.slot_count = 4;
            method.returns_value = returns;
            ManagedSite stop{};
            stop.op = ManagedOp::Break;
            stop.il_offset = 0;
            ManagedSite site{};
            site.op = ManagedOp::Call;
            site.il_offset = 1;
            site.source = transfer == T::Jump ? 0u : 2u;
            site.count = 2;
            site.binding.symbol = 87;
            site.binding.transfer = transfer;
            site.binding.parameters = {i32, i32};
            if (returns) {
                site.binding.value = i32;
                if (transfer == T::Tail) {
                    site.result = i32;
                    site.destination = site.source;
                }
            }
            method.sites = {stop, site};
            method.instructions = {{Op::Managed, 0, 0, 0, 0}, {Op::Managed, site.source, 1, 2, 1}};
            if (transfer == T::Tail) {
                method.instructions.push_back({returns ? Op::Ret : Op::RetVoid, site.destination, 0, 0, 8});
            }
            const auto code = encode(method);
            require(code.sites == method.sites && decode(code, 0).next == 1 &&
                    decode(code, 1).y == 1, "break record or frame replacement metadata lost");
            auto bad = code;
            const auto corrupt = [&](uint32_t il) {
                expect_rejection([&] { verify_encoding(method, bad); }, il);
                bad = code;
            };
            bad.sites[0].op = ManagedOp::Null;
            corrupt(0);
            bad.sites[1].binding.transfer = T::Normal;
            corrupt(1);
            bad.sites[1].binding.symbol++;
            corrupt(1);
            bad.sites[1].binding.parameters[1].type++;
            corrupt(1);
            auto& current = method.sites[1];
            const auto invalid = [&](uint32_t il = 1) {
                expect_rejection([&] { encode(method); }, il);
                method.sites[0] = stop;
                current = site;
            };
            method.sites[0].binding.symbol = 7;
            invalid(0);
            current.binding.transfer = static_cast<T>(255);
            invalid();
            current.op = ManagedOp::CallVirt;
            invalid();
            current.binding.symbol = 0;
            invalid();
            current.binding.service = 1;
            invalid();
            method.regions = {{2, 0, 1, 1, 5, 0}};
            invalid();
            method.regions.clear();
            current.binding.owner = {Kind::Ref, 31};
            invalid();
            current.binding.parameters.pop_back();
            invalid();
            current.binding.parameters[0] = {Kind::ByRef, 8};
            invalid();
            current.binding.value = returns ? ValueType{} : i32;
            invalid();
            current.roots = {{site.source, {Kind::Ref, 8}}};
            invalid();
            if (transfer == T::Jump) {
                method.argument_count++;
                invalid();
            } else {
                method.instructions.back().il_offset++;
                invalid();
                method.instructions.back().il_offset--;
                method.instructions.back().op = Op::Nop;
                method.instructions.back().x = 0;
                invalid();
            }
        }
    }
}

void test_block_sites() {
    using namespace novaclr::ir;
    using M = ManagedOp;
    for (const auto op : {M::CopyBlock, M::InitBlock, M::CopyObject}) {
        for (const auto first : {1u, 65536u}) {
            const auto object = op == M::CopyObject;
            auto method = make_body(3);
            method.slot_count = first + 3;
            ManagedSite site{};
            site.op = op;
            site.il_offset = 3;
            site.source = first;
            site.count = object ? 2u : 3u;
            site.binding.value = object ? ValueType{Kind::Value, 91} :
                ValueType{first == 1 ? Kind::I32 : Kind::NativeInt, 0};
            site.binding.symbol = object ? 91u : 0u;
            site.binding.unaligned = object ? 0 : 1;
            site.roots = {{0, {Kind::Ref, 9}}, {first, {Kind::ByRef, 91}}};
            if (op != M::InitBlock) {
                site.roots.push_back({first + 1, {Kind::ByRef, 91, true}});
            }
            method.instructions[1] = {Op::Managed, first, 0, site.count, 3};
            method.sites = {site};
            const auto code = encode(method);
            const auto ins = decode(code, 1);
            require(code.sites[ins.y] == site && ins.x == first && ins.z == site.count &&
                    code.il_offsets[ins.next] == 6, "block site, permission or continuation lost");
            auto bad = code;
            bad.sites[0].binding.unaligned = 2;
            expect_rejection([&] { verify_encoding(method, bad); }, 3);
            bad = code;
            bad.sites[0].roots.back().value.readonly_byref ^= true;
            expect_rejection([&] { verify_encoding(method, bad); }, 3);
            auto& changed = method.sites[0];
            const auto invalid = [&] {
                expect_rejection([&] { encode(method); }, 3);
                changed = site;
            };
            changed.binding.unaligned = object ? 1 : 3;
            invalid();
            changed.binding.readonly_element = true;
            invalid();
            changed.binding.symbol++;
            invalid();
            changed.binding.value.kind = object ? Kind::Void : Kind::I64;
            invalid();
            changed.roots[1].value.readonly_byref = true;
            invalid();
            changed.roots.erase(changed.roots.begin() + 1);
            invalid();
            if (op == M::InitBlock) {
                changed.roots.push_back({first + 1, {Kind::ByRef, 91}});
            } else {
                changed.roots.pop_back();
            }
            invalid();
            if (object) {
                changed.roots.back().value.type++;
            } else {
                changed.roots.push_back({first + 2, {Kind::Ref, 91}});
            }
            invalid();
        }
    }
}

void test_controlled_addresses() {
    using namespace novaclr::ir;
    auto method = make_body(4);
    method.slot_count = 3;
    method.instructions[1] = {Op::Managed, 1, 0, 2, 3};
    method.instructions[2] = {Op::Managed, 1, 1, 1, 6};
    ManagedSite address{};
    address.op = ManagedOp::ElementAddress;
    address.source = address.destination = 1;
    address.count = 2;
    address.il_offset = 3;
    address.binding.readonly_element = true;
    address.binding.owner = {Kind::Ref, 57};
    address.binding.value = {Kind::I32, 44};
    address.result = {Kind::ByRef, 44, true};
    address.roots = {{1, address.binding.owner}};
    ManagedSite read{};
    read.op = ManagedOp::LoadIndirect;
    read.binding.owner = address.result;
    read.binding.value = read.result = address.binding.value;
    read.binding.unaligned = 4;
    read.source = read.destination = 1;
    read.count = 1;
    read.il_offset = 6;
    read.roots = {{1, address.result}};
    method.sites = {address, read};
    const auto code = encode(method);
    auto bad = code;
    bad.sites[0].result.readonly_byref = false;
    expect_rejection([&] { verify_encoding(method, bad); }, 3);
    bad = code;
    bad.sites[0].binding.readonly_element = false;
    expect_rejection([&] { verify_encoding(method, bad); }, 3);
    bad = code;
    bad.sites[1].binding.owner.readonly_byref = false;
    expect_rejection([&] { verify_encoding(method, bad); }, 6);
    method.sites[0].result.readonly_byref = false;
    expect_rejection([&] { encode(method); }, 3);
    method.sites[0] = address;
    method.sites[0].binding.unaligned = 1;
    expect_rejection([&] { encode(method); }, 3);
    method.sites[0] = address;
    method.sites[1].result.readonly_byref = true;
    expect_rejection([&] { encode(method); }, 6);
    method.sites[1] = read;
    method.sites[1].op = ManagedOp::StoreIndirect;
    method.sites[1].count = method.instructions[2].z = 2;
    method.sites[1].result = {};
    method.sites[1].destination = 0;
    expect_rejection([&] { encode(method); }, 6);
}

void test_address_sites() {
    using namespace novaclr::ir;
    for (const bool box : {false, true}) {
        auto method = make_body(3);
        method.slot_count = 65537;
        ManagedSite site{};
        site.op = box ? ManagedOp::Unbox : ManagedOp::StaticAddress;
        site.il_offset = 3;
        site.destination = 65536;
        site.binding.value = {Kind::I32, 10};
        site.result = {Kind::ByRef, 10};
        if (box) {
            site.source = site.destination;
            site.count = 1;
            site.binding.symbol = 10;
            site.roots = {{site.source, {Kind::Ref, 7}}};
        } else {
            site.binding.owner = {Kind::Ref, 7};
            site.binding.symbol = 11;
        }
        method.instructions[1] = {Op::Managed, site.source, 0, site.count, site.il_offset};
        method.sites.push_back(site);
        const auto code = encode(method);
        require(code.sites[0] == site, "address site round trip");
        auto& bad = method.sites[0];
        const auto reject = [&] {
            expect_rejection([&] { encode(method); }, site.il_offset);
            bad = site;
        };
        bad.result.type = 9;
        reject();
        bad.binding.service = 1;
        reject();
        bad.binding.symbol = 0;
        reject();
        if (box) {
            bad.roots.clear();
            reject();
            bad.roots[0].value.kind = Kind::ByRef;
            reject();
            bad.binding.value.kind = Kind::Ref;
            reject();
        } else {
            bad.binding.owner = {};
            reject();
        }
    }
}

void test_numeric_sites() {
    using namespace novaclr::ir;
    using N = Numeric;
    // Explicit signatures independent of the production selector tables.
    // Move identical sites across the 16-bit slot boundary to exercise both
    // representations without changing the numeric operation.
    const auto round_trip = [](N numeric, Kind source, Kind result, uint32_t count) {
        for (const uint32_t first : {65535u, 65536u}) {
            auto method = make_body(3);
            method.slot_count = first + 3;
            method.instructions[1] = {Op::Managed, first, 0, count, 3};
            ManagedSite site{};
            site.op = ManagedOp::Numeric;
            site.il_offset = 3;
            site.source = site.destination = first;
            site.count = count;
            site.binding.numeric = numeric;
            site.binding.value = {source, 41};
            site.result = {result, 42};
            site.roots = {{0, {Kind::Ref, 3}}};
            method.sites.push_back(site);
            const auto code = encode(method);
            const auto op = decode(code, 1);
            require(op.op == Op::Managed && op.x == first && op.y == 0 && op.z == count &&
                    code.il_offsets[op.next] == 6 && op.next == (first == 65535 ? 2u : 3u) &&
                    code.sites[0] == site, "lost numeric width, selector or resume position");
            auto bad = code;
            const auto corrupt = [&] {
                expect_rejection([&] { verify_encoding(method, bad); }, 3);
                bad = code;
            };
            bad.sites[0].binding.numeric = numeric == N::Div ? N::DivUn : N::Div;
            corrupt();
            bad.sites[0].binding.value.type++;
            corrupt();
            bad.sites[0].result.type++;
            corrupt();
            bad.sites[0].roots.clear();
            corrupt();

            const auto invalid = [&] {
                expect_rejection([&] { encode(method); }, 3);
                method.sites[0] = site;
                method.instructions[1].z = count;
            };
            auto& changed = method.sites[0];
            changed.binding.numeric = N::None;
            invalid();
            changed.binding.numeric = static_cast<N>(255);
            invalid();
            changed.binding.value.kind = Kind::ByRef;
            invalid();
            changed.result.kind = result == Kind::I64 ? Kind::I32 : Kind::I64;
            invalid();
            changed.count = method.instructions[1].z = count == 1 ? 2u : 1u;
            invalid();
            changed.destination++;
            invalid();
            changed.binding.service = 1;
            invalid();
            changed.op = ManagedOp::Call;
            invalid();
            changed.roots[0].slot = first;
            invalid();
        }
    };
    for (const auto source : {Kind::I32, Kind::I64, Kind::NativeInt}) {
        for (const auto op : {N::Div, N::DivUn, N::Rem, N::RemUn, N::AddOvfUn, N::SubOvfUn, N::MulOvfUn}) {
            round_trip(op, source, source, 2);
        }
    }
    round_trip(N::MulOvfUnNativeI32, Kind::NativeInt, Kind::NativeInt, 2);
    for (const auto bad_source : {Kind::I32, Kind::I64, Kind::F32, Kind::F64}) {
        auto method = make_body(3);
        method.slot_count = 3;
        method.instructions[1] = {Op::Managed, 1, 0, 2, 3};
        ManagedSite site{};
        site.op = ManagedOp::Numeric;
        site.il_offset = 3;
        site.source = site.destination = 1;
        site.count = 2;
        site.binding.numeric = N::MulOvfUnNativeI32;
        site.binding.value = {bad_source, 41};
        site.result = {bad_source, 42};
        method.sites.push_back(site);
        expect_rejection([&] { encode(method); }, 3);
    }
    for (const auto source : {Kind::F32, Kind::F64}) {
        round_trip(N::Ckfinite, source, source, 1);
    }
    for (const auto source : {Kind::I32, Kind::I64, Kind::NativeInt, Kind::F32, Kind::F64}) {
        for (const auto op : {N::ConvOvfI1, N::ConvOvfU1, N::ConvOvfI2, N::ConvOvfU2,
                              N::ConvOvfI4, N::ConvOvfU4, N::ConvOvfI1Un, N::ConvOvfU1Un,
                              N::ConvOvfI2Un, N::ConvOvfU2Un, N::ConvOvfI4Un, N::ConvOvfU4Un}) {
            round_trip(op, source, Kind::I32, 1);
        }
        for (const auto op : {N::ConvOvfI8, N::ConvOvfU8, N::ConvOvfI8Un, N::ConvOvfU8Un}) {
            round_trip(op, source, Kind::I64, 1);
        }
        for (const auto op : {N::ConvOvfI, N::ConvOvfU, N::ConvOvfIUn, N::ConvOvfUUn}) {
            round_trip(op, source, Kind::NativeInt, 1);
        }
    }
}

void test_storage_sites() {
    using namespace novaclr::ir;
    using M = ManagedOp;
    for (const auto op : {M::LoadElement, M::StoreElement, M::LoadIndirect, M::StoreIndirect}) {
        const bool array = op == M::LoadElement || op == M::StoreElement;
        const bool store = op == M::StoreElement || op == M::StoreIndirect;
        for (uint32_t storage : {2u, 3u, 4u, 5u, 6u, 7u}) {
            const uint32_t extension = (storage == 2 || storage == 4 || storage == 5) ? 4u : 6u;
            ManagedSite site{};
            site.op = op;
            site.il_offset = 3;
            site.source = 65536;
            site.count = 1u + (array ? 1u : 0u) + (store ? 1u : 0u);
            site.binding.owner = {array ? Kind::Ref : Kind::ByRef, array ? 19u : storage};
            site.binding.value = {Kind::I32, storage};
            site.roots = {{site.source, site.binding.owner}};
            if (!store) {
                site.result = {Kind::I32, extension};
                site.destination = site.source;
            }
            auto method = make_body(3);
            method.slot_count = site.source + 4;
            method.instructions[1] = {Op::Managed, site.source, 0, site.count, site.il_offset};
            method.sites = {site};
            const auto code = encode(method);
            const auto ins = decode(code, 1);
            require(ins.op == Op::Managed && ins.next == 3 && ins.z == site.count &&
                    code.sites.at(ins.y) == site, "narrow access lost storage or extension type");
            auto bad = code;
            bad.sites[0].binding.value.type ^= 1;
            expect_rejection([&] { verify_encoding(method, bad); }, 3);
            if (!store) {
                bad = code;
                bad.sites[0].result.type ^= 1;
                expect_rejection([&] { verify_encoding(method, bad); }, 3);
            }
            method.sites[0].binding.value.type = 0;
            expect_rejection([&] { encode(method); }, 3);
            method.sites[0] = site;
            method.sites[0].roots.clear();
            expect_rejection([&] { encode(method); }, 3);
            method.sites[0] = site;
            if (array) {
                method.sites[0].roots.push_back({site.source + 1, site.binding.owner});
            } else {
                method.sites[0].roots.front().value.type++;
            }
            expect_rejection([&] { encode(method); }, 3);
            method.sites[0] = site;
            method.sites[0].count = ++method.instructions[1].z;
            expect_rejection([&] { encode(method); }, 3);
        }
    }
}

void test_numeric_literals() {
    for (const auto op : {Op::ConstF32, Op::ConstI64, Op::ConstF64}) {
        for (const auto low : {0u, 0xffffu, 0x10000u, 0x80000000u, UINT32_MAX}) {
            for (const auto high : {0u, 0xffffu, 0x10000u, 0x7ff80000u, UINT32_MAX}) {
                auto method = make_body(2);
                method.instructions[0] = {op, 0, low, high, 0};
                if (op == Op::ConstF32 && high != 0) {
                    expect_rejection([&] { encode(method); }, 0);
                    continue;
                }
                auto code = encode(method);
                const auto ins = decode(code, 0);
                const auto width = low > UINT16_MAX || high > UINT16_MAX ? 2u : 1u;
                require(code.constants.empty() && ins.y == low && ins.z == high &&
                        ins.op == op && ins.next == width, "numeric literal bit loss");
                code.units[width - 1] ^= UINT64_C(1) << 63;
                expect_rejection([&] { verify_encoding(method, code); }, 0);
            }
        }
    }
    for (const auto family : {Op::Div, Op::Rem}) {
        auto method = make_body(2);
        auto code = encode(method);
        code.units[0] = static_cast<uint32_t>(family);
        expect_rejection([&] { verify_encoding(method, code); }, 0);
        method.instructions[0].op = family;
        expect_rejection([&] { encode(method); }, 0);
    }
}

void test_switches() {
    using namespace novaclr::ir;
    using novaclr::interp::switch_target;
    auto method = make_body(5);
    method.slot_count = 65537;
    method.instructions[0] = {Op::Managed, 65536, 0, 1, 0};
    method.instructions[2] = {Op::Managed, 0, 1, 1, 6};
    ManagedSite first{};
    first.op = ManagedOp::Switch;
    first.source = 65536;
    first.count = 1;
    first.switch_targets = {9, 0, 9, 6};
    first.switch_fallthrough = 3;
    ManagedSite empty{};
    empty.op = ManagedOp::Switch;
    empty.il_offset = 6;
    empty.switch_fallthrough = 9;
    empty.count = 1;
    method.sites = {first, empty};
    const auto code = encode(method);
    const auto wide = decode(code, 0);
    const auto narrow = decode(code, 3);
    require(wide.next == 2 && switch_target(code, wide, 0) == 4 &&
            switch_target(code, wide, 1) == 0 && switch_target(code, wide, 2) == 4 &&
            switch_target(code, wide, 3) == 3, "switch lost duplicates or backward target");
    require(switch_target(code, wide, 4) == 2 && switch_target(code, wide, UINT32_MAX) == 2 &&
            switch_target(code, narrow, 0) == 4, "switch default after selector bounds check");
    auto forged = wide;
    forged.next = 4; // Another valid instruction boundary cannot replace the selected default.
    expect_rejection([&] { switch_target(code, forged, UINT32_MAX); }, 0);
    forged = wide;
    forged.x--;
    expect_rejection([&] { switch_target(code, forged, 0); }, 0);
    const auto minimum = 2 * sizeof(ManagedSite) + (6 + 4 + 6) * sizeof(uint32_t);
    require(novaclr::interp::side_table_bytes(code) >= minimum, "switch side table accounting");

    auto bad = code;
    const auto reject = [&](uint32_t il) {
        expect_rejection([&] { verify_encoding(method, bad); }, il);
        bad = code;
    };
    bad.switch_pcs[0]++;
    reject(0);
    bad.switch_pcs[2] = 1; // Wide tail
    reject(0);
    bad.switch_pcs[3] = 3; // Wrong but valid instruction boundary
    expect_rejection([&] { switch_target(bad, wide, 1); }, 0);
    reject(0);
    bad.switch_pcs.pop_back();
    reject(0);
    bad.switch_pcs.push_back(0);
    reject(12);
    bad.sites[0].switch_targets[1] = 6;
    reject(0);
    bad.sites[0].switch_selector = 0;
    reject(0);
    bad.sites[0].switch_fallthrough = 9;
    reject(0);
    method.sites[0].switch_selector = UINT64_C(0x100000001);
    expect_rejection([&] { encode(method); }, 0);
    method.sites[0] = first;
    method.sites[0].roots.push_back({first.source, {Kind::Ref, 7}});
    expect_rejection([&] { encode(method); }, 0);
    method.sites[0] = first;
    method.sites[0].switch_fallthrough = 9;
    expect_rejection([&] { encode(method); }, 0);
    method.sites[0] = first;
    method.sites[0].switch_targets[1] = 7;
    expect_rejection([&] { encode(method); }, 7);
    method.sites[0] = first;
    method.sites[0].op = ManagedOp::Call;
    expect_rejection([&] { encode(method); }, 0);
    method.sites[0] = first;
    method.sites[0].count = method.instructions[0].z = 0;
    expect_rejection([&] { encode(method); }, 0);
    method.sites[0] = first;
    method.instructions[0].z = 1;
    method.instructions.resize(3);
    method.sites[0].switch_targets.clear();
    expect_rejection([&] { encode(method); }, 6);
}

void test_folded_branch_evidence() {
    using namespace novaclr::ir;
    for (const bool taken : {false, true}) {
        // Only the selected destination has a PC. Both IL destinations
        // and the input facts remain part of the original obligation.
        CheckedMethod method;
        method.slot_count = 1;
        const uint32_t selector = taken ? 1u : 0u;
        const uint32_t selected = taken ? 9u : 3u;
        method.instructions = {{Op::ConstI32, 0, selector, 0, 0},
                               {taken ? Op::Br : Op::Nop, 0, 0, taken ? 2u : 0u, 1},
                               {Op::ConstI32, 0, 5, 0, selected}, {Op::Ret, 0, 0, 0, selected + 1}};
        method.proofs = {{1, Op::Brtrue, {FactKind::I32, selector}, {}, taken, 9, 3}};
        const auto code = encode(method);
        require(code.proofs.size() == 1 && code.proofs[0].target_il == 9 &&
                code.proofs[0].fallthrough_il == 3 &&
                novaclr::interp::side_table_bytes(code) >= 4 * sizeof(uint32_t) + sizeof(BranchProof),
                "folded proof storage or IL successors lost");
        const auto omitted = taken ? 3u : 9u;
        expect_rejection([&] { pc_for_il(code, omitted); }, omitted);
        auto bad = code;
        const auto reject = [&] {
            expect_rejection([&] { verify_encoding(method, bad); }, 1);
            bad = code;
        };
        bad.proofs.clear();
        reject();
        bad.proofs.push_back(code.proofs.front());
        reject();
        bad.proofs[0].op = Op::Brfalse;
        reject();
        bad.proofs[0].left.bits ^= 1;
        reject();
        bad.proofs[0].right.object_type = 7;
        reject();
        (taken ? bad.proofs[0].fallthrough_il : bad.proofs[0].target_il) = 7;
        reject();
        auto& proof = method.proofs.front();
        (taken ? proof.fallthrough_il : proof.target_il) = novaclr::unknown_offset;
        expect_rejection([&] { encode(method); }, 1);
    }
}

void test_call_roots() {
    using namespace novaclr::ir;
    const ValueType i32{Kind::I32, 8}, cell{Kind::Value, 13}, address{Kind::ByRef, 13};
    // The first byref is not the last parameter. The second is read-only.
    // Reference compatibility is checked by the verifier, so the actual
    // object can have a different type (or be the null literal).
    for (const auto op : {ManagedOp::Call, ManagedOp::CallVirt, ManagedOp::CallIndirect,
                          ManagedOp::InvokeDelegate, ManagedOp::NewObject}) {
        for (const auto first : {2u, 65536u}) {
            const bool receiver = op == ManagedOp::CallVirt || op == ManagedOp::InvokeDelegate;
            const bool indirect = op == ManagedOp::CallIndirect;
            CheckedMethod method;
            method.local_count = 2;
            method.locals = {i32, cell};
            method.slot_count = first + 7;
            ManagedSite site{};
            site.op = op;
            site.il_offset = 8;
            site.source = site.destination = first;
            site.binding.symbol = 9;
            site.binding.parameters = {i32, address, {Kind::Ref, 14}, {Kind::ByRef, 13, true}, i32};
            site.result = site.binding.value = i32;
            site.roots = {{1, cell}};
            if (receiver) {
                site.binding.owner = {Kind::Ref, 17};
                site.roots.push_back({first, {Kind::Ref, 18}});
            } else if (op == ManagedOp::NewObject) {
                site.binding.owner = site.result = {Kind::Ref, 17};
                site.binding.value = {};
                site.binding.constructor = true;
            }
            const auto argument = first + (receiver ? 1u : 0u);
            const auto byref = site.roots.size();
            site.roots.push_back({argument + 1, address});
            site.roots.push_back({argument + 2, {Kind::Ref, 0}});
            site.roots.push_back({argument + 3, address});
            site.count = 5 + (receiver || indirect ? 1u : 0u);
            method.instructions = {{Op::Managed, first, 0, site.count, 8},
                                   {Op::Ret, first, 0, 0, 13}};
            method.sites = {site};
            const auto code = encode(method);
            require(code.sites.front() == site, "pre-call window changed");
            auto& bad = method.sites[0];
            const auto reject = [&] {
                expect_rejection([&] { encode(method); }, 8);
                bad = site;
            };
            bad.roots.erase(bad.roots.begin());
            reject();
            bad.roots[0].slot = 0;
            reject();
            bad.roots[byref].slot--;
            reject();
            bad.roots[byref].value.type++;
            reject();
            bad.roots[byref].value.readonly_byref = true;
            reject();
            bad.roots[byref + 1].value = cell;
            reject();
            bad.roots.pop_back();
            reject();
            if (receiver) {
                bad.roots[1].value = address;
                reject();
            }
            if (indirect) {
                bad.roots.push_back({argument + 5, address});
                reject();
            }
        }
    }

    // First-class 0x1b CallIndirect carries owner={Function, sig_id}, symbol=0,
    // clean call flags, and never allows the target slot or Function parameter to be a root.
    for (const auto first : {2u, 65536u}) {
        for (const bool returns_fn : {false, true}) {
            const ValueType fn_sig{Kind::Function, 91};
            CheckedMethod method;
            method.local_count = 2;
            method.locals = {fn_sig, cell};
            method.slot_count = first + 5;
            ManagedSite site{};
            site.op = ManagedOp::CallIndirect;
            site.il_offset = 8;
            site.source = site.destination = first;
            site.count = 4;
            site.binding.owner = fn_sig;
            site.binding.symbol = 0;
            site.binding.parameters = {i32, fn_sig, address};
            site.result = site.binding.value = returns_fn ? fn_sig : i32;
            site.roots = {{1, cell}, {first + 2, address}};
            method.instructions = {{Op::Managed, first, 0, site.count, 8},
                                   {Op::Ret, first, 0, 0, 13}};
            method.sites = {site};
            const auto code = encode(method);
            require(code.sites.front() == site, "typed 0x1b CallIndirect round trip");

            auto& bad = method.sites[0];
            const auto reject = [&] {
                expect_rejection([&] { encode(method); }, 8);
                bad = site;
            };
            bad.binding.symbol = 9;
            reject();
            bad.binding.owner = {Kind::Function, 0};
            reject();
            bad.binding.owner = {Kind::Function, 91, true};
            reject();
            bad.binding.owner = {Kind::Ref, 91};
            reject();
            bad.binding.owner = {Kind::Void, 91};
            bad.binding.symbol = 9;
            reject();
            bad.binding.constructor = true;
            reject();
            bad.binding.constrained_type = 13;
            reject();
            bad.binding.delegate = true;
            reject();
            bad.binding.function = 5;
            reject();
            bad.binding.host_callback = true;
            reject();
            bad.binding.argument_frame = true;
            reject();
            bad.binding.returns_typed_reference = true;
            reject();
            bad.binding.writes_last_argument = true;
            reject();
            bad.binding.writes_receiver = true;
            reject();
            bad.binding.readonly_receiver = true;
            reject();
            bad.binding.unaligned = 1;
            reject();
            bad.binding.readonly_element = true;
            reject();
            bad.binding.readonly_field = true;
            reject();
            bad.binding.transfer = CallTransfer::Tail;
            reject();
            bad.binding.vararg_start = 0;
            reject();
            bad.roots.push_back({first + 3, address}); // Target fnptr slot cannot be a root.
            reject();
            bad.roots.insert(bad.roots.begin() + 1, {first + 1, {Kind::Ref, 14}}); // Fn param cannot be a root.
            reject();
        }
    }

    // Read-only value-type call receiver requires exact value owner and clean normal Call flags.
    for (const auto owner : {ValueType{Kind::Value, 13}, ValueType{Kind::I32, 8},
                             ValueType{Kind::F64, 15}}) {
        for (const bool actual_readonly : {false, true}) {
            auto method = make_body(3);
            method.slot_count = 4;
            ManagedSite call{};
            call.op = ManagedOp::Call;
            call.il_offset = 3;
            call.source = call.destination = 1;
            call.count = 2;
            call.binding.symbol = 9;
            call.binding.owner = owner;
            call.binding.value = call.result = i32;
            call.binding.parameters = {i32};
            call.binding.readonly_receiver = true;
            call.roots = {{1, {Kind::ByRef, owner.type, actual_readonly}}};
            method.instructions[1] = {Op::Managed, 1, 0, 2, 3};
            method.sites = {call};
            require(encode(method).sites[0] == call, "valid readonly_receiver call");

            auto& bad = method.sites[0];
            const auto reject = [&] {
                expect_rejection([&] { encode(method); }, 3);
                bad = call;
            };
            if (actual_readonly) {
                bad.binding.readonly_receiver = false;
                reject();
            }
            bad.op = ManagedOp::CallVirt;
            reject();
            bad.binding.symbol = 0;
            reject();
            bad.binding.owner.type = 0;
            reject();
            bad.binding.service = 1;
            reject();
            bad.binding.constructor = true;
            reject();
            bad.binding.constrained_type = owner.type;
            reject();
            bad.binding.delegate = true;
            reject();
            bad.binding.function = 5;
            reject();
            bad.binding.host_callback = true;
            reject();
            bad.binding.argument_frame = true;
            reject();
            bad.binding.returns_typed_reference = true;
            reject();
            bad.binding.writes_last_argument = true;
            reject();
            bad.binding.writes_receiver = true;
            reject();
            bad.binding.vararg_start = 0;
            reject();
            for (const auto bad_owner : {ValueType{Kind::Void, 0}, ValueType{Kind::Ref, 17},
                                         ValueType{Kind::ByRef, 13}, ValueType{Kind::Function, 9},
                                         ValueType{Kind::Resource, 13}, ValueType{Kind::TypedRef, 13}}) {
                bad.binding.owner = bad_owner;
                reject();
            }
            bad.binding.readonly_field = true;
            reject();
        }
    }

    // Read-only constrained CallVirt receiver allows a reference or value owner,
    // propagates readonly_byref to the constrained ByRef receiver slot only, and
    // enforces clean normal CallVirt flags.
    for (const auto owner : {ValueType{Kind::Ref, 17}, ValueType{Kind::Value, 13},
                             ValueType{Kind::I32, 8}, ValueType{Kind::F64, 15}}) {
        for (const bool actual_readonly : {false, true}) {
            auto method = make_body(3);
            method.slot_count = 4;
            const uint32_t constraint = owner.kind == Kind::Ref ? 13u : owner.type;
            ManagedSite call{};
            call.op = ManagedOp::CallVirt;
            call.il_offset = 3;
            call.source = call.destination = 1;
            call.count = 3;
            call.binding.symbol = 9;
            call.binding.owner = owner;
            call.binding.constrained_type = constraint;
            call.binding.value = call.result = i32;
            call.binding.parameters = {i32, address};
            call.binding.readonly_receiver = true;
            call.roots = {{1, {Kind::ByRef, constraint, actual_readonly}}, {3, address}};
            method.instructions[1] = {Op::Managed, 1, 0, 3, 3};
            method.sites = {call};
            require(encode(method).sites[0] == call, "valid readonly_receiver constrained call");

            auto& bad = method.sites[0];
            const auto reject = [&] {
                expect_rejection([&] { encode(method); }, 3);
                bad = call;
            };
            if (actual_readonly) {
                bad.binding.readonly_receiver = false;
                reject();
            }
            bad.op = ManagedOp::Call;
            reject();
            bad.op = ManagedOp::InvokeDelegate;
            reject();
            bad.binding.constrained_type = 0;
            reject();
            bad.roots[0].value.type = constraint + 1;
            reject();
            if (owner.type != constraint) {
                bad.roots[0].value.type = owner.type;
                reject();
            }
            bad.roots[0].value = {Kind::Ref, constraint};
            reject();
            bad.roots[1].value.readonly_byref = true;
            reject();
            bad.binding.symbol = 0;
            reject();
            bad.binding.owner.type = 0;
            reject();
            bad.binding.service = 1;
            reject();
            bad.binding.constructor = true;
            reject();
            bad.binding.delegate = true;
            reject();
            bad.binding.function = 5;
            reject();
            bad.binding.host_callback = true;
            reject();
            bad.binding.argument_frame = true;
            reject();
            bad.binding.returns_typed_reference = true;
            reject();
            bad.binding.writes_last_argument = true;
            reject();
            bad.binding.writes_receiver = true;
            reject();
            bad.binding.transfer = CallTransfer::Tail;
            reject();
            bad.binding.transfer = CallTransfer::Jump;
            reject();
            bad.binding.vararg_start = 0;
            reject();
            for (const auto bad_owner : {ValueType{Kind::Void, 0}, ValueType{Kind::ByRef, 13},
                                         ValueType{Kind::Function, 9},
                                         ValueType{Kind::Resource, 13},
                                         ValueType{Kind::TypedRef, 13}}) {
                bad.binding.owner = bad_owner;
                reject();
            }
            bad.binding.readonly_field = true;
            reject();
        }
    }
}

void test_managed_sites() {
    using namespace novaclr::ir;
    CheckedMethod method;
    method.argument_count = 1;
    method.local_count = 1;
    method.slot_count = 65537;
    method.init_locals = true;
    const ValueType ref{Kind::Ref, 51}, address{Kind::ByRef, 51}, value{Kind::Value, 81};
    method.locals = {value};
    method.instructions = {{Op::Managed, 65536, 0, 1, 4}, {Op::Managed, 0, 1, 0, 9},
                           {Op::Managed, 0, 2, 0, 11}, {Op::Ret, 2, 0, 0, 12}};
    ManagedSite call{};
    call.op = ManagedOp::Call;
    call.il_offset = 4;
    call.source = 65536;
    call.count = 1;
    call.destination = 2;
    call.result = {Kind::I32, 17};
    call.binding.symbol = 40;
    call.binding.parameters = {address};
    call.binding.value = call.result;
    call.roots = {{0, ref}, {1, value}, {65536, address}};
    ManagedSite leave{};
    leave.op = ManagedOp::Leave;
    leave.il_offset = 9;
    leave.binding.symbol = 12;
    leave.roots = {{0, ref}, {1, value}};
    ManagedSite cleanup{};
    cleanup.op = ManagedOp::EndFinally;
    cleanup.il_offset = 11;
    cleanup.roots = leave.roots; // Addressable locals remain live through cleanup.
    method.sites = {call, leave, cleanup};
    method.regions = {{2, 4, 7, 11, 1, 0}};
    const auto code = encode(method);
    require(code.sites == method.sites && code.regions == method.regions &&
            code.locals == method.locals, "owned site, region and local descriptions");
    require(decode(code, 0).next == 2 && decode(code, 2).y == 1 &&
            pc_for_il(code, code.regions[0].handler_offset) == 3 &&
            pc_for_il(code, code.sites[1].binding.symbol) == 4, "managed and EH positions");
    const auto min_bytes = 5 * sizeof(uint32_t) + 3 * sizeof(ManagedSite) + 7 * sizeof(Root) +
                           2 * sizeof(ValueType) + sizeof(ExceptionRegion);
    require(novaclr::interp::side_table_bytes(code) >= min_bytes, "nested side table accounting");

    auto bad = code;
    const auto reject = [&](uint32_t il) {
        expect_rejection([&] { verify_encoding(method, bad); }, il);
        bad = code;
    };
    bad.units[1] |= 1;
    reject(4);
    bad.sites[0].roots.pop_back();
    reject(4);
    bad.sites[0].binding.parameters[0].type++;
    reject(4);
    bad.sites[0].binding.service = 1;
    reject(4);
    bad.sites[1].binding.symbol++;
    reject(9);
    bad.regions[0].handler_offset++;
    reject(4);
    bad.locals[0].kind = Kind::I32;
    reject(4);

    const auto invalid = [&](uint32_t il) { expect_rejection([&] { encode(method); }, il); };
    method.sites[0].roots[1].slot = 0;
    invalid(4);
    method.sites[0].roots[1].slot = 1;
    method.sites[0].roots[2].slot = method.slot_count;
    invalid(4);
    method.sites[0].roots[2].slot = 65536;
    method.sites[0].roots[0].value.kind = Kind::I32;
    invalid(4);
    method.sites[0] = call;
    method.sites[0].destination = method.slot_count;
    invalid(4);
    method.sites[0] = call;
    method.sites[0].roots.pop_back();
    invalid(4);
    method.sites[0] = call;
    method.sites[1].roots.back().value.type++;
    invalid(9);
    method.sites[1] = leave;
    method.sites[2].roots.pop_back();
    invalid(11);
    method.sites[2] = cleanup;
    method.sites[1].binding.symbol = 10;
    invalid(10);
    method.sites[1] = leave;
    method.regions[0].flags = 1;
    method.regions[0].type_or_filter = 5;
    invalid(5);
}

void test_field_and_copy_roots() {
    using namespace novaclr::ir;
    const ValueType obj{Kind::Ref, 21}, sub{Kind::Ref, 22}, null_ref{Kind::Ref, 0};
    const ValueType outer{Kind::Value, 31}, inner{Kind::Value, 32}, i32{Kind::I32, 8};
    const ValueType outer_ref{Kind::ByRef, 31}, ro_outer{Kind::ByRef, 31, true};
    const ValueType inner_ref{Kind::ByRef, 32}, ro_inner{Kind::ByRef, 32, true};
    const ValueType i32_ref{Kind::ByRef, 8}, ro_i32{Kind::ByRef, 8, true};

    // FieldAddress on class receiver, writable struct borrow, and readonly nested struct borrow.
    for (const bool readonly : {false, true}) {
        auto method = make_body(4);
        method.slot_count = 3;
        ManagedSite first{};
        first.op = ManagedOp::FieldAddress;
        first.il_offset = 3;
        first.source = first.destination = 1;
        first.count = 1;
        first.binding.symbol = 401;
        first.binding.owner = outer;
        first.binding.value = inner;
        first.result = readonly ? ro_inner : inner_ref;
        first.roots = {{1, readonly ? ro_outer : outer_ref}};
        ManagedSite nested{};
        nested.op = ManagedOp::FieldAddress;
        nested.il_offset = 6;
        nested.source = nested.destination = 1;
        nested.count = 1;
        nested.binding.symbol = 402;
        nested.binding.owner = inner;
        nested.binding.value = i32;
        nested.result = readonly ? ro_i32 : i32_ref;
        nested.roots = {{1, first.result}};
        method.instructions[1] = {Op::Managed, 1, 0, 1, 3};
        method.instructions[2] = {Op::Managed, 1, 1, 1, 6};
        method.sites = {first, nested};
        const auto code = encode(method);
        require(code.sites == method.sites, "nested ldflda round trip");

        auto& bad = method.sites[1];
        const auto reject = [&] {
            expect_rejection([&] { encode(method); }, 6);
            bad = nested;
        };
        bad.roots.clear();
        reject();
        bad.roots[0].value = inner; // Temporary Value receiver cannot supply ldflda.
        reject();
        bad.roots[0].value = outer_ref; // Mismatched referent type.
        reject();
        bad.binding.symbol = 0;
        reject();
        bad.result.type = 99;
        reject();
        bad.binding.unaligned = 1;
        reject();
        if (readonly) {
            bad.result.readonly_byref = false;
            reject();
        }
    }

    // Read-only FieldAddress on initonly fields (class Ref or writable struct ByRef) enforces readonly result.
    for (const bool is_class : {false, true}) {
        auto method = make_body(3);
        method.slot_count = 3;
        ManagedSite site{};
        site.op = ManagedOp::FieldAddress;
        site.il_offset = 3;
        site.source = site.destination = 1;
        site.count = 1;
        site.binding.symbol = 405;
        site.binding.owner = is_class ? obj : outer;
        site.binding.value = i32;
        site.binding.readonly_field = true;
        site.result = ro_i32;
        site.roots = {{1, is_class ? obj : outer_ref}};
        method.instructions[1] = {Op::Managed, 1, 0, 1, 3};
        method.sites = {site};
        require(encode(method).sites[0] == site, "valid readonly_field ldflda");

        auto& bad = method.sites[0];
        const auto reject = [&] {
            expect_rejection([&] { encode(method); }, 3);
            bad = site;
        };
        bad.result.readonly_byref = false;
        reject();
        bad.binding.service = 1;
        reject();
        bad.binding.readonly_receiver = true;
        reject();
    }

    // LoadField accepts class Ref, struct ByRef (including readonly), and temporary struct Value.
    for (const auto receiver : {obj, sub, null_ref, outer_ref, ro_outer, outer}) {
        const bool is_class = receiver.kind == Kind::Ref;
        auto method = make_body(3);
        method.slot_count = 3;
        ManagedSite load{};
        load.op = ManagedOp::LoadField;
        load.il_offset = 3;
        load.source = load.destination = 1;
        load.count = 1;
        load.binding.symbol = 403;
        load.binding.owner = is_class ? obj : outer;
        load.binding.value = load.result = i32;
        load.roots = {{1, receiver}};
        method.instructions[1] = {Op::Managed, 1, 0, 1, 3};
        method.sites = {load};
        require(encode(method).sites[0] == load, "valid ldfld receiver");

        method.sites[0].roots.clear();
        expect_rejection([&] { encode(method); }, 3);
        method.sites[0] = load;
        method.sites[0].result.type = 99;
        expect_rejection([&] { encode(method); }, 3);
        method.sites[0] = load;
        method.sites[0].binding.symbol = 0;
        expect_rejection([&] { encode(method); }, 3);
        if (!is_class) {
            method.sites[0] = load;
            method.sites[0].roots[0].value = inner_ref;
            expect_rejection([&] { encode(method); }, 3);
        }
    }

    // StoreField requires writable receiver root and matching stored value root (including ref fields).
    for (const auto field_type : {i32, obj, inner, i32_ref, ro_i32}) {
        auto method = make_body(3);
        method.slot_count = 4;
        ManagedSite store{};
        store.op = ManagedOp::StoreField;
        store.il_offset = 3;
        store.source = 1;
        store.count = 2;
        store.binding.symbol = 404;
        store.binding.owner = outer;
        store.binding.value = field_type;
        store.roots = {{1, outer_ref}};
        if (field_type.kind != Kind::I32) {
            store.roots.push_back({2, field_type == obj ? sub : field_type});
        }
        method.instructions[1] = {Op::Managed, 1, 0, 2, 3};
        method.sites = {store};
        require(encode(method).sites[0] == store, "valid stfld roots");

        auto& bad = method.sites[0];
        const auto reject = [&] {
            expect_rejection([&] { encode(method); }, 3);
            bad = store;
        };
        bad.roots[0].value = ro_outer;
        reject();
        bad.roots[0].value = outer; // Temporary struct cannot be store target.
        reject();
        if (field_type.kind == Kind::I32) {
            bad.roots.push_back({2, obj});
            reject();
        } else {
            bad.roots.pop_back(); // Missing stored value root.
            reject();
            if (field_type == i32_ref) {
                bad.roots[1].value = ro_i32; // Cannot drop readonly into writable ref field.
                reject();
            } else if (field_type == inner) {
                bad.roots[1].value = outer;
                reject();
            }
        }
    }

    // StoreIndirect and StoreElement validate stored value roots as well as target roots.
    for (const bool array : {false, true}) {
        auto method = make_body(3);
        method.slot_count = 5;
        ManagedSite store{};
        store.op = array ? ManagedOp::StoreElement : ManagedOp::StoreIndirect;
        store.il_offset = 3;
        store.source = 1;
        store.count = array ? 3u : 2u;
        store.binding.owner = array ? obj : inner_ref;
        store.binding.value = inner;
        store.roots = {{1, store.binding.owner}, {store.source + store.count - 1, inner}};
        method.instructions[1] = {Op::Managed, 1, 0, store.count, 3};
        method.sites = {store};
        require(encode(method).sites[0] == store, "valid store value root");
        method.sites[0].roots.pop_back();
        expect_rejection([&] { encode(method); }, 3);
        method.sites[0] = store;
        method.sites[0].roots.back().value = outer;
        expect_rejection([&] { encode(method); }, 3);
    }

    // Copy validates source root kind, type, and readonly non-widening.
    {
        auto method = make_body(3);
        method.slot_count = 4;
        ManagedSite copy{};
        copy.op = ManagedOp::Copy;
        copy.il_offset = 3;
        copy.source = 1;
        copy.destination = 2;
        copy.count = 1;
        copy.result = ro_i32;
        copy.roots = {{1, i32_ref}}; // Writable -> readonly widening is permitted.
        method.instructions[1] = {Op::Managed, 1, 0, 1, 3};
        method.sites = {copy};
        require(encode(method).sites[0] == copy, "valid copy widening");
        method.sites[0].roots[0].value = ro_i32;
        method.sites[0].result = i32_ref; // Readonly -> writable must be rejected.
        expect_rejection([&] { encode(method); }, 3);
        method.sites[0] = copy;
        method.sites[0].roots.clear();
        expect_rejection([&] { encode(method); }, 3);
        method.sites[0] = copy;
        method.sites[0].result = i32;
        expect_rejection([&] { encode(method); }, 3);
    }

    // Checked address conversion/scale/offset sites validate roots and readonly non-widening.
    {
        auto method = make_body(3);
        method.slot_count = 4;
        ManagedSite null_addr{};
        null_addr.op = ManagedOp::AddressNull;
        null_addr.il_offset = 3;
        null_addr.source = null_addr.destination = 1;
        null_addr.count = 1;
        null_addr.result = ro_i32;
        method.instructions[1] = {Op::Managed, 1, 0, 1, 3};
        method.sites = {null_addr};
        require(encode(method).sites[0] == null_addr, "valid AddressNull");
        method.sites[0].roots = {{1, i32_ref}};
        expect_rejection([&] { encode(method); }, 3);

        ManagedSite cast{};
        cast.op = ManagedOp::AddressCast;
        cast.il_offset = 3;
        cast.source = cast.destination = 1;
        cast.count = 1;
        cast.result = ro_inner;
        cast.roots = {{1, ro_i32}};
        method.sites = {cast};
        require(encode(method).sites[0] == cast, "valid readonly AddressCast");
        method.sites[0].result.readonly_byref = false;
        expect_rejection([&] { encode(method); }, 3);
        method.sites[0] = cast;
        method.sites[0].roots.clear();
        expect_rejection([&] { encode(method); }, 3);

        // Stloc-lowered AddressCast may target a matching local slot (source != destination).
        {
            auto stloc = make_body(3);
            stloc.local_count = 1;
            stloc.slot_count = 4;
            stloc.locals = {ro_inner};
            ManagedSite store_cast = cast;
            store_cast.source = 2;
            store_cast.destination = 1;
            store_cast.roots = {{1, ro_inner}, {2, ro_i32}};
            stloc.instructions[1] = {Op::Managed, 2, 0, 1, 3};
            stloc.sites = {store_cast};
            require(encode(stloc).sites[0] == store_cast, "valid Stloc AddressCast");
            stloc.sites[0].destination = 0; // Argument slot cannot be AddressCast destination.
            expect_rejection([&] { encode(stloc); }, 3);
            stloc.sites[0].destination = 3; // Non-local stack slot cannot differ from source.
            expect_rejection([&] { encode(stloc); }, 3);
            stloc.locals[0] = inner_ref;
            stloc.sites[0].destination = 1;
            stloc.sites[0].roots[0].value = inner_ref; // Local type disagrees with result.
            expect_rejection([&] { encode(stloc); }, 3);
        }

        ManagedSite scale{};
        scale.op = ManagedOp::AddressScale;
        scale.il_offset = 3;
        scale.source = scale.destination = 1;
        scale.count = 2;
        scale.result = {Kind::NativeInt, 0};
        method.instructions[1] = {Op::Managed, 1, 0, 2, 3};
        method.sites = {scale};
        require(encode(method).sites[0] == scale, "valid AddressScale");
        method.sites[0].roots = {{2, obj}};
        expect_rejection([&] { encode(method); }, 3);

        for (const auto op : {ManagedOp::AddressAdd, ManagedOp::AddressSub}) {
            ManagedSite offset{};
            offset.op = op;
            offset.il_offset = 3;
            offset.source = offset.destination = 1;
            offset.count = 2;
            offset.binding.value = {Kind::I32, 0};
            offset.result = ro_i32;
            offset.roots = {{1, ro_i32}};
            method.sites = {offset};
            require(encode(method).sites[0] == offset, "valid AddressAdd/Sub");
            method.sites[0].result.readonly_byref = false;
            expect_rejection([&] { encode(method); }, 3);
            method.sites[0] = offset;
            method.sites[0].roots[0].value = ro_inner;
            expect_rejection([&] { encode(method); }, 3);
            method.sites[0] = offset;
            method.sites[0].roots.push_back({2, obj});
            expect_rejection([&] { encode(method); }, 3);
        }

        // LocalAlloc requires empty binding, single non-root byte-size input, matching slot, and writable ByRef.
        {
            ManagedSite alloc{};
            alloc.op = ManagedOp::LocalAlloc;
            alloc.il_offset = 3;
            alloc.source = alloc.destination = 1;
            alloc.count = 1;
            alloc.result = i32_ref;
            alloc.roots = {{0, obj}}; // Unrelated live roots remain permitted.
            method.instructions[1] = {Op::Managed, 1, 0, 1, 3};
            method.sites = {alloc};
            require(encode(method).sites[0] == alloc, "valid LocalAlloc");

            auto& bad = method.sites[0];
            const auto reject = [&] {
                expect_rejection([&] { encode(method); }, 3);
                bad = alloc;
                method.instructions[1].z = 1;
            };
            bad.binding.symbol = 1;
            reject();
            bad.binding.service = 1;
            reject();
            bad.binding.value = i32;
            reject();
            bad.count = method.instructions[1].z = 2;
            reject();
            bad.destination = 2;
            reject();
            bad.result = i32;
            reject();
            bad.result = {Kind::ByRef, 0};
            reject();
            bad.result = ro_i32;
            reject();
            bad.roots.push_back({1, obj}); // Byte size input cannot be a root.
            reject();
        }

        // AddressLoad requires readonly ByRef root matching owner/storage and fixed integer I32/I64 result.
        {
            const ValueType i64{Kind::I64, 5};
            ManagedSite load{};
            load.op = ManagedOp::AddressLoad;
            load.il_offset = 3;
            load.source = load.destination = 1;
            load.count = 1;
            load.binding.owner = ro_i32;
            load.binding.value = i32;
            load.result = i64;
            load.roots = {{0, obj}, {1, ro_i32}};
            method.instructions[1] = {Op::Managed, 1, 0, 1, 3};
            method.sites = {load};
            require(encode(method).sites[0] == load, "valid AddressLoad (I64 from readonly ByRef)");
            method.sites[0].result = i32;
            require(encode(method).sites[0].result == i32, "valid AddressLoad (I32 from readonly ByRef)");
            method.sites[0] = load;

            auto& bad = method.sites[0];
            const auto reject = [&] {
                expect_rejection([&] { encode(method); }, 3);
                bad = load;
                method.instructions[1].z = 1;
            };
            bad.binding.symbol = 1;
            reject();
            bad.binding.service = 1;
            reject();
            bad.binding.unaligned = 1;
            reject();
            bad.binding.owner = i32_ref;
            bad.roots[1].value = i32_ref; // Writable ByRef is rejected for AddressLoad.
            reject();
            bad.binding.owner = ro_inner; // Owner must match source root.
            reject();
            bad.binding.value = {Kind::I32, 9}; // Storage type must match source referent.
            reject();
            bad.binding.value = {Kind::NativeInt, i32.type}; // Only fixed I32/I64 storage permitted.
            reject();
            bad.result = {Kind::NativeInt, 5}; // Only fixed I32/I64 result permitted.
            reject();
            bad.result = {Kind::I64, 0}; // Result must carry a concrete type id.
            reject();
            bad.destination = 2;
            reject();
            bad.count = method.instructions[1].z = 2;
            reject();
            bad.roots.erase(bad.roots.begin() + 1); // Missing ByRef root.
            reject();
        }
    }
}

}  // namespace

int main() {
    test_forward_limits();
    test_backward_limits();
    test_wide_integer_operations();
    test_cascade();
    test_bounded_relaxation();
    test_index_and_constant_limits();
    test_single_unit_layout();
    test_bad_artifacts();
    test_static_calls_and_fields();
    test_void_method();
    test_exact_resume_positions();
    test_folded_branch_evidence();
    test_call_roots();
    test_managed_sites();
    test_field_and_copy_roots();
    test_switches();
    test_frame_replacement();
    std::puts("Breakpoint boundaries, transfer signatures and tail returns passed");
    test_block_sites();
    test_controlled_addresses();
    std::puts("Block and typed copies, alignment and readonly address checks passed");
    test_numeric_sites();
    test_storage_sites();
    test_address_sites();
    test_numeric_literals();
    std::puts("Numeric selector, source, result, physical width and literal checks passed");
    std::puts("Switch PC translation, table integrity and fallthrough checks passed");
    std::puts("I2 slot encoding, relaxation, static calls, fields and reverse checks passed");
    std::puts("Managed sites, precise root slots and EH position checks passed");
    return 0;
}
