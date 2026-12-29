#include "vm/typed/linked_list_item.h"

#include "metadata/linked_generic.h"
#include "vm/typed/list_value.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;
using Bytes = std::vector<uint8_t>;

void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

Image read(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    check(stream.good(), "missing input");
    const Bytes bytes{std::istreambuf_iterator<char>(stream), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

int32_t item(uint32_t position) {
    return static_cast<int32_t>((position * 16777619u) ^ 0x80000000u ^ 0x761ab38u);
}

struct Sample {
    int kind = 0;
    uint32_t count = 0;
    uint32_t capacity = 0;
    int32_t index = 0;
    uint32_t extra = 0;
    unsigned error = 0;
    uint32_t changed = 0;
    uint32_t final_capacity = 0;
    std::vector<int32_t> expected{};

    bool read_next(std::istream& in) {
        if (!(in >> kind)) {
            check(in.eof(), "bad oracle row");
            return false;
        }
        uint32_t size;
        check(bool(in >> count >> capacity >> index >> extra >> error >> changed >> final_capacity >> size),
              "missing oracle fields");
        check(count <= capacity && capacity < 20000 && size <= final_capacity && final_capacity < 20000 &&
              extra < 20000 && kind >= 0 && kind <= 4, "bad oracle bounds");
        expected.resize(size);
        for (auto& value : expected) check(bool(in >> value), "missing oracle value");
        return true;
    }
};

struct Fixture {
    IntLists lists;
    Storage arrays;
    uint32_t receiver;
    Kind source = Kind::Null;
    uint32_t id = 0;
    uint32_t previous = 0;
    const Sample& sample;

    explicit Fixture(const Plan& plan, const Sample& row) : arrays(plan), sample(row) {
        std::vector<int32_t> values(row.capacity);
        for (uint32_t i = 0; i < row.count; ++i) values[i] = item(i);
        receiver = static_cast<uint32_t>(lists.materialize(std::move(values), true).bits);
        auto store = lists.add_storage(receiver);
        store.count = row.count;
        store.version = UINT32_MAX;
        if (row.kind == 1) {
            source = Kind::IntList;
            id = receiver;
        } else if (row.kind == 2) {
            source = Kind::IntList;
            std::vector<int32_t> input(row.extra);
            for (uint32_t i = 0; i < row.extra; ++i) input[i] = ~item(i);
            id = static_cast<uint32_t>(lists.materialize(std::move(input), true).bits);
        } else if (row.kind == 3) {
            source = Kind::Array;
            id = arrays.array(static_cast<int32_t>(row.extra));
            for (uint32_t i = 0; i < row.extra; ++i) arrays.set_element(id, static_cast<int32_t>(i), ~item(i));
        }
        previous = lists.add_storage(receiver).allocated;
    }

    interp::Result execute(const LinkedListItem& plan, const interp::Options& options,
                           LinkedListItem::Trace* trace = nullptr) {
        if (!sample.kind)
            return plan.execute_write(lists, receiver, sample.index, ~item(sample.count), options, trace);
        return plan.execute_range(lists, receiver, sample.index, source, id, arrays, options, trace);
    }

    void compare(const LinkedListItem& plan, const interp::Result& result) {
        check(result.steps > 0 && result.status == (sample.error ? 6 : 0), "insertion result status");
        if (sample.error == 1) {
            check(result.method == plan.exception_helper() && plan.parameter() == u"index" &&
                  std::string_view(result.reason) == "System.ArgumentOutOfRangeException", "missing index error");
        } else if (sample.error == 2) {
            check(result.method == plan.null_helper() && plan.null_parameter() == u"collection" &&
                  std::string_view(result.reason) == "System.ArgumentNullException", "missing null error");
        }
        const auto storage = lists.add_storage(receiver);
        check(storage.count == sample.expected.size() && storage.capacity == sample.final_capacity &&
              storage.data.size() == storage.capacity && storage.version == UINT32_MAX + sample.changed &&
              storage.allocated == previous - sample.capacity + sample.final_capacity, "incorrect insertion storage");
        check(std::equal(sample.expected.begin(), sample.expected.end(), storage.data.begin()), "insertion element");
        for (size_t i = sample.expected.size(); i < storage.data.size(); ++i)
            check(storage.data[i] == 0, "wrote outside live range");
        for (uint32_t i = 0; i < sample.extra; ++i) {
            if (sample.kind == 2) check(lists.items(id)[i] == ~item(i) && !lists.version(id), "source list changed");
            if (sample.kind == 3)
                check(arrays.element(id, static_cast<int32_t>(i)) == ~item(i), "source array changed");
        }
    }
};

struct Observations {
    uint64_t quotas = 0;
    uint64_t depths = 0;
    uint64_t rows = 0;
    uint64_t fields = 0;
    std::set<std::string> calls;
    std::set<uint32_t> generic_reads;
    std::set<uint32_t> copy_arity;
    std::set<std::string> stops;

    void compare(const LinkedListItem& plan, const Plan& storage, const Sample& row) {
        Fixture fixture(storage, row);
        LinkedListItem::Trace trace;
        const auto answer = fixture.execute(plan, {}, &trace);
        fixture.compare(plan, answer);
        ++rows;
        fields += row.expected.size();
        for (size_t i = 0; i < trace.used; ++i) {
            const auto& event = trace.at(i);
            const auto& method = *event.callee;
            const auto name = std::string(method.type) + "::" + method.name;
            if (std::string_view(event.event) == "enter") calls.emplace(name);
            if (name == "System.Array::Copy") {
                check(std::string_view(event.event) != "service", "native Array.Copy");
                copy_arity.insert(method.parameter_count);
            }
            if (name == "System.Runtime.CompilerServices.Unsafe::ReadUnaligned")
                generic_reads.insert(event.site->operand);
        }
        if (!((row.count == 5 && row.index == 2 && row.capacity == 5) ||
              (row.count == 3 && row.capacity == 4 && row.index == -1) ||
              (row.count == 9 && row.capacity == 32 && row.extra == 2) ||
              (row.count == 80 && row.index == 0 && row.capacity == 80 && row.kind == 0))) return;
        interp::Options options;
        for (uint64_t budget = 0; budget < answer.steps; ++budget) {
            Fixture trial(storage, row);
            options.budget = budget;
            const auto result = trial.execute(plan, options);
            check(result.status == 7 && result.steps == budget && result.image == &plan.image() &&
                  result.method && result.il_offset < result.method->il_size, "quota stop lost physical location");
            stops.insert(result.method->name);
            const auto state = trial.lists.add_storage(trial.receiver);
            check(state.data.size() == state.capacity && state.count <= state.capacity &&
                  state.allocated == trial.previous - row.capacity + state.capacity, "quota storage inconsistency");
            if (state.capacity == row.capacity && row.final_capacity > row.capacity) {
                check(state.count == row.count && state.version == UINT32_MAX, "unpublished growth changed receiver");
                for (uint32_t i = 0; i < row.count; ++i) check(state.data[i] == item(i), "unpublished copy visible");
            }
            ++quotas;
            // The remaining loop count for this large case depends on the actual destination alignment.
            if (row.count == 80 && result.method->name == "OpportunisticMisalignment") break;
        }
        if (row.count == 80) return;
        options.budget = answer.steps;
        bool completed = false;
        for (uint32_t depth = 0; depth < 12; ++depth) {
            Fixture trial(storage, row);
            options.max_depth = depth;
            const auto result = trial.execute(plan, options);
            ++depths;
            if (result.status != 7) {
                trial.compare(plan, result);
                completed = true;
                break;
            }
            check(result.image == &plan.image() && result.method && result.il_offset < result.method->il_size,
                  "depth stop lost physical location");
        }
        check(completed, "missing exact budget/depth boundary");
    }
};
template<class F>
void reject(F action, const char* label) {
    try {
        action();
    } catch (const metadata::ParseError& error) {
        check(error.status >= 3 && error.status <= 5, "wrong metadata failure");
        std::cout << "reject " << label << " status=" << error.status << '\n';
        return;
    } catch (const ir::Error& error) {
        check(error.status >= 3 && error.status <= 5, "wrong IL failure");
        std::cout << "reject " << label << " status=" << error.status << '\n';
        return;
    }
    throw std::runtime_error(label);
}

// Use the actual range loop with a deterministic external enumerator
// to probe every instruction boundary without adding callback fuel.
void range_budget(const LinkedListItem& plan, const Plan& storage) {
    using Cursor = LinkedListItem::Enumeration;
    const auto run = [&](uint64_t fuel, uint32_t depth, bool expect_return) {
        IntLists lists;
        Storage arrays(storage);
        const auto target = static_cast<uint32_t>(lists.materialize({1, 2, 3}, true).bits);
        unsigned moved = 0;
        std::string calls;
        Cursor stream{fuel, {}, {}, {}};
        stream.invoke = [&](Cursor::Action op, const Instruction&) {
            if (op == Cursor::Open) {
                calls += 'O';
                return 1;
            }
            if (op == Cursor::Move) {
                calls += 'M';
                return ++moved <= 2 ? 1 : 0;
            }
            if (op == Cursor::Current) {
                calls += 'C';
                return static_cast<int32_t>(moved * 13);
            }
            calls += 'D';
            return 0;
        };
        stream.raise = [](const LinkedListItem&, const interp::Result&) { throw std::runtime_error("unexpected fault"); };
        interp::Options options;
        options.budget = fuel;
        options.max_depth = depth;
        const auto result = plan.execute_range(lists, target, 1, Kind::Object, 1, arrays, options, nullptr, &stream);
        if (stream.active) check(fuel + result.steps == options.budget, "instruction accounting");
        if (expect_return) {
            check(!result.status && calls == "OMCMCMD", "enumeration did not complete");
            const auto values = plan.append() ? std::vector<int32_t>{1, 2, 3, 13, 26} :
                                                std::vector<int32_t>{1, 13, 26, 2, 3};
            const auto& data = lists.items(target);
            check(lists.length(target) == 5 && std::equal(values.begin(), values.end(), data.begin()),
                  "wrong streamed contents");
        } else {
            check(result.status == 7 && result.image == &plan.image() && result.method &&
                  result.il_offset < result.method->il_size, "lost range budget location");
            if (depth == 32) check(result.steps == options.budget, "premature budget failure");
        }
        return result.steps;
    };
    const auto steps = run(100000, 32, true);
    for (uint64_t i = 0; i < steps; ++i) run(i, 32, false);
    run(steps, 32, true);
    for (uint32_t depth = 0; depth < 3; ++depth) run(steps, depth, false);
    std::cout << "PASS " << plan.target().name << " cursor_budget_stops=" << steps << " depth_stops=3\n";
}

void mutations(const Module& core, const LinkedTarget& binding) {
    auto bad = binding;
    bad.arguments.declaring = {9};
    reject([&] { LinkedListItem plan(core, bad); }, "same-width UInt32");
    bad = binding;
    bad.inherited = true;
    reject([&] { LinkedListItem plan(core, bad); }, "inherited target");
    bad = binding;
    auto copy = *binding.method;
    bad.method = &copy;
    reject([&] { LinkedListItem plan(core, bad); }, "copied MethodDef");
    const auto& image = core.image;
    const auto& entry = *binding.method;
    const auto changed = [&](size_t offset, uint8_t value) {
        auto bytes = image.bytes;
        check(bytes.at(offset) != value, "ineffective mutation");
        bytes[offset] = value;
        const auto parsed = metadata::parse_image(bytes.data(), bytes.size());
        const Module module(parsed);
        const auto& method = parsed.methods.at((entry.token & 0xffffffu) - 1);
        const LinkedListItem plan(module, {&parsed, &method, binding.arguments});
    };
    Function fn;
    fn.method = &entry;
    decode(core, fn);
    if (entry.has_sections) decode_handlers(core, fn);
    for (const auto& ins : fn.code) {
        const auto offset = entry.il_offset + ins.il;
        if (!fn.handlers.empty() && ins.il >= fn.code.at(fn.handlers.front().begin - 2).il) {
            if (ins.op == 0x6f)
                reject([&] { changed(offset, 0x28); }, "nonvirtual enumerator dispatch");
            if (ins.op == 0x28)
                reject([&] { changed(offset, 0x6f); }, "virtual element mutation");
            if (ins.op == 0x0c) reject([&] { changed(offset, 0x0b); }, "wrong iterator store");
            if (ins.op == 0x10) reject([&] { changed(offset + 1, 2); }, "index store to collection");
            if (ins.op == 0x58) reject([&] { changed(offset, 0x59); }, "decrementing InsertRange");
            if (ins.op == 0x2d) reject([&] { changed(offset, 0x2c); }, "reversed MoveNext");
            if (ins.op == 0x2c) reject([&] { changed(offset, 0x2d); }, "reversed Dispose guard");
            if (ins.op == 0xde) reject([&] { changed(offset, 0x2b); }, "skipped Dispose");
            if (ins.op == 0xdc) reject([&] { changed(offset, 0x2a); }, "return from finally");
            continue;
        }
        if (ins.op == 0xd6) reject([&] { changed(offset, 0x58); }, "unchecked AddRange size");
        if (ins.op == 0x2c) reject([&] { changed(offset, 0x2d); }, "reversed AddRange selection");
        if (ins.op == 0x36) reject([&] { changed(offset, 0x31); }, "signed index comparison");
        if (ins.op == 0x58) reject([&] { changed(offset, 0x59); }, "invalid insertion increment");
        if (ins.op == 0x5a) reject([&] { changed(offset, 0x58); }, "corrupt self-insertion offset");
        if (ins.op == 0x75) reject([&] { changed(offset, 0x74); }, "unchecked collection cast");
        if (ins.op == 0x39) reject([&] { changed(offset, 0x3a); }, "reversed enumerator selection");
        if (ins.op == 0x33) reject([&] { changed(offset, 0x2c); }, "missing identity or capacity comparison");
        if (ins.op == 0x28 && ins.operand >> 24 == 6 &&
            image.methods.at((ins.operand & 0xffffffu) - 1).name == "Copy")
            reject([&] { changed(offset + 1, 0x7e); }, "wrong copy overload");
    }
    if (entry.name != "InsertRange") return;
    const auto& t = core.tables;
    for (const auto& method : image.methods) {
        if (method.type == entry.type && method.name == "GrowForInsertion") {
            Function grow;
            grow.method = &method;
            decode(core, grow);
            for (const auto& ins : grow.code) {
                if (ins.op == 0xd6)
                    reject([&] { changed(method.il_offset + ins.il, 0x58); }, "unchecked insertion size");
                if (ins.op != 0x28 || ins.operand >> 24 != 6) continue;
                const auto& child = image.methods.at((ins.operand & 0xffffffu) - 1);
                if (child.parameter_count == 3)
                    reject([&] { changed(method.il_offset + ins.il + 1, 0x7f); }, "invalid prefix overload");
            }
        }
        if (method.type == "System.Collections.ObjectModel.ReadOnlyCollection`1" &&
            (method.name == "get_Count" || (method.name == "CopyTo" && method.parameter_count == 2))) {
            Function view;
            view.method = &method;
            decode(core, view);
            for (const auto& ins : view.code) {
                const auto offset = method.il_offset + ins.il;
                if (ins.op == 0x7b) reject([&] { changed(offset, 0x7c); }, "read-only field address");
                if (ins.op == 0x6f) reject([&] { changed(offset, 0x28); }, "nonvirtual read-only dispatch");
                if (ins.op == 0x04) reject([&] { changed(offset, 0x03); }, "wrong read-only copy index");
            }
        }
        if (method.type == "System.SZArrayHelper" && method.name == "CopyTo") {
            Function array;
            array.method = &method;
            decode(core, array);
            for (const auto& ins : array.code) {
                if (ins.op != 0x28 || ins.operand >> 24 != 43) continue;
                const auto spec = t.blob(t.get(43, ins.operand & 0xffffffu, 1));
                reject([&] { changed(spec.offset + spec.size - 1, 1); }, "invalid generic array projection");
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3, "expected oracle.txt and CoreLib");
    std::ifstream oracle(argv[1]);
    const auto image = read(argv[2]);
    const Module core(image);
    const auto target = [&](std::string_view name) {
        for (const auto& method : image.methods) {
            if (method.name == name && method.type == "System.Collections.Generic.List`1")
                return LinkedTarget{&image, &method, {{8}, {}}};
        }
        throw std::runtime_error("missing list insertion implementation");
    };
    const auto insert_target = target("Insert");
    const auto range_target = target("InsertRange");
    const LinkedListItem insert(core, insert_target), range(core, range_target);
    Plan storage{};
    storage.image = &image;
    Observations observations;
    Sample row;
    while (row.read_next(oracle)) observations.compare(row.kind ? range : insert, storage, row);
    check(observations.rows == 986 && observations.quotas && observations.depths, "missing insertion cases");
    check(observations.copy_arity == std::set<uint32_t>{3, 5}, "missing managed copy overload");
    check(observations.generic_reads.size() == 5, "missing byte, scalar or block access");
    for (const auto& name : {"System.SpanHelpers::Memmove", "System.Buffer::MemmoveInternal",
              "System.Runtime.CompilerServices.Unsafe::OpportunisticMisalignment", "System.SZArrayHelper::CopyTo",
              "System.Collections.Generic.List`1::CopyTo", "System.Collections.Generic.List`1::GetNewCapacity",
              "System.Collections.Generic.List`1::GrowForInsertion"})
        check(observations.calls.count(name) != 0, name);
    for (const auto& name : {"Insert", "InsertRange", "GrowForInsertion", "Copy", "Memmove", "CopyTo",
                             "OpportunisticMisalignment", "MemmoveInternal", "GetNewCapacity"})
        check(observations.stops.count(name) != 0, name);
    std::cout << "PASS rows=" << observations.rows << " elements=" << observations.fields <<
                 " quota_stops=" << observations.quotas << " depth_probes=" << observations.depths << '\n';
    IntLists lists;
    Storage arrays(storage);
    const auto id = static_cast<uint32_t>(lists.materialize({1, 2, 3}, true).bits);
    const auto packed = static_cast<uint32_t>(lists.materialize({4, 5, 6}, false).bits);
    const auto initial = lists.items(id);
    check(insert.execute_write(lists, packed, 1, 31).status == 3, "packed receiver");
    check(range.execute_range(lists, id, 1, Kind::IntList, packed, arrays).status == 3, "packed source");
    check(range.execute_range(lists, id, 1, Kind::IntEnumerable, 1, arrays).status == 5, "lazy source");
    const auto reject_source = [&](Kind kind, const LinkedListItem::Collection& projection) {
        const auto outcome = range.execute_range(lists, id, 1, kind, 1, arrays, {}, nullptr, nullptr, &projection);
        check(outcome.status == 3 && !outcome.steps, "invalid collection projection accepted");
    };
    reject_source(Kind::ReadOnlyArray, {Kind::IntList, packed});
    reject_source(Kind::ReadOnlyArray, {Kind::IntEnumerable, 1});
    reject_source(Kind::IntEnumerable, {Kind::IntList, id});
    reject_source(Kind::IntEnumerable, {Kind::IntEnumerable, 1, 3});
    reject_source(Kind::IntEnumerable, {Kind::IntEnumerable, 2, 1, [] { return std::vector<int32_t>{7}; }});
    reject_source(Kind::Object, {Kind::IntList, id});
    check(range.execute_write(lists, id, 1, 11).status == 3 &&
          insert.execute_range(lists, id, 1, Kind::IntList, id, arrays).status == 3, "wrong insertion mode");
    check(lists.items(id) == initial && !lists.version(id), "bad source escaped before rejection");
    mutations(core, insert_target);
    mutations(core, range_target);
    const auto append = target("AddRange");
    mutations(core, append);
    range_budget(range, storage);
    range_budget(LinkedListItem(core, append), storage);
    std::cout << "PASS source, metadata, identity checks\n";
    return 0;
} catch (const StorageError& e) {
    std::cerr << e.status << " " << e.reason << '\n';
    return 1;
} catch (const metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << '\n';
    return 1;
} catch (const ir::Error& e) {
    std::cerr << e.status << " at " << std::hex << e.token << " IL_" << e.il_offset << " " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
