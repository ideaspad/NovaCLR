#include "il/write_summary.h"

#include <cstdio>
#include <initializer_list>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::il;
using Index = std::uint32_t;
using Body = std::initializer_list<std::uint8_t>;
constexpr WriteArgument i4{11, 8};
constexpr WriteArgument u4{12, 9};
constexpr WriteArgument plain{};

#define CHECK(test) do { if (!(test)) throw __LINE__; } while (false)

WriteSummary analyze(Body body, std::initializer_list<WriteArgument> args = {i4},
                     const WriteSummary* callee = nullptr, bool eh = false,
                     Index* budget = nullptr) {
    WriteInput input{};
    input.il = {body.begin(), static_cast<Index>(body.size())};
    input.arguments = args;
    input.max_stack = 5;
    input.local_count = 1;
    input.has_eh = eh;
    input.context = &callee;
    input.resolve_call = [](void* context, Index token, Index) {
        return token == 0x06000001 ? *static_cast<const WriteSummary**>(context) : nullptr;
    };
    input.resolve_type = [](void*, Index token) { return token == 0x1b000001 ? i4.referent : 0u; };
    Index ordinary = 10000;
    return summarize_writes(input, budget ? *budget : ordinary);
}

void paths() {
    // Two normal exits. Removing either store invalidates must.
    const auto both = analyze({3, 0x2c, 4, 2, 0x16, 0x54, 0x2a, 2, 0x17, 0x54, 0x2a}, {i4, plain});
    CHECK(both.permits(0) && !both.permits(1) && !both.permits(2));
    const auto one = analyze({3, 0x2c, 4, 2, 0x16, 0x54, 0x2a, 0x2a}, {i4, plain});
    CHECK(one.complete && one.arguments[0].may_write && !one.arguments[0].must_write_normal);
    // Reads on exceptional paths are still incoming requirements.
    const auto ex = analyze({3, 0x2c, 4, 2, 0x16, 0x54, 0x2a, 2, 0x4a, 0x26, 0x14, 0x7a}, {i4, plain});
    CHECK(ex.complete && ex.arguments[0].must_write_normal);
    CHECK(ex.arguments[0].read_before_write && !ex.permits(0));
    CHECK(analyze({3, 0x2c, 4, 2, 0x16, 0x54, 0x2a, 0x14, 0x7a}, {i4, plain}).permits(0));
    CHECK(!analyze({2, 0x16, 0x54, 0x2a}, {i4}, nullptr, true).complete);
    const auto never = analyze({2, 0x16, 0x54, 0x14, 0x7a});
    CHECK(never.complete && !never.reach_normal && !never.permits(0));
    const auto nested = analyze({2, 0x28, 1, 0, 0, 6, 2, 0x17, 0x54, 0x2a}, {i4}, &never);
    CHECK(nested.complete && nested.may_call && !nested.reach_normal && !nested.permits(0));
    // The fallthrough reaches ret first. A later predecessor invalidates
    // the store and the no-read assumption at the join.
    const auto late = analyze({3, 0x2c, 5, 2, 0x17, 0x54, 0x2b, 4, 0x2b, 0, 0x2b, 0,
                               2, 0x4a, 0x26, 0x2a}, {i4, plain});
    CHECK(late.complete && late.arguments[0].read_before_write && !late.arguments[0].must_write_normal);
    const auto zero = analyze({0x2b, 3, 2, 0x16, 0x54, 3, 0x2d, 0xfa, 0x2a}, {i4, plain});
    CHECK(zero.complete && !zero.permits(0) && zero.arguments[0].may_write);
    CHECK(analyze({2, 0x16, 0x54, 3, 0x2d, 0xfa, 0x2a}, {i4, plain}).permits(0));
    const auto sw = analyze({3, 0x45, 1, 0, 0, 0, 3, 0, 0, 0, 2, 0x16, 0x54, 0x2a}, {i4, plain});
    CHECK(sw.complete && !sw.permits(0) && sw.arguments[0].may_write);
}

void forwarding() {
    const auto two = analyze({2, 3, 0x54, 4, 2, 0x4a, 0x54, 0x2a}, {i4, plain, i4});
    CHECK(two.permits(0) && two.permits(2) && !two.may_call);
    const auto remap = analyze({3, 4, 2, 0x28, 1, 0, 0, 6, 0x2a}, {i4, i4, plain}, &two);
    CHECK(remap.may_call && remap.permits(0) && remap.permits(1) && !remap.permits(2));
    const auto incoming = analyze({2, 0x17, 0x54, 3, 0x4a, 0x26, 0x2a}, {i4, i4});
    CHECK(incoming.permits(0) && incoming.arguments[1].read_before_write);
    const auto alias = analyze({2, 2, 0x28, 1, 0, 0, 6, 0x2a}, {i4}, &incoming);
    CHECK(alias.complete && alias.arguments[0].must_write_normal && !alias.permits(0));
    CHECK(!analyze({2, 3, 0x28, 1, 0, 0, 6, 0x2a}, {i4, u4}, &incoming).complete);
    CHECK(!analyze({2, 0x28, 1, 0, 0, 6, 0x2a}).complete);
    CHECK(!analyze({2, 0x6f, 1, 0, 0, 6, 0x2a}, {i4}, &alias).complete);
    auto unsafe = alias;
    unsafe.arguments[0].may_escape = true;
    CHECK(!analyze({2, 0x28, 1, 0, 0, 6, 0x2a}, {i4}, &unsafe).complete);
    unsafe.complete = false;
    CHECK(!analyze({2, 0x28, 1, 0, 0, 6, 0x2a}, {i4}, &unsafe).complete);
}

void cleanups() {
    using Region = ir::ExceptionRegion;
    const auto inspect = [](Body body, std::initializer_list<Region> regions, Index* budget = nullptr) {
        WriteInput input{};
        input.il = {body.begin(), static_cast<Index>(body.size())};
        input.arguments = {i4, i4, plain};
        input.local_count = 1;
        input.max_stack = 3;
        input.has_eh = true;
        input.regions = regions;
        Index ordinary = 10000;
        return summarize_writes(input, budget ? *budget : ordinary);
    };
    const Body write = {0xde, 4, 2, 0x17, 0x54, 0xdc, 0x2a};
    const Region cleanup{2, 0, 2, 2, 4, 0};
    CHECK(inspect(write, {cleanup}).permits(0));
    const auto fault = inspect(write, {{4, 0, 2, 2, 4, 0}});
    CHECK(fault.complete && fault.arguments[0].may_write && !fault.permits(0));
    const auto never = inspect({0xde, 2, 0x14, 0x7a, 0x2a}, {{2, 0, 2, 2, 2, 0}});
    CHECK(never.complete && !never.reach_normal && !never.permits(0));

    // Catches must be considered even if the normal edge writes. A
    // rethrow, unlike a catch that leaves normally, is not a caller exit.
    const Region handler{0, 0, 5, 5, 3, 17};
    CHECK(inspect({2, 0x17, 0x54, 0xde, 3, 0x26, 0xfe, 0x1a, 0x2a}, {handler}).permits(0));
    const auto skipped = inspect({2, 0x17, 0x54, 0xde, 3, 0x26, 0xde, 0, 0x2a}, {handler});
    CHECK(skipped.complete && !skipped.permits(0));
    // The finally could read the output on exceptional entry before
    // the normal store. A mutable ref local must not retain an old origin.
    const auto read = inspect({2, 0x17, 0x54, 0xde, 4, 2, 0x4a, 0x26, 0xdc, 0x2a},
                              {{2, 0, 5, 5, 4, 0}});
    CHECK(read.complete && read.arguments[0].read_before_write && !read.permits(0));
    CHECK(!inspect({2, 0x0a, 0xde, 4, 6, 0x17, 0x54, 0xdc, 0x2a},
                   {{2, 0, 4, 4, 4, 0}}).complete);

    // Each leave writes a different argument before cleanup and the
    // complementary one afterwards. Merging their resume states fails.
    const Body split = {4, 0x2c, 5, 2, 0x17, 0x54, 0xde, 6, 3, 0x17, 0x54, 0xde, 5, 0xdc,
                        3, 0x17, 0x54, 0x2a, 2, 0x17, 0x54, 0x2a};
    const Region shared{2, 0, 13, 13, 1, 0};
    Index budget = 10000;
    const auto both = inspect(split, {shared}, &budget);
    CHECK(both.permits(0) && both.permits(1));
    budget = 10000 - budget - 1;
    try {
        inspect(split, {shared}, &budget);
        CHECK(false);
    } catch (const Failure& error) {
        CHECK(error.code == Error::LimitExceeded);
    }
    // A normal cleanup containing its own try/finally must resume twice.
    CHECK(inspect({0xde, 7, 0xde, 4, 2, 0x17, 0x54, 0xdc, 0xdc, 0x2a},
                  {{2, 2, 2, 4, 4, 0}, {2, 0, 2, 2, 7, 0}}).permits(0));
    try {
        inspect({0x2b, 1, 0xdc, 0x2a}, {{2, 0, 2, 2, 1, 0}});
        CHECK(false);
    } catch (const Failure& error) {
        CHECK(error.code == Error::BadImage && error.il_offset == 0);
    }
}

