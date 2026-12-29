// Internal validation of the closed plans on the physical snapshots exported
// by ListSearch.cs. No search or removal oracle lives in this client.
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_array_stores.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/array_statics.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/list_value.h"
#include "vm/typed/strings.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;
using Buffer = std::vector<int32_t>;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Sample {
    unsigned op = 0, count = 0, after_count = 0;
    int32_t version = 0, needle = 0, start = 0, length = 0, value = 0, after_version = 0;
    Buffer before;
    Buffer after;
    bool read(std::istream& stream) {
        if (!(stream >> op)) {
            check(stream.eof(), "invalid matrix");
            return false;
        }
        check(op < 5 && (stream >> count >> version >> needle >> start >> length) && count <= 2048, "bad row");
        before.resize(count + 3);
        after.resize(count + 3);
        for (auto& entry : before) check(bool(stream >> entry), "bad input element");
        check(bool(stream >> value >> after_count >> after_version), "bad expected state");
        for (auto& entry : after) check(bool(stream >> entry), "bad result element");
        return true;
    }
};

struct Seen {
    uint32_t depth = 0;
    uint64_t entries = 0, calls = 0, polls = 0;
    bool valid = true;
    interp::Options options() {
        interp::Options opts;
        opts.user = this;
        opts.on_enter = [](void* user, const Method& target, uint32_t level) noexcept {
            auto& seen = *static_cast<Seen*>(user);
            seen.valid &= level > 0 && target.il_size;
            seen.depth = std::max(seen.depth, level);
            ++seen.entries;
        };
        opts.on_call = [](void* user, const Method& caller, const ir::Instruction& ins, const Method& target) noexcept {
            auto& seen = *static_cast<Seen*>(user);
            seen.valid &= ins.op == ir::Op::Call && ins.il_offset < caller.il_size && target.il_size;
            ++seen.calls;
        };
        opts.on_safepoint = [](void* user, const Method& caller, const ir::Instruction& ins, uint32_t level) noexcept {
            auto& seen = *static_cast<Seen*>(user);
            seen.valid &= level > 0 && level <= seen.depth && ins.il_offset < caller.il_size;
            ++seen.polls;
        };
        return opts;
    }
};

struct Trial {
    IntLists lists;
    Storage arrays;
    uint32_t receiver;
    uint64_t key;
    uint32_t allocated;
    const Sample& sample;
    Trial(const Plan& plan, const Sample& row) : arrays(plan), sample(row) {
        receiver = static_cast<uint32_t>(lists.materialize(Buffer(row.before), true).bits);
        auto state = lists.add_storage(receiver);
        state.count = row.count;
        state.version = static_cast<uint32_t>(row.version);
        key = state.array_key;
        allocated = state.allocated;
    }
    interp::Result execute(const LinkedListItem& plan, const interp::Options& options,
                           LinkedListItem::Trace* trace = nullptr) {
        return plan.execute_search(lists, arrays, receiver, sample.needle, sample.start, sample.length, options, trace);
    }
    void compare() {
        const auto state = lists.add_storage(receiver);
        check(state.data == sample.after && state.count == sample.after_count &&
              state.version == static_cast<uint32_t>(sample.after_version), "state mismatch");
        check(state.capacity == sample.before.size() && state.allocated == allocated &&
              state.array_key == key, "unexpected array replacement or charge");
    }
};

