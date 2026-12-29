#include "dhe/analyze.h"
#include "metadata/tables.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {

using namespace novaclr;
using namespace novaclr::vm::routing;
using dhe::Analyzer;
using dhe::Dependency;
using metadata::Image;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

template<class F>
void rejects(const char* reason, F operation) {
    try {
        operation();
    } catch (const Failure& failure) {
        if (std::string_view(reason) == failure.reason) {
            return;
        }
        throw;
    }
    throw std::runtime_error(reason);
}

Image read(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "missing DLL");
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(input), {});
    auto image = metadata::parse_image(bytes.data(), bytes.size());
    std::printf("Input SHA256 ");
    for (auto octet : image.sha256) {
        std::printf("%02x", static_cast<unsigned>(octet));
    }
    std::printf("\n");
    return image;
}

const metadata::Method& find(const Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(image, "Rules", name, "i32(i32)", method) == 0,
          "missing scalar method");
    return *method;
}

void test_closure() {
    constexpr uint32_t tick = 0x06000001, damage = tick + 1, armor = tick + 2, run = tick + 3;
    const std::vector<bool> changed{false, true, false, false};
    const auto mixed = dhe::invalidate(changed, {
        {tick, damage, Dependency::Stable, 1}, {tick, damage, Dependency::Inline, 3},
        {run, tick, Dependency::Direct, 7}, {damage, armor, Dependency::Direct, 4}});
    check(mixed[0].reason == Reason::Inline && mixed[0].trigger == damage &&
          mixed[0].il_offset == 3 && mixed[1].reason == Reason::Changed &&
          mixed[2].reason == Reason::Reuse && mixed[3].reason == Reason::Direct &&
          mixed[3].trigger == tick, "mixed multiedge");
    const auto cycle = dhe::invalidate(changed, {
        {tick, run, Dependency::Direct, 1}, {run, tick, Dependency::Direct, 2},
        {run, damage, Dependency::Direct, 7}, {armor, tick, Dependency::Stable, 5}});
    check(cycle[0].trigger == run && cycle[3].trigger == damage &&
          cycle[2].reason == Reason::Reuse, "cycle and stable stop");
    const auto folded = dhe::invalidate(changed, {
        {tick, damage, Dependency::Folded, 3}, {run, tick, Dependency::Devirtualized, 1}});
    check(folded[0].reason == Reason::Folded &&
          folded[3].reason == Reason::Devirtualized, "optimization edges");
    rejects("unknown final dependency", [&] {
        dhe::invalidate(changed, {{armor, tick, Dependency::Unknown, 0}});
    });
    rejects("unbound method", [&] {
        dhe::invalidate(changed, {{armor, 0, Dependency::Stable, 0}});
    });
    std::puts("V08 graph: Run -> Tick -> Damage, multi-edge, cycle, stable stop OK");
}

