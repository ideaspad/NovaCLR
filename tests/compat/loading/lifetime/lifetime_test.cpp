#include "vm/loading/load_context.h"

#include "metadata/pe.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace novaclr::vm::loading;
using novaclr::metadata::ParseError;
using Bytes = std::vector<uint8_t>;
using Inputs = std::vector<Bytes>;
constexpr int32_t sentinel = -3141592;
constexpr auto unary = "i32(i32)";
const std::vector<std::string> platform{
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"
};

#define CHECK(expr) do { \
    if (!(expr)) { \
        throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #expr); \
    } \
} while (0)

Bytes read_bytes(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    CHECK(stream);
    return Bytes(std::istreambuf_iterator<char>{stream}, {});
}

Bytes read_dll(const std::string& directory, const std::string& name) {
    return read_bytes(directory + "/" + name + ".dll");
}

template<class Operation>
bool rejects(int32_t status, Operation operation) {
    try {
        operation();
    } catch (const ParseError& error) {
        if (error.status != status) {
            std::fprintf(stderr, "expected %d, got %d at %zu: %s\n",
                         status, error.status, error.offset, error.reason);
        }
        return error.status == status && error.reason && *error.reason;
    }
    return false;
}

struct Cycle {
    Inputs modules;
    Inputs caller;
    Inputs satellites;
    std::array<std::pair<int32_t, int32_t>, 4> runs{};

    explicit Cycle(const std::string& directory)
        : modules{read_dll(directory, "LoopA"), read_dll(directory, "LoopB")},
          caller{read_dll(directory, "OtherPeer")},
          satellites{read_dll(directory, "fr/LoopA.resources")} {
        std::ifstream oracle(directory + "/expected.txt");
        std::string tag;
        for (auto& [input, expected] : runs) {
            CHECK(oracle >> tag >> input >> expected);
            CHECK(tag == "run");
        }
    }

    void verify(const LoadContext& context, const AssemblyHandle& module) const {
        const auto type = context.resolve(module, "Cycle.LoopA");
        const auto peer = context.dependency(module, 2);
        const auto back = context.dependency(peer, 2);
        CHECK(context.same_type(type, context, context.resolve(back, "Cycle.LoopA")));
        CHECK(!context.same_type(type, context, context.resolve(peer, "Cycle.LoopB")));
        for (const auto& [input, expected] : runs) {
            int32_t out = sentinel;
            CHECK(context.invoke_i32(type, "Run", unary, &input, 1, out) == 0 && out == expected);
        }
        const auto title = context.get_resource(module, "Messages", u"Title", "fr-CA");
        CHECK(title && std::get<std::string>(*title) == "fr");
        CHECK(!context.resource(module, "Text", "fr").empty());
    }
};

LoadEvents share(const AssemblyHandle& module) {
    LoadEvents events;
    events.resolving.emplace_back([module](const ResolutionRequest&) {
        return Resolution{ResolutionDecision::Share, {}, module};
    });
    return events;
}

void check_invalid(const LoadContext& context, const AssemblyHandle& module, const TypeHandle& type) {
    CHECK(rejects(2, [&] { context.resolve(module, "Cycle.LoopA"); }));
    CHECK(rejects(2, [&] { context.dependency(module, 2); }));
    CHECK(rejects(2, [&] { context.resource(module, "Text"); }));
    CHECK(rejects(2, [&] { context.describe(type); }));
    const int32_t input = 17;
    int32_t out = sentinel;
    CHECK(context.invoke_i32(type, "Run", unary, &input, 1, out) == 2 && out == sentinel);
}

