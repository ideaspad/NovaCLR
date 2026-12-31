#include "vm/exception_flow.h"

#include "base/kernel.h"
#include "gc/precise_heap.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "ir/checked.h"
#include "types/layout_table.h"
#include "vm/call_stack.h"
#include "vm/exception_driver.h"
#include "vm/managed_values.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::vm;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "exception flow assertion at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(expr) check((expr), __LINE__)

template<class Operation>
void reject(Error code, Operation operation) {
    try {
        operation();
    } catch (const Failure& failure) {
        CHECK(failure.code == code);
        return;
    }
    CHECK(false);
}

// Input IDs are opaque to the controller. This fixture's type environment
// gives tokens 10, 20, 30 one matching exception each.
bool matches(void*, std::uint32_t, std::uint32_t token, std::uint64_t root) noexcept {
    return token == root * 10;
}

void expect(ExceptionAction action, ExceptionStep step, std::uint32_t frame,
            std::uint32_t offset, std::uint64_t root) {
    CHECK(action.step == step);
    CHECK(action.frame_index == frame);
    CHECK(action.il_offset == offset);
    CHECK(action.root == root);
}

void expect_roots(const ExceptionFlow& flow, std::initializer_list<std::uint64_t> roots) {
    auto next = roots.begin();
    flow.visit_roots([&](std::uint64_t id) {
        CHECK(next != roots.end());
        CHECK(id == *next);
        ++next;
    });
    CHECK(next == roots.end());
}

constexpr ExceptionClause outer[] = {
    {ClauseKind::Filter, 0, 10, 20, 5, 10},
    {ClauseKind::Catch, 0, 10, 25, 5, 10},
    {ClauseKind::Catch, 0, 10, 30, 5, 30}
};
constexpr ExceptionClause inner[] = {
    {ClauseKind::Catch, 12, 2, 14, 2, 30},
    {ClauseKind::Finally, 0, 10, 10, 10, 0}
};
constexpr ExceptionFrame chain[] = {{0, 9, outer, 3}, {1, 0, inner, 2}};

// The caller is searched using IL 9, though the return PC is outside [0,10).
void test_filter_precedes_unwind() {
    ExceptionFlow flow(4, 8, matches, nullptr);
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    expect_roots(flow, {1});
    expect(flow.end_filter(true), ExceptionStep::Cleanup, 1, 10, 1);
    expect(flow.end_cleanup(), ExceptionStep::Pop, 1, unknown_offset, 1);
    expect(flow.popped(), ExceptionStep::Catch, 0, 20, 1);
    CHECK(flow.idle());
    expect_roots(flow, {});
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    expect(flow.end_filter(false), ExceptionStep::Cleanup, 1, 10, 1);
    expect(flow.end_cleanup(), ExceptionStep::Pop, 1, unknown_offset, 1);
    expect(flow.popped(), ExceptionStep::Catch, 0, 25, 1);
}

void test_filter_throw_boundary() {
    ExceptionFlow flow(4, 8, matches, nullptr);
    constexpr ExceptionClause helper[] = {{ClauseKind::Finally, 0, 4, 4, 3, 0}};
    const ExceptionFrame active[] = {chain[0], chain[1], {2, 1, helper, 1}};
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    // The helper's throw must not search the outer frame again.
    expect(flow.raise(2, active, 3), ExceptionStep::Cleanup, 2, 4, 2);
    expect_roots(flow, {1, 2});
    expect(flow.end_cleanup(), ExceptionStep::Pop, 2, unknown_offset, 2);
    expect(flow.popped(), ExceptionStep::Cleanup, 1, 10, 1);
    expect_roots(flow, {1});
    expect(flow.end_cleanup(), ExceptionStep::Pop, 1, unknown_offset, 1);
    expect(flow.popped(), ExceptionStep::Catch, 0, 25, 1);

    // An instruction inside the filter itself fails with no helper frames.
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    expect(flow.raise(2, chain, 2), ExceptionStep::Cleanup, 1, 10, 1);
    flow.abort();
    CHECK(flow.idle());
}

void test_nested_filters() {
    ExceptionFlow flow(4, 8, matches, nullptr);
    constexpr ExceptionClause helper[] = {
        {ClauseKind::Filter, 0, 4, 7, 2, 4},
        {ClauseKind::Catch, 0, 4, 9, 2, 20}
    };
    const ExceptionFrame active[] = {chain[0], chain[1], {2, 1, helper, 2}, {3, 0, nullptr, 0}};
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    expect(flow.raise(2, active, 3), ExceptionStep::Filter, 2, 4, 2);
    expect(flow.raise(3, active, 4), ExceptionStep::Pop, 3, unknown_offset, 3);
    expect_roots(flow, {1, 2, 3});
    expect(flow.popped(), ExceptionStep::Catch, 2, 9, 2);
    expect_roots(flow, {1});
    expect(flow.leave({2, 9, helper, 2}, 11), ExceptionStep::Resume, 2, 11, 0);
    expect(flow.end_filter(true), ExceptionStep::Cleanup, 1, 10, 1);
    expect(flow.end_cleanup(), ExceptionStep::Pop, 1, unknown_offset, 1);
    expect(flow.popped(), ExceptionStep::Catch, 0, 20, 1);
}