Session::Handle run(const Image& baseline, const Image& candidate, int slope, int intercept,
                    const char* leaf, const char* name, const Session::Handle& stale = {}) {
    const auto& package = aot::generated();
    const auto damage = find(baseline, "Damage").token;
    const auto tick = find(candidate, "Tick").token;
    const bool patch = slope != 2 || intercept != -2;
    const auto plan = Analyzer::analyze(package, baseline, candidate, {damage});
    for (const auto& item : plan.routes()) {
        const bool allowed = item.baseline_token == damage;
        check(item.patchable == allowed && item.decision.reason ==
              (allowed && patch ? Reason::Changed : Reason::Reuse), "wrong reuse decision");
    }
    Session session;
    session.publish(plan, package, candidate, tick);
    const auto handle = session.handle();
    check(!handle.expired(), "missing handle");
    Event events[3]{};
    Observation trace{events, 3};
    const int32_t ten = 10;
    rejects("stale handle", [&] { session.invoke(stale, &ten, 1, trace); });
    rejects("publication closed", [&] { session.publish(plan, package, candidate, tick); });

    const uint32_t expected[] = {tick, find(candidate, "Damage").token, find(candidate, leaf).token};
    const uint32_t generated[] = {find(baseline, "Tick").token, patch ? 0u : damage,
                                  find(baseline, leaf).token};
    for (int32_t p = -500; p <= 500; ++p) {
        const auto result = session.invoke(handle, &p, 1, trace);
        if (result.status || result.value != p * slope + intercept ||
            trace.incomplete || trace.count != 3) {
            std::fprintf(stderr, "%s input %d status %d value %d entries %zu\n",
                         name, p, result.status, result.value, trace.count);
            throw std::runtime_error("execution result");
        }
        for (size_t i = 0; i < 3; ++i) {
            check(events[i].candidate_token == expected[i] &&
                  events[i].baseline_token == generated[i], "unexpected backend or binding");
        }
        const auto quiet = session.invoke(handle, &p, 1);
        check(!quiet.status && quiet.value == result.value, "untraced execution changed result");
    }
    rejects("publication closed", [&] { session.publish(plan, package, candidate, tick); });
    Observation short_log{events, 2};
    check(session.invoke(handle, &ten, 1, short_log).value == 10 * slope + intercept &&
          short_log.incomplete, "dropped event accepted");
    session.close();
    check(handle.expired(), "old publication survived close");
    rejects("stale handle", [&] { session.invoke(handle, &ten, 1, trace); });
    std::printf("%s 1001 values, p=10 -> %d, p=0 -> %d, Tick/Damage/%s AOT/IR %s OK\n",
                name, 10 * slope + intercept, intercept, leaf, patch ? "2/1" : "3/0");
    return handle;
}

void test_exception(const Image& baseline, const Image& multiply) {
    // Isolated fixture mutation: Damage(p) computes p / 0 before the call.
    // Do not silently reinterpret a compiler change in the expected IL shape.
    auto bytes = multiply.bytes;
    const auto& damage = find(multiply, "Damage");
    const auto at = damage.il_offset;
    check(damage.il_size >= 3 && bytes[at] == 0x02 && bytes[at + 1] == 0x19 &&
          bytes[at + 2] == 0x5a, "MULTIPLY IL no longer ldarg.0 / ldc.i4.3 / mul");
    bytes[at + 1] = 0x16;
    bytes[at + 2] = 0x5b;
    const auto fixture = metadata::parse_image(bytes.data(), bytes.size());
    const auto& linked = aot::generated();
    const auto plan = Analyzer::analyze(linked, baseline, fixture, {find(baseline, "Damage").token});
    const auto tick = find(fixture, "Tick").token;
    Session session;
    session.publish(plan, linked, fixture, tick);
    Event events[3]{};
    Observation trace{events, 3};
    const int32_t p = 10;
    const auto result = session.invoke(session.handle(), &p, 1, trace);
    check(result.status == 6 && result.method && result.method->token == damage.token &&
          result.il_offset == 2 && std::string_view(result.reason) == "System.DivideByZeroException" &&
          !trace.incomplete && trace.count == 2 && events[0].baseline_token == tick &&
          events[1].candidate_token == damage.token && !events[1].baseline_token,
          "exception replayed, swallowed, or reported at wrong IL");
    std::puts("V11 AOT -> interpreter division exception at IL 2, no replay");
}

