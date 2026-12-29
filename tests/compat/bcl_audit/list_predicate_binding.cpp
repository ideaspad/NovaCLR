// Internal validation of the closed plans on the physical snapshots exported
// by ListPredicate.cs. Only the user predicate is provided here.
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/list_value.h"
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
    unsigned op = 0, mode = 0, count = 0, after_count = 0;
    int32_t error = 0, calls = 0, hash = 0;
    int32_t version = 0, needle = 0, start = 0, length = 0, value = 0, after_version = 0;
    Buffer before;
    Buffer after;
    bool read(std::istream& stream) {
        if (!(stream >> op)) {
            check(stream.eof(), "invalid matrix");
            return false;
        }
        check(op < 14 && (stream >> mode >> count >> version >> needle >> start >> length) && count <= 2048, "bad row");
        before.resize(count + 3);
        after.resize(count + 3);
        for (auto& entry : before) check(bool(stream >> entry), "bad input element");
        check(bool(stream >> value >> error >> calls >> hash >> after_count >> after_version), "bad expected state");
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
    struct Interrupted {};
    int32_t calls = 0;
    uint32_t hash = 0, active = 0;
    uint64_t remaining = 0;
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
        if (!plan.predicate())
            return plan.execute_search(lists, arrays, receiver, sample.needle, sample.start, sample.length, options, trace);
        remaining = options.budget;
        LinkedListItem::Predicate cursor{remaining, {}, {}, {}};
        cursor.activation = [&](const Function* fn) {
            if (fn) {
                check(fn->method && fn->origin == &plan.image() && !fn->code.empty(), "missing predicate activation");
                ++active;
            } else {
                check(active != 0, "missing activation");
                --active;
            }
        };
        cursor.invoke = [&](const Function& fn, const Instruction& site, int32_t v) {
            check(active && fn.method && site.op == 0x6f && site.operand == 0x0a00202d, "wrong predicate site");
            ++calls;
            hash = hash * 31 + static_cast<uint32_t>(v);
            if (sample.mode == 3 && calls == 3) throw Interrupted{};
            return sample.mode == 0 || ((sample.mode == 2 || sample.mode == 3) && !(v & 1)) ||
                   (sample.mode == 4 && v == INT32_MIN) ? 1 : 0;
        };
        return plan.execute_predicate(lists, receiver, sample.start, sample.length, cursor, options, trace);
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
    size_t rows = 0, elements = 0, arrays = 0, stopped = 0, checks = 0, quotas = 0, depths = 0;
    std::set<unsigned> covered;
    void compare(const LinkedListItem& plan, const Plan& storage, const Sample& row) {
        Trial trial(storage, row);
        Seen seen;
        LinkedListItem::Trace trace;
        interp::Result answer{};
        bool interrupted = false;
        const auto opts = seen.options();
        try {
            answer = trial.execute(plan, opts, &trace);
        } catch (Trial::Interrupted&) {
            interrupted = true;
            ++stopped;
        }
        check(interrupted == (row.error != 0) && !trial.active, "wrong unwind");
        check(!answer.status && answer.value == row.value, "wrong result");
        check(trial.hash == static_cast<uint32_t>(row.hash) && trial.calls == row.calls, "wrong predicate order");
        check(seen.valid && seen.calls + 1 == seen.entries && seen.polls >= seen.calls, "wrong call observations");
        if (plan.predicate() && !interrupted)
            check(trial.remaining + answer.steps == opts.budget, "predicate fuel mismatch");
        trial.compare();
        ++rows;
        elements += row.after.size();
        checks += static_cast<size_t>(trial.calls);
        size_t services = 0;
        std::vector<const Method*> stack{&plan.target()};
        for (size_t i = 0; i < trace.used; ++i) {
            const auto& edge = trace.at(i);
            const auto& method = *edge.callee;
            const std::string_view action(edge.event);
            if (action == "return" || action == "unwind") {
                check(stack.size() > 1 && stack.back() == &method, "wrong return target");
                stack.pop_back();
            }
            check(stack.back() == edge.caller && edge.site->il < edge.caller->il_size, "bad trace site");
            if (action == "enter") stack.push_back(&method);
            if (action == "service" && method.name == "Invoke") {
                check(method.token == 0x06000bdd && !method.il_size, "unexpected delegate service");
                ++services;
            }
        }
        check(stack.size() == 1 && services == static_cast<size_t>(trial.calls), "incomplete trace");
        if (row.count != 8 || row.mode != 1 || !covered.insert(row.op).second) return;
        for (uint64_t fuel = 0; fuel < answer.steps; ++fuel) {
            Trial retry(storage, row);
            interp::Options limit;
            limit.budget = fuel;
            const auto error = retry.execute(plan, limit);
            check(error.status == 7 && error.steps == fuel && error.image == &plan.image() && !retry.active &&
                  error.method && error.il_offset < error.method->il_size && !retry.remaining, "quota failure");
            retry.compare();
            ++quotas;
        }
        for (uint32_t d = 0; d <= seen.depth + 1; ++d) {
            Trial retry(storage, row);
            interp::Options limit;
            limit.max_depth = d;
            const auto error = retry.execute(plan, limit);
            const auto need = seen.depth + (plan.predicate() ? 1u : 0u);
            check(!retry.active && (d < need ? error.status == 7 : !error.status && error.value == row.value),
                  "depth failure");
            retry.compare();
            ++depths;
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

void negatives(const Module& core, const LinkedTarget& binding) {
    const Type predicate{Kind::Delegate, 0x1b000001u};
    reject([&] { LinkedListItem plan(core, binding, Type{Kind::Delegate}); }, "missing predicate TypeSpec");
    reject([&] { LinkedListItem plan(core, binding, Type{Kind::Delegate, 0x02000001}); }, "open delegate TypeDef");
    auto bad = binding;
    bad.arguments = {{9}, {}};
    reject([&] { LinkedListItem plan(core, bad, predicate); }, "same-width UInt32");
    bad = binding;
    bad.inherited = true;
    reject([&] { LinkedListItem plan(core, bad, predicate); }, "inherited declaration");
    bad = binding;
    auto copied = *binding.method;
    bad.method = &copied;
    reject([&] { LinkedListItem plan(core, bad, predicate); }, "copied MethodDef");
    const auto change = [&](uint32_t token, size_t il, uint8_t from, uint8_t to) {
        auto bytes = core.image.bytes;
        const auto& body = core.image.methods.at((token & 0xffffffu) - 1);
        const auto offset = body.il_offset + il;
        check(bytes.at(offset) == from && to != from, "test requires the locked 10.0.14 CoreLib IL");
        bytes[offset] = to;
        const auto parsed = metadata::parse_image(bytes.data(), bytes.size());
        const Module module(parsed);
        const auto& method = parsed.methods.at((binding.method->token & 0xffffffu) - 1);
        const LinkedListItem plan(module, {&parsed, &method, binding.arguments}, predicate);
    };
    reject([&] { change(0x0600a480, 0x28, 0x6f, 0x28); }, "nonvirtual predicate invocation");
    reject([&] { change(0x0600a480, 0x29, 0x2d, 0x59); }, "wrong predicate owner");
    reject([&] { change(0x0600a480, 0x24, 4, 0x2b); }, "wrong predicate element type");
    reject([&] { change(0x0600a480, 0xc7, 0x4b, 0x49); }, "write to backing array field");
    reject([&] { change(0x0600a480, 0x94, 0xb4, 0xb5); }, "wrong layout query");
    reject([&] { change(0x0600a480, 0x71, 0x25, 0x26); }, "unbalanced evaluation stack");
    reject([&] { change(0x0600a480, 0x03, 0x1f, 0x02); }, "invalid exception selector");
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
    const std::array<uint32_t, 17> tokens{
        0x0600a480, 0x0600a467, 0x0600a468, 0x0600a469, 0x0600a46b, 0x0600a46c, 0x0600a46d,
        0x0600a464, 0x0600a48b, 0x0600a465, 0x0600a46a, 0x0600a47b, 0x0600a47c, 0x0600a47d,
        0x060002d3, 0x060002d4, 0x060002d5};
    std::array<std::unique_ptr<LinkedListItem>, 17> plans;
    for (size_t i = 0; i < plans.size(); ++i) {
        const auto& method = image.methods.at((tokens[i] & 0xffffffu) - 1);
        const auto args = i < 14 ? LinkedArguments{{8}, {}} : LinkedArguments{{}, {8}};
        const LinkedTarget target{&image, &method, args};
        plans[i] = i < 11 ? std::make_unique<LinkedListItem>(core, target, Type{Kind::Delegate, 0x1b000001u})
                          : std::make_unique<LinkedListItem>(core, target);
        check(plans[i]->search() && plans[i]->array_search() == (i >= 14) &&
              plans[i]->predicate() == (i < 11) && plans[i]->bytes() > method.il_size, "wrong plan");
    }
    Sample row;
    Totals totals;
    while (row.read(matrix)) {
        totals.compare(*plans[row.op], storage, row);
        if (row.op >= 11) totals.compare_array(*plans[row.op + 3], storage, row);
    }
    check(totals.rows == 2030 && totals.arrays == 435 && totals.covered.size() == 14 &&
          totals.stopped && totals.checks, "incomplete probes");
    std::cout << "PASS snapshots=" << totals.rows << " physical_elements=" << totals.elements
              << " arrays=" << totals.arrays << " callbacks=" << totals.checks << " throws=" << totals.stopped
              << " quotas=" << totals.quotas << " depth_checks=" << totals.depths << '\n';
    IntLists lists;
    Storage arrays(storage);
    const auto receiver = static_cast<uint32_t>(lists.materialize({7, 8, 9}, true).bits);
    uint64_t fuel = 1000;
    LinkedListItem::Predicate cursor{fuel, {}, {}, {}, true};
    check(plans[0]->execute_search(lists, arrays, receiver, 8, 0, 0).status == 3 &&
          plans[0]->execute_predicate(lists, 0, 0, 0, cursor).status == 3 &&
          plans[11]->execute_predicate(lists, receiver, 0, 0, cursor).status == 3,
          "wrong predicate mode or receiver accepted");
    auto null = plans[0]->execute_predicate(lists, receiver, 0, 0, cursor);
    const auto* fault = plans[0]->failure(null.method);
    check(null.status == 6 && fault && fault->null_parameter() == u"match" && fuel + null.steps == 1000,
          "bad null match");
    check(lists.items(receiver) == Buffer{7, 8, 9} && !lists.version(receiver), "changed receiver");
    const LinkedListItem* negative = nullptr;
    const LinkedListItem* high = nullptr;
    const LinkedListItem* count = nullptr;
    auto a = plans[13]->execute_search(lists, arrays, receiver, 8, 1, -1, {}, nullptr, &negative);
    auto b = plans[13]->execute_search(lists, arrays, receiver, 8, 3, 0, {}, nullptr, &high);
    auto c = plans[13]->execute_search(lists, arrays, receiver, 8, 1, 3, {}, nullptr, &count);
    check(a.status == 6 && b.status == 6 && c.status == 6 && a.method == b.method && b.method == c.method &&
          !plans[13]->failure(a.method) && negative && high && count && negative->parameter() == u"count" &&
          high->parameter() == u"index" && count->parameter() == u"count" && high->message() == count->message() &&
          negative->message() != count->message(), "ambiguous LastIndexOf failure");
    negatives(core, {&image, &plans[0]->target(), {{8}, {}}});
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
