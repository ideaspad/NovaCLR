#include "aot/bridge.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <array>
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
    std::fprintf(stderr, "native wide helper check failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{input}, {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Row {
    int32_t args[2];
    std::array<std::string, 6> expected;
};

enum Target : unsigned { Signed, Unsigned, Divide, Seed, Shift, Fold, Reduce, Root };
constexpr unsigned bit(Target target) { return 1u << target; }
constexpr unsigned all = bit(Root) - 1;
constexpr unsigned some = bit(Signed) | bit(Divide) | bit(Shift) | bit(Fold);

struct Step {
    Target target;
    uint32_t depth;
};

const std::vector<Step> paths[] = {
    {{Root, 1}, {Signed, 2}},
    {{Root, 1}, {Unsigned, 2}},
    {{Root, 1}, {Divide, 2}},
    {{Root, 1}, {Fold, 2}, {Shift, 3}},
    {{Root, 1}, {Seed, 2}, {Signed, 2}},
    {{Root, 1}, {Seed, 2}, {Fold, 2}, {Shift, 3}, {Reduce, 2}, {Shift, 3}, {Divide, 3}}
};

using Methods = std::array<const Method*, Root + 1>;
Methods methods(const Image& image) {
    Methods result{};
    constexpr const char* names[] = {"Multiply", "Multiply", "Divide", "Seed", "Shift", "Fold", "Reduce"};
    for (unsigned i = 0; i < Root; ++i) {
        for (const auto& method : image.methods) {
            if (method.type != "Remote" || method.name != names[i]) continue;
            if (i == Signed && method.signature != "i64(i64,i64)") continue;
            if (i == Unsigned && method.signature != "u64(u64,u64)") continue;
            CHECK(!result[i]);
            result[i] = &method;
        }
        CHECK(result[i]);
    }
    return result;
}

void equal(const interp::Result& actual, const interp::Result& reference) {
    CHECK(actual.status == reference.status && actual.value == reference.value);
    CHECK(actual.method == reference.method && actual.image == reference.image);
    CHECK(actual.il_offset == reference.il_offset && actual.steps == reference.steps);
    if (actual.status) CHECK(actual.reason && reference.reason && std::string(actual.reason) == reference.reason);
}

struct Trace : aot::MixedWidePlan {
    using MixedWidePlan::MixedWidePlan;

    struct Event {
        const Method* method;
        uint32_t depth;
        bool generated;
    };
    Event events[8]{};
    unsigned frames = 0, calls = 0, roots = 0, helpers = 0;

    void hit(uint32_t token, bool root_frame) {
        CHECK(frames);
        auto& current = events[frames - 1];
        CHECK(!current.generated && current.method->token == token && root_frame == (current.depth == 1));
        current.generated = true;
        if (root_frame) ++roots;
        else ++helpers;
    }

    interp::Options observe() {
        frames = calls = roots = helpers = 0;
        // Only the functions in the generated translation unit may mark a
        // native entry. Frame and call events include both execution modes.
        on_aot = [](aot::Trace* base, uint32_t token) noexcept {
            static_cast<Trace*>(base)->hit(token, true);
        };
        on_helper_aot = [](aot::MixedWidePlan* plan, uint32_t token) noexcept {
            static_cast<Trace*>(plan)->hit(token, false);
        };
        interp::Options options;
        options.on_enter = [](void* user, const Method& method, uint32_t depth) noexcept {
            auto& trace = *static_cast<Trace*>(static_cast<aot::Trace*>(user));
            CHECK(trace.frames < std::size(trace.events) && trace.calls == trace.frames);
            trace.events[trace.frames++] = {&method, depth, false};
        };
        options.on_call = [](void* user, const Method& from, const ir::Instruction& ins,
                             const Method& target) noexcept {
            auto& trace = *static_cast<Trace*>(static_cast<aot::Trace*>(user));
            CHECK(trace.calls + 1 == trace.frames);
            CHECK(from.type == "Local" ? (ins.immediate >> 24) == 10 : ins.immediate == target.token);
            ++trace.calls;
        };
        return options;
    }

    void verify(const Methods& defs, unsigned index, unsigned mask, size_t length) const {
        CHECK(frames == length && length <= paths[index].size() && frames == calls + 1);
        for (unsigned i = 0; i < frames; ++i) {
            const auto step = paths[index][i];
            CHECK(events[i].method == defs[step.target] && events[i].depth == step.depth);
            CHECK(events[i].generated == bool(mask & bit(step.target)));
        }
    }
};

size_t index_of(const ir::Program& graph, const Method* method) {
    for (size_t i = 0; i < graph.functions.size(); ++i)
        if (graph.functions[i].method == method) return i;
    CHECK(false);
    return 0;
}

