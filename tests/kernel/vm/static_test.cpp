#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <initializer_list>
#include <thread>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::vm::InitCall;
using novaclr::vm::StaticState;
using novaclr::vm::StaticTrigger;

constexpr auto field = StaticTrigger::Field;
constexpr auto method = StaticTrigger::Method;

void check(bool condition, int line) {
    if (!condition) {
        throw line;
    }
}

#define CHECK(expression) check((expression), __LINE__)

template<class Operation>
Failure expect_error(Error code, Operation operation) {
    try {
        operation();
    } catch (const Failure& failure) {
        if (failure.code != code) {
            throw;
        }
        return failure;
    }
    throw Failure{Error::InternalError, "Expected rejection"};
}

void check_origin(Failure failure, Failure original) {
    CHECK(failure.code == original.code);
    CHECK(failure.reason == original.reason);
    CHECK(failure.file_offset == original.file_offset);
    CHECK(failure.il_offset == original.il_offset);
    CHECK(failure.token == original.token);
    CHECK(failure.steps == original.steps);
    CHECK(failure.image_index == original.image_index);
}

void test_scope_and_closed_type_isolation() {
    StaticState first;
    StaticState second;
    for (auto* state : {&first, &second}) {
        state->prepare_type(7, 0, 0, true);
        state->prepare_field(3, 7);
        expect_error(Error::WrongState, [&] { state->store(7, 3, 42); });
        CHECK(state->begin(7, field).method == 0);
        CHECK(state->load(7, 3) == 0);
    }
    first.store(7, 3, UINT32_MAX);
    first.prepare_type(8, 0, 0, true);
    first.prepare_field(4, 8);
    CHECK(first.begin(8, field).method == 0);
    first.store(8, 4, 17);
    expect_error(Error::WrongState, [&] { first.store(8, 3, 0); });
    expect_error(Error::InternalError, [&] { first.prepare_field(3, 8); });
    first.prepare_type(7, 0, 0, true);
    first.prepare_field(3, 7);
    CHECK(first.load(7, 3) == UINT32_MAX);
    CHECK(first.load(8, 4) == 17);
    CHECK(second.load(7, 3) == 0);
}

void test_initializer_reentry_and_module_recheck() {
    StaticState state;
    state.prepare_type(1, 0, 11, false);
    state.prepare_type(2, 1, 12, false);
    state.prepare_field(1, 2);
    state.prepare_type(2, 1, 12, false);
    const InitCall module = state.begin(2, method);
    CHECK(module.owner == 1 && module.method == 11);
    const InitCall nested = state.begin(2, field);
    CHECK(nested.owner == 2 && nested.method == 12);
    expect_error(Error::WrongState, [&] { state.complete(module.owner); });
    CHECK(state.begin(2, method).method == 0);
    CHECK(state.load(2, 1) == 0);
    state.store(2, 1, 90);
    // Grow both tables with active frames. Only stable IDs may cross a call.
    state.prepare_type(50, 0, 0, true);
    state.prepare_field(80, 50);
    CHECK(state.begin(2, field).method == 0);
    CHECK(state.load(2, 1) == 90);
    state.complete(nested.owner);
    state.complete(module.owner);
    expect_error(Error::WrongState, [&] { state.complete(module.owner); });
    state.prepare_type(2, 1, 12, false);
    CHECK(state.begin(2, method).method == 0);
    CHECK(state.load(2, 1) == 90);
}

void test_module_and_type_run_in_order() {
    StaticState state;
    state.prepare_type(2, 0, 7, false);
    state.prepare_type(5, 2, 12, false);
    state.prepare_field(20, 5);
    const InitCall first = state.begin(5, field);
    CHECK(first.owner == 2 && first.method == 7);
    state.complete(first.owner);
    expect_error(Error::WrongState, [&] { state.load(5, 20); });
    const InitCall next = state.begin(5, field);
    CHECK(next.owner == 5 && next.method == 12);
    state.complete(next.owner);
    CHECK(state.begin(5, field).method == 0);
    CHECK(state.load(5, 20) == 0);
}

