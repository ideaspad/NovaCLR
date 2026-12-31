#include "threading/execution_gate.h"
#include "vm/atomic_access.h"
#include "vm/managed_values.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace {

using namespace novaclr;
using namespace novaclr::gc;
using namespace novaclr::threading;
using namespace novaclr::types;
using namespace novaclr::vm;
using namespace std::chrono_literals;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Reference exchange assertion at line %d\n", line);
        std::abort();
    }
}

#define CHECK(condition) check((condition), __LINE__)

template<class Action>
void reject(Error error, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        CHECK(failure.code == error);
        return;
    }
    CHECK(false);
}

struct World {
    static constexpr std::uint32_t word = sizeof(std::uintptr_t);
    const ManagedLayout reference = ManagedLayout::primitive({word, 8}, StorageKind::Reference);
    const ManagedLayout number = ManagedLayout::primitive({word, 8}, StorageKind::Int32);
    const HeapType array{HeapShape::Array, reference};
    const HeapType box{HeapShape::Box, number};
    PreciseHeap heap{4096, 5};
    ExecutionGate gate{17, 3};
    const ObjectRef holder = heap.allocate(array, 1);
    const ObjectRef initial = heap.allocate(box);
    ManagedAccess location = ManagedAccess::elements(heap, holder, 0, 1);

    World() {
        location.store_reference(initial);
        heap.prepare_incremental(4096);
    }
};

// The collector receives stable frame publications. No hand-built list of
// old, new or expected references is allowed to keep an operand alive.
struct Scan {
    World& world;
    CollectionPhase phase;
    CollectionStats stats{};

    static void run(const RootBatch* batches, std::size_t count, void* context) {
        auto& self = *static_cast<Scan*>(context);
        ExecutionGate::Access access(self.world.gate);
        CHECK(static_cast<bool>(access));
        self.stats = self.world.heap.collect_from([&](auto visit) {
            for (std::size_t i = 0; i < count; ++i) {
                if (batches[i].count) {
                    CHECK(batches[i].count == 1);
                    static_cast<const ManagedValues*>(batches[i].data)->visit_roots(
                        [&](std::uintptr_t address, std::uint64_t generation) {
                            visit(ObjectRef{address, generation});
                        });
                }
            }
        }, self.phase);
    }

    static CollectionStats stop(World& world, CollectionPhase phase = CollectionPhase::Full) {
        Scan scan{world, phase};
        CHECK(world.gate.pause_for(5s, run, &scan));
        return scan.stats;
    }
};

struct Activation {
    CallStack stack{2, 8};
    ManagedValues values;
    explicit Activation(World& world) : values(stack, world.heap) {
        stack.enter({1, 0x06000001, 4, 0}, nullptr, 0);
        values.push();
    }

    void prepare(World& world, ObjectRef incoming) {
        values.set_address(0, world.location);
        values.set_reference(1, incoming);
        values.set_reference(2, world.initial);
        values.set_reference(3, {});
    }

    RootBatch roots() const { return {&values, 1}; }
};

struct Race {
    World world;
    std::atomic<int> ready{0};
    std::atomic<int> attempted{0};
    std::atomic<int> blocked{0};
    std::atomic<bool> try_first{false};
    std::atomic<bool> resume{false};
    std::atomic<bool> release{false};
    std::atomic<unsigned> misses{0};
    std::atomic<unsigned> evaluations{0};
    std::atomic<unsigned> commits{0};

    struct Result {
        bool wrote = false;
        ObjectRef returned;
    } results[2];

