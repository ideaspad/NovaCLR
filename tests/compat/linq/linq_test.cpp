#include "vm/linq/query.h"

#include <cstring>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
using novaclr::gc::Heap;
using novaclr::vm::collections::CollectionError;
using novaclr::vm::collections::IntList;
using novaclr::vm::linq::IntEnumerator;
using novaclr::vm::linq::IntQuery;
using novaclr::vm::linq::QueryError;

void check(bool ok) {
    if (!ok) {
        throw std::logic_error("LINQ test invariant failed");
    }
}

struct Trace {
    std::string fault;
    int ordinal = 0;
    int hits = 0;
    std::vector<std::string> events;

    void emit(const std::string& name, std::optional<int32_t> value = {}) {
        events.push_back(value ? name + ":" + std::to_string(*value) : name);
        if ((fault == "both" || fault == "dispose") && name == "dispose") {
            throw QueryError{"System.ApplicationException", ""};
        }
        if ((fault == name || (fault == "both" && name == "yield")) && ++hits == ordinal) {
            throw QueryError{"System.FormatException", ""};
        }
    }
};

class Tracked final : public IntEnumerator {
public:
    Tracked(const IntList& list, Trace& log, const std::string& prefix)
        : list_(list), cursor_(list.enumerate()), log_(log), prefix_(prefix) {}
    bool move_next() override {
        log_.emit(prefix_ + "next");
        return list_.move_next(cursor_);
    }
    int32_t current() const override {
        log_.emit(prefix_ + "read", cursor_.value());
        return cursor_.value();
    }
    void dispose() override { log_.emit(prefix_ + "dispose"); }

private:
    const IntList& list_;
    novaclr::vm::collections::Cursor cursor_;
    Trace& log_;
    std::string prefix_;
};

IntQuery source(const std::string& kind, const std::shared_ptr<IntList>& list, Trace& log,
                const std::string& prefix = {}) {
    if (kind == "array" || kind == "indexed") {
        return IntQuery::from_indexed(list->count(), [list, &log, prefix, tracked = kind == "indexed"](int32_t i) {
            if (tracked) {
                log.emit(prefix + "index", i);
            }
            return list->at(i);
        });
    }
    if (kind == "list") {
        return IntQuery::from_list(list);
    }
    if (kind == "null") {
        return IntQuery::from_list(nullptr);
    }
    check(kind == "tracked");
    return IntQuery([list, &log, prefix] {
        log.emit(prefix + "open");
        return std::make_unique<Tracked>(*list, log, prefix);
    });
}

IntQuery append(const IntQuery& query, const std::string& op, int32_t& bias, Trace& log) {
    if (op == "_") {
        return query;
    }
    if (op == "W" || op == "P") {
        return query.where([op, &log, &bias](int32_t x) {
            log.emit("where", x);
            return op == "W" ? (x + bias) % 2 == 0 : x > bias;
        });
    }
    if (op == "S" || op == "A") {
        return query.select([op, &log, &bias](int32_t x) {
            log.emit("select", x);
            return op == "S" ? x * 2 + bias : x - bias;
        });
    }
    if (op == "NW") {
        return query.where({});
    }
    if (op == "NS") {
        return query.select({});
    }
    if (op.size() >= 2 && op.front() == 'K') {
        return query.skip(std::stoi(op.substr(1)));
    }
    check(op.size() >= 2 && op.front() == 'T');
    return query.take(std::stoi(op.substr(1)));
}

int32_t evaluate(const IntQuery& query, const std::string& op, int32_t bias,
                 int32_t argument, Trace& log) {
    const IntQuery::Predicate match = [&](int32_t x) {
        log.emit("test", x);
        return x > bias;
    };
    if (op == "First") return query.first();
    if (op == "FirstP") return query.first(match);
    if (op == "FirstOrDefault") return query.first_or_default();
    if (op == "FirstOr") return query.first_or_default(argument);
    if (op == "FirstOrP") return query.first_or_default(match, -777);
    if (op == "Last") return query.last();
    if (op == "LastOrDefault") return query.last_or_default();
    if (op == "LastOr") return query.last_or_default(argument);
    if (op == "Single") return query.single();
    if (op == "SingleP") return query.single(match);
    if (op == "SingleOr") return query.single_or_default(argument);
    if (op == "SingleOrDefault") return query.single_or_default();
    if (op == "SingleOrP") return query.single_or_default(match, -777);
    if (op == "Any") return query.any();
    if (op == "AnyP") return query.any(match);
    if (op == "All") return query.all(match);
    if (op == "Count") return query.count();
    if (op == "CountP") return query.count(match);
    if (op == "Sum") return query.sum();
    if (op == "Contains") return query.contains(argument);
    if (op == "ElementAt") return query.element_at(argument);
    if (op == "ElementAtOrDefault") return query.element_at_or_default(argument);
    if (op == "Min") return query.min();
    if (op == "Max") return query.max();
    if (op == "NullAll") return query.all({});
    if (op == "NullCount") return query.count({});
    throw std::logic_error("unknown query terminal");
}