void test_generations(const Cycle& cycle) {
    int provided = 0;
    int received = 0;
    int requests = 0;
    LoadEvents source;
    source.unloading.emplace_back([&] { ++provided; });
    LoadContext provider(std::move(source));
    auto grant = provider.load(cycle.modules, platform, cycle.satellites);
    const auto original = grant;
    const auto first = provider.resolve(grant, "Cycle.LoopA");
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest& request) {
        ++requests;
        CHECK(request.reference_rid == 2 && request.assembly.find("LoopA,") == 0);
        return Resolution{ResolutionDecision::Share, {}, grant};
    });
    events.unloading.emplace_back([&] { ++received; });
    LoadContext borrower(std::move(events));
    const auto root = borrower.load(cycle.caller, platform);
    const auto borrowed = borrower.dependency(root, 2);
    const auto type = borrower.resolve(borrowed, "Cycle.LoopA");
    CHECK(requests == 1 && borrower.same_type(type, provider, first));
    CHECK(provider.same_type(first, borrower, type));
    check_invalid(provider, borrowed, type);
    check_invalid(borrower, original, first);
    CHECK(rejects(8, [&] { borrower.load(cycle.caller, platform); }));
    CHECK(rejects(5, [&] { borrower.resolve_satellite(borrowed, "de"); }));
    CHECK(requests == 1);
    cycle.verify(borrower, borrowed);

    CHECK(provider.unload() == 0 && provider.unload() == 0 && provided == 1);
    check_invalid(provider, original, first);
    CHECK(rejects(2, [&] { borrower.same_type(type, provider, first); }));
    LoadContext late(share(original));
    CHECK(rejects(2, [&] { late.load(cycle.caller, platform); }));
    cycle.verify(borrower, borrowed);
    LoadContext relay(share(borrowed));
    const auto relayed = relay.dependency(relay.load(cycle.caller, platform), 2);
    const auto forwarded = relay.resolve(relayed, "Cycle.LoopA");
    CHECK(relay.same_type(forwarded, borrower, type));

    grant = provider.load(cycle.modules, platform, cycle.satellites);
    const auto next = provider.resolve(grant, "Cycle.LoopA");
    CHECK(provider.describe(next).mvid == borrower.describe(type).mvid);
    CHECK(!provider.same_type(next, borrower, type));
    CHECK(rejects(2, [&] { late.load(cycle.caller, platform); }));
    check_invalid(provider, original, first);
    CHECK(borrower.unload() == 0 && borrower.unload() == 0 && received == 1);
    check_invalid(borrower, borrowed, type);
    CHECK(rejects(2, [&] { borrower.dependency(root, 2); }));
    cycle.verify(relay, relayed);
    LoadContext stale(share(borrowed));
    CHECK(rejects(2, [&] { stale.load(cycle.caller, platform); }));
    const auto replacement = borrower.dependency(borrower.load(cycle.caller, platform), 2);
    CHECK(requests == 2 && provider.same_type(next, borrower, borrower.resolve(replacement, "Cycle.LoopA")));
    CHECK(!relay.same_type(forwarded, borrower, borrower.resolve(replacement, "Cycle.LoopA")));
    CHECK(relay.unload() == 0);
    check_invalid(relay, relayed, forwarded);
    check_invalid(borrower, borrowed, type);
    CHECK(borrower.unload() == 0 && received == 2);
    cycle.verify(provider, grant);
    CHECK(provider.unload() == 0 && provided == 2);
}

void test_owner_destruction(const Cycle& cycle) {
    AssemblyHandle grant;
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest&) {
        return Resolution{ResolutionDecision::Share, {}, grant};
    });
    LoadContext borrower(events);
    AssemblyHandle borrowed;
    {
        LoadContext provider;
        grant = provider.load(cycle.modules, platform, cycle.satellites);
        borrowed = borrower.dependency(borrower.load(cycle.caller, platform), 2);
    }
    LoadContext late(std::move(events));
    CHECK(rejects(2, [&] { late.load(cycle.caller, platform); }));
    cycle.verify(borrower, borrowed);
    CHECK(borrower.unload() == 0);
}

void test_rollback(const Cycle& cycle, const std::string& directory) {
    LoadContext provider;
    const auto module = provider.load(cycle.modules, platform, cycle.satellites);
    const auto peer = provider.dependency(module, 2);
    Resolution answer;
    int requests = 0;
    int unloads = 0;
    bool fail = false;
    bool denied = true;
    LoadContext* active = nullptr;
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest&) {
        ++requests;
        denied &= active->unload() == 8 && rejects(8, [&] { active->load(cycle.caller, platform); });
        if (fail) {
            throw std::runtime_error("resolver failed");
        }
        return answer;
    });
    events.unloading.emplace_back([&] { ++unloads; });
    LoadContext borrower(std::move(events));
    active = &borrower;
    const auto reject = [&](int32_t status, const Inputs& satellites = {}) {
        const int before = requests;
        CHECK(rejects(status, [&] { borrower.load(cycle.caller, platform, satellites); }));
        CHECK(denied && requests == before + 1);
        CHECK(borrower.unload() == 0 && unloads == 0);
    };
    answer = {ResolutionDecision::Share, {}};
    reject(2);
    answer = {ResolutionDecision::Share, cycle.modules[0], module};
    reject(2);
    answer = {ResolutionDecision::Share, {}, AssemblyHandle{}};
    reject(2);
    answer = {ResolutionDecision::Share, {}, peer};
    reject(4);
    answer = {ResolutionDecision::Supply, cycle.modules[0], module};
    reject(2);
    answer = {ResolutionDecision::Share, {}, module};
    fail = true;
    reject(6);
    fail = false;
    // The wrong owner is detected after a successful share. No candidate
    // module may remain published or consume a later unloading notification.
    reject(4, {read_dll(directory, "Orphan")});
    reject(5, {read_dll(directory, "de/LoopA.resources")});
    CHECK(rejects(4, [&] { provider.resource(module, "Text", "de"); }));
    cycle.verify(provider, module);
    const auto root = borrower.load(cycle.caller, platform);
    const auto borrowed = borrower.dependency(root, 2);
    cycle.verify(borrower, borrowed);
    CHECK(borrower.unload() == 0 && unloads == 1);
    CHECK(provider.unload() == 0);
}