void test_reference_slots_reject_scalar_access() {
    StaticState state;
    state.prepare_type(1, 0, 0, false);
    state.prepare_field(1, 1);
    state.prepare_reference(2, 1);
    CHECK(state.begin(1, field).method == 0);
    state.store(1, 1, UINT32_MAX);
    expect_error(Error::InternalError, [&] { state.load_reference(1, 1); });
    expect_error(Error::InternalError, [&] { state.store(1, 2, 42); });
    expect_error(Error::InternalError, [&] { state.store_bits(1, 2, UINT64_MAX); });
    expect_error(Error::InternalError, [&] { (void)state.load_bits(1, 2); });
    expect_error(Error::InternalError, [&] { state.store_reference(1, 2, {0, 1}); });
    expect_error(Error::InternalError, [&] { state.prepare_reference(1, 1); });
    expect_error(Error::InternalError, [&] { state.prepare_field(2, 1); });
    CHECK(state.load(1, 1) == UINT32_MAX);
    CHECK(state.load_reference(1, 2) == novaclr::gc::ObjectRef{});
    state.prepare_reference(3, 1, true);
    state.prepare_reference(3, 1, true);
    expect_error(Error::Unsupported, [&] { state.prepare_reference(3, 1); });
    expect_error(Error::Unsupported, [&] { state.store_reference(1, 3, {}); });
    expect_error(Error::Unsupported, [&] { state.store_reference(1, 3, {42, 1}); });
    CHECK(state.load_reference(1, 3) == novaclr::gc::ObjectRef{});
    expect_error(Error::Unsupported, [&] { state.prepare_reference(2, 1, true); });
    state.store_reference(1, 2, {42, 1});
    expect_error(Error::Unsupported, [&] { state.prepare_reference(2, 1, true); });
    CHECK(state.load_reference(1, 2).address == 42);
    state.store_reference(1, 2, {});
    state.visit_roots([](std::uintptr_t, std::uint64_t) { CHECK(false); });
}

void test_failed_module_masks_completed_type() {
    StaticState state;
    state.prepare_type(1, 0, 11, false);
    state.prepare_type(2, 1, 12, true);
    state.prepare_field(5, 2);
    state.prepare_field(6, 2, true);
    state.prepare_reference(7, 2, false, true);
    state.prepare_type(3, 1, 0, false);
    const InitCall module = state.begin(2, method);
    CHECK(module.owner == 1 && module.method == 11);
    const InitCall type = state.begin(2, field);
    CHECK(type.owner == 2 && type.method == 12);
    state.store(2, 5, 99);
    state.store_bits(2, 6, UINT64_C(0xfff8000000000042));
    state.store_reference(2, 7, {10, 33});
    CHECK(state.load_bits(2, 6) == UINT64_C(0xfff8000000000042));
    state.complete(type.owner);
    const Failure original{Error::ManagedException, "Module initializer failure", 500, 4, 0x06000003, 26, 2};
    state.fail(module.owner, original, {11, 45});
    CHECK(state.failure_root(2).address == 11 && state.failure_root(3).generation == 45);
    check_origin(expect_error(original.code, [&] { (void)state.begin(2, method); }), original);
    check_origin(expect_error(original.code, [&] { (void)state.begin(3, field); }), original);
    check_origin(expect_error(original.code, [&] { state.load(2, 5); }), original);
    check_origin(expect_error(original.code, [&] { state.store_bits(2, 6, 0); }), original);
    check_origin(expect_error(original.code, [&] { state.store_reference(2, 7, {}); }), original);
    unsigned saved = 0, wrapper = 0;
    state.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
        if (address == 10 && generation == 33) {
            ++saved;
        } else {
            CHECK(address == 11 && generation == 45);
            ++wrapper;
        }
    });
    CHECK(saved == 1 && wrapper == 1);
}

void test_before_field_init_and_sticky_failure() {
    StaticState state;
    state.prepare_type(2, 0, 7, true);
    state.prepare_type(3, 0, 8, false);
    state.prepare_field(9, 2);
    CHECK(state.begin(2, method).method == 0);
    expect_error(Error::WrongState, [&] { state.load(2, 9); });
    const InitCall call = state.begin(2, field);
    CHECK(call.owner == 2 && call.method == 7);
    state.store(2, 9, 1);
    const Failure original{Error::ManagedException, "Type initializer failure", 701, 13, 0x06000001, 31};
    state.fail(call.owner, original);
    state.prepare_type(2, 0, 7, true);
    state.prepare_field(9, 2);
    CHECK(state.begin(2, method).method == 0);
    check_origin(expect_error(original.code, [&] { (void)state.begin(2, field); }), original);
    check_origin(expect_error(original.code, [&] { state.store(2, 9, 2); }), original);
    CHECK(state.begin(3, method).method == 8);
    state.fail(3, original);
    check_origin(expect_error(original.code, [&] { (void)state.begin(3, method); }), original);
}

