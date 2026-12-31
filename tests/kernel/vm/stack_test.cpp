#include "vm/call_stack.h"

#include "base/kernel.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::vm;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "stack_test failed at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

template<class Operation>
Failure rejected(Error code, Operation operation) {
    try {
        operation();
    } catch (const Failure& failure) {
        CHECK(failure.code == code);
        return failure;
    }
    std::fputs("expected stack rejection\n", stderr);
    std::exit(1);
}

constexpr FrameSpec entry{2, 0x06000001, 4, 2};
constexpr FrameSpec child{3, 0x06000001, 3, 2};
constexpr FrameSpec empty{4, 0x06000002, 0, 0};

void test_closed_reservation() {
    const Slot args[]{19, 31};
    // The last case would wrap the product to zero in 32 bits.
    for (const auto width : {4u, 0x80000000u}) {
        CallStack stack(2, 64, width);
        auto& outer = stack.enter(entry, args, 2);
        const auto storage = outer.slots;
        stack.set_reference(0, 0, 19, 3);
        stack.call(entry, 0, 8, 2);
        CHECK(stack.used_slots() == 8 && &outer == &stack.at(0) && outer.slots == storage);
        CHECK(stack.root_matches(0, 0, 0, 3));
        rejected(Error::LimitExceeded, [&] { stack.call(entry, 0, 8, 2); });
        stack.ret(1);
        CHECK(stack.used_slots() == 4 && outer.slots[2] == 31);
    }
    CallStack zero(2, 64, 0);
    zero.enter(empty, nullptr, 0);
    zero.call(empty, 0, 7, no_slot);
    CHECK(zero.depth() == 2 && zero.used_slots() == 0);
}

void test_nested_results_and_rejections() {
    CallStack stack(3, 8);
    const Slot args[]{UINT32_MAX, 7};
    rejected(Error::BadArgument, [&] { stack.enter(entry, args, 1); });
    rejected(Error::BadArgument, [&] { stack.enter(entry, nullptr, 2); });
    CHECK(stack.depth() == 0 && stack.used_slots() == 0);
    Frame& first = stack.enter(entry, args, 2);
    first.pc = 6;
    first.il_offset = 17;
    first.slots[2] = 33;
    first.slots[3] = 0xdead;
    rejected(Error::WrongState, [&] { stack.enter(entry, args, 2); });
    rejected(Error::WrongState, [&] { stack.ret(0); });
    rejected(Error::InternalError, [&] { stack.call(child, UINT32_MAX, 8, 3); });
    rejected(Error::InternalError, [&] { stack.call(child, 3, 8, 3); });
    rejected(Error::InternalError, [&] { stack.call(child, 1, 8, 4); });
    rejected(Error::InternalError, [&] { stack.call({1, 1, 1, 2}, 1, 8, 1); });
    CHECK(stack.depth() == 1 && stack.used_slots() == 4);
    CHECK(first.pc == 6 && first.slots[3] == 0xdead && first.slots[0] == UINT32_MAX);

    Frame& second = stack.call(child, 1, 8, 3);
    CHECK(&first == &stack.at(0) && &second == &stack.top());
    CHECK(second.spec.method != first.spec.method && second.spec.token == first.spec.token);
    CHECK(second.slots[0] == 7 && second.slots[1] == 33 && second.slots[2] == 0);
    second.slots[1] = 51;
    second.il_offset = 27;
    CHECK(first.slots[2] == 33 && first.pc == 6 && first.il_offset == 17);
    const auto slots = rejected(Error::LimitExceeded, [&] { stack.call(child, 0, 12, 1); });
    CHECK(slots.il_offset == 27 && slots.token == child.token);
    CHECK(stack.depth() == 2 && stack.used_slots() == 7 && second.slots[1] == 51);
    stack.call(empty, 0, 9, no_slot);
    CHECK(stack.depth() == 3 && stack.used_slots() == 7);
    rejected(Error::LimitExceeded, [&] { stack.call(empty, 0, 10, no_slot); });
    rejected(Error::InternalError, [&] { stack.ret(0); });
    CHECK(stack.depth() == 3 && second.pc == 0);
    stack.ret(no_slot);
    CHECK(second.pc == 9 && second.il_offset == unknown_offset);
    rejected(Error::InternalError, [&] { stack.ret(no_slot); });
    rejected(Error::InternalError, [&] { stack.ret(3); });
    CHECK(first.slots[3] == 0xdead && first.pc == 6);
    stack.ret(1);
    CHECK(first.slots[3] == 51 && first.pc == 8 && first.il_offset == unknown_offset);
    stack.discard();
    CHECK(stack.depth() == 0 && stack.used_slots() == 0);
    rejected(Error::WrongState, [&] { stack.discard(); });
    rejected(Error::WrongState, [&] { stack.top(); });
    rejected(Error::BadArgument, [&] { stack.at(0); });
    Frame& again = stack.enter(entry, args, 2);
    CHECK(again.slots[3] == 0 && again.pc == 0);
    stack.clear();
    stack.clear();
    const std::int32_t signed_args[]{-1, INT32_MIN};
    const Frame& scalar = stack.enter_i32(entry, signed_args, 2);
    CHECK(scalar.slots[0] == UINT32_MAX && scalar.slots[1] == 0x80000000U);
}