void test_cleanup_throw() {
    ExceptionFlow flow(4, 8, matches, nullptr);
    ExceptionFrame active[] = {chain[0], {1, 12, inner, 2}};
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    expect(flow.end_filter(true), ExceptionStep::Cleanup, 1, 10, 1);
    expect(flow.raise(3, active, 2), ExceptionStep::Catch, 1, 14, 3);
    expect_roots(flow, {1});
    expect(flow.leave({1, 14, inner, 2}, 16), ExceptionStep::Resume, 1, 16, 0);
    expect(flow.end_cleanup(), ExceptionStep::Pop, 1, unknown_offset, 1);
    expect(flow.popped(), ExceptionStep::Catch, 0, 20, 1);

    active[1].il_offset = 16;
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    expect(flow.end_filter(true), ExceptionStep::Cleanup, 1, 10, 1);
    expect(flow.raise(3, active, 2), ExceptionStep::Filter, 0, 10, 3);
    expect_roots(flow, {1, 3});
    expect(flow.end_filter(false), ExceptionStep::Pop, 1, unknown_offset, 3);
    expect_roots(flow, {3});
    expect(flow.popped(), ExceptionStep::Catch, 0, 30, 3);
    CHECK(flow.idle());
}

void test_leave_and_unhandled() {
    ExceptionFlow flow(4, 8, matches, nullptr);
    constexpr ExceptionClause regions[] = {
        {ClauseKind::Fault, 0, 2, 2, 2, 0},
        {ClauseKind::Finally, 0, 5, 5, 3, 0},
        {ClauseKind::Finally, 0, 10, 10, 4, 0}
    };
    const ExceptionFrame frame{0, 1, regions, 3};
    expect(flow.leave(frame, 8), ExceptionStep::Cleanup, 0, 5, 0);
    expect(flow.end_cleanup(), ExceptionStep::Resume, 0, 8, 0);
    expect(flow.leave(frame, 14), ExceptionStep::Cleanup, 0, 5, 0);
    expect(flow.end_cleanup(), ExceptionStep::Cleanup, 0, 10, 0);
    expect(flow.end_cleanup(), ExceptionStep::Resume, 0, 14, 0);
    expect(flow.raise(2, &frame, 1), ExceptionStep::Cleanup, 0, 2, 2);
    expect(flow.end_cleanup(), ExceptionStep::Cleanup, 0, 5, 2);
    expect(flow.end_cleanup(), ExceptionStep::Cleanup, 0, 10, 2);
    expect(flow.end_cleanup(), ExceptionStep::Pop, 0, unknown_offset, 2);
    expect(flow.popped(), ExceptionStep::Unhandled, UINT32_MAX, unknown_offset, 2);
    CHECK(flow.idle());

    // A replacement thrown during normal leave cancels the old destination.
    expect(flow.leave(frame, 14), ExceptionStep::Cleanup, 0, 5, 0);
    const ExceptionFrame replacement{0, 6, regions, 3};
    expect(flow.raise(3, &replacement, 1), ExceptionStep::Cleanup, 0, 10, 3);
    expect(flow.end_cleanup(), ExceptionStep::Pop, 0, unknown_offset, 3);
    expect(flow.popped(), ExceptionStep::Unhandled, UINT32_MAX, unknown_offset, 3);
    CHECK(flow.idle());
}

// Only two replacement dispatches can be live at once. Each new throw must
// cross the previous finally before its snapshot storage can be reused.
void test_replacement_capacity() {
    constexpr ExceptionClause nested[] = {
        {ClauseKind::Finally, 0, 2, 2, 2, 0},
        {ClauseKind::Finally, 0, 4, 4, 2, 0},
        {ClauseKind::Finally, 0, 6, 6, 2, 0}
    };
    ExceptionFrame current{0, 1, nested, 3};
    ExceptionFlow flow(2, 2, matches, nullptr);
    for (std::uint32_t i = 1; i <= 3; ++i) {
        expect(flow.raise(i, &current, 1), ExceptionStep::Cleanup, 0, 2 * i, i);
        expect_roots(flow, {i});
        current.il_offset += 2;
    }
    expect(flow.end_cleanup(), ExceptionStep::Pop, 0, unknown_offset, 3);
    expect(flow.popped(), ExceptionStep::Unhandled, UINT32_MAX, unknown_offset, 3);
    CHECK(flow.idle());
}

