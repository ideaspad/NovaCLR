#include "il/verify.h"
#include "il/write_summary.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using ir::ValueType;
using BytesList = std::vector<std::uint8_t>;
constexpr ValueType i32{Kind::I32, 1};
constexpr ValueType node{Kind::Ref, 2};
constexpr ValueType cell{Kind::Value, 3};
constexpr ValueType array{Kind::Ref, 4};

void check(bool condition, const char* reason) {
    if (!condition) {
        std::fprintf(stderr, "Managed verifier: %s\n", reason);
        std::exit(1);
    }
}

// Synthetic sealed bindings isolate the verifier from image loading.
ir::ManagedBinding bind(void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
    switch (op) {
    case ManagedOp::NewArray:
    case ManagedOp::ElementAddress:
        return {cell.type, array, cell, {}};
    case ManagedOp::NewObject:
        return {12, node, {}, {i32}};
    case ManagedOp::FieldAddress:
        return {6, cell, node, {}};
    case ManagedOp::Call:
        return {token, {}, i32, {{Kind::ByRef, node.type}}};
    default:
        throw Failure{Error::Unsupported, "unexpected test binding"};
    }
}

ir::CheckedMethod verify(const BytesList& bytes, const il::ManagedInput& input,
                         std::uint32_t depth = 8, bool init = true) {
    return il::verify({{bytes.data(), static_cast<std::uint32_t>(bytes.size())},
                       static_cast<std::uint32_t>(input.arguments.size()),
                       static_cast<std::uint32_t>(input.locals.size()), depth, init,
                       input.result.kind != Kind::Void, nullptr, nullptr, &input});
}

void rejects(const BytesList& bytes, const il::ManagedInput& input, Error expected,
             std::uint32_t offset) {
    try {
        verify(bytes, input, 8, false);
    } catch (const Failure& error) {
        check(error.code == expected && error.il_offset == offset, error.reason);
        return;
    }
    check(false, "invalid input accepted");
}

void test_address_sites() {
    il::ManagedInput input;
    input.arguments = {node};
    input.result = i32;
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        const auto type = (token & 0xff) == 1 ? i32 : node;
        if (op == ManagedOp::StaticAddress) {
            return ir::ManagedBinding{token, node, type, {}};
        }
        return ir::ManagedBinding{type.type, {}, type, {}};
    };
    const ValueType address{Kind::ByRef, i32.type};
    // ldarg.0, unbox int32, ldobj int32, ret
    const BytesList boxed{2, 0x79, 1, 0, 0, 1, 0x71, 1, 0, 0, 1, 0x2a};
    const auto read = verify(boxed, input);
    check(read.sites.size() == 3 && read.sites[1].op == ManagedOp::Unbox &&
          read.sites[1].count == 1 && read.sites[1].result == address &&
          read.sites[1].roots.size() == 2 && read.sites[2].roots.size() == 2 &&
          read.sites[1].roots.back() == ir::Root{1, node} &&
          read.sites[2].roots.back() == ir::Root{1, address}, "unbox owner must become a byref root");
    const BytesList field{0x7f, 1, 0, 0, 4, 0x71, 1, 0, 0, 1, 0x2a};
    const auto loaded = verify(field, input);
    check(loaded.sites.size() == 2 && loaded.sites[0].op == ManagedOp::StaticAddress &&
          loaded.sites[0].source == 0 && loaded.sites[0].count == 0 &&
          loaded.sites[0].destination == 1 && loaded.sites[0].result == address &&
          loaded.sites[1].roots.size() == 2 &&
          loaded.sites[1].roots.back() == ir::Root{1, address}, "static address root and slot");
    auto bad = boxed;
    bad[0] = 0x16;
    rejects(bad, input, Error::BadImage, 1);
    bad = boxed;
    bad[2] = 2;
    rejects(bad, input, Error::BadImage, 1);
    bad = boxed;
    bad[7] = 2;
    rejects(bad, input, Error::BadImage, 6);
    input.result = address;
    rejects({2, 0x79, 1, 0, 0, 1, 0x2a}, input, Error::Unsupported, 6);
    rejects({0x7f, 1, 0, 0, 4, 0x2a}, input, Error::Unsupported, 5);
}

void test_interior_owner() {
    // Allocate a cell, take the address of its reference field and pass only
    // that address. No array local, duplicate or argument can root the array.
    il::ManagedInput input;
    input.result = i32;
    input.bind = bind;
    const auto result = verify({0x17, 0x8d, 1, 0, 0, 2, 0x16, 0x8f, 1, 0, 0, 2,
                                0x7c, 1, 0, 0, 4, 0x28, 1, 0, 0, 6, 0x2a}, input);
    check(result.sites.size() == 4 && result.instructions.size() == 7, "site and instruction count");
    const auto& call = result.sites.back();
    check(call.op == ManagedOp::Call && call.source == 0 && call.count == 1 &&
          call.destination == 0 && call.result == i32 && call.il_offset == 17, "call operands");
    check(call.roots == std::vector<ir::Root>{{0, {Kind::ByRef, node.type}}}, "interior owner");
    check(result.sites[1].roots == std::vector<ir::Root>{{0, array}}, "array root");
    check(result.sites[2].roots == std::vector<ir::Root>{{0, {Kind::ByRef, cell.type}}},
          "cell address root");
    rejects({0x16, 0x28, 1, 0, 0, 6, 0x2a}, input, Error::BadImage, 1);
}

void test_moves_and_constructor() {
    il::ManagedInput input;
    input.bind = bind;
    input.locals = {node};
    input.result = i32;
    // new Node(1), store, then reuse the evaluation slot for an integer.
    const auto body = verify({0x17, 0x73, 1, 0, 0, 6, 0x0a, 0x17, 0x17, 0xd6, 0x2a}, input);
    const auto& ctor = body.sites[0];
    check(ctor.op == ManagedOp::NewObject && ctor.source == ctor.destination &&
          ctor.count == 1 && body.slot_count >= ctor.source + ctor.count + 1, "constructor receiver");
    const auto& store = body.sites[1];
    check(store.op == ManagedOp::Copy && store.source == 1 && store.destination == 0 &&
          store.result == node, "explicit local destination");
    check(body.sites[2].op == ManagedOp::AddOvf &&
          body.sites[2].roots == std::vector<ir::Root>{{0, node}}, "stale evaluation root");
    const auto single = verify({0x17, 0x73, 1, 0, 0, 6, 0x26, 0x16, 0x2a}, input, 1);
    check(single.slot_count == 3, "receiver temporary does not increase IL MaxStack");
    const auto scalar = verify({0x15, 0xd2, 0x25, 0x58, 0x2a}, input);
    check(scalar.instructions[1].op == Op::ConvU1 && scalar.instructions[2].x == 2 &&
          scalar.instructions[2].y == 1, "typed scalar duplicate");
}

