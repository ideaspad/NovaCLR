#include "loader/framework_input.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

using namespace novaclr;
using gc::CollectionPhase;
using vm::ManagedHeap;

void check(bool ok, const char* reason) {
    if (!ok) throw reason;
}

template<class F>
void reject(Error expected, F action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) return;
        throw;
    }
    throw "Expected a rejection";
}

loader::FrameworkInput framework(const std::filesystem::path& path, loader::FrameworkRole role) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    check(length > 0 && length <= UINT32_MAX, "Framework input size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(data.data()), length);
    check(file.good(), "Framework input read");
    return loader::FrameworkInput({data.data(), static_cast<std::uint32_t>(data.size())}, "win-x64", role);
}

void aliases_and_exception(ManagedHeap& objects) {
    auto& types = objects.instances();
    auto& heap = objects.heap();
    vm::StaticState statics;
    vm::CallStack stack(1, 1);
    vm::ManagedValues values(stack, heap);
    const auto result = objects.host_reserve();
    const auto alias = objects.host_reserve();
    const auto unhandled = objects.host_reserve();
    check((result >> 56) == 5 && result < alias && alias < unhandled, "Object serials");
    reject(Error::StaleHandle, [&] { objects.host_read(result); });
    check(objects.collect(statics, values).roots == 0, "Empty reservations are not references");

    const auto error = objects.allocate(types.core_type("InvalidCastException"));
    const auto array = objects.allocate(types.szarray(types.primitive(0x1c)), 1);
    vm::ManagedAccess::elements(heap, array, 0, 1).store_reference(error);
    check(objects.host_publish(result, array) && objects.host_publish(alias, array) &&
          objects.host_publish(unhandled, error), "Result and exception publication");
    check(!objects.host_publish(result, error) && objects.host_read(result) == array,
          "Repeated publication must preserve the first root");
    const auto all = objects.collect(statics, values);
    check(all.roots == 3 && all.objects_marked == 2, "Distinct slots sharing an object");
    objects.host_release(unhandled);
    objects.host_release(result);
    reject(Error::StaleHandle, [&] { objects.host_read(result); });
    reject(Error::StaleHandle, [&] { objects.host_release(result); });
    const auto transitive = objects.collect(statics, values);
    check(transitive.roots == 1 && transitive.objects_marked == 2 && heap.alive(error),
          "Last alias must retain the transitive exception");
    objects.host_release(alias);
    check(objects.collect(statics, values).objects_freed == 2 && !heap.alive(error),
          "Last root release must permit reclamation");
    const auto slot = objects.host_reserve();
    check(!objects.host_publish(slot, array), "Dead reference");
    objects.host_release(slot);
}

void invalid_publications(ManagedHeap& objects) {
    auto& heap = objects.heap();
    const auto type = objects.instances().primitive(8);
    const auto live = objects.allocate(type);
    const auto slot = objects.host_reserve();
    check(objects.host_read(0) == gc::ObjectRef{}, "Null reference");
    reject(Error::BadArgument, [&] { objects.host_release(0); });
    reject(Error::BadArgument, [&] { objects.host_read(UINT64_C(5) << 56); });
    reject(Error::BadArgument, [&] { objects.host_release(UINT64_C(1) << 56 | 1); });
    check(!objects.host_publish(slot, {}) &&
          !objects.host_publish(slot, {live.address, live.generation + 1}) &&
          !objects.host_publish(slot, objects.begin_string(2)), "Invalid object state");
    const auto detached = objects.descriptor(type);
    check(!objects.host_publish(slot, heap.allocate(detached)), "Detached descriptor");
    std::uint64_t retired;
    {
        ManagedHeap other(objects.instances(), objects.layouts());
        retired = other.host_reserve();
        const auto foreign = other.allocate(type);
        check(!other.host_publish(slot, foreign) && !objects.host_publish(slot, foreign) &&
              other.host_publish(retired, foreign), "Cross-context publication");
        reject(Error::StaleHandle, [&] { objects.host_read(retired); });
        reject(Error::StaleHandle, [&] { other.host_release(slot); });
    }
    const auto newer = objects.host_reserve();
    check(newer > retired && !objects.host_publish(retired, live), "Retired heap serial reuse");
    objects.host_release(newer);
    reject(Error::InternalError, [&] {
        objects.collect_from([&](auto) {
            check(!objects.host_publish(slot, live), "Publication during trace");
            reject(Error::InternalError, [&] { objects.host_release(slot); });
            objects.host_reserve();
        }, CollectionPhase::Full);
    });
    check(heap.alive(live) && objects.host_publish(slot, live), "Aborted stop must not sweep");
    const auto stats = objects.collect_from([](auto) {}, CollectionPhase::Full);
    check(stats.roots == 1 && stats.objects_freed == 2 && heap.alive(live), "Stop recovery");
    objects.host_release(slot);
    check(objects.collect_from([](auto) {}, CollectionPhase::Full).objects_freed == 1, "Box release");
}

void late_exception(ManagedHeap& objects, bool fallback) {
    auto& heap = objects.heap();
    const auto slot = objects.host_reserve();
    heap.prepare_incremental(fallback ? 0 : 4096);
    const auto empty = [](auto) {};
    objects.collect_from(empty, CollectionPhase::Begin);
    const auto exception = objects.allocate(objects.instances().core_type("InvalidCastException"));
    check(objects.host_publish(slot, exception), "Exception publication after initial stop");
    const auto stats = objects.collect_from(empty, CollectionPhase::Finish);
    check(stats.fell_back == fallback && stats.objects_marked == 1 && stats.roots == 1 &&
          objects.host_read(slot) == exception, "Final stop must rediscover exception roots");
    objects.host_release(slot);
    check(objects.collect_from(empty, CollectionPhase::Full).objects_freed == 1, "Exception release");
}

void capacity(ManagedHeap& objects) {
    std::vector<std::uint64_t> held;
    for (int i = 0; i < 4096; ++i) held.push_back(objects.host_reserve());
    reject(Error::LimitExceeded, [&] { objects.host_reserve(); });
    check(objects.host_count() == 4096 && objects.collect_from([](auto) {}, CollectionPhase::Full).roots == 0,
          "Reservations must count toward capacity but not tracing");
    objects.host_release(held.front());
    reject(Error::StaleHandle, [&] { objects.host_release(held.front()); });
    held.front() = objects.host_reserve();
    check(held.front() > held.back(), "Recycled serial");
    for (auto handle : held) objects.host_release(handle);
    check(objects.host_count() == 0, "Reservation leak");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Expected Microsoft.NETCore.App implementation directory");
        const std::filesystem::path dir(argv[1]);
        const auto core = framework(dir / "System.Private.CoreLib.dll", loader::FrameworkRole::CoreLib);
        const auto runtime = framework(dir / "System.Runtime.dll", loader::FrameworkRole::Runtime);
        const auto collections = framework(dir / "System.Collections.dll", loader::FrameworkRole::Collections);
        const types::BindingScope scope({&core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        types::InstantiationTable instances(scope);
        types::LayoutTable layouts(instances);
        ManagedHeap objects(instances, layouts);
        aliases_and_exception(objects);
        invalid_publications(objects);
        late_exception(objects, false);
        late_exception(objects, true);
        capacity(objects);
        std::puts("Host roots OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure: %s (token %08X)\n", failure.reason, failure.token);
    } catch (const char* reason) {
        std::fprintf(stderr, "Failure: %s\n", reason);
    }
    return 1;
}