// The callee escapes the filter's helper, superseding the helper's exception
// but not the exception whose filter is still in progress.
void test_replacement_under_filter() {
    ExceptionFlow flow(3, 5, matches, nullptr);
    constexpr ExceptionClause helper[] = {{ClauseKind::Finally, 0, 4, 4, 3, 0}};
    ExceptionFrame active[] = {chain[0], chain[1], {2, 1, helper, 1}, {3, 0, nullptr, 0}};
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    expect(flow.raise(2, active, 3), ExceptionStep::Cleanup, 2, 4, 2);
    active[2].il_offset = 5;
    expect(flow.raise(3, active, 4), ExceptionStep::Pop, 3, unknown_offset, 3);
    expect_roots(flow, {1, 2, 3});
    expect(flow.popped(), ExceptionStep::Pop, 2, unknown_offset, 3);
    expect_roots(flow, {1, 3});
    expect(flow.popped(), ExceptionStep::Cleanup, 1, 10, 1);
    expect_roots(flow, {1});
    expect(flow.end_cleanup(), ExceptionStep::Pop, 1, unknown_offset, 1);
    expect(flow.popped(), ExceptionStep::Catch, 0, 25, 1);
    CHECK(flow.idle());
}

// One destination exits two nested finally blocks, but remains within the
// outer finally. The protected caller still needs its own catch and origin.
void test_multiple_replacements() {
    constexpr ExceptionClause regions[] = {
        {ClauseKind::Finally, 4, 2, 6, 2, 0},
        {ClauseKind::Finally, 2, 2, 4, 6, 0},
        {ClauseKind::Catch, 2, 8, 10, 2, 40},
        {ClauseKind::Finally, 0, 2, 2, 12, 0},
        {ClauseKind::Catch, 0, 14, 14, 2, 10}
    };
    ExceptionFlow flow(4, 4, matches, nullptr);
    ExceptionFrame frame{0, 0, regions, 5};
    for (std::uint32_t i = 1; i <= 3; ++i) {
        const auto action = flow.raise(i, &frame, 1, 0, {i, i + 1, frame.il_offset});
        expect(action, ExceptionStep::Cleanup, 0, 2 * i, i);
        frame.il_offset = action.il_offset;
    }
    expect_roots(flow, {1, 2, 3});
    const auto nested = flow.raise(4, &frame, 1, 0, {4, 5, 6});
    expect(nested, ExceptionStep::Catch, 0, 10, 4);
    CHECK(nested.origin.token == 4 && nested.origin.method == 5 && nested.origin.il_offset == 6);
    expect_roots(flow, {1});
    const auto outer_catch = flow.end_cleanup();
    expect(outer_catch, ExceptionStep::Catch, 0, 14, 1);
    CHECK(outer_catch.origin.token == 1 && outer_catch.origin.method == 2 && outer_catch.origin.il_offset == 0);
    CHECK(flow.idle());
}

// The popped callee must no longer count against the snapshot budget.
// Two frames remain live, and the cleanup throws with those same two frames.
void test_released_snapshots() {
    const ExceptionFrame deep[] = {chain[0], chain[1], {2, 0, nullptr, 0}};
    const ExceptionFrame local[] = {chain[0], {1, 12, inner, 2}};
    for (const auto capacity : {3u, 4u}) {
        ExceptionFlow flow(2, capacity, matches, nullptr);
        expect(flow.raise(1, deep, 3, 0, {7, 8, 9}), ExceptionStep::Filter, 0, 10, 1);
        expect(flow.end_filter(true), ExceptionStep::Pop, 2, unknown_offset, 1);
        expect(flow.popped(), ExceptionStep::Cleanup, 1, 10, 1);
        if (capacity == 3) {
            reject(Error::LimitExceeded, [&] { flow.raise(3, local, 2); });
        } else {
            expect(flow.raise(3, local, 2), ExceptionStep::Catch, 1, 14, 3);
        }
        expect_roots(flow, {1});
        expect(flow.end_cleanup(), ExceptionStep::Pop, 1, unknown_offset, 1);
        const auto resumed = flow.popped();
        expect(resumed, ExceptionStep::Catch, 0, 20, 1);
        CHECK(resumed.origin.token == 7 && resumed.origin.method == 8 && resumed.origin.il_offset == 9);
        CHECK(flow.idle());
    }
}


void test_capacity_and_recovery() {
    ExceptionFlow flow(2, 2, matches, nullptr);
    reject(Error::WrongState, [&] { flow.popped(); });
    reject(Error::BadArgument, [&] { flow.raise(0, chain, 2); });
    reject(Error::BadArgument, [&] { flow.raise(1, chain + 1, 1); });
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    reject(Error::WrongState, [&] { flow.end_cleanup(); });
    reject(Error::WrongState, [&] { flow.raise(2, chain, 1); });
    const ExceptionFrame too_many[] = {chain[0], chain[1], {2, 1, nullptr, 0}};
    reject(Error::LimitExceeded, [&] { flow.raise(2, too_many, 3); });
    expect_roots(flow, {1});
    flow.abort();
    expect_roots(flow, {});
    reject(Error::WrongState, [&] { flow.end_filter(false); });
    expect(flow.raise(1, chain, 1), ExceptionStep::Filter, 0, 10, 1);
    expect(flow.end_filter(true), ExceptionStep::Catch, 0, 20, 1);
    CHECK(flow.idle());
}

