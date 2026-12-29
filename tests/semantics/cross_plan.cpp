// Pass Wrapper.dll, then the pinned wasm32 and win-x64 CoreLib DLLs.
// Tests offline preparation independently of the native execution gate.
#include "vm/semantics/plan.h"
#include "vm/semantics/execute.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

using namespace novaclr;
namespace net = bcl::net10;
namespace semantics = vm::semantics;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "cross-plan line %d: %s\n", __LINE__, #condition); std::exit(1); \
} } while (false)

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input);
    return {std::istreambuf_iterator<char>(input), {}};
}

uint32_t pair_token(const metadata::Image& image) {
    const metadata::Method* pair = nullptr;
    CHECK(metadata::resolve_method(image, "Wrapper", "Pair", "i32(i32,i32)", pair) == 0);
    return pair->token;
}

void verify(const metadata::Image& image, const std::vector<uint8_t>& target,
            const std::vector<uint8_t>& host) {
    const auto token = pair_token(image);
    net::CoreLib offline;
    CHECK(!offline.prepared() && !offline.active());
    CHECK(!offline.has_span_conversion() && !offline.has_span_indexer());
    CHECK(offline.prepare_wasm32(host.data(), host.size()) != net::Error::None);
    CHECK(!offline.prepared() && !offline.active());
    CHECK(offline.prepare_wasm32(target.data(), target.size()) == net::Error::None);
    CHECK(offline.prepared() && !offline.active() && offline.pointer_bits() == 32);
    CHECK(offline.has_span_conversion() && offline.has_span_indexer());
    const auto plan = semantics::compile(offline, image, token);
    CHECK(plan.size() == 3);
    unsigned conversions = 0;
    unsigned indexers = 0;
    for (const auto& function : plan) {
        for (const auto& ins : function.second.code) {
            conversions += ins.op == semantics::Op::Convert;
            indexers += ins.op == semantics::Op::Item;
        }
    }
    CHECK(conversions == 1 && indexers == 1);
    gc::Heap heap;
    const auto blocked = semantics::execute(offline, heap, image, token, {7, 8});
    CHECK(blocked.status == 5 && !blocked.steps && !blocked.allocations && !heap.live_count());

    net::CoreLib native;
    const auto& implementation = sizeof(void*) == 4 ? target : host;
    const auto& wrong = sizeof(void*) == 4 ? host : target;
    CHECK(native.activate(wrong.data(), wrong.size()) != net::Error::None);
    CHECK(!native.active());
    CHECK(native.activate(implementation.data(), implementation.size()) == net::Error::None);
    CHECK(native.active() && native.has_span_conversion() && native.has_span_indexer());
    const auto result = semantics::execute(native, heap, image, token, {7, 8}, 100, true);
    CHECK(!result.status && result.value == 7 && result.indirect_loads == 1);
    CHECK(heap.collect() && !heap.live_count());
    std::printf("C04 offline wasm32 plan only; %zu-bit native result %d\n",
                sizeof(void*) * 8, result.value);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto bytes = read_file(argv[1]);
    try {
        verify(novaclr::metadata::parse_image(bytes.data(), bytes.size()),
               read_file(argv[2]), read_file(argv[3]));
        return 0;
    } catch (const novaclr::ir::Error& e) {
        std::fprintf(stderr, "IL %u: %s\n", e.il_offset, e.reason);
    } catch (const novaclr::metadata::ParseError& e) {
        std::fprintf(stderr, "file offset %zu: %s\n", e.offset, e.reason);
    }
    return 1;
}
