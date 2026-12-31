#include "vm/resource_ownership.h"

#include "base/kernel.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

using namespace novaclr::vm;
using novaclr::Error;
using novaclr::Failure;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "resource_ownership check failed at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(expr) check((expr), __LINE__)

template <class F>
void expect_error(Error expected, F run) {
    try {
        run();
    } catch (const Failure& failure) {
        CHECK(failure.code == expected);
        return;
    }
    CHECK(false);
}

// Explicit deterministic handoff barrier; only the watchdog uses a timeout.
class Barrier {
public:
    void signal() {
        std::lock_guard<std::mutex> lock(mutex_);
        ready_ = true;
        cv_.notify_all();
    }

    void wait() {
        std::unique_lock<std::mutex> lock(mutex_);
        CHECK(cv_.wait_for(lock, std::chrono::seconds(15), [&] { return ready_; }));
    }

    bool signaled() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return ready_;
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool ready_ = false;
};

struct NativeMock {
    int id = 0;
    std::atomic<int> revoke_calls{0};
    std::atomic<int> release_calls{0};
    std::atomic<int> sequence{0};
    std::atomic<int> revoke_order{0};
    std::atomic<int> release_order{0};
    std::atomic<int> last_revoke_reason{-1};
    std::atomic<int> last_release_reason{-1};
    std::atomic<int> release_outcome{static_cast<int>(ReleaseOutcome::Completed)};
    void* last_revoked_handle = nullptr;
    void* last_released_handle = nullptr;
    Barrier* on_release_entered = nullptr;
    Barrier* on_release_resume = nullptr;
    ResourceOwnershipTable* reentrant_table = nullptr;
    ResourceToken reentrant_token{};
    bool confirm_quiescent_in_revoke = false;
    bool probe_reentrant_in_revoke = false;
    bool probe_reentrant_in_release = false;
    DrainStatus observed_revoke_drain = DrainStatus::Released;
    DrainStatus observed_release_drain = DrainStatus::Released;
    bool observed_quiescent_confirm = false;
};

void mock_revoke(void* resource, void* context, ReleaseReason reason) noexcept {
    auto& mock = *static_cast<NativeMock*>(context);
    mock.last_revoked_handle = resource;
    mock.last_revoke_reason.store(static_cast<int>(reason));
    mock.revoke_order.store(++mock.sequence);
    ++mock.revoke_calls;
    if (mock.confirm_quiescent_in_revoke && mock.reentrant_table) {
        mock.observed_quiescent_confirm =
            mock.reentrant_table->confirm_quiescent(mock.reentrant_token);
    }
    if (mock.probe_reentrant_in_revoke && mock.reentrant_table) {
        mock.observed_revoke_drain = mock.reentrant_table->drain_resource(
            mock.reentrant_token, std::chrono::milliseconds{1000});
    }
}

ReleaseOutcome mock_release(void* resource, void* context, ReleaseReason reason) noexcept {
    auto& mock = *static_cast<NativeMock*>(context);
    mock.last_released_handle = resource;
    mock.last_release_reason.store(static_cast<int>(reason));
    mock.release_order.store(++mock.sequence);
    ++mock.release_calls;
    if (mock.on_release_entered) {
        mock.on_release_entered->signal();
    }
    if (mock.on_release_resume) {
        mock.on_release_resume->wait();
    }
    if (mock.probe_reentrant_in_release && mock.reentrant_table) {
        mock.observed_release_drain = mock.reentrant_table->drain_domain(
            std::chrono::milliseconds{1000});
    }
    return static_cast<ReleaseOutcome>(mock.release_outcome.load());
}

ResourceSpec make_owned_spec(ResourceOwner owner, NativeMock& mock,
                             QuiescenceMode quiescence = QuiescenceMode::LocalOnly,
                             bool with_revoke = true,
                             bool allow_finalizer = false,
                             std::uint32_t kind_tag = 1) {
    ResourceSpec spec{};
    spec.owner = owner;
    spec.ownership = OwnershipKind::Owned;
    spec.quiescence = quiescence;
    spec.supports_quiescence_proof = true;
    spec.allows_finalizer_cleanup = allow_finalizer;
    spec.kind_tag = kind_tag;
    spec.callbacks.on_revoke = with_revoke ? mock_revoke : nullptr;
    spec.callbacks.on_release = mock_release;
    spec.callbacks.context = &mock;
    return spec;
}

ResourceSpec make_borrowed_spec(ResourceOwner owner, NativeMock* mock = nullptr,
                                QuiescenceMode quiescence = QuiescenceMode::LocalOnly,
                                bool allow_finalizer = false) {
    ResourceSpec spec{};
    spec.owner = owner;
    spec.ownership = OwnershipKind::Borrowed;
    spec.quiescence = quiescence;
    spec.supports_quiescence_proof = true;
    spec.allows_finalizer_cleanup = allow_finalizer;
    spec.kind_tag = 2;
    spec.callbacks.on_revoke = mock ? mock_revoke : nullptr;
    spec.callbacks.on_release = nullptr;
    spec.callbacks.context = mock;
    return spec;
}