void test_fault_vs_finally_and_nested_throw() {
    constexpr ExceptionClause clauses[] = {
        {ClauseKind::Catch, 0, 2, 2, 2, 20},
        {ClauseKind::Fault, 0, 4, 4, 6, 0},
        {ClauseKind::Catch, 4, 2, 6, 2, 30},
        {ClauseKind::Finally, 0, 10, 10, 2, 0},
        {ClauseKind::Catch, 0, 12, 12, 4, 10}
    };
    const ExceptionFrame frame{0, 1, clauses, 5};
    ExceptionFlow flow(4, 8, matches, nullptr);

    // Normal leave skips Fault, executes Finally, and resumes at target.
    expect(flow.leave(frame, 16), ExceptionStep::Cleanup, 0, 10, 0);
    expect(flow.end_cleanup(), ExceptionStep::Resume, 0, 16, 0);
    CHECK(flow.idle());

    // Exception caught inside Fault's try never runs Fault or outer Finally.
    expect(flow.raise(2, &frame, 1, 0, {100, 1, 1}), ExceptionStep::Catch, 0, 2, 2);
    CHECK(flow.idle());

    // Exception escaping Fault's try runs Fault, then Finally, then Catch with
    // exact origin preserved. A nested throw caught inside Fault preserves it.
    expect(flow.raise(1, &frame, 1, 0, {101, 201, 1}), ExceptionStep::Cleanup, 0, 4, 1);
    const ExceptionFrame inside_fault{0, 5, clauses, 5};
    const auto inner_caught = flow.raise(3, &inside_fault, 1, 0, {102, 202, 5});
    expect(inner_caught, ExceptionStep::Catch, 0, 6, 3);
    CHECK(inner_caught.origin.token == 102 && inner_caught.origin.method == 202 &&
          inner_caught.origin.il_offset == 5);
    expect_roots(flow, {1});
    expect(flow.leave({0, 6, clauses, 5}, 8), ExceptionStep::Resume, 0, 8, 0);
    expect(flow.end_cleanup(), ExceptionStep::Cleanup, 0, 10, 1);
    const auto outer_caught = flow.end_cleanup();
    expect(outer_caught, ExceptionStep::Catch, 0, 12, 1);
    CHECK(outer_caught.origin.token == 101 && outer_caught.origin.method == 201 &&
          outer_caught.origin.il_offset == 1);
    CHECK(flow.idle());

    // A nested throw escaping Fault supersedes the outer exception and origin.
    expect(flow.raise(1, &frame, 1, 0, {101, 201, 1}), ExceptionStep::Cleanup, 0, 4, 1);
    const ExceptionFrame escape_fault{0, 8, clauses, 5};
    expect(flow.raise(2, &escape_fault, 1, 0, {103, 203, 8}), ExceptionStep::Cleanup, 0, 10, 2);
    expect_roots(flow, {2});
    expect(flow.end_cleanup(), ExceptionStep::Pop, 0, unknown_offset, 2);
    const auto unhandled = flow.popped();
    expect(unhandled, ExceptionStep::Unhandled, UINT32_MAX, unknown_offset, 2);
    CHECK(unhandled.origin.token == 103 && unhandled.origin.method == 203 &&
          unhandled.origin.il_offset == 8);
    CHECK(flow.idle());
}

void test_matches_fault_aborts_never_caught() {
    struct FaultingMatch {
        Error code = Error::LimitExceeded;
        bool should_throw = true;
    };
    const auto match_fn = [](void* ctx, std::uint32_t, std::uint32_t token, std::uint64_t root) -> bool {
        const auto& state = *static_cast<FaultingMatch*>(ctx);
        if (state.should_throw) {
            throw Failure{state.code, "vm fault during catch match"};
        }
        return token == root * 10;
    };

    for (const Error code : {Error::LimitExceeded, Error::Unsupported, Error::InternalError}) {
        FaultingMatch state{code, true};
        ExceptionFlow flow(4, 8, match_fn, &state);
        // Direct throw hits Catch clause -> VM fault must abort flow and propagate.
        constexpr ExceptionClause catch_only[] = {{ClauseKind::Catch, 0, 10, 10, 5, 10}};
        const ExceptionFrame f0{0, 4, catch_only, 1};
        reject(code, [&] { flow.raise(1, &f0, 1); });
        CHECK(flow.idle());
        expect_roots(flow, {});

        // VM fault while resuming search after a rejected filter must abort too.
        expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
        reject(code, [&] { flow.end_filter(false); });
        CHECK(flow.idle());
        expect_roots(flow, {});

        // VM fault while resuming search after a secondary throw in a filter helper.
        constexpr ExceptionClause helper[] = {{ClauseKind::Finally, 0, 4, 4, 3, 0}};
        const ExceptionFrame active[] = {chain[0], chain[1], {2, 1, helper, 1}};
        expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
        expect(flow.raise(2, active, 3), ExceptionStep::Cleanup, 2, 4, 2);
        expect(flow.end_cleanup(), ExceptionStep::Pop, 2, unknown_offset, 2);
        reject(code, [&] { flow.popped(); });
        CHECK(flow.idle());
        expect_roots(flow, {});

        // Clean reuse after VM fault abort.
        state.should_throw = false;
        expect(flow.raise(1, &f0, 1), ExceptionStep::Catch, 0, 10, 1);
        CHECK(flow.idle());
    }
}