    void worker(unsigned index, Activation& frame) {
        auto& values = frame.values;
        auto& gate = world.gate;
        Lease lease;
        CHECK(gate.try_enter(lease));
        ++ready;
        while (!try_first.load()) {
            std::this_thread::yield();
        }
        {
            // Attempt without committing. A contended caller reports its
            // existing inputs, including the sole heap-interior owner.
            ExecutionGate::Access access(gate, lease);
            if (!access) {
                ++misses;
            }
        }
        ++attempted;
        while (!resume.load()) {
            CHECK(gate.poll(lease, frame.roots()) == PollResult::Continue);
            std::this_thread::yield();
        }
        for (;;) {
            {
                ExecutionGate::Access access(gate, lease);
                if (access) {
                    results[index].wrote = atomic_reference(AtomicOp::CompareExchange, values, 0, 3);
                    ++commits;
                    values.clear(1);
                    values.clear(2);
                    // The losing operation independently clears the shared
                    // slot before either managed frame returns.
                    if (results[index].wrote) {
                        values.clear(0);
                    } else {
                        values.set_reference(1, {});
                    }
                    break;
                }
            }
            ++misses;
            CHECK(gate.poll(lease, frame.roots()) == PollResult::Continue);
        }
        if (!results[index].wrote) {
            for (;;) {
                {
                    ExecutionGate::Access access(gate, lease);
                    if (access) {
                        CHECK(atomic_reference(AtomicOp::Write, values, 0, no_slot));
                        CHECK(!world.location.load_reference().address);
                        values.clear(0);
                        values.clear(1);
                        break;
                    }
                }
                ++misses;
                CHECK(gate.poll(lease, frame.roots()) == PollResult::Continue);
            }
        }
        const auto ticket = gate.block(lease, frame.roots());
        ++blocked;
        while (!release.load()) {
            std::this_thread::yield();
        }
        CHECK(gate.try_resume(ticket, ReturnMode::Continue));
        for (;;) {
            {
                ExecutionGate::Access access(gate, ticket);
                if (access) {
                    results[index].returned = values.reference(3);
                    CHECK(world.heap.alive(results[index].returned));
                    values.clear(3);
                    break;
                }
            }
            CHECK(gate.poll(ticket, frame.roots()) == PollResult::Continue);
        }
        gate.leave(ticket);
    }

    unsigned run(bool incremental) {
        auto& gate = world.gate;
        auto& heap = world.heap;
        if (incremental) {
            // The replacements do not exist at snapshot time. A write into
            // this already scanned slot must shade only the CAS winner.
            heap.begin_incremental(&world.holder, 1);
            CHECK(heap.mark_slice(4));
        }
        const ObjectRef incoming[]{heap.allocate(world.box), heap.allocate(world.box)};
        const auto garbage = heap.allocate(world.box);
        CHECK(heap.should_collect(world.box));
        Activation left(world), right(world);
        left.prepare(world, incoming[0]);
        ++evaluations;
        right.prepare(world, incoming[1]);
        ++evaluations;
        Lease controller;
        CHECK(gate.try_enter(controller));
        std::thread first([&] { worker(0, left); });
        std::thread second([&] { worker(1, right); });
        while (ready.load() != 2) {
            std::this_thread::yield();
        }
        {
            ExecutionGate::Access access(gate, controller);
            CHECK(static_cast<bool>(access));
            try_first = true;
            // Bounded ordinary reads. No wait for the contenders, callbacks,
            // admission calls or polls while the access lock is held.
            for (unsigned i = 0; i < 512; ++i) {
                CHECK(world.location.load_reference() == world.initial);
            }
        }
        gate.leave(controller);
        while (attempted.load() != 2) {
            std::this_thread::yield();
        }
        if (!incremental) {
            const auto pre = Scan::stop(world);
            CHECK(pre.roots == 6 && pre.objects_marked == 4 && pre.objects_freed == 1);
            CHECK(!heap.alive(garbage) && heap.alive(world.holder));
            CHECK(heap.alive(incoming[0]) && heap.alive(incoming[1]));
        }
        resume = true;
        while (blocked.load() != 2) {
            std::this_thread::yield();
        }
        CHECK(evaluations == 2 && commits == 2 && results[0].wrote != results[1].wrote);
        const unsigned winner = results[0].wrote ? 0 : 1;
        gate.request_close();
        CHECK(!gate.try_finish_close());
        if (incremental) {
            const auto finished = Scan::stop(world, CollectionPhase::Finish);
            CHECK(!finished.fell_back && finished.barrier_marks == 1);
            CHECK(!heap.alive(incoming[1 - winner]) && !heap.alive(garbage));
        }
        // Full reconciliation avoids crediting floating incremental garbage.
        const auto post = Scan::stop(world);
        CHECK(post.roots == 2 && post.objects_marked == 2 && heap.live_objects() == 2);
        CHECK(!heap.alive(world.holder) && heap.alive(world.initial));
        CHECK(heap.alive(incoming[winner]) && !heap.alive(incoming[1 - winner]));
        release = true;
        first.join();
        second.join();
        CHECK(results[winner].returned == world.initial);
        CHECK(results[1 - winner].returned == incoming[winner]);
        CHECK(Scan::stop(world).objects_freed == 2);
        CHECK(gate.try_finish_close() && heap.live_objects() == 0);
        return misses.load();
    }
};

