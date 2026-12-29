#include "vm/typed/delegate_type_key.h"
#include "vm/typed/delegates.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr::vm::typed;
constexpr uint32_t type = 0x02000001;
constexpr std::array<Listener, 5> targets{{
    {0, 0x06000001}, {1, 0x06000002}, {2, 0x06000002},
    {1, 0x06000003}, {1, 0x06000002}
}};

void require(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

template<class F>
void fails(F test, int32_t status, const char* reason = nullptr) {
    try {
        test();
    } catch (const DelegateError& error) {
        require(error.status == status && (!reason || std::string(reason) == error.reason),
                "wrong error");
        return;
    }
    throw std::runtime_error("expected failure");
}

void pair_test(const std::string& left, const std::string& right,
               const std::string& add, const std::string& sub, bool equal, bool unequal,
               const std::string& all) {
    Delegates lists;
    std::array<uint32_t, targets.size()> singles{};
    for (size_t i = 0; i < targets.size(); ++i) {
        singles[i] = lists.create(type, targets[i]);
    }
    auto build = [&](const std::string& word) {
        uint32_t id = 0;
        if (word != "-") {
            for (auto c : word) {
                id = lists.combine(id, singles.at(c - 'A'));
            }
        }
        return id;
    };
    const auto a = build(left);
    const auto b = build(right);
    require(equal != unequal && lists.equal(a, b) == equal && lists.equal(b, a) == !unequal,
            "wrong list equality");
    auto check = [&](uint32_t id, const std::string& expected) {
        require(lists.type(id) == (id ? type : 0), "wrong type");
        if (expected == "-" || expected == "=" || expected == "+") {
            require(id == (expected == "-" ? 0 : expected == "=" ? a : b), "wrong identity");
            return;
        }
        if (expected.size() == 1) {
            require(id == singles.at(expected.front() - 'A'), "lost singleton identity");
        }
        require(id != 0, "unexpected empty result");
        const auto items = lists.listeners(id);
        require(items.size() == expected.size() && lists.invocation_count(id) == items.size(),
                "wrong invocation count");
        const auto snapshot = lists.invocation_list(id);
        require(lists.array_length(snapshot) == static_cast<int32_t>(items.size()),
                "wrong snapshot length");
        for (size_t i = 0; i < items.size(); ++i) {
            auto target = targets.at(expected[i] - 'A');
            const auto selected = lists.listener_at(id, static_cast<uint32_t>(i));
            require(selected.object == target.object && selected.method == target.method,
                    "wrong indexed listener");
            require(items[i].method == target.method && items[i].object == target.object,
                    "wrong subscription");
            require(lists.element(snapshot, static_cast<int32_t>(i)) == singles.at(expected[i] - 'A'),
                    "changed subscription identity");
        }
        require(lists.equal(lists.combine_array(snapshot), id), "snapshot round-trip mismatch");
    };
    const auto combined = lists.combine(a, b);
    const auto removed = lists.remove(a, b);
    check(combined, add);
    check(removed, sub);
    check(lists.remove_all(a, b), all);
    check(a, left);
    check(b, right);
}

void imported_methods() {
    Delegates lists;
    const auto local = lists.create(type, {1, 0x06000001});
    const auto east = lists.create(type, {1, 0xe2010001});
    const auto west = lists.create(type, {1, 0xe2020001});
    const auto other = lists.create(type, {2, 0xe2010001});
    const auto copy = lists.clone(east);
    require(!lists.equal(local, east) && !lists.equal(west, east) &&
            !lists.equal(other, east) && lists.equal(copy, east), "lost imported target identity");
    const auto pair = lists.combine(east, west);
    require(lists.remove(pair, copy) == west && lists.remove(pair, other) == pair &&
            lists.remove_all(pair, local) == pair, "mixed imported targets during removal");
    for (const auto key : {0xe2000000u, 0xe2000001u, 0xe2010000u, 0xe3010001u, 0xe5010001u}) {
        fails([&] { lists.create(type, {1, key}); }, 6, "invalid delegate binding token");
    }
    const auto last = lists.create(type, {0, 0xe2ffffff});
    require(lists.listener_at(last, 0).method == 0xe2ffffff &&
            lists.listener_at(pair, 1).method == 0xe2020001, "imported key truncated after rejection");
}

void nested_arrays() {
    Delegates lists;
    const auto a = lists.create(type, targets[0]);
    const auto b = lists.create(type, targets[1]);
    const auto pair = lists.combine(a, b);
    fails([&] { lists.invocation_count(0); }, 6, "System.NullReferenceException");
    fails([&] { lists.listener_at(pair, 2); }, 6, "System.IndexOutOfRangeException");
    uint32_t outer = 0;
    {
        auto frame = lists.local_arrays();
        outer = lists.invocation_list(pair);
        lists.set_element(outer, 0, b);
        const auto selected = lists.listener_at(pair, 1);
        for (int i = 0; i < 160; ++i) {
            uint32_t inner = 0;
            try {
                auto child = lists.local_arrays();
                inner = lists.new_array(4096);
                require(lists.element(inner, 4095) == 0, "reused array not zeroed");
                lists.set_element(inner, 4095, a);
                lists.create(type, targets[2]);
                if ((i & 1) != 0) {
                    lists.element(inner, 4096);
                }
            } catch (const DelegateError& error) {
                require((i & 1) != 0 && error.status == 6 &&
                        std::string(error.reason) == "System.IndexOutOfRangeException",
                        "unexpected nested failure");
            }
            fails([&] { lists.array_length(inner); }, 6);
            require(lists.element(outer, 0) == b, "nested exit changed parent snapshot");
        }
        require(selected.object == targets[1].object && selected.method == targets[1].method,
                "delegate growth changed selected listener");
        for (int i = 0; i < 70000; ++i) {
            auto child = lists.local_arrays();
            require(lists.array_length(lists.new_array(0)) == 0, "frame handle budget leaked");
        }
    }
    fails([&] { lists.array_length(outer); }, 6);
    require(lists.listener_at(pair, 0).method == targets[0].method, "escaped delegate invalidated");
}

void snapshots() {
    Delegates lists;
    const auto a = lists.create(type, targets[1]);
    const auto b = lists.create(type, targets[2]);
    const auto pair = lists.combine(a, b);
    const auto copy = lists.clone(pair);
    const auto single = lists.clone(a);
    require(a != single && lists.equal(a, single) && lists.target(single) == lists.target(a) &&
            lists.element(lists.invocation_list(single), 0) == single, "wrong singleton clone");
    require(pair != copy && lists.equal(pair, copy), "wrong multicast clone");
    const auto first = lists.invocation_list(pair);
    const auto second = lists.invocation_list(pair);
    const auto third = lists.invocation_list(copy);
    require(first != second && second != third && lists.element(third, 0) == a &&
            lists.element(third, 1) == b, "lost multicast references");
    lists.set_element(first, 0, 0);
    lists.set_element(first, 1, pair);
    require(lists.combine_array(first) == pair && lists.element(second, 0) == a &&
            lists.element(second, 1) == b, "snapshot writes escaped");
    const auto foreign = lists.create(0x02000002, targets[0]);
    lists.set_element(first, 0, foreign);
    fails([&] { lists.combine_array(first); }, 6, "System.ArgumentException");
    fails([&] { lists.set_element(first, 0, UINT32_MAX); }, 6);
    require(lists.element(first, 0) == foreign && lists.equal(pair, copy), "write on failure");
    require(lists.combine_array(0) == 0 && lists.combine_array(lists.new_array(0)) == 0 &&
            lists.combine_array(lists.new_array(3)) == 0, "empty array combination");
    fails([&] { lists.clone(0); }, 6, "System.NullReferenceException");
    fails([&] { lists.invocation_list(0); }, 6, "System.NullReferenceException");
    fails([&] { lists.array_length(0); }, 6, "System.NullReferenceException");
    fails([&] { lists.element(0, 1); }, 6, "System.NullReferenceException");
    fails([&] { lists.set_element(0, 0, a); }, 6, "System.NullReferenceException");
    fails([&] { lists.element(first, -1); }, 6, "System.IndexOutOfRangeException");
    fails([&] { lists.set_element(first, 2, a); }, 6, "System.IndexOutOfRangeException");
    fails([&] { lists.new_array(-1); }, 6, "System.OverflowException");
    fails([&] { lists.new_array(4097); }, 7);
    fails([&] { lists.array_length(UINT32_MAX); }, 6);
    Delegates full;
    const auto leaf = full.create(type, targets[0]);
    const auto both = full.combine(leaf, leaf);
    const auto array = full.new_array(4096);
    for (int32_t i = 0; i < 4096; ++i) {
        full.set_element(array, i, leaf);
    }
    const auto flat = full.combine_array(array);
    require(full.listeners(flat).size() == 4096, "lost elements");
    full.set_element(array, 4095, both);
    fails([&] { full.combine_array(array); }, 7);
    for (int i = 0; i < 63; ++i) {
        full.invocation_list(flat);
    }
    fails([&] { full.new_array(1); }, 7);
    fails([&] { full.invocation_list(leaf); }, 7);
    for (int i = 64; i < 65536; ++i) {
        full.new_array(0);
    }
    fails([&] { full.new_array(0); }, 7);
    require(full.element(array, 4095) == both, "array capacity corrupted earlier handle");
}

void repeated_removal() {
    Delegates lists;
    const auto a = lists.create(type, targets[0]);
    const auto b = lists.create(type, targets[1]);
    auto block = a;
    for (int i = 0; i < 11; ++i) {
        block = lists.combine(block, block);
    }
    const auto left = lists.combine(b, block);
    const auto source = lists.combine(left, b);
    require(lists.remove_all(left, a) == b, "single survivor lost identity");
    const auto result = lists.remove_all(source, a);
    const auto items = lists.listeners(result);
    require(result == source + 1 && items.size() == 2 && lists.target(result) == targets[1].object,
            "RemoveAll published intermediates");
    require(lists.listeners(source).size() == 2050, "RemoveAll changed its source");
    // Fill the ID space, leaving no room for a new multicast result.
    for (uint32_t id = result; id < 65536; ++id) {
        lists.create(type, targets[1]);
    }
    fails([&] { lists.remove_all(source, a); }, 7);
    require(lists.remove_all(left, a) == b && lists.remove_all(block, b) == block &&
            lists.remove_all(block, a) == 0, "RemoveAll should not need another handle");
}

void weak_identities() {
    Delegates lists;
    const auto a = lists.create(type, targets[1]);
    const auto b = lists.create(type, targets[2]);
    const auto roots = [&](uint32_t id) {
        std::vector<uint64_t> result;
        lists.append_roots(result, id);
        std::sort(result.begin(), result.end());
        return result;
    };
    lists.observe(a, 101);
    fails([&] { lists.observe(a, 102); }, 3);
    fails([&] { lists.observe(b, 101); }, 3);
    require(!lists.weak_identity(b) && !lists.observed_delegate(102), "partially registered observer");
    lists.observe(b, 102);
    const auto single = lists.clone(a);
    require(lists.equal(single, a) && !lists.weak_identity(single) && roots(single) == std::vector<uint64_t>{1},
            "singleton clone retained source identity");
    const auto pair = lists.combine(a, b);
    lists.observe(pair, 103);
    const auto middle = lists.clone(pair);
    require(!lists.weak_identity(middle), "multicast clone reused source identity");
    lists.observe(middle, 104);
    const auto copy = lists.clone(middle);
    lists.observe(copy, 105);
    require(roots(copy) == std::vector<uint64_t>{1, 2, 101, 102, 103, 105},
            "multicast copy lost the original target or retained an intermediate clone");
    require(roots(lists.remove(copy, b)) == std::vector<uint64_t>{1, 101},
            "removal did not restore the surviving singleton identity");
    lists.sweep_identities([](uint32_t id) { return id != 104; });
    require(!lists.weak_identity(middle) && !lists.observed_delegate(104) &&
            lists.observed_delegate(103) == pair && lists.observed_delegate(105) == copy,
            "sweep invalidated a surviving observer");
    lists.sweep_identities([](uint32_t) { return false; });
    require(roots(copy) == std::vector<uint64_t>{1, 2}, "swept identity remained reachable");

    // The public Target is null for both an open method and a closed null
    // argument. Only an open clone shares the original dispatch target.
    const auto open = lists.create(type, targets[0], true);
    const auto closed = lists.create(type, targets[0], false);
    const auto first = lists.clone(open);
    const auto last = lists.clone(first);
    const auto combined = lists.combine(last, b);
    lists.observe(open, 106);
    lists.observe(closed, 107);
    lists.observe(first, 108);
    lists.observe(last, 109);
    require(!lists.target(open) && !lists.target(closed) && roots(open) == std::vector<uint64_t>{106},
            "open dispatch owner duplicated the public target");
    require(roots(lists.clone(closed)).empty(), "null-bound clone kept its source");
    require(roots(last) == std::vector<uint64_t>{106, 109} && lists.invocation_at(last, 0) == last,
            "open clone owner or singleton identity mismatch");
    require(roots(combined) == std::vector<uint64_t>{2, 106, 109}, "list lost a cloned open target");
    require(roots(lists.remove(combined, b)) == roots(last), "removing a listener lost the original owner");
    lists.rebind(closed, open);
    require(roots(lists.clone(closed)) == std::vector<uint64_t>{107}, "open rebind used a temporary owner");
    lists.rebind(closed, b);
    require(roots(lists.clone(closed)) == std::vector<uint64_t>{2}, "closed rebind kept a stale owner");
    fails([&] { lists.create(type, targets[1], true); }, 6);
}

void limits() {
    Delegates lists;
    fails([&] { lists.listeners(0); }, 6, "System.NullReferenceException");
    fails([&] { lists.combine(0, 1); }, 6);
    fails([&] { lists.remove(1, 0); }, 6);
    fails([&] { lists.remove_all(1, 0); }, 6);
    fails([&] { lists.remove_all(0, 1); }, 6);
    fails([&] { lists.equal(1, 1); }, 6);
    fails([&] { lists.equal(0, 1); }, 6);
    fails([&] { lists.create(0x02000000, targets[0]); }, 6);
    // An unchecked MethodSpec or private key does not prove a delegate type.
    fails([&] { lists.create(0x2b000001, targets[0]); }, 6, "invalid delegate binding token");
    fails([&] { lists.create(embedded_delegate_tag | 1u, targets[0]); }, 6, "invalid delegate binding token");
    fails([&] { lists.create(0x06000001, targets[0]); }, 6);
    fails([&] { lists.create(type, {1, 0x06000000}); }, 6);
    fails([&] { lists.create(type, {1, 0x0a000001}); }, 6);

    const auto first = lists.create(type, targets[0]);
    uint32_t large = first;
    for (int i = 0; i < 11; ++i) {
        large = lists.combine(large, large);
    }
    const auto half = large;
    large = lists.combine(half, half);
    fails([&] { lists.combine(large, first); }, 7);
    require(lists.remove(large, large) == 0, "large removal failed");
    // The first 13 lists use 8191 slots. Add 62 * 4096 + 1.
    uint32_t duplicate = 0;
    for (int i = 0; i < 62; ++i) {
        duplicate = lists.combine(half, half);
    }
    lists.create(type, targets[0]);
    fails([&] { lists.create(type, targets[0]); }, 7);
    fails([&] { lists.remove(large, first); }, 7);
    require(lists.remove_all(large, first) == 0, "RemoveAll at slot limit");
    require(lists.equal(large, duplicate), "equal at capacity");
    auto snapshot = lists.listeners(large);
    snapshot.front() = targets[1];
    require(lists.listeners(large).front().object == 0 && lists.remove(large, 0) == large,
            "modified published invocation list");
    Delegates singles;
    for (size_t i = 0; i < 65536; ++i) {
        singles.create(type, targets[1]);
    }
    fails([&] { singles.create(type, targets[1]); }, 7);
    require(singles.listeners(1).front().object == 1, "failed create invalidated old handle");
}

}  // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "expected reference file");
    std::ifstream input(argv[1]);
    std::string left, right, add, sub, all;
    constexpr int rows = 66640;
    for (int i = 0; i < rows; ++i) {
        bool equal = false;
        bool unequal = false;
        require(bool(input >> left >> right >> add >> sub >> equal >> unequal >> all),
                "missing reference row");
        try {
            pair_test(left, right, add, sub, equal, unequal, all);
        } catch (...) {
            std::fprintf(stderr, "row %d: %s %s %s %s %d %d %s\n", i + 1, left.c_str(),
                         right.c_str(), add.c_str(), sub.c_str(), equal, unequal, all.c_str());
            throw;
        }
    }
    Delegates lists;
    const auto a = lists.create(type, targets[0]);
    const auto b = lists.create(0x01000001, targets[0]);
    require(!lists.equal(a, b), "different delegate types compared equal");
    require(bool(input >> add >> sub >> all) && !(input >> left), "wrong error inventory");
    fails([&] { lists.combine(a, b); }, 6, add.c_str());
    fails([&] { lists.remove(a, b); }, 6, sub.c_str());
    fails([&] { lists.remove_all(a, b); }, 6, all.c_str());
    snapshots();
    imported_methods();
    nested_arrays();
    repeated_removal();
    weak_identities();
    limits();
    std::printf("delegates: %d list pairs, 3 type errors, bounds passed\n", rows);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
} catch (const DelegateError& error) {
    std::fprintf(stderr, "unexpected %d %s\n", error.status, error.reason);
    return 1;
}