void field_composition() {
    const auto inspect = [](Body body, const WriteSummary* a = nullptr, const WriteSummary* b = nullptr) {
        WriteInput input{};
        input.il = {body.begin(), static_cast<Index>(body.size())};
        input.arguments = {{21, 0}};
        input.max_stack = 4;
        const WriteSummary* calls[] = {a, b};
        input.context = calls;
        input.resolve_call = [](void* context, Index token, Index) -> const WriteSummary* {
            if (token < 0x06000001 || token > 0x06000002) return nullptr;
            return static_cast<const WriteSummary**>(context)[token - 0x06000001];
        };
        input.resolve_type = [](void*, Index token) { return token == 0x1b000001 ? 21u : 0u; };
        input.field = [](void*, Index token, Index type) {
            if (type != 21) return WriteField{};
            if (token == 0x04000001) return WriteField{0, 2};
            if (token == 0x04000002) return WriteField{1, 2};
            if (token == 0x04000040) return WriteField{63, 64};
            return WriteField{};
        };
        Index remaining = 10000;
        return summarize_writes(input, remaining);
    };
    const auto left = inspect({2, 0x17, 0x7d, 1, 0, 0, 4, 0x2a});
    const auto right = inspect({2, 2, 0x7b, 1, 0, 0, 4, 0x7d, 2, 0, 0, 4, 0x2a});
    CHECK(left.complete && !left.permits(0) && left.arguments[0].fields.guaranteed == 1);
    CHECK(right.complete && !right.permits(0) && right.arguments[0].fields.required == 1);
    CHECK(right.arguments[0].fields.guaranteed == 2 && right.arguments[0].fields.possible == 2);
    const Body forward = {2, 0x28, 1, 0, 0, 6, 2, 0x28, 2, 0, 0, 6, 0x2a};
    CHECK(inspect(forward, &left, &right).permits(0));
    CHECK(!inspect(forward, &left, &left).permits(0));
    const auto reversed = inspect(forward, &right, &left);
    CHECK(reversed.complete && !reversed.permits(0) && reversed.arguments[0].must_write_normal);
    CHECK(reversed.arguments[0].fields.required == 1);
    // Whole-object reads need only the fields not yet written on this path.
    const auto read = inspect({2, 0x17, 0x7d, 1, 0, 0, 4, 2, 0x71, 1, 0, 0, 0x1b, 0x26, 0x2a});
    CHECK(read.complete && read.arguments[0].fields.required == 2);
    const auto maybe = inspect({0x17, 0x2c, 7, 2, 0x17, 0x7d, 2, 0, 0, 4, 0x2a});
    CHECK(maybe.complete && !maybe.arguments[0].fields.guaranteed && maybe.arguments[0].fields.possible == 2);
    CHECK(!inspect(forward, &left, &maybe).permits(0));
    // Both formals are mapped before any writes from the call become visible.
    auto pair = left;
    pair.arguments.push_back(right.arguments[0]);
    const auto aliased = inspect({2, 2, 0x28, 1, 0, 0, 6, 0x2a}, &pair);
    CHECK(aliased.complete && !aliased.permits(0) && aliased.arguments[0].must_write_normal);
    auto invalid = right;
    invalid.arguments[0].fields.count = 3;
    CHECK(!inspect(forward, &left, &invalid).complete);
    invalid = right;
    invalid.arguments[0].fields.possible = 0;
    CHECK(!inspect(forward, &left, &invalid).complete);
    invalid = right;
    invalid.arguments[0].fields.count = 65;
    CHECK(!inspect(forward, &left, &invalid).complete);
    const auto high = inspect({2, 0x17, 0x7d, 0x40, 0, 0, 4, 0x2a});
    CHECK(high.complete && high.arguments[0].fields.guaranteed == (std::uint64_t{1} << 63));
}

void projections() {
    // Root 21 owns a pair (type 22) and an i4. Field order in the
    // flattened description is independent of physical field placement.
    const auto inspect = [](Body body, bool padded, const WriteSummary* nested = nullptr) {
        WriteInput input{};
        input.il = {body.begin(), static_cast<Index>(body.size())};
        input.arguments = {{21, 0}};
        input.max_stack = 4;
        input.context = &nested;
        input.access = &padded;
        input.resolve_type = [](void*, Index token) { return token == 0x1b000001 ? 21u : 0u; };
        input.resolve_call = [](void* context, Index token, Index) {
            return token == 0x06000001 ? *static_cast<const WriteSummary**>(context) : nullptr;
        };
        input.field = [](void* p, Index token, Index type) {
            const bool gap = *static_cast<bool*>(p);
            if (type == 21 && token == 0x04000001) return WriteField{0, 3, 2, 22, 0, gap};
            if (type == 21 && token == 0x04000002) return WriteField{2, 3, 1, 11, 8, gap};
            if (type == 22 && token == 0x04000003) return WriteField{0, 2, 1, 11, 8, false};
            if (type == 22 && token == 0x04000004) return WriteField{1, 2, 1, 11, 8, false};
            return WriteField{};
        };
        Index remaining = 10000;
        return summarize_writes(input, remaining);
    };
    const Body fields = {
        2, 0x7c, 1, 0, 0, 4, 0x7c, 3, 0, 0, 4, 0x17, 0x54, // pair.left = 1
        2, 0x7c, 1, 0, 0, 4, 0x25, 0x7b, 3, 0, 0, 4, 0x7d, 4, 0, 0, 4,
        2, 0x17, 0x7d, 2, 0, 0, 4, 0x2a};
    CHECK(inspect(fields, false).permits(0));
    const auto logical = inspect(fields, true);
    CHECK(logical.complete && !logical.permits(0) && !logical.arguments[0].must_write_normal);
    const auto& covered = logical.arguments[0].fields;
    CHECK(covered.padded && covered.guaranteed == 7 && !covered.required);
    const auto early = inspect({2, 0x7c, 1, 0, 0, 4, 0x7b, 4, 0, 0, 4, 0x26, 0x2a}, true);
    CHECK(early.complete && early.arguments[0].fields.required == 2);
    WriteSummary whole_pair;
    whole_pair.complete = true;
    whole_pair.arguments.push_back({false, true, true, false, 22});
    const Body forward = {2, 0x7c, 1, 0, 0, 4, 0x28, 1, 0, 0, 6,
                          2, 0x7c, 2, 0, 0, 4, 0x17, 0x54, 0x2a};
    CHECK(inspect(forward, false, &whole_pair).permits(0));
    CHECK(!inspect(forward, true, &whole_pair).permits(0));
    const Body load_whole = {2, 0x7c, 1, 0, 0, 4, 0x28, 1, 0, 0, 6,
                             2, 0x17, 0x7d, 2, 0, 0, 4, 2, 0x71, 1, 0, 0, 0x1b, 0x26, 0x2a};
    CHECK(!inspect(load_whole, true, &whole_pair).complete);
    CHECK(inspect(load_whole, false, &whole_pair).permits(0));
    // A child projection cannot redefine its parent's field span.
    whole_pair.arguments[0].fields = {1, 0, 1, 1};
    CHECK(!inspect(forward, false, &whole_pair).complete);
    CHECK((WriteField{63, 64, 2}.mask() == 0));
    CHECK((WriteField{0, 64, 64}.mask() == UINT64_MAX));
}

void argument_slots() {
    // Rebinding a formal never writes its old referent.
    const auto both = analyze({2, 0x17, 0x54, 3, 0x10, 0, 2, 0x18, 0x54, 0x2a}, {i4, i4});
    CHECK(both.permits(0) && both.permits(1));
    const auto moved = analyze({3, 0x10, 0, 2, 0x18, 0x54, 0x2a}, {i4, i4});
    CHECK(moved.complete && !moved.permits(0) && moved.permits(1));
    CHECK(!moved.arguments[0].may_write);
    const auto read = analyze({2, 0x17, 0x54, 3, 0x10, 0, 2, 0x4a, 0x26, 2, 0x18, 0x54, 0x2a},
                              {i4, i4});
    CHECK(read.permits(0) && !read.permits(1) && read.arguments[1].read_before_write);
    CHECK(!analyze({3, 0x10, 0, 2, 0x18, 0x54, 0x2a}, {i4, u4}).complete);
    CHECK(!analyze({4, 0x2c, 3, 3, 0x10, 0, 2, 0x18, 0x54, 0x2a}, {i4, i4, plain}).complete);
    CHECK(analyze({0x17, 0x10, 1, 2, 3, 0x54, 0x2a}, {i4, plain}).permits(0));

    const auto nominal = [](Body body, Index type) {
        WriteInput input{};
        input.il = {body.begin(), static_cast<Index>(body.size())};
        input.arguments = {{type, 0}};
        input.max_stack = 2;
        input.storage_element = [](void*, Index id) -> std::uint8_t {
            if (id == 11) return 0x12; // nominal reference
            if (id == 12) return 5;    // byte-backed enum
            return 0;
        };
        Index budget = 1000;
        return summarize_writes(input, budget);
    };
    const Body reference = {2, 0x14, 0x51, 0x2a};
    const Body narrow = {2, 0x17, 0x52, 0x2a};
    CHECK(nominal(reference, 11).permits(0));
    CHECK(nominal(narrow, 12).permits(0));
    CHECK(!nominal(reference, 12).complete);
    CHECK(!nominal(narrow, 11).complete);
    CHECK(!nominal(reference, 13).complete);
    CHECK(!nominal({2, 0x17, 0x54, 0x2a}, 12).complete);
}

