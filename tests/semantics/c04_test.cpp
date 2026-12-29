#include "vm/semantics/plan.h"
#include "vm/semantics/execute.h"
#include "vm/semantics/exceptions.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using vm::semantics::execute;
using vm::semantics::Result;
using vm::semantics::StaticFields;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); std::exit(1); \
} } while (false)

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input);
    return {std::istreambuf_iterator<char>(input), {}};
}

const metadata::Method& find(const metadata::Image& image, std::string_view type,
                             std::string_view name) {
    for (const auto& method : image.methods) {
        if (method.type == type && method.name == name) {
            return method;
        }
    }
    std::fprintf(stderr, "missing %s\n", name.data());
    std::exit(1);
}

void report(const Result& result) {
    std::printf("status=%d token=%08x IL=%04x %s\n", result.status,
                result.token, result.il_offset, result.reason ? result.reason : "ok");
}

void verify_plan(const bcl::net10::CoreLib& core, const metadata::Image& image) {
    using namespace vm::semantics;
    const auto entry = find(image, "Wrapper", "Pair").token;
    const auto nested = find(image, "Wrapper", "Nested").token;
    const auto reject = [&](uint32_t token) {
        try {
            (void)compile(core, image, token);
        } catch (const ir::Error& error) {
            CHECK(error.status == 5 && error.token == token);
            return;
        }
        CHECK(false);
    };
    if (!core.active()) {
        reject(entry);
        return;
    }
    reject(nested);  // No static storage available for this plan.
    const auto plan = compile(core, image, entry);
    const auto via = find(image, "Probe", "ViaSpan").token;
    const auto first = find(image, "Probe", "First").token;
    CHECK(plan.size() == 3);
    CHECK(plan.at(entry).arguments == std::vector<Kind>({Kind::Int, Kind::Int}));
    CHECK(plan.at(via).arguments == std::vector<Kind>({Kind::Array}));
    CHECK(plan.at(first).arguments == std::vector<Kind>({Kind::Span}));
    unsigned calls = 0;
    for (const auto& pair : plan) {
        for (const auto& ins : pair.second.code) {
            if (ins.op == Op::Call) {
                CHECK(ins.operand == (pair.first == entry ? via : first));
                ++calls;
            }
        }
    }
    CHECK(calls == 2);
}

void verify_handlers(const bcl::net10::CoreLib& core, gc::Heap& heap,
                     const metadata::Image& image) {
    const auto& nested = find(image, "Wrapper", "Nested");
    const auto run = [&](StaticFields& fields, int32_t length, int32_t expected,
                         int32_t trace, uint64_t catches) {
        const auto result = execute(core, heap, fields.image, nested.token, {length},
                                    1000, true, &fields);
        if (result.status != (length < 0 ? 6 : 0)) {
            report(result);
        }
        CHECK(result.status == (length < 0 ? 6 : 0));
        if (length < 0) {
            CHECK(std::string_view(result.reason) == "System.OverflowException");
            CHECK(result.token == nested.token && !result.allocations);
        } else {
            CHECK(result.value == expected && result.calls == 2 && result.indexers == 1);
        }
        CHECK(result.finally_entries == 2 && result.catch_entries == catches);
        CHECK(result.static_stores == 3 + catches);
        CHECK(fields.values.size() == 1 && fields.values.begin()->second == trace);
        CHECK(heap.frame_depth() == 0 && heap.collect() && heap.live_count() == 0);
    };
    StaticFields fields(image);
    run(fields, 2, 0, 12, 0);
    run(fields, 0, -1, 123, 1);
    run(fields, -1, 0, 12, 0);  // Overflow must not enter the bounds catch.
    run(fields, 1, 0, 12, 0);

    // Derive offsets from the real body. Perturb one finally's increment,
    // then invalidate leave and handler termination in separate test images.
    const auto section = (nested.il_offset + nested.il_size + 3) & ~std::size_t{3};
    vm::semantics::Regions regions;
    CHECK(regions.decode(image.bytes.data() + section, nested.body_offset + nested.body_size - section,
                         static_cast<uint32_t>(nested.il_size)) == vm::semantics::RegionStatus::Ok);
    CHECK(regions.clauses().size() == 3);
    const auto inner = regions.clauses().front();
    auto variant = image;
    const auto end = nested.il_offset + inner.handler.end;
    CHECK(variant.bytes[end - 8] == 0x17);  // ldc.i4.1 before add, stsfld, endfinally
    variant.bytes[end - 8] = 0x1a;
    StaticFields changed(variant);
    run(changed, 2, 0, 42, 0);
    run(changed, 0, -1, 423, 1);
    CHECK(execute(core, heap, variant, nested.token, {2}, 1000, true, &fields).status == 2);
    CHECK(fields.values.begin()->second == 12);
    const auto limited = execute(core, heap, image, nested.token, {2}, 2, true, &fields);
    CHECK(limited.status == 7 && limited.steps == 2 && limited.static_stores == 1);
    CHECK(fields.values.begin()->second == 0 && !limited.allocations && !limited.finally_entries);
    run(fields, 0, -1, 123, 1);
    const auto reject = [&](std::size_t offset, uint8_t byte) {
        auto invalid = image;
        invalid.bytes[offset] = byte;
        StaticFields untouched(invalid);
        const auto result = execute(core, heap, invalid, nested.token, {2}, 1000, true, &untouched);
        CHECK(result.status == 3 && !result.steps && !result.static_stores && !result.allocations);
        CHECK(untouched.values.empty() && !heap.frame_depth());
    };
    const auto guard_end = nested.il_offset + inner.guarded.end;
    CHECK(image.bytes[guard_end - 2] == 0xde);
    reject(guard_end - 1, 0);  // leave into first finally
    reject(guard_end - 1, 1);  // leave into ldsfld operand
    reject(end - 1, 0x16);     // no endfinally
    std::puts("NovaCLR Nested: 0/12 -1/123 overflow/12, modified finally 42/423");
}