std::shared_ptr<IntList> make_list(Heap& heap, const std::string& values) {
    auto items = std::make_shared<IntList>(heap);
    if (values != "_") {
        std::istringstream data(values);
        for (std::string item; std::getline(data, item, ',');) {
            items->add(std::stoi(item));
        }
    }
    return items;
}

void execute(Heap& heap, const std::string& line) {
    std::istringstream input(line);
    std::string kind, operations, values;
    int stop, repeats;
    int32_t bias;
    Trace log;
    check(static_cast<bool>(input >> kind >> log.fault >> log.ordinal >> stop >> repeats
                                  >> bias >> operations >> values));
    std::string terminal;
    if (!(input >> terminal)) {
        terminal = "foreach";
    }
    int32_t argument = -777;
    if (!input.eof()) {
        check(static_cast<bool>(input >> argument));
    }
    auto items = make_list(heap, values);
    std::optional<IntQuery> other;
    if (!input.eof()) {
        std::string right_values, right_kind;
        check(static_cast<bool>(input >> right_values >> right_kind));
        other = source(right_kind, make_list(heap, right_values), log, "right.");
    }
    try {
        log.emit("build");
        auto query = source(kind, items, log);
        std::istringstream stages(operations);
        for (std::string op; std::getline(stages, op, ',');) {
            if (op == "D") {
                query = query.distinct(heap);
            } else if (op == "U") {
                query = query.union_with(other.value(), heap);
            } else if (op == "I") {
                query = query.intersect(other.value(), heap);
            } else if (op == "E") {
                query = query.except(other.value(), heap);
            } else {
                query = append(query, op, bias, log);
            }
        }
        log.emit("built");
        for (int pass = 0; pass < repeats; ++pass) {
            ++bias;
            if (log.fault == "append") {
                items->add(bias + 37);
            }
            log.emit("start", pass);
            if (terminal == "LongCount") {
                log.events.push_back("result:" + std::to_string(query.long_count()));
                continue;
            }
            if (terminal == "Average") {
                const double result = query.average();
                int64_t bits;
                static_assert(sizeof(result) == sizeof(bits));
                std::memcpy(&bits, &result, sizeof(bits));
                log.events.push_back("result:" + std::to_string(bits));
                continue;
            }
            if (terminal == "TryCount") {
                int32_t count = -37;
                const bool known = query.try_get_non_enumerated_count(count);
                log.events.push_back(std::string(known ? "result:1:" : "result:0:") + std::to_string(count));
                continue;
            }
            if (terminal == "ToArray") {
                auto result = query.to_array();
                std::string text = "result:[";
                for (std::size_t i = 0; i < result.size(); ++i) {
                    if (i != 0) {
                        text += ',';
                    }
                    text += std::to_string(result[i]);
                }
                log.events.push_back(text + "]");
                if (!result.empty()) {
                    result[0] = ~result[0];
                }
                continue;
            }
            if (terminal == "SequenceEqual") {
                log.emit("result", query.sequence_equal(other.value()) ? 1 : 0);
                continue;
            }
            if (terminal != "foreach") {
                log.emit("result", evaluate(query, terminal, bias, argument, log));
                continue;
            }
            int seen = 0;
            query.for_each([&](int32_t value) {
                log.emit("yield", value);
                if (log.fault == "mutate" && seen == 0) {
                    items->add(75);
                }
                return ++seen != stop;
            });
            log.emit("done", seen);
        }
    } catch (const QueryError& ex) {
        log.events.push_back(std::string("error:") + ex.type + "/" + ex.parameter);
    } catch (const CollectionError& ex) {
        log.events.push_back(std::string("error:") + ex.type + "/" + ex.parameter);
    }
    for (std::size_t i = 0; i < log.events.size(); ++i) {
        std::cout << (i ? "\t" : "") << log.events[i];
    }
    std::cout << '\n';
}