void negatives(const Image& baseline, const Image& candidate) {
    const auto& linked = aot::generated();
    const auto damage = find(baseline, "Damage").token;
    const auto tick = find(candidate, "Tick").token;
    rejects("frozen body", [&] { Analyzer::analyze(linked, baseline, candidate, {}); });
    const auto plan = Analyzer::analyze(linked, baseline, candidate, {damage});
    Session session;
    auto reject = [&](const char* reason, auto change) {
        auto broken = linked;
        change(broken);
        rejects(reason, [&] { session.publish(plan, broken, candidate, tick); });
        check(session.handle().expired(), "partial publication");
    };
    reject("linked bridge", [](auto& p) { p.methods.back().entry = nullptr; });
    reject("linked bridge", [](auto& p) { p.methods.back().signature = "i32()"; });
    reject("linked bridge", [](auto& p) { p.methods.back().entry = p.methods.front().entry; });
    reject("linked protocol", [](auto& p) { ++p.sha256[0]; });
    reject("linked protocol", [](auto& p) { ++p.return_version; });
    reject("linked protocol", [](auto& p) { ++p.root_map_version; });
    reject("linked protocol", [](auto& p) { ++p.abi_version; });
    reject("linked protocol", [](auto& p) { p.target = "wrong"; });
    reject("linked protocol", [](auto& p) { p.methods.pop_back(); });
    rejects("wrong candidate", [&] { session.publish(plan, linked, baseline, tick); });

    const metadata::PeView pe(candidate.bytes);
    const metadata::Tables tables(pe);
    auto bytes = candidate.bytes;
    bytes[tables.offset(2, 2, 0)] ^= 8;  // TypeDef sequential layout.
    const auto layout = metadata::parse_image(bytes.data(), bytes.size());
    rejects("type, reference or layout mismatch", [&] {
        Analyzer::analyze(linked, baseline, layout, {damage});
    });
    bytes = candidate.bytes;
    // Equal-length names in this fixture allow a real duplicate logical key.
    const auto name = tables.string(tables.get(6, find(candidate, "Other").token & 0xffffff, 3));
    check(name == "Other", "fixture method name");
    const auto offset = name.data() - reinterpret_cast<const char*>(candidate.bytes.data());
    std::copy_n("Armor", 5, bytes.data() + offset);
    const auto duplicate = metadata::parse_image(bytes.data(), bytes.size());
    rejects("ambiguous definition", [&] {
        Analyzer::analyze(linked, baseline, duplicate, {damage});
    });
    auto collision = candidate;
    collision.sha256 = baseline.sha256;
    check(Analyzer::analyze(linked, baseline, collision, {damage})
              .routes()[damage - 0x06000001].decision.reason == Reason::Changed,
          "cached digest collision");
    bool refused = false;
    std::thread other([&] {
        try {
            session.publish(plan, linked, candidate, tick);
        } catch (const Failure& failure) {
            refused = std::string_view(failure.reason) == "wrong owner";
        }
    });
    other.join();
    check(refused && session.handle().expired(), "foreign owner");
    session.publish(plan, linked, candidate, tick);
    check(!session.handle().expired(), "cannot recover after failed preparation");
    std::puts("V06/V07/V09/V10 atomic rejection and retry OK, V11 trace loss detected");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 5, "expected BASE MOVE MULTIPLY REBIND");
        const auto baseline = read(argv[1]), move = read(argv[2]),
                   multiply = read(argv[3]), rebind = read(argv[4]);
        const auto& before = find(baseline, "Damage");
        const auto& after = find(rebind, "Damage");
        check(before.token == after.token && before.il_size == after.il_size &&
              std::equal(baseline.bytes.data() + before.il_offset,
                         baseline.bytes.data() + before.il_offset + before.il_size,
                         rebind.bytes.data() + after.il_offset), "REBIND changed IL");
        check(find(baseline, "Armor").token != find(move, "Armor").token, "MOVE did not reorder");
        const auto old = run(baseline, baseline, 2, -2, "Armor", "V01 BASE");
        const auto patch = run(baseline, multiply, 3, -2, "Armor", "V03 MULTIPLY", old);
        run(baseline, baseline, 2, -2, "Armor", "V05 BASE", patch);
        run(baseline, move, 2, -2, "Armor", "V02 MOVE");
        run(baseline, rebind, 2, 8, "Other", "V04 REBIND");
        test_closure();
        negatives(baseline, multiply);
        test_exception(baseline, multiply);
        return 0;
    } catch (const Failure& e) {
        std::fprintf(stderr, "routing %s token %08x\n", e.reason, e.token);
    } catch (const metadata::ParseError& e) {
        std::fprintf(stderr, "metadata %s file offset %zu\n", e.reason, e.offset);
    } catch (const ir::Error& e) {
        std::fprintf(stderr, "IR %s token %08x IL %u\n", e.reason, e.token, e.il_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "check failed: %s\n", e.what());
    }
    return 1;
}
