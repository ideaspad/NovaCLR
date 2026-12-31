#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {
using namespace novaclr;
using Index = std::uint32_t;

struct Image {
    std::vector<std::uint8_t> contents;
    explicit Image(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(file.tellg());
        if (size <= 0 || size > UINT32_MAX) throw std::runtime_error("unreadable fixture");
        contents.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(contents.data()), size);
        if (!file) throw std::runtime_error("incomplete fixture");
    }
    Bytes view() const { return {contents.data(), static_cast<Index>(contents.size())}; }
};

int run(const std::filesystem::path& fx, const char* app, const char* lib) {
    const metadata::CliImage caller(Image{app}.view());
    const metadata::CliImage library(Image{lib}.view());
    const loader::FrameworkInput core(Image{fx / "System.Private.CoreLib.dll"}.view(), "win-x64");
    const loader::FrameworkInput runtime(Image{fx / "System.Runtime.dll"}.view(), "win-x64");
    const types::BindingScope scope({&caller, &library, &core.image(), &runtime.image()}, {&core, &runtime});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    bool passed = true;
    for (const auto name : {"Caller", "Choice", "Array", "Field", "Hidden", "Project", "Mixed",
                            "Receiver", "LocalRead", "Reassign", "Interior", "Updated",
                            "Wrap", "Slice", "Split", "Conditional", "Detached", "Maybe"}) {
        try {
            const auto method = table.entry({0, caller.resolve_i32("Nova.Tests.BorrowCases", name, "i32(i32)")});
            const auto plan = prepare::plan_managed(table, method);
            bool crossed = false;
            for (const auto& item : plan.methods) crossed |= item.definition.image == 1;
            if (!crossed) throw std::runtime_error("missing cross-assembly call");
            const auto program = runtime::compile_calls(plan, state);
            for (std::int32_t x : {-17, 0, 6, 15}) {
                interp::Execution execution{1000};
                runtime::CallStatus status;
                const auto value = runtime::invoke_calls(program, state, &x, 1, execution, {}, &status, &services);
                if (!status.stress_collections || status.faulted || !execution.executed) {
                    throw std::runtime_error("missing stress collection or bad execution");
                }
                std::printf("%s,%d,%d\n", name, x, value);
            }
        } catch (const Failure& failure) {
            std::fprintf(stderr, "%s token %08x IL %04x %s\n", name, failure.token,
                         failure.il_offset, failure.reason);
            passed = false;
        }
    }
    // Forwarded and Wrap behave alike on the reference runtime. A new
    // call inside the constructor cannot inherit Wrap's lifetime proof.
    const auto forwarded = table.entry({0, caller.resolve_i32("Nova.Tests.BorrowCases", "Forwarded", "i32(i32)")});
    try {
        (void)prepare::plan_managed(table, forwarded);
        throw std::runtime_error("missing rejection of unproved constructor input");
    } catch (const Failure& failure) {
        if (failure.code != Error::Unsupported || failure.image_index != 1 || failure.steps ||
            std::string(failure.reason) != "Unverified borrowed constructor") throw;
        std::fprintf(stderr, "Forwarded token %08x IL %04x %s (expected)\n",
                     failure.token, failure.il_offset, failure.reason);
    }
    return passed ? 0 : 1;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 4) return run(argv[1], argv[2], argv[3]);
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "%s\n", failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
