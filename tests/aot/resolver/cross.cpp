#include "aot/bridge.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
using metadata::Image;
using metadata::Method;

void check(bool passed, int line) {
    if (passed) return;
    std::fprintf(stderr, "wide bridge check failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>{input}, {}};
    return metadata::parse_image(data.data(), data.size());
}

const Method& resolve(const Image& image, const char* name) {
    const Method* result = nullptr;
    CHECK(!metadata::resolve_method(image, "Local", name, "i32(i32,i32)", result));
    return *result;
}

struct Row {
    int32_t args[2];
    std::string expected[5];
};

struct Trace : aot::WidePlan {
    Trace(const vm::WideBridge& body, const aot::WidePackage& package, bool interpret = false)
        : WidePlan(body, package, interpret), caller(*body.program().functions.front().method),
          dependency(*body.program().functions.at(1).image) {}

    const Method& caller;
    const Image& dependency;
    unsigned hits = 0, frames = 0, calls = 0;

    interp::Options observe() {
        hits = frames = calls = 0;
        on_aot = [](aot::Trace* base, uint32_t token) noexcept {
            auto& trace = *static_cast<Trace*>(base);
            CHECK(token == trace.caller.token && !trace.hits && trace.frames == 1);
            ++trace.hits;
        };
        interp::Options options;
        options.on_enter = [](void* user, const Method& method, uint32_t depth) noexcept {
            auto& trace = *static_cast<Trace*>(static_cast<aot::Trace*>(user));
            if (depth == 1) CHECK(!trace.frames && &method == &trace.caller);
            else CHECK(&method == &trace.dependency.methods.at((method.token & 0xffffffu) - 1));
            ++trace.frames;
        };
        options.on_call = [](void* user, const Method& source, const ir::Instruction& call,
                             const Method& target) noexcept {
            auto& trace = *static_cast<Trace*>(static_cast<aot::Trace*>(user));
            CHECK(&target == &trace.dependency.methods.at((target.token & 0xffffffu) - 1));
            CHECK(&source == &trace.caller ? call.immediate >> 24 == 10 : call.immediate == target.token);
            ++trace.calls;
        };
        return options;
    }
};

void equal(const interp::Result& actual, const interp::Result& expected) {
    CHECK(actual.status == expected.status && actual.value == expected.value);
    CHECK(actual.method == expected.method && actual.image == expected.image);
    CHECK(actual.il_offset == expected.il_offset && actual.steps == expected.steps);
    if (actual.status) CHECK(actual.reason && expected.reason && std::string(actual.reason) == expected.reason);
}

void denied(const std::vector<const Image*>& images, const Image& caller, const Method& method) {
    vm::ManagedCalls scope(images);
    try {
        (void)scope.compile_wide_bridge(caller, method);
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 5 && error.image && error.reason);
    }
}

