#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;

void check(bool condition, const char* description) {
    if (!condition) throw std::runtime_error(description);
}

struct Source {
    explicit Source(const char* file) {
        std::ifstream stream(file, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(stream), {});
        check(!bytes.empty() && bytes.size() <= UINT32_MAX, "invalid fixture");
    }
    Bytes view() const { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }
    std::vector<std::uint8_t> bytes;
};

struct Trace {
    std::array<types::MethodId, 128> entries{};
    std::size_t count = 0;

    static void record(void* data, types::MethodId id, std::uint32_t pc, std::uint32_t) noexcept {
        if (pc) return;
        auto& log = *static_cast<Trace*>(data);
        if (log.count < log.entries.size()) log.entries[log.count] = id;
        ++log.count;
    }
};


void exercise(const types::BindingScope& scope, std::uint32_t client, bool stress) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto& image = scope.image(client);
    const auto& published = table;
    check(!published.relations_if_present(client), "fresh index is not empty");
    const auto& relation = table.relations(client);
    check(published.relations_if_present(client) == &relation &&
          !published.relations_if_present(UINT32_MAX), "read-only relation index changed");
    const auto query = table.entry({client, image.resolve_i32("Reentry.Entry", "Forward", "i32(i32)")});
    const auto module = table.module_type(client);
    const auto subject = table.method(query).owner;
    check(!published.valid_initializer(subject, module, 0, true), "unchecked zero initializer");
    check(!published.valid_initializer(0, 0, 0, false), "empty type");
    check(!published.valid_initializer(UINT32_MAX, module, 0, false), "out of range type");
    std::set<types::MethodId> prior;
    unsigned obligations = 0, alternatives = 0;
    std::set<types::TypeId> started;
    std::set<types::TypeId> failed;
    std::ifstream reference("expected.txt");
    std::string name;
    std::int32_t x, expected;
    unsigned cases = 0;
    std::uint64_t collections = 0;
    while (reference >> name >> x >> expected) {
        const auto entry = table.entry({client, image.resolve_i32("Reentry.Entry", name, "i32(i32)")});
        const auto plan = prepare::plan_managed(table, entry);
        for (const auto& item : plan.types) {
            ++obligations;
            const auto id = item.id, m = item.module, init = item.initializer;
            const auto before = item.before_field_init;
            check(published.valid_initializer(id, m, init, before), "prepared initializer invalid");
            check(!published.valid_initializer(id, m, init, !before), "wrong beforefieldinit bit");
            check(!published.valid_initializer(id, m ? 0 : id, init, before), "wrong global type");
            check(!published.valid_initializer(id, m, init ? 0 : query, before), "wrong initializer");
            check(!published.valid_initializer(id, m, UINT32_MAX, before), "out-of-range initializer");
            if (!init) continue;
            for (const auto other : prior) {
                if (other == init || table.method(other).definition != table.method(init).definition) continue;
                ++alternatives;
                check(!published.valid_initializer(id, m, other, before), "other closed type's initializer");
            }
            prior.insert(init);
        }
        const auto program = runtime::compile_calls(plan, state);
        runtime::CallStatus status;
        interp::Execution counter{8192, 19};
        Trace trace;
        counter.user = &trace;
        counter.method_trace = &Trace::record;
        const auto value = runtime::invoke_calls(program, state, &x, 1, counter, {}, &status, &services);
        ++cases;
        std::printf("%u %d %s(%d)=%d expected=%d init=%d catches=%llu\n",
                    client, stress, name.c_str(), x, value, expected, status.started_initializer, status.handlers);
        check(!status.faulted && counter.remaining + counter.executed == 8211, "incorrect charge");
        check(value == expected, "Microsoft result mismatch");
        check(trace.count && trace.count <= trace.entries.size(), "missing or truncated trace");
        collections += status.stress_collections;
        for (std::size_t i = 0; i < trace.count; ++i) {
            const auto id = trace.entries[i];
            const auto& body = table.method(id);
            if (body.definition.image != client) continue;
            const auto& rows = image.tables();
            if (rows.string(rows.column(body.definition.token, 3)) != ".cctor") continue;
            check(table.initializer(body.owner) == id && started.insert(body.owner).second,
                  "wrong initializer or repeated execution");
            if (state.failure_root(body.owner).address) failed.insert(body.owner);
        }
        std::set<std::uintptr_t> roots;
        for (const auto owner : failed) {
            const auto error = state.failure_root(owner);
            check(heap.heap().alive(error) && roots.insert(error.address).second, "aliased failure root");
        }
        if (name == "Ping") check(!status.started_initializer && status.handlers == 0, "eager initializer");
    }
    check(alternatives > 0 && obligations > 0, "missing generic controls");
    std::printf("checked %u obligations and %u same-definition alternatives\n", obligations, alternatives);
    check(reference.eof() && cases == 31, "incomplete reference");
    check(started.size() == 15 && failed.size() == 6, "wrong closure or failure count");
    check(stress == (collections != 0), "collection mode mismatch");
    std::printf("ok client=%u stress=%d closures=%zu failed=%zu collections=%llu\n",
                client, stress, started.size(), failed.size(), collections);
}

} // namespace

int main() {
    try {
        const Source a("Cases.dll"), c("System.Private.CoreLib.dll"), d("System.Runtime.dll");
        const metadata::CliImage app(a.view());
        const loader::FrameworkInput core(c.view(), "win-x64"), runtime(d.view(), "win-x64");
        const types::BindingScope first({&app, &core.image(), &runtime.image()}, {&core, &runtime});
        const types::BindingScope last({&runtime.image(), &core.image(), &app}, {&runtime, &core});
        for (bool stress : {false, true}) {
            exercise(first, 0, stress);
            exercise(last, 2, stress);
        }
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s token=%08x IL=%08x steps=%llu\n", f.reason, f.token, f.il_offset, f.steps);
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    return 0;
}