void negatives(const vm::WideBridge& body, const Methods& defs, unsigned available, const int32_t* args) {
    const auto& graph = body.program();
    const auto& package = aot::generated_mixed();
    const auto reference = interp::execute(graph, args, 2);
    CHECK(!reference.status);
    const auto fold = index_of(graph, defs[Fold]);
    for (unsigned change = 0; change < 17; ++change) {
        auto bad = package;
        auto& bridge = bad.bridge;
        const auto entry = std::find_if(bridge.caller.methods.begin(), bridge.caller.methods.end(),
                                        [&](const auto& m) { return m.token == defs[Root]->token; });
        auto& items = bad.helpers;
        const auto item = std::find_if(items.begin(), items.end(),
                                       [&](const auto& m) { return m.body.token == defs[Fold]->token; });
        CHECK(entry != bridge.caller.methods.end() && item != items.end());
        auto call = std::find_if(item->body.code.begin(), item->body.code.end(),
                                 [](const auto& op) { return op.op == ir::Op::Call; });
        CHECK(call != item->body.code.end() && call->target == defs[Shift]->token);
        switch (change) {
        case 0: ++bad.version; break;
        case 1: ++bridge.caller.sha256[0]; break;
        case 2: ++bridge.dependency[0]; break;
        case 3: ++bridge.bindings.at(entry - bridge.caller.methods.begin()).front(); break;
        case 4: bridge.caller.stable_calls = false; break;
        case 5: entry->entry = nullptr; break;
        case 6: item->entry = nullptr; break;
        case 7: item->body.entry = entry->entry; break;
        case 8: ++item->signature.at(2); break;
        case 9: ++item->stack_capacity; break;
        case 10: ++item->high_words; break;
        case 11: ++call->target; break;
        case 12: ++call->immediate; break;
        case 13: item->body.name += "_other"; break;
        case 14: items.push_back(*item); break;
        case 15: items.erase(item); break;
        case 16: {
            const auto other = std::find_if(items.begin(), items.end(),
                                            [&](const auto& m) { return m.body.token == defs[Shift]->token; });
            CHECK(other != items.end());
            item->entry = other->entry;
            break;
        }
        }
        Trace plan(body, bad);
        const auto expected = change < 5 ? 0u : change == 5 ? available : (bit(Root) | (available & ~bit(Fold)));
        if (change != 5) {
            const auto reason = change == 14 ? aot::Reason::Ambiguous :
                                change == 15 ? aot::Reason::Missing : aot::Reason::Incompatible;
            CHECK(plan.helper_reason(fold) == reason);
        }
        equal(plan.execute(args, 2, plan.observe()), reference);
        plan.verify(defs, 5, expected, paths[5].size());
    }
    Trace plan(body, package);
    auto options = plan.observe();
    options.select = [](void*, const ir::Program&, uint32_t) -> interp::Entry { CHECK(false); return nullptr; };
    CHECK(plan.execute(args, 2, options).status == 6 && !plan.frames);
    options = plan.observe();
    int foreign = 0;
    options.user = &foreign;
    CHECK(plan.execute(args, 2, options).status == 2 && !plan.frames);
    CHECK(plan.execute(args, 1, plan.observe()).status == 2 && !plan.frames);

    // A backend recording a fault and then incorrectly reporting success
    // must neither publish its words nor trigger an interpreted retry.
    // This injected probe is separate from all generated hit totals.
    auto broken = package;
    const aot::WideCode fault{defs[Shift]->token, [](interp::Frame& frame, int32_t& high) -> int32_t {
        frame.value = 123;
        high = 456;
        frame.fail(6, "injected helper fault");
        return 0;
    }};
    for (auto& item : broken.helpers)
        if (item.body.token == fault.token) item.entry = &fault;
    Trace probe(body, broken);
    const auto stopped = probe.execute(args, 2, probe.observe());
    CHECK(stopped.status == 6 && !stopped.value && stopped.method == defs[Shift]);
    CHECK(stopped.reason && std::string(stopped.reason) == "injected helper fault");
    probe.verify(defs, 5, bit(Root) | (available & ~bit(Shift)), 4);
}