void test_satellite_authority(const Cycle& cycle, const std::string& directory) {
    const auto german = read_dll(directory, "de/LoopA.resources");
    Resolution answer;
    int requests = 0;
    LoadEvents source;
    source.resolving.emplace_back([&](const ResolutionRequest& request) {
        CHECK(request.reference_rid == 0 && request.assembly.find("LoopA.resources,") == 0);
        ++requests;
        return answer;
    });
    LoadContext provider(std::move(source));
    const auto original = provider.load(cycle.modules, platform, cycle.satellites);
    LoadContext borrower(share(original));
    const auto module = borrower.dependency(borrower.load(cycle.caller, platform), 2);
    answer = {ResolutionDecision::Share, {}, original};
    CHECK(rejects(5, [&] { provider.resolve_satellite(original, "de"); }));
    CHECK(rejects(4, [&] { borrower.resource(module, "Text", "de"); }));
    CHECK(rejects(5, [&] { borrower.resolve_satellite(module, "de"); }));
    answer = {ResolutionDecision::Supply, german};
    provider.resolve_satellite(original, "de");
    borrower.resolve_satellite(module, "de");
    provider.resolve_satellite(original, "de");
    CHECK(requests == 2);
    CHECK(provider.unload() == 0);
    const auto title = borrower.get_resource(module, "Messages", u"Title", "de-CH");
    CHECK(title && std::get<std::string>(*title) == "de");
    CHECK(borrower.unload() == 0);
}

