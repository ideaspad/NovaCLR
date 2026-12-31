#include "vm/monitor_state.h"
#include "vm/object_ops.h"

#include <cstdio>
#include <cstring>
#include <exception>
#include <thread>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

#define CHECK(check) do { if (!(check)) throw __LINE__; } while (false)

template<class Operation>
void rejects(Error expected, Operation operation) {
    try {
        operation();
    } catch (const Failure& error) {
        CHECK(error.code == expected);
        return;
    }
    throw __LINE__;
}

void invalid_exit(MonitorState& locks, gc::ObjectRef object) {
    try {
        locks.exit(object);
    } catch (const ObjectFault& fault) {
        CHECK(fault.kind == FaultKind::SynchronizationLock);
        CHECK(std::strcmp(fault.type_name(), "Threading.SynchronizationLockException") == 0);
        return;
    }
    throw __LINE__;
}

// Transfer exclusive execution to a different host thread, then back. No
// two threads access the heap or the monitor table at the same time.
template<class Operation>
void on_another_thread(Operation operation) {
    std::exception_ptr failure;
    std::thread worker([&] {
        try {
            operation();
        } catch (...) {
            failure = std::current_exception();
        }
    });
    worker.join();
    if (failure) {
        std::rethrow_exception(failure);
    }
}

void run() {
    const auto layout = types::ManagedLayout::primitive({8, 8}, types::StorageKind::Int32);
    const gc::HeapType type{gc::HeapShape::Box, layout};
    gc::PreciseHeap heap(1u << 20, 8);
    gc::PreciseHeap other(1u << 20, 8);
    MonitorState locks(heap);
    CHECK(locks.empty());
    const auto collect = [&] {
        return heap.collect_from([&](auto visit) { locks.visit_roots(visit); });
    };
    const auto a = heap.allocate(type);
    const auto alias = heap.checked_ref(a.address);
    const auto b = heap.allocate(type);
    const auto unheld = heap.allocate(type);
    const auto foreign = other.allocate(type);
    const gc::ObjectRef forged{a.address, a.generation + 1};
    rejects(Error::InternalError, [&] { locks.enter({}); });
    rejects(Error::InternalError, [&] { locks.exit({}); });
    rejects(Error::StaleHandle, [&] { locks.enter(foreign); });
    invalid_exit(locks, a);

    locks.enter(a);
    CHECK(!locks.empty());
    locks.enter(alias);
    rejects(Error::StaleHandle, [&] { locks.enter(forged); });
    rejects(Error::StaleHandle, [&] { locks.exit(forged); });
    invalid_exit(locks, b);
    locks.enter(b);
    const auto first = collect();
    CHECK(first.roots == 2 && first.objects_marked == 2 && first.objects_freed == 1);
    CHECK(heap.alive(a) && heap.alive(b) && !heap.alive(unheld));
    rejects(Error::StaleHandle, [&] { locks.enter(unheld); });
    locks.exit(a);
    locks.exit(b);
    invalid_exit(locks, b);
    on_another_thread([&] {
        rejects(Error::Unsupported, [&] { locks.enter(a); });
        invalid_exit(locks, alias);
        locks.enter(b);
        locks.exit(b);
    });
    CHECK(collect().roots == 1 && heap.alive(a) && !heap.alive(b));
    locks.exit(alias);
    invalid_exit(locks, a);
    CHECK(collect().roots == 0 && !heap.alive(a));
    CHECK(locks.empty());
    rejects(Error::StaleHandle, [&] { locks.exit(a); });

    // A terminated owner cannot transfer ownership by OS thread-id reuse.
    const auto abandoned = heap.allocate(type);
    on_another_thread([&] { locks.enter(abandoned); });
    on_another_thread([&] {
        rejects(Error::Unsupported, [&] { locks.enter(abandoned); });
        invalid_exit(locks, abandoned);
    });
    CHECK(collect().roots == 1 && heap.alive(abandoned));
    CHECK(!locks.empty());
    locks.retire_domain();
    CHECK(locks.empty());
}
}  // namespace

int main() {
    try {
        run();
        std::puts("Monitor state component OK");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "Unexpected failure %s\n", error.reason);
    } catch (const ObjectFault& fault) {
        std::fprintf(stderr, "Unexpected %s\n", fault.type_name());
    } catch (int line) {
        std::fprintf(stderr, "Monitor check failed at %d\n", line);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
