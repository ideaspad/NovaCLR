// Exercise public MemberRef binding without using the application ABI to
// alter the instruction or depth limits. All successful calls must be repeatable.
#include "vm/typed/linked_sequence.h"
#include "vm/managed_calls.h"

#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;
using namespace vm::typed;
using metadata::Image;

void check(bool condition, const char* why) {
    if (!condition) throw std::runtime_error(why);
}

Image load(const char* name) {
    std::ifstream file(name, std::ios::binary);
    check(file.good(), "missing input module");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Counts {
    unsigned opened = 0, moves = 0, reads = 0, closed = 0;
    bool fail = false, replace = false;
};

struct Cursor final : vm::linq::IntEnumerator {
    Counts& log;
    const std::vector<int32_t>& data;
    size_t next = 0;

    Cursor(Counts& events, const std::vector<int32_t>& values) : log(events), data(values) { ++log.opened; }
    bool move_next() override {
        ++log.moves;
        if (log.fail) throw vm::linq::QueryError{"System.InvalidOperationException", nullptr};
        return next++ < data.size();
    }
    int32_t current() const override {
        ++log.reads;
        return data.at(next - 1);
    }
    void dispose() override {
        ++log.closed;
        if (log.replace) throw vm::linq::QueryError{"System.ArgumentException", nullptr};
    }
};

void test(const LinkedSequence& graph) {
    constexpr uint64_t limit = 80'000;
    std::vector<int32_t> data{19, 21, 2};
    SpanView view;
    view.get = [&](uint32_t index) { return data.at(index); };
    view.length = static_cast<uint32_t>(data.size());
    SequenceInput input;
    unsigned borrows = 0;
    input.borrow = [&](SpanSource source) -> const SpanView& {
        check(source == input.source && source != SpanSource::Other, "wrong borrow");
        ++borrows;
        return view;
    };
    Counts log;
    input.enumerate = [&] {
        check(input.source == SpanSource::Other, "unexpected enumeration");
        return std::make_unique<Cursor>(log, data);
    };
    uint64_t fuel = limit;
    size_t cuts = 0;
    for (auto kind : {SpanSource::Array, SpanSource::List, SpanSource::Other}) {
        input.source = kind;
        log = {};
        borrows = 0;
        fuel = limit;
        check(graph.invoke(input, fuel, 64, nullptr) == 42 && fuel < limit && fuel, "wrong value");
        if (kind == SpanSource::Other) {
            check(!borrows && log.opened == 1 && log.moves == 4 && log.reads == 3 && log.closed == 1,
                  "enumeration protocol");
        } else check(borrows == 1 && !log.opened, "borrow protocol");
        const auto steps = limit - fuel;
        for (uint64_t cut = 0; cut < steps; ++cut) {
            fuel = cut;
            try {
                (void)graph.invoke(input, fuel, 64, nullptr);
                throw std::runtime_error("budget not enforced");
            } catch (const ir::Error& error) {
                if (error.status != 7 || fuel || !error.image || !error.token)
                    std::cerr << "initial=" << cut << " remaining=" << fuel << " reason=" << error.reason << '\n';
                check(error.status == 7 && !fuel && error.image && error.token, "budget accounting");
                ++cuts;
            }
        }
        fuel = steps;
        check(graph.invoke(input, fuel, 64, nullptr) == 42 && !fuel, "exact budget");
        for (uint32_t depth = 0; depth < 3; ++depth) {
            fuel = limit;
            try {
                (void)graph.invoke(input, fuel, depth, nullptr);
                throw std::runtime_error("depth not enforced");
            } catch (const ir::Error& error) {
                check(error.status == 7, "depth accounting");
            }
        }
    }
    input.source = SpanSource::Other;
    data = {INT32_MAX, 1, 0};
    log = {};
    fuel = limit;
    try {
        (void)graph.invoke(input, fuel, 64, nullptr);
        throw std::runtime_error("checked addition did not throw");
    } catch (const SequenceException& error) {
        check(error.error.status == 6 && !std::strcmp(error.error.reason, "System.OverflowException") &&
              error.error.image && error.error.image != &graph.image(), "wrong overflow origin");
        check(log.moves == 2 && log.reads == 2 && log.closed == 1, "wrong overflow cleanup");
    }
    for (bool replace : {false, true}) {
        log = {};
        log.fail = true;
        log.replace = replace;
        fuel = limit;
        try {
            (void)graph.invoke(input, fuel, 64, nullptr);
            throw std::runtime_error("cursor exception lost");
        } catch (const vm::linq::QueryError& error) {
            const char* expected = replace ? "System.ArgumentException" : "System.InvalidOperationException";
            check(log.closed == 1 && !log.reads && !std::strcmp(error.type, expected), "wrong cursor cleanup");
        }
    }
    input.is_null = true;
    log = {};
    fuel = limit;
    try {
        (void)graph.invoke(input, fuel, 64, nullptr);
        throw std::runtime_error("null source accepted");
    } catch (const SequenceException& error) {
        check(!log.opened && error.error.status == 6 && error.parameter == u"source" &&
              !std::strcmp(error.error.reason, "System.ArgumentNullException") &&
              error.error.image == &graph.image(), "wrong null argument");
    }
    input.is_null = false;
    data.clear();
    fuel = limit;
    check(!graph.invoke(input, fuel, 64, nullptr) && log.closed == 1, "empty cursor recovery");
    std::cout << "PASS sequence budget cuts " << cuts << ", depth, three sources, exceptions and recovery\n";
}

void test_wide(const LinkedSequence& graph) {
    constexpr uint64_t budget = 50'000;
    std::vector<uint64_t> data{0x23456789fffffffeull, 0x0111111100000003ull, UINT64_MAX};
    uint32_t reads = 0;
    LongSequenceView view;
    view.length = static_cast<uint32_t>(data.size());
    view.get = [&](uint32_t i) { ++reads; return data.at(i); };
    SequenceInput input;
    input.source = SpanSource::Array;
    input.borrow_long = [&](SpanSource kind) -> const LongSequenceView& {
        check(kind == SpanSource::Array, "unexpected wide source");
        return view;
    };
    uint64_t fuel = budget;
    const auto invoke = [&] { return graph.invoke_bits(input, fuel, 64, nullptr); };
    check(invoke() == 0x2456789b00000000ull && reads == 3 && fuel < budget, "wide carry and read count");
    const auto steps = budget - fuel;
    for (uint64_t cut = 0; cut < steps; ++cut) {
        fuel = cut;
        try {
            (void)invoke();
            throw std::runtime_error("missing wide budget rejection");
        } catch (const ir::Error& error) {
            check(error.status == 7 && !fuel && error.image && error.token, "wide budget and provenance");
        }
    }
    fuel = steps;
    check(invoke() == 0x2456789b00000000ull && !fuel, "exact wide budget");
    for (uint32_t depth = 0; depth < 4; ++depth) {
        fuel = budget;
        try {
            (void)graph.invoke_bits(input, fuel, depth, nullptr);
            throw std::runtime_error("missing wide depth rejection");
        } catch (const ir::Error& error) {
            check(error.status == 7, "wide depth");
        }
    }
    for (bool positive : {false, true}) {
        data = positive ? std::vector<uint64_t>{INT64_MAX, 1, UINT64_MAX}
                        : std::vector<uint64_t>{uint64_t{1} << 63, UINT64_MAX, 1};
        reads = 0;
        fuel = budget;
        try {
            (void)invoke();
            throw std::runtime_error("missing wide overflow");
        } catch (const SequenceException& error) {
            check(error.error.status == 6 && !std::strcmp(error.error.reason, "System.OverflowException") &&
                  error.error.image && error.error.image != &graph.image() && error.error.il_offset == 2 &&
                  reads == 2, "wide overflow provenance and short circuit");
        }
    }
    fuel = budget;
    try {
        (void)graph.invoke(input, fuel, 64, nullptr);
        throw std::runtime_error("truncated wide result");
    } catch (const ir::Error& error) {
        check(error.status == 3 && fuel == budget, "wide API mismatch must precede execution");
    }
    input.borrow_long = {};
    try {
        (void)invoke();
        throw std::runtime_error("missing wide read service");
    } catch (const ir::Error& error) {
        check(error.status == 3, "wrong borrow contract");
    }
    input.is_null = true;
    fuel = budget;
    try {
        (void)invoke();
        throw std::runtime_error("missing null source failure");
    } catch (const SequenceException& error) {
        check(error.error.status == 6 && !std::strcmp(error.error.reason, "System.ArgumentNullException") &&
              error.error.image == &graph.image() && error.parameter == u"source", "wide null provenance");
    }
    std::cout << "PASS wide sequence budget cuts " << steps << ", depth, carry, overflow and rejection\n";
}

// The selector comes from a real external MethodSpec. Null checks,
// checked arithmetic, iteration and final conversion execute in its IL.
void test_selector(const LinkedSequence& graph) {
    constexpr uint64_t limit = 80'000;
    const std::vector<int32_t> data{19, 21, 2};
    SequenceInput input;
    Counts log;
    SequenceServiceSite site;
    input.callback_site = &site;
    uint32_t active = 0, calls = 0;
    input.activation = [&](const Function* fn) {
        if (fn) ++active;
        else --active;
    };
    input.enumerate = [&] { return std::make_unique<Cursor>(log, data); };
    input.selector = [&](int32_t n) {
        check(active == 2 && site.instruction && site.instruction->op == 0x6f, "selector site");
        ++calls;
        return n + 1;
    };
    uint64_t fuel = limit;
    check(graph.invoke(input, fuel, 64, nullptr) == 45 && !active, "selector value");
    check(calls == 3 && log.opened == 1 && log.reads == 3 && log.moves == 4 && log.closed == 1,
          "selector enumeration protocol");
    const auto steps = limit - fuel;
    check(steps && steps < limit, "invalid selector budget");
    for (uint64_t cut = 0; cut < steps; ++cut) {
        fuel = cut;
        try {
            (void)graph.invoke(input, fuel, 64, nullptr);
            throw std::runtime_error("ignored selector budget");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !fuel && e.image && e.token && !active, "selector budget accounting");
        }
    }
    for (uint32_t depth = 0; depth < 4; ++depth) {
        fuel = limit;
        try {
            (void)graph.invoke(input, fuel, depth, nullptr);
            throw std::runtime_error("ignored selector depth");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !active, "selector depth accounting");
        }
    }
    fuel = steps;
    check(graph.invoke(input, fuel, 64, nullptr) == 45 && !fuel && !active, "exact selector budget");
    log = {};
    input.selector = {};
    for (bool missing_source : {false, true}) {
        fuel = limit;
        input.is_null = missing_source;
        try {
            (void)graph.invoke(input, fuel, 64, nullptr);
            throw std::runtime_error("missing argument accepted");
        } catch (const SequenceException& e) {
            check(e.error.status == 6 && e.parameter == (missing_source ? u"source" : u"selector") &&
                  !active && !log.opened, "selector null precedence");
        }
    }
    std::cout << "PASS selector budget cuts " << steps << ", depth, recovery and null order\n";
}