void verify(const metadata::Image& image, const std::vector<uint8_t>& bytes) {
    gc::Heap heap;
    heap.set_stress(true);
    bcl::net10::CoreLib core;
    const auto& pair = find(image, "Wrapper", "Pair");
    const auto& first = find(image, "Probe", "First");
    CHECK(execute(core, heap, image, pair.token, {7, 8}).status == 5);
    verify_plan(core, image);
    CHECK(core.activate(bytes.data(), bytes.size()) == bcl::net10::Error::None);
    verify_plan(core, image);
    const auto run = [&](const char* name, const std::vector<int32_t>& args,
                         int32_t expected, uint64_t budget = 1000) {
        const auto& method = find(image, "Wrapper", name);
        const auto result = execute(core, heap, image, method.token, args, budget, true);
        if (result.status != expected) {
            report(result);
        }
        CHECK(result.status == expected);
        CHECK(heap.frame_depth() == 0 && heap.collect() && heap.live_count() == 0);
        return result;
    };
    const auto success = run("Pair", {7, 8}, 0);
    CHECK(success.value == 7 && success.allocations == 1 && success.calls == 2);
    CHECK(success.conversions == 1 && success.indexers == 1 && success.indirect_loads == 1);
    CHECK(run("Pair", {-19, 3}, 0).value == -19);
    CHECK(run("Pair", {8, 7}, 0).value == 8);
    CHECK(run("Indexed", {4, 3}, 0).value == 0);
    const auto bounds = [](const Result& result) {
        CHECK(result.reason && std::string_view(result.reason) == "System.IndexOutOfRangeException");
        CHECK(result.conversions == 1 && result.indexers == 1 && !result.indirect_loads);
    };
    const auto empty = run("Empty", {}, 6);
    CHECK(empty.token == first.token && empty.allocations == 1);
    bounds(empty);
    const auto null = run("Null", {}, 6);
    CHECK(null.token == first.token && !null.allocations && null.il_offset == empty.il_offset);
    bounds(null);
    bounds(run("Indexed", {4, -1}, 6));
    bounds(run("Indexed", {4, 4}, 6));
    const auto overflow = run("Indexed", {-1, 0}, 6);
    CHECK(!overflow.allocations && std::string_view(overflow.reason) == "System.OverflowException");
    CHECK(!run("Indexed", {INT32_MAX, 0}, 7).allocations);
    CHECK(run("Pair", {7}, 2).steps == 0);
    CHECK(run("Nested", {2}, 5).steps == 0);
    verify_handlers(core, heap, image);
    CHECK(run("GenericInt", {4}, 5).steps == 0);
    CHECK(run("Pair", {7, 8}, 7, success.steps - 1).steps == success.steps - 1);
    CHECK(run("Pair", {7, 8}, 0, success.steps).value == 7);
    CHECK(execute(core, heap, image, first.token, {1}).status == 5);

    // Corrupt the leaf only. A verifier that starts running callers too
    // early would allocate the array and execute both stores before failing.
    const auto mutate = [&](uint8_t opcode, int32_t status) {
        auto invalid = image;
        CHECK(first.il_size >= 2);
        const auto pc = first.il_offset + first.il_size - 2;
        CHECK(invalid.bytes[pc] == 0x4a);  // compiler's ldind.i4
        invalid.bytes[pc] = opcode;
        const auto result = execute(core, heap, invalid, pair.token, {7, 8});
        CHECK(result.status == status && !result.allocations && !result.steps);
        CHECK(result.token == first.token && result.il_offset == first.il_size - 2);
        CHECK(!heap.frame_depth() && !heap.live_count());
    };
    mutate(0x9e, 3);  // stelem.i4, wrong stack
    mutate(0x4c, 5);  // ldind.i8, unsupported
    CHECK(run("Pair", {7, 8}, 0).value == 7);
    std::printf("NovaCLR C04: 7, -19, 8; empty/null at %08x IL=%04x %s\n",
                empty.token, empty.il_offset, empty.reason);
}

