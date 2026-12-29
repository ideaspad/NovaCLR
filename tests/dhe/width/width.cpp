#include "dhe/analyze.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::vm::routing;
using dhe::Analyzer;
using dhe::Dependency;
using dhe::Edge;
using metadata::Image;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

Image load(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> data(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(data.data(), data.size());
}

const metadata::Method& resolve(const Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    require(metadata::resolve_method(image, "Rules", name, "i32(i32)", method) == 0, name);
    return *method;
}

template<class F>
void rejected(std::string_view message, F prepare) {
    try {
        prepare();
    } catch (const Failure& error) {
        require(error.reason == message, error.reason);
        return;
    }
    throw std::runtime_error("expected a rejected operation");
}

void same(const interp::Result& actual, const interp::Result& expected) {
    require(actual.status == expected.status && actual.steps == expected.steps &&
            actual.il_offset == expected.il_offset && actual.value == expected.value,
            "status, result, steps or IL changed");
    if (actual.status) {
        require(actual.reason && expected.reason && std::string_view(actual.reason) == expected.reason &&
                actual.method && expected.method && actual.method->token == expected.method->token &&
                actual.image && expected.image && actual.image->sha256 == expected.image->sha256,
                "first failure identity changed");
    }
}

// Run only the checked, unmodified baseline here. Session below separately
// verifies the real startup, remapping, replacement and recovery sequence.
struct Probe : aot::Trace {
    std::array<uint32_t, 3> entered{};
    std::array<uint32_t, 3> compiled{};
    uint32_t depth = 0;
    uint32_t polls = 0;
    uint32_t calls = 0;
    bool ordered = true;
    uint32_t denied = 0;

    static Probe& get(void* user) {
        return *static_cast<Probe*>(static_cast<aot::Trace*>(user));
    }

    interp::Options options(bool select) {
        interp::Options result;
        result.user = static_cast<aot::Trace*>(this);
        result.on_enter = [](void* user, const metadata::Method& method, uint32_t level) noexcept {
            auto& p = get(user);
            if (++p.depth != level || p.depth > p.entered.size() || p.calls + 1 != level) {
                p.ordered = false;
                return;
            }
            p.entered[level - 1] = method.token;
        };
        result.on_safepoint = [](void* user, const metadata::Method& method,
                                const ir::Instruction& ins, uint32_t level) noexcept {
            auto& p = get(user);
            p.ordered = p.ordered && level == p.depth && level && level <= p.entered.size() &&
                         p.entered[level - 1] == method.token && p.polls == p.calls &&
                         ins.op == ir::Op::Call;
            ++p.polls;
        };
        result.on_call = [](void* user, const metadata::Method&, const ir::Instruction& ins,
                            const metadata::Method& callee) noexcept {
            auto& p = get(user);
            ++p.calls;
            p.ordered = p.ordered && p.calls == p.polls && ins.immediate == callee.token;
        };
        if (select) {
            result.select = [](void* user, const ir::Program& graph, uint32_t index) -> interp::Entry {
                const auto token = graph.functions[index].method->token;
                if (get(user).denied == token) {
                    return nullptr;
                }
                return aot::generated().methods.at(token - 0x06000001u).entry;
            };
            on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
                auto& p = get(trace);
                if (!p.depth || p.depth > p.entered.size() || p.compiled[p.depth - 1]) {
                    p.ordered = false;
                    return;
                }
                p.compiled[p.depth - 1] = token;
            };
        }
        return result;
    }
};

// A protocol test with synthetic entries, separate from the machine-edge
// observations. A stale success return may not clear an earlier error.
struct RecordedFailure {
    bool direct;
    bool resumed = false;

    static int32_t child(interp::Frame& frame) {
        if (!frame.step(0)) {
            return 7;
        }
        frame.fail(6, "test failure");
        frame.value = -42;
        return 0;
    }

    static int32_t caller(interp::Frame& frame) {
        auto& state = *static_cast<RecordedFailure*>(frame.user);
        if (!frame.step(0)) {
            return 7;
        }
        frame.regs[1] = frame.regs[0];
        if (!frame.step(1)) {
            return 7;
        }
        const auto status = state.direct ? frame.call_direct<child>(1) : frame.call(1);
        state.resumed = !status || frame.regs[1] != frame.regs[0];
        return status;
    }
};