// Synthetic locations are never dereferenced. Each pair is address and generation.
using Roots = std::vector<std::pair<std::uintptr_t, std::uint64_t>>;

Roots snapshot(const CallStack& stack) {
    Roots roots;
    stack.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
        roots.emplace_back(address, generation);
    });
    return roots;
}

void test_root_transfer_and_filter_storage() {
    CallStack stack(3, 8);
    const Slot args[]{0x1000, 0x1018};
    Frame& first = stack.enter(entry, args, 2);
    first.pc = 4;
    first.il_offset = 13;
    first.slots[3] = 0x2000;
    CHECK(snapshot(stack).empty());
    stack.set_reference(0, 0, 0x1000, 1);
    stack.set_owner(0, 1, 0x1000, 1);
    stack.set_reference(0, 2, 0x2000, 2);
    Frame& second = stack.call(child, 0, 6, 3);
    CHECK(second.slots[1] == 0x1018);
    stack.clear_root(0, 0);
    stack.clear_root(0, 1);
    CHECK(snapshot(stack) == Roots({{0x2000, 2}, {0x1000, 1}, {0x1000, 1}}));
    stack.set_reference(1, 0, 0, 0);
    CHECK(second.slots[0] == 0);
    stack.ret(1);
    CHECK(first.slots[3] == 0x1018 && first.pc == 6);
    CHECK(snapshot(stack) == Roots({{0x2000, 2}, {0x1000, 1}}));

    first.il_offset = 22;
    stack.call(child, 0, 7, 3);
    stack.set_reference(1, 2, 0x3000, 3);
    // A filter gets its own evaluation space while both earlier frames survive.
    stack.call({2, entry.token, 1, 0}, 0, 0, no_slot);
    stack.set_reference(0, 2, 0x4000, 4);
    stack.set_reference(2, 0, 0x5000, 5);
    CHECK(snapshot(stack) == Roots({{0x4000, 4}, {0x1000, 1}, {0x3000, 3}, {0x5000, 5}}));
    stack.discard();
    CHECK(snapshot(stack) == Roots({{0x4000, 4}, {0x1000, 1}, {0x3000, 3}}));
    stack.discard();
    CHECK(first.pc == 6 && first.il_offset == 22 && first.slots[3] == 0x1018);
    CHECK(first.slots[2] == 0x4000);
    rejected(Error::BadArgument, [&] { stack.set_reference(0, 2, 0x1000, 0); });
    rejected(Error::BadArgument, [&] { stack.set_owner(0, 3, 0, 7); });
    rejected(Error::BadArgument, [&] { stack.clear_root(0, 4); });
    rejected(Error::BadArgument, [&] { stack.clear_root(1, 0); });
    CHECK(snapshot(stack) == Roots({{0x4000, 4}, {0x1000, 1}}));
    stack.clear();
    stack.enter(entry, args, 2);
    stack.call(child, 0, 1, 0);
    CHECK(snapshot(stack).empty());
}

