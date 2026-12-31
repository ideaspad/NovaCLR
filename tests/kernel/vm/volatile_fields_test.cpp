#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using namespace novaclr;
using Buffer = std::vector<std::uint8_t>;

#define CHECK(test) do { if (!(test)) throw __LINE__; } while (false)

Buffer read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file.good());
    return Buffer(std::istreambuf_iterator<char>(file), {});
}

Bytes view(const Buffer& data) {
    CHECK(data.size() < UINT32_MAX);
    return {data.data(), static_cast<std::uint32_t>(data.size())};
}

void run(const metadata::CliImage& image, const loader::FrameworkInput& core,
         const loader::FrameworkInput& facade) {
    const types::BindingScope scope({&image, &core.image(), &facade.image()}, {&core, &facade});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto plan = [&](const char* name) {
        const auto token = image.resolve_i32("Nova.Tests.VolatileFields", name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({0, token}));
    };
    const auto consume = runtime::compile_calls(plan("Consume"), state);
    const auto publish = runtime::compile_calls(plan("Publish"), state);
    const auto invoke = [&](const auto& calls, std::int32_t value, bool touched) {
        interp::Execution execution{100000};
        runtime::CallStatus status{};
        const auto result = runtime::invoke_calls(calls, state, &value, 1, execution, {}, &status, &services);
        CHECK(status.stress_collections && status.collection_calls == (touched ? 1u : 0u));
        CHECK(status.wrote_statics == touched);
        return result;
    };
    CHECK(invoke(consume, -17, false) == -17);
    for (std::int32_t value : {37, INT32_MIN}) {
        CHECK(invoke(publish, value, true) == 1);
        CHECK(invoke(consume, -17, true) == value);
        CHECK(invoke(consume, -17, false) == -17);
    }
}

// Preserve the field signature size and storage type. Replace only the
// required modifier's identity, then separately make it optional.
void negatives(const metadata::CliImage& image, const loader::FrameworkInput& core,
               const loader::FrameworkInput& facade) {
    const auto& tables = image.tables();
    for (std::uint32_t row = 1; row <= tables.rows(4); ++row) {
        const auto token = 0x04000000u | row;
        if (tables.string(tables.column(token, 1)) != "flag") continue;
        const auto signature = tables.blob(tables.column(token, 2));
        CHECK(signature.size == 4 && signature.data[0] == 6 && signature.data[1] == 0x1f &&
              signature.data[3] == 8);
        const auto file = image.file();
        const auto start = static_cast<std::size_t>(signature.data - file.data);
        CHECK(start < file.size && file.size - start >= 4);
        for (bool optional : {false, true}) {
            Buffer changed(file.data, file.data + file.size);
            if (optional) changed[start + 1] = 0x20;
            else changed[start + 2] = 2u << 2; // Local TypeDef row 2.
            const metadata::CliImage candidate(view(changed));
            try {
                run(candidate, core, facade);
            } catch (const Failure& error) {
                const auto method = candidate.resolve_i32("Nova.Tests.VolatileFields", "Consume", "i32(i32)");
                if (error.code == Error::Unsupported && !error.steps && error.token == method &&
                    error.il_offset != unknown_offset) continue;
                throw;
            }
            throw __LINE__;
        }
        return;
    }
    throw __LINE__;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3);
        const metadata::CliImage image(view(read(argv[1])));
        const std::filesystem::path fx(argv[2]);
        const loader::FrameworkInput core(view(read(fx / "System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput facade(view(read(fx / "System.Runtime.dll")), "win-x64");
        run(image, core, facade);
        negatives(image, core, facade);
        std::puts("Volatile fields, roots and modifier checks OK");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token %08x IL %08x\n", error.reason, error.token, error.il_offset);
    } catch (int line) {
        std::fprintf(stderr, "Volatile check failed at %d\n", line);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