struct NullableCursor final : OptionalSequenceEnumerator {
    Cursor source;
    const std::vector<OptionalInteger>& values;
    NullableCursor(Counts& events, const std::vector<int32_t>& indexes, const std::vector<OptionalInteger>& items)
        : source(events, indexes), values(items) {}
    bool move_next() override { return source.move_next(); }
    OptionalInteger current() const override { return values.at(source.current()); }
    void dispose() override { source.dispose(); }
};

void test_nullable(const LinkedSequence& graph) {
    constexpr uint64_t limit = 80'000;
    const bool direct = graph.has_selector();
    const uint64_t high = graph.wide() ? 0x1234567800000000ull : 0;
    std::vector<OptionalInteger> data{high + 17, std::nullopt, 25};
    std::vector<int32_t> indexes{0, 1, 2};
    SequenceInput input;
    Counts log;
    uint32_t active = 0;
    input.activation = [&](const Function* fn) {
        if (fn) ++active;
        else --active;
    };
    if (direct) {
        input.enumerate = [&] { return std::make_unique<Cursor>(log, indexes); };
        input.optional_selector = [&](int32_t index) {
            check(active == 2, "lost nullable activation");
            return data.at(index);
        };
    } else {
        input.enumerate_optional = [&] { return std::make_unique<NullableCursor>(log, indexes, data); };
    }
    uint64_t fuel = limit;
    const auto run = [&](uint32_t depth = 64) { return graph.invoke_optional(input, fuel, depth, nullptr); };
    check(run() == high + 42 && !active && log.opened == 1 && log.moves == 4 && log.reads == 3 && log.closed == 1,
          "nullable protocol");
    const auto steps = limit - fuel;
    check(steps && steps < limit, "wrong nullable instruction count");
    for (uint64_t cut = 0; cut < steps; ++cut) {
        fuel = cut;
        try {
            (void)run();
            throw std::runtime_error("nullable budget ignored");
        } catch (const ir::Error& error) {
            check(error.status == 7 && !fuel && !active && error.image && error.token, "nullable budget");
        }
    }
    for (uint32_t depth = 0; depth < 4; ++depth) {
        fuel = limit;
        try {
            (void)run(depth);
            throw std::runtime_error("nullable depth ignored");
        } catch (const ir::Error& error) {
            check(error.status == 7 && !active, "nullable depth");
        }
    }
    fuel = steps;
    check(run() == high + 42 && !fuel && !active, "nullable exact budget");
    fuel = limit;
    try {
        (void)graph.invoke_bits(input, fuel, 64, nullptr);
        throw std::runtime_error("nullable result accepted as scalar");
    } catch (const ir::Error& error) {
        check(error.status == 3 && fuel == limit && !active, "nullable result type");
    }
    for (bool replace : {false, true}) {
        data = {graph.wide() ? INT64_MAX : INT32_MAX, std::nullopt, 1};
        log = {};
        log.replace = replace;
        fuel = limit;
        try {
            (void)run();
            throw std::runtime_error("missing nullable overflow");
        } catch (const SequenceException& error) {
            check(!replace && error.error.status == 6 && !std::strcmp(error.error.reason, "System.OverflowException") &&
                  error.error.image && error.error.image != &graph.image(), "wrong nullable overflow");
        } catch (const vm::linq::QueryError& error) {
            check(replace && !std::strcmp(error.type, "System.ArgumentException"), "wrong nullable replacement");
        }
        check(log.closed == 1 && log.moves == 3 && log.reads == 3 && !active, "wrong nullable cleanup");
    }
    log = {};
    fuel = limit;
    data.assign(3, std::nullopt);
    check(run() == 0 && !active && log.closed == 1, "all-null recovery");
    indexes.clear();
    fuel = limit;
    check(run() == 0 && !active && log.closed == 2, "empty nullable recovery");
    std::cout << "PASS nullable " << (graph.wide() ? "Int64" : "Int32") << (direct ? " selector" : " sequence")
              << " cuts " << steps << ", depth, replacement and recovery\n";
}

