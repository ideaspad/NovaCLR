#include "vm/loading/load_context.h"

#include "metadata/pe.h"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace novaclr::vm::loading;
using novaclr::metadata::ParseError;
using Bytes = std::vector<uint8_t>;

constexpr int distinct_rounds = 16;
constexpr int identical_rounds = 2;
constexpr int rounds = distinct_rounds + identical_rounds;
constexpr int32_t sentinel = 123456;
const std::vector<std::string> platform{
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"
};

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Operation>
void expect_rejection(int32_t status, Operation operation, const char* message) {
    try {
        operation();
    } catch (const ParseError& error) {
        if (error.status == status && error.reason && *error.reason) {
            return;
        }
        throw;
    }
    throw std::runtime_error(message);
}

// Both owners publish their handles before reading the other slot. The
// callback barrier also forces both load operations to be in flight together.
class Rendezvous {
public:
    void meet() {
        std::unique_lock<std::mutex> lock(mutex_);
        require(!cancelled_, "peer failed");
        if (waiting_) {
            waiting_ = false;
            ++phase_;
            ready_.notify_one();
            return;
        }
        waiting_ = true;
        const auto phase = phase_;
        require(ready_.wait_for(lock, std::chrono::seconds(20),
                                [&] { return cancelled_ || phase_ != phase; }),
                "peer did not reach barrier");
        require(!cancelled_, "peer failed");
    }

    void cancel() {
        std::lock_guard<std::mutex> lock(mutex_);
        cancelled_ = true;
        ready_.notify_one();
    }

private:
    std::mutex mutex_;
    std::condition_variable ready_;
    int phase_ = 0;
    bool waiting_ = false;
    bool cancelled_ = false;
};

struct Sample {
    int32_t argument, direct, linked;
};

struct Variant {
    Bytes image;
    std::string mvid;
    uint32_t outer_rid, inner_rid;
    std::string marker;
    uint32_t member, definition, flags, impl_flags;
    std::string signature;
    std::array<Sample, 5> calls;
};

struct Fixtures {
    std::vector<Bytes> chain;
    std::array<Variant, 2> variants;
};

Bytes read_image(const std::string& folder, const std::string& name) {
    std::ifstream stream(folder + "/" + name + ".dll", std::ios::binary);
    require(stream.is_open(), "missing assembly");
    return Bytes(std::istreambuf_iterator<char>{stream}, {});
}

Fixtures read_fixtures(const std::string& forwarders, const std::string& probe) {
    Fixtures result{};
    result.chain = {read_image(probe, "Caller"), read_image(forwarders, "Facade"),
                    read_image(forwarders, "Relay")};
    std::ifstream oracle(probe + "/expected.txt");
    for (size_t i = 0; i < result.variants.size(); ++i) {
        auto& variant = result.variants[i];
        variant.image = read_image(probe, i == 0 ? "First" : "Second");
        oracle >> variant.mvid >> variant.outer_rid >> variant.inner_rid >> variant.marker;
        oracle >> variant.member >> variant.definition >> variant.flags >> variant.impl_flags >> variant.signature;
        for (auto& sample : variant.calls) {
            oracle >> sample.argument >> sample.direct >> sample.linked;
        }
        require(!oracle.fail() && variant.mvid.size() == 32 && (variant.member >> 24) == 10 &&
                (variant.definition >> 24) == 6 && !variant.signature.empty(), "incomplete CLR observations");
    }
    std::string extra;
    require(!(oracle >> extra) && oracle.eof(), "unexpected CLR observations");
    const auto& a = result.variants[0];
    const auto& b = result.variants[1];
    require(a.mvid != b.mvid && a.marker != b.marker && a.outer_rid == b.outer_rid &&
            a.inner_rid == b.inner_rid && a.member == b.member && a.definition == b.definition &&
            a.signature == b.signature, "need distinct images with matching tokens and signatures");
    for (size_t i = 0; i < a.calls.size(); ++i) {
        require(a.calls[i].argument == b.calls[i].argument && a.calls[i].linked != b.calls[i].linked &&
                a.calls[i].direct != b.calls[i].direct, "need distinct results on the same input");
    }
    return result;
}