void test_typed_continuation() {
    CallStack stack(2, 7);
    const Slot args[]{0, 0};
    Frame& parent = stack.enter(entry, args, 2);
    parent.pc = 1;
    parent.il_offset = 4;
    stack.set_reference(0, 3, 0x1000, 1);
    stack.call(child, 0, 8, 3);
    stack.set_reference(1, 2, 0x2000, 2);
    struct Store {
        CallStack& stack;
        unsigned calls = 0;
        void returned(std::uint32_t from, std::uint32_t to, bool narrow) {
            CHECK(from == 2 && to == 3 && narrow);
            if (++calls == 1) {
                throw Failure{Error::Unsupported, "borrow belongs to child frame"};
            }
            // A typed assignment can change both representation and owner.
            stack.set_reference(0, to, 0x3000, 3);
        }
    } store{stack};
    rejected(Error::InternalError, [&] { stack.ret(no_slot, store, true); });
    CHECK(store.calls == 0);
    rejected(Error::Unsupported, [&] { stack.ret(2, store, true); });
    CHECK(stack.depth() == 2 && parent.pc == 1 && parent.il_offset == 4);
    CHECK(snapshot(stack) == Roots({{0x1000, 1}, {0x2000, 2}}));
    stack.ret(2, store, true);
    CHECK(stack.depth() == 1 && parent.pc == 8 && parent.il_offset == unknown_offset);
    CHECK(parent.slots[3] == 0x3000 && snapshot(stack) == Roots({{0x3000, 3}}));
}

void test_frame_replacement() {
    CallStack stack(2, 8);
    const Slot args[]{11, 22};
    auto& parent = stack.enter(entry, args, 2);
    stack.set_reference(0, 2, 0x1000, 1);
    auto& callee = stack.call(child, 0, 11, 1);
    callee.il_offset = 7;
    stack.set_reference(1, 0, 0x2000, 2);
    callee.slots[2] = 33;
    const auto limit = rejected(Error::LimitExceeded, [&] {
        stack.replace_i32({5, 0x06000005, 5, 2}, 1);
    });
    CHECK(limit.il_offset == 7 && limit.token == child.token);
    rejected(Error::Unsupported, [&] { stack.replace_i32(child, 0); });
    rejected(Error::InternalError, [&] { stack.replace_i32(child, 2); });
    CHECK(stack.depth() == 2 && stack.used_slots() == 7 && stack.top().spec.method == child.method);
    CHECK(snapshot(stack) == Roots({{0x1000, 1}, {0x2000, 2}}));

    // The overlapping copy grows the frame without a third call slot.
    stack.replace_i32(entry, 1);
    CHECK(stack.depth() == 2 && stack.used_slots() == 8);
    CHECK(stack.top().pc == 0 && stack.top().il_offset == unknown_offset);
    CHECK(stack.top().slots[0] == 22 && stack.top().slots[1] == 33);
    CHECK(stack.top().slots[2] == 0 && stack.top().slots[3] == 0);
    CHECK(snapshot(stack) == Roots({{0x1000, 1}}));
    stack.replace_i32({6, 0x06000006, 1, 1}, 1);
    CHECK(stack.used_slots() == 5 && stack.top().slots[0] == 33);
    stack.ret(0);
    CHECK(stack.depth() == 1 && parent.pc == 11 && parent.slots[1] == 33);
    stack.call(empty, 0, 19, no_slot);
    stack.replace_i32(empty, 0);
    stack.ret(no_slot);
    CHECK(parent.pc == 19);
    stack.replace_i32(empty, 0);
    CHECK(stack.depth() == 1 && stack.used_slots() == 0 && snapshot(stack).empty());
}

void test_recursion_without_native_recursion() {
    constexpr std::uint32_t count = 16384;
    CallStack stack(count, count);
    const FrameSpec recursive{7, 0x06000008, 1, 1};
    const Slot seed = 11;
    Frame& first = stack.enter(recursive, &seed, 1);
    for (std::uint32_t i = 1; i < count; ++i) {
        stack.call(recursive, 0, i, 0);
    }
    CHECK(&first == &stack.at(0) && first.slots[0] == 11);
    rejected(Error::LimitExceeded, [&] { stack.call(recursive, 0, count, 0); });
    stack.top().slots[0] = 42;
    for (std::uint32_t i = count - 1; i > 0; --i) {
        stack.ret(0);
        CHECK(stack.top().pc == i && stack.top().slots[0] == 42);
    }
    stack.clear();
    CHECK(stack.depth() == 0 && stack.used_slots() == 0);
}

}  // namespace

int main() {
    test_closed_reservation();
    test_nested_results_and_rejections();
    test_root_transfer_and_filter_storage();
    test_typed_continuation();
    test_frame_replacement();
    test_recursion_without_native_recursion();
    std::puts("Call stack OK");
}