struct Totals {
    size_t rows = 0, elements = 0, arrays = 0, quotas = 0, depths = 0;
    uint64_t steps = 0, checks = 0, backedges = 0;
    uint32_t max_depth = 0;
    std::set<std::string> stops;
    std::set<unsigned> quota_cases;
    std::set<unsigned> depth_cases;
    void compare(const LinkedListItem& plan, const Plan& storage, const Sample& row) {
        Trial trial(storage, row);
        Seen seen;
        LinkedListItem::Trace trace;
        const auto answer = trial.execute(plan, seen.options(), &trace);
        check(!answer.status && answer.value == row.value && answer.steps, "result mismatch");
        check(seen.valid && seen.calls + 1 == seen.entries && seen.polls >= seen.calls, "wrong call observations");
        trial.compare();
        ++rows;
        elements += row.after.size();
        steps += answer.steps;
        backedges += seen.polls - seen.calls;
        max_depth = std::max(max_depth, seen.depth);
        uint64_t comparisons = 0, policies = 0;
        std::vector<const Method*> stack{&plan.target()};
        for (size_t i = 0; i < trace.used; ++i) {
            const auto& edge = trace.at(i);
            const auto& method = *edge.callee;
            const std::string_view action(edge.event);
            if (action == "return") {
                check(stack.size() > 1 && stack.back() == &method, "wrong return target");
                stack.pop_back();
            }
            if (stack.back() != edge.caller || (edge.site->op != 0x28 &&
                !(edge.site->op == 0x6f && method.name == "get_NativeLength"))) {
                std::cerr << row.op << " " << row.count << " expecting " << stack.back()->name << " saw "
                          << edge.caller->name << " op=" << std::hex << edge.site->op << " action="
                          << action << " method=" << method.name << '\n';
                throw std::runtime_error("wrong call nesting");
            }
            if (action == "enter") {
                stack.push_back(&method);
                if (method.type == "System.Int32") ++comparisons;
                if (method.name == "NegateIfNeeded") ++policies;
            } else {
                check(action == "return" || action == "service", "unexpected fault");
            }
        }
        check(stack.size() == 1 && comparisons == policies && comparisons <= row.count, "wrong comparison calls");
        checks += comparisons;
        if (row.count == 8 && row.needle == INT32_MIN && quota_cases.insert(row.op).second) {
            for (uint64_t budget = 0; budget < answer.steps; ++budget) {
                Trial retry(storage, row);
                interp::Options limits;
                limits.budget = budget;
                const auto stopped = retry.execute(plan, limits);
                check(stopped.status == 7 && stopped.steps == budget && stopped.method &&
                      stopped.il_offset < stopped.method->il_size && stopped.image == &plan.image(), "quota failure");
                stops.insert(stopped.method->name);
                retry.compare();
                ++quotas;
            }
        }
        if (row.count == 16 && row.needle == INT32_MAX && depth_cases.insert(row.op).second) {
            for (uint32_t depth = 0; depth <= seen.depth; ++depth) {
                Trial retry(storage, row);
                auto limited = interp::Options{};
                limited.max_depth = depth;
                const auto stopped = retry.execute(plan, limited);
                if (depth == seen.depth) {
                    check(!stopped.status && stopped.value == row.value, "exact depth failed");
                    retry.compare();
                } else {
                    check(stopped.status == 7 && stopped.method && stopped.image == &plan.image(), "depth limit missed");
                }
                ++depths;
            }
        }
    }

    void compare_array(const LinkedListItem& plan, const Plan& storage, const Sample& row) {
        IntLists lists;
        Storage arrays_store(storage);
        const auto id = arrays_store.array(static_cast<int32_t>(row.count));
        for (unsigned i = 0; i < row.count; ++i) arrays_store.set_element(id, static_cast<int32_t>(i), row.before[i]);
        auto answer = plan.execute_search(lists, arrays_store, id, row.needle, row.start, row.length);
        check(!answer.status && answer.value == row.value, "array projection mismatch");
        for (unsigned i = 0; i < row.count; ++i)
            check(arrays_store.element(id, static_cast<int32_t>(i)) == row.before[i], "search changed array");
        ++arrays;
    }
};

template<class Action>
void reject(Action action, const char* label) {
    try {
        action();
    } catch (const metadata::ParseError& error) {
        check(error.status >= 3 && error.status <= 5, "wrong metadata refusal");
        std::cout << "reject " << label << " status=" << error.status << " " << error.reason << '\n';
        return;
    } catch (const ir::Error& error) {
        check(error.status >= 3 && error.status <= 5, "wrong IL refusal");
        std::cout << "reject " << label << " status=" << error.status << " " << error.reason << '\n';
        return;
    }
    throw std::runtime_error(label);
}