void test_filter_throws_secondary_preserves_original_and_origin() {
    constexpr ExceptionClause multi[] = {
        {ClauseKind::Filter, 0, 10, 20, 5, 10},
        {ClauseKind::Filter, 0, 10, 25, 5, 15},
        {ClauseKind::Catch, 0, 10, 30, 5, 10}
    };
    constexpr ExceptionClause helper[] = {{ClauseKind::Finally, 0, 4, 4, 2, 0}};
    const ExceptionFrame base[] = {{0, 7, multi, 3}, {1, 0, inner, 2}};
    const ExceptionFrame with_helper[] = {base[0], base[1], {2, 1, helper, 1}};
    ExceptionFlow flow(4, 12, matches, nullptr);

    // Filter 0 throws via helper with finally -> stops at Filter 0 boundary ->
    // enters Filter 1 with original root=1 intact.
    expect(flow.raise(1, base, 2, 0, {0x06000010, 42, 7}), ExceptionStep::Filter, 0, 10, 1);
    expect(flow.raise(2, with_helper, 3, 0, {0x06000020, 43, 1}), ExceptionStep::Cleanup, 2, 4, 2);
    expect_roots(flow, {1, 2});
    expect(flow.end_cleanup(), ExceptionStep::Pop, 2, unknown_offset, 2);
    expect(flow.popped(), ExceptionStep::Filter, 0, 15, 1);
    expect_roots(flow, {1});

    // Filter 1 throws directly (no helper frames above suspended search) ->
    // immediately fails Filter 1, matches Catch 2, unwinds frame 1, and delivers
    // original root=1 with its exact origin {0x06000010, 42, 7}.
    expect(flow.raise(3, base, 2, 0, {0x06000030, 44, 16}), ExceptionStep::Cleanup, 1, 10, 1);
    expect_roots(flow, {1});
    expect(flow.end_cleanup(), ExceptionStep::Pop, 1, unknown_offset, 1);
    const auto caught = flow.popped();
    expect(caught, ExceptionStep::Catch, 0, 30, 1);
    CHECK(caught.origin.token == 0x06000010 && caught.origin.method == 42 &&
          caught.origin.il_offset == 7);
    CHECK(flow.idle());
    expect_roots(flow, {});
}

