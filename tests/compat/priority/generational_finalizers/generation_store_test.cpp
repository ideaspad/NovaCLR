#include "vm/typed/managed_roots.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <utility>
#include <vector>

namespace {
using namespace novaclr::vm::typed;
using novaclr::gc::Ref;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "generation store check failed at line %d\n", line);
        std::exit(EXIT_FAILURE);
    }
}

template<class Action>
void rejected(Action action, int status, int line) {
    try {
        action();
    } catch (const StorageError& error) {
        check(error.status == status, line);
        return;
    }
    check(false, line);
}

void collect(Storage& storage, ManagedRoots& roots, int generation) {
    std::vector<Ref> snapshot;
    roots.before_collect(&snapshot);
    storage.collect(std::move(snapshot), generation);
    roots.after_collect();
}

void age_before_publication(int age) {
    constexpr uint32_t type = 0x02000002u;
    constexpr uint32_t field = 0x04000001u;
    constexpr uint32_t method = 0x06000001u;
    Plan plan;
    plan.classes[type].instance_supported = true;
    plan.fields[field] = {root_bind::untyped, type};
    Storage storage(plan);
    ManagedRoots roots(storage);
    const auto initial = storage.memory_stats().allocated_bytes;
    const auto descriptor = roots.create_weak({Kind::Null, 0}, true);
    check(storage.memory_stats().allocated_bytes == initial, __LINE__);
    for (int generation = 0; generation < age; ++generation) {
        roots.retain(Kind::WeakTarget, descriptor);
        collect(storage, roots, generation);
        check(roots.wrapper_generation(descriptor) == generation + 1, __LINE__);
    }
    check(storage.memory_stats().allocated_bytes == initial + (age ? sizeof(uint32_t) : 0u), __LINE__);
    const auto owner = storage.object(type);
    storage.register_inherited_finalizer(owner, method);
    roots.retarget(descriptor, {Kind::Object, owner});
    const auto bytes = storage.memory_stats().allocated_bytes;
    roots.write_field(storage, owner, field, descriptor);
    check(storage.memory_stats().allocated_bytes == bytes + (age ? 0u : sizeof(uint32_t)), __LINE__);
    check(roots.wrapper_generation(descriptor) == age, __LINE__);
    check(roots.target(descriptor).bits == owner, __LINE__);
    roots.end_invocation(std::map<uint32_t, Number>{});

    // From here only the owner's field can reach the wrapper. The wrapper
    // never retains the owner strongly, even if its own generation is older.
    collect(storage, roots, 0);
    {
        auto first = storage.next_finalizer();
        check(first.object() == owner && first.method() == method && storage.generation(owner) == 1, __LINE__);
        check(storage.read(owner, field) == descriptor && roots.tracks(descriptor), __LINE__);
        check(roots.target(descriptor).bits == (age > 0 ? owner : 0u), __LINE__);
        if (!age) {
            rejected([&] { roots.retarget(descriptor, {Kind::Object, owner}); }, 6, __LINE__);
        } else {
            roots.retarget(descriptor, {Kind::Object, owner});
        }
        storage.control_finalizer(owner, false);
        collect(storage, roots, 0);
        check(!storage.next_finalizer().object() && storage.read(owner, field) == descriptor, __LINE__);
    }
    collect(storage, roots, 0);
    check(!storage.next_finalizer().object(), __LINE__);
    collect(storage, roots, 1);
    {
        auto second = storage.next_finalizer();
        check(second.object() == owner && storage.generation(owner) == 2, __LINE__);
        check(roots.target(descriptor).bits == (age > 1 ? owner : 0u), __LINE__);
    }
    collect(storage, roots, 1);
    check(storage.alive(owner) && !storage.next_finalizer().object(), __LINE__);
    collect(storage, roots, 2);
    check(!storage.alive(owner) && !storage.next_finalizer().object(), __LINE__);
    check(storage.memory_stats().finalizers_completed == 2, __LINE__);
    rejected([&] { (void)roots.wrapper_generation(descriptor); }, 3, __LINE__);
}

void local_and_static_lifetimes() {
    Plan plan;
    Storage storage(plan);
    ManagedRoots roots(storage);
    const auto target = storage.object(0);
    const auto local = roots.create_weak({Kind::Object, target}, true);
    const auto saved = roots.create_weak({Kind::Object, target}, false);
    for (const auto id : {local, saved}) roots.retain(Kind::WeakTarget, id);
    collect(storage, roots, 0);
    check(!storage.alive(target) && !roots.target(local).bits && !roots.target(saved).bits, __LINE__);
    check(roots.wrapper_generation(local) == 1 && roots.wrapper_generation(saved) == 1, __LINE__);
    roots.end_invocation(std::map<uint32_t, Number>{{1u, {Kind::WeakTarget, saved}}});
    rejected([&] { (void)roots.wrapper_generation(local); }, 3, __LINE__);
    const auto next = roots.create_weak({Kind::Null, 0}, true);
    const auto bytes = storage.memory_stats().allocated_bytes;
    check(next != local && !roots.wrapper_generation(next), __LINE__);
    check(storage.memory_stats().allocated_bytes == bytes, __LINE__);
    roots.retain(Kind::WeakTarget, saved);
    collect(storage, roots, 1);
    check(roots.wrapper_generation(saved) == 2, __LINE__);
    rejected([&] { (void)roots.wrapper_generation(next); }, 3, __LINE__);
    rejected([&] { (void)roots.wrapper_generation(0); }, 6, __LINE__);
    // Interrupt the root walk before the heap receives a complete snapshot.
    roots.retain(Kind::WeakTarget, saved);
    rejected([&] { roots.before_collect(); }, 3, __LINE__);
    roots.end_invocation(std::map<uint32_t, Number>{});
    rejected([&] { (void)roots.target(saved); }, 3, __LINE__);
    collect(storage, roots, 2);
    check(!storage.live_bytes(), __LINE__);
}
}  // namespace

int main() {
    for (int age = 0; age <= 2; ++age) age_before_publication(age);
    local_and_static_lifetimes();
    std::puts("Wrapper promotions, same-object transfer, re-registration and descriptor retirement passed");
}
