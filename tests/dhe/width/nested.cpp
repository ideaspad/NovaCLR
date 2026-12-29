#include "dhe/analyze.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

#ifdef NESTED_LEGACY
namespace novaclr::aot {
uint32_t legacy_hits(uint32_t token);
}
#endif

namespace {

using namespace novaclr;
using namespace novaclr::vm::routing;
using dhe::Analyzer;
using dhe::Dependency;
using dhe::Edge;
using metadata::Image;

constexpr uint32_t tick = 0x06000001;
constexpr uint32_t damage = tick + 1;
constexpr uint32_t armor = tick + 2;
constexpr uint32_t other = tick + 3;
constexpr uint32_t tick_site = 13;
constexpr uint32_t damage_site = 35;

void require(bool condition, const char* reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

Image load(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

const metadata::Method& resolve(const Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    require(metadata::resolve_method(image, "Rules", name, "i32(i32)", method) == 0, name);
    return *method;
}

template<class F>
void rejected(std::string_view expected, uint32_t token, F action) {
    try {
        action();
    } catch (const Failure& failure) {
        require(expected == failure.reason && token == failure.token, failure.reason);
        return;
    }
    throw std::runtime_error("missing rejection");
}

void same(const interp::Result& actual, const interp::Result& expected) {
    require(actual.status == expected.status && actual.steps == expected.steps &&
            actual.il_offset == expected.il_offset && actual.value == expected.value,
            "status, step, offset or value");
    if (actual.status) {
        require(actual.reason && expected.reason && std::string_view(actual.reason) == expected.reason &&
                actual.image && expected.image && actual.image->sha256 == expected.image->sha256 &&
                actual.method && expected.method && actual.method->token == expected.method->token &&
                actual.method == &actual.image->methods.at(actual.method->token - tick),
                "wrong first failure owner");
    }
}

// The session has no public budget knob. Sweep the baseline through the same
// frame entries separately. Never use these synthetic stops as session rows.
void limits(const Image& base, const std::vector<int32_t>& inputs) {
    const auto graph = ir::compile(base, {&resolve(base, "Tick")});
    require(graph.functions.size() == 3 && graph.functions[0].high_words() &&
            graph.functions[1].high_words(), "expected two live wide frames");
    interp::Options plain, compiled;
    compiled.select = [](void*, const ir::Program& program, uint32_t index) -> interp::Entry {
        return aot::generated().methods.at(program.functions[index].method->token - tick).entry;
    };
    unsigned count = 0;
    for (const auto p : inputs) {
        const auto full = interp::execute(graph, &p, 1);
        const auto compare = [&](uint64_t budget, uint32_t depth) {
            plain.budget = compiled.budget = budget;
            plain.max_depth = compiled.max_depth = depth;
            const auto expected = interp::execute(graph, &p, 1, plain);
            const auto actual = interp::execute(graph, &p, 1, compiled);
            same(actual, expected);
            if (depth == 3 && budget < full.steps) {
                require(actual.status == 7 && actual.steps == budget, "missed instruction budget");
            }
            ++count;
        };
        for (uint64_t stop = 0; stop <= full.steps; ++stop) {
            compare(stop, 3);
        }
        compare(full.steps, 1);
        compare(full.steps, 2);
    }
    std::printf("limits %u\n", count);
}

struct Path {
    std::array<uint32_t, 3> candidate;
    std::array<uint32_t, 3> baseline;
};

#ifdef NESTED_LEGACY
using Hits = std::array<uint32_t, 4>;

Hits hits() {
    return {aot::legacy_hits(tick), aot::legacy_hits(damage),
            aot::legacy_hits(armor), aot::legacy_hits(other)};
}
#endif

// Check counters even on the unobserved replay. A stale entry must not run
// and then have its output silently replaced by another implementation.
interp::Result invoke(Session& session, const Session::Handle& handle, const Path& path,
                      int32_t p, const interp::Result& expected, Observation* trace) {
#ifdef NESTED_LEGACY
    const auto before = hits();
#endif
    const auto result = trace ? session.invoke(handle, &p, 1, *trace) : session.invoke(handle, &p, 1);
    same(result, expected);
    const bool middle = result.status && result.method->token == path.candidate[1];
    const size_t entries = middle ? 2 : 3;
    if (result.status) {
        require(result.status == 6 && result.method->token == path.candidate[entries - 1],
                "exception outside nested method");
    }
    if (trace) {
        require(trace->incomplete == (entries > trace->capacity) &&
                trace->count == std::min(entries, trace->capacity), "unexpected trace length");
        for (size_t i = 0; i < trace->count; ++i) {
            require(trace->events[i].candidate_token == path.candidate[i] &&
                    trace->events[i].baseline_token == path.baseline[i], "wrong entry path");
        }
    }
#ifdef NESTED_LEGACY
    auto wanted = before;
    for (size_t i = 0; i < entries; ++i) {
        if (path.baseline[i]) {
            ++wanted.at(path.baseline[i] - tick);
        }
    }
    require(hits() == wanted, "stale, skipped or repeated compiled entry");
#endif
    return result;
}

uint32_t row(uint32_t token) {
    return token & 0x00ffffffu;
}

void replay(Session& session, const Session::Handle& handle, const Path& path, const Image& input,
            const std::vector<int32_t>& inputs, const char* label) {
    const auto graph = ir::compile(input, {&resolve(input, "Tick")});
    constexpr int32_t recovery = 10;
    const auto good = interp::execute(graph, &recovery, 1);
    require(!good.status, "expected successful recovery input");
    for (const auto p : inputs) {
        const auto expected = interp::execute(graph, &p, 1);
        Event events[3]{};
        Observation trace{events, 3};
        const auto result = invoke(session, handle, path, p, expected, &trace);
        std::printf("%s %d %d %d %s %u %u %llu %u.%u.%u %u.%u.%u\n",
                    label, p, result.status, result.value, result.status ? result.reason : "-",
                    result.status ? row(result.method->token) : 0u, result.il_offset,
                    static_cast<unsigned long long>(result.steps),
                    row(events[0].candidate_token), row(events[1].candidate_token),
                    row(events[2].candidate_token), row(events[0].baseline_token),
                    row(events[1].baseline_token), row(events[2].baseline_token));
        invoke(session, handle, path, p, expected, nullptr);
        if (result.status) {
            // A full trace starts afresh after an exception or a truncated one.
            trace.capacity = 2;
            invoke(session, handle, path, p, expected, &trace);
            trace.capacity = 3;
            invoke(session, handle, path, recovery, good, &trace);
        }
    }
}

struct Case {
    const char* label;
    const Image& image;
    bool edit = false;
    bool rebind = false;
};

void run(const Image& base, Case test, std::string_view mode, const std::vector<int32_t>& inputs,
         Session::Handle& previous) {
    const auto& image = test.image;
    const auto& package = aot::generated();
    const bool stable = mode == "stable";
    const auto& entry = resolve(image, "Tick");
    const auto& middle = resolve(image, "Damage");
    const auto& leaf = resolve(image, test.rebind ? "Other" : "Armor");
    const bool changed = test.edit || test.rebind;
    const auto patch = test.edit ? armor : damage;
    if (test.rebind) {
        const auto& prior = resolve(base, "Damage");
        require(prior.il_size == middle.il_size && middle.token == damage && leaf.token == armor &&
                std::equal(base.bytes.data() + prior.il_offset, base.bytes.data() + prior.il_offset +
                           prior.il_size, image.bytes.data() + middle.il_offset),
                "expected a byte-identical call to a different logical method");
    }
    const auto first = mode == "inline" ? Dependency::Inline : Dependency::Direct;
    const Edge outer{tick, damage, first, tick_site};
    const Edge inner{damage, armor, Dependency::Direct, damage_site};
    std::vector<Edge> edges;
    if (!stable) {
        edges = {outer, inner};
        rejected("missing final dependency", tick, [&] {
            Analyzer::analyze(package, base, image, {patch}, {inner});
        });
        rejected("missing final dependency", damage, [&] {
            Analyzer::analyze(package, base, image, {patch}, {outer});
        });
    }
    if (changed) {
        rejected("frozen body", patch, [&] { Analyzer::analyze(package, base, image, {}, edges); });
    }
    const auto plan = Analyzer::analyze(package, base, image, {patch}, edges);
    const auto& routes = plan.routes();
    const auto cause = mode == "inline" ? Reason::Inline : Reason::Direct;
    const auto mid = test.rebind ? Reason::Changed :
                     test.edit && !stable ? Reason::Direct : Reason::Reuse;
    require(routes.size() == 4 && routes[0].candidate_token == entry.token &&
            routes[1].candidate_token == middle.token &&
            routes[test.rebind ? 3 : 2].candidate_token == leaf.token &&
            routes[0].decision.reason == (changed && !stable ? cause : Reason::Reuse) &&
            routes[1].decision.reason == mid &&
            routes[2].decision.reason == (test.edit ? Reason::Changed : Reason::Reuse) &&
            routes[3].decision.reason == Reason::Reuse, "wrong invalidation");
    if (!stable && changed) {
        require(routes[0].decision.trigger == damage && routes[0].decision.il_offset == tick_site,
                "wrong outer invalidation cause");
        if (test.edit) {
            require(routes[1].decision.trigger == armor &&
                    routes[1].decision.il_offset == damage_site, "wrong inner invalidation cause");
        }
    }
    const Path path{{entry.token, middle.token, leaf.token},
                    {changed && !stable ? 0u : tick, mid == Reason::Reuse ? damage : 0u,
                     test.edit ? 0u : test.rebind ? other : armor}};
    Session current;
    if (changed) {
        rejected("wrong candidate", 0, [&] { current.publish(plan, package, base, tick); });
        require(current.handle().expired(), "failed publication retained a candidate");
    }
    current.publish(plan, package, image, entry.token);
    rejected("stale handle", 0, [&] { current.invoke(previous, inputs.data(), 1); });
    const auto handle = current.handle();
    replay(current, handle, path, image, inputs, test.label);
    current.close();
    require(handle.expired(), "unloaded handle survived");
    previous = handle;
}

}  // namespace

int main(int argc, char** argv) try {
    require(argc == 7, "expected BASE MOVE EDIT REBIND inputs mode");
    const std::string_view mode(argv[6]);
#ifdef NESTED_LEGACY
    require((mode == "direct" || mode == "inline") && !aot::generated().stable_calls,
            "expected direct package");
#else
    require(mode == "stable" && aot::generated().stable_calls, "expected stable package");
#endif
    const auto base = load(argv[1]);
    const auto move = load(argv[2]);
    const auto edit = load(argv[3]);
    const auto rebind = load(argv[4]);
    std::ifstream file(argv[5]);
    const std::vector<int32_t> inputs(std::istream_iterator<int32_t>(file), {});
    require(!inputs.empty() && file.eof(), "invalid input file");
    limits(base, inputs);
    Session::Handle previous;
    for (const auto& test : std::array<Case, 7>{{
             {"BASE", base}, {"EDIT", edit, true}, {"RESTORE", base}, {"MOVE", move},
             {"REBIND", rebind, false, true}, {"REEDIT", edit, true}, {"ROLLBACK", base}}}) {
        run(base, test, mode, inputs, previous);
    }
    return 0;
} catch (const novaclr::vm::routing::Failure& e) {
    std::fprintf(stderr, "routing %s at %08x\n", e.reason, e.token);
    return 1;
} catch (const novaclr::metadata::ParseError& e) {
    std::fprintf(stderr, "metadata %s at %zu\n", e.reason, e.offset);
    return 1;
} catch (const novaclr::ir::Error& e) {
    std::fprintf(stderr, "IR %s at %08x IL %u\n", e.reason, e.token, e.il_offset);
    return 1;
} catch (const std::exception& e) {
    std::fprintf(stderr, "nested DHE %s\n", e.what());
    return 1;
}