struct Handles {
    AssemblyHandle root, impl;
    TypeHandle entry, outer;
};

struct Pair {
    Rendezvous barrier;
    Handles published[2];
    bool passed[2]{};
};

// The caller and the implementation deliberately have the same MethodDef
// number. A linked execution must actually enter both frames in order.
struct Entries {
    Rendezvous& barrier;
    const uint32_t method;
    uint32_t count = 0;
    bool valid = true;
    bool synchronize = false;

    static void enter(void* observer, uint32_t token, uint32_t depth) noexcept {
        auto& self = *static_cast<Entries*>(observer);
        ++self.count;
        self.valid &= token == self.method && depth == self.count;
        if (depth == 2 && self.synchronize) {
            self.synchronize = false;
            try {
                self.barrier.meet();
            } catch (...) {
                // Never unwind through a runtime observer.
                self.valid = false;
            }
        }
    }

    void expect(uint32_t frames) {
        require(valid && count == frames, "unexpected method entry or call depth");
        count = 0;
    }
};

template<class Sequence>
std::string hex(const Sequence& id) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (auto byte : id) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

void reject_handles(const LoadContext& context, const Handles& handles, uint32_t member) {
    expect_rejection(2, [&] { context.dependency(handles.root, 2); }, "accepted foreign or stale root");
    expect_rejection(2, [&] { context.describe_member(handles.root, member); }, "accepted foreign or stale member");
    expect_rejection(2, [&] { context.resource(handles.impl, "Marker"); }, "accepted foreign or stale resource");
    expect_rejection(2, [&] { context.describe(handles.outer); }, "accepted foreign or stale type");
    const int32_t argument = 19;
    int32_t result = sentinel;
    require(context.invoke_i32(handles.entry, "Run", "i32(i32)", &argument, 1, result) == 2 &&
            result == sentinel, "foreign or stale call must preserve output");
}

Bytes verify(const LoadContext& context, const Handles& handles, const Variant& expected, Entries& entries) {
    const auto facade = context.dependency(handles.root, 2);
    const auto inner_type = context.resolve(facade, "Example.Outer+Inner");
    const auto outer_type = context.resolve(handles.impl, "Example.Outer");
    require(context.same_type(handles.outer, context, outer_type) &&
            !context.same_type(handles.outer, context, inner_type), "incorrect definition equality");
    const auto nested = context.describe(inner_type);
    const auto forwarded = context.describe(handles.outer);
    const auto direct = context.describe(outer_type);
    require(hex(forwarded.mvid) == expected.mvid && nested.mvid == forwarded.mvid &&
            direct.mvid == forwarded.mvid && forwarded.type_rid == expected.outer_rid &&
            direct.type_rid == expected.outer_rid && nested.type_rid == expected.inner_rid,
            "forwarded definition differs from CLR");
    const auto method = context.describe_member(handles.root, expected.member);
    require(method.type.assembly == direct.assembly && method.type.mvid == direct.mvid &&
            method.type.type_rid == direct.type_rid && method.token == expected.definition &&
            method.flags == expected.flags && method.impl_flags == expected.impl_flags &&
            hex(method.signature) == expected.signature, "forwarded method differs from CLR");
    const auto value = context.resource(handles.impl, "Marker");
    require(std::string(value.begin(), value.end()) == expected.marker, "resource crossed context");
    entries.expect(0); // Neither an invalid handle nor a metadata query may run IL.
    for (const auto& sample : expected.calls) {
        int32_t result = sentinel;
        require(context.invoke_i32(handles.outer, "Apply", "i32(i32)", &sample.argument, 1, result) == 0 &&
                result == sample.direct, "direct call differs from CLR");
        entries.expect(1);
        result = sentinel;
        require(context.invoke_i32(handles.entry, "Run", "i32(i32)", &sample.argument, 1, result) == 0 &&
                result == sample.linked, "linked call differs from CLR");
        entries.expect(2);
    }
    return value;
}

