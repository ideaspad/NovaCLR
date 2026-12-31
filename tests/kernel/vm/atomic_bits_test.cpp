#include "threading/execution_gate.h"
#include "vm/atomic_access.h"
#include "vm/managed_values.h"

#include <cstdio>
#include <cstdlib>
#include <thread>

namespace {
using namespace novaclr;
using namespace novaclr::vm;
using namespace novaclr::threading;
using Bits = std::uint64_t;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Atomic access check failed at %d\n", line);
        std::abort();
    }
}

#define CHECK(expr) check((expr), __LINE__)

struct Frame {
    CallStack stack{1, 8};
    ManagedValues values;

    Frame(gc::PreciseHeap& heap, ManagedAccess location) : values(stack, heap) {
        stack.enter({1, 0x06000001, 5, 0}, nullptr, 0);
        values.push();
        values.set_address(0, location);
    }
};

template<class Action>
void rejected(Error error, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        CHECK(failure.code == error);
        return;
    }
    CHECK(false);
}

void test_width(gc::PreciseHeap& heap, ManagedAccess buffer, unsigned width, Bits sign, Bits nan) {
    const auto position = buffer.slice(8, width);
    Frame frame(heap, position);
    auto& v = frame.values;
    const auto compare = [&](Bits initial, Bits expected, Bits replacement, bool committed) {
        position.store_bits(initial);
        v.set_bits(1, replacement);
        v.set_bits(2, expected);
        CHECK(atomic_bits(AtomicOp::CompareExchange, v, 0, 3, width) == committed);
        CHECK(v.load_bits(3) == initial);
        CHECK(position.load_bits() == (committed ? replacement : initial));
    };
    compare(0, sign, 1, false);
    compare(sign, 0, 1, false);
    compare(nan, nan + 1, 7, false);
    compare(nan, nan, 7, true);
    compare(7, 7, 7, true);
    v.set_bits(1, sign);
    CHECK(atomic_bits(AtomicOp::Exchange, v, 0, 3, width));
    CHECK(v.load_bits(3) == 7 && position.load_bits() == sign);
    CHECK(atomic_bits(AtomicOp::ExchangeAdd, v, 0, 3, width));
    CHECK(v.load_bits(3) == sign && position.load_bits() == 0);
    v.set_address(0, position.read_only());
    v.set_bits(2, 1);
    rejected(Error::Unsupported, [&] { atomic_bits(AtomicOp::CompareExchange, v, 0, 3, width); });
    CHECK(!atomic_bits(AtomicOp::Read, v, 0, 3, width) && v.load_bits(3) == 0);
    v.set_address(0, buffer.slice(9, width));
    rejected(Error::Unsupported, [&] { atomic_bits(AtomicOp::Write, v, 0, 3, width); });
    CHECK(position.load_bits() == 0);
    v.set_address(0, position);
    rejected(Error::Unsupported, [&] { atomic_bits(AtomicOp::Write, v, 0, 3, 3); });
    CHECK(position.load_bits() == 0);
}

template<class Action>
void commit(ExecutionGate& gate, Lease lease, Frame& frame, Action action) {
    for (;;) {
        {
            ExecutionGate::Access access(gate, lease);
            if (access) {
                action();
                return;
            }
        }
        CHECK(gate.poll(lease, {&frame.values, 1}) == PollResult::Continue);
        std::this_thread::yield();
    }
}

void handoff(gc::PreciseHeap& heap, ManagedAccess buffer) {
    constexpr Bits first = 0x11223344aabbccddULL;
    constexpr Bits second = 0x8899aabb33445566ULL;
    const auto payload = buffer.slice(8, 8);
    const auto flag = buffer.slice(16, 8);
    flag.store_bits(0);
    ExecutionGate gate(51, 2);
    Frame writer(heap, flag);
    Frame reader(heap, flag);
    const auto work = [&](bool producer, Frame& frame) {
        Lease lease;
        CHECK(gate.try_enter(lease));
        auto& values = frame.values;
        for (unsigned i = 1; i <= 4096; ++i) {
            const Bits pattern = i % 2 ? first : second;
            Bits read = 0;
            do {
                commit(gate, lease, frame, [&] {
                    CHECK(!atomic_bits(AtomicOp::Read, values, 0, 3, 8));
                    read = values.load_bits(3);
                });
                CHECK(!read || read == first || read == second);
            } while (producer ? read != 0 : read == 0);
            if (producer) {
                commit(gate, lease, frame, [&] { payload.store_bits(i); });
                values.set_bits(1, pattern);
            } else {
                CHECK(read == pattern);
                commit(gate, lease, frame, [&] { CHECK(payload.load_bits() == i); });
                values.set_bits(1, 0);
            }
            commit(gate, lease, frame, [&] { CHECK(atomic_bits(AtomicOp::Write, values, 0, 3, 8)); });
        }
        gate.leave(lease);
    };
    std::thread a([&] { work(true, writer); });
    std::thread b([&] { work(false, reader); });
    a.join();
    b.join();
    CHECK(flag.load_bits() == 0 && payload.load_bits() == 4096);
    gate.request_close();
    CHECK(gate.try_finish_close());
}
}  // namespace

int main() {
    const auto number = types::ManagedLayout::primitive({8, 8}, types::StorageKind::Int64);
    const gc::HeapType array{gc::HeapShape::Array, number};
    gc::PreciseHeap heap(4096, 8);
    const auto buffer = ManagedAccess::elements(heap, heap.allocate(array, 4), 0, 4);
    buffer.slice(0, 8).store_bits(41);
    buffer.slice(24, 8).store_bits(43);
    test_width(heap, buffer, 4, 0x80000000u, 0x7fc00001u);
    test_width(heap, buffer, 8, 0x8000000000000000ULL, 0x7ff8000000000001ULL);
    handoff(heap, buffer);
    CHECK(buffer.slice(0, 8).load_bits() == 41 && buffer.slice(24, 8).load_bits() == 43);
    std::puts("Gate: 4096 release/acquire publications, 32/64-bit CAS and bounds OK");
}
