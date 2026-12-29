#include "dhe/analyze.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace novaclr::aot {
uint32_t legacy_hits(uint32_t token);
}

namespace {

using namespace novaclr;
using namespace novaclr::vm::routing;
using dhe::Analyzer;
using dhe::Dependency;
using dhe::Edge;
using metadata::Image;

void require(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

Image load(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> data(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(data.data(), data.size());
}

uint32_t resolve(const Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    require(metadata::resolve_method(image, "Rules", name, "i32(i32)", method) == 0, name);
    return method->token;
}

template<class F>
void expect_rejection(const char* reason, F prepare) {
    try {
        prepare();
    } catch (const Failure& error) {
        if (std::string_view(error.reason) == reason) {
            return;
        }
        throw;
    }
    throw std::runtime_error(reason);
}

void verify(const Image& baseline, const Image& candidate, std::string_view mode) {
    const auto& package = aot::generated();
    const auto tick = resolve(baseline, "Tick");
    const auto damage = resolve(baseline, "Damage");
    const auto armor = resolve(baseline, "Armor");
    require(!package.stable_calls && tick == 0x06000001 && damage == tick + 1 &&
            armor == tick + 2, "fixture symbols no longer match verified exports");
    // verify.py first checks these concrete edges in the linked executable.
    // Retain the original IL sites even when the intermediate body was inlined.
    const bool folded = mode == "folded";
    const bool inlined = mode == "inline";
    const auto kind = folded ? Dependency::Folded : inlined ? Dependency::Inline : Dependency::Direct;
    const auto why = folded ? Reason::Folded : inlined ? Reason::Inline : Reason::Direct;
    const uint32_t site = folded ? 2u : 1u;
    const std::vector<Edge> edges{
        {tick, damage, kind, site},
        {damage, armor, Dependency::Direct, 3}};
    expect_rejection("missing final dependency", [&] {
        Analyzer::analyze(package, baseline, candidate, {damage});
    });
    expect_rejection("missing final dependency", [&] {
        Analyzer::analyze(package, baseline, candidate, {damage}, {edges.front()});
    });
    expect_rejection("unexpected final dependency", [&] {
        auto excess = edges;
        excess.push_back({tick, damage, Dependency::Direct, 42});
        Analyzer::analyze(package, baseline, candidate, {damage}, excess);
    });
    // A rejected startup cannot issue even the unchanged Tick handle.
    Session failed;
    auto missing = candidate.bytes;
    const auto& tick_method = candidate.methods.front();
    require(tick_method.token == tick && tick_method.il_size > 0, "Tick not found");
    missing.at(tick_method.il_offset) = 0xff;
    const auto unavailable = metadata::parse_image(missing.data(), missing.size());
    try {
        auto invalid = Analyzer::analyze(package, baseline, unavailable, {damage}, edges);
        failed.publish(invalid, package, unavailable, tick);
        throw std::runtime_error("missing candidate was accepted");
    } catch (const ir::Error& error) {
        require(error.token == tick && error.il_offset == 0, "wrong IR rejection");
    }
    require(failed.handle().expired() && aot::legacy_hits(tick) == 0 &&
            aot::legacy_hits(damage) == 0, "rejected plan executed business code");

    // Positive control: the old compiled chain must really run on BASE.
    Session old;
    const auto base_plan = Analyzer::analyze(package, baseline, baseline, {damage}, edges);
    old.publish(base_plan, package, baseline, tick);
    const int32_t p = 10;
    const auto original = old.invoke(old.handle(), &p, 1);
    require(original.status == 0 && original.value == 18 && aot::legacy_hits(tick) == 1 &&
            aot::legacy_hits(damage) == 1 && aot::legacy_hits(armor) == 1,
            "compiled baseline chain was not executed");
    old.close();

    const auto plan = Analyzer::analyze(package, baseline, candidate, {damage}, edges);
    const auto& caller = plan.routes()[0];
    require(!caller.patchable && caller.decision.reason == why && caller.decision.trigger == damage &&
            caller.decision.il_offset == site &&
            plan.routes()[1].decision.reason == Reason::Changed &&
            plan.routes()[2].decision.reason == Reason::Reuse, "wrong invalidation path");

    Session current;
    auto broken = package;
    broken.methods.back().entry = nullptr;
    expect_rejection("linked bridge", [&] { current.publish(plan, broken, candidate, tick); });
    require(current.handle().expired(), "partial publication after bridge rejection");
    current.publish(plan, package, candidate, tick);
    auto handle = current.handle();
    Event records[3]{};
    Observation trace{records, 3};
    for (int32_t value = -500; value <= 500; ++value) {
        const auto result = current.invoke(handle, &value, 1, trace);
        require(!result.status && result.value == (folded ? 28 : value * 3 - 2) && trace.count == 3 &&
                !trace.incomplete && records[0].candidate_token == tick &&
                records[1].candidate_token == damage && records[2].candidate_token == armor &&
                records[0].baseline_token == 0 && records[1].baseline_token == 0 &&
                records[2].baseline_token == armor, "stale caller or wrong path");
    }
    require(aot::legacy_hits(tick) == 1 && aot::legacy_hits(damage) == 1 &&
            aot::legacy_hits(armor) == 1002, "expired machine code executed");
    std::printf("V08 %s: BASE=18, MULTIPLY=28, 1001 inputs, AOT/IR 1/2, "
                "Tick IL %u -> Damage, stale Tick/Damage hits=0/0, rejected incomplete startup\n",
                mode.data(), site);
}

}  // namespace

int main(int argc, char** argv) try {
    require(argc == 4, "expected BASE MULTIPLY mode");
    const std::string_view mode(argv[3]);
    require(mode == "direct" || mode == "inline" || mode == "folded", "unknown mode");
    verify(load(argv[1]), load(argv[2]), mode);
    return 0;
} catch (const novaclr::vm::routing::Failure& error) {
    std::fprintf(stderr, "routing %s token %08x\n", error.reason, error.token);
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::fprintf(stderr, "metadata %s offset %zu\n", error.reason, error.offset);
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::fprintf(stderr, "IR %s token %08x IL %u\n", error.reason, error.token, error.il_offset);
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "V08: %s\n", error.what());
    return 1;
}