// Byte reversal performs two 8-byte stores before its two-element scalar
// tail. A bounded run may stop between them. No outer call may replay it.
void byte_stops(const Module& core, const Plan& storage) {
    const auto& method = core.image.methods.at(0x2d9 - 1);
    const LinkedListItem plan(core, {&core.image, &method, {{}, {5}}});
    IntLists lists;
    Storage arrays(storage);
    ArrayViews wide;
    Bytes bytes;
    Chars chars;
    StringPool strings;
    const LinkedListItem::ArrayStores stores{wide, bytes, chars, strings};
    const auto id = bytes.create(20);
    const auto reset = [&] {
        for (uint8_t i = 0; i < 20; ++i) bytes.write(id, i, i);
    };
    const auto run = [&](const interp::Options& options) {
        reset();
        return plan.execute_search(lists, arrays, id, 1, 18, 0, options, nullptr, nullptr, &stores);
    };
    Seen seen;
    const auto full = run(seen.options());
    check(!full.status && seen.valid && seen.depth > 3 && bytes.read(id, 0) == 0 && bytes.read(id, 1) == 18 &&
          bytes.read(id, 9) == 10 && bytes.read(id, 10) == 9 && bytes.read(id, 18) == 1 && bytes.read(id, 19) == 19,
          "wrong byte reverse result");
    bool word = false, tail = false, rotate = false;
    for (uint64_t limit = 0; limit < full.steps; ++limit) {
        interp::Options options;
        options.budget = limit;
        const auto stop = run(options);
        check(stop.status == 7 && stop.steps == limit && stop.method && stop.image == &core.image &&
              bytes.read(id, 0) == 0 && bytes.read(id, 19) == 19, "wrong byte reverse budget or extent");
        const auto token = stop.method->token;
        if (token == 0x06001eaa && stop.il_offset == 0x331) {
            check(bytes.read(id, 1) == 18 && bytes.read(id, 8) == 11 && bytes.read(id, 9) == 9 &&
                  bytes.read(id, 11) == 11 && bytes.read(id, 18) == 18, "wrong partial word store");
            word = true;
        }
        if (token == 0x06001ebb && stop.il_offset == 0x23) {
            check(bytes.read(id, 1) == 18 && bytes.read(id, 9) == 10 && bytes.read(id, 10) == 10 &&
                  bytes.read(id, 18) == 1, "wrong partial tail store");
            tail = true;
        }
        if (token == 0x06002d06 || token == 0x06002d09) rotate = true;
    }
    check(word && tail && rotate, "missing byte reverse stop");
    check(plan.execute_search(lists, arrays, id, 1, 18, 0).status == 3, "missing byte store accepted");
    for (uint8_t tag : {uint8_t{5}, uint8_t{6}, uint8_t{9}, uint8_t{10}, uint8_t{14}}) {
        const LinkedListItem probe(core, {&core.image, &method, {{}, {tag}}});
        const auto invalid = probe.execute_search(lists, arrays, UINT32_MAX, 0, 1, 0, {}, nullptr, nullptr, &stores);
        check(invalid.status == 3 && !invalid.steps, "invalid projected array accepted");
    }
    std::cout << "PASS byte reverse quotas=" << full.steps << " invalid projections=6\n";
}

// A stop between two stobj instructions must keep the first store. The
// version is committed by List.Reverse after its entire nested call returns.
void reverse_stops(const Module& core, const Plan& storage) {
    const auto& method = core.image.methods.at(0xa484 - 1);
    const LinkedListItem plan(core, {&core.image, &method, {{8}, {}}});
    check(plan.search() && plan.writes() && plan.signature().result == Type{}, "wrong reverse plan");
    const Buffer before{13, 21, 34, 55, 89}, after{13, 34, 21, 55, 89};
    IntLists lists;
    Storage arrays(storage);
    const auto id = static_cast<uint32_t>(lists.materialize(before, true).bits);
    const auto reset = [&] {
        auto view = lists.add_storage(id);
        view.data = before;
        view.count = 4;
        view.version = UINT32_MAX;
    };
    reset();
    Seen seen;
    const auto full = plan.execute_search(lists, arrays, id, 1, 2, 0, seen.options());
    check(!full.status && seen.valid && seen.depth > 1 && lists.items(id) == after &&
          !lists.version(id) && lists.length(id) == 4, "wrong reverse state or version wrap");
    bool half = false;
    for (uint64_t limit = 0; limit < full.steps; ++limit) {
        reset();
        interp::Options opts;
        opts.budget = limit;
        const auto stop = plan.execute_search(lists, arrays, id, 1, 2, 0, opts);
        check(stop.status == 7 && stop.steps == limit && stop.method && stop.image == &core.image &&
              lists.length(id) == 4 && lists.items(id).back() == 89, "wrong reverse budget or extent");
        if (stop.method->token == 0x06001ebb && stop.il_offset == 0x23) {
            check(lists.items(id) == Buffer{13, 34, 34, 55, 89}, "wrong partial reverse");
            half = true;
        }
        if (limit + 2 >= full.steps) check(lists.items(id) == after, "late reverse rollback");
        check(lists.version(id) == (limit + 1 == full.steps ? 0u : UINT32_MAX), "wrong version store order");
    }
    check(half, "missing partial reverse stop");
    for (uint32_t depth = 0; depth < seen.depth; ++depth) {
        reset();
        interp::Options opts;
        opts.max_depth = depth;
        const auto stop = plan.execute_search(lists, arrays, id, 1, 2, 0, opts);
        check(stop.status == 7 && lists.items(id) == before && lists.version(id) == UINT32_MAX,
              "depth limit after reverse store");
    }
    std::cout << "PASS reverse quotas=" << full.steps << " depths=" << seen.depth << '\n';
}

