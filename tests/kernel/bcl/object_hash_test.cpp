#include "bcl/net10/object_hash.h"
#include "gc/precise_heap.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace {
using namespace novaclr;
using bcl::net10::Service;
using U32 = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Buffer read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "cannot open fixture");
    return Buffer(std::istreambuf_iterator<char>(file), {});
}

Bytes view(const Buffer& bytes) {
    return {bytes.data(), static_cast<U32>(bytes.size())};
}

template<class Action>
void rejected(Error error, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != error || failure.steps) throw;
        return;
    }
    throw std::runtime_error("unexpected success");
}

void heap_cases() {
    const auto layout = types::ManagedLayout::primitive({8, 8}, types::StorageKind::Int32);
    const gc::HeapType vector{gc::HeapShape::Array, layout};
    gc::PreciseHeap heap(1024, 4);
    check(!heap.try_identity_hash({}) && !heap.identity_hash({}), "null has a hash");
    const auto first = heap.allocate(vector, 1);
    check(heap.try_identity_hash(first) == 0, "hash should start empty");
    const auto hash = heap.identity_hash(first);
    check(hash && heap.try_identity_hash(first) == hash, "hash missing after initial request");
    const auto second = heap.allocate(vector, 1);
    check(heap.try_identity_hash(second) == 0, "new object inherited a hash");
    const auto other = heap.identity_hash(second);
    check(other && heap.collect(&first, 1).objects_freed == 1, "hash retained an unreachable object");
    check(heap.identity_hash(first) == hash, "hash changed on collection");
    const auto third = heap.allocate(vector, 1);
    check(!heap.try_identity_hash(third), "reclaimed record retained identity state");
    const gc::ObjectRef stale{third.address, second.generation};
    rejected(Error::StaleHandle, [&] { heap.try_identity_hash(stale); });
    rejected(Error::StaleHandle, [&] { heap.identity_hash(stale); });
    rejected(Error::StaleHandle, [&] { heap.identity_hash(second); });
    rejected(Error::InternalError, [&] {
        heap.collect_from([&](const auto& visit) { visit(first); heap.identity_hash(third); });
    });
    check(heap.try_identity_hash(first) == hash && !heap.try_identity_hash(third), "failed mark changed a hash");
    check(heap.collect(nullptr, 0).objects_freed == 2, "identity metadata became a root");
}

struct Trace {
    U32 wrapper = 0;
    U32 worker = 0;
    U32 lookups = 0;
    U32 slow = 0;
    U32 zero = 0;
    U32 hits = 0;
};

void observe(void* data, U32 method, U32, U32 il) noexcept {
    auto& trace = *static_cast<Trace*>(data);
    if (method == trace.wrapper && il == 1) ++trace.lookups;
    if (method == trace.wrapper && il == 17) ++trace.hits;
    if (method == trace.worker && il == 12) ++trace.slow;
    if (method == trace.worker && il == 3) ++trace.zero;
}

void test(const types::BindingScope& scope, const metadata::CliImage& input, bool clones) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto run = [&](const char* name, int expected, U32 lookups, U32 slow, U32 zero) {
        const auto token = input.resolve_i32("Nova.Tests.IdentityCases", name, "i32(i32)");
        auto graph = prepare::plan_managed(table, table.entry({0, token}));
        Trace trace{};
        U32 verified = 0;
        for (auto& method : graph.methods) {
            if (!bcl::net10::hash_body(scope, method.definition)) continue;
            if (method.definition.token == 0x06008108) trace.wrapper = method.id;
            else trace.worker = method.id;
            for (const auto& site : method.checked.sites) {
                if (!site.binding.service) continue;
                check(bcl::net10::valid_hash_site(table, method.id, site), "invalid worker service");
                auto forged = site;
                ++forged.il_offset;
                check(!bcl::net10::valid_hash_site(table, method.id, forged), "replayed service");
                check(!bcl::net10::valid_hash_site(table, graph.entry, site), "caller mismatch");
                const auto definition = table.method(site.binding.symbol).definition;
                rejected(Error::Unsupported, [&] {
                    bcl::net10::classify_service(scope, definition, {static_cast<Service>(site.binding.service)});
                });
                ++verified;
            }
        }
        check(trace.wrapper && trace.worker && verified == 3, "missing hash wrapper or service");
        const auto program = runtime::compile_calls(graph, state);
        interp::Execution execution{100000};
        execution.user = &trace;
        execution.method_trace = observe;
        runtime::CallStatus status{};
        const std::int32_t arg = 7;
        const auto result = runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
        check(result == expected && status.stress_collections, "incorrect identity result under stress");
        check(trace.lookups == lookups && trace.slow == slow && trace.zero == zero &&
              trace.hits == lookups - slow - zero, "incorrect hash path");
        std::printf("%s result=%d probes=%u slow=%u hits=%u null=%u\n",
                    name, result, trace.lookups, trace.slow, trace.hits, trace.zero);
    };
    run("Stable", 8, 2, 1, 0);
    run("Null", 7, 1, 0, 1);
    run("Interleaved", 7, 4, 2, 0);
    // Both first probes must miss even when the clone copies a previously
    // hashed object. Do not assume distinct objects have distinct integers.
    if (clones) run("Cloned", 15, 4, 2, 0);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        heap_cases();
        check(argc == 4 || (argc == 5 && std::string_view(argv[4]) == "--clone"),
              "expected CoreLib, Runtime and IdentityCases [--clone]");
        const loader::FrameworkInput core(view(read(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const metadata::CliImage input(view(read(argv[3])));
        const types::BindingScope scope({&input, &core.image(), &runtime.image()}, {&core, &runtime});
        test(scope, input, argc == 5);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x il=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
