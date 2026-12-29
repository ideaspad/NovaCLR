#include "vm/typed/linked_list_span.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/list_value.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "list span line %d: %s\n", __LINE__, #expression); \
    std::exit(2); \
} } while (false)

template<class Action>
void reject(Action action, int32_t code) {
    try {
        action();
    } catch (const StorageError& error) {
        CHECK(error.status == code);
        return;
    } catch (const metadata::ParseError& error) {
        CHECK(error.status == code);
        return;
    } catch (const ir::Error& error) {
        CHECK(error.status == code);
        return;
    }
    CHECK(false);
}

struct Probe {
    const LinkedListSpan& plan;
    const LinkedListAdd& add;
    Storage storage{Plan{}};
    IntLists lists;
    uint32_t id = static_cast<uint32_t>(lists.materialize({-3, 7, 19, 23}, true).bits);
    uint64_t fuel = 10000;

    SpanView open() { return plan.execute(lists, id, fuel); }
    uint32_t used() { return lists.add_storage(id).allocated; }

    void change(ListOp op, std::vector<Number> args) {
        Call call{};
        call.owner = {Kind::IntList};
        call.id = static_cast<uint32_t>(op);
        lists.invoke(storage, call, id, args);
    }
    void reserve(uint32_t count) { change(ListOp::SetCapacity, {{Kind::I32, count}}); }

    void observe(const char* label, const SpanView& old) {
        storage.collect({});
        const auto fresh = open();
        const auto overlap = run_span(SpanOp::OverlapOffset, old, fresh, {}, 0, 0);
        std::printf("%s %d %zu %u %d", label, lists.length(id), lists.items(id).size(),
                    old.length, overlap.value ? overlap.offset : -1);
        for (uint32_t i = 0; i < old.length; ++i) std::printf(" %d", old.get(i));
        std::printf(" |");
        for (uint32_t i = 0; i < fresh.length; ++i) std::printf(" %d", fresh.get(i));
        std::puts("");
    }

    void exercise() {
        auto view = open();
        auto tail = lists.array_span(id, 1, 2, false);
        observe("start", view);
        change(ListOp::SetItem, {{Kind::I32, 1}, {Kind::I32, 31}});
        observe("setter", tail);
        const auto version = lists.version(id);
        tail.set(1, 61);
        CHECK(lists.version(id) == version);
        observe("alias", view);
        reserve(4);
        observe("same", tail);
        reject([&] { reserve(3); }, 6);
        observe("reject", view);
        reserve(8);
        CHECK(used() == 12);
        observe("grow", view);
        tail.set(0, 37);
        change(ListOp::SetItem, {{Kind::I32, 2}, {Kind::I32, 41}});
        observe("detached", view);
        auto second = open();
        reserve(4);
        CHECK(used() == 16);
        second.set(1, 13);
        observe("restore", second);
        observe("original", tail);
        auto third = open();
        CHECK(add.execute(lists.add_storage(id), 71).status == 0 && used() == 24);
        third.set(2, 79);
        observe("add-growth", third);
        auto fourth = open();
        CHECK(add.execute(lists.add_storage(id), 83).status == 0 && used() == 24);
        observe("add-same", fourth);
        change(ListOp::Trim, {});
        CHECK(used() == 30);
        fourth.set(0, 89);
        observe("trim", fourth);
        observe("retained", view);
        const auto empty = plan.execute(lists, 0, fuel);
        std::printf("null %u\n", empty.length);
        reject([&] { empty.get(0); }, 6);
        reject([&] { tail.set(2, 12); }, 6);
        const auto copied = view.get;
        view = {};
        tail = {};
        CHECK(used() == 30 && copied(1) == 37);
        second = {};
        CHECK(used() == 22);
        fourth = {};
        CHECK(used() == 14);
        third = {};
        CHECK(used() == 10);
    }