// Values share all low bits. Both the argument bridge and each generic
// constrained call must preserve the complete 64-bit comparison operand.
void wide_search(const Module& core, const Plan& storage) {
    IntLists lists;
    Storage arrays(storage);
    ArrayViews wide;
    Bytes bytes;
    Chars chars;
    StringPool strings;
    const LinkedListItem::ArrayStores stores{wide, bytes, chars, strings};
    const auto id = wide.create_long(11);
    constexpr uint64_t target = 0x80000000abcdef01ull;
    constexpr uint64_t other = 0x00000000abcdef01ull;
    for (uint32_t i = 0; i < 11; ++i) wide.write_long(id, i, i == 4 || i == 8 ? target : other);
    uint64_t quotas = 0;
    for (const bool backward : {false, true}) {
        const auto& method = core.image.methods.at((backward ? 0x2d3 : 0x2cd) - 1);
        const uint8_t tag = backward ? 11 : 10;
        const LinkedListItem plan(core, {&core.image, &method, {{}, {tag}}});
        const auto run = [&](uint64_t needle, const interp::Options& opts) {
            return plan.execute_search(lists, arrays, id, needle, 0, 0, opts, nullptr, nullptr, &stores);
        };
        const auto full = run(target, {});
        check(!full.status && full.value == (backward ? 8 : 4), "truncated wide search");
        bool equality = false;
        for (uint64_t limit = 0; limit < full.steps; ++limit) {
            interp::Options opts;
            opts.budget = limit;
            const auto stop = run(target, opts);
            check(stop.status == 7 && stop.steps == limit && stop.method && stop.image == &core.image,
                  "wrong wide search stop");
            if (stop.method->token == 0x0600172d && stop.il_offset == 2) equality = true;
            ++quotas;
        }
        const auto again = run(other, {});
        check(equality && !again.status && again.value == (backward ? 10 : 0), "wide search recovery failed");
        for (uint32_t i = 0; i < 11; ++i)
            check(wide.read_long(id, i) == (i == 4 || i == 8 ? target : other), "wide search changed storage");
        reject([&] { LinkedListItem bad(core, {&core.image, &method, {{}, {14}}}); }, "String as bitwise type");
    }
    std::cout << "PASS wide search quotas=" << quotas << " recoveries=2\n";
}

