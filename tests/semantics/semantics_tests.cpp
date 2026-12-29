#include "vm/semantics/exceptions.h"
#include "vm/semantics/instances.h"
#include "vm/semantics/span.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <vector>

namespace {

using namespace novaclr::vm::semantics;
namespace gc = novaclr::gc;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); std::exit(1); \
} } while (false)

void test_closed_instances() {
    InstanceTable table;
    const Instance base{{1, 2, 1, 1, 3, 4, 5}, {11}, {12}, Sharing::Dictionary, 13};
    const Instance* first = table.intern(base);
    CHECK(first && table.intern(base) == first);
    for (unsigned field = 0; field < 8; ++field) {
        Instance other = base;
        Identity* fields[] = {
            &other.type_arguments[0], &other.method_arguments[0], &other.dictionary,
            &other.definition.declaring_type, &other.definition.method,
            &other.definition.signature, &other.definition.constraints,
            &other.definition.eh_and_roots
        };
        *fields[field] = 99;
        const Instance* distinct = table.intern(other);
        CHECK(distinct && distinct != first);
    }
    CHECK(table.size() == 9);
    Instance invalid = base;
    invalid.dictionary = 0;
    CHECK(!table.intern(invalid));
    invalid.sharing = Sharing::Dedicated;
    CHECK(table.intern(invalid));
    invalid.method_arguments[0] = 0;
    CHECK(!table.intern(invalid));
    invalid = base;
    invalid.type_arguments.clear();
    CHECK(!table.intern(invalid));
    CHECK(table.size() == 10 && table.intern(base) == first);
}

void test_span_roots() {
    gc::Heap heap;
    heap.set_stress(true);
    const auto array = heap.allocate_i32_array(2);
    ReadOnlyI32Span span{};
    gc::ByRef item{};
    std::int32_t result = 0;
    {
        gc::Frame frame(heap, 1);
        CHECK(frame.set(0, array));
        CHECK(heap.write_i32(array, 0, 7) && heap.write_i32(array, 4, 8));
        CHECK(as_span(heap, array, span) == Access::Ok && span.length == 2);
        const auto copy = span;
        CHECK(get_item(heap, copy, 0, item) == Access::Ok);
        CHECK(load_i32(heap, item, result) == Access::Ok && result == 7);
        CHECK(heap.write_i32(array, 0, -19));
        CHECK(load_i32(heap, item, result) == Access::Ok && result == -19);
        CHECK(get_item(heap, copy, 1, item) == Access::Ok);
        CHECK(item.owner == array && item.offset == 4);
        CHECK(frame.set_byref(0, item));
        CHECK(heap.allocate(16) && heap.collect() && heap.live_count() == 1);
        CHECK(load_i32(heap, item, result) == Access::Ok && result == 8);
        for (int index : {-1, 2, std::numeric_limits<int>::max()}) {
            CHECK(get_item(heap, span, index, item) == Access::IndexOutOfRange);
            CHECK(item.owner == array && item.offset == 4);
        }
        CHECK(get_item(heap, {array, 3}, 0, item) == Access::InvalidReference);
        CHECK(load_i32(heap, {array, 1}, result) == Access::InvalidReference);
        CHECK(load_i32(heap, {array, 8}, result) == Access::InvalidReference);
        CHECK(result == 8);
    }
    CHECK(heap.collect() && !heap.alive(array) && heap.frame_depth() == 0);
    CHECK(get_item(heap, span, 0, item) == Access::InvalidReference);
    CHECK(load_i32(heap, item, result) == Access::InvalidReference && result == 8);
    const auto wrong_type = heap.allocate(8);
    CHECK(as_span(heap, wrong_type, span) == Access::InvalidReference && span.owner == array);
    CHECK(load_i32(heap, {wrong_type, 0}, result) == Access::InvalidReference);
    const auto empty = heap.allocate_i32_array(0);
    CHECK(empty && as_span(heap, empty, span) == Access::Ok && span.length == 0);
    CHECK(get_item(heap, span, 0, item) == Access::IndexOutOfRange);
    CHECK(as_span(heap, 0, span) == Access::Ok && !span.owner && !span.length);
    CHECK(get_item(heap, span, 0, item) == Access::IndexOutOfRange);
}