void test_stress_gc_during_filter_and_finally_with_partial_write() {
    using namespace novaclr::gc;
    using namespace novaclr::types;

    constexpr std::uint32_t p = sizeof(std::uintptr_t);
    const LayoutTarget target{p, 8};
    const ManagedLayout i32 = ManagedLayout::primitive(target, StorageKind::Int32);
    const ManagedLayout ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const ManagedLayout partial_struct = ManagedLayout::aggregate(target, {&ref, &ref, &i32});
    const HeapType box{HeapShape::Box, i32};

    PreciseHeap heap{65536, 128};
    CallStack stack{6, 128};
    ManagedValues values{stack, heap};
    ExceptionFlow flow(4, 12, matches, nullptr);

    const auto collect = [&] {
        return heap.collect_from([&](auto visit) {
            values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
                visit(ObjectRef{address, generation});
            });
            flow.visit_roots([&](std::uint64_t root) {
                visit(heap.checked_ref(static_cast<std::uintptr_t>(root)));
            });
        }, CollectionPhase::Full);
    };

    // Frame 0: slots 0..1 are shared locals (slot 0 = partial_struct, slot 1 = tag),
    // slots 2..3 are evaluation stack.
    stack.enter({1, 0x06000001, 4, 0}, nullptr, 0);
    values.push();

    const auto obj_a = heap.allocate(box);
    ManagedAccess::payload(heap, obj_a).store_bits(111);
    const auto exc_1 = heap.allocate(box);
    ManagedAccess::payload(heap, exc_1).store_bits(10);
    const auto exc_2 = heap.allocate(box);
    ManagedAccess::payload(heap, exc_2).store_bits(20);
    const auto eval_temp = heap.allocate(box);
    ManagedAccess::payload(heap, eval_temp).store_bits(333);
    const auto unrooted_garbage = heap.allocate(box);
    ManagedAccess::payload(heap, unrooted_garbage).store_bits(999);

    // Partial write to struct local 0: field 0 = obj_a, field 1 = null, field 2 = 42.
    values.set_value(0, partial_struct);
    values.borrow(0, 0, p).store_reference(obj_a);
    values.borrow(0, 2 * p, 4).store_bits(42);
    values.set_bits(1, 7);
    values.set_reference(2, eval_temp);

    // Frame 1: callee with a finally block.
    stack.call({2, 0x06000002, 2, 0}, 0, 0, no_slot);
    values.enter(0, 0);

    // Raise exc_1 (rooting it solely in ExceptionFlow; unrooted_garbage has no root).
    const ExceptionClause f0_clauses[] = {
        {ClauseKind::Filter, 0, 10, 20, 5, 10},
        {ClauseKind::Catch, 0, 10, 25, 5, 10}
    };
    const ExceptionClause f1_clauses[] = {{ClauseKind::Finally, 0, 10, 10, 4, 0}};
    const ExceptionFrame active2[] = {{0, 5, f0_clauses, 2}, {1, 2, f1_clauses, 1}};

    // Custom matcher matching exc_1.address against token 10.
    const auto exact_match = [](void* ctx, std::uint32_t, std::uint32_t token, std::uint64_t root) noexcept {
        return token == 10 && root == *static_cast<std::uint64_t*>(ctx);
    };
    std::uint64_t expected_exc1 = exc_1.address;
    ExceptionFlow gc_flow(4, 12, exact_match, &expected_exc1);
    const auto collect_gc = [&] {
        return heap.collect_from([&](auto visit) {
            values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
                visit(ObjectRef{address, generation});
            });
            gc_flow.visit_roots([&](std::uint64_t root) {
                visit(heap.checked_ref(static_cast<std::uintptr_t>(root)));
            });
        }, CollectionPhase::Full);
    };

    const auto step1 = gc_flow.raise(exc_1.address, active2, 2, 0, {0x06000002, 2, 2});
    CHECK(step1.step == ExceptionStep::Filter && step1.frame_index == 0);

    // Enter synthetic filter frame (frame index 2), sharing slots 0..1 of frame 0.
    stack.call({1, 0x06000001, 4, 0}, 0, 0, no_slot);
    values.filter(0, 2);

    // Keep exc_2 temporarily on the filter frame's eval stack before raising it,
    // while unrooted_garbage must be collected during stress GC in the filter.
    values.set_reference(2, exc_2);
    const auto gc1 = collect_gc();
    CHECK(gc1.objects_freed == 1 && !heap.alive(unrooted_garbage));
    CHECK(heap.alive(obj_a) && heap.alive(exc_1) && heap.alive(exc_2) && heap.alive(eval_temp));

    // Filter observes the partial write on shared local 0 and writes field 1.
    CHECK(values.borrow(0, 0, p).load_reference() == obj_a);
    CHECK(values.borrow(0, p, p).load_reference().address == 0);
    CHECK(values.borrow(0, 2 * p, 4).load_bits() == 42);
    CHECK(values.load_bits(1) == 7);
    const auto obj_b = heap.allocate(box);
    ManagedAccess::payload(heap, obj_b).store_bits(222);
    values.borrow(0, p, p).store_reference(obj_b);
    values.set_bits(1, 99);

    // Filter calls a helper (frame 3) that throws exc_2; clear exc_2 from filter
    // eval slot so gc_flow is the sole root for BOTH exc_1 and exc_2.
    values.clear(2);
    stack.call({3, 0x06000003, 2, 0}, 0, 0, no_slot);
    values.enter(0, 0);
    const ExceptionFrame active4[] = {
        active2[0], active2[1], {2, 11, nullptr, 0}, {3, 0, nullptr, 0}
    };
    const auto step2 = gc_flow.raise(exc_2.address, active4, 4, 0, {0x06000003, 3, 0});
    CHECK(step2.step == ExceptionStep::Pop && step2.frame_index == 3);

    // Stress GC while both primary (exc_1) and secondary (exc_2) exceptions are live.
    const auto gc2 = collect_gc();
    CHECK(gc2.objects_freed == 0);
    CHECK(heap.alive(exc_1) && heap.alive(exc_2) && heap.alive(obj_a) && heap.alive(obj_b));

    // Unwind helper frame 3 and synthetic filter frame 2 -> secondary exc_2 stops
    // at filter boundary, original exc_1 matches Catch 1, enters frame 1 Cleanup.
    values.discard();
    stack.discard();
    const auto step3 = gc_flow.popped();
    CHECK(step3.step == ExceptionStep::Pop && step3.frame_index == 2);
    values.finish_filter(0, 2);
    stack.discard();
    const auto step4 = gc_flow.popped();
    CHECK(step4.step == ExceptionStep::Cleanup && step4.frame_index == 1 &&
          step4.root == exc_1.address);

    // Stress GC during finally: exc_2 is now freed while exc_1, obj_a, obj_b stay alive.
    const auto gc3 = collect_gc();
    CHECK(gc3.objects_freed == 1 && !heap.alive(exc_2));
    CHECK(heap.alive(exc_1) && heap.alive(obj_a) && heap.alive(obj_b) && heap.alive(eval_temp));

    // Complete finally, pop frame 1, enter Catch on frame 0.
    CHECK(gc_flow.end_cleanup().step == ExceptionStep::Pop);
    values.discard();
    stack.discard();
    const auto step5 = gc_flow.popped();
    CHECK(step5.step == ExceptionStep::Catch && step5.frame_index == 0 &&
          step5.il_offset == 25 && step5.root == exc_1.address &&
          step5.origin.token == 0x06000002 && step5.origin.method == 2 && step5.origin.il_offset == 2);

    // Handler entry clears evaluation stack slots (2..3) and installs exc_1 at slot 2.
    values.clear(2);
    values.clear(3);
    values.set_reference(2, exc_1);

    // Stress GC inside Catch: eval_temp from pre-throw eval stack is freed, while
    // exc_1 and both partial+filter struct writes survive intact.
    const auto gc4 = collect_gc();
    CHECK(gc4.objects_freed == 1 && !heap.alive(eval_temp));
    CHECK(heap.alive(exc_1) && heap.alive(obj_a) && heap.alive(obj_b));
    CHECK(values.borrow(0, 0, p).load_reference() == obj_a);
    CHECK(values.borrow(0, p, p).load_reference() == obj_b);
    CHECK(values.borrow(0, 2 * p, 4).load_bits() == 42);
    CHECK(values.load_bits(1) == 99);
    CHECK(ManagedAccess::payload(heap, obj_a).load_bits() == 111);
    CHECK(ManagedAccess::payload(heap, obj_b).load_bits() == 222);

    // Leave Catch clears eval stack, freeing exc_1 while retaining struct fields.
    CHECK(gc_flow.leave({0, 26, f0_clauses, 2}, 30).step == ExceptionStep::Resume);
    values.clear(2);
    values.clear(3);
    const auto gc5 = collect_gc();
    CHECK(gc5.objects_freed == 1 && !heap.alive(exc_1));
    CHECK(heap.alive(obj_a) && heap.alive(obj_b));
    CHECK(gc_flow.idle() && collect().objects_freed == 0);
}