// A failed cold getter may not publish its singleton. The next access
// runs the complete initializer, then both virtual overloads share it.
void floating_search(const Module& core, const Plan& storage) {
    IntLists lists;
    Storage arrays(storage);
    ArrayViews wide;
    Bytes bytes;
    Chars chars;
    StringPool strings;
    constexpr uint64_t needle = 0xfff8000000001000ull;
    constexpr uint64_t payload = 0x7ff8000000001234ull;
    const auto id = wide.create_long(3);
    wide.write_long(id, 0, 0x8000000000000000ull);
    wide.write_long(id, 1, payload);
    wide.write_long(id, 2, 0x3ff0000000000000ull);
    const auto& index = core.image.methods.at(0x2cd - 1);
    const auto& last = core.image.methods.at(0x2d3 - 1);
    const LinkedListItem forward(core, {&core.image, &index, {{}, {13}}});
    const LinkedListItem backward(core, {&core.image, &last, {{}, {13}}});
    const auto run = [&](const LinkedListItem& plan, ArrayStatics& scope, uint64_t value,
                         const interp::Options& opts) {
        const LinkedListItem::ArrayStores stores{wide, bytes, chars, strings, &storage, &scope};
        return plan.execute_search(lists, arrays, id, value, 0, 0, opts, nullptr, nullptr, &stores);
    };
    ArrayStatics first, second;
    const auto cold = run(forward, first, needle, {});
    const auto warm = run(forward, first, needle, {});
    const auto other = run(backward, first, 0, {});
    check(!cold.status && !warm.status && cold.value == 1 && warm.value == 1 && cold.steps > warm.steps &&
          !other.status && other.value == 0 && other.steps < cold.steps, "wrong floating comparer sharing");
    interp::Options stop;
    stop.budget = cold.steps / 2;
    const auto interrupted = run(forward, second, needle, stop);
    check(interrupted.status == 7 && interrupted.steps == stop.budget && interrupted.method &&
          interrupted.method->token == 0x0600a2be, "missing interrupted default getter");
    const auto retry = run(forward, second, needle, {});
    check(!retry.status && retry.steps == cold.steps && retry.value == 1, "prematurely published comparer");
    bool equals = false, isnan = false;
    for (uint64_t i = 0; i < warm.steps; ++i) {
        stop.budget = i;
        const auto stopped = run(forward, second, needle, stop);
        check(stopped.status == 7 && stopped.steps == i && stopped.method && stopped.image == &core.image,
              "wrong floating search quota");
        if (stopped.method->token == 0x0600121e) equals = true;
        if (stopped.method->token == 0x0600120d) isnan = true;
    }
    check(equals && isnan && wide.read_long(id, 1) == payload, "missing NaN path or lost array bits");
    std::cout << "PASS floating cold=" << cold.steps << " warm quotas=" << warm.steps << " recovered=1\n";
}

