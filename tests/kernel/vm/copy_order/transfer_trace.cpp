#include "aot/static_package.h"
#include "runtime/static_binding.h"
#include "interp/slot_machine.h"
#include <array>
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"
#include "loader/framework_input.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <optional>
#include <set>
#include <utility>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
using Index = std::uint32_t;

void check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

struct File {
    std::vector<std::uint8_t> contents;
    explicit File(const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(input.tellg());
        check(size > 0 && size <= UINT32_MAX, "fixture size");
        contents.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(contents.data()), size);
        check(input.good(), "fixture read");
    }
    Bytes bytes() const { return {contents.data(), static_cast<Index>(contents.size())}; }
};

// The saved identities and interior addresses are diagnostic observations.
// Neither is added to the VM root set during collection or catch dispatch.
struct Observation {
    using Step = std::array<Index, 3>;
    std::vector<Step> path;
    std::array<std::uint64_t, 8> metrics;
};

struct Audit {
    const runtime::CallProgram& program;
    vm::ManagedHeap& heap;
    vm::StaticState& state;
    Index source = 0, destination = 0, cast = 0, filter = 0;
    Index sources = 0, destinations = 0, casts = 0, filters = 0;
    Index reads = 0, writes = 0;
    std::optional<vm::ManagedAddress> first_read, first_write;
    gc::ObjectRef pending{};
    gc::ObjectRef before_source{}, before_destination{};
    std::vector<gc::ObjectRef> inputs;
    std::set<std::pair<Index, Index>> literals;
    std::array<Observation::Step, 4096> path{};
    Index steps = 0;

    Audit(const runtime::CallProgram& calls, vm::ManagedHeap& objects, vm::StaticState& data,
          const prepare::CallPlan& plan) : program(calls), heap(objects), state(data) {
        for (const auto& method : plan.methods) {
            const auto def = method.definition;
            const auto name = plan.instances->scope().image(def.image).method(def.token).name;
            if (def.image == 1 && name == "CopyImplCastCheckEachElement") cast = method.id;
            if (def.image != 0) continue;
            if (name == "Candidates") source = method.id;
            if (name == "Destination") destination = method.id;
            if (name == "Observe") filter = method.id;
        }
        check(source && destination && cast, "missing factory or per-element cast body");
    }

    static void enter(void* user, Index method, Index pc, Index il) noexcept {
        auto& a = *static_cast<Audit*>(user);
        if (a.steps < a.path.size()) a.path[a.steps++] = {method, pc, il};
        if (pc) return;
        if (method == a.source) ++a.sources;
        if (method == a.destination) ++a.destinations;
        if (method == a.cast) ++a.casts;
        if (method == a.filter) ++a.filters;
    }

    static void stop(void* user, const runtime::ManagedStop& pos, gc::CollectionStats* stats) {
        auto& self = *static_cast<Audit*>(user);
        if (stats) {
            std::vector<gc::ObjectRef> extra;
            if (pos.temporary.address) extra.push_back(pos.temporary);
            pos.exceptions.visit_roots([&](std::uintptr_t addr, std::uint64_t epoch) {
                extra.push_back({addr, epoch});
            });
            *stats = self.heap.collect(self.state, pos.values, extra.data(), extra.size());
            return;
        }
        if (pos.method == self.cast && self.inputs.empty()) self.snapshot(pos.values);
        const auto& method = self.program.method(pos.method);
        for (const auto& site : method.code.sites) {
            if (site.il_offset != pos.il_offset) continue;
            if (site.op == ir::ManagedOp::LoadString) self.literals.emplace(method.image, site.binding.symbol);
            if (pos.method == self.cast) self.before(pos, site);
            return;
        }
        throw std::runtime_error("missing managed site");
    }