    void limit() {
        auto old = open();
        lists.materialize(std::vector<int32_t>((1u << 20) - 11), true);
        const auto before = used();
        reserve(4);
        reject([&] { reserve(8); }, 7);
        CHECK(add.execute(lists.add_storage(id), 91).status == 7);
        CHECK(used() == before && lists.length(id) == 4 && old.storage == open().storage);
        old = {};
        CHECK(add.execute(lists.add_storage(id), 91).status == 0);
        CHECK(used() == before + 4 && lists.item(id, 4) == 91);
    }
};

void verify(const Module& core, uint32_t span_token, uint32_t add_token) {
    const auto& image = core.image;
    const auto& method = image.methods.at((span_token & 0xffffffu) - 1);
    const auto& append = image.methods.at((add_token & 0xffffffu) - 1);
    const LinkedTarget target{&image, &method, {{}, {8}}};
    const LinkedListSpan plan(core, target);
    const LinkedListAdd add(core, {&image, &append, {{8}, {}}});
    SpanView escaped;
    {
        Probe probe{plan, add};
        probe.exercise();
        CHECK(probe.used() == 6);
        const auto ro = probe.lists.array_span(probe.id, 0, 6, true);
        reject([&] { ro.set(0, 12); }, 3);
        reject([&] { probe.lists.array_span(probe.id, 0, 7, false); }, 6);
        reject([&] { probe.lists.array_span(probe.id, -1, 0, false); }, 6);
        const auto packed = static_cast<uint32_t>(probe.lists.materialize({11}).bits);
        reject([&] { plan.execute(probe.lists, packed, probe.fuel); }, 3);
        reject([&] { plan.execute(probe.lists, UINT32_MAX, probe.fuel); }, 3);
        escaped = probe.open();
        probe.reserve(8);
        CHECK(escaped.get(0) == -3);
    }
    reject([&] { escaped.get(0); }, 3);
    reject([&] { escaped.set(0, 22); }, 3);
    Probe capped{plan, add};
    capped.limit();
    Probe budget{plan, add};
    const auto before = budget.fuel;
    budget.open();
    const auto needed = before - budget.fuel;
    CHECK(needed > 0);
    for (uint64_t i = 0; i < needed; ++i) {
        auto remaining = i;
        reject([&] { plan.execute(budget.lists, budget.id, remaining); }, 7);
        CHECK(!remaining && budget.used() == 4);
    }
    auto bad = target;
    bad.arguments.method = {9};
    reject([&] { LinkedListSpan wrong(core, bad); }, 5);
    bad = target;
    bad.inherited = true;
    reject([&] { LinkedListSpan wrong(core, bad); }, 5);
    auto copy = method;
    bad = target;
    bad.method = &copy;
    reject([&] { LinkedListSpan wrong(core, bad); }, 5);

    Function fn;
    fn.method = &method;
    decode(core, fn);
    const auto branch = std::find_if(fn.code.begin(), fn.code.end(), [](const auto& ins) { return ins.op == 0x36; });
    CHECK(branch != fn.code.end());
    auto changed = image.bytes;
    changed.at(method.il_offset + branch->il) = 0x32; // blt.s is not an unsigned length guard.
    const auto parsed = metadata::parse_image(changed.data(), changed.size());
    const Module other(parsed);
    const auto& mutated = parsed.methods.at((span_token & 0xffffffu) - 1);
    reject([&] { LinkedListSpan wrong(other, {&parsed, &mutated, {{}, {8}}}); }, 5);
    std::fprintf(stderr, "PASS %llu instruction cutoffs, retained capacities and rejected shapes\n",
                 static_cast<unsigned long long>(needed));
}
}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 4);
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const novaclr::vm::typed::Module core(image);
    verify(core, std::strtoul(argv[2], nullptr, 16), std::strtoul(argv[3], nullptr, 16));
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::fprintf(stderr, "metadata %d %s\n", error.status, error.reason);
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::fprintf(stderr, "IL %d %s\n", error.status, error.reason);
    return 1;
}
