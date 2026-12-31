#include "threading/callback_registry.h"
#include "threading/execution_gate.h"
#include "gc/precise_heap.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "callback gate check failed at line %d\n", line);
        std::abort();
    }
}

#define CHECK(expr) check((expr), __LINE__)

struct Scan {
    ExecutionGate& gate;
    gc::PreciseHeap& heap;
    std::promise<void> started;
    std::promise<void> resume;
};

void collect(const RootBatch* roots, std::size_t count, void* data) {
    auto& scan = *static_cast<Scan*>(data);
    CHECK(count == 1);
    if (roots[0].count) {
        // While the pause is committed the platform may confirm revocation,
        // but no clean-up participant may yet withdraw the published root.
        scan.started.set_value();
        CHECK(scan.resume.get_future().wait_for(15s) == std::future_status::ready);
    }
    ExecutionGate::Access access(scan.gate);
    CHECK(static_cast<bool>(access));
    const auto& batch = roots[0];
    const auto stats = scan.heap.collect(static_cast<const gc::ObjectRef*>(batch.data), batch.count);
    CHECK(stats.roots == batch.count && stats.objects_marked == batch.count);
    CHECK(stats.objects_freed == 1);
}

void reject_event(void*, std::uint64_t) {
    CHECK(false);
}

void test_scan_during_revoke(bool fault) {
    const auto layout = types::ManagedLayout::aggregate({8, 8}, {}, types::LayoutRule::Auto, 0,
                                                        types::StorageKind::ObjectData);
    const gc::HeapType type{gc::HeapShape::Object, layout};
    gc::PreciseHeap heap(256, 2);
    const auto recipient = heap.allocate(type);
    const auto garbage = heap.allocate(type);
    gc::ObjectRef published = recipient;
    const std::uint64_t epoch = fault ? 81 : 80;
    ExecutionGate gate(epoch, 1);
    CallbackRegistry registry(epoch, 1);
    Lease lease{};
    CHECK(gate.try_reserve({&published, 1}, lease));
    const auto token = registry.reserve({lease.serial, 9, CallbackOwnership::Borrowed, true, reject_event, nullptr});
    CHECK(registry.finish_registration(token, true));
    registry.request_close();
    gate.request_close();
    const auto revoke = registry.claim_work();
    CHECK(revoke && revoke->action == CallbackAction::Revoke);

    Scan scan{gate, heap, {}, {}};
    std::thread collector([&] { CHECK(gate.pause_for(15s, collect, &scan)); });
    CHECK(scan.started.get_future().wait_for(15s) == std::future_status::ready);
    CHECK(!registry.dispatch(token, 1));
    CHECK(registry.confirm_revoked(token));
    const auto cleanup = registry.claim_work();
    CHECK(cleanup && cleanup->action == CallbackAction::RetireRoot && cleanup->root_id == lease.serial);
    CHECK(!gate.try_resume(lease, ReturnMode::Cleanup));
    CHECK(!registry.claim_work() && registry.progress().awaiting_retirement == 1);
    CHECK(!gate.try_finish_close());
    scan.resume.set_value();
    collector.join();

    CHECK(heap.alive(recipient) && !heap.alive(garbage));
    CHECK(!gate.try_finish_close());
    if (fault) {
        gate.fault();
        CHECK(!gate.try_resume(lease, ReturnMode::Continue));
    }
    CHECK(gate.try_resume(lease, ReturnMode::Cleanup));
    published = {};
    CHECK(registry.confirm_retired(token));
    CHECK(!registry.confirm_retired(token) && registry.progress().drained());
    CHECK(!gate.try_finish_close());
    gate.leave(lease);
    if (!fault) {
        CHECK(gate.pause_for(15s, collect, &scan));
        CHECK(!heap.alive(recipient));
    }
    CHECK(gate.try_finish_close() && !gate.try_finish_close());
}

}  // namespace

int main() {
    test_scan_during_revoke(false);
    test_scan_during_revoke(true);
    std::puts("Callback gate OK: scan, revoke, deferred cleanup, sole root, fault");
}