void test_value_constructor_writes() {
    il::ManagedInput input;
    input.locals = {cell};
    input.result = i32;
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        ir::ManagedBinding target{token, cell, {}, {i32}};
        target.constructor = true;
        return target;
    };
    il::WriteSummary summary;
    summary.complete = true;
    summary.arguments = {{false, true, true, false, cell.type}, {}};
    input.write_summary = [](void* context, const ir::ManagedBinding&, std::uint32_t)
        -> const il::WriteSummary* {
        return static_cast<il::WriteSummary*>(context);
    };
    const BytesList code{0x12, 0, 0x17, 0x28, 1, 0, 0, 6, 6, 0x26, 0x17, 0x2a};
    const auto run = [&] {
        return il::verify({{code.data(), static_cast<std::uint32_t>(code.size())},
                           0, 1, 2, false, true, &summary, nullptr, &input});
    };
    const auto deny = [&] {
        try {
            run();
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported && failure.il_offset == 3, failure.reason);
            return;
        }
        check(false, "unchecked constructor assignment");
    };
    deny();
    input.fixed_value_constructor = [](void*, const ir::ManagedBinding&) { return false; };
    deny();
    input.fixed_value_constructor = [](void*, const ir::ManagedBinding&) { return true; };
    const auto body = run();
    const auto& invoke = body.sites.at(1);
    check(invoke.op == ManagedOp::Call && invoke.binding.constructor && invoke.il_offset == 3 &&
          invoke.roots == std::vector<ir::Root>{{0, cell}, {1, {Kind::ByRef, cell.type}}},
          "missing value constructor call or receiver roots");
    auto& receiver = summary.arguments.front();
    receiver.read_before_write = true;
    deny();
    receiver.read_before_write = false;
    receiver.must_write_normal = false;
    deny();
    receiver.must_write_normal = true;
    receiver.may_escape = true;
    deny();
    receiver.may_escape = false;
    receiver.referent = node.type;
    deny();
}

void test_partial_outputs() {
    il::ManagedInput input;
    input.locals = {cell};
    input.result = i32;
    il::WriteSummary summary;
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        if (op == ManagedOp::Call) {
            const ValueType reference{Kind::ByRef, cell.type};
            return ir::ManagedBinding{token, {}, {}, {reference, reference}};
        }
        return ir::ManagedBinding{token, cell, i32, {}};
    };
    input.write_summary = [](void* context, const ir::ManagedBinding&, std::uint32_t)
        -> const il::WriteSummary* {
        return static_cast<il::WriteSummary*>(context);
    };
    input.project_local_field = [](void*, std::uint32_t id, std::uint32_t) {
        return il::WriteField{id - 0x04000001, 2, 1, i32.type};
    };
    summary.complete = true;
    summary.arguments = {{false, false, true, false, cell.type, {2, 0, 1, 1}},
                         {false, false, true, false, cell.type, {2, 0, 2, 2}}};
    auto& second = summary.arguments[1];
    const auto run = [&](const BytesList& code) {
        return il::verify({{code.data(), static_cast<std::uint32_t>(code.size())},
                           0, 1, 2, false, true, &summary, nullptr, &input});
    };
    const auto deny = [&](const BytesList& code, std::uint32_t at) {
        try {
            run(code);
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported && failure.il_offset == at, failure.reason);
            return;
        }
        check(false, "missing local field proof");
    };
    // Different output positions may independently fill different fields
    // of one actual. Their postconditions must not satisfy each other's reads.
    const BytesList both{0x12, 0, 0x12, 0, 0x28, 1, 0, 0, 6, 6, 0x26, 0x16, 0x2a};
    run(both);
    second.read_before_write = true;
    second.fields.required = 1;
    deny(both, 4);
    BytesList prior{0x12, 0, 0x17, 0x7d, 1, 0, 0, 4};
    prior.insert(prior.end(), both.begin(), both.end());
    run(prior);
    second.fields.required = 2;
    deny(prior, 12);
    second.read_before_write = false;
    second.fields.required = 0;
    second.fields.possible = 1;
    deny(both, 4);
    second.fields.guaranteed = 1;
    deny(both, 9);
    second.fields.padded = true;
    deny(both, 4);
}