void run_owner(Pair& pair, int lane, const Fixtures& fixtures) {
    int round = 0;
    try {
        const Variant* current = nullptr;
        int supplies = 0, declines = 0, unloads = 0;
        Entries entries{pair.barrier, fixtures.variants[0].definition};
        LoadEvents events;
        events.observer = &entries;
        events.on_enter = Entries::enter;
        events.resolving.emplace_back([&](const ResolutionRequest& request) {
            require(request.assembly == "Impl, Version=1.2.3.4, Culture=neutral, PublicKeyToken=null, Flags=0",
                    "unexpected dependency request");
            if (!current) {
                ++declines;
                return Resolution{};
            }
            pair.barrier.meet();
            ++supplies;
            return Resolution{ResolutionDecision::Supply, current->image};
        });
        events.unloading.emplace_back([&] {
            if (round >= distinct_rounds) {
                pair.barrier.meet();
            }
            ++unloads;
        });
        LoadContext context(std::move(events));
        auto& own = pair.published[lane];
        const auto& peer = pair.published[1 - lane];
        for (; round < rounds; ++round) {
            // End with each identical image in both contexts. Even a full
            // MVID and token match does not grant access to a peer's handles.
            const bool identical = round >= distinct_rounds;
            const auto& expected = fixtures.variants[identical ? round - distinct_rounds : (round + lane) % 2];
            current = &expected;
            const auto root = context.load(fixtures.chain, platform);
            require(supplies == round + 1, "dependency reused across generations");
            if (round != 0) {
                reject_handles(context, own, expected.member);
            }
            const auto facade = context.dependency(root, 2);
            const auto impl = context.dependency(context.dependency(facade, 1), 1);
            own = {root, impl, context.resolve(root, "Example.Entry"), context.resolve(facade, "Example.Outer")};
            pair.barrier.meet();
            reject_handles(context, peer, expected.member);
            expect_rejection(2, [&] { context.same_type(own.outer, context, peer.outer); },
                             "accepted another owner's type for equality");
            entries.synchronize = true;
            const auto saved = verify(context, own, expected, entries);
            require(!entries.synchronize, "no overlapping implementation frames");
            pair.barrier.meet();

            // Vary both the unloading owner and the image that remains active.
            const bool early = lane == (round / 2) % 2;
            if (identical) {
                require(context.unload() == 0, "concurrent unload failed");
                reject_handles(context, own, expected.member);
            } else if (early) {
                require(context.unload() == 0, "early unload failed");
                reject_handles(context, own, expected.member);
                current = nullptr;
                expect_rejection(4, [&] { context.load(fixtures.chain, platform); },
                                 "borrowed the other context's private dependency");
            }
            pair.barrier.meet();
            if (!identical && !early) {
                reject_handles(context, peer, expected.member);
                verify(context, own, expected, entries);
                require(context.unload() == 0, "late unload failed");
                reject_handles(context, own, expected.member);
            }
            require(context.unload() == 0 && unloads == round + 1, "unload notification count");
            entries.expect(0);
            require(std::string(saved.begin(), saved.end()) == expected.marker, "resource copy did not survive");
            pair.barrier.meet();
        }
        require(declines == distinct_rounds / 2, "missing-generation callback count");
        pair.passed[lane] = true;
        return;
    } catch (const ParseError& error) {
        std::fprintf(stderr, "owner %d round %d: %d at %zu: %s\n", lane, round,
                     error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "owner %d round %d: %s\n", lane, round, error.what());
    } catch (...) {
        std::fprintf(stderr, "owner %d round %d: unexpected failure\n", lane, round);
    }
    pair.barrier.cancel();
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "expected assembly and probe fixture directories");
        const auto fixtures = read_fixtures(argv[1], argv[2]);
        Pair pair;
        std::thread worker([&] { run_owner(pair, 1, fixtures); });
        run_owner(pair, 0, fixtures);
        worker.join();
        require(pair.passed[0] && pair.passed[1], "parallel isolation failed");
        const int checks = 2 * rounds + distinct_rounds;
        const size_t calls = checks * fixtures.variants[0].calls.size();
        std::printf("NovaCLR: 2 owners, %d generations, %d missing closures, %d member lookups, "
                    "%zu direct and %zu linked calls, %d overlapping leaf pairs OK\n",
                    2 * rounds, distinct_rounds, checks, calls, calls, rounds);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