void test_projection(const LinkedSequence& select, const LinkedSequence& sum,
                     const LinkedSequence& other_sum, bool small) {
    constexpr uint64_t budget = 80'000;
    const uint64_t high = select.wide() ? 0x1234567800000000ull : 0;
    const uint64_t base = high + (select.nullable() ? 0u : 2u);
    uint32_t active = 0;
    const auto run = [&](uint64_t& fuel, uint32_t depth) {
        SequenceInput input;
        SequenceStatics statics;
        SequenceServiceSite site;
        unsigned calls = 0, lookups = 0;
        std::vector<int32_t> data{1, 2, 3};
        Counts log;
        input.source = SpanSource::Array;
        input.statics = &statics;
        input.callback_site = &site;
        input.thread_id = [] { return 7u; };
        input.activation = [&](const Function* fn) {
            if (fn) ++active;
            else --active;
        };
        input.lookup_switch = [&](const std::u16string& key) -> std::optional<bool> {
            check(key == u"System.Linq.Enumerable.IsSizeOptimized", "wrong switch");
            ++lookups;
            return small;
        };
        input.array_length = 3;
        input.array_item = [&](uint32_t i) { return data.at(i); };
        input.enumerate = [&] { return std::make_unique<Cursor>(log, data); };
        input.optional_selector = [&](int32_t item) -> OptionalInteger {
            check(active == 3 && site.method && site.method->name == "MoveNext" &&
                  site.instruction && site.instruction->op == 0x6f, "wrong iterator callback site");
            ++calls;
            if (item == 2 && select.nullable()) return {};
            return (item == 3 ? high : 0) + static_cast<uint32_t>(item);
        };
        input.projection = select.project(input, fuel, depth, nullptr);
        check(!calls && !active && lookups == 1, "eager selector or switch");
        if (depth == 64 && fuel > budget / 2) {
            const auto reject = [&](const LinkedSequence& consumer, const SequenceInput& altered) {
                const auto before = fuel;
                try {
                    consumer.invoke_optional(altered, fuel, depth, nullptr);
                    throw std::runtime_error("invalid projection context accepted");
                } catch (const ir::Error& error) {
                    check(error.status == 3 && fuel == before && !active && !calls, "invalid context ran IL");
                }
            };
            reject(other_sum, input);
            auto altered = input;
            ++altered.array_length;
            reject(sum, altered);
            altered = input;
            altered.optional_selector = {};
            reject(sum, altered);
        }
        data[0] = 9;
        check(sum.invoke_optional(input, fuel, depth, nullptr) == base + 12, "wrong deferred value");
        data[0] = 6;
        check(sum.invoke_optional(input, fuel, depth, nullptr) == base + 9, "wrong clone value");
        check(calls == 6 && !active && lookups == 1 && log.opened == (small ? 2u : 0u), "wrong projection state");
    };
    uint64_t fuel = budget;
    run(fuel, 64);
    const auto steps = budget - fuel;
    check(steps && steps < budget, "wrong projection cost");
    for (uint64_t cut = 0; cut < steps; ++cut) {
        fuel = cut;
        try {
            run(fuel, 64);
            throw std::runtime_error("projection budget ignored");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !fuel && !active && e.image && e.token, "projection budget mismatch");
        }
    }
    for (uint32_t depth = 0; depth < 5; ++depth) {
        fuel = budget;
        try {
            run(fuel, depth);
            throw std::runtime_error("projection depth ignored");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !active, "projection depth mismatch");
        }
    }
    fuel = steps;
    run(fuel, 64);
    check(!fuel, "projection exact budget");
    std::cout << "PASS " << (select.nullable() ? "nullable " : "")
              << (select.wide() ? "Int64" : "Int32") << (small ? " small" : " array")
              << " projection cuts " << steps << ", deferred reads, clone and recovery\n";
}

