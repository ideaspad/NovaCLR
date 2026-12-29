// Load the same public caller as the differential. Keep handles while
// dependencies change and vary only the internal execution limits.
#include "host/invoke.h"
#include "vm/typed/list_span_slots.h"
#include "vm/typed/list_value.h"
#include "novaclr.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace {
std::string diagnostic() {
    char text[2048]{};
    uint32_t n = sizeof(text);
    if (novaclr_diagnostic(text, n, &n)) return {};
    return text;
}

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "list span limits at line %d: %s\n", line, diagnostic().c_str());
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

void check_borrow_lifetime() {
    using namespace novaclr::vm::typed;
    ListSpanSlots slots;
    Function frame;
    frame.signature.parameters = {{Kind::Span}, {Kind::ReadOnlySpan}};
    frame.locals = {{Kind::ByRef}, {Kind::Span}};
    frame.code.resize(26);
    const auto ins = [&](uint32_t at, uint32_t op, uint32_t operand) {
        frame.code.at(at).op = op;
        frame.code.at(at).operand = operand;
    };
    // The switch and backward branch form overlapping intervals.
    ins(3, 0xfe09, 0);
    ins(7, 0x45, 0);
    frame.code[7].targets = {2, 14};
    ins(12, 0x38, 0);
    frame.code[12].target = 6;
    ins(15, 0x06, 0);
    ins(18, 0xfe0e, 0);
    ins(20, 0xfe0c, 0);
    ins(21, 0x0f, 1);
    ins(22, 0x12, 1);
    CHECK(slots.may_read(frame, 11, 4, 0));
    CHECK(!slots.may_read(frame, 13, 4, 0));
    CHECK(slots.may_read(frame, 15, 4, 2));
    CHECK(!slots.may_read(frame, 16, 4, 2));
    CHECK(slots.may_read(frame, 19, 4, 2));
    CHECK(!slots.may_read(frame, 21, 4, 2));
    CHECK(slots.may_read(frame, 21, 4, 1));
    CHECK(!slots.may_read(frame, 22, 4, 1));
    CHECK(slots.may_read(frame, 22, 4, 3));
    CHECK(!slots.may_read(frame, 23, 4, 3));
    CHECK(slots.may_read(frame, UINT32_MAX, 4, 3));
    CHECK(slots.may_read(frame, 23, 5, 3));

    Function guarded;
    guarded.locals = {{Kind::Span}};
    guarded.code.resize(24);
    guarded.handlers.push_back({0, 8, 13, 17, 0, 9});
    guarded.code[1].op = 0xfe0d;
    guarded.code[3].op = 0x13;
    guarded.code[19].op = 0x2b;
    guarded.code[19].target = 15;
    CHECK(slots.may_read(guarded, 2, 1, 0));
    CHECK(slots.may_read(guarded, 10, 1, 0));
    CHECK(slots.may_read(guarded, 18, 1, 0));
    CHECK(!slots.may_read(guarded, 20, 1, 0));

    Function before;
    before.locals = {{Kind::Span}, {Kind::Span}, {Kind::Span}};
    before.code.resize(25);
    before.handlers.push_back({5, 12, 14, 20, 0, 12});
    before.code[1].op = 0x06;
    before.code[11].op = 0xdd;
    before.code[11].target = 21;
    before.code[13].op = 0xfe11;
    before.code[14].op = 0x07;
    before.code[14].operand = 1;
    before.code[19].op = 0xdc;
    before.code[21].op = 0x08;
    before.code[21].operand = 2;
    CHECK(slots.may_read(before, 1, 3, 0));
    CHECK(!slots.may_read(before, 2, 3, 0));
    CHECK(!slots.may_read(before, 10, 3, 0));
    CHECK(slots.may_read(before, 3, 3, 1));   // handler read
    CHECK(slots.may_read(before, 12, 3, 2));  // resume after filter
    CHECK(slots.may_read(before, 16, 3, 2));  // continuation of leave
    CHECK(!slots.may_read(before, 20, 3, 1));
    CHECK(!slots.may_read(before, 22, 3, 2));

    Function cleanup;
    cleanup.locals = {{Kind::Span}, {Kind::Span}, {Kind::Span}};
    cleanup.code.resize(24);
    cleanup.handlers.push_back({2, 10, 10, 18, 0});
    cleanup.code[3].op = 0x06;
    cleanup.code[9].op = 0xde;
    cleanup.code[9].target = 20;
    cleanup.code[11].op = 0x07;
    cleanup.code[11].operand = 1;
    cleanup.code[17].op = 0xdc;
    cleanup.code[20].op = 0x08;
    cleanup.code[20].operand = 2;
    CHECK(slots.may_read(cleanup, 3, 3, 0));
    CHECK(!slots.may_read(cleanup, 4, 3, 0));
    CHECK(slots.may_read(cleanup, 4, 3, 1));
    CHECK(!slots.may_read(cleanup, 12, 3, 1));
    CHECK(slots.may_read(cleanup, 12, 3, 2));
    CHECK(!slots.may_read(cleanup, 21, 3, 2));

    Function bypass;
    bypass.signature.parameters = {{Kind::ByRef}};
    bypass.code.resize(12);
    bypass.code[1].op = 0x02;
    bypass.code[4].op = 0x2c;
    bypass.code[4].target = 9;
    bypass.code[6].op = 0xfe0b;
    bypass.code[9].op = 0x0e;
    CHECK(slots.may_read(bypass, 2, 1, 0));  // branch may skip the store
    CHECK(!slots.may_read(bypass, 5, 1, 0));
    CHECK(slots.may_read(bypass, 8, 1, 0));
    CHECK(!slots.may_read(bypass, 10, 1, 0));
    Function fork;
    fork.locals.resize(130, {Kind::Span});
    fork.code.resize(10);
    fork.code[1].op = 0x2d;
    fork.code[1].target = 6;
    fork.code[4].op = 0x2a;
    fork.code[7].op = 0x12;
    fork.code[7].operand = 129;
    fork.code[8].op = 0x06;
    CHECK(slots.may_read(fork, 1, 130, 129));
    CHECK(!slots.may_read(fork, 2, 130, 129));
    CHECK(slots.may_read(fork, 6, 130, 0));
    CHECK(slots.may_read(fork, 6, 130, 129));
    CHECK(!slots.may_read(fork, 8, 130, 129));
    CHECK(!slots.may_read(fork, 2, 130, 0));
    std::puts("PASS projected list slot reads, stores, branches, switch and protected regions");
}

