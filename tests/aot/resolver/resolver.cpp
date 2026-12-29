#include "aot/bridge.h"
#include "host/invoke.h"
#include "novaclr.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
constexpr int32_t untouched = 0x12345678;

void require(bool condition, int line) {
    if (condition) return;
    char reason[1024]{};
    uint32_t size = 0;
    novaclr_diagnostic(reason, sizeof reason, &size);
    std::fprintf(stderr, "resolver check failed at line %d (%s)\n", line, reason);
    std::exit(1);
}
#define CHECK(expr) require((expr), __LINE__)

uint64_t load(uint64_t context, const char* path) {
    std::ifstream stream(path, std::ios::binary);
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>{stream}, {}};
    uint64_t assembly = 0;
    CHECK(!data.empty() && data.size() <= UINT32_MAX);
    CHECK(!novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &assembly));
    return assembly;
}

uint64_t resolve(uint64_t context, uint64_t assembly, const char* name) {
    uint64_t method = 0;
    CHECK(!novaclr_resolve(context, assembly, "Local", name, "i32(i32,i32)", &method));
    return method;
}

struct Row {
    int32_t args[2];
    std::string top;
    int32_t pulse;
    int32_t linked;
    std::string wide[7];
};

std::vector<Row> oracle(const char* path) {
    std::ifstream in(path);
    std::vector<Row> rows;
    Row row{};
    while (in >> row.args[0] >> row.args[1] >> row.top >> row.pulse >> row.linked >>
           row.wide[0] >> row.wide[1] >> row.wide[2] >> row.wide[3] >> row.wide[4] >>
           row.wide[5] >> row.wide[6]) {
        rows.push_back(row);
    }
    CHECK(in.eof() && rows.size() == 50);
    return rows;
}

// Compile through the same cache boundary as the host. A typed fallback
// cannot honor these callbacks and must not masquerade as a scalar graph.
const ir::Program& prepare(uint64_t context, uint64_t method, unsigned frames, int32_t expected) {
    CHECK(!host::cached_program(method));
    unsigned entries = 0;
    interp::Options options;
    options.user = &entries;
    options.on_enter = [](void* user, const metadata::Method&, uint32_t) noexcept {
        ++*static_cast<unsigned*>(user);
    };
    const int32_t args[] = {255, 1};
    int32_t result = untouched;
    CHECK(!host::invoke(context, method, args, 2, &result, options));
    const auto* program = host::cached_program(method);
    CHECK(program && entries == frames && result == expected);
    CHECK(program->functions.size() == frames);
    return *program;
}

struct TracePlan : aot::Plan {
    using Plan::Plan;
    unsigned frames = 0;
    unsigned hits = 0;
    uint32_t current_depth = 0;
    uint32_t last = 0;

    interp::Options observe() {
        frames = hits = current_depth = last = 0;
        on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
            auto& plan = *static_cast<TracePlan*>(trace);
            CHECK(plan.last == token);
            plan.last = 0;
            ++plan.hits;
        };
        auto result = options();
        result.on_enter = [](void* user, const metadata::Method& method, uint32_t depth) noexcept {
            auto& plan = *static_cast<TracePlan*>(static_cast<aot::Trace*>(user));
            if (depth == 1) plan.current_depth = 0;
            ++plan.frames;
            CHECK(++plan.current_depth == depth);
            plan.last = method.token;
        };
        return result;
    }
};

