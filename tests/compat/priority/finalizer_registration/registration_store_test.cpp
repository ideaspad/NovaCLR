#include "gc/heap.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/storage.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace novaclr::vm::typed;
using namespace novaclr::gc;

void check(bool valid, int line) {
    if (!valid) {
        std::fprintf(stderr, "finalizer registration check failed at line %d\n", line);
        std::exit(EXIT_FAILURE);
    }
}

template<class Action>
void refused(Action action, int line) {
    try {
        action();
    } catch (const StorageError& e) {
        check(e.status == 3, line);
        return;
    } catch (const novaclr::ir::Error& e) {
        check(e.status == 3, line);
        return;
    }
    check(false, line);
}

void collect(Heap& heap, bool incremental) {
    if (!incremental) {
        check(heap.collect(), __LINE__);
        return;
    }
    for (int remaining = 8; remaining; --remaining) {
        const auto result = heap.step(1, 4096);
        if (result == Slice::Complete) return;
        check(result == Slice::Pending, __LINE__);
    }
    check(false, __LINE__);
}

// The first re-registration consumes suppression on an object that had
// no outstanding callbacks. Only further calls schedule another finalizer.
void suppression(bool running, bool incremental, unsigned attempts) {
    Heap heap;
    const auto item = heap.allocate(sizeof(uint32_t));
    check(item && heap.register_finalizer(item, 37), __LINE__);
    const auto early = heap.retain(item, RootKind::Weak);
    const auto late = heap.retain(item, RootKind::WeakTrackResurrection);
    check(heap.collect_generation(0) && heap.pending_finalizers() == 1, __LINE__);
    Handle saved{};
    Ref target{};
    int32_t age = 0;
    {
        FinalizerScope job(heap);
        check(job.object() == item && job.method() == 37 && !heap.pending_finalizers(), __LINE__);
        check(heap.resolve(early, target) && !target && heap.resolve(late, target) && target == item, __LINE__);
        check(heap.get_generation(item, age) && age == 1, __LINE__);
        if (running) check(heap.suppress_finalize(item), __LINE__);
        saved = heap.retain(item);
        check(saved.id != 0, __LINE__);
    }
    check(heap.suppress_finalize(item) && heap.suppress_finalize(item), __LINE__);
    collect(heap, incremental);
    check(heap.get_generation(item, age) && age == 2 && !heap.pending_finalizers(), __LINE__);
    for (unsigned i = 0; i < attempts; ++i) check(heap.reregister_finalize(item), __LINE__);
    check(heap.release(saved), __LINE__);
    check(heap.collect_generation(1) && heap.alive(item) && !heap.pending_finalizers(), __LINE__);
    collect(heap, incremental);
    const auto pending = attempts ? attempts - 1 : 0;
    check(heap.pending_finalizers() == pending && heap.alive(item) == (pending != 0), __LINE__);
    check(heap.resolve(late, target) && target == (pending ? item : 0), __LINE__);
    for (auto i = pending; i; --i) {
        FinalizerScope job(heap);
        check(job.object() == item && job.method() == 37 && heap.pending_finalizers() == i - 1, __LINE__);
    }
    collect(heap, incremental);
    check(!heap.alive(item) && heap.resolve(late, target) && !target, __LINE__);
    check(heap.stats().finalizers_completed == pending + 1 && heap.stats().finalizers_queued == pending + 1,
          __LINE__);
    check(!heap.reregister_finalize(item) && !heap.suppress_finalize(item), __LINE__);
    check(heap.release(early) && heap.release(late), __LINE__);
}

Plan prepare(const Image& image, std::string_view name) {
    for (const auto& method : image.methods) {
        if (method.type == "LifetimeCases" && method.name == name) return compile(image, method);
    }
    check(false, __LINE__);
    return {};
}

void identities(const char* file) {
    std::ifstream input(file, std::ios::binary);
    check(input.good(), __LINE__);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const Module module(image);
    const auto narrow = prepare(image, "Simple");
    const auto wide = prepare(image, "Long");
    check(narrow.finalizers.size() == 1 && wide.finalizers.size() == 1, __LINE__);
    const auto a = narrow.finalizers.begin()->first;
    const auto b = wide.finalizers.begin()->first;
    check(a != b && closed_identity(a) && closed_identity(b) && closed_definition(a) == closed_definition(b),
          __LINE__);
    auto plan = compile_with_targets(narrow, {b, a, b});
    auto& first = plan.methods.at(a);
    auto& second = plan.methods.at(b);
    check(first.method == second.method && first.owner_instance != second.owner_instance, __LINE__);
    check(first.declaring_arguments != second.declaring_arguments, __LINE__);
    check(first.frame_map->belongs_to(image, first) && !first.frame_map->belongs_to(image, second), __LINE__);
    verify(module, plan, first);
    verify(module, plan, second);
    Storage storage(narrow);
    storage.attach(plan);
    const auto object = storage.object(a);
    storage.control_finalizer(object, true);
    storage.control_finalizer(object, false);
    storage.collect({}, 0);
    {
        auto job = storage.next_finalizer();
        check(job.object() == object && job.method() == a, __LINE__);
    }
    storage.collect({}, 1);
    check(!storage.alive(object), __LINE__);

    // Same MethodDef and slots with a different declaring argument.
    plan.finalizers.at(a) = b;
    refused([&] { storage.attach(plan); }, __LINE__);
    refused([&] { verify(module, plan, first); }, __LINE__);
    plan.finalizers.at(a) = a;
    std::swap(first.frame_map, second.frame_map);
    refused([&] { storage.attach(plan); }, __LINE__);
    std::swap(first.frame_map, second.frame_map);
    std::swap(first, second);
    refused([&] { storage.attach(plan); }, __LINE__);
    refused([&] { verify(module, plan, first); }, __LINE__);
    std::swap(first, second);
    first.method_arguments.push_back({Kind::I32});
    refused([&] { verify(module, plan, first); }, __LINE__);
    first.method_arguments.clear();
    refused([&] { (void)compile_with_targets(narrow, {a + (1u << 24)}); }, __LINE__);
    storage.attach(plan);
    verify(module, plan, first);
    verify(module, plan, second);
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 2, __LINE__);
    for (bool running : {false, true}) {
        for (bool incremental : {false, true}) {
            for (unsigned n = 0; n < 4; ++n) suppression(running, incremental, n);
        }
    }
    identities(argv[1]);
    std::puts("Registration counts, generation boundaries, closure identity and recovery passed");
}