void source_masks() {
    // One callee copies first into second. A scratch local can occupy
    // either position, so the method identity alone is not a cache key.
    const Body copy = {3, 2, 0x4a, 0x54, 0x2a};
    struct Cache {
        WriteSummary source, destination, both, instance;
        std::vector<WriteSources> seen;
        bool stale = false;
    };
    Cache cache{analyze(copy, {i4, plain}), analyze(copy, {plain, i4}), analyze(copy, {i4, i4}),
                analyze({3, 0x17, 0x54, 0x2a}, {plain, i4}), {}};
    auto inspect = [&](Body body) {
        WriteInput input{};
        input.il = {body.begin(), static_cast<Index>(body.size())};
        input.arguments = {i4, i4, plain};
        input.max_stack = 2;
        input.local_count = 1;
        input.context = &cache;
        input.field = [](void*, Index token, Index owner) {
            return !owner && token == 0x04000001 ? WriteField{0, 1} : WriteField{};
        };
        input.plain_call = [](void*, Index, bool) { return PlainCall{true, 2, false}; };
        input.resolve_forward = [](void* context, Index token, Index, bool virt,
                                   const WriteSources& sources) -> const WriteSummary* {
            auto& data = *static_cast<Cache*>(context);
            data.seen.push_back(sources);
            if (virt) return token == 0x06000002 ? &data.instance : nullptr;
            if (token != 0x06000001) return nullptr;
            if (data.stale || sources == WriteSources{0, 1}) return &data.destination;
            if (sources == WriteSources{1, 0}) return &data.source;
            if (sources == WriteSources{1, 1}) return &data.both;
            return nullptr;
        };
        cache.seen.clear();
        Index remaining = 10000;
        return summarize_writes(input, remaining);
    };

    const Body mixed = {0x17, 0x0a, 0x12, 0, 2, 0x28, 1, 0, 0, 6,
                        3, 0x12, 0, 0x28, 1, 0, 0, 6, 0x2a};
    const auto split = inspect(mixed);
    CHECK(split.permits(0) && !split.permits(1));
    CHECK(split.arguments[1].read_before_write && !split.arguments[1].may_write);
    CHECK((cache.seen == std::vector<WriteSources>{{0, 1}, {1, 0}}));
    cache.stale = true;
    CHECK(!inspect(mixed).complete);
    cache.stale = false;

    // Copy from an independent field, then reverse the two operands.
    const auto from = inspect({4, 0x7c, 1, 0, 0, 4, 2, 0x28, 1, 0, 0, 6, 0x2a});
    CHECK(from.permits(0) && (cache.seen == std::vector<WriteSources>{{0, 1}}));
    const auto into = inspect({2, 4, 0x7c, 1, 0, 0, 4, 0x28, 1, 0, 0, 6, 0x2a});
    CHECK(into.complete && !into.permits(0) && into.arguments[0].read_before_write);
    CHECK((cache.seen == std::vector<WriteSources>{{1, 0}}));
    CHECK(!inspect({4, 0x7c, 2, 0, 0, 4, 0x26, 0x2a}).complete);
    CHECK(!inspect({4, 2, 0x7d, 1, 0, 0, 4, 0x2a}).complete);

    const auto alias = inspect({2, 2, 0x28, 1, 0, 0, 6, 0x2a});
    CHECK((cache.seen == std::vector<WriteSources>{{1, 1}}));
    CHECK(alias.complete && alias.arguments[0].must_write_normal && !alias.permits(0));
    const auto scratch = inspect({0x17, 0x0a, 0x12, 0, 0x12, 0, 0x28, 1, 0, 0, 6, 0x2a});
    CHECK(cache.seen.empty() && scratch.complete && scratch.may_call && !scratch.permits(0));
    CHECK(inspect({4, 2, 0x6f, 2, 0, 0, 6, 0x2a}).permits(0));
    CHECK((cache.seen == std::vector<WriteSources>{{0, 1}}));
    CHECK(!inspect({4, 2, 0x6f, 3, 0, 0, 6, 0x2a}).complete);
}

void storage() {
    CHECK(analyze({2, 0x0a, 6, 0x16, 0x54, 0x2a}).permits(0));
    CHECK(analyze({2, 0xfe, 0x15, 1, 0, 0, 0x1b, 0x2a}).permits(0));
    CHECK(analyze({2, 0x16, 0x81, 1, 0, 0, 0x1b, 0x2a}).permits(0));
    CHECK(!analyze({2, 0x16, 0x81, 1, 0, 0, 0x1b, 0x2a}, {u4}).complete);
    CHECK(!analyze({2, 0x16, 0x52, 0x2a}).complete);
    CHECK(!analyze({2, 0x16, 0x7d, 1, 0, 0, 4, 0x2a}).complete);
    CHECK(!analyze({2, 0x16, 0x54, 2, 0x2a}).complete);
    CHECK(!analyze({4, 0x2c, 3, 2, 0x2b, 1, 3, 0x17, 0x54, 0x2a}, {i4, i4, plain}).complete);
    CHECK(!analyze({2, 0x16, 0x54, 0x2b, 0xfe}).permits(0));
    Index budget = 1000;
    CHECK(analyze({2, 0x16, 0x54, 0x2a}, {i4}, nullptr, false, &budget).permits(0));
    budget = 1000 - budget - 1;
    try {
        analyze({2, 0x16, 0x54, 0x2a}, {i4}, nullptr, false, &budget);
        CHECK(false);
    } catch (const Failure& failure) {
        CHECK(failure.code == Error::LimitExceeded && failure.il_offset == 3);
    }
}