void verify_recorded_failure(const ir::Program& graph) {
    const int32_t input = 10;
    for (const bool direct : {false, true}) {
        RecordedFailure state{direct};
        interp::Options options;
        options.user = &state;
        options.select = [](void*, const ir::Program&, uint32_t index) -> interp::Entry {
            return index == 0 ? RecordedFailure::caller : RecordedFailure::child;
        };
        const auto result = interp::execute(graph, &input, 1, options);
        require(!state.resumed && result.status == 6 && result.steps == 3 &&
                result.method == graph.functions.at(1).method && result.il_offset == 0 &&
                std::string_view(result.reason) == "test failure", "lost first failure");
    }
}

void verify_limits(const Image& image) {
    const auto& tick = resolve(image, "Tick");
    const auto graph = ir::compile(image, {&tick});
    verify_recorded_failure(graph);
    for (int32_t input : {0, 10, -10, INT32_MIN, INT32_MAX, 1'000'000'000, -1'000'000'000}) {
        const auto compare = [&](uint32_t depth, uint64_t budget) {
            Probe plain, compiled;
            auto a = plain.options(false);
            auto b = compiled.options(true);
            a.budget = b.budget = budget;
            a.max_depth = b.max_depth = depth;
            const auto expected = interp::execute(graph, &input, 1, a);
            const auto actual = interp::execute(graph, &input, 1, b);
            same(actual, expected);
            require(plain.ordered && compiled.ordered && compiled.entered == plain.entered &&
                    compiled.compiled == plain.entered && compiled.calls == plain.calls &&
                    compiled.polls == plain.polls, "call notification order changed");
        };
        const auto full = interp::execute(graph, &input, 1);
        for (uint64_t limit = 0; limit <= full.steps; ++limit) {
            compare(3, limit);
        }
        compare(1, full.steps);
        compare(2, full.steps);
    }
    if (!aot::generated().stable_calls) {
        Probe mismatch;
        mismatch.denied = resolve(image, "Damage").token;
        const int32_t input = 10;
        const auto failure = interp::execute(graph, &input, 1, mismatch.options(true));
        require(failure.status == 6 && failure.method == &tick && failure.il_offset == 1 &&
                failure.steps == 2 && mismatch.depth == 1 && !mismatch.calls && !mismatch.polls &&
                std::string_view(failure.reason) == "direct call target mismatch",
                "direct edge bypassed slot selection");
    }
}