void test_local_field_writes() {
    il::ManagedInput input;
    input.arguments = {i32};
    input.locals = {cell};
    input.result = i32;
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        return ir::ManagedBinding{token, cell, i32, {}};
    };
    const auto project = [](void*, std::uint32_t id, std::uint32_t owner) {
        check(owner == cell.type, "wrong local field owner");
        return il::WriteField{id - 0x04000001, 2, 1, i32.type};
    };
    const auto store = [](std::uint8_t field) {
        return BytesList{0x12, 0, 0x17, 0x7d, field, 0, 0, 4};
    };
    const auto append = [](BytesList& body, const BytesList& more) {
        body.insert(body.end(), more.begin(), more.end());
    };
    auto read = store(1);
    append(read, {6, 0x7b, 1, 0, 0, 4, 0x2a});
    rejects(read, input, Error::Unsupported, 3);
    input.project_local_field = project;
    verify(read, input, 8, false);
    read[10] = 2;
    rejects(read, input, Error::Unsupported, 9);

    auto raw = store(1);
    append(raw, {6, 0x26, 0x16, 0x2a});
    rejects(raw, input, Error::Unsupported, 8);
    auto full = store(1);
    append(full, store(2));
    append(full, {6, 0x26, 0x16, 0x2a});
    verify(full, input, 8, false);
    input.project_local_field = [](void*, std::uint32_t id, std::uint32_t) {
        return il::WriteField{id - 0x04000001, 2, 1, i32.type, 8, true};
    };
    // Without a plan-level raw-byte guard, ldloc on a padded logical-only local rejects.
    rejects(full, input, Error::Unsupported, 16);
    std::vector<std::uint32_t> forbidden;
    input.forbid_raw_bytes = [](void* ctx, std::uint32_t type, std::uint32_t) {
        static_cast<std::vector<std::uint32_t>*>(ctx)->push_back(type);
    };
    const auto verify_guarded = [&](const BytesList& code, std::uint32_t stack = 8) {
        return il::verify({{code.data(), static_cast<std::uint32_t>(code.size())},
                           static_cast<std::uint32_t>(input.arguments.size()),
                           static_cast<std::uint32_t>(input.locals.size()), stack, false,
                           input.result.kind != Kind::Void, &forbidden, nullptr, &input});
    };
    const auto reject_guarded = [&](const BytesList& code, std::uint32_t at) {
        try {
            verify_guarded(code);
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported && failure.il_offset == at, failure.reason);
            return;
        }
        check(false, "padded local escape was not rejected");
    };
    // Local pop and ldloca; pop observe no padding bytes and emit no plan guard.
    verify_guarded(full);
    check(forbidden.empty(), "purely local pop must not emit forbid_raw_bytes");
    auto padded_pop = store(1);
    append(padded_pop, store(2));
    append(padded_pop, {0x12, 0, 0x26, 0x16, 0x2a}); // ldloca 0; pop
    verify_guarded(padded_pop);
    check(forbidden.empty(), "ldloca; pop must not emit forbid_raw_bytes");
    // Bypass #1: ldloc 0; stloc 1 keeps local 1 logical_only, so ldloca 1; ldobj/service still rejects.
    input.locals = {cell, cell};
    auto copy_then_raw = store(1);
    append(copy_then_raw, store(2));
    append(copy_then_raw, {6, 0x0b, 0x12, 1, 0x71, 1, 0, 0, 2, 0x26, 0x16, 0x2a}); // ldloc.0; stloc.1; ldloca 1; ldobj
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        if (op == ManagedOp::LoadIndirect) return ir::ManagedBinding{token, {}, cell, {}};
        return ir::ManagedBinding{token, cell, i32, {}};
    };
    reject_guarded(copy_then_raw, 20);
    // ldloc.0; dup; stloc.1; pop; ldloca 1; ldobj also stays logical_only.
    auto dup_copy_raw = store(1);
    append(dup_copy_raw, store(2));
    append(dup_copy_raw, {6, 0x25, 0x0b, 0x26, 0x12, 1, 0x71, 1, 0, 0, 2, 0x26, 0x16, 0x2a});
    reject_guarded(dup_copy_raw, 22);
    // Even if local 1 was previously whole-written (initobj), stloc.1 from logical_only downgrades it.
    BytesList downgrade{0x12, 1, 0xfe, 0x15, 1, 0, 0, 2};
    append(downgrade, store(1));
    append(downgrade, store(2));
    append(downgrade, {6, 0x0b, 0x12, 1, 0x71, 1, 0, 0, 2, 0x26, 0x16, 0x2a});
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        if (op == ManagedOp::InitObject || op == ManagedOp::LoadIndirect) {
            return ir::ManagedBinding{token, {}, cell, {}};
        }
        return ir::ManagedBinding{token, cell, i32, {}};
    };
    reject_guarded(downgrade, 28);
    // Box of a logical-only padded value must stay rejected.
    input.locals = {cell};
    auto padded_box = store(1);
    append(padded_box, store(2));
    append(padded_box, {6, 0x8c, 1, 0, 0, 2, 0x26, 0x16, 0x2a}); // ldloc.0; box cell; pop
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        if (op == ManagedOp::Box) return ir::ManagedBinding{token, {}, cell, {}};
        return ir::ManagedBinding{token, cell, i32, {}};
    };
    reject_guarded(padded_box, 17);
    // Direct ldloca 0; ldobj and ldloca 0; call service reject even with forbid_raw_bytes.
    auto padded_raw = store(1);
    append(padded_raw, store(2));
    append(padded_raw, {0x12, 0, 0x71, 1, 0, 0, 2, 0x26, 0x16, 0x2a}); // ldloca 0; ldobj cell; pop
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        if (op == ManagedOp::LoadIndirect) return ir::ManagedBinding{token, {}, cell, {}};
        return ir::ManagedBinding{token, cell, i32, {}};
    };
    reject_guarded(padded_raw, 18);
    auto padded_service = store(1);
    append(padded_service, store(2));
    append(padded_service, {0x12, 0, 0x28, 1, 0, 0, 6, 0x16, 0x2a}); // ldloca 0; call service(ref cell)
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        if (op == ManagedOp::Call) {
            ir::ManagedBinding b{token, {}, {}, {{Kind::ByRef, cell.type}}};
            b.service = 1;
            return b;
        }
        return ir::ManagedBinding{token, cell, i32, {}};
    };
    reject_guarded(padded_service, 18);
    // Bypass #2/#3: non-service call on ldloca or ldloc records forbid_raw_bytes for cell.type.
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        if (op == ManagedOp::Call) {
            return ir::ManagedBinding{token, {}, {}, {{Kind::ByRef, cell.type}}};
        }
        return ir::ManagedBinding{token, cell, i32, {}};
    };
    forbidden.clear();
    verify_guarded(padded_service);
    check(forbidden.size() == 1 && forbidden[0] == cell.type, "managed ref call must record forbid_raw_bytes");
    input.forbid_raw_bytes = nullptr;
    rejects(padded_service, input, Error::Unsupported, 18);
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        return ir::ManagedBinding{token, cell, i32, {}};
    };

    // Both predecessors must have established the particular field.
    input.project_local_field = project;
    BytesList join{2, 0x2d, 10};
    append(join, store(1));
    append(join, {0x2b, 8});
    append(join, store(1));
    append(join, {0x12, 0, 0x7b, 1, 0, 0, 4, 0x2a});
    verify(join, input, 8, false);
    join[17] = 2;
    rejects(join, input, Error::Unsupported, 23);
    join[7] = 2;
    join[17] = 1;
    rejects(join, input, Error::Unsupported, 23);

    // The throw may be earlier than the store. Do not send a success
    // postcondition to the catch continuation.
    auto guarded = store(1);
    append(guarded, {0xde, 3, 0x26, 0xde, 0, 0x12, 0, 0x7b, 1, 0, 0, 4, 0x2a});
    input.regions = {{0, 0, 10, 10, 3, node.type}};
    rejects(guarded, input, Error::Unsupported, 15);
    input.regions.clear();

    // 1024 blocks and 1024 whole-local words per block exactly consume
    // the map budget. The first field column needs a separate reservation.
    input.locals.resize(UINT16_MAX, i32);
    BytesList quota{2, 0x2d, 0};
    for (int i = 0; i < 1022; ++i) {
        append(quota, {0x2b, 0});
    }
    const auto site = static_cast<std::uint32_t>(quota.size()) + 3;
    append(quota, store(1));
    append(quota, {0x16, 0x2a});
    rejects(quota, input, Error::LimitExceeded, site);
    input.locals.resize(1);

    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        if (op == ManagedOp::FieldAddress) return ir::ManagedBinding{token, cell, cell, {}};
        return ir::ManagedBinding{token, {}, cell, {}};
    };
    input.project_local_field = [](void*, std::uint32_t, std::uint32_t) {
        return il::WriteField{0, 2, 1, cell.type};
    };
    // initobj on one projected field must never mark the whole root.
    rejects({0x12, 0, 0x7c, 1, 0, 0, 4, 0xfe, 0x15, 1, 0, 0, 2, 0x16, 0x2a},
            input, Error::Unsupported, 7);
}

void test_sibling_references() {
    il::ManagedInput input;
    input.arguments = {i32, node, array};
    input.result = {Kind::Ref, 7};
    input.compatible = [](void*, ValueType actual, ValueType expected) {
        return actual == expected || (actual.kind == Kind::Ref && expected.kind == Kind::Ref &&
               (expected.type == 7 || (expected.type == 8 && actual.type == node.type)));
    };
    // Each incoming type must be compatible with the proposed ancestor.
    BytesList code{2, 0x2d, 3, 3, 0x2b, 1, 4, 0x2a};
    rejects(code, input, Error::Unsupported, 7);
    input.common_reference = [](void*, std::uint32_t, std::uint32_t) { return 8u; };
    rejects(code, input, Error::Unsupported, 7);
    std::swap(code[3], code[6]);
    rejects(code, input, Error::Unsupported, 7);
    input.common_reference = [](void*, std::uint32_t, std::uint32_t) { return 7u; };
    verify(code, input);
    std::swap(code[3], code[6]);
    verify(code, input);
}