void padded_and_byref_like_constructors() {
    // Type 30: padded 4-leaf ValueStringBuilder-like struct:
    //   0x04000001: char[] (ordinal 0, span 1, value 40)
    //   0x04000002: Span<char> (ordinal 1, span 2, value 31, carries_borrow=true)
    //   0x04000003: int (ordinal 3, span 1, value 11, elem 8)
    // Type 31: padded 2-leaf Span<char>-like ref struct:
    //   0x04000004: ref char (ordinal 0, span 1, value 0 [direct ref], carries_borrow=true)
    //   0x04000005: int (ordinal 1, span 1, value 11, elem 8)
    // Type 32: unpadded 2-leaf struct claiming nested padded child (must reject!)
    // Type 33: padded 2-leaf ResourceLocator-like struct (int @0, pad, object @8)
    auto inspect = [](Body body, std::initializer_list<WriteArgument> args,
                      const WriteSummary* callee = nullptr, bool returns_value = false) {
        WriteInput input{};
        input.il = {body.begin(), static_cast<Index>(body.size())};
        input.arguments = args;
        input.max_stack = 6;
        input.local_count = 2;
        input.returns_value = returns_value;
        input.context = &callee;
        input.resolve_type = [](void*, Index token) -> Index {
            if (token == 0x1b000001) return 30u;
            if (token == 0x1b000002) return 31u;
            if (token == 0x1b000003) return 33u;
            return 0u;
        };
        input.resolve_call = [](void* context, Index token, Index) {
            return token == 0x06000001 ? *static_cast<const WriteSummary**>(context) : nullptr;
        };
        input.field = [](void*, Index token, Index owner) -> WriteField {
            if (owner == 30) {
                if (token == 0x04000001) return WriteField{0, 4, 1, 40, 0, true, false};
                if (token == 0x04000002) return WriteField{1, 4, 2, 31, 0, true, true};
                if (token == 0x04000003) return WriteField{3, 4, 1, 11, 8, true, false};
            }
            if (owner == 31) {
                if (token == 0x04000004) return WriteField{0, 2, 1, 0, 0, true, true};
                if (token == 0x04000005) return WriteField{1, 2, 1, 11, 8, true, false};
            }
            if (owner == 32) {
                if (token == 0x04000002) return WriteField{0, 2, 2, 31, 0, false, true};
            }
            if (owner == 33) {
                if (token == 0x04000006) return WriteField{0, 2, 1, 11, 8, true, false};
                if (token == 0x04000007) return WriteField{1, 2, 1, 40, 0, true, false};
            }
            return WriteField{};
        };
        Index remaining = 20000;
        return summarize_writes(input, remaining);
    };

    // ResourceLocator(int, object): padded, both fields written -> permits_fields(0), !permits(0).
    const auto locator = inspect({2, 3, 0x7d, 6, 0, 0, 4, 2, 4, 0x7d, 7, 0, 0, 4, 0x2a},
                                 {{33, 0}, plain, plain});
    CHECK(locator.complete && !locator.permits(0) && locator.permits_fields(0));
    CHECK(locator.arguments[0].fields.padded && locator.arguments[0].fields.guaranteed == 3);

    // Partial field write on padded struct -> !permits_fields(0).
    const auto partial = inspect({2, 3, 0x7d, 6, 0, 0, 4, 0x2a}, {{33, 0}, plain});
    CHECK(partial.complete && !partial.permits(0) && !partial.permits_fields(0));
    CHECK(partial.arguments[0].fields.guaranteed == 1);

    // Early return missing field 1 -> !permits_fields(0).
    const auto early = inspect({3, 0x2d, 8, 2, 0x17, 0x7d, 6, 0, 0, 4, 0x2a,
                                2, 0x17, 0x7d, 6, 0, 0, 4, 2, 0x14, 0x7d, 7, 0, 0, 4, 0x2a},
                               {{33, 0}, plain});
    CHECK(early.complete && !early.permits_fields(0));
    CHECK(early.arguments[0].fields.guaranteed == 1 && early.arguments[0].fields.possible == 3);

    // Read-before-write on normal path AND on exceptional path -> !permits_fields(0).
    const auto rbw_norm = inspect({2, 0x7b, 6, 0, 0, 4, 0x26,
                                   2, 3, 0x7d, 6, 0, 0, 4, 2, 4, 0x7d, 7, 0, 0, 4, 0x2a},
                                  {{33, 0}, plain, plain});
    CHECK(rbw_norm.complete && rbw_norm.arguments[0].read_before_write && !rbw_norm.permits_fields(0));
    const auto rbw_ex = inspect({3, 0x2c, 9, 2, 0x7b, 6, 0, 0, 4, 0x26, 0x14, 0x7a,
                                 2, 3, 0x7d, 6, 0, 0, 4, 2, 4, 0x7d, 7, 0, 0, 4, 0x2a},
                                {{33, 0}, plain, plain});
    CHECK(rbw_ex.complete && rbw_ex.arguments[0].read_before_write && !rbw_ex.permits_fields(0));

    // ValueStringBuilder(Span<char>): direct stfld of char[], Span<char>, int -> permits_fields(0).
    const auto vsb = inspect({2, 0x14, 0x7d, 1, 0, 0, 4,
                              2, 3, 0x7d, 2, 0, 0, 4,
                              2, 0x16, 0x7d, 3, 0, 0, 4, 0x2a},
                             {{30, 0}, plain});
    CHECK(vsb.complete && !vsb.permits(0) && vsb.permits_fields(0));
    CHECK(vsb.arguments[0].fields.count == 4 && vsb.arguments[0].fields.guaranteed == 0xf);

    // Nested padded child struct (Span<char> inside ValueStringBuilder) via ldflda + stfld.
    const auto nested_vsb = inspect({2, 0x14, 0x7d, 1, 0, 0, 4,
                                     2, 0x7c, 2, 0, 0, 4, 3, 0x7d, 4, 0, 0, 4,
                                     2, 0x7c, 2, 0, 0, 4, 0x16, 0x7d, 5, 0, 0, 4,
                                     2, 0x16, 0x7d, 3, 0, 0, 4, 0x2a},
                                    {{30, 0}, plain});
    CHECK(nested_vsb.complete && !nested_vsb.permits(0) && nested_vsb.permits_fields(0));
    CHECK(nested_vsb.arguments[0].fields.guaranteed == 0xf);

    // Nested initobj on sub-field Span<char> (ValueListBuilder-style) -> permits_fields(0).
    const auto sub_init = inspect({2, 0x14, 0x7d, 1, 0, 0, 4,
                                   2, 0x7c, 2, 0, 0, 4, 0xfe, 0x15, 2, 0, 0, 0x1b,
                                   2, 0x16, 0x7d, 3, 0, 0, 4, 0x2a},
                                  {{30, 0}});
    CHECK(sub_init.complete && !sub_init.permits(0) && sub_init.permits_fields(0));
    CHECK(sub_init.arguments[0].fields.guaranteed == 0xf);

    // Negative: padded child inside unpadded root (type 32 -> 31) must reject!
    CHECK(!inspect({2, 0x7c, 2, 0, 0, 4, 0x16, 0x7d, 5, 0, 0, 4, 0x2a}, {{32, 0}}).complete);

    // Negative: ldflda on direct ref field (part.value == 0) must reject!
    CHECK(!inspect({2, 0x7c, 4, 0, 0, 4, 0x26, 0x2a}, {{31, 0}}).complete);

    // Negative: stfld storing a tracked byref argument as RHS must reject!
    CHECK(!inspect({2, 3, 0x7d, 4, 0, 0, 4, 2, 0x16, 0x7d, 5, 0, 0, 4, 0x2a},
                   {{31, 0}, i4}).complete);

    // Negative: ldobj on padded struct after logical field writes must reject!
    CHECK(!inspect({2, 3, 0x7d, 6, 0, 0, 4, 2, 4, 0x7d, 7, 0, 0, 4,
                    2, 0x71, 3, 0, 0, 0x1b, 0x26, 0x2a},
                   {{33, 0}, plain, plain}).complete);

    // Constructor with non-tail out parameter: writes both this (padded) and out arg 1 (whole).
    const auto non_tail = inspect({2, 4, 0x7d, 6, 0, 0, 4,
                                   3, 0x17, 0x54,
                                   2, 0x14, 0x7d, 7, 0, 0, 4, 0x2a},
                                  {{33, 0}, i4, plain});
    CHECK(non_tail.complete && non_tail.permits_fields(0) && !non_tail.permits(0) &&
          non_tail.permits(1) && !non_tail.permits(2));

    // Aliasing this and an out/ref arg of the same padded type when one reads before write.
    const auto copy_loc = inspect({2, 3, 0x7b, 6, 0, 0, 4, 0x7d, 6, 0, 0, 4,
                                   2, 3, 0x7b, 7, 0, 0, 4, 0x7d, 7, 0, 0, 4, 0x2a},
                                  {{33, 0}, {33, 0}});
    CHECK(copy_loc.complete && copy_loc.permits_fields(0) && copy_loc.arguments[1].read_before_write);
    const auto aliased = inspect({2, 2, 0x28, 1, 0, 0, 6, 0x2a}, {{33, 0}}, &copy_loc);
    CHECK(aliased.complete && aliased.arguments[0].read_before_write && !aliased.permits_fields(0));

    // Cyclic recursion: resolve_call returns nullptr -> !complete (cannot self-justify).
    CHECK(!inspect({2, 0x28, 2, 0, 0, 6, 0x2a}, {{33, 0}}, &locator).complete);
}