void negative(const vm::WideBridge& body, const aot::WidePackage& package, const int32_t* args) {
    const auto& graph = body.program();
    const auto& caller = *graph.functions.front().image;
    const auto& method = *graph.functions.front().method;
    const auto& dependency = *graph.functions[1].image;
    const auto expected = interp::execute(graph, args, 2);
    CHECK(method.name == "WidePair" && package.caller.methods.front().token == method.token);
    denied({&caller}, caller, method);
    denied({&caller, &dependency, &dependency}, caller, method);
    denied({&caller, &caller}, caller, method);
    for (const char* name : {"Top", "Linked", "NarrowFirst", "WideLinked", "WideFirst", "RemoteFirst",
                             "NeedsInitialization", "Constructed"})
        denied({&caller, &dependency}, caller, resolve(caller, name));

    // Reload real PE variants. A matching RID and arity do not permit a
    // changed version, private method or signed/unsigned slot substitution.
    const auto& target = *graph.functions[1].method;
    const metadata::PeView pe(dependency.bytes);
    const metadata::Tables tables(pe);
    CHECK(target.name == "Multiply" && target.signature == "i64(i64,i64)");
    for (unsigned change = 0; change < 5; ++change) {
        auto bytes = dependency.bytes;
        if (change == 0) bytes.at(tables.offset(32, 1, 1)) ^= 1;
        else if (change == 1) {
            auto& flags = bytes.at(tables.offset(6, target.token & 0xffffffu, 2));
            flags = static_cast<uint8_t>((flags & ~7u) | 1u);
        } else {
            auto& slot = bytes.at(target.signature_offset + change);
            CHECK(slot == 0x0a);
            slot = 0x0b;
        }
        const auto altered = metadata::parse_image(bytes.data(), bytes.size());
        denied({&caller, &altered}, caller, method);
    }

    for (unsigned change = 0; change < 10; ++change) {
        auto bad = package;
        auto& entry = bad.caller.methods.front();
        auto call = std::find_if(entry.code.begin(), entry.code.end(),
                                 [](const auto& ins) { return ins.op == ir::Op::Call; });
        CHECK(call != entry.code.end());
        switch (change) {
        case 0: bad.caller.sha256[0] ^= 1; break;
        case 1: bad.dependency[0] ^= 1; break;
        case 2: ++bad.version; break;
        case 3: bad.caller.stable_calls = false; break;
        case 4: ++bad.bindings[0][0]; break;
        case 5: ++call->target; break;
        case 6: ++call->immediate; break;
        case 7: ++bad.caller.pointer_bits; break;
        case 8: bad.caller.methods.back().token = entry.token; break;
        case 9: bad.bindings.pop_back(); break;
        }
        Trace plan(body, bad);
        CHECK(!plan.root().entry);
        CHECK(plan.root().reason == (change == 8 ? aot::Reason::Ambiguous : aot::Reason::Incompatible));
        equal(plan.execute(args, 2, plan.observe()), expected);
        CHECK(!plan.hits && plan.frames == 2);
    }
    Trace selected(body, package);
    auto options = selected.observe();
    options.select = [](void*, const ir::Program&, uint32_t) -> interp::Entry { CHECK(false); return nullptr; };
    const auto rejected = selected.execute(args, 2, options);
    CHECK(rejected.status == 6 && rejected.steps == 0 && !selected.hits && !selected.frames);
    options.on_enter = nullptr;
    options.on_call = nullptr;
    equal(interp::execute(graph, args, 2, options), expected);
}

void changed_dependency(const Image& caller, const Image& dependency, const aot::WidePackage& package) {
    const auto seed = std::find_if(dependency.methods.begin(), dependency.methods.end(),
                                   [](const Method& method) { return method.name == "Seed"; });
    CHECK(seed != dependency.methods.end() && seed->il_size == 10);
    auto bytes = dependency.bytes;
    CHECK(bytes.at(seed->il_offset) == 0x21); // ldc.i8
    bytes.at(seed->il_offset + 6) ^= 1;
    const auto replacement = metadata::parse_image(bytes.data(), bytes.size());
    CHECK(dependency.mvid == replacement.mvid && dependency.sha256 != replacement.sha256);
    vm::ManagedCalls before({&caller, &dependency}), after({&replacement, &caller});
    const auto& root = resolve(caller, "RemoteSeed");
    const auto first = before.compile_wide_bridge(caller, root);
    const auto second = after.compile_wide_bridge(caller, root);
    Trace active(first, package), stale(second, package);
    const int32_t args[] = {9, 5};
    const auto original = active.execute(args, 2, active.observe());
    const auto current = stale.execute(args, 2, stale.observe());
    CHECK(!original.status && !current.status && original.value != current.value);
    CHECK(active.hits == 1 && !stale.hits && stale.root().reason == aot::Reason::Incompatible);
    equal(current, interp::execute(second.program(), args, 2));
}

