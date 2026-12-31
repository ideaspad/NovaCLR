// BM-103. Time the public cache first, then profile a separate image so
// instrumentation and its allocations do not affect the public samples.
#include "metadata/cli_image.h"
#include "runtime/scalar_backend.h"
#include <novaclr/api.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <windows.h>
#include <psapi.h>

namespace {

constexpr int count = 128;
constexpr std::uint64_t budget = 64;

void require(bool condition, const char* detail) {
    if (!condition) {
        std::fprintf(stderr, "BM-103: %s\n", detail);
        std::exit(1);
    }
}

long long now() {
    LARGE_INTEGER stamp;
    require(QueryPerformanceCounter(&stamp) != 0, "QPC");
    return stamp.QuadPart;
}

NCR_Bytes text(std::string_view value) {
    return {reinterpret_cast<const std::uint8_t*>(value.data()), static_cast<std::uint32_t>(value.size())};
}

int run(bool dense) {
    std::ifstream file("Work.dll", std::ios::binary);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{file}, {});
    require(!data.empty() && data.size() <= UINT32_MAX, "input");
    const auto size = static_cast<std::uint32_t>(data.size());
    LARGE_INTEGER frequency;
    require(QueryPerformanceFrequency(&frequency) != 0, "frequency");
    const NCR_Api* base = nullptr;
    require(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK &&
            base && base->size >= sizeof(NCR_ApiR1), "query");
    const auto* api = reinterpret_cast<const NCR_ApiR1*>(base);
    NCR_Handle context, image;
    require(base->create(&context) == NCR_OK && api->load(context, {data.data(), size}, &image) == NCR_OK &&
            api->seal(context) == NCR_OK, "load or seal");
    std::array<std::string, count> names;
    std::array<std::int32_t, count> inputs{}, first{}, repeat{};
    std::array<NCR_Handle, count> methods{}, again{};
    for (int i = 0; i < count; ++i) {
        names[i] = (dense ? "Dense" : "Short") + std::to_string(i);
        inputs[i] = 1000 + i % 9;
    }
    const auto resolve = [&](auto& output) {
        for (int i = 0; i < count; ++i) {
            require(api->resolve(context, image, text("Work"), text(names[i]), text("i32(i32)"),
                                 &output[i]) == NCR_OK, "resolve");
        }
    };
    const auto invoke = [&](auto& handles, auto& output) {
        for (int i = 0; i < count; ++i) {
            require(api->invoke_i32(context, handles[i], &inputs[i], 1, &output[i]) == NCR_OK, "invoke");
        }
    };
    const auto t0 = now();
    resolve(methods);
    const auto t1 = now();
    invoke(methods, first);
    const auto t2 = now();
    resolve(again);
    const auto t3 = now();
    invoke(again, repeat);
    const auto t4 = now();
    PROCESS_MEMORY_COUNTERS counters;
    require(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0, "working set");
    require(base->close(context) == NCR_OK, "close");
    require(methods == again, "unstable handles");

    novaclr::metadata::CliImage copy({data.data(), size});
    copy.check_target_x64();
    std::array<std::uint32_t, count> tokens{};
    std::array<novaclr::runtime::ScalarMetrics, count> metrics{};
    std::vector<novaclr::runtime::ScalarProgram> programs;
    programs.reserve(count);
    for (int i = 0; i < count; ++i) {
        tokens[i] = copy.resolve_i32("Work", names[i], "i32(i32)");
        metrics[i].measure_time = true;
    }
    const auto t5 = now();
    for (int i = 0; i < count; ++i) {
        programs.push_back(novaclr::runtime::prepare_scalar(copy, tokens[i], &metrics[i]));
    }
    const auto t6 = now();
    std::printf("{\"hz\":%lld,\"budget\":%llu,\"stable_handles\":%d,\"peak_working_set_bytes\":%zu,"
                "\"ticks\":{\"resolve\":%lld,\"first\":%lld,\"resolve_again\":%lld,"
                "\"second\":%lld,\"instrumented_prepare\":%lld},\"methods\":[",
                frequency.QuadPart, budget, count, counters.PeakWorkingSetSize,
                t1-t0, t2-t1, t3-t2, t4-t3, t6-t5);
    for (int i = 0; i < count; ++i) {
        const auto& program = programs[i];
        auto& m = metrics[i];
        const auto result = novaclr::runtime::invoke_scalar(program, &inputs[i], 1, budget, &m);
        const auto expected = 2000 + (dense ? 10 : 1) * i + i % 9;
        require(first[i] == expected && repeat[i] == expected && result == expected, "result");
        require(m.preparations == 1 && m.invocations == 1, "metrics");
        std::printf("%s{\"name\":\"%s\",\"values\":[%d,%d,%d],\"blocks\":%llu,\"il_bytes\":%u,"
                    "\"steps\":%llu,\"verify_ns\":%llu,\"encode_ns\":%llu,\"execute_ns\":%llu,"
                    "\"ir_bytes\":%llu,\"code_bytes\":%llu,\"side_bytes\":%llu,"
                    "\"capacity_bytes\":%llu,\"il_offsets\":[",
                    i == 0 ? "" : ",", names[i].c_str(), first[i], repeat[i], result, m.blocks,
                    copy.scalar_body(tokens[i]).il.size, m.instructions, m.verify_ns, m.encode_ns,
                    m.execute_ns, m.ir_bytes, m.code_bytes, m.side_table_bytes,
                    novaclr::runtime::retained_bytes(program));
        for (std::uint32_t pc = 0; pc < program.code.units.size();) {
            std::printf("%s%u", pc == 0 ? "" : ",", program.code.il_offsets.at(pc));
            pc = novaclr::interp::decode(program.code, pc).next;
        }
        std::printf("]}");
    }
    std::puts("]}");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    require(argc == 2, "expected short or dense");
    const std::string_view key(argv[1]);
    require(key == "short" || key == "dense", "bad workload");
    try {
        return run(key == "dense");
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "%s, token=%08x il=%u\n", failure.reason, failure.token, failure.il_offset);
        return 1;
    }
}