void whole_written_derived_and_non_escaping() {
    // Type 50: explicit-layout / inline-array struct (field(tok, 50) returns empty;
    //          field(tok, 0) returns valid closed field for post-initobj access).
    // Calls:
    //   0x06000001: non_escaping_args=true,  returns_borrow=false (count=1, returns_value=true)
    //   0x06000002: non_escaping_args=true,  returns_borrow=true  (count=1, returns_value=true, like InlineArrayFirstElementRef)
    //   0x06000003: non_escaping_args=false, returns_borrow=false (count=1, returns_value=false, e.g. ref Span<T> / raw ptr)
    //   0x06000004: non_escaping_args=true,  returns_borrow=false (count=2, returns_value=false, e.g. helper(ref this, val))
    // Fields:
    //   0x04000001: plain field (carries_borrow=false)
    //   0x04000002: borrow-carrying field (carries_borrow=true)
    auto inspect = [](Body body, std::initializer_list<WriteArgument> args = {{50, 0}, plain},
                      bool returns_value = false, bool has_eh = false, Index* budget = nullptr) {
        WriteInput input{};
        input.il = {body.begin(), static_cast<Index>(body.size())};
        input.arguments = args;
        input.max_stack = 6;
        input.local_count = 2;
        input.returns_value = returns_value;
        input.has_eh = has_eh;
        input.resolve_type = [](void*, Index token) -> Index {
            return token == 0x1b000001 ? 50u : 0u;
        };
        input.field = [](void*, Index token, Index owner) -> WriteField {
            if (owner != 0) return WriteField{}; // Simulate explicit/unprojectable layout on type 50.
            if (token == 0x04000001) return WriteField{0, 1, 1, 11, 8, false, false};
            if (token == 0x04000002) return WriteField{0, 1, 1, 31, 0, false, true};
            return WriteField{};
        };
        input.plain_call = [](void*, Index token, bool constructor) -> PlainCall {
            if (constructor) return {true, 1, true, false, false};
            if (token == 0x06000001) return {true, 1, true, true, false};
            if (token == 0x06000002) return {true, 1, true, true, true};
            if (token == 0x06000003) return {true, 1, false, false, false};
            if (token == 0x06000004) return {true, 2, false, true, false};
            return {};
        };
        Index ordinary = 20000;
        return summarize_writes(input, budget ? *budget : ordinary);
    };

    // initobj + non-escaping call returning plain value -> permits(0).
    CHECK(inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                   2, 0x28, 1, 0, 0, 6, 0x26, 0x2a}).permits(0));

    // initobj + InlineArrayFirstElementRef (returns_borrow=true -> derived) -> stind.ref -> permits(0).
    CHECK(inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                   2, 0x28, 2, 0, 0, 6, 3, 0x51, 0x2a}).permits(0));

    // initobj + derived -> ldflda -> ldind.i4 -> pop -> permits(0).
    CHECK(inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                   2, 0x28, 2, 0, 0, 6, 0x7c, 1, 0, 0, 4, 0x4a, 0x26, 0x2a}).permits(0));

    // initobj + constrained. callvirt on whole-written this -> permits(0).
    const Body constrained = {2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                              2, 0xfe, 0x16, 1, 0, 0, 0x1b, 0x6f, 1, 0, 0, 6, 0x26, 0x2a};
    Index budget = 20000;
    CHECK(inspect(constrained, {{50, 0}, plain}, false, false, &budget).permits(0));
    budget = 20000 - budget - 1;
    try {
        inspect(constrained, {{50, 0}, plain}, false, false, &budget);
        CHECK(false);
    } catch (const Failure& error) {
        CHECK(error.code == Error::LimitExceeded);
    }

    // initobj + direct stfld/ldfld on explicit/unprojectable layout (GuidResult-like) -> permits(0).
    CHECK(inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                   2, 3, 0x7d, 1, 0, 0, 4,
                   2, 0x7b, 1, 0, 0, 4, 0x2a},
                  {{50, 0}, plain}, true).permits(0));

    // initobj + derived -> ldfld plain (carries_borrow=false) returned via ret -> permits(0).
    CHECK(inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                   2, 0x28, 2, 0, 0, 6, 0x7b, 1, 0, 0, 4, 0x2a},
                  {{50, 0}, plain}, true).permits(0));

    // initobj + derived -> stloc 0 (non-address-taken local, no EH) -> ldloc 0 -> stind.i4 -> permits(0).
    CHECK(inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                   2, 0x28, 2, 0, 0, 6, 0x0a,
                   6, 0x17, 0x54, 0x2a}).permits(0));

    // NEGATIVE: non-escaping call BEFORE initobj must reject!
    CHECK(!inspect({2, 0x28, 1, 0, 0, 6, 0x26,
                    2, 0xfe, 0x15, 1, 0, 0, 0x1b, 0x2a}).complete);

    // NEGATIVE: non-escaping call after conditional initobj join must reject!
    CHECK(!inspect({3, 0x2c, 7, 2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 1, 0, 0, 6, 0x26, 0x2a}).complete);

    // NEGATIVE: call with non_escaping_args == false AFTER initobj must reject!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 3, 0, 0, 6, 0x2a}).complete);

    // NEGATIVE: newobj consuming whole-written this must reject!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x73, 1, 0, 0, 6, 0x26, 0x2a}).complete);

    // NEGATIVE: escaping derived via ret!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 2, 0, 0, 6, 0x2a},
                   {{50, 0}, plain}, true).complete);

    // NEGATIVE: escaping derived via ldfld carries_borrow=true -> ret!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 2, 0, 0, 6, 0x7b, 2, 0, 0, 4, 0x2a},
                   {{50, 0}, plain}, true).complete);

    // NEGATIVE: escaping derived via ldfld carries_borrow=true directly on whole-written this -> ret!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x7b, 2, 0, 0, 4, 0x2a},
                   {{50, 0}, plain}, true).complete);

    // NEGATIVE: escaping derived via ldobj -> ret!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 2, 0, 0, 6, 0x71, 1, 0, 0, 0x1b, 0x2a},
                   {{50, 0}, plain}, true).complete);

    // NEGATIVE: escaping derived via stfld RHS!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    3, 2, 0x28, 2, 0, 0, 6, 0x7d, 1, 0, 0, 4, 0x2a}).complete);

    // NEGATIVE: escaping derived via stind.ref RHS!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    3, 2, 0x28, 2, 0, 0, 6, 0x51, 0x2a}).complete);

    // NEGATIVE: escaping derived via stsfld!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 2, 0, 0, 6, 0x80, 1, 0, 0, 4, 0x2a}).complete);

    // NEGATIVE: escaping derived via stelem.ref!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    3, 0x16, 2, 0x28, 2, 0, 0, 6, 0xa2, 0x2a}).complete);

    // NEGATIVE: storing derived into an address-taken local (ldloca 0 elsewhere)!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 2, 0, 0, 6, 0x0a,
                    0x12, 0, 0x26, 0x2a}).complete);

    // NEGATIVE: storing derived into a local inside a method with EH!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 2, 0, 0, 6, 0x0a, 0x2a},
                   {{50, 0}, plain}, false, true).complete);

    // NEGATIVE: storing derived via starg!
    CHECK(!inspect({2, 0xfe, 0x15, 1, 0, 0, 0x1b,
                    2, 0x28, 2, 0, 0, 6, 0x10, 1, 0x2a}).complete);
}

void readonly_receivers() {
    // Primitive read-only receiver (like Int64::CompareTo / Int32::CompareTo).
    const auto cmp = analyze({2, 0x4a, 3, 0x59, 0x26, 0x2a}, {i4, plain});
    CHECK(cmp.complete && cmp.is_readonly(0) && !cmp.permits(0) && !cmp.permits_fields(0));
    CHECK(!cmp.is_readonly(1) && !cmp.is_readonly(2));

    // Read-only ldobj defensive copy (like TimeSpan::CompareTo).
    const auto copy = analyze({2, 0x71, 1, 0, 0, 0x1b, 0x26, 0x2a}, {i4});
    CHECK(copy.complete && copy.is_readonly(0));

    // Throw-only path that reads without writing or escaping is still read-only.
    const auto fail_ro = analyze({2, 0x4a, 0x26, 0x14, 0x7a}, {i4});
    CHECK(fail_ro.complete && !fail_ro.reach_normal && fail_ro.is_readonly(0));

    // Chained read-only forwarding: caller forwards this to another read-only callee.
    const auto fwd_ro = analyze({2, 3, 0x28, 1, 0, 0, 6, 0x2a}, {i4, plain}, &cmp);
    CHECK(fwd_ro.complete && fwd_ro.is_readonly(0));

    // Nested struct read-only via ldflda + ldfld (like DateTimeOffset::get_UtcTicks).
    auto inspect_fields = [](Body body, std::initializer_list<WriteArgument> args,
                             const WriteSummary* callee = nullptr, bool has_eh = false,
                             std::initializer_list<ir::ExceptionRegion> regions = {}) {
        WriteInput input{};
        input.il = {body.begin(), static_cast<Index>(body.size())};
        input.arguments = args;
        input.max_stack = 5;
        input.local_count = 1;
        input.returns_value = false;
        input.has_eh = has_eh;
        input.regions = regions;
        input.context = &callee;
        input.resolve_type = [](void*, Index token) -> Index { return token == 0x1b000001 ? 21u : 0u; };
        input.resolve_call = [](void* context, Index token, Index) {
            return token == 0x06000001 ? *static_cast<const WriteSummary**>(context) : nullptr;
        };
        input.field = [](void*, Index token, Index owner) -> WriteField {
            if (owner == 21 && token == 0x04000001) return WriteField{0, 2, 1, 22, 0, true};
            if (owner == 21 && token == 0x04000002) return WriteField{1, 2, 1, 11, 8, true};
            if (owner == 22 && token == 0x04000003) return WriteField{0, 1, 1, 11, 8, false};
            return WriteField{};
        };
        Index remaining = 10000;
        return summarize_writes(input, remaining);
    };

    const auto nested_ro = inspect_fields({2, 0x7c, 1, 0, 0, 4, 0x7b, 3, 0, 0, 4, 0x26, 0x2a}, {{21, 0}});
    CHECK(nested_ro.complete && nested_ro.is_readonly(0));

    // NEGATIVE: any write on normal, conditional, throw-only, or EH path invalidates is_readonly!
    CHECK(!analyze({2, 0x17, 0x54, 0x2a}, {i4}).is_readonly(0));
    CHECK(!analyze({3, 0x2c, 3, 2, 0x17, 0x54, 0x2a}, {i4, plain}).is_readonly(0));
    CHECK(!analyze({2, 0x17, 0x54, 0x14, 0x7a}, {i4}).is_readonly(0));
    CHECK(!analyze({2, 0xfe, 0x15, 1, 0, 0, 0x1b, 0x2a}, {i4}).is_readonly(0));
    CHECK(!analyze({2, 0x16, 0x81, 1, 0, 0, 0x1b, 0x2a}, {i4}).is_readonly(0));
    CHECK(!inspect_fields({2, 0x7c, 1, 0, 0, 4, 0x17, 0x7d, 3, 0, 0, 4, 0x2a}, {{21, 0}}).is_readonly(0));
    // Write inside finally handler invalidates is_readonly.
    const ir::ExceptionRegion fin{2, 0, 2, 2, 8, 0};
    CHECK(!inspect_fields({0xde, 8, 2, 0x17, 0x7d, 2, 0, 0, 4, 0xdc, 0x2a}, {{21, 0}}, nullptr, true, {fin}).is_readonly(0));
    // Write via starg rebind alias (ldarg.0 -> starg 1 -> ldarg.1 stind.i4) invalidates is_readonly.
    CHECK(!analyze({2, 0x10, 1, 3, 0x17, 0x54, 0x2a}, {i4, i4}).is_readonly(0));
    // Forwarding to a mutating helper or escaping/unresolved helper invalidates is_readonly.
    const auto writer = analyze({2, 0x17, 0x54, 0x2a}, {i4});
    CHECK(!analyze({2, 0x28, 1, 0, 0, 6, 0x2a}, {i4}, &writer).is_readonly(0));
    CHECK(!analyze({2, 0x28, 2, 0, 0, 6, 0x2a}, {i4}, &cmp).is_readonly(0)); // unresolved / cyclic
    auto esc = cmp;
    esc.arguments[0].may_escape = true;
    CHECK(!esc.is_readonly(0));
    CHECK(!analyze({2, 0x28, 1, 0, 0, 6, 0x2a}, {i4}, &esc).is_readonly(0));
    // Returning tracked byref escapes -> !complete -> !is_readonly(0).
    CHECK(!analyze({2, 0x2a}, {i4}).is_readonly(0));
}