void exercise(const Image& image, const Image& dependency, const std::vector<Row>& rows, unsigned available) {
    const auto& package = aot::generated_mixed();
    CHECK(package.bridge.caller.methods.size() == 6);
    CHECK(package.helpers.size() == (available == all ? 7u : 4u));
    constexpr const char* names[] = {"WidePair", "RemoteUnsigned", "RemoteDivide",
                                     "RemoteFold", "RemoteSeed", "RemoteCascade"};
    auto defs = methods(dependency);
    vm::ManagedCalls scope({&image, &dependency});
    unsigned roots = 0, hits = 0, interpreted = 0, budgets = 0, overflows = 0, divisions = 0;
    for (unsigned index = 0; index < std::size(names); ++index) {
        CHECK(!metadata::resolve_method(image, "Local", names[index], "i32(i32,i32)", defs[Root]));
        const auto body = scope.compile_wide_bridge(image, *defs[Root]);
        const auto& graph = body.program();
        CHECK(graph.linked && graph.functions[0].image == &image);
        if (index == 5) negatives(body, defs, available, rows[2].args);
        aot::Plan ordinary(image, graph, package.bridge.caller);
        for (const auto& slot : ordinary.slots()) CHECK(!slot.entry);
        // Include generated callers of interpreted helpers and interpreted
        // callers of generated helpers within the dependency itself.
        for (unsigned allowed : {all, 0u, 0x55u, 0x2au}) {
            std::vector<uint32_t> disabled;
            for (unsigned i = 0; i < Root; ++i)
                if (!(allowed & (1u << i))) disabled.push_back(defs[i]->token);
            for (const bool interpret_root : {false, true}) {
                Trace plan(body, package, interpret_root, disabled);
                const unsigned mask = (allowed & available) | (interpret_root ? 0u : bit(Root));
                CHECK(bool(plan.root().entry) == !interpret_root);
                for (size_t i = 1; i < graph.functions.size(); ++i) {
                    const auto& fn = graph.functions[i];
                    CHECK(fn.image == &dependency && fn.wide_signature() && !aot::supports_frame(fn));
                    const auto where = std::find(defs.begin(), defs.end(), fn.method);
                    CHECK(where != defs.end());
                    const auto flag = 1u << (where - defs.begin());
                    const auto expected = !(allowed & flag) ? aot::Reason::InterpreterRequested :
                                          available & flag ? aot::Reason::Compiled : aot::Reason::Missing;
                    CHECK(plan.helper_reason(i) == expected);
                }
                for (const auto& row : rows) {
                    const auto& value = row.expected[index];
                    const bool overflow = value == "OverflowException";
                    const bool division = value == "DivideByZeroException";
                    const auto reference = interp::execute(graph, row.args, 2, ordinary.options());
                    if (overflow || division) {
                        CHECK(reference.status == 6 && reference.image == &dependency);
                        CHECK(reference.reason && std::string(reference.reason) == "System." + value);
                        CHECK(reference.method == defs[paths[index].back().target]);
                    } else CHECK(!reference.status && reference.value == std::stoi(value));
                    equal(plan.execute(row.args, 2, plan.observe()), reference);
                    plan.verify(defs, index, mask, paths[index].size());
                    if (allowed != all || interpret_root) continue;
                    roots += plan.roots;
                    hits += plan.helpers;
                    interpreted += plan.calls - plan.helpers;
                    overflows += overflow;
                    divisions += division;
                    CHECK(reference.steps && reference.steps < 1000);
                    for (uint64_t budget = 0; budget <= reference.steps; ++budget) {
                        interp::Options cap;
                        cap.budget = budget;
                        auto options = plan.observe();
                        options.budget = budget;
                        const auto actual = plan.execute(row.args, 2, options);
                        equal(actual, interp::execute(graph, row.args, 2, cap));
                        plan.verify(defs, index, mask, plan.frames);
                        if (budget < reference.steps) CHECK(actual.status == 7 && actual.steps == budget);
                        ++budgets;
                    }
                }
                for (unsigned depth = 1; depth < (index == 3 || index == 5 ? 3u : 2u); ++depth) {
                    interp::Options cap;
                    cap.max_depth = depth;
                    auto options = plan.observe();
                    options.max_depth = depth;
                    const auto actual = plan.execute(rows[2].args, 2, options);
                    equal(actual, interp::execute(graph, rows[2].args, 2, cap));
                    CHECK(actual.status == 7);
                    plan.verify(defs, index, mask, plan.frames);
                }
            }
        }
    }
    CHECK(roots == 300 && hits + interpreted == 650 && overflows == 56 && divisions == 20);
    CHECK(hits == (available == all ? 650u : 450u));
    std::printf("Generated roots %u, generated helpers %u, interpreted helpers %u, "
                "%u overflows, %u divide faults, %u budgets, 8 plans\n",
                roots, hits, interpreted, overflows, divisions, budgets);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 5);
    const std::string mode = argv[4];
    CHECK(mode == "all" || mode == "some");
    std::ifstream input(argv[3]);
    std::vector<Row> rows;
    Row row{};
    while (input >> row.args[0] >> row.args[1]) {
        for (auto& value : row.expected) CHECK(bool(input >> value));
        rows.push_back(row);
    }
    CHECK(input.eof() && rows.size() == 50);
    exercise(load(argv[1]), load(argv[2]), rows, mode == "all" ? all : some);
    return 0;
}