void test_handlers_and_merges() {
    il::ManagedInput input;
    input.result = i32;
    // try { leave end; } filter { pop; 1; endfilter; } catch { pop; leave end; }
    input.regions = {{1, 0, 2, 6, 3, 2}};
    input.exception_type = 10;
    const auto body = verify({0xde, 7, 0x26, 0x17, 0xfe, 0x11, 0x26, 0xde, 0, 0x17, 0x2a}, input);
    check(body.blocks.size() == 4 && body.blocks[1].stack_height == 1 &&
          body.blocks[2].stack_height == 1 && body.blocks[3].stack_height == 0,
          "implicit handler and filter entries");
    check(body.sites[0].op == ManagedOp::Leave && body.sites[0].binding.symbol == 9 &&
          body.sites[1].op == ManagedOp::EndFilter && body.regions == input.regions,
          "exception continuation mapping");
    input.regions.clear();
    // Equal heights at the join, different kinds: reference versus integer.
    rejects({0x17, 0x2d, 3, 0x16, 0x2b, 1, 0x14, 0x26, 0x16, 0x2a}, input, Error::BadImage, 7);
    input.arguments = {i32};
    rejects({2, 0x2d, 3, 0x16, 0x2b, 1, 0x14, 0x26, 0x16, 0x2a}, input, Error::BadImage, 7);
    input.locals = {i32};
    rejects({6, 0x2a}, input, Error::Unsupported, 0);

    // A store dominating the try entry is complete on every exceptional
    // edge. The same store inside the try does not establish that guarantee.
    const BytesList guarded{0x17, 0x0a, 0xde, 5, 0x26, 6, 0x26, 0xde, 0, 6, 0x2a};
    input.regions = {{0, 2, 2, 4, 5, 10}};
    check(verify(guarded, input, 1, false).regions == input.regions, "try-entry assignments");
    input.regions = {{0, 0, 4, 4, 5, 10}};
    rejects(guarded, input, Error::Unsupported, 5);

    // A dead try must not create executable finally obligations with a
    // fictitious method-entry assignment state. Its signature is still checked.
    input.regions = {{2, 5, 2, 7, 3, 0}};
    BytesList cold{0x17, 0x2d, 7, 0x17, 0x0a, 0xde, 3, 6, 0x26, 0xdc, 0x17, 0x2a};
    check(verify(cold, input, 1, false).regions.empty(), "unreachable try");
    cold[4] = 0x26;
    rejects(cold, input, Error::Unsupported, 7);
}

void test_stable_handler_reference() {
    il::ManagedInput input;
    input.locals = {node};
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        return op == ManagedOp::NewObject ? ir::ManagedBinding{token, node, {}, {i32}}
                                          : ir::ManagedBinding{token, {}, {}, {node}};
    };
    input.regions = {{2, 7, 2, 9, 7, 0}};
    BytesList body{0x17, 0x73, 1, 0, 0, 6, 0x0a, 0xde, 7, 6, 0x28, 2, 0, 0, 6, 0xdc, 0x2a};
    const auto argument = [&](const BytesList& code) {
        const auto checked = verify(code, input, 1, false);
        return checked.sites[checked.sites.size() - 2].input_facts.at(0);
    };
    check(argument(body).object_type == node.type, "stable reference in finally");
    body.insert(body.begin() + 7, {0x14, 0x0a});
    input.regions = {{2, 7, 4, 11, 7, 0}};
    check(argument(body).kind == ir::FactKind::Unknown, "mutable reference in finally");
}

void test_switch_edges() {
    il::ManagedInput input;
    input.arguments = {i32};
    input.result = i32;
    BytesList code{2, 0x45, 3, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 2, 0, 0, 0,
                   0x16, 0x2a, 0x17, 0x2a, 0x18, 0x2a};
    const auto body = verify(code, input, 1);
    check(body.blocks.size() == 4 && body.sites.size() == 1 &&
          body.sites[0].op == ManagedOp::Switch && body.sites[0].source == 1 &&
          body.sites[0].count == 1 &&
          body.sites[0].switch_fallthrough == 18 && body.sites[0].switch_selector > UINT32_MAX &&
          body.sites[0].switch_targets == std::vector<std::uint32_t>{20, 22, 20},
          "switch duplicate destinations and fallthrough");
    input.argument_facts = {{ir::FactKind::I32, 1}};
    const auto selected = verify(code, input);
    check(selected.blocks.size() == 2 && selected.sites[0].switch_selector == 1 &&
          selected.instructions[2].il_offset == 22, "proven selector");
    input.argument_facts = {{ir::FactKind::I32, UINT32_MAX}};
    const auto negative = verify(code, input);
    check(negative.blocks.size() == 2 && negative.sites[0].switch_selector == UINT32_MAX &&
          negative.instructions[2].il_offset == 18, "negative selector takes default");
    code[6] = 3;
    // The malformed table destination is cold under the negative selector.
    rejects(code, input, Error::BadImage, 21);
    code[0] = 0x14;
    rejects(code, input, Error::BadImage, 1);
    rejects({2, 0x45, 0, 0, 0, 0}, input, Error::BadImage, 1);
    check(verify({2, 0x45, 0, 0, 0, 0, 0x17, 0x2a}, input).blocks.size() == 2,
          "empty switch table falls through");
}

void test_fact_merge() {
    using F = ir::Fact;
    using K = ir::FactKind;
    const F a{K::Array, 2, 17}, b{K::Array, 3, 17}, c{K::Array, 2, 18};
    check(ir::meet_fact(a, b) == F{K::NonNull, 0, 17}, "different lengths lost element");
    check(ir::meet_fact(a, c) == F{K::Array, 2}, "different elements lost length");
    check(ir::meet_fact(b, c) == F{K::NonNull}, "different arrays lost non-nullness");
    check(ir::meet_fact(a, {K::Null}) == F{K::MaybeArray, 0, 17}, "array became non-null");
    check(ir::meet_fact({K::StringLiteral, 2}, {K::StringLiteral, 3}) == F{K::NonEmptyString},
          "nonempty string merge");
    check(ir::meet_fact({K::NonEmptyString}, {K::StringLiteral, 0}) == F{K::NonNull},
          "empty strings cannot be nonempty");
    const F x{K::Fresh, 1, 0, 8}, y{K::Fresh, 2, 0, 8};
    std::vector<F> facts{x, x};
    check(ir::meet_facts(facts, {x, y}) && facts[0] == F{K::NonNull, 0, 0, 8} &&
          facts[0] == facts[1] && !ir::meet_facts(facts, {x, y}), "aliased snapshots converge");
}

void test_optional_vector() {
    il::ManagedInput input;
    input.result = i32;
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        return op == ManagedOp::LoadStatic ? ir::ManagedBinding{token, {}, array, {}}
                                           : ir::ManagedBinding{token, {}, i32, {array}};
    };
    input.maybe_array = [](void*, ValueType type) {
        return type == array ? ir::Fact{ir::FactKind::MaybeArray, 0, cell.type} : ir::Fact{};
    };
    const BytesList nullable{0x7e, 1, 0, 0, 4, 0x25, 0x2d, 3, 0x26, 0x16, 0x2a,
                             0x28, 1, 0, 0, 6, 0x2a};
    const auto body = verify(nullable, input);
    check(body.proofs.empty() && body.sites.back().input_facts.at(0) ==
          ir::Fact{ir::FactKind::MaybeArray, 0, cell.type}, "optional vector is not a non-null proof");
    const BytesList length{0x7e, 1, 0, 0, 4, 0x8e, 0x2d, 2, 0x16, 0x2a, 0x17, 0x2a};
    input.element = [](void*, std::uint32_t) { return cell; };
    check(verify(length, input).proofs.empty(), "optional vector length remains unknown");
}

void test_null_cast() {
    il::ManagedInput input;
    input.result = i32;
    input.bind = [](void*, ManagedOp, std::uint32_t, std::uint32_t) {
        return ir::ManagedBinding{node.type, node, node, {}};
    };
    BytesList cast{0x14, 0x75, 2, 0, 0, 2, 0x2c, 2, 0x16, 0x2a, 0x17, 0x2a};
    for (const auto op : {0x75u, 0x74u}) {
        cast[1] = static_cast<std::uint8_t>(op);
        const auto body = verify(cast, input);
        check(body.sites.size() == 2 && body.proofs.size() == 1 && body.proofs.front().taken,
              "null cast branch keeps the cast");
    }
}