unsigned compare_budgets(TracePlan& plan, const ir::Program& program, const int32_t* args,
                         const char* overflow_method = nullptr) {
    const auto full = interp::execute(program, args, 2);
    CHECK(full.steps > 0 && full.steps < 1000);
    if (full.status) {
        CHECK(full.status == 6 && full.method && full.method->name == (overflow_method ? overflow_method : "Divide"));
        CHECK(full.reason && std::string(full.reason) ==
              (overflow_method ? "System.OverflowException" : "System.DivideByZeroException"));
    }
    for (uint64_t budget = 0; budget <= full.steps; ++budget) {
        interp::Options reference;
        reference.budget = budget;
        const auto baseline = interp::execute(program, args, 2, reference);
        auto options = plan.observe();
        options.budget = budget;
        const auto actual = interp::execute(program, args, 2, options);
        CHECK(actual.status == baseline.status && actual.steps == baseline.steps);
        CHECK(actual.method == baseline.method && actual.image == baseline.image);
        CHECK(actual.value == baseline.value && actual.il_offset == baseline.il_offset);
        unsigned expected_hits = 0;
        for (unsigned i = 0; i < plan.frames; ++i) expected_hits += plan.slots().at(i).entry != nullptr;
        CHECK(plan.hits == expected_hits);
        if (actual.status) {
            CHECK(actual.reason && baseline.reason && std::string(actual.reason) == baseline.reason);
        }
        if (budget < full.steps) CHECK(actual.status == 7 && actual.steps == budget);
    }
    return static_cast<unsigned>(full.steps + 1);
}

void check_batch(uint64_t context, uint64_t method, TracePlan& plan) {
    int32_t args[] = {255, 1, 127, 0, -1, 7};
    int32_t values[] = {untouched, untouched, untouched};
    CHECK(host::invoke_batch(context, method, args, 2, 3, values, plan.observe()) == 6);
    CHECK(plan.frames == 8 && plan.hits == 4);
    for (auto value : values) CHECK(value == untouched);
    char reason[1024]{};
    uint32_t size = 0;
    CHECK(!novaclr_diagnostic(reason, sizeof reason, &size));
    const std::string diagnostic(reason);
    CHECK(diagnostic.find("row=1 ") != std::string::npos);
    CHECK(diagnostic.find("Local.dll!Local.Divide") != std::string::npos);
    args[3] = 2;
    CHECK(!host::invoke_batch(context, method, args, 2, 3, values, plan.observe()));
    CHECK(plan.frames == 12 && plan.hits == 6);
    CHECK(values[0] == -18 && values[1] == 46 && values[2] == 19);
    for (uint32_t depth = 1; depth < 4; ++depth) {
        auto options = plan.observe();
        options.max_depth = depth;
        int32_t value = untouched;
        CHECK(host::invoke(context, method, args, 2, &value, options) == 7);
        CHECK(plan.frames == depth && plan.hits == (depth + 1) / 2 && value == untouched);
    }
}

