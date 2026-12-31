#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace novaclr;
using Index = std::uint32_t;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

struct Input {
    std::vector<std::uint8_t> data;
    explicit Input(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        require(size > 0 && size <= UINT32_MAX, "invalid image size");
        data.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(data.data()), size);
        require(file.good(), "image read failed");
    }
    Bytes bytes() const { return {data.data(), static_cast<Index>(data.size())}; }
};

struct Trace {
    std::vector<std::pair<Index, Index>> events;
    std::map<Index, types::Definition> methods;
    static void observe(void* context, Index method, Index, Index offset) noexcept {
        auto& self = *static_cast<Trace*>(context);
        if (self.events.size() < self.events.capacity()) {
            self.events.emplace_back(method, offset);
        }
    }
};

const char* error_name(Error code) {
    switch (code) {
        case Error::Unsupported: return "Unsupported";
        case Error::BadImage: return "BadImage";
        case Error::LimitExceeded: return "LimitExceeded";
        case Error::ResolutionFailed: return "ResolutionFailed";
        default: throw std::runtime_error("unexpected VM failure");
    }
}

void run(const types::BindingScope& scope, const std::string& name, const std::string& method,
         std::int32_t arg, Index depth, Index budget, bool collect) {
    const auto token = scope.image(0).resolve_i32("Coverage.Probes", method, "i32(i32)");
    Trace trace;
    trace.events.reserve(budget);
    interp::Execution execution{budget};
    execution.method_trace = Trace::observe;
    execution.user = &trace;
    runtime::CallLimits limits;
    limits.max_depth = depth;
    runtime::CallStatus status;
    const char* stage = "prepare";
    const char* reason = "";
    std::string value;
    Index failed = 0, offset = unknown_offset, image = unknown_offset;
    try {
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::StaticState statics;
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        services.collect_at_stops = collect;
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        for (const auto& item : plan.methods) {
            trace.methods.emplace(item.id, item.definition);
        }
        stage = "encode";
        const auto program = runtime::compile_calls(plan, statics);
        stage = "execute";
        const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, limits, &status, &services);
        require(!status.faulted && status.interpreted_entries > 0, "no interpreted result");
        require(!collect || status.stress_collections > 0, "missing requested stress collection");
        value = std::to_string(result);
        stage = "return";
    } catch (const Failure& f) {
        value = error_name(f.code);
        failed = f.token;
        offset = f.il_offset;
        image = f.image_index;
        reason = f.reason;
    }
    require(status.compiled_entries == 0 && trace.events.size() == execution.executed, "wrong trace ledger");
    std::printf("%s\t%u\t%s\t%s\t%u\t%u\t%u\t%llu\t%u\t%llu\t%llu\t%llu\t", name.c_str(), token,
                stage, value.c_str(), failed, offset, image, static_cast<unsigned long long>(execution.executed),
                status.peak_depth, static_cast<unsigned long long>(status.jumps),
                static_cast<unsigned long long>(status.tail_calls), static_cast<unsigned long long>(status.breaks));
    for (const auto& event : trace.events) {
        const auto& def = trace.methods.at(event.first);
        std::printf("%u:%u:%u,", def.image, def.token, event.second);
    }
    std::printf("\t%s\t%llu\n", reason, static_cast<unsigned long long>(status.stress_collections));
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        require(argc == 2, "expected framework path");
        const std::filesystem::path framework(argv[1]);
        const loader::FrameworkInput core(Input(framework / L"System.Private.CoreLib.dll").bytes(), "win-x64");
        const loader::FrameworkInput runtime(Input(framework / L"System.Runtime.dll").bytes(), "win-x64");
        const loader::FrameworkInput collections(Input(framework / L"System.Collections.dll").bytes(), "win-x64");
        const metadata::CliImage probes(Input{"Transfers.dll"}.bytes());
        const types::BindingScope scope({&probes, &core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        std::ifstream commands("candidate.txt");
        std::string name, method;
        std::int32_t arg = 0;
        Index depth = 0, budget = 0;
        bool collect = false;
        while (commands >> name >> method >> arg >> depth >> budget >> collect) {
            run(scope, name, method, arg, depth, budget, collect);
        }
        require(commands.eof(), "invalid test list");
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s at token %08X\n", f.reason, f.token);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 2;
}