void test_validation_and_capacity() {
    expect_error(Error::BadArgument, [] { ResourceOwnershipTable invalid(0, 4); });
    expect_error(Error::BadArgument, [] { ResourceOwnershipTable invalid(1, 0); });

    ResourceOwnershipTable table(10, 2);
    CHECK(table.domain_id() == 10);
    CHECK(!table.finalizer_cleanup_enabled());

    NativeMock mock{1};
    // Invalid owners.
    expect_error(Error::BadArgument, [&] { table.reserve(make_owned_spec({0, 0}, mock)); });
    expect_error(Error::BadArgument, [&] { table.reserve(make_owned_spec({0, 1}, mock)); });
    expect_error(Error::BadArgument, [&] { table.reserve(make_owned_spec({1, 0}, mock)); });

    // Owned without native release must be rejected before acquisition (DESIGN-024 §6.5.3).
    {
        auto spec = make_owned_spec({1, 1}, mock);
        spec.callbacks.on_release = nullptr;
        expect_error(Error::Unsupported, [&] { table.reserve(spec); });
    }
    // Borrowed must not supply a native destruction hook.
    {
        auto spec = make_borrowed_spec({1, 1});
        spec.callbacks.on_release = mock_release;
        expect_error(Error::BadArgument, [&] { table.reserve(spec); });
    }
    // External quiescence without proof rejected upfront (DESIGN-024 §6.5.2).
    {
        auto spec = make_owned_spec({1, 1}, mock, QuiescenceMode::RequiresExternalConfirmation);
        spec.supports_quiescence_proof = false;
        expect_error(Error::Unsupported, [&] { table.reserve(spec); });
    }
    // Finalizer cleanup opt-in refused on default table (ADR-0032 strictly Proposed).
    {
        auto spec = make_owned_spec({1, 1}, mock, QuiescenceMode::LocalOnly, true, true);
        expect_error(Error::Unsupported, [&] { table.reserve(spec); });
    }

    // Negative timeouts rejected.
    expect_error(Error::BadArgument, [&] {
        table.drain_domain(std::chrono::milliseconds{-1});
    });
    expect_error(Error::BadArgument, [&] {
        table.drain_owner({1, 1}, std::chrono::milliseconds{-5});
    });

    // Attach / commit preconditions and capacity limits.
    const auto t1 = table.reserve(make_owned_spec({1, 1}, mock));
    expect_error(Error::BadArgument, [&] { table.attach_resource(t1, nullptr); });
    expect_error(Error::WrongState, [&] { table.commit_registration(t1); });
    expect_error(Error::WrongState, [&] { table.borrow(t1); });
    CHECK(!table.try_borrow(t1));
    CHECK(!table.try_enter_callback(t1));
    expect_error(Error::WrongState, [&] {
        table.drain_resource(t1, std::chrono::milliseconds{0});
    });
    int handle1 = 42;
    table.attach_resource(t1, &handle1);
    expect_error(Error::WrongState, [&] { table.attach_resource(t1, &handle1); });
    CHECK(table.commit_registration(t1) == CommitStatus::Committed);
    expect_error(Error::WrongState, [&] { table.commit_registration(t1); });
    expect_error(Error::WrongState, [&] { table.attach_resource(t1, &handle1); });
    expect_error(Error::WrongState, [&] { table.abort_registration(t1); });

    const auto t2 = table.reserve(make_borrowed_spec({1, 1}));
    CHECK(table.commit_registration(t2) == CommitStatus::Committed);
    expect_error(Error::LimitExceeded, [&] { table.reserve(make_owned_spec({2, 1}, mock)); });

    // Max timeout must not overflow steady_clock deadline arithmetic.
    CHECK(table.close_resource(t1, std::chrono::milliseconds::max()) == DrainStatus::Released);
    CHECK(mock.revoke_calls == 1 && mock.release_calls == 1);
    CHECK(mock.revoke_order < mock.release_order);

    // Slot 0 freed -> new registration succeeds with strictly greater generation.
    const auto t3 = table.reserve(make_owned_spec({2, 1}, mock));
    CHECK(t3.slot == t1.slot && t3.generation > t1.generation);
    CHECK(table.commit_registration(t3, &handle1) == CommitStatus::Committed);

    CHECK(table.drain_domain(std::chrono::milliseconds::max()) == DrainStatus::Released);
    CHECK(table.progress().is_drained());
    CHECK(mock.release_calls == 2);
}