bool match_token(std::size_t, std::uint32_t token, void* state) {
    return token == *static_cast<std::uint32_t*>(state);
}

void expect_step(Unwind& plan, Action action, std::size_t frame, std::uint32_t offset) {
    Step actual{};
    CHECK(plan.next(actual));
    CHECK(actual.action == action && actual.frame == frame && actual.il_offset == offset);
}

void expect_end(Unwind& plan) {
    Step sentinel{Action::Catch, 1, 99};
    CHECK(!plan.next(sentinel) && sentinel.il_offset == 99);
}

void test_unwind(const Regions& nested) {
    const auto& clauses = nested.clauses();
    CHECK(clauses.size() == 3 && !clauses[0].catch_token && !clauses[1].catch_token);
    std::uint32_t token = clauses[2].catch_token;
    CHECK(token);
    const Site inside{&nested, clauses[0].guarded.begin};
    const auto inner = clauses[0].handler.begin;
    const auto outer = clauses[1].handler.begin;
    const auto catcher = clauses[2].handler.begin;
    gc::Heap heap;
    const auto exception = heap.allocate(8);
    CHECK(exception);
    {
        Unwind plan(heap);
        CHECK(!plan.raise(exception, {inside, {nullptr, 0}}, match_token, &token));
        CHECK(plan.raise(exception, {inside}, match_token, &token));
        CHECK(!plan.raise(exception, {inside}, match_token, &token));
        expect_step(plan, Action::Finally, 0, inner);
        gc::Ref current = 0;
        CHECK(heap.collect() && plan.exception(current) && current == exception);
        expect_step(plan, Action::Finally, 0, outer);
        expect_step(plan, Action::Catch, 0, catcher);
        expect_end(plan);
    }
    CHECK(heap.collect() && !heap.alive(exception));
    {
        Unwind normal(heap);
        CHECK(!normal.leave({&nested, inner}, inside.il_offset));
        CHECK(!normal.leave(inside, catcher));
        CHECK(normal.leave(inside, nested.il_size() - 1));
        expect_step(normal, Action::Finally, 0, inner);
        expect_step(normal, Action::Finally, 0, outer);
        expect_step(normal, Action::Resume, 0, nested.il_size() - 1);
        expect_end(normal);
    }
    {
        // A different throw in the inner finally must not replay that finally.
        Unwind replacement(heap);
        CHECK(replacement.raise(heap.allocate(8), {{&nested, inner}}, match_token, &token));
        expect_step(replacement, Action::Finally, 0, outer);
        expect_step(replacement, Action::Catch, 0, catcher);
        expect_end(replacement);
    }
    {
        Unwind uncaught(heap);
        std::uint32_t other = 0;
        CHECK(uncaught.raise(heap.allocate(8), {inside}, match_token, &other));
        expect_step(uncaught, Action::Finally, 0, inner);
        expect_step(uncaught, Action::Finally, 0, outer);
        expect_step(uncaught, Action::Propagate, 1, 0);
        expect_end(uncaught);
    }
    {
        const std::uint8_t fat[] = {
            0x41, 28, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0,
            0, 1, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0
        };
        Regions callee;
        CHECK(callee.decode(fat, sizeof(fat), 260) == RegionStatus::Ok);
        Unwind across(heap);
        CHECK(across.raise(heap.allocate(8), {{&callee, 255}, inside}, match_token, &token));
        expect_step(across, Action::Finally, 0, 256);
        expect_step(across, Action::Finally, 1, inner);
        expect_step(across, Action::Finally, 1, outer);
        expect_step(across, Action::Catch, 1, catcher);
        expect_end(across);
    }
    CHECK(heap.collect() && heap.live_count() == 0);
}