void check_local(uint64_t context, uint64_t top, uint64_t pulse, const std::vector<Row>& rows) {
    const auto& chain = prepare(context, top, 4, -18);
    const auto& loop = prepare(context, pulse, 1, 7913);
    CHECK(!chain.linked && !loop.linked && !loop.functions[0].method->locals_i32);
    const auto& image = *chain.functions[0].image;
    CHECK(loop.functions[0].image == &image);
    CHECK(chain.functions[2].method->narrow_scalar && chain.functions[2].method->name == "Clip");
    const auto& package = aot::generated();
    CHECK(package.methods.size() == 8);
    TracePlan alternating(image, chain, package);
    TracePlan inner(image, chain, package, {chain.functions[0].method->token});
    TracePlan local(image, loop, package);
    using aot::Reason;
    CHECK(alternating.slots()[0].reason == Reason::Compiled);
    CHECK(alternating.slots()[1].reason == Reason::Missing);
    CHECK(alternating.slots()[2].reason == Reason::Compiled);
    CHECK(alternating.slots()[3].reason == Reason::Missing);
    CHECK(inner.slots()[0].reason == Reason::InterpreterRequested);
    CHECK(inner.slots()[2].reason == Reason::Compiled);
    CHECK(local.slots()[0].reason == Reason::Compiled);

    unsigned hits = 0, frames = 0, exceptions = 0, budgets = 0;
    for (const auto& row : rows) {
        const bool divide = row.top == "DivideByZeroException";
        if (divide) ++exceptions;
        const int32_t expected = divide ? untouched : std::stoi(row.top);
        int32_t plain = untouched;
        CHECK(novaclr_invoke_i32(context, top, row.args, 2, &plain) == (divide ? 6 : 0));
        CHECK(plain == expected);
        for (auto* plan : {&alternating, &inner}) {
            int32_t value = untouched;
            CHECK(host::invoke(context, top, row.args, 2, &value, plan->observe()) == (divide ? 6 : 0));
            CHECK(value == expected && plan->frames == 4);
            CHECK(plan->hits == (plan == &alternating ? 2u : 1u));
            hits += plan->hits;
            frames += plan->frames;
        }
        int32_t value = untouched;
        CHECK(!host::invoke(context, pulse, row.args, 2, &value, local.observe()));
        CHECK(value == row.pulse && local.frames == 1 && local.hits == 1);
        hits += local.hits;
        frames += local.frames;
        budgets += compare_budgets(alternating, chain, row.args);
        budgets += compare_budgets(local, loop, row.args);
    }
    CHECK(exceptions == 10 && hits == 200 && frames == 450);
    check_batch(context, top, alternating);
    std::printf("Local 50 rows, %u frames, %u generated hits, %u divide inputs, %u budgets, "
                "2 batches, 3 depth caps\n",
                frames, hits, exceptions, budgets);
}

void check_wide_rejections(const ir::Program& graph, TracePlan& plan) {
    const auto& helper = graph.functions.at(1);
    const auto& image = *helper.image;
    const auto& root = *graph.functions.front().method;
    const auto& product = *helper.method;
    CHECK(product.name == "Product" && !aot::supports_frame(helper));
    try {
        (void)ir::compile(image, product);
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 5 && error.token == product.token && error.il_offset == 0);
    }
    auto forged = graph;
    forged.functions[1].frame.result.kind = ir::stack::Kind::I32;
    const int32_t args[] = {-1, -1};
    const auto failed = interp::execute(forged, args, 2, plan.observe());
    CHECK(failed.status == 6 && !failed.steps && !plan.frames && !plan.hits);

    // Even an internal selector cannot supply a one-word generated entry
    // for this frame. No callee entry or fallback may follow the mismatch.
    auto forced = plan.observe();
    forced.select = [](void*, const ir::Program&, uint32_t index) -> interp::Entry {
        if (!index) return nullptr;
        return [](interp::Frame&) -> int32_t { CHECK(false); return 0; };
    };
    const auto denied = interp::execute(graph, args, 2, forced);
    CHECK(denied.status == 6 && denied.method == &product && denied.reason);
    CHECK(std::string(denied.reason) == "wide helper requires interpretation");
    CHECK(plan.frames == 1 && !plan.hits);

    // A full I8 to the left of the bad argument must not hide an I4
    // or a native int on the right. Keep the original image immutable.
    const auto& code = graph.functions.front().code;
    const auto found = std::find_if(code.begin(), code.end(), [](const auto& ins) { return ins.op == ir::Op::Call; });
    CHECK(found != code.end() && found->immediate == product.token && found->il_offset > 0);
    const auto& call = *found;
    constexpr uint8_t conversions[] = {0x00, 0xd3, 0xe0};
    for (uint8_t conversion : conversions) {
        auto bad = image;
        auto& input = bad.bytes.at(root.il_offset + call.il_offset - 1);
        CHECK(input == 0x6e);
        input = conversion;
        try {
            (void)ir::compile(bad, bad.methods.at((root.token & 0xffffffu) - 1));
            CHECK(false);
        } catch (const ir::Error& error) {
            CHECK(error.status == 5 && error.token == root.token && error.il_offset == call.il_offset);
            CHECK(std::string(error.reason) == "incompatible wide call argument");
        }
    }
    auto bad = image;
    auto& body = bad.methods.at((product.token & 0xffffffu) - 1);
    body.il_offset = bad.bytes.size();
    body.il_size = 3;
    bad.bytes.insert(bad.bytes.end(), {0x02, 0x69, 0x2a}); // ldarg.0, conv.i4, ret
    try {
        (void)ir::compile(bad, bad.methods.at((root.token & 0xffffffu) - 1));
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 5 && error.token == product.token && error.il_offset == 2);
        CHECK(std::string(error.reason) == "expected I8 return value");
    }
}