void test_local_allocation() {
    il::ManagedInput input;
    input.primitive = [](void*, std::uint8_t element) { return 100u + element; };
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        return ir::ManagedBinding{token, cell, {}, {{Kind::ByRef, 103}, i32}};
    };
    BytesList code{0x1e, 0xe0, 0xfe, 0x0f, 0x1a, 0x73, 1, 0, 0, 6, 0x26, 0x2a};
    rejects(code, input, Error::Unsupported, 2);
    input.local_allocation = [](void*, std::uint32_t) { return ValueType{Kind::ByRef, 103}; };
    const auto body = verify(code, input, 2);
    const auto& allocation = body.sites[0];
    check(allocation.op == ManagedOp::LocalAlloc && allocation.source == allocation.destination &&
          allocation.count == 1 && allocation.result == ValueType{Kind::ByRef, 103}, "bounded stack allocation");
    code[4] = 0x1b;
    rejects(code, input, Error::Unsupported, 2);
    code[4] = 0x25;
    rejects(code, input, Error::Unsupported, 2);
}

void test_static_interface() {
    il::ManagedInput input;
    input.result = i32;
    const BytesList code{0x17, 0xfe, 0x16, 2, 0, 0, 2, 0x28, 1, 0, 0, 6, 0x2a};
    rejects(code, input, Error::Unsupported, 1);
    input.bind_static_virtual = [](void*, std::uint32_t token, std::uint32_t constraint,
                                   std::uint32_t, bool) {
        check(token == 0x06000001 && constraint == 0x02000002, "static binding inputs");
        ir::ManagedBinding binding{19, {}, i32, {i32}};
        binding.constrained_type = cell.type;
        return binding;
    };
    const auto body = verify(code, input);
    check(body.sites.size() == 1 && body.sites.front().op == ManagedOp::Call &&
          body.sites.front().binding.symbol == 19 && body.sites.front().count == 1,
          "static interface consumes no receiver");
    input.bind_static_virtual = [](void*, std::uint32_t, std::uint32_t, std::uint32_t, bool) {
        return ir::ManagedBinding{19, {}, i32, {i32}};
    };
    rejects(code, input, Error::BadImage, 1);
}

void test_pending_joins() {
    il::ManagedInput input;
    input.arguments = {i32};
    input.locals = {cell, cell};
    input.result = i32;
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        check(op == ManagedOp::InitObject, "unexpected pending-address consumer");
        return ir::ManagedBinding{token, {}, cell, {}};
    };
    // Both arms keep the same ldloca below the branch condition.
    const auto pass = verify({0x12, 0, 2, 0x2d, 1, 0, 0xfe, 0x15, 1, 0, 0, 2, 6, 0x26, 0x17, 0x2a},
                             input, 2, false);
    check(pass.sites[1].op == ManagedOp::InitObject, "lost pending local at join");
    // Equal stack types do not establish equal producers, even for the same local.
    for (std::uint8_t local : BytesList{0, 1}) {
        rejects({2, 0x2c, 4, 0x12, 0, 0x2b, 2, 0x12, local, 0xfe, 0x15, 1, 0, 0, 2, 0x17, 0x2a},
                input, Error::Unsupported, 9);
    }
    rejects({0x12, 0, 0x2b, 0, 2, 0x2d, 0xfd, 0xfe, 0x15, 1, 0, 0, 2, 0x17, 0x2a},
            input, Error::Unsupported, 4);
    rejects({0x12, 0, 0x2b, 0, 0x26, 0x17, 0x2a}, input, Error::Unsupported, 4);
}

void test_proven_output() {
    il::ManagedInput input;
    input.locals = {i32, i32};
    input.result = i32;
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        const ValueType address{Kind::ByRef, i32.type};
        ir::ManagedBinding binding{token, {}, {}, {token == 0x06000003 ? address : i32, address}};
        binding.writes_last_argument = token != 0x06000002;
        return binding;
    };
    BytesList body{0x17, 0x12, 0, 0x28, 1, 0, 0, 6, 6, 0x2a};
    check(verify(body, input, 2, false).sites[1].binding.writes_last_argument, "verified output");
    body[4] = 2;
    rejects(body, input, Error::Unsupported, 3);
    rejects({0x12, 1, 0x12, 0, 0x28, 3, 0, 0, 6, 6, 0x2a}, input, Error::Unsupported, 4);
    input.arguments = {node};
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        ir::ManagedBinding binding{token, node, {}, {{Kind::ByRef, i32.type}}};
        binding.writes_last_argument = token == 0x06000001;
        return binding;
    };
    body[0] = 2;
    body[3] = 0x6f;
    rejects(body, input, Error::Unsupported, 3);
    body[4] = 1;
    check(verify(body, input, 2, false).sites[2].binding.writes_last_argument, "certified virtual output");
}

void test_borrowed_field() {
    il::ManagedInput input;
    input.arguments = {cell};
    input.result = {Kind::ByRef, i32.type};
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        return ir::ManagedBinding{token, cell, {Kind::ByRef, i32.type}, {}};
    };
    const BytesList field{0x0f, 0, 0x7b, 1, 0, 0, 4, 0x2a};
    rejects(field, input, Error::Unsupported, 7);
    input.returns_borrowed_field = true;
    check(verify(field, input).sites.back().op == ManagedOp::Return, "borrowed field return");
    rejects({0x0f, 0, 0x2a}, input, Error::Unsupported, 0);
    input.result.type = cell.type;
    rejects(field, input, Error::BadImage, 7);
}

void test_readonly_field_address() {
    il::ManagedInput input;
    input.arguments = {node};
    input.result = {Kind::ByRef, 103};
    input.primitive = [](void*, std::uint8_t element) { return 100u + element; };
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        return ir::ManagedBinding{token, node, {Kind::I32, 103}, {}};
    };
    const BytesList body{2, 0x7c, 1, 0, 0, 4, 0x2a};
    rejects(body, input, Error::Unsupported, 6);
    input.returns_readonly_field_address = true;
    check(verify(body, input).sites.back().op == ManagedOp::Return, "read-only field borrow");
    input.result.type = 105;
    rejects(body, input, Error::Unsupported, 0);
}

void test_borrowed_argument() {
    il::ManagedInput input;
    input.arguments = {{Kind::ByRef, cell.type}};
    input.result = {Kind::ByRef, i32.type};
    input.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        const ValueType address{Kind::ByRef, i32.type};
        return token == 0x06000001
            ? ir::ManagedBinding{token, {}, address, {{Kind::ByRef, cell.type}}}
            : ir::ManagedBinding{token, {}, address, {address, i32}};
    };
    const BytesList first{2, 0x28, 1, 0, 0, 6, 0x2a};
    rejects(first, input, Error::Unsupported, 6);
    input.returns_borrowed_argument = true;
    check(verify(first, input).sites.back().op == ManagedOp::Return, "borrowed argument");
    input.arguments.push_back(i32);
    const BytesList indexed{2, 0x28, 1, 0, 0, 6, 3, 0x28, 2, 0, 0, 6, 0x2a};
    check(verify(indexed, input).sites.back().op == ManagedOp::Return, "indexed borrow");
    auto altered = indexed;
    altered[6] = 0x17;
    rejects(altered, input, Error::Unsupported, 0);
}