void test_budget_exhausted_never_caught() {
    // Verified IL: try { nop; nop; ldnull; throw; } catch (type 17) { pop; leave.s done; }
    //              finally { endfinally; } done: ret
    const std::uint8_t il[] = {
        0x00, 0x00, 0x14, 0x7a,  // IL 0..3: try body
        0x26, 0xde, 0x01,        // IL 4..6: catch handler (leave.s IL 8)
        0xdc,                    // IL 7: finally handler
        0x2a                     // IL 8: ret
    };
    il::ManagedInput managed{};
    managed.regions = {{0, 0, 4, 4, 3, 17}, {2, 0, 7, 7, 1, 0}};
    managed.exception_type = 17;
    il::VerifyInput input{};
    input.il = {il, static_cast<std::uint32_t>(sizeof(il))};
    input.max_stack = 1;
    input.returns_value = false;
    input.managed = &managed;
    const auto checked = il::verify(input);
    const auto code = interp::encode(checked);
    const auto plan = make_exception_plan(checked);
    CHECK(plan.clauses.size() == 2);

    // Case 1: budget expires inside try block before throw -> LimitExceeded
    // unwinds directly without invoking catch or finally.
    {
        std::vector<std::uint64_t> slots(code.slot_count, 0);
        std::uint32_t pc = 0;
        interp::Execution execution{1};
        execution.method = 1;
        std::uint32_t entered_handlers = 0;
        ExceptionFlow flow(4, 4, matches, nullptr);
        try {
            (void)interp::resume(code, slots.data(), pc, execution);
            CHECK(false);
        } catch (const Failure& failure) {
            CHECK(failure.code == Error::LimitExceeded);
            CHECK(execution.executed == 1 && execution.il_offset == 1);
            CHECK(flow.idle() && entered_handlers == 0);
        }
    }

    // Case 2: host/VM safepoint fault inside try block -> InternalError unwinds
    // directly without invoking catch or finally.
    {
        std::vector<std::uint64_t> slots(code.slot_count, 0);
        std::uint32_t pc = 0;
        interp::Execution execution{100};
        execution.method = 1;
        execution.safepoint = [](void*, std::uint32_t, std::uint32_t, std::uint32_t il_offset) {
            if (il_offset == 2) {
                throw Failure{Error::InternalError, "injected host fault"};
            }
        };
        ExceptionFlow flow(4, 4, matches, nullptr);
        try {
            (void)interp::resume(code, slots.data(), pc, execution);
            CHECK(false);
        } catch (const Failure& failure) {
            CHECK(failure.code == Error::InternalError);
            CHECK(execution.executed == 2 && execution.il_offset == 2);
            CHECK(flow.idle());
        }
    }
}