void value_instance_out_summaries() {
    // Non-constructor value-type instance method reading `this` (arg 0) and
    // unconditionally writing `out int` (arg 2) across branches (TryFormat /
    // Rune::TryEncodeToUtf16 shape): arg 0 is read-only, arg 2 permits out-write.
    {
        WriteInput input{};
        const std::uint8_t body[] = {
            2, 0x4a, 0x2c, 5,          // ldarg.0; ldind.i4; brfalse.s +5
            4, 0x17, 0x54, 0x17, 0x2a, // ldarg.2; ldc.i4.1; stind.i4; ldc.i4.1; ret
            4, 0x16, 0x54, 0x16, 0x2a  // ldarg.2; ldc.i4.0; stind.i4; ldc.i4.0; ret
        };
        input.il = {body, sizeof(body)};
        input.arguments = {u4, plain, i4};
        input.max_stack = 4;
        input.returns_value = true;
        Index budget = 10000;
        const auto s = summarize_writes(input, budget);
        CHECK(s.complete && s.reach_normal && s.returns_value);
        CHECK(s.is_readonly(0) && !s.permits(0) && s.arguments[0].read_before_write);
        CHECK(s.permits(2) && !s.is_readonly(2) && !s.arguments[2].read_before_write &&
              s.arguments[2].must_write_normal && !s.arguments[2].may_escape);
    }

    // Forwarding `this` (read via ldind) + `out int` (arg 2) to a static helper
    // taking (uint32, plain, int32&) — exact UInt32::TryFormat / Rune::TryEncodeToUtf16.
    {
        WriteInput h_in{};
        const std::uint8_t h_body[] = {4, 0x18, 0x54, 0x17, 0x2a};
        h_in.il = {h_body, sizeof(h_body)};
        h_in.arguments = {plain, plain, i4};
        h_in.max_stack = 4;
        h_in.returns_value = true;
        Index h_budget = 10000;
        const auto helper = summarize_writes(h_in, h_budget);
        CHECK(helper.complete && helper.permits(2) && helper.returns_value);
        WriteInput input{};
        const std::uint8_t body[] = {
            2, 0x4b,                 // ldarg.0; ldind.u4
            3,                       // ldarg.1 (plain)
            4,                       // ldarg.2 (out int32)
            0x28, 1, 0, 0, 6,        // call helper
            0x2a                     // ret
        };
        input.il = {body, sizeof(body)};
        input.arguments = {u4, plain, i4};
        input.max_stack = 4;
        input.returns_value = true;
        input.context = const_cast<WriteSummary*>(&helper);
        input.resolve_call = [](void* ctx, Index token, Index) -> const WriteSummary* {
            return token == 0x06000001 ? static_cast<const WriteSummary*>(ctx) : nullptr;
        };
        Index budget = 10000;
        const auto s = summarize_writes(input, budget);
        CHECK(s.complete && s.reach_normal && s.is_readonly(0) && !s.permits(0) && s.permits(2));
    }

    // Value-type instance method reading this.field0 and writing this.field1 + out arg 1.
    {
        WriteInput input{};
        const std::uint8_t body[] = {
            2, 0x7b, 1, 0, 0, 4,     // ldarg.0; ldfld f0
            0x26,                    // pop
            2, 0x17, 0x7d, 2, 0, 0, 4, // ldarg.0; ldc.i4.1; stfld f1
            3, 0x18, 0x54,           // ldarg.1; ldc.i4.2; stind.i4
            0x2a                     // ret
        };
        input.il = {body, sizeof(body)};
        input.arguments = {{20, 0}, i4};
        input.max_stack = 4;
        input.field = [](void*, Index token, Index referent) -> WriteField {
            if (referent != 20) return {};
            if (token == 0x04000001) return {0, 2, 1, 11, 8};
            if (token == 0x04000002) return {1, 2, 1, 11, 8};
            return {};
        };
        Index budget = 10000;
        const auto s = summarize_writes(input, budget);
        CHECK(s.complete && s.reach_normal);
        CHECK(!s.permits(0) && !s.is_readonly(0) &&
              s.arguments[0].fields.count == 2 &&
              s.arguments[0].fields.required == 1 &&
              s.arguments[0].fields.guaranteed == 2);
        CHECK(s.permits(1) && !s.arguments[1].read_before_write && s.arguments[1].must_write_normal);
    }

    // Negative: `out` arg missed on one branch -> !permits(2).
    {
        const auto s = analyze({
            2, 0x4a, 0x2c, 4,        // ldarg.0; ldind.i4; brfalse.s +4
            4, 0x17, 0x54, 0x2a,     // ldarg.2; ldc.i4.1; stind.i4; ret
            0x2a                     // ret (skips out write!)
        }, {u4, plain, i4});
        CHECK(s.complete && s.reach_normal && !s.permits(2));
    }

    // Negative: `out` arg read before write -> !permits(2).
    {
        const auto s = analyze({
            4, 0x4a, 0x26,           // ldarg.2; ldind.i4; pop
            4, 0x17, 0x54, 0x2a      // ldarg.2; ldc.i4.1; stind.i4; ret
        }, {u4, plain, i4});
        CHECK(s.complete && !s.permits(2) && s.arguments[2].read_before_write);
    }

    // Negative: `starg.s 0` rebinds `this` (arg 0) to `out` (arg 1) and reads it -> !permits(1).
    {
        const auto s = analyze({
            3, 0x10, 0,              // ldarg.1; starg.s 0
            2, 0x4a, 0x26,           // ldarg.0 (now alias of arg 1!); ldind.i4; pop
            3, 0x17, 0x54, 0x2a      // ldarg.1; ldc.i4.1; stind.i4; ret
        }, {i4, i4});
        CHECK(s.complete && !s.permits(1) && s.arguments[1].read_before_write);
    }
}