void test_projections(vm::ManagedCalls& calls, vm::ManagedCalls& other, Module& source, bool nullable) {
    unsigned widths = 0;
    const auto& tables = source.tables;
    for (uint32_t i = 1; i <= tables.count(43); ++i) {
        const auto method = tables.get(43, i, 0);
        if (!(method & 1u) || tables.string(tables.get(10, method >> 1, 1)) != "Select") continue;
        const auto project = calls.bind_sequence(source, 0x2b000000u | i);
        check(project && project->projects(), "missing Select body");
        // The caller also formats reference rows using Select<int, int>.
        // Check the exact element family, then exercise only the requested one.
        const auto spec = metadata::read_method_spec(source.pe, source.tables, 0x2b000000u | i, {});
        using E = metadata::ElementType;
        const auto& item = spec.arguments.at(1);
        check(project->nullable() == (item.kind == E::GenericInst), "wrong projected element family");
        const auto scalar = project->nullable() ? item.children.at(1).kind : item.kind;
        check(scalar == (project->wide() ? E::I8 : E::I4), "wrong projected element width");
        if (project->nullable() != nullable) continue;
        for (uint32_t j = 1; j <= tables.count(10); ++j) {
            if (tables.string(tables.get(10, j, 1)) != "Sum") continue;
            const auto sig = tables.blob(tables.get(10, j, 2));
            if (source.image.bytes.at(sig.offset) & 0x10u) continue;
            const auto sum = calls.bind_sequence(source, 0x0a000000u | j);
            if (!sum || sum->nullable() != nullable || sum->wide() != project->wide()) continue;
            const auto other_sum = other.bind_sequence(source, 0x0a000000u | j);
            check(other_sum != nullptr, "missing foreign consumer");
            for (bool small : {false, true}) test_projection(*project, *sum, *other_sum, small);
            widths |= sum->wide() ? 2u : 1u;
        }
    }
    check(widths == 3, "missing closed projection");
}

// All targets come from the real closed MethodSpecs. Exercise absence of
// the implementation separately from a resolved method lacking executable IL.
void missing_filter_target(Module& source, const std::vector<const Image*>& refs, uint32_t token) {
    std::vector<const Image*> partial;
    const Image* linq = nullptr;
    for (const auto* image : refs) {
        if (image->assembly_name == "System.Linq") linq = image;
        else partial.push_back(image);
    }
    check(linq && token, "missing filter fixture");
    {
        vm::ManagedCalls missing(partial);
        check(!missing.bind_sequence(source, token), "created a target without the implementation");
    }
    Image copy = *linq;
    partial.push_back(&copy);
    unsigned damaged = 0;
    for (auto& method : copy.methods) {
        const bool wrapper = method.type == "System.Linq.Enumerable+IEnumerableWhereIterator`1" &&
                             (method.name == "MoveNext" || method.name == "Dispose");
        const bool combine = method.type == "System.Linq.Utilities" && method.name == "CombinePredicates";
        const bool lambda = method.type.find("System.Linq.Utilities+") == 0 &&
                            method.name == "<CombinePredicates>b__0";
        if (!wrapper && !combine && !lambda) continue;
        const auto rva = method.rva;
        method.rva = 0;
        try {
            vm::ManagedCalls unavailable(partial);
            unavailable.bind_sequence(source, token);
            throw std::runtime_error("accepted an unavailable iterator body");
        } catch (const metadata::ParseError& e) {
            check(e.status == 5 && e.offset == method.signature_offset, "wrong missing body rejection");
            ++damaged;
        }
        method.rva = rva;
    }
    check(damaged == 4, "missing negative targets");
}