void check_slots() {
    using namespace novaclr::vm::typed;
    IntLists lists;
    const auto id = static_cast<uint32_t>(lists.materialize({2, 17, 3}, true).bits);
    ListSpanSlots slots;
    const auto first = slots.add(lists.array_span(id, 0, 3, false));
    const auto tail = slots.add(lists.array_span(id, 1, 2, true));
    slots.view(first).set(1, 42);
    CHECK(slots.view(tail).get(0) == 42);
    slots.retain(tail);
    slots.sweep();
    const auto replacement = slots.add(lists.array_span(id, 0, 1, true));
    CHECK(replacement.slot == first.slot && replacement.ticket != first.ticket);
    try {
        slots.view(first).get(0);
        CHECK(false);
    } catch (const StorageError& error) {
        CHECK(error.status == 3);
    }
    try {
        slots.view(tail).set(0, 99);
        CHECK(false);
    } catch (const StorageError& error) {
        CHECK(error.status == 3 && slots.view(tail).get(0) == 42);
    }
    slots.retain(replacement);
    slots.sweep();
    CHECK(slots.view(replacement).get(0) == 2);
    slots.sweep();
    CHECK(slots.empty());
    for (unsigned i = 0; i < UINT16_MAX; ++i) slots.add({});
    try {
        slots.add({});
        CHECK(false);
    } catch (const StorageError& error) {
        CHECK(error.status == 7);
    }
    slots.sweep();
    CHECK(slots.empty());
    const auto reused = slots.add(lists.array_span(id, 2, 1, false));
    CHECK(reused.ticket > UINT16_MAX && slots.view(reused).get(0) == 3);
    std::puts("PASS list span slot reuse, expiry, readonly aliases and 65535-slot limit");
}

uint64_t load(uint64_t context, const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    uint64_t assembly = 0;
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(!novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) && assembly);
    return assembly;
}
}  // namespace

int main(int argc, char** argv) {
    using namespace novaclr;
    CHECK(argc == 6);
    check_slots();
    check_borrow_lifetime();
    uint64_t context = 0, alias = 0, empty = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    const auto caller = load(context, argv[1]);
    CHECK(!novaclr_resolve(context, caller, "PublicListSpan", "Alias", "i32(i32)", &alias));
    CHECK(!novaclr_resolve(context, caller, "PublicListSpan", "Null", "i32(i32)", &empty));
    for (int i = 2; i < 5; ++i) load(context, argv[i]);
    const auto run = [&](uint64_t method, uint64_t budget, uint32_t depth) {
        interp::Options options;
        options.budget = budget;
        options.max_depth = depth;
        const int32_t input = 17;
        constexpr int32_t sentinel = 0x13579bdf;
        int32_t value = sentinel;
        const auto status = host::invoke(context, method, &input, 1, &value, options);
        CHECK(value == (status ? sentinel : method == alias ? 2020 : input));
        return status;
    };
    CHECK(run(alias, 1000, 16) == 5);
    load(context, argv[5]);
    CHECK(run(empty, 1000, 1) == 7);
    CHECK(diagnostic().find("AsSpan call depth") != std::string::npos);
    CHECK(run(empty, 1000, 2) == 0);
    std::set<std::string> failures;
    uint64_t steps = 1;
    for (; steps <= 1000; ++steps) {
        const auto status = run(alias, steps, 16);
        if (!status) break;
        CHECK(status == 7);
        const auto message = diagnostic();
        if (message.find("AsSpan instruction limit") == std::string::npos) continue;
        CHECK(message.find("System.Private.CoreLib.dll") != std::string::npos);
        CHECK(message.find("PublicListSpan.Alias") != std::string::npos);
        failures.insert(message);
    }
    CHECK(steps <= 1000 && failures.size() == 22);
    CHECK(run(alias, steps - 1, 16) == 7);
    CHECK(run(alias, steps, 16) == 0);
    load(context, argv[5]);
    CHECK(run(alias, steps, 16) == 5);
    CHECK(!novaclr_destroy(context));
    std::printf("PASS AsSpan depth 2, 22 instruction limits, caller steps %llu, late and duplicate facade\n",
                static_cast<unsigned long long>(steps));
}
