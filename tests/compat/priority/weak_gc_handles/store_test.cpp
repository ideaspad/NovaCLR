#include "vm/typed/managed_roots.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace novaclr::vm::typed;

void check(bool success, int line) {
    if (!success) {
        std::fprintf(stderr, "weak cookie check failed at line %d\n", line);
        std::exit(EXIT_FAILURE);
    }
}

template<class Action>
void reject(int status, Action action, int line) {
    try {
        action();
    } catch (const StorageError& error) {
        check(error.status == status && error.reason, line);
        return;
    }
    check(false, line);
}

void rollback_and_teardown() {
    Plan plan;
    Storage storage(plan);
    const auto object = storage.box(-91);
    const auto array = storage.array(1);
    constexpr uint32_t cookie = 7;
    {
        ManagedRoots roots(storage);
        reject(5, [&] { roots.create_weak_cookie(cookie, {Kind::String, object}, false); }, __LINE__);
        check(!roots.has_weak_cookie(cookie), __LINE__);
        roots.create_weak_cookie(cookie, {Kind::Object, object}, true);
        reject(3, [&] { roots.create_weak_cookie(cookie, {Kind::Array, array}, false); }, __LINE__);
        reject(5, [&] { roots.set_weak_cookie(cookie, {Kind::String, array}); }, __LINE__);
        roots.before_collect();
        storage.collect({object});
        roots.after_collect();
        const auto value = roots.weak_cookie_target(cookie);
        check(value.kind == Kind::Object && value.bits == object && storage.unbox(object) == -91, __LINE__);
        check(!storage.alive(array), __LINE__);
        reject(3, [&] { roots.set_weak_cookie(cookie, {Kind::Array, array}); }, __LINE__);
        check(roots.weak_cookie_target(cookie).bits == object, __LINE__);
        // Leave the cookie allocated: invocation teardown must release it.
    }
    const auto cleared = storage.memory_stats().weak_cleared;
    storage.collect({});
    check(!storage.alive(object) && storage.memory_stats().weak_cleared == cleared, __LINE__);
}

void budget_and_recovery() {
    Plan plan;
    Storage storage(plan);
    ManagedRoots roots(storage);
    const auto box = storage.box(31);
    constexpr uint32_t limit = 65536;
    for (uint32_t i = 1; i <= limit; ++i)
        roots.create_weak_cookie(i, {Kind::Object, box}, i % 2 != 0);
    reject(7, [&] { roots.create_weak_cookie(limit + 1, {Kind::Null, 0}, false); }, __LINE__);
    check(!roots.has_weak_cookie(limit + 1), __LINE__);
    roots.free_weak_cookie(1);
    roots.create_weak_cookie(limit + 1, {Kind::Null, 0}, false);
    roots.before_collect();
    storage.collect({});
    roots.after_collect();
    check(!storage.alive(box) && storage.memory_stats().weak_cleared == limit - 1, __LINE__);
    for (uint32_t i = 2; i <= limit + 1; ++i) {
        const auto empty = roots.weak_cookie_target(i);
        check(empty.kind == Kind::Null && !empty.bits, __LINE__);
        roots.free_weak_cookie(i);
        check(!roots.has_weak_cookie(i), __LINE__);
    }
    for (uint32_t i = limit + 2; i <= 2 * limit + 2; ++i) {
        roots.create_weak_cookie(i, {Kind::Null, 0}, false);
        roots.free_weak_cookie(i);
    }
}

}  // namespace

int main() {
    rollback_and_teardown();
    budget_and_recovery();
    std::puts("Weak GC handle rollback, teardown and budget recovery passed");
}
