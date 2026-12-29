#include "frame.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace {

using namespace novaclr;
namespace refs = aot::refs;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "reference AOT check failed at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    CHECK(stream.good());
    return {std::istreambuf_iterator<char>(stream), {}};
}

void test(const bcl::net10::CoreLib& core, const metadata::Image& image) {
    const auto& package = refs::generated();
    CHECK(package.pointer_bits == sizeof(void*) * 8 && package.maps.size() == 3);
    CHECK(package.corelib_sha256 == core.digest());
    gc::Heap heap;
    heap.set_stress(true);
    const auto run = [&](const std::vector<int32_t>& args, uint64_t budget = 1000) {
        gc::Heap reference;
        const auto result = vm::semantics::execute(core, reference, image, package.entry,
                                                   args, budget, true);
        const auto garbage = heap.allocate(4);
        const auto report = refs::execute(core, heap, image, package, args, budget, true);
        const auto& compiled = report.result;
        CHECK(compiled.status == result.status && compiled.value == result.value);
        CHECK(compiled.token == result.token && compiled.il_offset == result.il_offset);
        CHECK(compiled.calls == result.calls && compiled.steps == result.steps);
        CHECK(compiled.allocations == result.allocations && compiled.indexers == result.indexers);
        CHECK(compiled.conversions == result.conversions);
        CHECK(compiled.indirect_loads == result.indirect_loads);
        if (compiled.status) {
            CHECK(compiled.reason && result.reason && !std::strcmp(compiled.reason, result.reason));
        }
        CHECK(report.collections == compiled.steps);
        CHECK(!heap.frame_depth());
        if (budget) {
            CHECK(!heap.alive(garbage));
        }
        CHECK(heap.collect() && heap.live_count() == 0);
        return report;
    };

    for (const auto& args : {std::vector<int32_t>{7, 4, 0}, {-200, 9, 1},
                             {INT32_MIN, 13, 0}, {-9, INT32_MAX, 1}}) {
        const auto report = run(args);
        const auto& result = report.result;
        CHECK(result.status == 0 && result.value == args[args.back()]);
        CHECK(report.entered == 3 && report.max_depth == 3 && result.calls == 2);
        CHECK(result.allocations == 1 && result.conversions == 1 && result.indexers == 1);
        CHECK(result.indirect_loads == 1 && report.interior_only == 1 && report.temporary_only);
    }
    for (const auto index : {-1, 2, INT32_MAX}) {
        const auto report = run({8, 12, index});
        CHECK(report.entered == 3 && report.max_depth == 3);
        CHECK(report.result.status == 6 && report.result.indexers == 1);
        CHECK(!std::strcmp(report.result.reason, "System.IndexOutOfRangeException"));
        CHECK(!report.result.indirect_loads && report.temporary_only);
    }
    const std::vector<int32_t> args = {19, 41, 1};
    const auto steps = run(args).result.steps;
    for (uint64_t budget = 0; budget < steps; ++budget) {
        CHECK(run(args, budget).result.status == 7);
    }
    for (unsigned variant = 0; variant < 7; ++variant) {
        auto bad = package;
        switch (variant) {
        case 0: ++bad.protocol; break;
        case 1: bad.sha256[0] ^= 1; break;
        case 2: bad.maps.erase(bad.maps.begin()); break;
        case 3: ++bad.maps.rbegin()->second.front().il_offset; break;
        case 4:
            for (auto& pair : bad.maps) {
                for (auto& point : pair.second) {
                    point.interiors = 0;
                }
            }
            break;
        case 5: bad.pointer_bits = sizeof(void*) == 4 ? 64u : 32u; break;
        case 6: bad.corelib_sha256[0] ^= 1; break;
        }
        const auto refused = refs::execute(core, heap, image, bad, args);
        CHECK(refused.result.status == 5 && !refused.entered && !refused.result.steps);
        CHECK(!heap.frame_depth() && !heap.live_count());
    }
    CHECK(refs::execute(core, heap, image, package, {}).result.status == 2);
    auto modified = image;
    modified.bytes.back() ^= 1;
    CHECK(refs::execute(core, heap, modified, package, args).result.status == 5);
    CHECK(refs::execute({}, heap, image, package, args).result.status == 5);
    const auto final = run(args);
    CHECK(final.result.value == 41);
    std::printf("Reference AOT PASS: 3 compiled frames, %u collections, "
                "%u sole temporary, %u sole byref, %u budget stops, depth/live 0/0\n",
                final.collections, final.temporary_only, final.interior_only,
                static_cast<unsigned>(steps));
}

}  // namespace

int main(int argc, char* argv[]) try {
    const bool reject_x64 = argc == 4 && !std::strcmp(argv[3], "--reject-x64");
    CHECK(argc == 3 || reject_x64);
    const auto bytes = read_file(argv[1]);
    const auto library = read_file(argv[2]);
    bcl::net10::CoreLib core;
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const auto status = core.activate(library.data(), library.size());
    if (reject_x64) {
        CHECK(sizeof(void*) == 4 && status == bcl::net10::Error::Identity && !core.prepared());
        gc::Heap heap;
        const auto& package = refs::generated();
        CHECK(package.pointer_bits == 64);
        const auto report = refs::execute(core, heap, image, package, {1, 2, 0}, 1000, true);
        CHECK(report.result.status == 5 && report.result.reason &&
              !std::strcmp(report.result.reason, "incompatible reference target"));
        CHECK(!report.entered && !report.result.steps && !heap.frame_depth() && !heap.live_count());
        std::puts("Wasm32 rejected x64 CoreLib and x64 package before entry");
        return 0;
    }
    CHECK(status == bcl::net10::Error::None && core.active());
    test(core, image);
    return 0;
} catch (const metadata::ParseError& error) {
    std::fprintf(stderr, "metadata: %s\n", error.reason);
    return 1;
}