void test_limits_and_abort() {
    StaticState state(4);
    state.prepare_type(4, 0, 4, false);
    state.prepare_field(4, 4);
    const auto bytes = state.retained_bytes();
    CHECK(bytes > 0);
    expect_error(Error::LimitExceeded, [&] { state.prepare_type(UINT32_MAX, 0, 0, false); });
    expect_error(Error::LimitExceeded, [&] { state.prepare_type(3, 0, 5, false); });
    expect_error(Error::LimitExceeded, [&] { state.prepare_field(UINT32_MAX, 4); });
    expect_error(Error::BadArgument, [&] { state.prepare_field(0, 4); });
    expect_error(Error::BadArgument, [&] { state.prepare_type(0, 0, 0, false); });
    expect_error(Error::WrongState, [&] { (void)state.begin(3, field); });
    expect_error(Error::InternalError, [&] { state.prepare_type(4, 0, 3, false); });
    expect_error(Error::InternalError, [&] { state.prepare_type(4, 4, 0, false); });
    CHECK(state.retained_bytes() == bytes);
    state.prepare_type(1, 0, 0, false);
    CHECK(state.begin(1, method).method == 0);
    CHECK(state.begin(4, method).method == 4);
    state.store(4, 4, 99);
    const Failure original{Error::LimitExceeded, "Execution budget exhausted", 302, 17, 0x06000002, 5};
    state.fail(4, original);
    state.abort({Error::InternalError, "Secondary failure"});
    check_origin(expect_error(original.code, [&] { (void)state.begin(1, method); }), original);
    check_origin(expect_error(original.code, [&] { state.load(4, 4); }), original);
    check_origin(expect_error(original.code, [&] { state.prepare_type(2, 0, 0, false); }), original);
}