void test_reverse(const LinkedSequence& select, const LinkedSequence& where, const LinkedSequence& any,
                  const LinkedSequence& foreign) {
    constexpr uint64_t budget = 80'000;
    unsigned active = 0;
    const auto run = [&](uint64_t& fuel, uint32_t depth) {
        SequenceInput in;
        SequenceStatics statics;
        SequenceServiceSite site;
        in.source = SpanSource::Array;
        in.statics = &statics;
        in.callback_site = &site;
        in.thread_id = [] { return 12u; };
        in.lookup_switch = [](const std::u16string&) { return false; };
        in.array_length = 3;
        in.array_item = [](uint32_t index) { return 1 + static_cast<int32_t>(index); };
        in.activation = [&](const Function* fn) {
            if (fn) ++active;
            else --active;
        };
        std::string order;
        const auto record = [&](char event, unsigned frames, uint32_t il) {
            check(active == frames && site.instruction && site.instruction->op == 0x6f &&
                  site.instruction->il == il, "misattributed nested callback");
            order += event;
        };
        in.optional_selector = [&](int32_t value) { record('s', 3, 0x32); return value + 10; };
        in.predicate = [&](int32_t value) { record('p', 2, 0x3e); return value >= 12; };
        in.selector = [&](int32_t value) { record('a', 1, 0x63); return value == 12; };
        const bool controls = depth == 64 && fuel == budget;
        if (controls) {
            auto separate = budget;
            SequenceStatics other_statics;
            auto detached = in;
            detached.statics = &other_statics;
            const auto other = foreign.project(detached, separate, depth, nullptr);
            check(!where.accepts_filter(*other), "foreign projection accepted");
        }
        in.upstream = select.project(in, fuel, depth, nullptr);
        in.source = SpanSource::Other;
        check(where.accepts_filter(*in.upstream), "reverse composition rejected");
        in.projection = where.project(in, fuel, depth, nullptr);
        in.upstream.reset();
        check(select.accepts_filter(*in.projection) && order.empty() && !active, "unexpected eager work");
        if (controls) {
            for (unsigned i = 0; i != 3; ++i) {
                auto invalid = in;
                if (i == 0) invalid.optional_selector = {};
                if (i == 1) invalid.predicate = {};
                if (i == 2) ++invalid.array_length;
                const auto before = fuel;
                try {
                    any.invoke(invalid, fuel, depth, nullptr);
                    throw std::runtime_error("incomplete input executed");
                } catch (const ir::Error& e) {
                    check(e.status == 3 && before == fuel && !active && order.empty(), "bad reverse rejection");
                }
            }
        }
        check(any.invoke(in, fuel, depth, nullptr) && !active && order == "spspa", "early nested cleanup");
        order.clear();
        in.selector = [&](int32_t) { record('a', 1, 0x63); return false; };
        check(!any.invoke(in, fuel, depth, nullptr) && !active && order == "spspaspa", "nested retry");
    };
    uint64_t fuel = budget;
    run(fuel, 64);
    const auto steps = budget - fuel;
    check(steps && steps < budget, "invalid nested iteration budget");
    for (uint64_t cut = 0; cut < steps; ++cut) {
        fuel = cut;
        try {
            run(fuel, 64);
            throw std::runtime_error("reverse budget ignored");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !fuel && e.token && e.image && !active, "reverse budget mismatch");
        }
    }
    for (uint32_t depth = 0; depth < 5; ++depth) {
        fuel = budget;
        try {
            run(fuel, depth);
            throw std::runtime_error("reverse depth ignored");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !active, "reverse depth mismatch");
        }
    }
    fuel = steps;
    run(fuel, 64);
    check(!fuel && !active, "reverse exact budget");
    // Array.Empty has no instance fields and must remain lazy on another stage.
    SequenceInput empty;
    SequenceStatics statics;
    empty.statics = &statics;
    empty.thread_id = [] { return 12u; };
    empty.lookup_switch = [](const std::u16string&) { return false; };
    empty.source = SpanSource::Array;
    empty.array_item = [](uint32_t) -> int32_t { throw std::runtime_error("empty source read"); };
    empty.predicate = [](int32_t) -> int32_t { throw std::runtime_error("empty callback"); };
    empty.selector = empty.predicate;
    empty.optional_selector = [](int32_t) -> OptionalInteger { throw std::runtime_error("empty map"); };
    fuel = budget;
    empty.upstream = select.project(empty, fuel, 64, nullptr);
    check(where.accepts_filter(*empty.upstream), "first empty projection rejected");
    empty.source = SpanSource::Other;
    empty.projection = where.project(empty, fuel, 64, nullptr);
    empty.upstream.reset();
    check(!any.invoke(empty, fuel, 64, nullptr), "wrong empty result");
    check(select.accepts_filter(*empty.projection), "empty third operator rejected");
    empty.listeners = {{false, empty.predicate}, {true, empty.predicate}};
    empty.upstream = std::move(empty.projection);
    empty.projection = select.project(empty, fuel, 64, nullptr);
    empty.upstream.reset();
    empty.listeners.push_back({false, empty.predicate});
    check(!any.invoke(empty, fuel, 64, nullptr), "third empty result");
    std::cout << "PASS Select / Where / Any " << steps
              << " cuts, nested clone, depth recovery, unavailable bodies and rejected input\n";
}

void test_list_source(const LinkedSequence& where, const LinkedSequence& any) {
    constexpr uint64_t budget = 80000;
    unsigned active = 0;
    const auto exercise = [&](uint64_t& fuel, bool controls) {
        SequenceInput input;
        SequenceStatics statics;
        input.source = SpanSource::List;
        input.statics = &statics;
        input.thread_id = [] { return 12u; };
        input.lookup_switch = [](const std::u16string&) { return false; };
        input.activation = [&](const Function* fn) {
            if (fn) ++active;
            else --active;
        };
        std::vector<int32_t> list{1, 2};
        uint32_t version = 0;
        unsigned reads = 0;
        input.list.identity = 9;
        input.list.version = [&] { return version; };
        input.list.count = [&] { return static_cast<int32_t>(list.size()); };
        input.list.item = [&](int32_t i) { ++reads; return list.at(static_cast<size_t>(i)); };
        input.predicate = [&](int32_t n) {
            if (n == 1) {
                list.push_back(3);
                ++version;
            }
            return true;
        };
        input.selector = [](int32_t n) { return n == 1; };
        input.projection = where.project(input, fuel, 64, nullptr);
        input.source = SpanSource::Other;
        check(!reads && !active, "eager list enumeration");
        if (controls) {
            for (unsigned i = 0; i != 4; ++i) {
                auto bad = input;
                if (!i) ++bad.list.identity;
                if (i == 1) bad.list.count = {};
                if (i == 2) bad.list.version = {};
                if (i == 3) bad.list.item = {};
                const auto before = fuel;
                try {
                    any.invoke(bad, fuel, 64, nullptr);
                    throw std::runtime_error("unbound list source executed");
                } catch (const ir::Error& e) {
                    check(e.status == 3 && fuel == before && !active && !reads, "bad list rejection");
                }
            }
        }
        check(any.invoke(input, fuel, 64, nullptr) && version == 1 && reads == 1 && !active,
              "version checked after early exit");
        input.selector = [](int32_t) { return false; };
        try {
            any.invoke(input, fuel, 64, nullptr);
            throw std::runtime_error("missing enumerator version check");
        } catch (const SequenceException& e) {
            check(e.error.status == 6 && e.error.image && e.error.image->assembly_name == "System.Private.CoreLib" &&
                  std::string(e.error.reason) == "System.InvalidOperationException" &&
                  version == 2 && reads == 2 && !active, "wrong list mutation unwind");
        }
        input.predicate = [](int32_t) { return true; };
        check(!any.invoke(input, fuel, 64, nullptr) && reads == 6 && !active, "list clone recovery");
    };
    uint64_t fuel = budget;
    exercise(fuel, true);
    const auto steps = budget - fuel;
    check(steps && steps < budget, "invalid list budget");
    for (uint64_t cut = 0; cut < steps; ++cut) {
        fuel = cut;
        try {
            exercise(fuel, false);
            throw std::runtime_error("ignored list budget");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !fuel && e.token && e.image && !active, "list budget mismatch");
        }
    }
    fuel = steps;
    exercise(fuel, false);
    check(!fuel && !active, "wrong exact list budget");
    std::cout << "PASS List Where / Any " << steps
              << " cuts, mutation, short circuit, rejected sources and clone recovery\n";
}

