#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "prepare/write_analysis.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using Path = std::filesystem::path;

#define CHECK(test) do { if (!(test)) throw __LINE__; } while (false)

struct File {
    std::vector<std::uint8_t> bytes;
    explicit File(const Path& path) {
        std::ifstream file(path, std::ios::binary);
        CHECK(file.good());
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    }
    Bytes view() const { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }
};

void check_fields(types::InstantiationTable& table, types::LayoutTable& layouts,
                  types::MethodId entry, Bytes body) {
    for (const auto& ins : il::decode(body)) {
        if (ins.code != il::Code::Call) continue;
        const auto target = table.bind_method(entry, ins.operand);
        prepare::detail::WriteAnalysis analysis;
        std::uint32_t remaining = 100000;
        const auto* summary = analysis.query(table, layouts, entry, target, ins.il_offset, remaining);
        CHECK(summary && summary->complete && summary->reach_normal && summary->arguments.size() == 2);
        const auto& arg = summary->arguments.front();
        CHECK(arg.consistent() && !arg.read_before_write && !arg.may_escape);
        CHECK(arg.fields.count == 3 && arg.fields.required == 0);
        CHECK(arg.fields.guaranteed == 7 && arg.fields.possible == 7);
        CHECK(arg.fields.padded && !arg.must_write_normal && !summary->permits(0));
        return;
    }
    CHECK(false);
}

void run(const metadata::CliImage& app, const metadata::CliImage& dependency,
         const loader::FrameworkInput& core, const loader::FrameworkInput& runtime_pack, bool reference) {
    const types::BindingScope scope({&app, &dependency, &core.image(), &runtime_pack.image()},
                                    {&core, &runtime_pack});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    for (std::string_view name : {"Spread", "Closed", "Incomplete", "ReadsFirst", "Reentrant",
                                  "ReadSecond", "ReadWhole",
                                  "Fields", "Disjoint", "Early", "Handles", "Filtered", "Protected",
                                  "Cleanup", "MissedCatch", "FirstFilter", "FirstCleanup",
                                  "Joined", "Reverse", "MissingPart", "SamePart", "PriorRead", "NestedFields",
                                  "Named", "Grade", "Adjust", "Rebind", "Omit", "Premature"}) {
        const auto token = app.resolve_i32("Evidence.Consumer", name, "i32(i32)");
        const auto body = app.body(token);
        CHECK(!body.init_locals && body.local_signature);
        const auto entry = table.entry({0, token});
        if (name == "NestedFields") check_fields(table, layouts, entry, body.il);
        const bool negative = !reference &&
            (name == "Incomplete" || name == "ReadsFirst" || name == "Reentrant" ||
             name == "Disjoint" || name == "Early" || name == "MissedCatch" ||
             name == "FirstFilter" || name == "FirstCleanup" ||
             name == "ReadSecond" || name == "ReadWhole" || name == "PriorRead" ||
             name == "Omit" || name == "Premature");
        if (negative) {
            std::uint32_t site = unknown_offset;
            const auto opcode = name == "ReadSecond" ? il::Code::Ldfld
                              : name == "ReadWhole" ? il::Code::Ldloc : il::Code::Call;
            for (const auto& instruction : il::decode(body.il)) {
                if (instruction.code == opcode) {
                    site = instruction.il_offset;
                    break;
                }
            }
            CHECK(site != unknown_offset);
            try {
                prepare::plan_managed(table, entry);
                CHECK(false);
            } catch (const Failure& error) {
                std::printf("%s: cold rejection at IL %u, %s\n", name.data(), error.il_offset, error.reason);
                CHECK(error.code == Error::Unsupported && error.il_offset == site);
                const auto reason = name == "ReadSecond" ? "Unproven local field initialization"
                                  : name == "ReadWhole" ? "Unproven local initialization"
                                  : "Uninitialized local address escapes";
                CHECK(std::string_view(error.reason) == reason);
            }
            continue;
        }
        const auto plan = prepare::plan_managed(table, entry);
        const auto calls = runtime::compile_calls(plan, state);
        for (std::int32_t n : {-8, 0, 11}) {
            const auto expected = name == "Spread" ? (n < 0 ? 7 * (n + 5) - (n - 1) : 20 * (n + 2))
                                : name == "Handles" ? 7 * (n < 0 ? n - 2 : n == 0 ? 10 : n + 1) + n + 3
                                : name == "Filtered" ? (n < 0 ? n - 3 : n + 1)
                                : name == "Protected" ? 2 * n + (n < 0 ? -2 : 5)
                                : name == "Cleanup" ? 2 - 2 * n
                                : name == "Joined" ? 2 * n + (n < 0 ? 0 : 7)
                                : name == "Reverse" ? 2 * n + 4
                                : name == "NestedFields" ? 3 * n + 5
                                : name == "ReadSecond" || (name == "SamePart" && !reference) ? n + 1
                                : name == "Named" ? n + 1
                                : name == "Grade" ? static_cast<std::uint8_t>(n)
                                : name == "Adjust" ? (n + 1) * 3
                                : name == "Rebind" || name == "Omit" || name == "Premature" ? 2 * n + 2
                                : name == "Closed" ? n + 9 : name == "Fields" ? 2 * n + 1 : n;
            interp::Execution execution{100000};
            runtime::CallStatus status{};
            const auto result = runtime::invoke_calls(calls, state, &n, 1, execution, {}, &status, &services);
            CHECK(result == expected);
            if (name == "MissingPart" || name == "SamePart" ||
                name == "Handles" || name == "Filtered" || name == "Protected" ||
                name == "Cleanup" || name == "Joined" || name == "Reverse" || name == "NestedFields" ||
                name == "Named" || name == "Grade" || name == "Adjust" || name == "Rebind") {
                std::printf("%s,%s,%d,%d\n", reference ? "ref" : "impl", name.data(), n,
                            static_cast<int>(result));
            }
            if (name == "Fields" || name == "Protected" || name == "Joined" ||
                name == "Reverse" || name == "NestedFields") {
                CHECK(status.collection_calls == 2 && status.stress_collections);
            }
            if (name == "Named") CHECK(status.collection_calls == 1 && status.stress_collections);
            if (name == "Cleanup") CHECK(status.collection_calls == (n ? 1u : 0u));
        }
        std::printf("%s: three executions passed\n", name.data());
    }
}

void fixture(const Path& directory, const Path& framework) {
    const File app(directory / "Consumer.dll");
    const File ref(directory / "ref" / "Supplier.dll");
    const File impl(directory / "impl" / "Supplier.dll");
    const File core_file(framework / "System.Private.CoreLib.dll");
    const File runtime_file(framework / "System.Runtime.dll");
    const metadata::CliImage image(app.view()), good(ref.view()), bad(impl.view());
    const loader::FrameworkInput core(core_file.view(), "win-x64");
    const loader::FrameworkInput rt(runtime_file.view(), "win-x64");
    run(image, good, core, rt, true);
    run(image, bad, core, rt, false);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3);
        fixture(argv[1], argv[2]);
        return 0;
    } catch (int line) {
        std::fprintf(stderr, "write application assertion at line %d\n", line);
    } catch (const novaclr::Failure& error) {
        std::fprintf(stderr, "%s at token 0x%08X IL %u\n", error.reason, error.token, error.il_offset);
    }
    return 1;
}
