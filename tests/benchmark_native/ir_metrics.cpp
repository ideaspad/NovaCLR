// Internal BM-103 instrumentation. Never linked into the pure C caller.
#include "host/invoke.h"
#include "novaclr.h"

#include <windows.h>

#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace ir = novaclr::ir;
namespace metadata = novaclr::metadata;
using novaclr::host::cached_program;
constexpr int method_count = 128;

void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

int64_t ticks() {
    LARGE_INTEGER value;
    require(QueryPerformanceCounter(&value) != 0, "QPC");
    return value.QuadPart;
}

struct Entry {
    std::string name;
    uint64_t handle = 0;
    const metadata::Method* method = nullptr;
    const ir::Program* cached = nullptr;
    int32_t arg = 0;
    int32_t first = -1;
    int32_t second = -1;
};

// Time batches rather than rounding short cache hits to zero QPC ticks.
void measure(uint64_t context, uint64_t assembly, const metadata::Image& image, bool dense) {
    std::array<Entry, method_count> entries;
    for (int i = 0; i < method_count; ++i) {
        Entry& entry = entries[i];
        entry.name = (dense ? "Dense" : "Short") + std::to_string(i);
        entry.arg = 1000 + i % 9;
        require(metadata::resolve_method(image, "Work", entry.name, "i32(i32)", entry.method) == 0,
                "missing " + entry.name);
    }
    auto resolve = [&](bool again) {
        int64_t start = ticks();
        for (Entry& entry : entries) {
            uint64_t handle = 0;
            int32_t status = novaclr_resolve(context, assembly, "Work", entry.name.c_str(),
                                             "i32(i32)", &handle);
            if (status || !handle || (again && handle != entry.handle)) {
                throw std::runtime_error("resolve " + entry.name);
            }
            entry.handle = handle;
        }
        return ticks() - start;
    };
    auto invoke = [&](bool again) {
        int64_t start = ticks();
        for (Entry& entry : entries) {
            auto* output = again ? &entry.second : &entry.first;
            if (novaclr_invoke_i32(context, entry.handle, &entry.arg, 1, output)) {
                throw std::runtime_error("invoke " + entry.name);
            }
        }
        return ticks() - start;
    };

    int64_t initial = resolve(false);
    for (const Entry& entry : entries) {
        require(!cached_program(entry.handle), "unexpected warm entry " + entry.name);
    }
    int64_t first = invoke(false);
    for (Entry& entry : entries) {
        entry.cached = cached_program(entry.handle);
        require(entry.cached != nullptr, "missing cache " + entry.name);
    }
    int64_t repeat = resolve(true);
    int64_t second = invoke(true);
    std::vector<ir::Program> programs;
    programs.reserve(method_count);
    int64_t start = ticks();
    for (const Entry& entry : entries) {
        programs.push_back(ir::compile(image, *entry.method));
    }
    int64_t compile = ticks() - start;

    size_t payload = 0;
    int hits = 0;
    std::cout << "{\"resolve_ticks\":" << initial << ",\"repeat_resolve_ticks\":" << repeat
              << ",\"invoke_ticks\":" << first << ",\"repeat_invoke_ticks\":" << second
              << ",\"compile_ticks\":" << compile << ",\"rows\":[";
    for (int i = 0; i < method_count; ++i) {
        const Entry& entry = entries[i];
        const ir::Program* current = cached_program(entry.handle);
        require(current == entry.cached && current->functions.size() == 1 &&
                programs[i].functions.size() == 1, "cache mismatch " + entry.name);
        ++hits;
        const auto& actual = current->functions.front();
        const auto& checked = programs[i].functions.front();
        require(actual.method && actual.method->token == entry.method->token &&
                actual.code.size() == checked.code.size() && actual.blocks.size() == checked.blocks.size(),
                "method mismatch " + entry.name);
        payload += actual.code.size() * sizeof(ir::Instruction) + actual.blocks.size() * sizeof(ir::Block);
        if (i != 0) {
            std::cout << ',';
        }
        std::cout << "[\"" << entry.name << "\"," << entry.first << ',' << entry.second << ','
                  << actual.blocks.size() << ',' << entry.method->il_size;
        for (size_t j = 0; j < actual.code.size(); ++j) {
            require(actual.code[j].il_offset == checked.code[j].il_offset, "IL mismatch " + entry.name);
            std::cout << ',' << actual.code[j].il_offset;
        }
        std::cout << ']';
    }
    std::cout << "],\"ir_bytes\":" << payload << ",\"cache_hits\":" << hits << '}';
}
}  // namespace

int main() {
    try {
        std::ifstream stream("Work.dll", std::ios::binary | std::ios::ate);
        auto length = stream.tellg();
        require(length > 0 && length <= 1048576, "Work.dll size");
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        require(stream.seekg(0).read(reinterpret_cast<char*>(bytes.data()), length).good(), "read");
        auto image = metadata::parse_image(bytes.data(), bytes.size());
        uint64_t context = 0, assembly = 0;
        LARGE_INTEGER frequency;
        require(QueryPerformanceFrequency(&frequency) != 0, "frequency");
        require(novaclr_create(NOVACLR_ABI_V1, &context) == 0, "create");
        require(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0,
                "load");
        std::vector<uint8_t>().swap(bytes);
        std::cout << "{\"path\":\"ir\",\"frequency\":" << frequency.QuadPart << ",\"short\":";
        measure(context, assembly, image, false);
        std::cout << ",\"dense\":";
        measure(context, assembly, image, true);
        require(novaclr_destroy(context) == 0, "destroy");
        std::cout << "}\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
    } catch (const metadata::ParseError& e) {
        std::cerr << e.reason << " file " << e.offset << '\n';
    } catch (const ir::Error& e) {
        std::cerr << e.reason << " token " << e.token << " IL " << e.il_offset << '\n';
    }
    char reason[8192]{};
    uint32_t needed = 0;
    novaclr_diagnostic(reason, sizeof reason, &needed);
    std::cerr << reason << '\n';
    return 1;
}