void test_patterns(const LinkedSequence& where, const LinkedSequence& select, const LinkedSequence& any) {
    for (bool list : {false, true}) {
        for (uint32_t pattern : {0u, 0xffffffffu, 0xaaaaaaaau, 0x55555555u, 0x335ae687u}) {
            SequenceInput input;
            SequenceStatics statics;
            input.source = list ? SpanSource::List : SpanSource::Array;
            input.statics = &statics;
            input.thread_id = [] { return 9u; };
            input.lookup_switch = [](const std::u16string&) { return false; };
            if (list) {
                input.list.identity = 6;
                input.list.version = [] { return 2u; };
                input.list.count = [] { return 1; };
                input.list.item = [](int32_t) { return 10; };
            } else {
                input.array_length = 1;
                input.array_item = [](uint32_t) { return 10; };
            }
            uint64_t fuel = 80'000;
            uint32_t calls = 0;
            int32_t expected = 10;
            for (uint32_t i = 0; i != 32; ++i) {
                const bool filter = (pattern >> i) & 1u;
                const auto& fn = filter ? where : select;
                const auto listener = [&, i, filter](int32_t n) {
                    check(calls++ % 32 == i, "wrong deep query listener order");
                    return filter ? 1 : n + 1;
                };
                if (filter) input.predicate = listener;
                else {
                    ++expected;
                    input.optional_selector = listener;
                }
                input.upstream = fn.project(input, fuel, 64, nullptr);
                input.listeners.push_back({filter, listener});
                input.source = SpanSource::Other;
            }
            check(calls == 0, "eager deep query");
            input.projection = std::move(input.upstream);
            input.selector = [&](int32_t n) { return n == expected; };
            for (uint32_t pass = 1; pass <= 2; ++pass)
                check(any.invoke(input, fuel, 64, nullptr) && calls == pass * 32, "wrong deep clone");
        }
    }
    std::cout << "PASS 32-stage array and List patterns, repeated predicate, map, alternating and mixed\n";
}

void test_layers(const LinkedSequence& where, const LinkedSequence& select, const LinkedSequence& any) {
    constexpr uint64_t budget = 80'000;
    unsigned active = 0;
    const auto run = [&](uint64_t& fuel, uint32_t depth, bool controls) {
        SequenceInput input;
        SequenceStatics statics;
        SequenceServiceSite site;
        input.source = SpanSource::List;
        input.statics = &statics;
        input.callback_site = &site;
        input.thread_id = [] { return 12u; };
        input.lookup_switch = [](const std::u16string&) { return false; };
        input.activation = [&](const Function* fn) {
            if (fn) ++active;
            else --active;
        };
        std::vector<int32_t> list{1, 0, 2};
        uint32_t version = 0;
        unsigned reads = 0;
        input.list.identity = 8;
        input.list.version = [&] { return version; };
        input.list.count = [&] { return static_cast<int32_t>(list.size()); };
        input.list.item = [&](int32_t i) { ++reads; return list.at(static_cast<size_t>(i)); };
        std::string order;
        bool mutate = true;
        const auto track = [&](char tag, uint32_t il) {
            check(site.instruction && site.instruction->op == 0x6f && site.instruction->il == il &&
                  site.method && site.method->type.find("System.Linq.Utilities+") == 0 && active,
                  "wrong combined callback");
            order += tag;
        };
        const auto append = [&](const LinkedSequence& fn, std::function<int32_t(int32_t)> listener) {
            if (fn.has_predicate()) input.predicate = listener;
            else input.optional_selector = listener;
            input.upstream = fn.project(input, fuel, depth, nullptr);
            input.listeners.push_back({fn.has_predicate(), listener});
            input.source = SpanSource::Other;
            input.predicate = {};
            input.optional_selector = {};
        };
        append(where, [&](int32_t n) { track('p', 7); return n > 0; });
        append(where, [&](int32_t n) { track('q', 0x15); return n < 5; });
        append(select, [&](int32_t n) { track('r', 0xd); return n + 2; });
        append(select, [&](int32_t n) {
            track('s', 0x12);
            if (mutate) {
                list.push_back(3);
                ++version;
            }
            return n * 3;
        });
        append(where, [&](int32_t n) { order += 'u'; return n > 5; });
        append(select, [&](int32_t n) { order += 't'; return n + 3; });
        input.projection = std::move(input.upstream);
        input.selector = [&](int32_t n) { order += 'a'; return n == 12; };
        check(!reads && !active && order.empty(), "eager combined delegation");
        if (controls) {
            for (unsigned i = 0; i != 4; ++i) {
                auto bad = input;
                if (i == 0) bad.listeners.at(1).predicate = false;
                if (i == 1) bad.listeners.at(2).invoke = {};
                if (i == 2) bad.listeners.pop_back();
                if (i == 3) bad.listeners.push_back({false, input.selector});
                const auto before = fuel;
                try {
                    any.invoke(bad, fuel, depth, nullptr);
                    throw std::runtime_error("invalid listener accepted");
                } catch (const ir::Error& e) {
                    check(e.status == 3 && before == fuel && !active && !reads, "invalid listener work");
                }
            }
        }
        check(any.invoke(input, fuel, depth, nullptr) && !active && version == 1 && reads == 1 &&
              order == "pqrsuta", "premature combined version check");
        order.clear();
        input.selector = [&](int32_t) { order += 'a'; return false; };
        try {
            any.invoke(input, fuel, depth, nullptr);
            throw std::runtime_error("missed combined mutation");
        } catch (const SequenceException& e) {
            check(e.error.status == 6 && std::string(e.error.reason) == "System.InvalidOperationException" &&
                  !active && version == 2 && reads == 2 && order == "pqrsuta", "wrong combined mutation");
        }
        mutate = false;
        order.clear();
        check(!any.invoke(input, fuel, depth, nullptr) && !active && reads == 7 &&
              order == "pqrsutappqrsutapqrsutapqrsuta", "combined retry or predicate order");
    };
    uint64_t fuel = budget;
    run(fuel, 64, true);
    const auto steps = budget - fuel;
    check(steps && steps < budget, "invalid combined cost");
    for (uint64_t cut = 0; cut < steps; ++cut) {
        fuel = cut;
        try {
            run(fuel, 64, false);
            throw std::runtime_error("ignored combined budget");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !fuel && e.token && e.image && !active, "combined budget mismatch");
        }
    }
    for (uint32_t depth = 0; depth < 6; ++depth) {
        fuel = budget;
        try {
            run(fuel, depth, false);
            throw std::runtime_error("ignored combined depth");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !active, "wrong combined depth");
        }
    }
    fuel = steps;
    run(fuel, 64, false);
    check(!fuel && !active, "wrong exact combined budget");
    std::cout << "PASS six-stage List Any " << steps
              << " cuts, short circuit, listener checks, version mismatch, clone and depth recovery\n";
}