void check_wide_batch(uint64_t context, uint64_t handle, TracePlan& plan) {
    int32_t args[] = {255, 1, INT32_MAX, 2, -1, 2};
    int32_t values[] = {untouched, untouched, untouched};
    CHECK(host::invoke_batch(context, handle, args, 2, 3, values, plan.observe()) == 6);
    CHECK(plan.frames == 4 && plan.hits == 2);
    for (auto value : values) CHECK(value == untouched);
    char reason[1024]{};
    uint32_t size = 0;
    CHECK(!novaclr_diagnostic(reason, sizeof reason, &size));
    const std::string diagnostic(reason);
    CHECK(diagnostic.find("row=1 ") != std::string::npos);
    CHECK(diagnostic.find("System.OverflowException") != std::string::npos);
    CHECK(diagnostic.find("Local.dll!Local.Scale") != std::string::npos);
    args[3] = 1;
    CHECK(!host::invoke_batch(context, handle, args, 2, 3, values, plan.observe()));
    CHECK(plan.frames == 6 && plan.hits == 3);
    CHECK(values[0] == 255 && values[1] == INT32_MAX && values[2] == -2);
}

void check_local_wide(uint64_t context, uint64_t assembly, const std::vector<Row>& rows) {
    struct Case {
        const char* root;
        const char* helper;
        unsigned column;
        unsigned frames;
        unsigned hits;
        unsigned overflows;
    };
    unsigned total = 0, generated = 0, faults = 0, budgets = 0;
    for (const auto& test : {Case{"WideInt", "Scale", 1, 2, 1, 4},
                             Case{"WideChain", "Mix", 3, 3, 2, 0},
                             Case{"WideUnsigned", "Product", 4, 2, 1, 16},
                             Case{"WideFold", "Fold", 5, 4, 1, 0},
                             Case{"WidePositive", "Positive", 6, 2, 1, 15}}) {
        const auto handle = resolve(context, assembly, test.root);
        const auto& warm = rows.at(32);
        CHECK(warm.args[0] == 255 && warm.args[1] == 1);
        const auto& graph = prepare(context, handle, test.frames, std::stoi(warm.wide[test.column]));
        const auto& image = *graph.functions.front().image;
        const auto& entry = *graph.functions.front().method;
        CHECK(!graph.linked && graph.functions.at(1).method->name == test.helper);
        TracePlan mixed(image, graph, aot::generated());
        TracePlan inner(image, graph, aot::generated(), {entry.token});
        CHECK(mixed.slots().front().reason == aot::Reason::Compiled);
        CHECK(inner.slots().front().reason == aot::Reason::InterpreterRequested);
        for (size_t i = 1; i < graph.functions.size(); ++i) {
            const auto& fn = graph.functions[i];
            if (fn.method->name == "Pulse") {
                CHECK(mixed.slots()[i].reason == aot::Reason::Compiled);
            } else {
                CHECK(fn.wide_signature() && ir::is_valid_frame(fn) && !aot::supports_frame(fn));
                CHECK(!mixed.slots()[i].entry && mixed.slots()[i].reason == aot::Reason::Missing);
            }
        }
        if (test.column == 1) check_wide_batch(context, handle, mixed);
        if (test.column == 4) check_wide_rejections(graph, mixed);
        const auto copied = ir::compile(image, entry, ir::Optimization::CopyPropagation);
        const auto reduced = ir::compile(image, entry, ir::Optimization::RedundantConstants);
        unsigned overflows = 0;
        for (const auto& row : rows) {
            const auto& expected = row.wide[test.column];
            const bool overflow = expected == "OverflowException";
            const int32_t status = overflow ? 6 : 0;
            const int32_t value = overflow ? untouched : std::stoi(expected);
            overflows += overflow;
            int32_t plain = untouched;
            CHECK(novaclr_invoke_i32(context, handle, row.args, 2, &plain) == status && plain == value);
            for (auto* plan : {&inner, &mixed}) {
                int32_t observed = untouched;
                CHECK(host::invoke(context, handle, row.args, 2, &observed, plan->observe()) == status);
                CHECK(observed == value && plan->frames == test.frames);
                CHECK(plan->hits == test.hits - (plan == &inner ? 1u : 0u));
                generated += plan->hits;
                total += plan->frames;
            }
            const auto baseline = interp::execute(graph, row.args, 2);
            CHECK(baseline.status == status && (overflow || baseline.value == value));
            for (const auto* program : {&copied, &reduced}) {
                const auto result = interp::execute(*program, row.args, 2);
                CHECK(result.status == baseline.status && result.value == baseline.value);
                CHECK(result.steps == baseline.steps && result.method == baseline.method &&
                      result.il_offset == baseline.il_offset && result.image == baseline.image);
            }
            budgets += compare_budgets(mixed, graph, row.args, test.helper);
        }
        CHECK(overflows == test.overflows);
        faults += overflows;
        for (unsigned depth = 1; depth < test.frames; ++depth) {
            auto options = mixed.observe();
            options.max_depth = depth;
            int32_t value = untouched;
            CHECK(host::invoke(context, handle, warm.args, 2, &value, options) == 7);
            CHECK(value == untouched && mixed.frames == depth && mixed.hits == 1);
        }
    }
    std::printf("Local wide 250 rows, %u frames, %u generated hits, %u overflows, %u budgets\n",
                total, generated, faults, budgets);
}

