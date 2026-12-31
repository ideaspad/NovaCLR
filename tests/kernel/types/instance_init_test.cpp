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

void exercise(const types::BindingScope& scope, std::uint32_t client, std::uint32_t library, bool stress) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto& image = scope.image(client);
    std::set<types::TypeId> started;
    std::set<types::TypeId> arguments;
    std::set<types::FieldId> fields;
    std::set<types::TypeId> defaults;
    std::ifstream reference("expected.txt");
    std::string name;
    std::int32_t x, expected;
    unsigned cases = 0;
    std::uint64_t collections = 0;
    while (reference >> name >> x >> expected) {
        const auto entry = table.entry({client, image.resolve_i32("Initializers.Entry", name, "i32(i32)")});
        const auto plan = prepare::plan_managed(table, entry);
        const auto program = runtime::compile_calls(plan, state);
        runtime::CallStatus status;
        interp::Execution counter{8192, 19};
        Trace trace;
        counter.user = &trace;
        counter.method_trace = &Trace::record;
        const auto value = runtime::invoke_calls(program, state, &x, 1, counter, {}, &status, &services);
        ++cases;
        std::printf("%u %d %s(%d)=%d expected=%d\n", client, stress, name.c_str(), x, value, expected);
        check(!status.faulted && counter.remaining + counter.executed == 8211, "incorrect charge");
        check(value == expected, "Microsoft result mismatch");
        check(trace.count && trace.count <= trace.entries.size(), "missing or truncated trace");
        collections += status.stress_collections;
        std::string_view receiver;
        for (std::size_t i = 0; i < trace.count; ++i) {
            const auto id = trace.entries[i];
            const auto& body = table.method(id);
            if (scope.is_framework(body.definition.image)) continue;
            const auto& owner = table.type(body.owner);
            check(owner.definition.image == body.definition.image, "wrong method image");
            const auto& rows = scope.image(body.definition.image).tables();
            const auto type = rows.string(rows.column(owner.definition.token, 1));
            const auto method = rows.string(rows.column(body.definition.token, 3));
            if (method == "Run") {
                check(receiver.empty(), "duplicate receiver");
                receiver = type;
                check(owner.definition.image == (type == "Explicit" ? client : library), "wrong receiver image");
            }
            if (method != ".cctor") continue;
            check(table.initializer(body.owner) == id && started.insert(body.owner).second,
                  "duplicate or wrong closed initializer");
            if (type == "IDefault`1") {
                check(owner.arguments.size() == 1, "wrong interface arity");
                defaults.insert(owner.arguments.front());
            } else if (type == "Stamp`1") {
                const auto slots = table.static_fields(body.owner);
                check(owner.arguments.size() == 1 && slots.size() == 1, "wrong generic storage");
                check(table.field(slots.front()).owner == body.owner, "wrong field owner");
                arguments.insert(owner.arguments.front());
                fields.insert(slots.front());
            }
        }
        if (name == "Override") check(receiver == "Explicit", "interface instead of class override");
        if (name == "DefaultInt" || name == "DefaultUInt")
            check(receiver == "IDefault`1", "wrong default body");
        if (name == "NewChild") check(receiver == "Parent`1", "wrong inherited body");
        if (name == "Constrained" || name == "Direct" || name == "Boxed")
            check(receiver == "Stamp`1", "wrong value body");
        if (name == "BoxOnly" || name == "Relax" || name == "NullCall" || name == "Override")
            check(!status.started_initializer, "eager type initializer");
    }
    using Types = std::set<types::TypeId>;
    const auto i = table.primitive(8), u = table.primitive(9);
    check(reference.eof() && cases == 27, "incomplete reference");
    check(started.size() == 9 && defaults == Types{i, u}, "generic initialization mismatch");
    check(fields.size() == 4 && arguments == Types{i, u, table.primitive(14), table.primitive(28)},
          "static owner alias");
    check(stress == (collections != 0), "collection mode mismatch");
    std::printf("ok client=%u stress=%d closures=%zu fields=%zu collections=%llu\n",
                client, stress, started.size(), fields.size(), collections);
}

} // namespace

int main() {
    try {
        const Source a("Consumer.dll"), b("Contracts.dll"), c("System.Private.CoreLib.dll"), d("System.Runtime.dll");
        const metadata::CliImage app(a.view()), lib(b.view());
        const loader::FrameworkInput core(c.view(), "win-x64"), runtime(d.view(), "win-x64");
        const types::BindingScope first({&app, &lib, &core.image(), &runtime.image()}, {&core, &runtime});
        const types::BindingScope last({&runtime.image(), &core.image(), &lib, &app}, {&runtime, &core});
        for (bool stress : {false, true}) {
            exercise(first, 0, 1, stress);
            exercise(last, 3, 2, stress);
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