void test_filtered(vm::ManagedCalls& calls, vm::ManagedCalls& other, Module& source,
                   const std::vector<const Image*>& refs, bool reverse, bool list) {
    uint32_t where_spec = 0;
    std::shared_ptr<const LinkedSequence> where, select, foreign, any;
    const auto& tables = source.tables;
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const auto method = tables.get(43, row, 0);
        if (!(method & 1u)) continue;
        const auto name = tables.string(tables.get(10, method >> 1, 1));
        if (name != "Where" && name != "Select" && name != "Any") continue;
        const auto token = 0x2b000000u | row;
        const auto bound = calls.bind_sequence(source, token);
        if (!bound || bound->nullable() || bound->wide()) continue;
        if (name == "Where") {
            where = bound;
            where_spec = token;
        }
        if (name == "Any") any = bound;
        if (name == "Select") {
            select = bound;
            foreign = other.bind_sequence(source, token);
        }
    }
    check(where && select && foreign && any && where->projects() && where->has_predicate() &&
          select->projects() && !select->has_predicate() && !any->projects() && any->has_predicate(),
          "missing closed sequence method");
    if (list) {
        test_list_source(*where, *any);
        test_layers(*where, *select, *any);
        test_patterns(*where, *select, *any);
        return;
    }
    if (reverse) {
        missing_filter_target(source, refs, where_spec);
        test_reverse(*select, *where, *any, *foreign);
        return;
    }
    constexpr uint64_t budget = 80'000;
    uint32_t active = 0;
    const auto run = [&](uint64_t& fuel, uint32_t depth) {
        const std::vector<int32_t> data{0, 5, 3};
        SequenceInput in;
        SequenceStatics statics;
        SequenceServiceSite site;
        in.source = SpanSource::Array;
        in.statics = &statics;
        in.callback_site = &site;
        in.thread_id = [] { return 13u; };
        in.activation = [&](const Function* fn) {
            if (fn) ++active;
            else --active;
        };
        in.lookup_switch = [](const std::u16string&) { return false; };
        in.array_length = 3;
        in.array_item = [&](uint32_t i) { return data.at(i); };
        std::string calls_seen;
        const auto record = [&](char event, uint32_t il) {
            check(active && site.instruction && site.instruction->op == 0x6f && site.instruction->il == il,
                  "missing or stale callback site");
            calls_seen += event;
        };
        in.predicate = [&](int32_t item) { record('p', 0x33); return item > 0; };
        in.optional_selector = [&](int32_t item) { record('s', 0x42); return item * 2u; };
        in.selector = [&](int32_t item) { record('a', 0x63); return item == 10; };
        in.upstream = where->project(in, fuel, depth, nullptr);
        check(select->accepts_filter(*in.upstream) && where->accepts_filter(*in.upstream) &&
              !foreign->accepts_filter(*in.upstream), "untrusted iterator source");
        in.source = SpanSource::Other;
        if (depth == 64 && fuel > budget / 2) {
            const auto reject = [&](const LinkedSequence& target, const SequenceInput& invalid) {
                const auto before = fuel;
                try {
                    target.project(invalid, fuel, depth, nullptr);
                    throw std::runtime_error("invalid composition accepted");
                } catch (const ir::Error& err) {
                    check(err.status == 3 && fuel == before && !active, "ran invalid composition");
                }
            };
            reject(*foreign, in);
            auto bad = in;
            bad.predicate = {};
            reject(*select, bad);
            bad = in;
            ++bad.array_length;
            reject(*select, bad);
        }
        in.projection = select->project(in, fuel, depth, nullptr);
        in.upstream.reset();
        check(select->accepts_filter(*in.projection) && !active && calls_seen.empty(), "eager filter");
        check(any->invoke(in, fuel, depth, nullptr) == 1 && !active && calls_seen == "ppsa",
              "missing early return");
        in.selector = [&](int32_t) { record('a', 0x63); return false; };
        calls_seen.clear();
        check(!any->invoke(in, fuel, depth, nullptr) && !active && calls_seen == "ppsapsa",
              "missing iterator clone");
    };
    uint64_t fuel = budget;
    run(fuel, 64);
    const auto steps = budget - fuel;
    check(steps && steps < budget, "wrong filter cost");
    for (uint64_t cut = 0; cut < steps; ++cut) {
        fuel = cut;
        try {
            run(fuel, 64);
            throw std::runtime_error("missing filter budget check");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !fuel && !active && e.image && e.token, "filter budget mismatch");
        }
    }
    for (uint32_t depth = 0; depth < 5; ++depth) {
        fuel = budget;
        try {
            run(fuel, depth);
            throw std::runtime_error("filter depth ignored");
        } catch (const ir::Error& e) {
            check(e.status == 7 && !active, "filter depth mismatch");
        }
    }
    fuel = steps;
    run(fuel, 64);
    check(!fuel, "filter exact budget");

    const std::vector<int32_t> data{3, 4, 9};
    SequenceInput in;
    SequenceStatics statics;
    Counts log;
    in.source = SpanSource::Array;
    in.statics = &statics;
    in.thread_id = [] { return 9u; };
    in.lookup_switch = [](const std::u16string&) { return true; };
    in.array_length = 3;
    in.array_item = [&](uint32_t i) { return data.at(i); };
    in.enumerate = [&] { return std::make_unique<Cursor>(log, data); };
    in.predicate = [](int32_t item) { return item != 3; };
    in.selector = [](int32_t item) { return item == 4; };
    SpanView view;
    view.get = in.array_item;
    view.length = in.array_length;
    in.borrow = [&](SpanSource) -> const SpanView& { return view; };
    fuel = budget;
    check(any->invoke(in, fuel, 64, nullptr) && !log.opened, "array predicate did not use span");
    in.projection = where->project(in, fuel, 64, nullptr);
    check(!select->accepts_filter(*in.projection), "size-optimized filter dispatched to array override");
    check(any->invoke(in, fuel, 64, nullptr) && log.opened == 1 && log.moves == 2 && log.reads == 2,
          "size-optimized filter");
    std::cout << "PASS Where / Select / Any " << steps
              << " cuts, activation and depth recovery, short circuit, clone and rejected contexts\n";
}

