#include "threading/callback_registry.h"

#include "base/kernel.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <mutex>
#include <thread>

namespace {

using namespace novaclr::threading;
using novaclr::Error;
using novaclr::Failure;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "callback check failed at line %d\n", line);
        std::abort();
    }
}

#define CHECK(expr) check((expr), __LINE__)

template <class F>
void expect_error(Error code, F run) {
    try {
        run();
    } catch (const Failure& failure) {
        CHECK(failure.code == code);
        return;
    }
    CHECK(false);
}

// Only the watchdog uses a timeout. Test order comes from explicit handoffs.
class Barrier {
public:
    void signal() {
        std::lock_guard<std::mutex> lock(mutex_);
        ready_ = true;
        changed_.notify_all();
    }

    void wait() {
        std::unique_lock<std::mutex> lock(mutex_);
        CHECK(changed_.wait_for(lock, std::chrono::seconds(15), [&] { return ready_; }));
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool ready_ = false;
};

void expect_action(CallbackRegistry& registry, CallbackToken token, CallbackAction expected) {
    const auto work = registry.claim_work();
    CHECK(work && work->action == expected);
    CHECK(work->token.epoch == token.epoch && work->token.serial == token.serial);
    CHECK(work->token.slot == token.slot && work->root_id == 7 && work->resource_id == 9);
}

struct Blocked {
    Barrier entered;
    Barrier resume;
    std::atomic<unsigned> calls{0};
};

void block(void* data, std::uint64_t event) {
    auto& blocked = *static_cast<Blocked*>(data);
    CHECK(event == 23);
    ++blocked.calls;
    blocked.entered.signal();
    blocked.resume.wait();
}

void test_queued_and_entered(bool acknowledge_first) {
    CallbackRegistry registry(11, 1);
    Blocked blocked;
    const auto token = registry.reserve({7, 9, CallbackOwnership::Owned, true, block, &blocked});
    CHECK(registry.finish_registration(token, true));
    Barrier queued;
    Barrier deliver;
    std::thread late([&] {
        queued.signal();
        deliver.wait();
        CHECK(!registry.dispatch(token, 99));
    });
    std::thread entered([&] { CHECK(registry.dispatch(token, 23)); });
    queued.wait();
    blocked.entered.wait();
    registry.request_close();
    registry.request_close();
    expect_action(registry, token, CallbackAction::Revoke);
    CHECK(!registry.claim_work());
    CHECK(registry.progress().in_flight == 1);
    CHECK(!registry.confirm_released(token));
    CHECK(!registry.confirm_retired(token));
    const auto stop_platform = [&] {
        deliver.signal();
        late.join();
        CHECK(registry.confirm_revoked(token));
        CHECK(!registry.confirm_revoked(token));
    };
    const auto exit_bridge = [&] {
        blocked.resume.signal();
        entered.join();
    };
    if (acknowledge_first) {
        stop_platform();
        CHECK(!registry.claim_work() && !registry.progress().drained());
        CHECK(registry.progress().in_flight == 1);
        exit_bridge();
    } else {
        exit_bridge();
        CHECK(!registry.claim_work() && registry.progress().awaiting_revocation == 1);
        stop_platform();
    }
    CHECK(blocked.calls == 1 && registry.progress().in_flight == 0);
    expect_action(registry, token, CallbackAction::ReleaseOwned);
    CHECK(!registry.claim_work() && registry.progress().awaiting_release == 1);
    CHECK(!registry.confirm_retired(token));
    CHECK(registry.confirm_released(token));
    CHECK(!registry.confirm_released(token));
    expect_action(registry, token, CallbackAction::RetireRoot);
    CHECK(!registry.claim_work() && registry.progress().awaiting_retirement == 1);
    CHECK(registry.confirm_retired(token));
    CHECK(!registry.confirm_retired(token) && registry.progress().drained());
}

void increment(void* data, std::uint64_t) {
    ++*static_cast<unsigned*>(data);
}

void test_registration_close_race(bool active) {
    CallbackRegistry registry(12, 1);
    unsigned calls = 0;
    CallbackBinding binding{7, 9, CallbackOwnership::Borrowed, false, increment, &calls};
    expect_error(Error::Unsupported, [&] { registry.reserve(binding); });
    binding.can_confirm_quiescence = true;
    const auto token = registry.reserve(binding);
    CHECK(!registry.dispatch(token, 0));
    Barrier registering;
    Barrier finish;
    std::thread platform([&] {
        registering.signal();
        finish.wait();
        CHECK(registry.finish_registration(token, active));
        CHECK(!registry.finish_registration(token, !active));
        CHECK(!registry.dispatch(token, 1));
    });
    registering.wait();
    registry.request_close();
    CHECK(!registry.claim_work() && registry.progress().awaiting_registration == 1);
    expect_error(Error::WrongState, [&] { registry.reserve(binding); });
    finish.signal();
    platform.join();
    if (active) {
        expect_action(registry, token, CallbackAction::Revoke);
        CHECK(registry.confirm_revoked(token));
    }
    expect_action(registry, token, CallbackAction::RetireRoot);
    CHECK(registry.confirm_retired(token));
    CHECK(calls == 0 && registry.progress().drained());
}

void test_stale_event_after_reuse() {
    unsigned calls = 0;
    CallbackBinding binding{7, 9, CallbackOwnership::Borrowed, true, increment, &calls};
    CallbackToken retired{};
    CallbackToken first{};
    for (std::uint64_t epoch = 20; epoch <= 21; ++epoch) {
        CallbackRegistry registry(epoch, 1);
        for (int i = 0; i < 2; ++i) {
            const auto current = registry.reserve(binding);
            if (!first.epoch) {
                first = current;
            } else if (!i) {
                CHECK(first.epoch != current.epoch && first.serial == current.serial && first.slot == current.slot);
                CHECK(!registry.finish_registration(first, true));
            }
            CHECK(!registry.finish_registration(retired, true));
            CHECK(registry.finish_registration(current, true));
            if (current.epoch != first.epoch) {
                CHECK(!registry.dispatch(first, 1));
            }
            CHECK(!registry.dispatch(retired, 1) && !registry.request_stop(retired));
            CHECK(registry.dispatch(current, 2));
            CHECK(registry.request_stop(current));
            CHECK(!registry.dispatch(current, 3));
            expect_action(registry, current, CallbackAction::Revoke);
            CHECK(!registry.confirm_revoked(retired));
            CHECK(registry.confirm_revoked(current));
            expect_action(registry, current, CallbackAction::RetireRoot);
            CHECK(!registry.confirm_retired(retired));
            CHECK(registry.confirm_retired(current));
            retired = current;
        }
        registry.request_close();
        CHECK(registry.progress().drained());
    }
    CHECK(calls == 4);
}

void block_one(void* data, std::uint64_t event) {
    CHECK(event < 2);
    auto& item = static_cast<Blocked*>(data)[event];
    item.entered.signal();
    item.resume.wait();
}

void test_two_bridges_and_independent_release() {
    CallbackRegistry registry(45, 2);
    Blocked blocked[2];
    CallbackBinding binding{7, 9, CallbackOwnership::Owned, true, block_one, blocked};
    const auto token = registry.reserve(binding);
    CHECK(registry.finish_registration(token, true));
    expect_error(Error::BadArgument, [&] { registry.reserve(binding); });
    binding.root_id = 8;
    expect_error(Error::BadArgument, [&] { registry.reserve(binding); });
    binding.resource_id = 10;
    const auto other = registry.reserve(binding);
    binding.root_id = 12;
    binding.resource_id = 13;
    expect_error(Error::LimitExceeded, [&] { registry.reserve(binding); });
    CHECK(!registry.dispatch({token.epoch, token.serial, UINT32_MAX}, 1));

    std::thread first([&] { CHECK(registry.dispatch(token, 0)); });
    std::thread second([&] { CHECK(registry.dispatch(token, 1)); });
    blocked[0].entered.wait();
    blocked[1].entered.wait();
    CHECK(registry.progress().in_flight == 2);
    registry.request_close();
    expect_action(registry, token, CallbackAction::Revoke);
    std::thread provider([&] {
        CHECK(registry.confirm_revoked(token));
        CHECK(registry.finish_registration(other, false));
    });
    provider.join();
    blocked[0].resume.signal();
    first.join();
    CHECK(registry.progress().in_flight == 1);

    // A failed platform registration still owns its pre-reserved resource.
    auto work = registry.claim_work();
    CHECK(work && work->action == CallbackAction::ReleaseOwned && work->resource_id == 10);
    CHECK(!registry.claim_work() && !registry.confirm_released(token));
    CHECK(registry.confirm_released(other));
    work = registry.claim_work();
    CHECK(work && work->action == CallbackAction::RetireRoot && work->root_id == 8);
    CHECK(registry.confirm_retired(other));
    CHECK(!registry.claim_work() && registry.progress().registrations == 1);
    blocked[1].resume.signal();
    second.join();
    expect_action(registry, token, CallbackAction::ReleaseOwned);
    CHECK(registry.confirm_released(token));
    expect_action(registry, token, CallbackAction::RetireRoot);
    CHECK(registry.confirm_retired(token) && registry.progress().drained());
}

struct Reentry {
    CallbackRegistry& registry;
    CallbackToken token{};
};

void request_during_dispatch(void* data, std::uint64_t) {
    auto& state = *static_cast<Reentry*>(data);
    CHECK(!state.registry.dispatch(state.token, 1));
    state.registry.request_close();
    expect_error(Error::WrongState, [&] { state.registry.claim_work(); });
    CHECK(state.registry.progress().in_flight == 1);
    throw Failure{Error::ManagedException, "test callback unwinding"};
}

void test_close_inside_bridge(bool on_owner) {
    CallbackRegistry registry(31, 1);
    Reentry state{registry};
    state.token = registry.reserve({7, 9, CallbackOwnership::Borrowed, true, request_during_dispatch, &state});
    CHECK(registry.finish_registration(state.token, true));
    const auto run = [&] {
        expect_error(Error::ManagedException, [&] { registry.dispatch(state.token, 0); });
    };
    if (on_owner) {
        run();
    } else {
        std::thread external([&] {
            expect_error(Error::WrongState, [&] { registry.request_close(); });
            run();
        });
        external.join();
    }
    CHECK(registry.progress().closing && registry.progress().in_flight == 0);
    expect_action(registry, state.token, CallbackAction::Revoke);
    CHECK(registry.confirm_revoked(state.token));
    expect_action(registry, state.token, CallbackAction::RetireRoot);
    CHECK(registry.confirm_retired(state.token));
    CHECK(registry.progress().drained());
}

}  // namespace

int main() {
    expect_error(Error::BadArgument, [] { CallbackRegistry invalid(0, 1); });
    expect_error(Error::BadArgument, [] { CallbackRegistry invalid(1, 0); });
    for (bool first : {false, true}) {
        test_queued_and_entered(first);
        test_registration_close_race(first);
        test_close_inside_bridge(first);
    }
    test_stale_event_after_reuse();
    test_two_bridges_and_independent_release();
    std::puts("Callback registry OK: queued, in-flight, activation, unwind, ownership, stale events");
}
