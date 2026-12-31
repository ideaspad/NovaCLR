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
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#if !defined(_WIN32) || !defined(_M_X64) || defined(_M_ARM64EC)
#error TEST-051 requires a Windows x64 candidate
#endif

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

struct Events {
    std::vector<std::pair<Index, Index>> pairs;
    static constexpr Index limit = 50000;
    Events() { pairs.reserve(limit); }
    static void record(void* context, Index id, Index, Index offset) noexcept {
        auto& events = static_cast<Events*>(context)->pairs;
        if (events.size() < limit) {
            events.emplace_back(id, offset);
        }
    }
};

const char* reason(Error status) {
    switch (status) {
        case Error::Unsupported: return "Unsupported";
        case Error::BadImage: return "BadImage";
        case Error::ResolutionFailed: return "ResolutionFailed";
        case Error::ManagedException: return "ManagedException";
        case Error::LimitExceeded: return "LimitExceeded";
        default: throw std::runtime_error("unexpected VM failure");
    }
}

// Probe the isolated signatures without supplying forged VM values. No
// method prepared here may contribute an execution event or a result.
void isolate(const types::BindingScope& scope) {
    std::ifstream commands("isolated.txt");
    std::string name;
    Index token = 0;
    while (commands >> name >> token) {
        require(scope.image(0).method(token).name == name, "isolated token mismatch");
        const char* stage = "bind";
        try {
            types::InstantiationTable table(scope);
            const auto entry = table.entry({0, token});
            stage = "prepare";
            const auto plan = prepare::plan_managed(table, entry);
            vm::StaticState statics;
            stage = "encode";
            runtime::compile_calls(plan, statics);
            std::printf("isolated\t%s\t%u\tencoded\n", name.c_str(), token);
        } catch (const Failure& f) {
            require(f.steps == 0, "isolated signature ran code");
            std::printf("isolated\t%s\t%u\t%s\t%s\t%u\t%u\t%u\t%s\n", name.c_str(), token, stage,
                        reason(f.code), f.image_index, f.token, f.il_offset, f.reason);
        }
    }
    require(commands.eof(), "invalid isolated input");
}

void run(const types::BindingScope& scope, const std::string& name, const std::string& method,
         const char* type, std::int32_t arg) {
    const auto token = scope.image(0).resolve_i32(type, method, "i32(i32)");
    const char* stage = "bind";
    Events events;
    interp::Execution execution{Events::limit};
    execution.method_trace = Events::record;
    execution.user = &events;
    try {
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::StaticState statics;
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        const auto entry = table.entry({0, token});
        stage = "prepare";
        const auto plan = prepare::plan_managed(table, entry);
        for (const auto& target : plan.methods) {
            const auto body = scope.image(target.definition.image).body(target.definition.token);
            std::printf("method\t%s\t%u\t%u\t%u\t", name.c_str(), target.id,
                        target.definition.image, target.definition.token);
            for (Index i = 0; i < body.il.size; ++i) {
                std::printf("%02X", static_cast<unsigned>(body.il.data[i]));
            }
            std::putchar('\t');
            for (const auto& site : target.checked.instructions) {
                // Preserve rewrites separately from the metered source position.
                const char kind = site.op == ir::Op::Nop ? 'N' : site.op == ir::Op::ConstI32 ? 'I' :
                                  site.op == ir::Op::Br ? 'B' : 'R';
                std::printf("%u:%c,", site.il_offset, kind);
            }
            std::putchar('\n');
        }
        stage = "encode";
        const auto program = runtime::compile_calls(plan, statics);
        stage = "execute";
        runtime::CallStatus status;
        const auto value = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &status, &services);
        require(!status.faulted && status.compiled_entries == 0 && status.interpreted_entries > 0,
                "unexpected execution backend");
        require(execution.executed == events.pairs.size(), "incomplete trace");
        if (status.collection_calls) {
            std::printf("collections\t%s\t%llu\t%u\t%u\n", name.c_str(),
                        static_cast<unsigned long long>(status.collection_calls),
                        static_cast<Index>(status.wrote_statics), static_cast<Index>(status.wrote_heap));
        }
        if (status.peak_localloc_bytes) {
            std::printf("local-bytes\t%s\t%u\n", name.c_str(), status.peak_localloc_bytes);
        }
        if (status.jumps || status.tail_calls || status.breaks) {
            std::printf("transfers\t%s\t%llu\t%llu\t%llu\t%u\n", name.c_str(),
                        static_cast<unsigned long long>(status.jumps),
                        static_cast<unsigned long long>(status.tail_calls),
                        static_cast<unsigned long long>(status.breaks), status.peak_depth);
        }
        std::printf("return\t%s\t%u\t%d\t%llu\t", name.c_str(), token, value,
                    static_cast<unsigned long long>(execution.executed));
        for (auto pair : events.pairs) {
            std::printf("%u:%u,", pair.first, pair.second);
        }
        std::putchar('\n');
    } catch (const Failure& f) {
        require(stage == std::string("execute") || (events.pairs.empty() && execution.executed == 0),
                "preflight executed code");
        std::printf("reject\t%s\t%u\t%s\t%s\t%u\t%u\t%u\t%u\t%llu\t%s\n", name.c_str(), token,
                    stage, reason(f.code), f.image_index, f.token, f.il_offset, f.file_offset,
                    static_cast<unsigned long long>(execution.executed), f.reason);
    }
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        require(argc == 3, "expected KernelCases and framework paths");
        const std::filesystem::path framework(argv[2]);
        const loader::FrameworkInput core(Input(framework / L"System.Private.CoreLib.dll").bytes(), "win-x64");
        const loader::FrameworkInput runtime(Input(framework / L"System.Runtime.dll").bytes(), "win-x64");
        const loader::FrameworkInput collections(Input(framework / L"System.Collections.dll").bytes(), "win-x64");
        const metadata::CliImage cases(Input{argv[1]}.bytes());
        const metadata::CliImage probes(Input{"Coverage.dll"}.bytes());
        const auto suite = [&](const metadata::CliImage& image, const char* type, const char* filename) {
            const types::BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image()},
                                            {&core, &runtime, &collections});
            if (&image == &probes) {
                isolate(scope);
            }
            std::ifstream commands(filename);
            std::string name, method;
            std::int32_t arg = 0;
            while (commands >> name >> method >> arg) {
                run(scope, name, method, type, arg);
            }
            require(commands.eof(), "invalid input list");
        };
        suite(cases, "Nova.Tests.KernelCases", "original.txt");
        suite(probes, "Coverage.Probes", "generated.txt");
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "unexpected image or entry rejection: %s at %u token %08X\n",
                     f.reason, f.file_offset, f.token);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "probe: %s\n", e.what());
    }
    return 2;
}