void test_immediate_address_load() {
    il::ManagedInput caller;
    caller.locals = {{Kind::I32, 102}};
    caller.bind = [](void*, ManagedOp, std::uint32_t token, std::uint32_t) {
        return ir::ManagedBinding{token, {}, {}, {node, {Kind::ByRef, 102}}};
    };
    const BytesList handoff{0x16, 0x0a, 0x14, 0x12, 0, 0x28, 1, 0, 0, 6, 0x2a};
    const auto fresh = verify(handoff, caller, 2, false).sites.back().input_facts;
    check(fresh.back() == ir::Fact{ir::FactKind::InitialByte, 0}, "initial address proof");
    auto alias = handoff;
    alias.insert(alias.begin(), {0x12, 0, 0x26});
    const auto exposed = verify(alias, caller).sites.back().input_facts;
    check(exposed.back() == ir::Fact{ir::FactKind::NonNull},
          "address already exposed");
    auto bypass = handoff;
    bypass.insert(bypass.begin(), {0x17, 0x2d, 2});
    const auto unstored = verify(bypass, caller).sites.back().input_facts;
    check(unstored.back() == ir::Fact{ir::FactKind::NonNull},
          "entry bypasses initializing store");

    il::ManagedInput callee;
    callee.arguments = {node, {Kind::ByRef, 102}};
    callee.argument_facts = fresh;
    callee.describe = [](void*, std::uint32_t id) { return ValueType{Kind::I32, id}; };
    callee.primitive = [](void*, std::uint8_t element) { return 100u + element; };
    const BytesList first{3, 0x47, 0x2c, 1, 0, 0x2a};
    const auto proof = verify(first, callee);
    check(proof.proofs.size() == 1 && proof.proofs[0].taken, "first byte load");
    auto written = first;
    written.insert(written.begin(), {3, 0x17, 0x52});
    check(verify(written, callee).proofs.empty(), "intervening write");
    check(verify({3, 0x47, 0x2c, 0xfc, 0x2a}, callee).proofs.empty(), "entry backedge");
    // Storage exists even when the stored byte has no known value.
    callee.argument_facts = exposed;
    check(verify(first, callee).proofs.empty(), "exposed address granted an initial byte");
    callee.argument_facts = unstored;
    check(verify(first, callee).proofs.empty(), "bypassed store granted an initial byte");
}

void test_native_remainder() {
    il::ManagedInput input;
    input.arguments = {{Kind::NativeInt, 0}};
    input.result = i32;
    // Native length >> 6, minus one, modulo 64.
    BytesList code{2, 0x1c, 0x64, 0x17, 0x59, 0x1f, 64, 0xd3, 0x5e, 0x69, 0x2a};
    const auto body = verify(code, input, 2);
    const auto checked_remainder = [](const auto& method, std::size_t position) {
        const auto& ins = method.instructions.at(position);
        const auto& site = method.sites.at(ins.y);
        check(ins.op == Op::Managed && site.op == ManagedOp::Numeric &&
              site.binding.numeric == ir::Numeric::RemUn && site.count == 2 &&
              site.binding.value.kind == Kind::NativeInt && site.result.kind == Kind::NativeInt,
              "native remainder requires an exception-aware site");
    };
    check(body.instructions[2].op == Op::ShrUn64 && body.instructions[4].op == Op::SubNativeI32,
          "native arithmetic");
    checked_remainder(body, 7);
    code[6] = 0;
    checked_remainder(verify(code, input, 2), 7);
    checked_remainder(verify({2, 2, 0x5e, 0x69, 0x2a}, input), 2);
    rejects({2, 0x14, 0x5e, 0x69, 0x2a}, input, Error::BadImage, 2);
}

void test_whole_local_writes() {
    il::ManagedInput input;
    input.locals = {cell};
    input.result = i32;
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        ir::ManagedBinding binding{};
        binding.symbol = token;
        if (op == ManagedOp::InitObject) {
            binding.value = cell;
        } else {
            binding.owner = cell;
            binding.constructor = token == 0x06000001 || token == 0x06000003;
            binding.writes_receiver = token == 0x06000003;
        }
        return binding;
    };
    // ldloca.s V_0; initobj Cell; ldloc.0; pop; ldc.i4.1; ret.
    const auto body = verify({0x12, 0, 0xfe, 0x15, 1, 0, 0, 2, 6, 0x26, 0x17, 0x2a},
                             input, 1, false);
    check(body.sites[1].op == ManagedOp::InitObject, "missing whole local write");
    rejects({0x12, 0, 0x25, 0x26, 0x26, 0x17, 0x2a}, input, Error::Unsupported, 2);

    // A value constructor on a proven cold edge establishes the signature
    // state on normal return. An arbitrary instance method cannot do this.
    BytesList ctor{0x17, 0x2d, 9, 0x12, 0, 0x28, 1, 0, 0, 6, 6, 0x26, 0x17, 0x2a};
    check(verify(ctor, input, 1, false).proofs.size() == 1, "cold constructor signature");
    ctor[6] = 2;
    rejects(ctor, input, Error::Unsupported, 5);
    ctor[6] = 1;
    ctor[0] = 0x16;
    rejects(ctor, input, Error::Unsupported, 5);
    ctor[6] = 3;
    check(verify(ctor, input, 1, false).sites[1].binding.writes_receiver,
          "certified value constructor initializes the receiver");
}