void test_owner_handoff_and_precise_initializer_checks() {
    StaticState state;
    const auto parent_id = StaticState::current_owner_identity();
    CHECK(parent_id != 0 && !state.has_active_initializer());
    CHECK(!state.failed_precise_initializer(0, 0, false));
    CHECK(!state.failed_precise_initializer(9, 12, false));

    state.prepare_type(1, 0, 10, false);  // module
    state.prepare_type(2, 1, 20, false);  // precise class
    state.prepare_type(3, 0, 30, true);   // BeforeFieldInit class
    state.prepare_field(1, 2, false);
    state.prepare_field(2, 2, true);
    state.prepare_reference(3, 2, false, true);

    CHECK(!state.failed_precise_initializer(2, 20, false));
    CHECK(!state.failed_precise_initializer(3, 30, true));
    expect_error(Error::InternalError, [&] { (void)state.failed_precise_initializer(2, 21, false); });
    expect_error(Error::InternalError, [&] { (void)state.failed_precise_initializer(2, 20, true); });
    expect_error(Error::InternalError, [&] { (void)state.failed_precise_initializer(3, 30, false); });

    const auto mod = state.begin(2, method);
    CHECK(mod.owner == 1 && mod.method == 10 && state.has_active_initializer());
    state.complete(mod.owner);
    CHECK(!state.has_active_initializer());

    const auto cls = state.begin(2, field);
    CHECK(cls.owner == 2 && cls.method == 20 && state.has_active_initializer());
    expect_error(Error::Unsupported, [&] { (void)state.failed_precise_initializer(2, 20, false); });
    state.store_bits(2, 1, 0x1111);
    state.store_bits(2, 2, 0x2222);
    state.store_reference(2, 3, {100, 1});
    state.complete(cls.owner);
    CHECK(!state.has_active_initializer() && !state.failed_precise_initializer(2, 20, false));

    // Resume without suspend or with wrong identity must fail.
    expect_error(Error::WrongState, [&] { state.resume_owner(parent_id, false); });
    expect_error(Error::WrongState, [&] { state.resume_owner(0, false); });

    // Suspend on parent and hand off to worker with swapped thread statics.
    state.suspend_owner();
    expect_error(Error::WrongState, [&] { state.suspend_owner(); });
    expect_error(Error::WrongState, [&] { (void)state.load_bits(2, 1); });

    std::exception_ptr worker_error;
    std::thread worker([&] {
        try {
            const auto worker_id = StaticState::current_owner_identity();
            CHECK(worker_id != 0 && worker_id != parent_id);
            expect_error(Error::WrongState, [&] { state.resume_owner(parent_id, true); });
            expect_error(Error::WrongState, [&] { state.resume_owner(0, true); });
            state.resume_owner(worker_id, true);
            expect_error(Error::WrongState, [&] { state.resume_owner(worker_id, false); });
            // Domain static is shared; thread statics are isolated and zeroed for worker.
            CHECK(state.load_bits(2, 1) == 0x1111);
            CHECK(state.load_bits(2, 2) == 0);
            CHECK(state.load_reference(2, 3) == novaclr::gc::ObjectRef{});
            // Prepare a new thread-static field while paired; both vectors stay aligned.
            state.prepare_reference(4, 2, false, true);
            state.store_bits(2, 2, 0x3333);
            state.store_reference(2, 3, {200, 2});
            state.store_reference(2, 4, {300, 3});
            // Root enumeration covers BOTH worker's active and parent's parked thread statics.
            unsigned seen_parent = 0, seen_worker = 0, seen_new = 0;
            state.visit_roots([&](std::uintptr_t addr, std::uint64_t gen) {
                if (addr == 100 && gen == 1) ++seen_parent;
                else if (addr == 200 && gen == 2) ++seen_worker;
                else if (addr == 300 && gen == 3) ++seen_new;
                else CHECK(false);
            });
            CHECK(seen_parent == 1 && seen_worker == 1 && seen_new == 1);
            // Trigger precise initializer failure and BFI failure from worker.
            state.prepare_type(4, 0, 40, false);
            const auto failing = state.begin(4, field);
            CHECK(failing.owner == 4 && failing.method == 40);
            state.fail(4, {Error::ManagedException, "precise boom"}, {400, 4});
            CHECK(state.failed_precise_initializer(4, 40, false));
            const auto bfi = state.begin(3, field);
            CHECK(bfi.owner == 3 && bfi.method == 30);
            state.fail(3, {Error::ManagedException, "bfi boom"}, {500, 5});
            CHECK(!state.failed_precise_initializer(3, 30, true));
            state.suspend_owner();
        } catch (...) {
            worker_error = std::current_exception();
        }
    });
    worker.join();
    if (worker_error) std::rethrow_exception(worker_error);

    state.resume_owner(parent_id, true);
    CHECK(state.load_bits(2, 1) == 0x1111);
    CHECK(state.load_bits(2, 2) == 0x2222);
    CHECK(state.load_reference(2, 3) == (novaclr::gc::ObjectRef{100, 1}));
    CHECK(state.load_reference(2, 4) == novaclr::gc::ObjectRef{});
    CHECK(state.failed_precise_initializer(4, 40, false));
    CHECK(!state.failed_precise_initializer(3, 30, true));

    // Module failure also makes a dependent precise type report failed_precise_initializer.
    state.prepare_type(5, 0, 50, false);
    state.prepare_type(6, 5, 60, false);
    const auto bad_mod = state.begin(6, field);
    CHECK(bad_mod.owner == 5 && bad_mod.method == 50);
    state.fail(5, {Error::ManagedException, "module boom"}, {600, 6});
    CHECK(state.failed_precise_initializer(6, 60, false));

    // Suspend/resume remains permitted when aborted so parent can unwind.
    state.suspend_owner();
    std::thread aborter([&] {
        try {
            const auto id = StaticState::current_owner_identity();
            state.resume_owner(id, true);
            state.abort({Error::LimitExceeded, "worker budget"});
            state.suspend_owner();
        } catch (...) {
            worker_error = std::current_exception();
        }
    });
    aborter.join();
    if (worker_error) std::rethrow_exception(worker_error);
    state.resume_owner(parent_id, true);
    expect_error(Error::LimitExceeded, [&] { (void)state.load_bits(2, 1); });
}

}  // namespace

int main() {
    try {
        test_scope_and_closed_type_isolation();
        test_initializer_reentry_and_module_recheck();
        test_module_and_type_run_in_order();
        test_reference_slots_reject_scalar_access();
        test_failed_module_masks_completed_type();
        test_before_field_init_and_sticky_failure();
        test_limits_and_abort();
        test_owner_handoff_and_precise_initializer_checks();
    } catch (int line) {
        std::fprintf(stderr, "Static state assertion failed at line %d\n", line);
        return 1;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unexpected static state failure: %s\n", failure.reason);
        return 2;
    }
    std::puts("R2 scalar static state OK");
    return 0;
}