void test_satellite_platform(const Cycle& cycle, const std::string& directory) {
    const auto satellite = read_dll(directory, "LoopA.resources");
    const auto expected = read_bytes(directory + "/messages.bin");
    auto enabled = platform;
    enabled.push_back("System.Console, Version=10.0.0.0, Culture=neutral, "
                      "PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
    LoadContext missing;
    CHECK(rejects(4, [&] { missing.load(cycle.modules, platform, {satellite}); }));
    CHECK(missing.unload() == 0);
    const auto verify = [&](LoadContext& context, const AssemblyHandle& module) {
        context.resolve_satellite(module, "fr");
        CHECK(context.resource(module, "Messages.fr.resources", "fr") == expected);
        const auto value = context.get_resource(module, "Messages", u"Title", "fr-CA");
        CHECK(value && std::get<std::string>(*value) == "fr-console");
    };
    for (const bool attached : {true, false}) {
        int requests = 0;
        LoadEvents events;
        events.resolving.emplace_back([&](const ResolutionRequest& request) {
            ++requests;
            CHECK(request.reference_rid == 0);
            return Resolution{ResolutionDecision::Supply, satellite};
        });
        LoadContext provider(std::move(events));
        const auto owner = provider.load(cycle.modules, enabled, attached ? Inputs{satellite} : Inputs{});
        LoadContext limited(share(owner));
        AssemblyHandle restricted;
        if (attached) {
            CHECK(rejects(4, [&] { limited.load(cycle.caller, platform); }));
            restricted = limited.dependency(limited.load(cycle.caller, enabled), 2);
        } else {
            restricted = limited.dependency(limited.load(cycle.caller, platform), 2);
            CHECK(rejects(5, [&] { limited.resolve_satellite(restricted, "fr"); }));
        }
        LoadContext borrower(share(owner));
        const auto allowed = borrower.dependency(borrower.load(cycle.caller, enabled), 2);
        verify(provider, owner);
        CHECK(requests == (attached ? 0 : 1));
        verify(borrower, allowed);
        CHECK(provider.unload() == 0);
        verify(borrower, allowed);
        if (attached) {
            verify(limited, restricted);
        } else {
            CHECK(rejects(4, [&] { limited.resolve_satellite(restricted, "fr"); }));
            CHECK(rejects(4, [&] { limited.resource(restricted, "Messages.fr.resources", "fr"); }));
            CHECK(rejects(4, [&] { limited.get_resource(restricted, "Messages", u"Title", "fr-CA"); }));
            const auto title = limited.get_resource(restricted, "Messages", u"Title");
            CHECK(title && std::get<std::string>(*title) == "default");
            const auto type = limited.resolve(restricted, "Cycle.LoopA");
            const auto& [x, expected_run] = cycle.runs.front();
            int32_t value = sentinel;
            CHECK(limited.invoke_i32(type, "Run", unary, &x, 1, value) == 0 && value == expected_run);
        }
        CHECK(borrower.unload() == 0 && limited.unload() == 0);
    }
}

void test_busy_and_thread(const Cycle& cycle) {
    bool busy = false;
    int notifications = 0;
    AssemblyHandle module;
    LoadEvents events;
    events.unloading.emplace_back([&] {
        LoadContext late(share(module));
        busy = rejects(8, [&] { late.load(cycle.caller, platform); });
        throw std::runtime_error("unloading handler failed");
    });
    events.unloading.emplace_back([&] { ++notifications; });
    LoadContext provider(std::move(events));
    module = provider.load(cycle.modules, platform, cycle.satellites);
    const auto type = provider.resolve(module, "Cycle.LoopA");
    LoadContext borrower(share(module));
    const auto borrowed = borrower.dependency(borrower.load(cycle.caller, platform), 2);
    bool denied = false;
    std::thread worker([&] {
        try {
            LoadContext foreign(share(module));
            CHECK(rejects(8, [&] { foreign.load(cycle.caller, platform); }));
            const auto local = foreign.load(cycle.modules, platform, cycle.satellites);
            const auto other = foreign.resolve(local, "Cycle.LoopA");
            CHECK(rejects(8, [&] { foreign.same_type(other, provider, type); }));
            CHECK(rejects(8, [&] { provider.same_type(type, foreign, other); }));
            cycle.verify(foreign, local);
            denied = foreign.unload() == 0;
        } catch (...) {
            denied = false;
        }
    });
    worker.join();
    CHECK(denied);
    CHECK(provider.unload() == 6 && provider.unload() == 0 && busy && notifications == 1);
    check_invalid(provider, module, type);
    cycle.verify(borrower, borrowed);
    CHECK(borrower.unload() == 0);
}

struct Frames {
    LoadContext* provider;
    LoadContext* borrower = nullptr;
    TypeHandle original;
    TypeHandle borrowed;
    uint32_t visits = 0;
    bool passed = true;

    static void enter(void* data, uint32_t token, uint32_t depth) noexcept {
        auto& self = *static_cast<Frames*>(data);
        ++self.visits;
        if (self.visits > 3) {
            return;
        }
        self.passed &= (token >> 24) == 6 && depth == self.visits;
        if (self.visits != 2) {
            return;
        }
        // LoopA.Run -> LoopB.Run is live. Reentry into the active execution
        // must fail even through a second context referring to that same DLL.
        const int32_t input = 7;
        int32_t out = sentinel;
        self.passed &= self.borrower->unload() == 8;
        self.passed &= self.borrower->invoke_i32(self.borrowed, "Run", unary, &input, 1, out) == 8;
        self.passed &= self.provider->invoke_i32(self.original, "Run", unary, &input, 1, out) == 8;
        self.passed &= out == sentinel;
        self.passed &= self.provider->unload() == 0;
    }
};

void test_active_frames(const Cycle& cycle) {
    int notifications = 0;
    LoadEvents source;
    source.unloading.emplace_back([&] { ++notifications; });
    LoadContext provider(std::move(source));
    const auto original = provider.load(cycle.modules, platform, cycle.satellites);
    Frames frames{};
    frames.provider = &provider;
    frames.original = provider.resolve(original, "Cycle.LoopA");
    auto events = share(original);
    events.observer = &frames;
    events.on_enter = Frames::enter;
    LoadContext borrower(std::move(events));
    frames.borrower = &borrower;
    const auto module = borrower.dependency(borrower.load(cycle.caller, platform), 2);
    frames.borrowed = borrower.resolve(module, "Cycle.LoopA");
    auto [input, expected] = cycle.runs.front();
    int32_t out = sentinel;
    CHECK(borrower.invoke_i32(frames.borrowed, "Run", unary, &input, 1, out) == 0 && out == expected);
    CHECK(frames.visits == 3 && frames.passed && notifications == 1);
    check_invalid(provider, original, frames.original);
    out = sentinel;
    CHECK(borrower.invoke_i32(frames.borrowed, "Run", unary, &input, 1, out, 100, 2) == 7);
    CHECK(out == sentinel);
    cycle.verify(borrower, module);
    CHECK(borrower.unload() == 0 && notifications == 1);
}

void test_initializers(const std::string& directory) {
    const Inputs modules{read_dll(directory, "Middle"), read_dll(directory, "Leaf")};
    const Inputs caller{read_dll(directory, "Probe")};
    std::ifstream oracle(directory + "/initializers.txt");
    int32_t input, expected;
    uint32_t token;
    std::string cause;
    CHECK(oracle >> input >> expected >> token >> cause);
    CHECK(cause == "OverflowException" && (token >> 24) == 6);
    LoadContext provider({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
    const auto middle = provider.load(modules, platform);
    LoadContext disabled(share(middle));
    CHECK(rejects(5, [&] { disabled.load(caller, platform); }));
    CHECK(disabled.unload() == 0);
    LoadContext borrower(share(middle), VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
    const auto root = borrower.load(caller, platform);
    const auto probe = borrower.resolve(root, "Probe");
    const auto good = provider.resolve(middle, "Linked.MiddleInit");
    const auto bad = provider.resolve(middle, "Linked.MiddleFailure");
    const auto identity = provider.describe(good).mvid;
    int32_t out = sentinel;
    // A four-instruction Read cannot initialize a new cell at depth 1.
    CHECK(provider.invoke_i32(good, "Read", unary, &input, 1, out, 4, 1) == 7 && out == sentinel);
    CHECK(borrower.invoke_i32(probe, "Read", unary, &input, 1, out) == 0 && out == expected);
    out = sentinel;
    CHECK(provider.invoke_i32(good, "Read", unary, &input, 1, out, 4, 1) == 0 && out == expected);
    InvocationError error{};
    out = sentinel;
    CHECK(provider.invoke_i32(bad, "Read", unary, &input, 1, out, 100, 8, &error) == 6);
    CHECK(!error.cached && error.initializer_token == token && error.initializer_mvid == identity);
    CHECK(out == sentinel);
    const auto original = error;
    CHECK(provider.unload() == 0);
    CHECK(borrower.invoke_i32(probe, "Fail", unary, &input, 1, out, 100, 8, &error) == 6);
    CHECK(error.cached && error.initializer_token == token && error.initializer_mvid == identity);
    CHECK(error.token == original.token && error.mvid == original.mvid && error.il_offset == original.il_offset);
    CHECK(out == sentinel);
    const auto fresh = provider.load(modules, platform);
    const auto isolated = provider.resolve(fresh, "Linked.MiddleInit");
    CHECK(provider.invoke_i32(isolated, "Read", unary, &input, 1, out, 4, 1) == 7 && out == sentinel);
    const auto failed = provider.resolve(fresh, "Linked.MiddleFailure");
    CHECK(provider.invoke_i32(failed, "Read", unary, &input, 1, out, 100, 8, &error) == 6);
    CHECK(!error.cached && error.initializer_token == token && out == sentinel);
    CHECK(borrower.invoke_i32(probe, "Read", unary, &input, 1, out) == 0 && out == expected);
    CHECK(borrower.unload() == 0 && provider.unload() == 0);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 4);
        const Cycle cycle(argv[1]);
        test_generations(cycle);
        test_owner_destruction(cycle);
        test_rollback(cycle, argv[1]);
        test_satellite_authority(cycle, argv[1]);
        test_satellite_platform(cycle, argv[3]);
        test_busy_and_thread(cycle);
        test_active_frames(cycle);
        test_initializers(argv[2]);
        std::puts("NovaCLR lifetime: generations, destruction, rollback, satellite ownership and platform, "
                  "thread ownership, active frames, initializers OK");
        return 0;
    } catch (const ParseError& error) {
        std::fprintf(stderr, "%d at %zu: %s\n", error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