// No secondary signal carries the payload from writer to reader. Only the
// shared reference publishes prior ordinary managed data. The destination
// slot must then keep the data alive on its own after the flag is reset.
void reference_publication() {
    World world;
    world.location.store_reference({});
    auto& gate = world.gate;
    Activation producer(world), consumer(world);
    producer.values.set_address(0, world.location);
    producer.values.set_reference(1, world.initial);
    consumer.values.set_address(0, world.location);
    consumer.values.set_reference(1, {});
    consumer.values.set_reference(3, {});
    std::atomic<unsigned> ready{0};
    std::atomic<bool> blocked{false};
    std::atomic<bool> resume{false};
    auto execute = [&](Lease lease, Activation& frame, auto operation) {
        for (;;) {
            {
                ExecutionGate::Access access(gate, lease);
                if (access) {
                    operation();
                    return;
                }
            }
            CHECK(gate.poll(lease, frame.roots()) == PollResult::Continue);
        }
    };
    constexpr std::uint32_t pattern = 0x91a2b3c4u;
    std::thread writer([&] {
        Lease lease;
        CHECK(gate.try_enter(lease));
        ++ready;
        while (ready.load() != 2) {
            std::this_thread::yield();
        }
        execute(lease, producer, [&] {
            ManagedAccess::payload(world.heap, producer.values.reference(1)).store_bits(pattern);
        });
        execute(lease, producer, [&] {
            CHECK(atomic_reference(AtomicOp::Write, producer.values, 0, no_slot));
            producer.values.clear(0);
            producer.values.clear(1);
        });
        gate.leave(lease);
    });
    std::thread reader([&] {
        Lease lease;
        CHECK(gate.try_enter(lease));
        ++ready;
        bool seen = false;
        while (!seen) {
            execute(lease, consumer, [&] {
                CHECK(!atomic_reference(AtomicOp::Read, consumer.values, 0, 3));
                seen = consumer.values.reference(3).address != 0;
            });
            CHECK(gate.poll(lease, consumer.roots()) == PollResult::Continue);
        }
        auto verify = [&] {
            const auto result = consumer.values.reference(3);
            CHECK(result == world.initial);
            CHECK(ManagedAccess::payload(world.heap, result).load_bits() == pattern);
        };
        execute(lease, consumer, verify);
        execute(lease, consumer, [&] {
            CHECK(atomic_reference(AtomicOp::Write, consumer.values, 0, no_slot));
            consumer.values.clear(0);
            consumer.values.clear(1);
        });
        const auto ticket = gate.block(lease, consumer.roots());
        blocked = true;
        while (!resume.load()) {
            std::this_thread::yield();
        }
        CHECK(gate.try_resume(ticket, ReturnMode::Continue));
        execute(ticket, consumer, verify);
        consumer.values.clear(3);
        gate.leave(ticket);
    });
    writer.join();
    while (!blocked.load()) {
        std::this_thread::yield();
    }
    const auto snapshot = Scan::stop(world);
    CHECK(snapshot.roots == 1 && snapshot.objects_marked == 1 && !world.heap.alive(world.holder));
    resume = true;
    reader.join();
    CHECK(Scan::stop(world).objects_freed == 1);
}

