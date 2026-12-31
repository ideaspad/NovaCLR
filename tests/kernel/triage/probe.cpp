// Native diagnostic driver, deliberately separate from installed C ABI tests.
// No planner retry, fallback, or managed reference runner in this executable.
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_signature.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using Index = std::uint32_t;
using Path = std::filesystem::path;

struct Case {
    const char* group;
    Index image;
    const char* method;
    std::int32_t input, expected;
};

// Indexes refer only to this probe's explicit directory. Expectations are
// independent of the plan and checked against the original C# oracle inputs.
constexpr Case cases[] = {
    {"R3", 0, "Interior", 37, 37}, {"R3", 4, "Spacing", 8, 91},
    {"R3", 4, "Spacing", -3, -30}, {"R3", 4, "Nested", 12, 31},
    {"R3", 4, "Nested", -3, 1}, {"R3", 4, "Snapshot", 8, 61},
    {"R3", 4, "Snapshot", -3, 50},
    {"R4", 0, "Unwind", 1, 13}, {"R4", 0, "Unwind", INT32_MAX, 51},
    {"R4", 4, "Alternate", 6, 2333}, {"R4", 4, "Alternate", -3, 1334},
    {"R4", 4, "Search", 3, 17}, {"R4", 4, "Search", INT32_MAX, 123},
    {"R4", 4, "Search", -2, 12},
    {"R5", 0, "Fill", 41, 42}, {"R5", 0, "Dispatch", 7, 8},
    {"R5", 4, "Range", 8, 30}, {"R5", 4, "Range", -3, 19},
    {"R5", 4, "Walk", 4, 272}, {"R5", 4, "Walk", -3, 202}
};

struct Input {
    std::vector<std::uint8_t> storage;

    explicit Input(const Path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        if (size <= 0 || size > UINT32_MAX) throw std::runtime_error("Invalid input size");
        storage.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(storage.data()), size)) throw std::runtime_error("Input read failed");
    }
    Bytes bytes() const { return {storage.data(), static_cast<Index>(storage.size())}; }
};

std::string hex(Index value) {
    if (value == unknown_offset) return "?";
    std::ostringstream out;
    out << std::hex << std::setw(8) << std::setfill('0') << value;
    return out.str();
}

const char* category(Error code) {
    switch (code) {
        case Error::BadArgument: return "BadArgument";
        case Error::StaleHandle: return "StaleHandle";
        case Error::WrongState: return "WrongState";
        case Error::BadImage: return "BadImage";
        case Error::ResolutionFailed: return "ResolutionFailed";
        case Error::Unsupported: return "Unsupported";
        case Error::LimitExceeded: return "LimitExceeded";
        case Error::OutOfMemory: return "OutOfMemory";
        case Error::InternalError: return "InternalError";
        case Error::ManagedException: return "ManagedException";
    }
    return "Unknown";
}

// Show the recorded declaration, never attempt to resolve a second target.
// A TypeSpec, MemberRef or MethodSpec is local to its *referencing* image.
std::string declaration(const metadata::CliImage& image, Index token, unsigned depth = 0) {
    using namespace metadata;
    const auto& t = image.tables();
    if (!token || depth >= 6) return hex(token);
    const auto name = [&](Index column) { return std::string(t.string(t.column(token, column))); };
    const auto owner = [&](Index parent) { return declaration(image, parent, depth + 1); };
    switch (token >> 24) {
        case 1: case 2:
            return (name(2).empty() ? "" : name(2) + ".") + name(1);
        case 4:
            return name(1);
        case 6: {
            const auto m = image.method(token);
            return owner(m.owner) + "::" + std::string(m.name);
        }
        case 10: {
            const auto parent = t.column(token, 0);
            constexpr Index tags[]{2, 1, 26, 6, 27};
            const auto tag = parent & 7;
            if (tag >= 5) return hex(token);
            return owner((tags[tag] << 24) | (parent >> 3)) + "::" + name(1);
        }
        case 27: {
            const auto sig = parse_signature(t.blob(t.column(token, 0)), SignatureKind::TypeSpec);
            return sig.return_type.token ? owner(sig.return_type.token) + "@" + hex(token) : hex(token);
        }
        case 43: {
            const auto coded = t.column(token, 0);
            return owner(((coded & 1) ? 0x0a000000u : 0x06000000u) | (coded >> 1));
        }
        default: return hex(token);
    }
}

bool carries_token(il::Code code) {
    using C = il::Code;
    switch (code) {
        case C::Call: case C::Callvirt: case C::Newobj: case C::Ldftn: case C::Ldvirtftn:
        case C::Ldfld: case C::Ldflda: case C::Stfld: case C::Ldsfld: case C::Ldsflda: case C::Stsfld:
        case C::Ldtoken: case C::Ldobj: case C::Stobj: case C::Initobj: case C::Cpobj:
        case C::Newarr: case C::Ldelema: case C::Stelem: case C::Ldelem: case C::Box:
        case C::Unbox: case C::UnboxAny: case C::Castclass: case C::Isinst: case C::Sizeof:
            return true;
        default: return false;
    }
}

