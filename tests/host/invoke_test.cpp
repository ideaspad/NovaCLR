#include "host/invoke.h"
#include "novaclr.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "invoke test failed at line %d: %s\n", __LINE__, #expr); \
        return 1; \
    } \
} while (0)

struct Observation {
    uint64_t context;
    uint64_t method;
    uint32_t entries = 0;
    uint32_t calls = 0;
    bool intact = true;
};

void observe_call(void* user, const novaclr::metadata::Method& caller,
                  const novaclr::ir::Instruction& call,
                  const novaclr::metadata::Method& callee) noexcept {
    auto& state = *static_cast<Observation*>(user);
    const bool first = state.calls++ == 0;
    state.intact = state.intact && call.op == novaclr::ir::Op::Call &&
                   call.immediate == callee.token && caller.token != callee.token &&
                   caller.type == (first ? "Probe" : "Limits") &&
                   caller.name == (first ? "ViaExtension" : "get_Capped") &&
                   callee.type == (first ? "Limits" : "Probe") &&
                   callee.name == (first ? "get_Capped" : "Clamp") &&
                   callee.signature == (first ? "i32(i32)" : "i32(i32,i32)") &&
                   call.il_offset == (first ? 1u : 3u);
}

void observe(void* user, const novaclr::metadata::Method&, uint32_t depth) noexcept {
    auto& state = *static_cast<Observation*>(user);
    ++state.entries;
    int32_t arg = 12;
    int32_t sentinel = 456;
    const int32_t reentry = novaclr_invoke_i32(state.context, state.method, &arg, 1, &sentinel);
    const int32_t destroy = novaclr_destroy(state.context);
    state.intact = state.intact && reentry == 8 && destroy == 8 &&
                   sentinel == 456 && depth == state.entries;
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    {
        novaclr::ir::Program graph;
        auto& function = graph.functions.emplace_back();
        const auto base = novaclr::host::program_size(graph, 65536);
        auto& table = function.switches.emplace_back();
        table.reserve(1024);
        const auto expected = base + function.switches.capacity() * sizeof(table) +
                              table.capacity() * sizeof(uint32_t);
        CHECK(novaclr::host::program_size(graph, 65536) == expected);
        CHECK(novaclr::host::program_size(graph, expected) == expected);
        CHECK(novaclr::host::program_size(graph, base) == base + 1);
    }
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    uint64_t context = 0, assembly = 0, method = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    CHECK(novaclr_resolve(context, assembly, "Probe", "ViaExtension", "i32(i32)", &method) == 0);
    CHECK(!novaclr::host::cached_program(method));
    Observation state{context, method};
    novaclr::interp::Options options;
    options.user = &state;
    options.on_enter = observe;
    options.on_call = observe_call;
    int32_t arg = 12;
    int32_t value = 456;
    CHECK(novaclr::host::invoke(context, method, &arg, 1, &value, options) == 0);
    CHECK(state.intact && state.entries == 3 && state.calls == 2 && value == 10);
    const auto* program = novaclr::host::cached_program(method);
    CHECK(program != nullptr);
    options = {};
    options.budget = 1;
    value = 456;
    CHECK(novaclr::host::invoke(context, method, &arg, 1, &value, options) == 7 && value == 456);
    CHECK(novaclr_invoke_i32(context, method, &arg, 1, &value) == 0 && value == 10);
    CHECK(novaclr::host::cached_program(method) == program);
    CHECK(novaclr_destroy(context) == 0);
    CHECK(!novaclr::host::cached_program(method));
    return 0;
}