void test_early_init_failure_rollback() {
    ResourceOwnershipTable table(20, 4);
    const ResourceOwner owner{55, 7};
    NativeMock mock{2};
    int native_obj = 99;

    // 1. Pre-attach exception unwinds RegistrationGuard: zero revoke, zero release, owner clean.
    ResourceToken pre_attach_token{};
    try {
        auto guard = table.begin_registration(make_owned_spec(owner, mock));
        pre_attach_token = guard.token();
        CHECK(guard && !guard.has_attached_resource());
        CHECK(table.owner_resource_count(owner) == 1);
        const auto snap = table.inspect(pre_attach_token);
        CHECK(snap && snap->state == ResourceState::Reserved && !snap->has_resource);
        throw std::runtime_error("simulated pre-attach failure");
    } catch (const std::runtime_error&) {
    }
    CHECK(mock.revoke_calls == 0 && mock.release_calls == 0);
    CHECK(table.owner_resource_count(owner) == 0);
    CHECK(table.progress().live_count() == 0);
    CHECK(table.progress().total_rolled_back == 1);
    CHECK(table.progress().total_released == 0);
    CHECK(!table.inspect(pre_attach_token));
    CHECK(table.close_resource(pre_attach_token) == DrainStatus::StaleToken);

    // 2. Post-attach exception unwinds RegistrationGuard (LocalOnly): revokes & releases ONCE.
    ResourceToken post_attach_token{};
    try {
        auto guard = table.begin_registration(make_owned_spec(owner, mock));
        post_attach_token = guard.token();
        guard.attach(&native_obj);
        CHECK(guard.has_attached_resource());
        throw std::runtime_error("simulated post-attach ctor throw");
    } catch (const std::runtime_error&) {
    }
    CHECK(mock.revoke_calls == 1 && mock.release_calls == 1);
    CHECK(mock.revoke_order < mock.release_order);
    CHECK(mock.last_revoked_handle == &native_obj && mock.last_released_handle == &native_obj);
    CHECK(mock.last_revoke_reason == static_cast<int>(ReleaseReason::EarlyInitRollback));
    CHECK(mock.last_release_reason == static_cast<int>(ReleaseReason::EarlyInitRollback));
    CHECK(table.owner_resource_count(owner) == 0);
    CHECK(table.progress().live_count() == 0);
    CHECK(table.progress().total_rolled_back == 2);
    CHECK(table.progress().total_released == 1);
    CHECK(!table.try_borrow(post_attach_token));

    // 3. Explicit rollback() followed by destructor is idempotent (never double-releases).
    {
        auto guard = table.begin_registration(make_owned_spec(owner, mock));
        guard.attach(&native_obj);
        CHECK(guard.rollback() == DrainStatus::Released);
        CHECK(!guard);
        CHECK(guard.rollback() == DrainStatus::StaleToken);
    }
    CHECK(mock.revoke_calls == 2 && mock.release_calls == 2);
    CHECK(table.owner_resource_count(owner) == 0);

    // 4. Post-attach rollback with RequiresExternalConfirmation (partial EventSource-like init).
    NativeMock ext_mock{3};
    int ext_handle = 123;
    ResourceToken ext_token{};
    {
        auto guard = table.begin_registration(
            make_owned_spec(owner, ext_mock, QuiescenceMode::RequiresExternalConfirmation));
        ext_token = guard.token();
        guard.attach(&ext_handle);
        CHECK(guard.rollback(std::chrono::milliseconds{0}) == DrainStatus::TimedOut);
    }
    CHECK(ext_mock.revoke_calls == 1 && ext_mock.release_calls == 0);
    CHECK(ext_mock.last_revoke_reason == static_cast<int>(ReleaseReason::EarlyInitRollback));
    {
        const auto snap = table.inspect(ext_token);
        CHECK(snap && snap->state == ResourceState::Revoking && !snap->quiescent);
    }
    CHECK(!table.try_borrow(ext_token));
    CHECK(!table.try_enter_callback(ext_token));
    CHECK(table.confirm_quiescent(ext_token));
    CHECK(!table.confirm_quiescent(ext_token));
    CHECK(table.drain_resource(ext_token, std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(ext_mock.release_calls == 1);
    CHECK(ext_mock.last_release_reason == static_cast<int>(ReleaseReason::EarlyInitRollback));
    CHECK(table.owner_resource_count(owner) == 0);
    CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
}

void test_revoke_close_stale_and_wrong_domain() {
    ResourceOwnershipTable domain_a(101, 2);
    ResourceOwnershipTable domain_b(202, 2);
    NativeMock mock_a{10};
    NativeMock mock_b{20};
    int handle_a = 100;
    int handle_b = 200;
    const ResourceOwner owner_a{10, 1};
    const ResourceOwner owner_b{20, 1};

    const auto tok_a = domain_a.reserve(make_owned_spec(owner_a, mock_a));
    CHECK(domain_a.commit_registration(tok_a, &handle_a) == CommitStatus::Committed);
    const auto tok_b = domain_b.reserve(make_owned_spec(owner_b, mock_b));
    CHECK(domain_b.commit_registration(tok_b, &handle_b) == CommitStatus::Committed);

    // Same slot & generation, different domain_id: cross-domain must reject everywhere.
    CHECK(tok_a.slot == tok_b.slot && tok_a.generation == tok_b.generation);
    CHECK(tok_a.domain_id != tok_b.domain_id);
    expect_error(Error::StaleHandle, [&] { domain_b.borrow(tok_a); });
    CHECK(!domain_b.try_borrow(tok_a));
    CHECK(!domain_b.try_enter_callback(tok_a));
    CHECK(!domain_b.dispatch_callback(tok_a, [](void*, void*, std::uint64_t) {}, nullptr, 0));
    CHECK(!domain_b.inspect(tok_a));
    CHECK(domain_b.request_revoke(tok_a) == RevokeStatus::WrongDomain);
    CHECK(domain_b.close_resource(tok_a) == DrainStatus::WrongDomain);
    CHECK(domain_b.drain_resource(tok_a, std::chrono::milliseconds{0}) == DrainStatus::WrongDomain);
    CHECK(domain_b.abort_registration(tok_a) == DrainStatus::WrongDomain);
    expect_error(Error::StaleHandle, [&] { domain_b.attach_resource(tok_a, &handle_a); });
    expect_error(Error::StaleHandle, [&] { domain_b.commit_registration(tok_a); });
    CHECK(domain_b.inspect(tok_b)->state == ResourceState::Active);

    // Wrong owner / stale owner generation rejected on checked borrow & callback.
    expect_error(Error::StaleHandle, [&] { domain_a.borrow(tok_a, {10, 2}); });
    expect_error(Error::StaleHandle, [&] { domain_a.borrow(tok_a, {11, 1}); });
    CHECK(!domain_a.try_borrow(tok_a, {10, 2}));
    CHECK(!domain_a.try_enter_callback(tok_a, {11, 1}));
    {
        auto b = domain_a.borrow(tok_a, owner_a);
        CHECK(b && b.resource() == &handle_a && b.owner() == owner_a && b.token() == tok_a);
    }

    // Idempotent request_revoke while in-flight borrow holds resource in Revoking.
    // Same-thread borrow defers on_revoke until outside the borrow scope.
    {
        auto guard = domain_a.borrow(tok_a);
        CHECK(domain_a.request_revoke(tok_a, ReleaseReason::ExplicitClose) == RevokeStatus::Revoked);
        CHECK(domain_a.request_revoke(tok_a, ReleaseReason::DomainFault) ==
              RevokeStatus::AlreadyRevoking);
        const auto snap = domain_a.inspect(tok_a);
        CHECK(snap && snap->state == ResourceState::Revoking &&
              snap->reason == ReleaseReason::ExplicitClose && !snap->revoke_invoked);
        CHECK(mock_a.revoke_calls == 0 && mock_a.release_calls == 0);
        // Use while revoking rejected immediately.
        expect_error(Error::StaleHandle, [&] { domain_a.borrow(tok_a); });
        CHECK(!domain_a.try_borrow(tok_a));
        CHECK(!domain_a.try_enter_callback(tok_a));
    }
    // Deferred on_revoke still pending until outer revoke/drain runs it.
    CHECK(domain_a.inspect(tok_a)->state == ResourceState::Revoking);
    CHECK(domain_a.request_revoke(tok_a, ReleaseReason::DomainFault) ==
          RevokeStatus::AlreadyRevoking);
    CHECK(mock_a.revoke_calls == 1 && mock_a.release_calls == 0);
    CHECK(mock_a.last_revoke_reason == static_cast<int>(ReleaseReason::ExplicitClose));
    CHECK(domain_a.inspect(tok_a)->state == ResourceState::Drained);
    CHECK(domain_a.close_resource(tok_a) == DrainStatus::Released);
    CHECK(mock_a.revoke_calls == 1 && mock_a.release_calls == 1);

    // Repeat close and use-after-close on retired tok_a rejected cleanly.
    CHECK(domain_a.close_resource(tok_a) == DrainStatus::StaleToken);
    CHECK(domain_a.request_revoke(tok_a) == RevokeStatus::StaleToken);
    expect_error(Error::StaleHandle, [&] { domain_a.borrow(tok_a); });
    CHECK(!domain_a.try_borrow(tok_a));
    CHECK(mock_a.release_calls == 1);

    // Slot reuse: new resource reuses slot 0 with higher generation; stale tok_a cannot touch it!
    NativeMock mock_a2{11};
    int handle_a2 = 101;
    const auto tok_a2 = domain_a.reserve(make_owned_spec({10, 2}, mock_a2));
    CHECK(tok_a2.slot == tok_a.slot && tok_a2.generation > tok_a.generation);
    CHECK(domain_a.commit_registration(tok_a2, &handle_a2) == CommitStatus::Committed);

    CHECK(domain_a.request_revoke(tok_a) == RevokeStatus::StaleToken);
    CHECK(domain_a.close_resource(tok_a) == DrainStatus::StaleToken);
    CHECK(!domain_a.try_borrow(tok_a));
    CHECK(!domain_a.confirm_quiescent(tok_a));
    CHECK(domain_a.inspect(tok_a2)->state == ResourceState::Active);
    {
        auto b2 = domain_a.borrow(tok_a2);
        CHECK(b2.resource() == &handle_a2);
    }

    // Borrowed resource drains without destroying underlying handle.
    int borrowed_val = 777;
    const auto btok = domain_a.reserve(make_borrowed_spec(owner_a));
    CHECK(domain_a.commit_registration(btok, &borrowed_val) == CommitStatus::Committed);
    const auto released_before = domain_a.progress().total_released;
    {
        auto bg = domain_a.borrow(btok);
        CHECK(bg.resource() == &borrowed_val);
    }
    CHECK(domain_a.close_resource(btok) == DrainStatus::Released);
    CHECK(domain_a.progress().total_released == released_before);

    CHECK(domain_a.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(domain_b.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(mock_a2.release_calls == 1 && mock_b.release_calls == 1);
}

struct CallbackSync {
    Barrier entered;
    Barrier resume;
    std::atomic<int> calls{0};
    bool should_throw = false;
};

void blocking_callback(void* resource, void* data, std::uint64_t event) {
    auto& sync = *static_cast<CallbackSync*>(data);
    CHECK(resource != nullptr && event == 42);
    ++sync.calls;
    sync.entered.signal();
    sync.resume.wait();
    if (sync.should_throw) {
        throw Failure{Error::ManagedException, "callback exception unwind"};
    }
}

void test_concurrent_borrow_and_callback_drain(bool confirm_quiescence_first) {
    ResourceOwnershipTable table(30, 4);
    NativeMock mock{30};
    int handle = 303;
    const auto tok = table.reserve(make_owned_spec(
        {30, 1}, mock, QuiescenceMode::RequiresExternalConfirmation));
    CHECK(table.commit_registration(tok, &handle) == CommitStatus::Committed);

    Barrier borrow_entered;
    Barrier borrow_resume;
    CallbackSync cb_sync{};
    cb_sync.should_throw = confirm_quiescence_first;

    std::thread borrower([&] {
        auto g1 = table.borrow(tok);
        auto g2 = table.borrow(tok);
        CHECK(g1.resource() == &handle && g2.resource() == &handle);
        borrow_entered.signal();
        borrow_resume.wait();
        g1.release();
    });

    std::thread callback_thread([&] {
        if (cb_sync.should_throw) {
            expect_error(Error::ManagedException, [&] {
                table.dispatch_callback(tok, blocking_callback, &cb_sync, 42);
            });
        } else {
            CHECK(table.dispatch_callback(tok, blocking_callback, &cb_sync, 42));
        }
    });

    borrow_entered.wait();
    cb_sync.entered.wait();
    CHECK(table.progress().in_flight_borrows == 2);
    CHECK(table.progress().in_flight_callbacks == 1);

    CHECK(table.request_revoke(tok) == RevokeStatus::Revoked);
    CHECK(mock.revoke_calls == 1 && mock.release_calls == 0);
    // Late borrows and callbacks must be rejected immediately once revoking.
    CHECK(!table.try_borrow(tok));
    CHECK(!table.dispatch_callback(tok, blocking_callback, &cb_sync, 42));
    CHECK(table.drain_resource(tok, std::chrono::milliseconds{0}) == DrainStatus::TimedOut);

    // Spawn TWO concurrent closers racing to drain and release the same token.
    // Signal entry barriers so both threads are live before releasing the holders.
    Barrier closer1_started;
    Barrier closer2_started;
    Barrier closer1_done;
    Barrier closer2_done;
    DrainStatus status1 = DrainStatus::TimedOut;
    DrainStatus status2 = DrainStatus::TimedOut;
    std::thread closer1([&] {
        closer1_started.signal();
        status1 = table.close_resource(tok, std::chrono::seconds(15));
        closer1_done.signal();
    });
    std::thread closer2([&] {
        closer2_started.signal();
        status2 = table.close_resource(tok, std::chrono::seconds(15));
        closer2_done.signal();
    });
    closer1_started.wait();
    closer2_started.wait();

    if (confirm_quiescence_first) {
        CHECK(table.confirm_quiescent(tok));
        CHECK(!table.confirm_quiescent(tok));
        // Still blocked while borrows & callback are in flight!
        CHECK(mock.release_calls == 0);
        borrow_resume.signal();
        borrower.join();
        // Callback still in flight -> still must not release!
        CHECK(table.progress().in_flight_borrows == 0);
        CHECK(table.progress().in_flight_callbacks == 1);
        CHECK(mock.release_calls == 0);
        cb_sync.resume.signal();
        callback_thread.join();
    } else {
        borrow_resume.signal();
        borrower.join();
        cb_sync.resume.signal();
        callback_thread.join();
        // Both in-flight counts are 0, yet external quiescence is unconfirmed!
        CHECK(table.progress().in_flight_borrows == 0);
        CHECK(table.progress().in_flight_callbacks == 0);
        CHECK(mock.release_calls == 0);
        CHECK(table.inspect(tok)->state == ResourceState::Revoking);
        CHECK(table.confirm_quiescent(tok));
    }

    closer1_done.wait();
    closer2_done.wait();
    closer1.join();
    closer2.join();

    // Both closers succeed (if both entered before retirement) or the late starter
    // observes StaleToken; exactly one releases the underlying native handle.
    CHECK(status1 == DrainStatus::Released || status1 == DrainStatus::StaleToken);
    CHECK(status2 == DrainStatus::Released || status2 == DrainStatus::StaleToken);
    CHECK(status1 == DrainStatus::Released || status2 == DrainStatus::Released);
    CHECK(cb_sync.calls == 1);
    CHECK(mock.revoke_calls == 1 && mock.release_calls == 1);
    CHECK(mock.revoke_order < mock.release_order);
    CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
}

void test_reentrancy_and_deferred_hooks() {
    ResourceOwnershipTable table(40, 4);
    NativeMock mock{40};
    int handle = 404;
    const auto tok = table.reserve(make_owned_spec({40, 1}, mock));
    CHECK(table.commit_registration(tok, &handle) == CommitStatus::Committed);

    // 1. Inside callback: recursive dispatch rejected, reserve rejected, request_revoke
    //    defers on_revoke, close_resource & drain_domain return Reentrant without deadlock.
    struct ReentrantPayload {
        ResourceOwnershipTable& table;
        ResourceToken token;
        NativeMock& mock;
        bool ran = false;
    } payload{table, tok, mock};

    const bool dispatched = table.dispatch_callback(
        tok,
        [](void* res, void* data, std::uint64_t) {
            auto& p = *static_cast<ReentrantPayload*>(data);
            CHECK(res != nullptr);
            p.ran = true;
            // Recursive callback dispatch rejected.
            CHECK(!p.table.try_enter_callback(p.token));
            // Registering new resource from inside callback rejected.
            expect_error(Error::WrongState, [&] {
                p.table.reserve(make_borrowed_spec({40, 2}));
            });
            // Re-entrant request_revoke seals admission and defers on_revoke.
            CHECK(p.table.request_revoke(p.token) == RevokeStatus::Revoked);
            CHECK(p.mock.revoke_calls == 0 && p.mock.release_calls == 0);
            CHECK(!p.table.try_borrow(p.token));
            // Re-entrant blocking close/drain detects self-hold immediately.
            CHECK(p.table.close_resource(p.token, std::chrono::seconds(5)) ==
                  DrainStatus::Reentrant);
            CHECK(p.table.drain_resource(p.token, std::chrono::seconds(5)) ==
                  DrainStatus::Reentrant);
            CHECK(p.table.drain_domain(std::chrono::seconds(5)) == DrainStatus::Reentrant);
        },
        &payload, 0);
    CHECK(dispatched && payload.ran);
    CHECK(mock.revoke_calls == 0 && mock.release_calls == 0);
    CHECK(table.progress().phase == DomainPhase::Closing);
    // Now outside callback: drain_domain executes deferred on_revoke, then on_release.
    CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(mock.revoke_calls == 1 && mock.release_calls == 1);
    CHECK(mock.revoke_order < mock.release_order);

    // 2. Inside nested borrows: non-LIFO release + reentrant close detection.
    ResourceOwnershipTable table2(41, 4);
    NativeMock mock2{41};
    const auto tok2 = table2.reserve(make_owned_spec({41, 1}, mock2));
    CHECK(table2.commit_registration(tok2, &handle) == CommitStatus::Committed);
    {
        auto g1 = table2.borrow(tok2);
        auto g2 = table2.borrow(tok2);
        CHECK(table2.close_resource(tok2, std::chrono::seconds(5)) == DrainStatus::Reentrant);
        CHECK(table2.inspect(tok2)->state == ResourceState::Revoking);
        CHECK(!table2.try_borrow(tok2));
        g1.release();
        CHECK(table2.inspect(tok2)->in_flight_borrows == 1);
        g2.release();
    }
    CHECK(table2.drain_resource(tok2, std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(mock2.revoke_calls == 1 && mock2.release_calls == 1);

    // 3. Synchronous confirm_quiescent + reentrant drain check INSIDE on_revoke & on_release.
    ResourceOwnershipTable table3(42, 4);
    NativeMock mock3{42};
    mock3.reentrant_table = &table3;
    mock3.confirm_quiescent_in_revoke = true;
    mock3.probe_reentrant_in_revoke = true;
    mock3.probe_reentrant_in_release = true;
    const auto tok3 = table3.reserve(make_owned_spec(
        {42, 1}, mock3, QuiescenceMode::RequiresExternalConfirmation));
    mock3.reentrant_token = tok3;
    CHECK(table3.commit_registration(tok3, &handle) == CommitStatus::Committed);
    CHECK(table3.close_resource(tok3, std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(mock3.observed_quiescent_confirm);
    CHECK(mock3.observed_revoke_drain == DrainStatus::Reentrant);
    CHECK(mock3.observed_release_drain == DrainStatus::Reentrant);
    CHECK(mock3.revoke_calls == 1 && mock3.release_calls == 1);
    CHECK(mock3.revoke_order < mock3.release_order);
    CHECK(table3.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);

    // 4. Cross-token callback-bridge reentrancy: inside CallbackGuard(A), draining B,
    //    aborting reserved C, or committing reserved D during close must NEVER invoke
    //    on_revoke/on_release or block inside the callback bridge (BUG-RO1).
    ResourceOwnershipTable table4(43, 6);
    NativeMock mock_a{43}, mock_b{44}, mock_c{45}, mock_d{46};
    int ha = 1, hb = 2, hc = 3, hd = 4;
    const auto tok_a = table4.reserve(make_owned_spec({43, 1}, mock_a));
    CHECK(table4.commit_registration(tok_a, &ha) == CommitStatus::Committed);
    const auto tok_b = table4.reserve(make_owned_spec({43, 2}, mock_b));
    CHECK(table4.commit_registration(tok_b, &hb) == CommitStatus::Committed);
    CHECK(table4.request_revoke(tok_b) == RevokeStatus::Revoked);
    CHECK(mock_b.revoke_calls == 1 && mock_b.release_calls == 0);
    const auto tok_c = table4.reserve(make_owned_spec({43, 3}, mock_c));
    table4.attach_resource(tok_c, &hc);
    const auto tok_d = table4.reserve(make_owned_spec({43, 4}, mock_d));
    table4.attach_resource(tok_d, &hd);
    {
        auto cb_a = table4.try_enter_callback(tok_a);
        CHECK(static_cast<bool>(cb_a));
        // Draining already-revoked B from inside callback A must return Reentrant (no on_release).
        CHECK(table4.drain_resource(tok_b, std::chrono::seconds(5)) == DrainStatus::Reentrant);
        CHECK(mock_b.release_calls == 0);
        // Aborting attached C from inside callback A defers hooks and returns Reentrant.
        CHECK(table4.abort_registration(tok_c, std::chrono::seconds(5)) == DrainStatus::Reentrant);
        CHECK(mock_c.revoke_calls == 0 && mock_c.release_calls == 0);
        // Committing D while domain is closing inside callback A defers hooks (RevokedPendingDrain).
        table4.request_close_domain();
        CHECK(table4.commit_registration(tok_d) == CommitStatus::RevokedPendingDrain);
        CHECK(mock_d.revoke_calls == 0 && mock_d.release_calls == 0);
    }
    // Once outside callback A, domain drain runs all deferred hooks cleanly and releases once each.
    CHECK(table4.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(mock_a.revoke_calls == 1 && mock_a.release_calls == 1);
    CHECK(mock_b.revoke_calls == 1 && mock_b.release_calls == 1);
    CHECK(mock_c.revoke_calls == 1 && mock_c.release_calls == 1);
    CHECK(mock_d.revoke_calls == 1 && mock_d.release_calls == 1);

    // 5. Reentrant drain_owner accurately separates ReleaseUnknown vs pending counts.
    ResourceOwnershipTable table5(44, 4);
    NativeMock mock_unk{47}, mock_act{48};
    mock_unk.release_outcome.store(static_cast<int>(ReleaseOutcome::Unknown));
    int hu = 5, hv = 6;
    const ResourceOwner shared_owner{44, 1};
    const auto tok_unk = table5.reserve(make_owned_spec(shared_owner, mock_unk));
    CHECK(table5.commit_registration(tok_unk, &hu) == CommitStatus::Committed);
    CHECK(table5.close_resource(tok_unk) == DrainStatus::ReleaseUnknown);
    const auto tok_act = table5.reserve(make_owned_spec(shared_owner, mock_act));
    CHECK(table5.commit_registration(tok_act, &hv) == CommitStatus::Committed);
    {
        auto b = table5.borrow(tok_act);
        const auto res = table5.drain_owner(shared_owner, std::chrono::seconds(5));
        CHECK(res.status == DrainStatus::Reentrant);
        CHECK(res.matched == 2 && res.revoked == 1 && res.unknown == 1 && res.pending == 1);
    }
    CHECK(table5.confirm_release_completed(tok_unk));
    CHECK(table5.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(mock_unk.release_calls == 1 && mock_act.release_calls == 1);
}

void test_drain_timeout_and_cancel() {
    ResourceOwnershipTable table(50, 4);
    NativeMock mock{50};
    int handle = 505;
    const auto tok = table.reserve(make_owned_spec({50, 1}, mock));
    CHECK(table.commit_registration(tok, &handle) == CommitStatus::Committed);

    CallbackSync sync{};
    std::thread worker([&] {
        CHECK(table.dispatch_callback(tok, blocking_callback, &sync, 42));
    });
    sync.entered.wait();

    // Timeout while callback in flight leaves resource intact in Revoking.
    CHECK(table.close_resource(tok, std::chrono::milliseconds{5}) == DrainStatus::TimedOut);
    CHECK(mock.revoke_calls == 1 && mock.release_calls == 0);

    // Blocking drain woken deterministically by cancel_drain().
    Barrier drain_finished;
    DrainStatus drain_status = DrainStatus::Released;
    std::thread waiter([&] {
        drain_status = table.drain_resource(tok, std::chrono::seconds(15));
        drain_finished.signal();
    });
    table.cancel_drain();
    drain_finished.wait();
    waiter.join();
    CHECK(drain_status == DrainStatus::Canceled);
    CHECK(table.drain_canceled());
    CHECK(mock.release_calls == 0);

    // Release callback, but drain remains canceled until explicitly reset.
    sync.resume.signal();
    worker.join();
    CHECK(table.inspect(tok)->state == ResourceState::Drained);
    CHECK(table.drain_resource(tok, std::chrono::milliseconds{1000}) == DrainStatus::Canceled);
    CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Canceled);
    CHECK(mock.release_calls == 0);

    // Reset cancel -> drain completes cleanly and releases exactly once.
    table.reset_drain_cancel();
    CHECK(!table.drain_canceled());
    CHECK(table.drain_resource(tok, std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(mock.release_calls == 1);
    CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(table.progress().is_drained());
}

void test_unknown_and_failed_release_outcome() {
    for (const auto outcome : {ReleaseOutcome::Unknown, ReleaseOutcome::Failed}) {
        ResourceOwnershipTable table(60, 2);
        NativeMock mock{60};
        mock.release_outcome.store(static_cast<int>(outcome));
        Barrier entered;
        Barrier resume;
        mock.on_release_entered = &entered;
        mock.on_release_resume = &resume;
        int handle = 606;

        const auto tok = table.reserve(make_owned_spec({60, 1}, mock));
        CHECK(table.commit_registration(tok, &handle) == CommitStatus::Committed);

        DrainStatus s1 = DrainStatus::Released;
        DrainStatus s2 = DrainStatus::Released;
        std::thread t1([&] { s1 = table.close_resource(tok, std::chrono::seconds(15)); });
        entered.wait();
        // While on_release is actively executing, confirm_release_completed must reject.
        CHECK(!table.confirm_release_completed(tok));
        std::thread t2([&] { s2 = table.drain_resource(tok, std::chrono::seconds(15)); });
        resume.signal();
        t1.join();
        t2.join();

        CHECK(s1 == DrainStatus::ReleaseUnknown && s2 == DrainStatus::ReleaseUnknown);
        CHECK(mock.release_calls == 1);

        const auto snap = table.inspect(tok);
        CHECK(snap && snap->state == ResourceState::Releasing && snap->release_claimed &&
              snap->release_outcome == outcome);
        CHECK(table.progress().release_unknown == 1);

        // Retrying close or drain_domain must NEVER blindly double-release or claim Closed.
        CHECK(table.close_resource(tok, std::chrono::milliseconds{100}) ==
              DrainStatus::ReleaseUnknown);
        CHECK(table.drain_domain(std::chrono::milliseconds{100}) == DrainStatus::ReleaseUnknown);
        CHECK(mock.release_calls == 1);
        CHECK(table.progress().phase == DomainPhase::Closing && !table.progress().is_drained());

        // Wrong domain / stale token cannot confirm reconciliation.
        CHECK(!table.confirm_release_completed({999, tok.generation, tok.slot}));
        CHECK(!table.confirm_release_completed({60, tok.generation + 1, tok.slot}));

        // Reconcile unknown release -> retires cleanly -> domain can now close.
        CHECK(table.confirm_release_completed(tok));
        CHECK(!table.confirm_release_completed(tok));
        CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
        CHECK(table.progress().is_drained());
        CHECK(mock.release_calls == 1);
    }
}

void test_registration_close_race() {
    // Case A: LocalOnly commit races with domain close -> RevokedAndReleased.
    {
        ResourceOwnershipTable table(70, 2);
        NativeMock mock{70};
        int handle = 707;
        const auto tok = table.reserve(make_owned_spec({70, 1}, mock));
        table.request_close_domain();
        expect_error(Error::WrongState, [&] { table.reserve(make_owned_spec({70, 2}, mock)); });
        // Initializer thread itself calling drain_domain before commit/abort sees Reentrant.
        CHECK(table.drain_domain(std::chrono::milliseconds{0}) == DrainStatus::Reentrant);
        // External thread calling drain_domain(0ms) while Reserved is in flight sees TimedOut.
        DrainStatus non_blocking_status = DrainStatus::Released;
        std::thread probe([&] {
            non_blocking_status = table.drain_domain(std::chrono::milliseconds{0});
        });
        probe.join();
        CHECK(non_blocking_status == DrainStatus::TimedOut);
        CHECK(table.progress().reserved == 1 && !table.progress().is_drained());

        DrainStatus close_status = DrainStatus::TimedOut;
        Barrier closer_done;
        std::thread closer([&] {
            close_status = table.drain_domain(std::chrono::seconds(15));
            closer_done.signal();
        });
        CHECK(table.commit_registration(tok, &handle) == CommitStatus::RevokedAndReleased);
        closer_done.wait();
        closer.join();
        CHECK(close_status == DrainStatus::Released);
        CHECK(mock.revoke_calls == 1 && mock.release_calls == 1);
        CHECK(mock.last_revoke_reason == static_cast<int>(ReleaseReason::DomainClose));
        CHECK(mock.last_release_reason == static_cast<int>(ReleaseReason::DomainClose));
        CHECK(table.progress().is_drained());
    }

    // Case B: External quiescence commit races with domain fault -> RevokedPendingDrain.
    {
        ResourceOwnershipTable table(71, 2);
        NativeMock mock{71};
        int handle = 717;
        const auto tok = table.reserve(make_owned_spec(
            {71, 1}, mock, QuiescenceMode::RequiresExternalConfirmation));
        table.fault_domain();
        CHECK(table.commit_registration(tok, &handle) == CommitStatus::RevokedPendingDrain);
        CHECK(mock.revoke_calls == 1 && mock.release_calls == 0);
        CHECK(mock.last_revoke_reason == static_cast<int>(ReleaseReason::DomainFault));
        CHECK(table.drain_domain(std::chrono::milliseconds{0}) == DrainStatus::TimedOut);
        CHECK(table.confirm_quiescent(tok));
        CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
        CHECK(mock.release_calls == 1);
        CHECK(mock.last_release_reason == static_cast<int>(ReleaseReason::DomainFault));
        CHECK(table.progress().is_drained() && table.progress().faulted);
    }

    // Case C: Individual request_revoke on Reserved slot causes commit to revoke immediately.
    {
        ResourceOwnershipTable table(72, 2);
        NativeMock mock{72};
        int handle = 727;
        const auto tok = table.reserve(make_owned_spec({72, 1}, mock));
        CHECK(table.request_revoke(tok, ReleaseReason::ExplicitClose) == RevokeStatus::Revoked);
        CHECK(table.request_revoke(tok, ReleaseReason::DomainClose) ==
              RevokeStatus::AlreadyRevoking);
        CHECK(table.commit_registration(tok, &handle) == CommitStatus::RevokedAndReleased);
        CHECK(mock.revoke_calls == 1 && mock.release_calls == 1);
        CHECK(mock.last_release_reason == static_cast<int>(ReleaseReason::ExplicitClose));
        CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
    }
}

void test_finalizer_opt_in_seam() {
    // Default table strictly forbids finalizer cleanup (ADR-0032 Proposed).
    {
        ResourceOwnershipTable default_table(80, 4);
        expect_error(Error::Unsupported, [&] {
            default_table.drain_owner_for_finalizer({80, 1, {100, 1}},
                                                    std::chrono::milliseconds{0});
        });
    }

    // Opt-in table allows explicit finalizer cleanup ONLY on opted-in resources
    // matching exact (domain_id, owner_id, owner_generation), and never during close/fault.
    ResourceOwnershipTable table(OwnershipConfig{81, 8, true});
    CHECK(table.finalizer_cleanup_enabled());

    expect_error(Error::StaleHandle, [&] {
        table.drain_owner_for_finalizer({999, 1, {100, 1}}, std::chrono::milliseconds{0});
    });
    expect_error(Error::BadArgument, [&] {
        table.drain_owner_for_finalizer({81, 0, {100, 1}}, std::chrono::milliseconds{0});
    });
    expect_error(Error::BadArgument, [&] {
        table.drain_owner_for_finalizer({81, 1, {0, 1}}, std::chrono::milliseconds{0});
    });

    NativeMock mock_local{81};
    NativeMock mock_ext{82};
    NativeMock mock_explicit{83};
    NativeMock mock_gen2{84};
    int h1 = 1, h2 = 2, h3 = 3, h4 = 4;

    const ResourceOwner owner_gen1{100, 1};
    const ResourceOwner owner_gen2{100, 2};

    const auto r_local = table.reserve(make_owned_spec(
        owner_gen1, mock_local, QuiescenceMode::LocalOnly, true, true));
    const auto r_ext = table.reserve(make_owned_spec(
        owner_gen1, mock_ext, QuiescenceMode::RequiresExternalConfirmation, true, true));
    const auto r_explicit = table.reserve(make_owned_spec(
        owner_gen1, mock_explicit, QuiescenceMode::LocalOnly, true, false));
    const auto r_gen2 = table.reserve(make_owned_spec(
        owner_gen2, mock_gen2, QuiescenceMode::LocalOnly, true, true));

    CHECK(table.commit_registration(r_local, &h1) == CommitStatus::Committed);
    CHECK(table.commit_registration(r_ext, &h2) == CommitStatus::Committed);
    CHECK(table.commit_registration(r_explicit, &h3) == CommitStatus::Committed);
    CHECK(table.commit_registration(r_gen2, &h4) == CommitStatus::Committed);

    // First finalizer pass: releases r_local, revokes r_ext (pending quiescence),
    // leaves r_explicit (not opted in) and r_gen2 (different owner_generation) untouched!
    const FinalizerCleanupTicket ticket{81, 777, owner_gen1};
    const auto first = table.drain_owner_for_finalizer(ticket, std::chrono::milliseconds{0});
    CHECK(first.status == DrainStatus::TimedOut);
    CHECK(first.matched == 2 && first.revoked == 2 && first.released == 1 && first.pending == 1);
    CHECK(mock_local.revoke_calls == 1 && mock_local.release_calls == 1);
    CHECK(mock_local.last_release_reason == static_cast<int>(ReleaseReason::OwnerFinalized));
    CHECK(mock_ext.revoke_calls == 1 && mock_ext.release_calls == 0);
    CHECK(mock_ext.last_revoke_reason == static_cast<int>(ReleaseReason::OwnerFinalized));
    CHECK(table.inspect(r_explicit)->state == ResourceState::Active);
    CHECK(table.inspect(r_gen2)->state == ResourceState::Active);

    // Confirm external quiescence on r_ext and finish draining owner_gen1's opted-in set.
    CHECK(table.confirm_quiescent(r_ext));
    const auto second = table.drain_owner_for_finalizer(ticket, std::chrono::milliseconds{1000});
    CHECK(second.status == DrainStatus::Released);
    CHECK(second.matched == 1 && second.released == 1 && second.pending == 0);
    CHECK(mock_ext.release_calls == 1);
    CHECK(mock_ext.last_release_reason == static_cast<int>(ReleaseReason::OwnerFinalized));

    // Replaying ticket does nothing and never double-releases.
    const auto replay = table.drain_owner_for_finalizer(ticket, std::chrono::milliseconds{1000});
    CHECK(replay.status == DrainStatus::Released && replay.matched == 0 && replay.released == 0);

    // Explicit drain_owner (e.g. Dispose(true)) revokes non-finalizer resource on owner_gen1,
    // and detects re-entrancy if caller holds a borrow.
    {
        auto b = table.borrow(r_explicit);
        const auto reent = table.drain_owner(owner_gen1, std::chrono::milliseconds{1000});
        CHECK(reent.status == DrainStatus::Reentrant && reent.matched == 1);
    }
    const auto explicit_done = table.drain_owner(owner_gen1, std::chrono::milliseconds{1000});
    CHECK(explicit_done.status == DrainStatus::Released && explicit_done.released == 1);
    CHECK(mock_explicit.release_calls == 1);
    CHECK(mock_explicit.last_release_reason == static_cast<int>(ReleaseReason::ExplicitClose));

    // Domain close forbids finalizer cleanup seam (ADR-0032 §5).
    table.request_close_domain();
    expect_error(Error::WrongState, [&] {
        table.drain_owner_for_finalizer({81, 778, owner_gen2}, std::chrono::milliseconds{1000});
    });

    // Domain teardown cleans up remaining resource with DomainClose, not OwnerFinalized.
    CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
    CHECK(mock_gen2.release_calls == 1);
    CHECK(mock_gen2.last_release_reason == static_cast<int>(ReleaseReason::DomainClose));
    CHECK(table.progress().is_drained());
}

void test_domain_fault_idempotent_close_and_destructor() {
    // Idempotent close & fault monotonicity.
    {
        ResourceOwnershipTable table(90, 4);
        NativeMock mock{90};
        int handle = 909;
        const auto tok = table.reserve(make_owned_spec({90, 1}, mock));
        CHECK(table.commit_registration(tok, &handle) == CommitStatus::Committed);

        auto guard = table.borrow(tok);
        table.fault_domain();
        CHECK(table.progress().faulted && table.progress().phase == DomainPhase::Closing);
        CHECK(!table.try_borrow(tok));
        guard.release();

        CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
        CHECK(table.progress().is_drained() && table.progress().faulted);
        CHECK(mock.release_calls == 1);
        CHECK(mock.last_release_reason == static_cast<int>(ReleaseReason::DomainFault));

        // Repeated close/drain after Closed are idempotent no-ops.
        table.request_close_domain();
        table.fault_domain();
        CHECK(table.drain_domain(std::chrono::milliseconds{1000}) == DrainStatus::Released);
        CHECK(mock.release_calls == 1);
    }

    // Destructor safely cleans up idle LocalOnly owned resources without leaks.
    NativeMock dtor_mock{91};
    int dtor_handle = 919;
    {
        ResourceOwnershipTable table(91, 2);
        const auto tok = table.reserve(make_owned_spec({91, 1}, dtor_mock));
        CHECK(table.commit_registration(tok, &dtor_handle) == CommitStatus::Committed);
    }
    CHECK(dtor_mock.revoke_calls == 1 && dtor_mock.release_calls == 1);
    CHECK(dtor_mock.last_release_reason == static_cast<int>(ReleaseReason::DomainClose));
}

}  // namespace

int main() {
    test_validation_and_capacity();
    test_early_init_failure_rollback();
    test_revoke_close_stale_and_wrong_domain();
    test_concurrent_borrow_and_callback_drain(false);
    test_concurrent_borrow_and_callback_drain(true);
    test_reentrancy_and_deferred_hooks();
    test_drain_timeout_and_cancel();
    test_unknown_and_failed_release_outcome();
    test_registration_close_race();
    test_finalizer_opt_in_seam();
    test_domain_fault_idempotent_close_and_destructor();
    std::puts("Resource ownership OK: registration, rollback, revoke, drain, cancel, unknown-release, finalizer-opt-in");
    return 0;
}