void borrow_returning_and_post_init_field_calls() {
    constexpr WriteArgument span_arg{30, 0};
    constexpr WriteArgument buf_arg{40, 0};

    // Build a read-only ByRef-returning summary matching Span<byte>::get_Item(int32):
    // reads _length (bit 1) and _reference (bit 0) of padded 2-leaf Span<byte>,
    // calls a plain helper with only non-tracked values, and returns the result.
    WriteSummary get_item_summary{};
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 0x7b, 2, 0, 0, 4,     // ldarg.0; ldfld _length
            0x26,                    // pop
            2, 0x7b, 1, 0, 0, 4,     // ldarg.0; ldfld _reference (carries_borrow)
            3,                       // ldarg.1 (index)
            0x28, 9, 0, 0, 6,        // call Unsafe::Add(byte&, int32) -> byte&
            0x2a                     // ret
        };
        in.il = {body, sizeof(body)};
        in.arguments = {span_arg, plain};
        in.max_stack = 4;
        in.returns_value = true;
        in.field = [](void*, Index token, Index referent) -> WriteField {
            if (referent != 30) return {};
            if (token == 0x04000001) return {0, 2, 1, 0, 0, true, true};
            if (token == 0x04000002) return {1, 2, 1, 11, 8, true, false};
            return {};
        };
        in.plain_call = [](void*, Index token, bool ctor) -> PlainCall {
            if (!ctor && token == 0x06000009) return {true, 2, true, false, true};
            return {};
        };
        Index budget = 10000;
        get_item_summary = summarize_writes(in, budget);
        CHECK(get_item_summary.complete && get_item_summary.reach_normal &&
              get_item_summary.returns_value && get_item_summary.is_readonly(0) &&
              get_item_summary.arguments[0].fields.count == 2 &&
              get_item_summary.arguments[0].fields.padded &&
              get_item_summary.arguments[0].fields.required == 3 &&
              get_item_summary.arguments[0].fields.possible == 0);
    }

    // Negative: a callee that returns ldflda of its own tracked receiver MUST fail.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 0x7c, 2, 0, 0, 4,     // ldarg.0; ldflda _length
            0x2a                     // ret (escaping tracked Origin!)
        };
        in.il = {body, sizeof(body)};
        in.arguments = {span_arg};
        in.max_stack = 2;
        in.returns_value = true;
        in.field = [](void*, Index token, Index referent) -> WriteField {
            if (referent == 30 && token == 0x04000002) return {1, 2, 1, 11, 8, true, false};
            return {};
        };
        Index budget = 10000;
        CHECK(!summarize_writes(in, budget).complete);
    }

    auto buf_field = [](void*, Index token, Index referent) -> WriteField {
        if (referent != 40) return {};
        // Padded 3-leaf ref struct: Kind (ord 0, span 1) + Digits:Span<byte> (ord 1, span 2)
        if (token == 0x04000010) return {0, 3, 1, 11, 8, true, false};
        if (token == 0x04000011) return {1, 3, 2, 30, 0, true, true};
        return {};
    };
    auto get_item_shape = [](void*, Index token, bool ctor) -> PlainCall {
        if (!ctor && token == 0x06000010) return {true, 2, true, false, true};
        if (!ctor && token == 0x06000011) return {true, 1, false, false, false}; // escaping consumer
        return {};
    };
    auto resolve_get_item = [](void* ctx, Index token, Index, bool virt,
                               const WriteSources& sources) -> const WriteSummary* {
        if (!virt && token == 0x06000010 && sources == WriteSources{1, 0}) {
            return static_cast<const WriteSummary*>(ctx);
        }
        return nullptr;
    };

    // Positive (NumberBuffer::.ctor shape): write all 3 leaves of padded ref struct,
    // then ldflda Digits -> get_Item(0) (returns derived ByRef) -> stind.i1 -> ret.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 3, 0x7d, 0x10, 0, 0, 4, // ldarg.0; ldarg.1; stfld Kind
            2, 4, 0x7d, 0x11, 0, 0, 4, // ldarg.0; ldarg.2; stfld Digits
            2, 0x7c, 0x11, 0, 0, 4,    // ldarg.0; ldflda Digits
            0x16,                      // ldc.i4.0
            0x28, 0x10, 0, 0, 6,       // call Span<byte>::get_Item(0) -> derived
            0x16, 0x52,                // ldc.i4.0; stind.i1
            0x2a                       // ret
        };
        in.il = {body, sizeof(body)};
        in.arguments = {buf_arg, plain, plain};
        in.max_stack = 4;
        in.field = buf_field;
        in.plain_call = get_item_shape;
        in.context = &get_item_summary;
        in.resolve_forward = resolve_get_item;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && !s.returns_value);
        CHECK(s.permits_fields(0) && !s.permits(0) && !s.arguments[0].read_before_write &&
              !s.arguments[0].may_escape && s.arguments[0].fields.padded &&
              s.arguments[0].fields.count == 3 && s.arguments[0].fields.guaranteed == 7);
    }

    // Negative: calling get_Item(0) on Digits BEFORE stfld Digits -> read_before_write!
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 3, 0x7d, 0x10, 0, 0, 4, // stfld Kind
            2, 0x7c, 0x11, 0, 0, 4,    // ldflda Digits (NOT written yet!)
            0x16, 0x28, 0x10, 0, 0, 6, // call get_Item(0)
            0x16, 0x52,                // stind.i1
            2, 4, 0x7d, 0x11, 0, 0, 4, // stfld Digits (too late!)
            0x2a
        };
        in.il = {body, sizeof(body)};
        in.arguments = {buf_arg, plain, plain};
        in.max_stack = 4;
        in.field = buf_field;
        in.plain_call = get_item_shape;
        in.context = &get_item_summary;
        in.resolve_forward = resolve_get_item;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && !s.permits_fields(0) && s.arguments[0].read_before_write &&
              s.arguments[0].fields.required == 6);
    }

    // Negative: returning the derived ByRef produced by nested get_Item(0) MUST fail.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 3, 0x7d, 0x10, 0, 0, 4,
            2, 4, 0x7d, 0x11, 0, 0, 4,
            2, 0x7c, 0x11, 0, 0, 4,
            0x16, 0x28, 0x10, 0, 0, 6,
            0x2a // ret derived -> MUST fail!
        };
        in.il = {body, sizeof(body)};
        in.arguments = {buf_arg, plain, plain};
        in.max_stack = 4;
        in.returns_value = true;
        in.field = buf_field;
        in.plain_call = get_item_shape;
        in.context = &get_item_summary;
        in.resolve_forward = resolve_get_item;
        Index budget = 10000;
        CHECK(!summarize_writes(in, budget).complete);
    }

    // Negative: passing the derived ByRef from nested get_Item(0) to an escaping call MUST fail.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 3, 0x7d, 0x10, 0, 0, 4,
            2, 4, 0x7d, 0x11, 0, 0, 4,
            2, 0x7c, 0x11, 0, 0, 4,
            0x16, 0x28, 0x10, 0, 0, 6,
            0x28, 0x11, 0, 0, 6, // escaping call(derived) -> MUST fail!
            0x2a
        };
        in.il = {body, sizeof(body)};
        in.arguments = {buf_arg, plain, plain};
        in.max_stack = 4;
        in.field = buf_field;
        in.plain_call = get_item_shape;
        in.context = &get_item_summary;
        in.resolve_forward = resolve_get_item;
        Index budget = 10000;
        CHECK(!summarize_writes(in, budget).complete);
    }

    // Positive (Enum::TryParse<TEnum> shape): SkipInit whole-write + non-escaping
    // borrow-returning cast (Unsafe::As) -> non-escaping helper taking by-value ROS + derived ref.
    {
        WriteSummary skip{};
        skip.complete = true;
        skip.reach_normal = true;
        skip.returns_value = false;
        skip.arguments = {{false, true, true, false, i4.referent, {}}};

        WriteInput in{};
        const std::uint8_t body[] = {
            3, 0x28, 0x20, 0, 0, 6, // ldarg.1; call SkipInit(ref out)
            2,                      // ldarg.0 (by-value ROS)
            3, 0x28, 0x21, 0, 0, 6, // ldarg.1; call Unsafe::As -> derived
            0x28, 0x22, 0, 0, 6,    // call TryParseByValueOrName(ROS, derived) -> bool
            0x2a                    // ret
        };
        in.il = {body, sizeof(body)};
        in.arguments = {plain, i4};
        in.max_stack = 4;
        in.returns_value = true;
        in.plain_call = [](void*, Index token, bool ctor) -> PlainCall {
            if (ctor) return {};
            if (token == 0x06000020) return {true, 1, false, true, false}; // SkipInit
            if (token == 0x06000021) return {true, 1, true, true, true};   // Unsafe::As -> derived
            if (token == 0x06000022) return {true, 2, true, true, false};  // non-escaping helper
            return {};
        };
        in.context = &skip;
        in.resolve_forward = [](void* ctx, Index token, Index, bool virt,
                                const WriteSources& sources) -> const WriteSummary* {
            if (!virt && token == 0x06000020 && sources == WriteSources{1}) {
                return static_cast<const WriteSummary*>(ctx);
            }
            return nullptr;
        };
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && s.returns_value && s.permits(1) &&
              !s.arguments[1].read_before_write && !s.arguments[1].may_escape);
    }

    // Negative: SkipInit inside try block before throw, read in catch -> read_before_write!
    {
        WriteSummary skip{};
        skip.complete = true;
        skip.reach_normal = true;
        skip.returns_value = false;
        skip.arguments = {{false, true, true, false, i4.referent, {}}};

        WriteInput in{};
        const std::uint8_t body[] = {
            // try [0..10): ldarg.0; call SkipInit; leave.s +9 (IL 19)
            2, 0x28, 0x20, 0, 0, 6, 0xde, 11,
            // catch [8..19): pop; ldarg.0; ldind.i4; pop; ldarg.0; ldc.i4.1; stind.i4; leave.s +0 (IL 19)
            0x26, 2, 0x4a, 0x26, 2, 0x17, 0x54, 0xde, 0,
            // IL 17: ret
            0x2a
        };
        // offsets: 0:ldarg.0(1) 1:call(5) 6:leave.s(2) -> try [0,8)
        //          8:pop(1) 9:ldarg.0(1) 10:ldind.i4(1) 11:pop(1) 12:ldarg.0(1) 13:ldc.i4.1(1) 14:stind.i4(1) 15:leave.s(2) -> handler [8,17)
        //          17:ret(1)
        std::uint8_t fixed_body[sizeof(body)];
        std::copy(std::begin(body), std::end(body), fixed_body);
        fixed_body[7] = 9; // leave.s from IL 8 -> IL 17
        in.il = {fixed_body, sizeof(fixed_body)};
        in.has_eh = true;
        in.regions = {{0, 0, 8, 8, 9, 1}};
        in.arguments = {i4};
        in.max_stack = 4;
        in.plain_call = [](void*, Index token, bool ctor) -> PlainCall {
            if (!ctor && token == 0x06000020) return {true, 1, false, true, false};
            return {};
        };
        in.context = &skip;
        in.resolve_forward = [](void* ctx, Index token, Index, bool virt,
                                const WriteSources& sources) -> const WriteSummary* {
            if (!virt && token == 0x06000020 && sources == WriteSources{1}) {
                return static_cast<const WriteSummary*>(ctx);
            }
            return nullptr;
        };
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && !s.permits(0) && s.arguments[0].read_before_write);
    }
}