void lifetime(Heap& heap) {
    auto list = std::make_shared<IntList>(heap);
    list->add(11);
    list->add(23);
    auto query = IntQuery::from_list(list).select([n = 0](int32_t x) mutable { return x + n++; });
    auto left = query.take(1).enumerate();
    auto right = query.enumerate();
    list.reset();
    check(heap.collect() && heap.live_count() == 1);
    check(left->move_next() && left->current() == 11);
    check(right->move_next() && right->current() == 12);
    check(!left->move_next() && !left->move_next());
    check(right->move_next() && right->current() == 25);
    right->dispose();
    right->dispose();
    check(!right->move_next());
    int disposed = 0;
    struct Probe final : IntEnumerator {
        explicit Probe(int& counter) : calls(counter) {}
        bool move_next() override { return true; }
        int32_t current() const override { return 7; }
        void dispose() override { ++calls; }
        int& calls;
    };
    auto infinite = IntQuery([&] { return std::make_unique<Probe>(disposed); });
    {
        auto abandoned = infinite.take(3).enumerate();
        check(abandoned->move_next());
    }
    check(disposed == 1);
    int calls = 0;
    infinite.take(2).for_each([&](int32_t) { return ++calls < 3; });
    check(disposed == 2 && calls == 2);
}

void indexed_contract() {
    try {
        IntQuery::from_indexed(-1, {});
        check(false);
    } catch (const QueryError& error) {
        check(std::string(error.type) == "System.ArgumentOutOfRangeException" &&
              std::string(error.parameter) == "length");
    }
    try {
        IntQuery::from_indexed(0, {});
        check(false);
    } catch (const QueryError& error) {
        check(std::string(error.type) == "System.ArgumentNullException" &&
              std::string(error.parameter) == "read");
    }
    int reads = 0;
    auto huge = IntQuery::from_indexed(INT32_MAX, [&](int32_t i) {
        ++reads;
        return i;
    });
    check(huge.count() == INT32_MAX && huge.any() && reads == 0);
    check(huge.last() == INT32_MAX - 1 && reads == 1);
    check(huge.element_at(INT32_MAX - 1) == INT32_MAX - 1 && reads == 2);
    check(huge.element_at_or_default(INT32_MIN) == 0 && reads == 2);
    check(huge.element_at_or_default(INT32_MAX) == 0 && reads == 2);
    check(huge.contains(0) && reads == 3);
    int32_t data[] = {5, 6};
    auto view = IntQuery::from_indexed(2, [&](int32_t i) { return data[i]; });
    auto copy = view.to_array();
    data[1] = -9;
    check(copy[1] == 6);
    copy[0] = 77;
    check(view.first() == 5);
    check(view.last() == -9 && view.sum() == -4);
}

void set_contract(Heap& heap) {
    int reads = 0;
    auto source_query = IntQuery::from_indexed(INT32_MAX, [&](int32_t i) {
        ++reads;
        return i / 2;
    });
    auto lazy = source_query.distinct(heap);
    auto a = lazy.enumerate();
    auto b = lazy.enumerate();
    check(reads == 0);
    check(a->move_next() && a->current() == 0);
    check(a->move_next() && a->current() == 1);
    check(b->move_next() && b->current() == 0 && reads == 4);
    check(heap.collect() && heap.live_count() == 2);
    b->dispose();
    check(heap.collect() && heap.live_count() == 1);
    a->dispose();
    check(heap.collect() && heap.live_count() == 0);
    check(lazy.take(2).count() == 2 && reads == 7);

    // The bounded dictionary limits unique keys, not the input length.
    auto duplicates = IntQuery::from_indexed(8420, [](int32_t i) { return i % 8419; });
    check(duplicates.distinct(heap).count() == 8419);
    try {
        auto unique = IntQuery::from_indexed(8420, [](int32_t i) { return i; });
        unique.distinct(heap).for_each([](int32_t) { return true; });
        check(false);
    } catch (const std::length_error&) {
        check(heap.collect() && heap.live_count() == 0);
    }
}
}  // namespace

int main() {
    try {
        Heap heap;
        heap.set_stress(true);
        indexed_contract();
        set_contract(heap);
        lifetime(heap);
        check(heap.collect() && heap.live_count() == 0);
        for (std::string line; std::getline(std::cin, line);) {
            execute(heap, line);
            check(heap.collect() && heap.live_count() == 0);
        }
        check(std::cin.eof());
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
    } catch (...) {
        std::cerr << "unexpected LINQ error\n";
    }
    return 1;
}