void describe(const types::BindingScope& scope, Index image_id, Index token, Index offset) {
    if (image_id == unknown_offset) return;
    try {
        const auto& image = scope.image(image_id);
        std::cout << " assembly=" << image.assembly_name();
        if (!token) return;
        std::cout << " declaration=" << declaration(image, token);
        if (offset == unknown_offset || token >> 24 != 6) return;
        const auto body = image.body(token);
        const auto code = il::decode(body.il);
        for (std::size_t i = 0; i < code.size(); ++i) {
            const auto& op = code[i];
            if (op.il_offset != offset) continue;
            std::cout << " instruction_file=" << hex(body.file_offset + offset)
                      << " canonical_opcode=" << hex(static_cast<Index>(op.code))
                      << " operand=" << hex(op.operand);
            if (carries_token(op.code)) std::cout << " dependency=" << declaration(image, op.operand);
            if (i) {
                const auto& prior = code[i - 1];
                if (carries_token(prior.code)) {
                    std::cout << " previous_linear_il=" << hex(prior.il_offset)
                              << " previous_operand=" << hex(prior.operand)
                              << " previous_declaration=" << declaration(image, prior.operand);
                }
            }
            return;
        }
        std::cout << " boundary=not-found";
    } catch (const Failure& detail) {
        // Never replace the original failure with a secondary display failure.
        std::cout << " details_unavailable=" << std::quoted(detail.reason);
    }
}

struct Trace {
    Index method = 0;
    Index offset = unknown_offset;
    std::uint64_t count = 0;

    static void observe(void* user, Index method, Index, Index offset) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        trace.method = method;
        trace.offset = offset;
        ++trace.count;
    }
};

bool probe(const types::BindingScope& scope, const Case& sample, std::string_view mode) {
    const char* stage = "resolve";
    interp::Execution execution{1000000};
    Trace trace;
    execution.user = &trace;
    execution.method_trace = Trace::observe;
    runtime::CallStatus status;
    types::InstantiationTable table(scope);
    std::cout << "case=" << sample.group << "/" << sample.method << " input=" << sample.input
              << " mode=" << mode << std::flush;
    try {
        const auto& image = scope.image(sample.image);
        const auto type = sample.image == 0 ? "Nova.Tests.KernelCases" : "Unrelated.Exercises";
        const auto token = image.resolve_i32(type, sample.method, "i32(i32)");
        std::cout << " root=" << image.assembly_name() << "/" << hex(token);
        stage = "prepare";
        const auto plan = prepare::plan_managed(table, table.entry({sample.image, token}));
        std::cout << " methods=" << plan.methods.size() << " fields=" << plan.fields.size()
                  << " types=" << plan.types.size() << " missing_bases=" << plan.missing_bases.size();
        if (mode == "plan") {
            std::cout << " status=prepared-only\n";
            return true;
        }
        stage = "compile";
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        stage = "activate";
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap, mode == "stress"};
        stage = "execute";
        const auto actual = runtime::invoke_calls(program, statics, &sample.input, 1, execution, {}, &status, &services);
        const bool matched = actual == sample.expected && !status.faulted &&
            trace.count != 0 && execution.executed == trace.count &&
            (mode == "stress") == (status.stress_collections != 0);
        std::cout << " status=" << (matched ? "matched" : "mismatch")
                  << " result=" << actual << " expected=" << sample.expected << " steps=" << execution.executed
                  << " traced=" << trace.count << " gc=" << status.collection_calls << " stress=" << status.stress_collections
                  << " filters=" << status.filters << " cleanup=" << status.cleanups
                  << " handlers=" << status.handlers << '\n';
        return matched;
    } catch (const Failure& error) {
        std::cout << " status=" << category(error.code) << " stage=" << stage
                  << " steps=" << error.steps << " image=" << hex(error.image_index)
                  << " token=" << hex(error.token) << " il=" << hex(error.il_offset)
                  << " file=" << hex(error.file_offset) << " reason=" << std::quoted(error.reason);
        describe(scope, error.image_index, error.token, error.il_offset);
        if (trace.method) {
            const auto last = table.method(trace.method).definition;
            std::cout << " last_charged=" << last.image << "/" << hex(last.token)
                      << "/" << hex(trace.offset);
        }
        std::cout << '\n';
        return false;
    }
}

int run(int argc, char** argv) {
    if (argc != 6) throw std::runtime_error("Expected KernelCases.dll Novel.dll runtime-dir All|R3|R4|R5|method plan|run|stress");
    const std::string_view group = argv[4];
    const std::string_view mode = argv[5];
    if (mode != "plan" && mode != "run" && mode != "stress") throw std::runtime_error("Invalid mode");
    const Path dir(argv[3]);
    using loader::FrameworkInput;
    using loader::FrameworkRole;
    const metadata::CliImage original(Input(argv[1]).bytes());
    const metadata::CliImage novel(Input(argv[2]).bytes());
    const FrameworkInput core(Input(dir / "System.Private.CoreLib.dll").bytes(), "win-x64", FrameworkRole::CoreLib);
    const FrameworkInput runtime(Input(dir / "System.Runtime.dll").bytes(), "win-x64", FrameworkRole::Runtime);
    const FrameworkInput collections(Input(dir / "System.Collections.dll").bytes(), "win-x64", FrameworkRole::Collections);
    const types::BindingScope scope({&original, &core.image(), &runtime.image(), &collections.image(), &novel},
                                    {&core, &runtime, &collections});
    unsigned total = 0, failed = 0;
    std::set<std::string_view> planned;
    for (const auto& sample : cases) {
        if (group != "All" && group != sample.group && group != sample.method) continue;
        if (mode == "plan" && !planned.insert(sample.method).second) continue;
        ++total;
        if (!probe(scope, sample, mode)) ++failed;
    }
    if (!total) throw std::runtime_error("Unknown group or method");
    std::cout << "mode=" << mode << " total=" << total << " failed=" << failed << '\n';
    return failed ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const novaclr::Failure& e) {
        std::cerr << "setup status=" << category(e.code) << " reason=" << e.reason
                  << " token=" << hex(e.token) << " file=" << hex(e.file_offset) << '\n';
    } catch (const std::exception& e) {
        std::cerr << "probe error: " << e.what() << '\n';
    }
    return 2;
}