void constrained_readonly_shapes() {
    constexpr WriteArgument pair_arg{50, 0};
    auto pair_field = [](void*, Index token, Index referent) -> WriteField {
        if (referent == 50 && token == 0x04000051) return {0, 2, 1, 11, 8, false, false};
        if (referent == 50 && token == 0x04000052) return {1, 2, 1, 11, 8, false, false};
        if (referent == 0 && token == 0x04000051) return {0, 1, 1, 11, 8, false, false};
        return {};
    };

    // 1. Positive: unconditional-throw CompareTo that only reads `this` -> is_readonly(0) == true (!reach_normal).
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 0x7b, 0x51, 0, 0, 4, // ldarg.0; ldfld A
            0x26,                   // pop
            0x14, 0x7a              // ldnull; throw
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 2;
        in.returns_value = true;
        in.field = pair_field;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && !s.reach_normal && s.is_readonly(0) && !s.arguments[0].may_write &&
              !s.arguments[0].may_escape);
    }

    // 2. Positive: conditional-throw CompareTo reading `this` and returning scalar on normal exit.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 0x7b, 0x51, 0, 0, 4, // IL 0: ldarg.0; ldfld A (6B)
            3,                      // IL 6: ldarg.1 (1B)
            0x2c, 2,                // IL 7: brfalse.s +2 -> IL 11 (2B)
            0x14, 0x7a,             // IL 9: ldnull; throw (2B)
            0x2a                    // IL 11: ret (1B)
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && s.is_readonly(0) && !s.arguments[0].may_write &&
              !s.arguments[0].may_escape);
    }

    // 3. Positive: 2-hop `in` helper forwarding (`ldarg.0; ldarg.1; call Helper` where Helper is_readonly(0)).
    {
        WriteSummary helper{};
        helper.complete = true;
        helper.reach_normal = true;
        helper.returns_value = true;
        helper.arguments = {{true, false, false, false, 50, {2, 1, 0, 0, false}}, {}};

        WriteInput in{};
        const std::uint8_t body[] = {
            2, 3,                   // ldarg.0; ldarg.1
            0x28, 0x50, 0, 0, 6,    // call Helper(in Pair, Pair) -> int
            0x2a                    // ret
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        in.plain_call = [](void*, Index token, bool ctor) -> PlainCall {
            return !ctor && token == 0x06000050 ? PlainCall{true, 2, true, false, false} : PlainCall{};
        };
        in.context = &helper;
        in.resolve_forward = [](void* ctx, Index token, Index, bool virt,
                                const WriteSources& sources) -> const WriteSummary* {
            return !virt && token == 0x06000050 && sources == WriteSources{1, 0}
                ? static_cast<const WriteSummary*>(ctx) : nullptr;
        };
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && s.is_readonly(0));
    }

    // 4. Positive: mutating by-value `other` (`ldarga.s 1; ldc.i4.1; stfld A`) leaves `this` read-only.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            0x0f, 1,                // ldarga.s 1 (other — by value, untracked)
            0x17,                   // ldc.i4.1
            0x7d, 0x51, 0, 0, 4,    // stfld A on `other`
            2, 0x7b, 0x51, 0, 0, 4, // ldarg.0; ldfld A on `this`
            0x2a                    // ret
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && s.is_readonly(0));
    }

    // 5. Negative: write `this.A` BEFORE throwing -> !is_readonly(0) && may_write.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 0x17, 0x7d, 0x51, 0, 0, 4, // ldarg.0; ldc.i4.1; stfld A
            0x14, 0x7a                    // ldnull; throw
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && !s.reach_normal && !s.is_readonly(0) && s.arguments[0].may_write);
    }

    // 6. Negative: write `this.A` ONLY inside `finally` handler -> !is_readonly(0) && may_write.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            // try [0..10): ldarg.0; ldfld A; stloc.0; leave.s +10 (IL 18)
            2, 0x7b, 0x51, 0, 0, 4, 0x0a, 0xde, 8,
            // finally [9..17): ldarg.0; ldc.i4.1; stfld A; endfinally
            2, 0x17, 0x7d, 0x51, 0, 0, 4, 0xdc,
            // IL 17: ldloc.0; ret
            0x06, 0x2a
        };
        // offsets: try [0,9): 0(1)+1(5)+6(1)+7(2)=9; leave.s target = 9+8 = 17
        //          finally [9,17): 9(1)+10(1)+11(5)+16(1)=17
        in.il = {body, sizeof(body)};
        in.has_eh = true;
        in.regions = {{2, 0, 9, 9, 8, 0}};
        in.arguments = {pair_arg, plain};
        in.local_count = 1;
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && !s.is_readonly(0) && s.arguments[0].may_write);
    }

    // 7. Negative: write `this.A` ONLY inside `catch` handler -> !is_readonly(0) && may_write.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            // try [0..9): ldarg.0; ldfld A; stloc.0; leave.s +10 -> IL 19
            2, 0x7b, 0x51, 0, 0, 4, 0x0a, 0xde, 10,
            // catch [9..19): pop; ldarg.0; ldc.i4.1; stfld A; leave.s +0 -> IL 19
            0x26, 2, 0x17, 0x7d, 0x51, 0, 0, 4, 0xde, 0,
            // IL 19: ldloc.0; ret
            0x06, 0x2a
        };
        in.il = {body, sizeof(body)};
        in.has_eh = true;
        in.regions = {{0, 0, 9, 9, 10, 1}};
        in.arguments = {pair_arg, plain};
        in.local_count = 1;
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && !s.is_readonly(0) && s.arguments[0].may_write);
    }

    // 8. Negative: `ldflda A; ldc.i4.1; stind.i4` on `this` -> !is_readonly(0) && may_write.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 0x7c, 0x51, 0, 0, 4, // ldarg.0; ldflda A
            0x17, 0x54,             // ldc.i4.1; stind.i4
            0x16, 0x2a              // ldc.i4.0; ret
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && !s.is_readonly(0) && s.arguments[0].may_write);
    }

    // 9. Negative: `this` passed to `newobj` (`ref struct` alias capture) -> !complete && !is_readonly(0).
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 0x73, 0x55, 0, 0, 6, // ldarg.0; newobj AliasBox(ref Pair)
            0x26, 0x16, 0x2a        // pop; ldc.i4.0; ret
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        in.plain_call = [](void*, Index token, bool ctor) -> PlainCall {
            return ctor && token == 0x06000055 ? PlainCall{true, 1, true, false, true} : PlainCall{};
        };
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(!s.complete && !s.is_readonly(0));
    }

    // 10. Negative: `constrained.` prefix on tracked `this` inside callee -> !complete && !is_readonly(0).
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            2, 3,
            0xfe, 0x16, 0x01, 0, 0, 0x1b, // constrained. 0x1b000001
            0x6f, 0x56, 0, 0, 6,          // callvirt 0x06000056
            0x2a
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        in.plain_call = [](void*, Index token, bool ctor) -> PlainCall {
            return !ctor && token == 0x06000056 ? PlainCall{true, 2, true, false, false} : PlainCall{};
        };
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(!s.complete && !s.is_readonly(0));
    }

    // 11. Negative: `initobj` on `this` in a cold/conditional branch -> !is_readonly(0) && may_write.
    {
        WriteInput in{};
        const std::uint8_t body[] = {
            3, 0x2c, 7,                   // IL 0: ldarg.1; brfalse.s +7 -> IL 10
            2, 0xfe, 0x15, 0x01, 0, 0, 0x1b, // IL 3: ldarg.0; initobj 0x1b000001 (7B)
            2, 0x7b, 0x51, 0, 0, 4, 0x2a  // IL 10: ldarg.0; ldfld A; ret
        };
        in.il = {body, sizeof(body)};
        in.arguments = {pair_arg, plain};
        in.max_stack = 3;
        in.returns_value = true;
        in.field = pair_field;
        in.resolve_type = [](void*, Index token) -> Index { return token == 0x1b000001 ? 50u : 0u; };
        Index budget = 10000;
        const auto s = summarize_writes(in, budget);
        CHECK(s.complete && s.reach_normal && !s.is_readonly(0) && s.arguments[0].may_write);
    }
}
}  // namespace

int main() {
    try {
        paths();
        forwarding();
        source_masks();
        storage();
        cleanups();
        field_composition();
        projections();
        argument_slots();
        padded_and_byref_like_constructors();
        whole_written_derived_and_non_escaping();
        readonly_receivers();
        value_instance_out_summaries();
        borrow_returning_and_post_init_field_calls();
        constrained_readonly_shapes();
        std::puts("write summaries: flow, nested substitution, storage, cleanups, field composition, projections, argument slots, padded/byref-like ctors, derived/non-escaping, readonly receivers, value-instance outs, post-init field calls, constrained readonly shapes and quota passed");
        return 0;
    } catch (int line) {
        std::fprintf(stderr, "failed assertion at line %d\n", line);
    } catch (const novaclr::Failure& error) {
        std::fprintf(stderr, "%s at IL %u\n", error.reason, error.il_offset);
    }
    return 1;
}