// As in a real call, writing the result consumes the byref. The first
// attempt fails, then its return value becomes the second comparand.
void ordered_exchange() {
    World world;
    auto& gate = world.gate;
    auto& heap = world.heap;
    heap.begin_incremental(&world.holder, 1);
    CHECK(heap.mark_slice(4));
    const auto rejected = heap.allocate(world.box);
    const auto installed = heap.allocate(world.box);
    Lease lease;
    CHECK(gate.try_enter(lease));
    Activation frame(world);
    auto& values = frame.values;
    {
        ExecutionGate::Access access(gate, lease);
        CHECK(static_cast<bool>(access));
        values.set_reference(3, world.holder);
        values.set_address(0, world.location);
        values.set_reference(1, rejected);
        values.set_reference(2, rejected);
        CHECK(!atomic_reference(AtomicOp::CompareExchange, values, 0, 0));
        CHECK(values.reference(0) == world.initial && world.location.load_reference() == world.initial);
        values.set_reference(2, values.reference(0));
        values.set_address(0, world.location);
        values.set_reference(1, installed);
        CHECK(atomic_reference(AtomicOp::CompareExchange, values, 0, 0));
        CHECK(values.reference(0) == world.initial && world.location.load_reference() == installed);
        values.clear(1);
        values.clear(2);
    }
    Scan finish{world, CollectionPhase::Finish};
    gate.scan_owned(lease, frame.roots(), Scan::run, &finish);
    CHECK(!finish.stats.fell_back && finish.stats.barrier_marks == 1 && !heap.alive(rejected));
    {
        ExecutionGate::Access access(gate, lease);
        CHECK(static_cast<bool>(access));
        CHECK(world.location.load_reference() == installed);
        values.clear(3);
    }
    Scan reconcile{world, CollectionPhase::Full};
    gate.scan_owned(lease, frame.roots(), Scan::run, &reconcile);
    CHECK(reconcile.stats.roots == 1 && reconcile.stats.objects_freed == 2 && heap.alive(world.initial));
    values.clear(0);
    gate.leave(lease);
    CHECK(Scan::stop(world).objects_freed == 1);
}

void invalid_paths() {
    World world;
    auto& heap = world.heap;
    auto& gate = world.gate;
    Activation frame(world);
    auto& values = frame.values;
    const auto incoming = heap.allocate(world.box);
    frame.prepare(world, incoming);
    auto exchange = [&] { atomic_reference(AtomicOp::CompareExchange, values, 0, 3); };
    // A comparison mismatch must not bypass authorization. Exercise both
    // address-level and underlying heap-window read-only restrictions.
    values.set_reference(2, {});
    values.set_address(0, values.address(0).read_only());
    reject(Error::Unsupported, exchange);
    values.set_address(0, world.location.read_only());
    reject(Error::Unsupported, exchange);
    CHECK(world.location.load_reference() == world.initial && !values.reference(3).address);

    // A successful comparison may not mutate during tracing. Neither the
    // destination slot nor the shared location can change on this failure.
    frame.prepare(world, incoming);
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto visit) {
            visit(world.holder);
            exchange();
        });
    });
    CHECK(world.location.load_reference() == world.initial && !values.reference(3).address);
    values.set_reference(2, {});
    for (auto op : {AtomicOp::CompareExchange, AtomicOp::Read}) {
        reject(Error::InternalError, [&] {
            heap.collect_from([&](auto visit) {
                visit(world.holder);
                atomic_reference(op, values, 0, 3);
            });
        });
        CHECK(world.location.load_reference() == world.initial && !values.reference(3).address);
    }
    CHECK(!heap.tracing() && heap.live_objects() == 3);

    Lease lease;
    CHECK(gate.try_enter(lease));
    {
        ExecutionGate::Access access(gate, lease);
        CHECK(static_cast<bool>(access));
        // Deliberate protocol violations, rejected before locking admission.
        reject(Error::WrongState, [&] { gate.poll(lease, frame.roots()); });
        reject(Error::WrongState, [&] { gate.pause_for(0ms, Scan::run, nullptr); });
        reject(Error::WrongState, [&] { gate.scan_owned(lease, frame.roots(), Scan::run, nullptr); });
        CHECK(atomic_reference(AtomicOp::Exchange, values, 0, 0));
        CHECK(values.reference(0) == world.initial && world.location.load_reference() == incoming);
        values.clear(1);
        values.clear(2);
    }
    Scan scan{world, CollectionPhase::Full};
    gate.scan_owned(lease, frame.roots(), Scan::run, &scan);
    CHECK(scan.stats.roots == 1 && scan.stats.objects_freed == 2 && heap.alive(world.initial));
    values.clear(0);
    gate.leave(lease);
    CHECK(Scan::stop(world).objects_freed == 1);
}

}  // namespace

int main() {
    invalid_paths();
    ordered_exchange();
    unsigned misses = 0;
    for (unsigned i = 0; i < 64; ++i) {
        reference_publication();
        Race race;
        misses += race.run(i % 2 != 0);
    }
    CHECK(misses > 0);
    std::printf("Atomic GC OK: 64 publications, 64 races, 32 pressure stops, 32 barrier marks, %u access misses\n", misses);
}