void check_wide(uint64_t context, uint64_t assembly, const std::vector<Row>& rows) {
    const auto external = resolve(context, assembly, "WideLinked");
    const auto& graph = prepare(context, external, 2, 0);
    const auto& image = *graph.functions.front().image;
    CHECK(graph.linked && graph.functions[1].image != &image);
    CHECK(graph.functions[1].method->name == "Combine" && graph.functions[1].frame.argument_count == 2);
    TracePlan plan(image, graph, aot::generated());
    for (const auto& slot : plan.slots()) CHECK(slot.reason == aot::Reason::Incompatible && !slot.entry);

    // The linked scalar graph may keep an I8 below a pair of I4 arguments.
    // Cross-image I8 parameters belong to the typed interpreter. Neither route
    // may enter a generated body, even when MethodDef tokens coincide.
    const uint64_t methods[] = {external, resolve(context, assembly, "WidePair")};
    unsigned faults[2]{};
    for (const auto& row : rows) {
        for (unsigned i = 0; i < 2; ++i) {
            const auto& expected = row.wide[i * 2];
            const bool overflow = expected == "OverflowException";
            const int32_t status = overflow ? 6 : 0;
            const int32_t value = overflow ? untouched : std::stoi(expected);
            int32_t result = untouched;
            CHECK(novaclr_invoke_i32(context, methods[i], row.args, 2, &result) == status);
            CHECK(result == value);
            if (overflow) {
                ++faults[i];
                char diagnostic[1024]{};
                uint32_t size = 0;
                CHECK(!novaclr_diagnostic(diagnostic, sizeof diagnostic, &size));
                CHECK(std::string(diagnostic).find("System.OverflowException") != std::string::npos);
            }
            result = untouched;
            const auto observed = host::invoke(context, methods[i], row.args, 2, &result, plan.observe());
            CHECK(!plan.hits);
            if (!i) {
                CHECK(observed == status && result == value && plan.frames == 2);
            } else {
                CHECK(observed == 5 && result == untouched && !plan.frames && !host::cached_program(methods[i]));
            }
        }
    }
    for (auto count : faults) CHECK(count && count < rows.size());
    std::printf("Wide calls: 100 linked interpreted frames, 50 typed results, 0 generated hits, "
                "overflows %u/%u\n", faults[0], faults[1]);
}