void test_make_exception_plan_validation() {
    ir::CheckedMethod method{};
    method.regions = {
        {0, 0, 4, 4, 3, 17},
        {1, 0, 4, 9, 3, 7},
        {2, 0, 12, 12, 1, 0},
        {4, 0, 13, 13, 1, 0}
    };
    const auto valid = make_exception_plan(method);
    CHECK(valid.clauses.size() == 4);
    CHECK(valid.clauses[0].kind == ClauseKind::Catch && valid.clauses[0].class_token_or_filter_offset == 17);
    CHECK(valid.clauses[1].kind == ClauseKind::Filter && valid.clauses[1].class_token_or_filter_offset == 7);
    CHECK(valid.clauses[2].kind == ClauseKind::Finally && valid.clauses[2].class_token_or_filter_offset == 0);
    CHECK(valid.clauses[3].kind == ClauseKind::Fault && valid.clauses[3].class_token_or_filter_offset == 0);

    const auto expect_bad = [](ir::ExceptionRegion region) {
        ir::CheckedMethod bad{};
        bad.regions = {region};
        reject(Error::InternalError, [&] { (void)make_exception_plan(bad); });
    };
    expect_bad({3, 0, 2, 2, 1, 0});           // unknown flags
    expect_bad({8, 0, 2, 2, 1, 0});           // unknown flags
    expect_bad({0, 0, 2, 2, 1, 0});           // catch missing type id
    expect_bad({2, 0, 2, 2, 1, 17});          // finally with non-zero operand
    expect_bad({4, 0, 2, 2, 1, 17});          // fault with non-zero operand
    expect_bad({1, 0, 2, 4, 2, 4});           // filter offset == handler offset
    expect_bad({1, 0, 2, 4, 2, 5});           // filter offset > handler offset
    expect_bad({2, 0, 0, 2, 1, 0});           // zero try length
    expect_bad({2, 0, 2, 2, 0, 0});           // zero handler length
    expect_bad({2, 10, UINT32_MAX, 2, 1, 0}); // try overflow
    expect_bad({2, 0, 2, 10, UINT32_MAX, 0}); // handler overflow
}

void test_leave_escapes_filter_or_cleanup_rejected() {
    ExceptionFlow flow(4, 8, matches, nullptr);
    expect(flow.raise(1, chain, 2), ExceptionStep::Filter, 0, 10, 1);
    // Leaving in any suspended frame at or below parent_top while filter is active is illegal.
    reject(Error::WrongState, [&] { (void)flow.leave(chain[0], 35); });
    reject(Error::WrongState, [&] { (void)flow.leave(chain[1], 20); });
    // Leaving inside a synthetic filter or helper frame above parent_top is legal.
    expect(flow.leave({2, 11, nullptr, 0}, 13), ExceptionStep::Resume, 2, 13, 0);
    expect(flow.end_filter(true), ExceptionStep::Cleanup, 1, 10, 1);

    // Leaving out of an active cleanup (frame 1, cleanup [10, 20)) is illegal.
    reject(Error::WrongState, [&] { (void)flow.leave({1, 12, inner, 2}, 20); });
    reject(Error::WrongState, [&] { (void)flow.leave({1, 12, inner, 2}, 5); });
    reject(Error::WrongState, [&] { (void)flow.leave(chain[0], 35); });
    // Leaving to a target inside the active cleanup [10, 20) is legal.
    expect(flow.leave({1, 12, inner, 2}, 16), ExceptionStep::Resume, 1, 16, 0);
    flow.abort();
    CHECK(flow.idle());
}

}  // namespace

int main() {
    test_filter_precedes_unwind();
    test_filter_throw_boundary();
    test_nested_filters();
    test_cleanup_throw();
    test_leave_and_unhandled();
    test_replacement_capacity();
    test_replacement_under_filter();
    test_multiple_replacements();
    test_released_snapshots();
    test_capacity_and_recovery();
    test_fault_vs_finally_and_nested_throw();
    test_matches_fault_aborts_never_caught();
    test_filter_throws_secondary_preserves_original_and_origin();
    test_stress_gc_during_filter_and_finally_with_partial_write();
    test_budget_exhausted_never_caught();
    test_make_exception_plan_validation();
    test_leave_escapes_filter_or_cleanup_rejected();
    std::puts("exception flow tests passed");
}