int main_impl(int argc, char** argv) {
    const bool reverse = argc > 1 && !std::strcmp(argv[1], "--reverse");
    const bool list = argc > 1 && !std::strcmp(argv[1], "--list");
    const bool filtered = list || reverse || (argc > 1 && !std::strcmp(argv[1], "--filtered"));
    const bool plain = argc > 1 && !std::strcmp(argv[1], "--plain-projection");
    const bool projection = plain || (argc > 1 && !std::strcmp(argv[1], "--projection"));
    const bool optional_selector = argc > 1 && !std::strcmp(argv[1], "--nullable-selector");
    const bool selector = optional_selector || (argc > 1 && !std::strcmp(argv[1], "--selector"));
    const bool optional = optional_selector || (argc > 1 && !std::strcmp(argv[1], "--nullable"));
    if (selector || optional || projection || filtered) {
        --argc;
        ++argv;
    }
    check(argc >= 5, "usage: sequence_test [--selector|--nullable|--nullable-selector|"
                     "--projection|--plain-projection|--filtered|--reverse|--list] CALLER ...");
    std::vector<Image> images;
    images.reserve(argc - 1);
    for (int i = 1; i < argc; ++i) images.push_back(load(argv[i]));
    std::vector<const Image*> refs;
    for (const auto& image : images) refs.push_back(&image);
    vm::ManagedCalls calls(refs);
    vm::ManagedCalls other(refs);
    Module source(images.front());
    if (filtered) {
        test_filtered(calls, other, source, refs, reverse, list);
        return 0;
    }
    if (projection) {
        test_projections(calls, other, source, !plain);
        return 0;
    }
    const auto table = selector ? 43u : 10u;
    unsigned widths = 0;
    for (uint32_t i = 1; i <= source.tables.count(table); ++i) {
        uint32_t row = i;
        if (selector) {
            const auto base = source.tables.get(43, i, 0);
            if (!(base & 1u)) continue;
            row = base >> 1;
        }
        if (source.tables.string(source.tables.get(10, row, 1)) != "Sum") continue;
        // Generic Sum definitions are exercised through MethodSpec below.
        const auto signature = source.tables.blob(source.tables.get(10, row, 2));
        if (!selector && signature.size && (source.image.bytes.at(signature.offset) & 0x10u)) continue;
        const auto member = (table << 24) | i;
        auto graph = calls.bind_sequence(source, member);
        if (!graph || optional != graph->nullable()) continue;
        check(graph->matches(&calls, source.image, member) && graph->bytes() &&
              !graph->matches(&calls, source.image, member + 1) &&
              !graph->matches(&other, source.image, member) &&
              !graph->matches(&calls, graph->image(), member) &&
              graph == calls.bind_sequence(source, member), "sequence cache identity");
        check(selector == graph->has_selector(), "wrong selector binding");
        if (selector) {
            bool rejected = false;
            try {
                rejected = !calls.bind_sequence(source, 0x0a000000u | row);
            } catch (const metadata::ParseError& error) {
                rejected = error.status == 5;
            }
            check(rejected, "uninstantiated selector accepted");
        }
        if (optional) {
            test_nullable(*graph);
            widths |= graph->wide() ? 2u : 1u;
            continue;
        }
        if (selector) test_selector(*graph);
        else if (graph->wide()) test_wide(*graph);
        else test(*graph);
        return 0;
    }
    if (optional && widths == 3) return 0;
    throw std::runtime_error("missing Enumerable.Sum reference");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return main_impl(argc, argv);
    } catch (const metadata::ParseError& error) {
        std::cerr << "metadata " << error.status << " at " << error.offset << " " << error.reason << '\n';
    } catch (const ir::Error& error) {
        std::cerr << "IL " << error.status << " at " << std::hex << error.token << "+" << error.il_offset
                  << " " << error.reason << '\n';
    } catch (const SequenceException& error) {
        std::cerr << "unexpected exception " << error.error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