void check_linked(uint64_t context, uint64_t assembly, const std::vector<Row>& rows) {
    const auto linked = resolve(context, assembly, "Linked");
    const auto& graph = prepare(context, linked, 2, 269);
    const auto& image = *graph.functions[0].image;
    CHECK(graph.linked && graph.functions[1].image != &image);
    // Remote.Bump and Local.Top have the same MethodDef token in their own modules.
    CHECK(graph.functions[1].method->token == aot::generated().methods[0].token);
    TracePlan plan(image, graph, aot::generated());
    for (const auto& slot : plan.slots()) CHECK(slot.reason == aot::Reason::Incompatible && !slot.entry);
    for (const auto& row : rows) {
        int32_t result = untouched;
        CHECK(!host::invoke(context, linked, row.args, 2, &result, plan.observe()));
        CHECK(result == row.linked && plan.frames == 2 && !plan.hits);
    }

    // The earlier local-only restriction survives either discovery order.
    for (const char* name : {"NarrowFirst", "LinkedFirst", "MixedLocals", "WideFirst", "RemoteFirst"}) {
        const auto method = resolve(context, assembly, name);
        const int32_t args[] = {42, 2};
        int32_t value = untouched;
        CHECK(host::invoke(context, method, args, 2, &value, plan.observe()) == 5);
        CHECK(value == untouched && !plan.hits && !plan.frames && !host::cached_program(method));
    }

    const auto& top = image.methods.front();
    CHECK(top.name == "Top");
    ir::Linker linker;
    linker.resolve = [](void*, const metadata::Image&, uint32_t, const metadata::MemberIdentity&,
                        const metadata::Image*&, const metadata::Method*&) { return int32_t{0}; };
    for (const bool optional : {false, true}) {
        linker.optional_resolver = optional;
        if (optional) {
            linker.initializer = [](void*, const metadata::Image&, const metadata::Method&)
                -> const metadata::Method* { return nullptr; };
        }
        try {
            (void)ir::compile_linked(image, top, linker);
            CHECK(false);
        } catch (const ir::Error& error) {
            CHECK(error.status == 5 && error.image == &image && error.reason);
            CHECK(std::string(error.reason) == "unsupported call signature");
        }
    }
    std::puts("Linked 50 rows, 100 interpreted frames, 0 generated hits, 7 rejected graphs");
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto rows = oracle(argv[3]);
    uint64_t context = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    const auto assembly = load(context, argv[1]);
    const auto top = resolve(context, assembly, "Top");
    const auto pulse = resolve(context, assembly, "Pulse");
    uint64_t denied = 123;
    CHECK(novaclr_resolve(context, assembly, "Local", "Clip", "i8(u8,i32)", &denied) == 5);
    CHECK(denied == 123);
    CHECK(novaclr_resolve(context, assembly, "Local", "Scale", "i64(i64,i32)", &denied) == 5);
    CHECK(denied == 123);
    check_local(context, top, pulse, rows);
    check_local_wide(context, assembly, rows);
    // Loading another DLL invalidates the cache. Rebind the old handles,
    // discard the old plans and verify both backend directions again.
    load(context, argv[2]);
    check_local(context, top, pulse, rows);
    check_local_wide(context, assembly, rows);
    check_linked(context, assembly, rows);
    check_wide(context, assembly, rows);
    CHECK(!novaclr_destroy(context));
    return 0;
}