void negatives(const Module& core, const LinkedTarget& binding) {
    auto bad = binding;
    bad.arguments = {{9}, {}};
    reject([&] { LinkedListItem plan(core, bad); }, "same-width UInt32");
    bad = binding;
    bad.inherited = true;
    reject([&] { LinkedListItem plan(core, bad); }, "inherited declaration");
    bad = binding;
    auto copied = *binding.method;
    bad.method = &copied;
    reject([&] { LinkedListItem plan(core, bad); }, "copied MethodDef");
    const auto change = [&](uint32_t token, size_t il, uint8_t from, uint8_t to, uint32_t entry = 0) {
        auto bytes = core.image.bytes;
        const auto& body = core.image.methods.at((token & 0xffffffu) - 1);
        const auto offset = body.il_offset + il;
        check(bytes.at(offset) == from && to != from, "test requires the locked 10.0.14 CoreLib IL");
        bytes[offset] = to;
        const auto parsed = metadata::parse_image(bytes.data(), bytes.size());
        const Module module(parsed);
        const auto& method = parsed.methods.at(((entry ? entry : binding.method->token) & 0xffffffu) - 1);
        const LinkedListItem plan(module, {&parsed, &method, binding.arguments});
    };
    reject([&] { change(0x0600a47e, 3, 0x52, 0x63); }, "wrong list call signature");
    reject([&] { change(0x0600a474, 2, 0x49, 0x4a); }, "wrong array field");
    reject([&] { change(0x060002cf, 0x9f, 0x5c, 0x58); }, "As<Int16> on Int32");
    reject([&] { change(0x060002cf, 0x33, 0x29, 0x1c); }, "invalid branch boundary");
    reject([&] { change(0x06001ed9, 0x2e, 0x2b, 0x32); }, "wrong equality constraint");
    reject([&] { change(0x06001ed9, 0x27, 0x2b, 0x32); }, "wrong ldobj type");
    reject([&] { change(0x06001ed9, 6, 0x0b, 0); }, "reachable vector path");
    reject([&] { change(0x0600169b, 2, 0xfe, 0x00); }, "unbalanced equality stack");
    constexpr auto reverse = 0x0600a484u;
    reject([&] { change(reverse, 0x43, 0x4b, 0x4a, reverse); }, "reverse stores size");
    reject([&] { change(0x06001eba, 0x3e, 0x5c, 0x58, reverse); }, "wrong reverse cast");
    reject([&] { change(0x06001eb8, 0x0a, 0x39, 0x3a, reverse); }, "reachable reverse vector arm");
    reject([&] { change(0x06001ebb, 0x1f, 0x2b, 0x32, reverse); }, "wrong reverse stobj type");
    reject([&] { change(0x06001ebb, 0x3d, 0x0b, 0x0a, reverse); }, "wrong reverse byref operands");
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3, "expected matrix.tsv and CoreLib");
    std::ifstream matrix(argv[1]);
    std::ifstream stream(argv[2], std::ios::binary);
    check(matrix.good() && stream.good(), "missing input");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module core(image);
    Plan storage{};
    storage.image = &image;
    const std::array<uint32_t, 8> tokens{0x0600a459, 0x0600a47e, 0x0600a474, 0x0600a476, 0x0600a477,
                                         0x060002cd, 0x060002ce, 0x060002cf};
    std::array<std::unique_ptr<LinkedListItem>, 8> plans;
    for (size_t i = 0; i < plans.size(); ++i) {
        const auto& method = image.methods.at((tokens[i] & 0xffffffu) - 1);
        const auto args = i < 5 ? LinkedArguments{{8}, {}} : LinkedArguments{{}, {8}};
        plans[i] = std::make_unique<LinkedListItem>(core, LinkedTarget{&image, &method, args});
        check(plans[i]->search() && plans[i]->array_search() == (i >= 5) && plans[i]->bytes() > method.il_size,
              "invalid search projection");
    }
    Sample row;
    Totals totals;
    while (row.read(matrix)) {
        totals.compare(*plans[row.op], storage, row);
        if (row.op >= 2) totals.compare_array(*plans[row.op + 3], storage, row);
    }
    check(totals.rows == 1610 && totals.arrays == 966 && totals.quota_cases.size() == 5 &&
          totals.depth_cases.size() == 5 && totals.backedges && totals.checks, "incomplete probes");
    for (const auto* name : {"NonPackedIndexOfValueType", "NegateIfNeeded", "IndexOfValueType",
                            "IndexOf", "Remove", "Contains", "get_PackedIndexOfIsSupported"})
        check(totals.stops.count(name) != 0, name);
    std::cout << "PASS snapshots=" << totals.rows << " physical_elements=" << totals.elements
              << " arrays=" << totals.arrays << " comparisons=" << totals.checks << " steps=" << totals.steps
              << " backedges=" << totals.backedges << " max_depth=" << totals.max_depth
              << " quotas=" << totals.quotas << " depth_checks=" << totals.depths << '\n';
    IntLists lists;
    Storage arrays(storage);
    const auto receiver = static_cast<uint32_t>(lists.materialize({7, 8, 9}, true).bits);
    check(plans[0]->execute_search(lists, arrays, 0, 8, 0, 0).status == 3 &&
          plans[0]->execute(lists, receiver, 8).status == 3 &&
          plans[1]->execute_write(lists, receiver, 8, 9).status == 3 &&
          plans[5]->execute_search(lists, arrays, UINT32_MAX, 8, 0, 0).status == 3,
          "wrong storage or mode accepted");
    check(lists.items(receiver) == Buffer{7, 8, 9} && !lists.version(receiver), "bad projection changed receiver");
    const auto null = plans[5]->execute_search(lists, arrays, 0, 8, 0, 0);
    const auto* fault = plans[5]->failure(null.method);
    check(null.status == 6 && fault && fault->null_parameter() == u"array", "bad null parameter");
    reverse_stops(core, storage);
    byte_stops(core, storage);
    wide_search(core, storage);
    floating_search(core, storage);
    negatives(core, {&image, &plans[1]->target(), {{8}, {}}});
    std::cout << "PASS invalid metadata, IL, receiver and null probes\n";
    return 0;
} catch (const StorageError& error) {
    std::cerr << error.status << " " << error.reason << '\n';
    return 1;
} catch (const metadata::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << " " << error.reason << '\n';
    return 1;
} catch (const ir::Error& error) {
    std::cerr << error.status << " at " << std::hex << error.token << " IL_" << error.il_offset
              << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