// Exercise substitution independently of the callee analysis. Encodings
// include a non-final output, two distinct locals and an alias of one local.
void test_output_substitution() {
    static constexpr ValueType address{Kind::ByRef, i32.type};
    struct Fixture {
        ir::ManagedBinding call{17, {}, {}, {address, i32, address}};
        il::WriteSummary summary;
        unsigned queries = 0;
        unsigned accept_queries = UINT32_MAX;
    } fixture;
    const il::WriteEffect complete{false, true, true, false, i32.type};
    auto& summary = fixture.summary;
    summary.complete = true;
    summary.arguments = {complete, {}, complete};
    il::ManagedInput input;
    input.locals = {i32, i32};
    input.result = i32;
    input.bind = [](void* context, ManagedOp, std::uint32_t, std::uint32_t) {
        return static_cast<Fixture*>(context)->call;
    };
    input.write_summary = [](void* context, const ir::ManagedBinding&, std::uint32_t)
        -> const il::WriteSummary* {
        auto& f = *static_cast<Fixture*>(context);
        return ++f.queries <= f.accept_queries ? &f.summary : nullptr;
    };
    const auto run = [&](const BytesList& code, bool init = false) {
        fixture.queries = 0;
        return il::verify({{code.data(), static_cast<std::uint32_t>(code.size())},
                           static_cast<std::uint32_t>(input.arguments.size()), 2, 3, init,
                           true, &fixture, nullptr, &input});
    };
    const auto deny = [&](const BytesList& code, std::uint32_t at, Error expected = Error::Unsupported) {
        try {
            run(code);
        } catch (const Failure& failure) {
            check(failure.code == expected && failure.il_offset == at, failure.reason);
            return;
        }
        check(false, "unproven output accepted");
    };
    const BytesList pair{0x12, 1, 0x17, 0x12, 0, 0x28, 1, 0, 0, 6, 6, 7, 0x58, 0x2a};
    const auto body = run(pair);
    check(body.sites.at(2).roots.size() == 2 && body.sites.at(2).il_offset == 5,
          "byref roots or call omitted");
    auto alias = pair;
    alias[1] = 0;
    // Two full writes to V_0 cannot establish V_1. Both positions must
    // independently permit uninitialized storage, even for an exact alias.
    deny(alias, 11);
    alias[11] = 0x06;
    run(alias);
    summary.arguments[0].read_before_write = true;
    deny(alias, 5);
    summary.arguments[0] = complete;
    summary.arguments[2].must_write_normal = false;
    deny(alias, 5);
    summary.arguments[2] = complete;
    summary.arguments[2].may_escape = true;
    deny(alias, 5);
    summary.arguments[2] = complete;

    // Already initialized V_1 may be read as a ref while V_0 is assigned.
    // Reverse the argument order, and ensure V_0 still requires proof.
    BytesList mixed{0x17, 0x0b};
    mixed.insert(mixed.end(), pair.begin(), pair.end());
    summary.arguments[0] = {true, false, true, false, i32.type};
    run(mixed);
    std::swap(mixed[3], mixed[6]);
    deny(mixed, 7);
    std::swap(summary.arguments[0], summary.arguments[2]);
    run(mixed);
    summary.arguments[2] = complete;
    // A non-local address (ldarga) alongside an uninitialized out local still
    // validates the summary referent, while an uninitialized ldloca; pop fails.
    input.arguments = {i32};
    const BytesList other{0x17, 0x0b, 0x12, 1, 0x26, 0x0f, 0, 0x17, 0x12, 0,
                          0x28, 1, 0, 0, 6, 6, 0x2a};
    run(other);
    summary.arguments[0].referent = cell.type;
    deny(other, 10);
    summary.arguments[0] = complete;
    const BytesList uninit_pop{0x12, 1, 0x26, 0x0f, 0, 0x17, 0x12, 0,
                               0x28, 1, 0, 0, 6, 6, 0x2a};
    deny(uninit_pop, 2);
    input.arguments.clear();

    summary.arguments[0].read_before_write = true;
    deny(pair, 5);
    run(pair, true);
    check(!fixture.queries, "initialized inputs must not require a write proof");
    summary.arguments[0] = complete;
    summary.arguments[2].must_write_normal = false;
    deny(pair, 5);
    summary.arguments[2] = complete;
    summary.arguments[2].may_escape = true;
    deny(pair, 5);
    summary.arguments[2] = complete;
    summary.arguments[2].referent = cell.type;
    deny(pair, 5);
    summary.arguments[2] = complete;
    summary.reach_normal = false;
    deny(pair, 5);
    summary.reach_normal = true;
    summary.complete = false;
    deny(pair, 5);
    summary.complete = true;

    // The old out flag cannot override a failed or unknown summary on
    // either the pre-folding pass or the executable pass.
    fixture.call.parameters = {address};
    fixture.call.writes_last_argument = true;
    summary.arguments = {complete};
    const BytesList branching{0x16, 0x2d, 9, 0x12, 0, 0x28, 1, 0, 0, 6, 6, 0x2a, 0x17, 0x2a};
    run(branching);
    check(fixture.queries == 2, "missing structural or executable proof");
    fixture.accept_queries = 0;
    deny(branching, 5);
    fixture.accept_queries = 1;
    deny(branching, 5);
    fixture.accept_queries = UINT32_MAX;
    summary.arguments[0].read_before_write = true;
    deny(branching, 5);
    summary.arguments = {complete};
    // Successful return initializes V_0. A throw may occur before the
    // store, so the catch path does not justify the load after the join.
    const BytesList guarded{0x12, 0, 0x28, 1, 0, 0, 6, 0xde, 3, 0x26, 0xde, 0, 6, 0x2a};
    input.regions = {{0, 0, 9, 9, 3, node.type}};
    deny(guarded, 12);

    // A callvirt writer may use its declaration only after the binder
    // proves the target is a fixed instance. Keep the original null check.
    input.regions.clear();
    input.arguments = {node};
    fixture.call.owner = node;
    summary.arguments = {{}, complete};
    const BytesList instance{0x02, 0x12, 0, 0x6f, 1, 0, 0, 6, 6, 0x2a};
    deny(instance, 3);
    input.fixed_instance_call = [](void*, const ir::ManagedBinding&) { return false; };
    deny(instance, 3);
    check(!fixture.queries, "polymorphic declaration provided a write proof");
    input.fixed_instance_call = [](void*, const ir::ManagedBinding&) { return true; };
    const auto fixed = run(instance);
    const auto& invoke = fixed.sites.at(2);
    check(invoke.op == ManagedOp::CallVirt && invoke.il_offset == 3 &&
          invoke.roots == std::vector<ir::Root>{{0, node}, {3, node}, {4, address}},
          "lost callvirt receiver or output root");
    summary.arguments[1].read_before_write = true;
    deny(instance, 3);
}


void test_byte_referent() {
    il::ManagedInput input;
    input.arguments = {{Kind::ByRef, 91}, {Kind::ByRef, 91}};
    input.describe = [](void*, std::uint32_t id) { return ValueType{Kind::I32, id}; };
    input.primitive = [](void*, std::uint8_t element) { return element == 5 ? 91u : 0u; };
    // Load the source byte, then store it through the first argument.
    const BytesList copy{2, 3, 0x47, 0x52, 0x2a};
    const auto body = verify(copy, input);
    check(body.sites[2].op == ManagedOp::LoadIndirect && body.sites[2].result.type == 91 &&
          body.sites[3].op == ManagedOp::StoreIndirect && body.sites[3].binding.value.type == 91,
          "byte transfer must preserve the storage id");
    input.arguments[0].type = i32.type;
    rejects(copy, input, Error::Unsupported, 3);
    input.arguments[1].type = i32.type;
    rejects(copy, input, Error::Unsupported, 2);
    input.primitive = [](void*, std::uint8_t element) { return 100u + element; };
    input.arguments[0].type = input.arguments[1].type = 102;
    check(verify(copy, input).sites[3].binding.value.type == 102, "Boolean referent");
    const BytesList int_copy{2, 3, 0x4a, 0x54, 0x2a};
    rejects(int_copy, input, Error::Unsupported, 2);
    input.arguments[0].type = input.arguments[1].type = 108;
    check(verify(int_copy, input).sites[3].binding.value.type == 108, "Int32 referent");
    input.arguments[0].type = 103;
    input.result = i32;
    const BytesList character{2, 0x49, 0x2a};
    check(verify(character, input).sites[1].result.type == 103, "Char referent");
    input.arguments[0].type = 107;
    check(verify(character, input).sites[1].result.type == 107, "UInt16 referent");
    input.arguments[0].type = 105;
    rejects(character, input, Error::Unsupported, 1);
    input.arguments = {array};
    input.element = [](void*, std::uint32_t) { return ValueType{Kind::I32, 108}; };
    const BytesList elements{2, 0x16, 0x17, 0x9e, 2, 0x16, 0x94, 0x2a};
    const auto typed = verify(elements, input);
    check(typed.sites[1].binding.value.type == 108 && typed.sites[3].result.type == 108,
          "Int32 array element type");
    input.element = [](void*, std::uint32_t) { return ValueType{Kind::I32, 105}; };
    rejects(elements, input, Error::Unsupported, 3);
}

