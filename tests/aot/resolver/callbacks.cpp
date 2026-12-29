#include "aot/bridge.h"
#include "host/invoke.h"
#include "novaclr.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using metadata::Image;
using metadata::Method;

void check(bool passed, int line) {
    if (passed) return;
    std::fprintf(stderr, "wide callback check failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

struct Row {
    int32_t args[2];
    std::string expected;
};

unsigned index_of(const ir::Program& graph, const char* name) {
    for (unsigned i = 0; i < graph.functions.size(); ++i)
        if (graph.functions[i].method->name == name) return i;
    CHECK(false);
    return 0;
}

uint32_t token(const ir::Program& graph, const char* name) {
    return graph.functions[index_of(graph, name)].method->token;
}

void equal(const interp::Result& actual, const interp::Result& reference) {
    CHECK(actual.status == reference.status && actual.value == reference.value);
    CHECK(actual.method == reference.method && actual.image == reference.image);
    CHECK(actual.il_offset == reference.il_offset && actual.steps == reference.steps);
    if (reference.status) CHECK(actual.reason && reference.reason && std::string(actual.reason) == reference.reason);
}

struct Trace : aot::Plan {
    explicit Trace(aot::Plan plan) : Plan(std::move(plan)) {}

    struct Event {
        const Method* method;
        uint32_t depth;
        bool generated;
    };
    Event events[48]{};
    unsigned frames = 0, hits = 0, calls = 0;
    const Method* pending = nullptr;
    uint32_t next_depth = 0;

    interp::Options observe() {
        frames = hits = calls = 0;
        pending = nullptr;
        on_aot = [](aot::Trace* base, uint32_t token) noexcept {
            auto& trace = *static_cast<Trace*>(base);
            CHECK(trace.frames);
            auto& event = trace.events[trace.frames - 1];
            CHECK(!event.generated && event.method->token == token);
            event.generated = true;
            ++trace.hits;
        };
        auto result = options();
        result.on_safepoint = [](void* user, const Method& caller, const ir::Instruction& ins,
                                 uint32_t depth) noexcept {
            if (ins.op != ir::Op::Call) return;
            auto& trace = *static_cast<Trace*>(static_cast<aot::Trace*>(user));
            CHECK(!trace.pending);
            trace.pending = &caller;
            trace.next_depth = depth + 1;
        };
        result.on_call = [](void* user, const Method& caller, const ir::Instruction& ins,
                            const Method& target) noexcept {
            auto& trace = *static_cast<Trace*>(static_cast<aot::Trace*>(user));
            CHECK(trace.pending == &caller && ins.immediate == target.token);
            trace.pending = &target;
            ++trace.calls;
        };
        result.on_enter = [](void* user, const Method& method, uint32_t depth) noexcept {
            auto& trace = *static_cast<Trace*>(static_cast<aot::Trace*>(user));
            CHECK(trace.frames < std::size(trace.events));
            if (depth > 1) CHECK(trace.pending == &method && trace.next_depth == depth);
            else CHECK(!trace.pending);
            trace.pending = nullptr;
            trace.events[trace.frames++] = {&method, depth, false};
        };
        return result;
    }

    // Bits denote actual entry hits, never a count inferred from selected slots.
    void verify(const ir::Program& graph, unsigned mask, unsigned length) const {
        struct Step { const char* name; unsigned depth; unsigned bit; };
        constexpr Step path[] = {
            {"Tunnel", 1, 1}, {"Visit", 2, 0}, {"Relay", 3, 2}, {"Tail", 4, 0},
            {"Ratio", 5, 4}, {"Ratio", 5, 4}, {"Bias", 3, 8}, {"Relay", 3, 2},
            {"Tail", 4, 0}, {"Ratio", 5, 4}, {"Ratio", 5, 4}, {"Bias", 3, 8}, {"Plain", 2, 16}
        };
        CHECK(!pending && frames == length && length <= std::size(path) && frames == calls + 1);
        for (unsigned i = 0; i < length; ++i) {
            CHECK(events[i].method == graph.functions[index_of(graph, path[i].name)].method);
            CHECK(events[i].depth == path[i].depth && events[i].generated == bool(mask & path[i].bit));
        }
    }
};

void rejected(const ir::Program& graph, const Image& image, const std::vector<uint32_t>& tokens) {
    try {
        (void)aot::Plan::wide_callbacks(image, graph, aot::generated(), tokens);
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 5 && error.reason);
    }
}

void negatives(const ir::Program& graph, const int32_t* args) {
    const auto& image = *graph.functions.front().image;
    const auto relay = token(graph, "Relay"), ratio = token(graph, "Ratio");
    const auto reference = interp::execute(graph, args, 2);
    CHECK(!reference.status);
    for (const auto* name : {"Tunnel", "Plain", "Visit", "Tail"})
        rejected(graph, image, {relay, token(graph, name)});
    rejected(graph, image, {relay, relay});
    rejected(graph, image, {ratio, 0x0a000001u});
    rejected(graph, Image(image), {ratio});
    for (unsigned change = 0; change < 5; ++change) {
        auto other = graph;
        auto& fn = other.functions[index_of(other, "Visit")];
        auto call = std::find_if(fn.code.begin(), fn.code.end(), [](const auto& i) { return i.op == ir::Op::Call; });
        CHECK(call != fn.code.end() && call->immediate == relay);
        if (change == 0) other.linked = true;
        if (change == 1) call->target = UINT32_MAX;
        if (change == 2) call->immediate = ratio;
        if (change == 3) ++call->b;
        if (change == 4) ++fn.frame.stack_capacity;
        rejected(other, image, {relay});
    }
    // A disconnected second entry contains all the expected callbacks.
    // It cannot grant them to the first entry, which only performs I4 math.
    const auto& root = graph.functions.front();
    const auto& plain = graph.functions[index_of(graph, "Plain")];
    const std::vector<const Method*> roots{plain.method, root.method};
    const auto disconnected = ir::compile(image, roots);
    rejected(disconnected, image, {relay});
    CHECK(ir::wide_callback_indices(image, disconnected, 2, {relay, ratio}).size() == 2);
    for (unsigned change = 0; change < 7; ++change) {
        auto package = aot::generated();
        auto& items = package.methods;
        auto found = std::find_if(items.begin(), items.end(), [relay](const auto& item) { return item.token == relay; });
        CHECK(found != items.end());
        if (change == 0) package.sha256[0] ^= 1;
        if (change == 1) package.stable_calls = false;
        if (change == 2) found->entry = nullptr;
        if (change == 3) ++found->register_count;
        if (change == 4) items.push_back(*found);
        if (change == 5) items.erase(found);
        if (change == 6) {
            auto call = std::find_if(found->code.begin(), found->code.end(),
                                     [](const auto& ins) { return ins.op == ir::Op::Call; });
            CHECK(call != found->code.end() && call->immediate == token(graph, "Tail"));
            call->immediate = token(graph, "Visit");  // Same arity, different MethodDef and signedness.
        }
        Trace mixed(aot::Plan::wide_callbacks(image, graph, package, {relay, ratio}));
        const auto reason = change == 4 ? aot::Reason::Ambiguous :
                            change == 5 ? aot::Reason::Missing : aot::Reason::Incompatible;
        CHECK(mixed.slots()[index_of(graph, "Relay")].reason == reason);
        equal(interp::execute(graph, args, 2, mixed.observe()), reference);
        mixed.verify(graph, change < 2 ? 0 : 5, 13);
    }
}

void exercise(uint64_t context, uint64_t handle, const std::vector<Row>& rows) {
    constexpr int32_t untouched = 0x12345678;
    int32_t warm = untouched;
    CHECK(!novaclr_invoke_i32(context, handle, rows[2].args, 2, &warm) && warm == std::stoi(rows[2].expected));
    const auto* program = host::cached_program(handle);
    CHECK(program && !program->linked && program->functions.size() == 7);
    const auto& graph = *program;
    const auto& image = *graph.functions.front().image;
    const auto& entry = *graph.functions.front().method;
    const auto& package = aot::generated();
    CHECK(entry.name == "Tunnel" && package.methods.size() == 5);
    const auto relay = token(graph, "Relay"), ratio = token(graph, "Ratio"), bias = token(graph, "Bias");
    const auto copied = ir::compile(image, entry, ir::Optimization::CopyPropagation);
    const auto reduced = ir::compile(image, entry, ir::Optimization::RedundantConstants);
    negatives(graph, rows[2].args);
    Trace all(aot::Plan(image, graph, package)), inner(aot::Plan(image, graph, package, {entry.token}));
    std::vector<Trace> plans;
    for (unsigned mask = 0; mask < 8; ++mask) {
        std::vector<uint32_t> tokens;
        if (mask & 1) tokens.push_back(relay);
        if (mask & 2) tokens.push_back(ratio);
        if (mask & 4) tokens.push_back(bias);
        plans.emplace_back(aot::Plan::wide_callbacks(image, graph, package, tokens));
        const auto& slots = plans.back().slots();
        CHECK(slots.front().entry && slots[index_of(graph, "Plain")].reason == aot::Reason::InterpreterRequested);
        for (const auto* name : {"Visit", "Tail"}) CHECK(slots[index_of(graph, name)].reason == aot::Reason::Missing);
    }
    unsigned frames = 0, hits = 0, stopped = 0, budgets = 0;
    auto& mixed = plans[3];
    for (const auto& row : rows) {
        const auto reference = interp::execute(graph, row.args, 2);
        const bool failure = row.expected == "DivideByZeroException" || row.expected == "OverflowException";
        const auto expected = failure ? untouched : std::stoi(row.expected);
        if (failure) {
            CHECK(reference.status == 6 && reference.method && reference.method->name == "Ratio");
            CHECK(reference.image == &image && reference.reason);
            CHECK(std::string(reference.reason) == "System." + row.expected);
            ++stopped;
        } else CHECK(!reference.status && reference.value == expected);
        equal(interp::execute(copied, row.args, 2), reference);
        equal(interp::execute(reduced, row.args, 2), reference);
        int32_t value = untouched;
        CHECK(novaclr_invoke_i32(context, handle, row.args, 2, &value) == reference.status && value == expected);
        auto invoke = [&](Trace& plan, unsigned mask) {
            value = untouched;
            CHECK(host::invoke(context, handle, row.args, 2, &value, plan.observe()) == reference.status);
            CHECK(value == expected);
            plan.verify(graph, mask, failure ? 5 : 13);
            frames += plan.frames;
            hits += plan.hits;
        };
        invoke(all, 31);
        invoke(inner, 30);
        for (unsigned mask = 0; mask < 8; ++mask) invoke(plans[mask], 1 | (mask << 1));
        CHECK(reference.steps && reference.steps < 1000);
        for (uint64_t budget = 0; budget <= reference.steps; ++budget) {
            interp::Options cap;
            cap.budget = budget;
            const auto expected_result = interp::execute(graph, row.args, 2, cap);
            auto options = mixed.observe();
            options.budget = budget;
            equal(interp::execute(graph, row.args, 2, options), expected_result);
            mixed.verify(graph, 7, mixed.frames);
            if (budget < reference.steps) CHECK(expected_result.status == 7 && expected_result.steps == budget);
            ++budgets;
        }
    }
    CHECK(stopped == 11 && frames == 5620 && hits == 2532);
    for (unsigned depth = 1; depth < 5; ++depth) {
        auto options = mixed.observe();
        options.max_depth = depth;
        const auto actual = interp::execute(graph, rows[2].args, 2, options);
        interp::Options cap;
        cap.max_depth = depth;
        equal(actual, interp::execute(graph, rows[2].args, 2, cap));
        CHECK(actual.status == 7 && mixed.frames == depth);
        mixed.verify(graph, 7, depth);
    }
    int32_t batch[] = {255, 1, 127, 0, -1, 7};
    int32_t values[] = {untouched, untouched, untouched};
    CHECK(host::invoke_batch(context, handle, batch, 2, 3, values, mixed.observe()) == 6);
    CHECK(mixed.frames == 18 && mixed.hits == 10);
    for (const auto value : values) CHECK(value == untouched);
    batch[3] = 1;
    CHECK(!host::invoke_batch(context, handle, batch, 2, 3, values, mixed.observe()));
    CHECK(mixed.frames == 39 && mixed.hits == 21);
    for (unsigned i = 0; i < 3; ++i) CHECK(values[i] == interp::execute(graph, batch + 2 * i, 2).value);
    std::printf("Local callback 500 invocations, %u frames, %u generated hits, %u faults per plan, %u budgets\n",
                frames, hits, stopped, budgets);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    std::ifstream input(argv[3]);
    std::vector<Row> rows;
    Row row{};
    while (input >> row.args[0] >> row.args[1] >> row.expected) rows.push_back(row);
    CHECK(input.eof() && rows.size() == 50);
    uint64_t context = 0, assembly = 0, handle = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    for (unsigned i = 1; i <= 2; ++i) {
        std::ifstream stream(argv[i], std::ios::binary);
        const std::vector<uint8_t> data{std::istreambuf_iterator<char>{stream}, {}};
        CHECK(!data.empty() && data.size() <= UINT32_MAX);
        CHECK(!novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &assembly));
        if (i == 1) CHECK(!novaclr_resolve(context, assembly, "Local", "Tunnel", "i32(i32,i32)", &handle));
        CHECK(!host::cached_program(handle));
        exercise(context, handle, rows);
    }
    CHECK(!novaclr_destroy(context));
    return 0;
}