void test_regions() {
    // Intentionally outer first, to exercise innermost-first ordering.
    std::uint8_t data[] = {
        1, 40, 0, 0,
        0, 0, 0, 0, 15, 15, 0, 4, 1, 0, 0, 1,
        2, 0, 0, 0, 10, 10, 0, 5, 0, 0, 0, 0,
        2, 0, 0, 0, 5, 5, 0, 5, 0, 0, 0, 0
    };
    Regions regions;
    CHECK(regions.decode(data, sizeof(data), 20) == RegionStatus::Ok);
    for (std::size_t n = 1; n < sizeof(data); ++n) {
        CHECK(regions.decode(data, n, 20) == RegionStatus::Malformed);
    }
    CHECK(regions.decode(data, sizeof(data), 18) == RegionStatus::Malformed);
    data[28] = 1;  // filter
    CHECK(regions.decode(data, sizeof(data), 20) == RegionStatus::Unsupported);
    data[28] = 2;
    data[35] = 6;  // handler crosses outer try boundary
    CHECK(regions.decode(data, sizeof(data), 20) == RegionStatus::Malformed);
    data[35] = 5;
    data[12] = 0;  // TypeRef RID 0
    CHECK(regions.decode(data, sizeof(data), 20) == RegionStatus::Malformed);
    CHECK(regions.il_size() == 20);
    test_unwind(regions);  // failed decodes left the previous valid table intact
}

void test_sibling_handlers() {
    const std::uint8_t data[] = {
        1, 40, 0, 0,
        2, 0, 0, 0, 15, 15, 0, 3, 0, 0, 0, 0,
        0, 0, 0, 0, 5, 5, 0, 5, 1, 0, 0, 1,
        0, 0, 0, 0, 5, 10, 0, 5, 2, 0, 0, 1
    };
    Regions regions;
    CHECK(regions.decode(data, sizeof(data), 20) == RegionStatus::Ok);
    const Site site{&regions, 4};
    gc::Heap heap;
    // A matching inner catch stops search before the enclosing finally.
    Unwind caught(heap);
    std::uint32_t second = 0x01000002;
    CHECK(caught.raise(heap.allocate(8), {site}, match_token, &second));
    expect_step(caught, Action::Catch, 0, 10);
    expect_end(caught);
    Unwind both(heap);
    CHECK(both.raise(heap.allocate(8), {site},
                     [](std::size_t, std::uint32_t, void*) { return true; }, nullptr));
    expect_step(both, Action::Catch, 0, 5);
    expect_end(both);
    Unwind leave(heap);
    CHECK(leave.leave({&regions, 10}, 18));
    expect_step(leave, Action::Finally, 0, 15);
    expect_step(leave, Action::Resume, 0, 18);
    expect_end(leave);
}

void test_compiled_regions(const char* bytes, const char* expected) {
    std::ifstream raw(bytes, std::ios::binary);
    std::ifstream reference(expected);
    std::uint32_t il_size = 0;
    std::size_t count = 0;
    CHECK(raw && reference >> il_size >> count);
    const std::vector<std::uint8_t> data{std::istreambuf_iterator<char>(raw), {}};
    Regions regions;
    CHECK(regions.decode(data.data(), data.size(), il_size) == RegionStatus::Ok);
    CHECK(regions.clauses().size() == count);
    for (const auto& clause : regions.clauses()) {
        std::uint32_t flags, start, length, handler, handler_length;
        CHECK(reference >> flags >> start >> length >> handler >> handler_length);
        CHECK(flags == (clause.catch_token ? 0u : 2u));
        CHECK(clause.guarded.begin == start && clause.guarded.end - start == length);
        CHECK(clause.handler.begin == handler && clause.handler.end - handler == handler_length);
    }
    test_unwind(regions);
    std::printf("Wrapper.Nested: IL=%u bytes, %zu clauses match reflection\n", il_size, count);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 1 || argc == 3);
    test_closed_instances();
    test_span_roots();
    test_regions();
    test_sibling_handlers();
    if (argc == 3) {
        test_compiled_regions(argv[1], argv[2]);
    }
    std::puts("NovaCLR VM semantics: instances, i32 byref roots and unwind OK");
    return 0;
}