void run(const Image& base, const Image& input, const std::vector<int32_t>& values,
         std::string_view variant, std::string_view mode, Session::Handle& previous) {
    const auto& package = aot::generated();
    const bool stable = mode == "stable";
    const bool changed = variant == "MULTIPLY" || variant == "REBIND";
    const bool rebind = variant == "REBIND";
    const auto b_tick = resolve(base, "Tick").token;
    const auto b_damage = resolve(base, "Damage").token;
    const auto b_armor = resolve(base, "Armor").token;
    const auto b_leaf = rebind ? resolve(base, "Other").token : b_armor;
    const auto& tick = resolve(input, "Tick");
    const auto damage = resolve(input, "Damage").token;
    const auto leaf = resolve(input, rebind ? "Other" : "Armor").token;
    require(package.stable_calls == stable && b_tick == 0x06000001u &&
            b_damage == b_tick + 1 && b_armor == b_tick + 2, "unexpected baseline");
    require((variant == "MOVE") == (tick.token != b_tick), "missing token move");
    if (rebind) {
        const auto& before = resolve(base, "Damage");
        const auto& after = resolve(input, "Damage");
        require(leaf == b_armor && before.token == after.token && before.il_size == after.il_size &&
                std::equal(base.bytes.data() + before.il_offset,
                           base.bytes.data() + before.il_offset + before.il_size,
                           input.bytes.data() + after.il_offset), "expected unchanged IL and a new target");
    }

    // The paired script checks final machine edges before launching this process.
    std::vector<Edge> edges;
    if (!stable) {
        const auto kind = mode == "inline" ? Dependency::Inline : Dependency::Direct;
        edges = {{b_tick, b_damage, kind, 1}, {b_damage, b_armor, Dependency::Direct, 23}};
        rejected("missing final dependency", [&] {
            Analyzer::analyze(package, base, input, {b_damage}, {edges.front()});
        });
    }
    const auto analyze = [&](const aot::Package& artifact) {
        return Analyzer::analyze(artifact, base, input, {b_damage}, edges);
    };
    auto wrong = package;
    wrong.pointer_bits = sizeof(void*) == 4 ? 64 : 32;
    rejected("baseline manifest", [&] { analyze(wrong); });
    wrong = package;
    auto& code = wrong.methods.at(1).code;
    require(code.at(3).op == ir::Op::NativeSize && code[3].il_offset == 4,
            "C# no longer emits the native shift mask");
    ++code[3].immediate;
    rejected("unverified baseline entry", [&] { analyze(wrong); });
    if (changed) {
        rejected("frozen body", [&] { Analyzer::analyze(package, base, input, {}, edges); });
    }

    const auto plan = analyze(package);
    const auto& routes = plan.routes();
    const auto cause = mode == "inline" ? Reason::Inline : Reason::Direct;
    require(routes.size() == 4 && routes[0].candidate_token == tick.token &&
            routes[1].candidate_token == damage && !routes[0].patchable && routes[1].patchable &&
            routes[0].decision.reason == (changed && !stable ? cause : Reason::Reuse) &&
            routes[1].decision.reason == (changed ? Reason::Changed : Reason::Reuse) &&
            routes[2].decision.reason == Reason::Reuse && routes[3].decision.reason == Reason::Reuse,
            "unexpected route");
    if (changed && !stable) {
        require(routes[0].decision.trigger == b_damage && routes[0].decision.il_offset == 1,
                "wrong direct invalidation cause");
    }

    Session current;
    wrong = package;
    wrong.methods.back().entry = nullptr;
    rejected("linked bridge", [&] { current.publish(plan, wrong, input, tick.token); });
    require(current.handle().expired(), "failed startup published a handle");
    current.publish(plan, package, input, tick.token);
    auto handle = current.handle();
    rejected("stale handle", [&] { current.invoke(previous, values.data(), 1); });
    rejected("publication closed", [&] { current.publish(plan, package, input, tick.token); });
    const auto graph = ir::compile(input, {&tick});
    for (const auto value : values) {
        const auto expected = interp::execute(graph, &value, 1);
        Event events[3]{};
        Observation trace{events, 3};
        const auto result = current.invoke(handle, &value, 1, trace);
        same(result, expected);
        same(current.invoke(handle, &value, 1), expected);
        require(!trace.incomplete && trace.count == (result.status ? 2u : 3u) &&
                events[0].candidate_token == tick.token && events[1].candidate_token == damage &&
                events[0].baseline_token == (changed && !stable ? 0u : b_tick) &&
                events[1].baseline_token == (changed ? 0u : b_damage), "unexpected entry path");
        if (result.status) {
            require(result.status == 6 && result.method->token == damage &&
                    std::string_view(result.reason) == "System.OverflowException",
                    "wrong managed failure");
            const int32_t zero = 0;
            same(current.invoke(handle, &zero, 1), interp::execute(graph, &zero, 1));
        } else {
            require(events[2].candidate_token == leaf && events[2].baseline_token == b_leaf,
                    "wrong leaf binding");
        }
        unsigned aot_count = 0;
        for (const auto& event : events) {
            aot_count += event.baseline_token != 0;
        }
        std::printf("%s %d %d %d %u %llu %u %u\n", variant.data(), value, result.status,
                    result.value, result.il_offset, static_cast<unsigned long long>(result.steps),
                    aot_count, static_cast<unsigned>(trace.count) - aot_count);
    }
    current.close();
    require(handle.expired(), "stale handle survived shutdown");
    previous = handle;
}

}  // namespace

int main(int argc, char** argv) try {
    require(argc == 7, "expected BASE MOVE MULTIPLY REBIND inputs mode");
    const std::string_view mode(argv[6]);
    require(mode == "stable" || mode == "direct" || mode == "inline", "unknown mode");
    const auto base = load(argv[1]);
    std::ifstream inputs(argv[5]);
    const std::vector<int32_t> values(std::istream_iterator<int32_t>(inputs), {});
    require(!values.empty() && inputs.eof(), "missing or invalid values");
    verify_limits(base);
    Session::Handle previous;
    run(base, base, values, "BASE", mode, previous);
    run(base, load(argv[2]), values, "MOVE", mode, previous);
    run(base, load(argv[3]), values, "MULTIPLY", mode, previous);
    run(base, load(argv[4]), values, "REBIND", mode, previous);
    run(base, base, values, "RESTORE", mode, previous);
    return 0;
} catch (const novaclr::vm::routing::Failure& error) {
    std::fprintf(stderr, "routing %s token %08x\n", error.reason, error.token);
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::fprintf(stderr, "metadata %s at %zu\n", error.reason, error.offset);
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::fprintf(stderr, "IR %s token %08x IL %u\n", error.reason, error.token, error.il_offset);
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "DHE width: %s\n", error.what());
    return 1;
}