void run(const Image& caller, const Image& dependency, const std::vector<Row>& rows) {
    const auto& package = aot::generated_wide();
    CHECK(package.caller.methods.size() == 5 && package.bindings.size() == 5);
    vm::ManagedCalls scope({&caller, &dependency});
    unsigned hits = 0, calls = 0, budgets = 0, overflows = 0, divisions = 0;
    constexpr const char* names[] = {"WidePair", "RemoteUnsigned", "RemoteDivide", "RemoteFold", "RemoteSeed"};
    for (unsigned i = 0; i < 5; ++i) {
        const auto& entry = resolve(caller, names[i]);
        const auto body = scope.compile_wide_bridge(caller, entry);
        const auto& graph = body.program();
        CHECK(graph.linked && graph.functions.front().image == &caller);
        CHECK(graph.functions.size() == (i < 3 ? 2u : 3u));
        if (!i) negative(body, package, rows.front().args);
        // Supplying only the caller package never authorizes linked execution.
        aot::Plan ordinary(caller, graph, package.caller);
        for (const auto& slot : ordinary.slots()) CHECK(!slot.entry && slot.reason == aot::Reason::Incompatible);
        Trace mixed(body, package), plain(body, package, true);
        CHECK(mixed.root().entry && mixed.root().reason == aot::Reason::Compiled);
        CHECK(!plain.root().entry && plain.root().reason == aot::Reason::InterpreterRequested);
        const auto copied = scope.compile_wide_bridge(caller, entry, ir::Optimization::CopyPropagation);
        const auto reduced = scope.compile_wide_bridge(caller, entry, ir::Optimization::RedundantConstants);
        for (const auto& row : rows) {
            const auto& value = row.expected[i];
            const bool overflow = value == "OverflowException", division = value == "DivideByZeroException";
            overflows += overflow;
            divisions += division;
            const auto reference = interp::execute(graph, row.args, 2, ordinary.options());
            if (overflow || division) {
                CHECK(reference.status == 6 && reference.image == &dependency && reference.reason);
                CHECK(reference.method == graph.functions[1].method && reference.value == 0);
                CHECK(std::string(reference.reason) == "System." + value);
            } else CHECK(!reference.status && reference.value == std::stoi(value));
            equal(interp::execute(copied.program(), row.args, 2), reference);
            equal(interp::execute(reduced.program(), row.args, 2), reference);
            equal(plain.execute(row.args, 2, plain.observe()), reference);
            equal(mixed.execute(row.args, 2, mixed.observe()), reference);
            CHECK(!plain.hits && mixed.hits == 1 && plain.frames == mixed.frames);
            CHECK(mixed.frames == graph.functions.size() && mixed.calls + 1 == mixed.frames);
            hits += mixed.hits;
            calls += mixed.calls;
            CHECK(reference.steps > 0 && reference.steps < 1000);
            for (uint64_t budget = 0; budget <= reference.steps; ++budget) {
                auto options = mixed.observe();
                options.budget = budget;
                const auto actual = mixed.execute(row.args, 2, options);
                interp::Options cap;
                cap.budget = budget;
                equal(actual, interp::execute(graph, row.args, 2, cap));
                CHECK(mixed.hits == 1);
                if (budget < reference.steps) CHECK(actual.status == 7 && actual.steps == budget);
                ++budgets;
            }
        }
        auto limit = mixed.observe();
        limit.max_depth = 1;
        const auto stopped = mixed.execute(rows.front().args, 2, limit);
        CHECK(stopped.status == 7 && stopped.method == &entry && stopped.image == &caller);
        CHECK(mixed.frames == 1 && mixed.hits == 1 && !mixed.calls);
    }
    changed_dependency(caller, dependency, package);
    CHECK(hits == 250 && calls == 350 && overflows == 56 && divisions == 10);
    std::printf("Two images, %u generated roots, %u interpreted calls, %u overflows, %u divide faults, %u budgets\n",
                hits, calls, overflows, divisions, budgets);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    std::ifstream data(argv[3]);
    std::vector<Row> rows;
    Row row{};
    while (data >> row.args[0] >> row.args[1] >> row.expected[0] >> row.expected[1] >>
           row.expected[2] >> row.expected[3] >> row.expected[4]) rows.push_back(row);
    CHECK(data.eof() && rows.size() == 50);
    run(load(argv[1]), load(argv[2]), rows);
    return 0;
}