    void snapshot(const vm::ManagedValues& values) {
        auto& objects = heap.heap();
        values.visit_roots([&](std::uintptr_t address, std::uint64_t epoch) {
            const gc::ObjectRef ref{address, epoch};
            if (!address || objects.type(ref).shape != gc::HeapShape::Array) return;
            const auto count = objects.length(ref);
            if (count != 6 && count != 7) return;
            auto& owner = count == 6 ? before_source : before_destination;
            check(!owner.address || owner == ref, "ambiguous input");
            if (owner.address) return;
            owner = ref;
            inputs.push_back(ref);
            for (Index i = 0; i < count; ++i) {
                const auto value = vm::ManagedAccess::elements(objects, ref, i, 1).load_reference();
                if (value.address) inputs.push_back(value);
            }
        });
        check(before_source.address && before_destination.address, "missing arrays on cast entry");
    }

    void before(const runtime::ManagedStop& pos, const ir::ManagedSite& site) {
        const bool load = site.op == ir::ManagedOp::LoadIndirect;
        if (!load && site.op != ir::ManagedOp::StoreIndirect) return;
        const auto current = pos.values.address(site.source);
        auto& first = load ? first_read : first_write;
        if (!first) first = current;
        auto& objects = heap.heap();
        const auto owner = current.owner();
        const auto stride = objects.layout(owner).target().pointer_bytes;
        const auto sequence = load ? reads : writes;
        check(owner == (load ? before_source : before_destination) && owner == first->owner() &&
              first->byte_offset(current) == sequence * stride, "wrong owner, order or stride");
        const auto expected = vm::ManagedAccess::elements(objects, owner, sequence + (load ? 1 : 2), 1);
        const auto prior = current.slice(0, stride).load_reference();
        check(prior == expected.load_reference(), "wrong offset");
        if (load) {
            check(reads == writes && reads < 4, "read ahead or replay");
            pending = prior;
            ++reads;
        } else {
            check(reads == writes + 1 && prior.address && pos.values.reference(site.source + 1) == pending,
                  "wrong value or write before cast");
            ++writes;
        }
    }
};

Observation sample(const types::BindingScope& scope, const std::string& name,
                   std::int32_t input, std::int32_t expected, bool stress, bool linked) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto token = scope.image(0).resolve_i32("TransferOrder.Copies", name, "i32(i32)");
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, stress};
    runtime::CallStatus status;
    const auto* package = aot::linked_package();
    if (linked) check(package && package->token == token && package->managed, "wrong static package");
    const auto program = linked ? runtime::bind_static(table, state, 77) :
        runtime::compile_calls(prepare::plan_managed(table, table.entry({0, token})), state);
    // Collect metadata names only after entry publication, never before static binding.
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    for (const auto& method : plan.methods) {
        const auto& actual = program.method(method.id);
        const bool root = method.id == program.entry().id;
        const bool selected = linked && (package->selection == aot::Selection::All ||
            root == (package->selection == aot::Selection::Root));
        check(actual.image == method.definition.image && actual.token == method.definition.token &&
              static_cast<bool>(actual.compiled) == selected, "unexpected static method selection");
    }
    Audit audit(program, heap, state, plan);
    interp::Execution execution{100000};
    execution.method_trace = Audit::enter;
    execution.user = &audit;
    runtime::CallLimits limits{};
    limits.stack_context = &audit;
    limits.managed_stop = Audit::stop;
    const auto actual = runtime::invoke_calls(program, state, &input, 1, execution, limits, &status, &services);
    const bool failure = name == "FailureAt";
    std::printf("%s(%d) stress=%d result=%d steps=%llu managed=%u/%u/%u reads=%u writes=%u "
                "filter=%u finally=%llu handler=%llu explicit=%llu stress_gc=%llu\n",
                name.c_str(), input, stress, actual, static_cast<unsigned long long>(execution.executed),
                audit.sources, audit.destinations, audit.casts, audit.reads, audit.writes, audit.filters,
                static_cast<unsigned long long>(status.cleanups), static_cast<unsigned long long>(status.handlers),
                static_cast<unsigned long long>(status.collection_calls),
                static_cast<unsigned long long>(status.stress_collections));
    check(actual == expected && (status.stress_collections != 0) == stress, "wrong result or stress mode");
    check(execution.executed == audit.steps && execution.executed + execution.remaining == 100000 &&
          !status.faulted && !status.fail_fast, "incomplete execution trace");
    check((status.compiled_entries > 0) == linked &&
          (status.interpreted_entries > 0) == (!linked || package->selection != aot::Selection::All),
          "wrong backend entry counts");
    check(audit.sources == 1 && audit.destinations == 1 && audit.casts == 1, "factory or copy replay");
    check(audit.writes == (failure ? static_cast<Index>(input) : 4u) &&
          audit.reads == audit.writes + static_cast<Index>(failure), "wrong prefix");
    check(audit.filters == static_cast<Index>(failure) && status.filters == audit.filters &&
          status.handlers == audit.filters && status.cleanups == audit.filters &&
          status.collection_calls == (failure ? 3u : 1u), "incorrect EH order or collection count");
    vm::CallStack empty(1, 1);
    vm::ManagedValues inactive(empty, heap.heap());
    heap.collect(state, inactive);
    // The literal pool retains the argument names loaded by Array.Copy.
    // Check that every survivor is accounted for by an executed ldstr, and
    // that re-reading those identities allocates no new object.
    for (const auto ref : audit.inputs) check(!heap.heap().alive(ref), "input incorrectly rooted after request");
    const auto live = heap.heap().live_objects();
    std::set<std::uintptr_t> canonical;
    for (const auto& key : audit.literals) {
        const auto value = heap.literal(key.first, key.second);
        check(heap.heap().type(value).shape == gc::HeapShape::String, "unexpected literal type");
        canonical.insert(value.address);
    }
    std::printf("  released=%zu active_literals=%zu total_live=%u\n", audit.inputs.size(), canonical.size(), live);
    check(live == canonical.size() && live == heap.heap().live_objects(), "unexpected survivors or reinterning");
    std::printf("  static=%llu interpreted=%llu\n", static_cast<unsigned long long>(status.compiled_entries),
                static_cast<unsigned long long>(status.interpreted_entries));
    Observation result{};
    result.path.assign(audit.path.begin(), audit.path.begin() + audit.steps);
    result.metrics = {status.collection_calls, status.stress_collections, status.last_roots, status.last_marked,
                      status.last_freed, status.filters, status.handlers, status.cleanups};
    return result;
}