void test_cold_unmanaged_pointers() {
    il::ManagedInput input;
    input.arguments = {cell};
    input.locals = {{Kind::ByRef, cell.type}};
    input.result = i32;
    input.primitive = [](void*, std::uint8_t element) -> std::uint32_t {
        return element ? static_cast<std::uint32_t>(100u + element) : 0u;
    };
    input.describe = [](void*, std::uint32_t id) -> ValueType {
        if (id == cell.type) return cell;
        if (id == 100u + 0x1c) return {Kind::Ref, id};
        if (id == 100u + 0x18 || id == 100u + 0x19) return {Kind::NativeInt, id};
        if (id == 100u + 0x0a || id == 100u + 0x0b) return {Kind::I64, id};
        if (id == 100u + 0x0c) return {Kind::F32, id};
        if (id == 100u + 0x0d) return {Kind::F64, id};
        return {Kind::I32, id};
    };
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) -> ir::ManagedBinding {
        if (op == ManagedOp::Call) {
            if (token == 0x06000001u) return {token, {}, i32, {{Kind::ByRef, cell.type}}};
            if (token == 0x06000002u) return {token, cell, i32, {}};
            return {token, {}, i32, {node}};
        }
        if (op == ManagedOp::LoadField || op == ManagedOp::StoreField || op == ManagedOp::FieldAddress) {
            return {token, (token & 1u) ? cell : node, i32, {}};
        }
        throw Failure{Error::Unsupported, "unexpected test binding"};
    };

    // 1. Dead conv.u (ByRef -> NativeInt) -> call(ref cell) passes; live arm still rejects Unsupported.
    BytesList dead_call{0x16, 0x2c, 9, 0x0f, 0, 0xe0, 0x28, 1, 0, 0, 6, 0x2a, 0x17, 0x2a};
    check(verify(dead_call, input).sites.empty(), "dead unmanaged call must be pruned");
    BytesList live_call = dead_call;
    live_call[0] = 0x17;
    rejects(live_call, input, Error::Unsupported, 5);

    // 2. Dead NativeInt -> ByRef local store (stloc.0).
    const BytesList dead_stloc{0x16, 0x2c, 6, 0x0f, 0, 0xe0, 0x0a, 0x16, 0x2a, 0x17, 0x2a};
    check(verify(dead_stloc, input).sites.empty(), "dead unmanaged stloc must pass signature check");

    // 3. Dead ldind.u1 / stind.i4 on NativeInt; bad stored kind or non-pointer target still BadImage.
    const BytesList dead_ind{0x16, 0x2c, 8, 0x0f, 0, 0xe0, 0x25, 0x47, 0x54, 0x16, 0x2a, 0x17, 0x2a};
    check(verify(dead_ind, input).sites.empty(), "dead unmanaged ldind/stind must pass signature check");
    const BytesList bad_stind{
        0x16, 0x2c, 15, 0x0f, 0, 0xe0, 0x21, 0, 0, 0, 0, 0, 0, 0, 0, 0x54, 0x16, 0x2a, 0x17, 0x2a};
    rejects(bad_stind, input, Error::BadImage, 15);
    const BytesList bad_ldind{0x16, 0x2c, 3, 0x16, 0x47, 0x2a, 0x17, 0x2a};
    rejects(bad_ldind, input, Error::BadImage, 4);

    // 4. Dead value-type ldfld/stfld/instance-call on NativeInt; Ref-owner ldfld still BadImage.
    const BytesList dead_field{
        0x16, 0x2c, 27, 0x0f, 0, 0xe0, 0x7b, 1, 0, 0, 4, 0x26,
        0x0f, 0, 0xe0, 0x17, 0x7d, 1, 0, 0, 4,
        0x0f, 0, 0xe0, 0x28, 2, 0, 0, 6, 0x2a, 0x17, 0x2a};
    check(verify(dead_field, input).sites.empty(), "dead value field/method on pointer must pass");
    const BytesList bad_ref_field{0x16, 0x2c, 9, 0x0f, 0, 0xe0, 0x7b, 2, 0, 0, 4, 0x2a, 0x17, 0x2a};
    rejects(bad_ref_field, input, Error::BadImage, 6);

    // 5. Dead initblk/cpblk on NativeInt.
    const BytesList dead_blk{
        0x16, 0x2c, 16, 0x0f, 0, 0xe0, 0x16, 0x17, 0xfe, 0x18,
        0x0f, 0, 0xe0, 0x0f, 0, 0xe0, 0x17, 0xfe, 0x17, 0x17, 0x2a};
    check(verify(dead_blk, input).sites.empty(), "dead initblk/cpblk on pointer must pass");

    // 6. Dead CFG join merging NativeInt and ByRef -> NativeInt; I32 + ByRef still BadImage.
    const BytesList dead_join{
        0x16, 0x2c, 16, 0x16, 0x2c, 5, 0x0f, 0, 0xe0, 0x2b, 2, 0x0f, 0, 0x28, 1, 0, 0, 6, 0x2a, 0x17, 0x2a};
    check(verify(dead_join, input).sites.empty(), "dead NativeInt/ByRef join must pass");
    const BytesList bad_join{
        0x16, 0x2c, 16, 0x16, 0x2c, 5, 0x16, 0x00, 0x00, 0x2b, 2, 0x0f, 0, 0x28, 1, 0, 0, 6, 0x2a, 0x17, 0x2a};
    rejects(bad_join, input, Error::BadImage, 13);

    // 7. Malformed I32 -> ByRef, NativeInt -> Ref, and external checking_signatures=true still BadImage.
    const BytesList bad_i32_byref{0x16, 0x2c, 7, 0x16, 0x28, 1, 0, 0, 6, 0x2a, 0x17, 0x2a};
    rejects(bad_i32_byref, input, Error::BadImage, 4);
    const BytesList bad_ptr_ref{0x16, 0x2c, 9, 0x0f, 0, 0xe0, 0x28, 3, 0, 0, 6, 0x2a, 0x17, 0x2a};
    rejects(bad_ptr_ref, input, Error::BadImage, 6);
    input.checking_signatures = true;
    rejects({0x17, 0x2a}, input, Error::BadImage, unknown_offset);
}

}  // namespace

int main() {
    try {
        test_interior_owner();
        test_address_sites();
        test_moves_and_constructor();
        test_value_constructor_writes();
        test_partial_outputs();
        test_local_field_writes();
        test_sibling_references();
        test_handlers_and_merges();
        test_stable_handler_reference();
        test_switch_edges();
        test_native_remainder();
        test_immediate_address_load();
        test_borrowed_field();
        test_borrowed_argument();
        test_readonly_field_address();
        test_pending_joins();
        test_proven_output();
        test_static_interface();
        test_local_allocation();
        test_null_cast();
        test_optional_vector();
        test_fact_merge();
        test_whole_local_writes();
        test_output_substitution();
        test_byte_referent();
        test_cold_unmanaged_pointers();
        std::puts("Managed IR verification OK");
        return 0;
    } catch (const novaclr::Failure& error) {
        std::fprintf(stderr, "Unexpected IL %u: %s\n", error.il_offset, error.reason);
        return 1;
    }
}