// BM-303. Time execute() only, including the plan verifier on each call.
// Result checks, explicit collections and DLL/CoreLib activation are untimed.
void measure_nested(const metadata::Image& image, const std::vector<uint8_t>& bytes) {
    using Clock = std::chrono::steady_clock;
    bcl::net10::CoreLib core;
    CHECK(core.activate(bytes.data(), bytes.size()) == bcl::net10::Error::None);
    const auto token = find(image, "Wrapper", "Nested").token;
    constexpr int calls = 65536;
    for (int period : {0, 1024, 16}) {
        gc::Heap heap;
        StaticFields fields(image);
        std::vector<int32_t> args{2};
        long long normal_ns = 0;
        long long caught_ns = 0;
        uint64_t caught = 0;
        uint64_t finally_entries = 0;
        uint64_t stores = 0;
        uint64_t arrays = 0;
        for (int i = 1; i <= calls; ++i) {
            const bool empty = period && i % period == 0;
            args[0] = empty ? 0 : 2;
            const auto start = Clock::now();
            const auto result = execute(core, heap, image, token, args, 1000, false, &fields);
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                Clock::now() - start).count();
            if (result.status != 0) {
                report(result);
            }
            CHECK(result.status == 0 && result.value == (empty ? -1 : 0));
            CHECK(result.calls == 2 && result.indexers == 1 && result.conversions == 1);
            CHECK(result.indirect_loads == (empty ? 0u : 1u) && result.allocations == 1);
            CHECK(result.catch_entries == (empty ? 1u : 0u) && result.finally_entries == 2);
            CHECK(result.static_stores == 3 + result.catch_entries);
            CHECK(fields.values.size() == 1 && fields.values.begin()->second == (empty ? 123 : 12));
            CHECK(heap.frame_depth() == 0);
            (result.catch_entries ? caught_ns : normal_ns) += ns;
            caught += result.catch_entries;
            finally_entries += result.finally_entries;
            stores += result.static_stores;
            arrays += result.allocations;
            if (i % 1024 == 0) {
                CHECK(heap.collect() && heap.live_count() == 0);
            }
        }
        CHECK(heap.stats().reclaimed == arrays + caught);
        std::printf("%d %lld %lld %llu %llu %llu %llu %zu\n", period, normal_ns,
                    caught_ns, static_cast<unsigned long long>(caught),
                    static_cast<unsigned long long>(finally_entries),
                    static_cast<unsigned long long>(stores),
                    static_cast<unsigned long long>(arrays), heap.stats().reclaimed);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3 || (argc == 4 && std::string_view(argv[3]) == "--metrics"));
    const auto dll = read_file(argv[1]);
    try {
        const auto image = novaclr::metadata::parse_image(dll.data(), dll.size());
        if (argc == 4) {
            measure_nested(image, read_file(argv[2]));
        } else {
            verify(image, read_file(argv[2]));
        }
    } catch (const novaclr::metadata::ParseError& error) {
        std::fprintf(stderr, "parse error %d at %zu: %s\n", error.status, error.offset, error.reason);
        return 1;
    }
    return 0;
}