void run(const std::filesystem::path& dll, const std::filesystem::path& fx, const char* reference, const char* selected) {
    const metadata::CliImage user(File(dll).bytes());
    const loader::FrameworkInput core(File(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const loader::FrameworkInput runtime(File(fx / "System.Runtime.dll").bytes(), "win-x64");
    const loader::FrameworkInput collections(File(fx / "System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&user, &core.image(), &runtime.image(), &collections.image()},
                                    {&core, &runtime, &collections});
    std::ifstream oracle(reference);
    std::string method;
    std::int32_t input, expected;
    Index mask = 0;
    while (oracle >> method >> input >> expected) {
        if (method != "FailureAt" && method != "ExactDown") continue;
        const auto bit = method == "FailureAt" ? (input >= 0 && input < 4 ? input : -1)
            : input == 8 ? 4 : input == 2 ? 5 : input == 6 ? 6 : -1;
        check(bit >= 0 && !(mask & (1u << bit)), "unexpected input or duplicate reference");
        mask |= 1u << bit;
        if (selected && method != selected) continue;
        for (const bool stress : {false, true}) {
            const auto baseline = sample(scope, method, input, expected, stress, false);
            if (!selected) continue;
            const auto candidate = sample(scope, method, input, expected, stress, true);
            check(candidate.path == baseline.path && candidate.metrics == baseline.metrics,
                  "static trace, budget, GC or EH diverged");
        }
    }
    check(oracle.eof() && mask == 127, "missing reference");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4 || argc == 5, "expected Copies.dll, shared framework, reference and optional entry");
        if (argc == 5) {
            const std::string name = argv[4];
            check(name == "FailureAt" || name == "ExactDown", "unknown selection");
        }
        run(argv[1], argv[2], argv[3], argc == 5 ? argv[4] : nullptr);
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x il=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
