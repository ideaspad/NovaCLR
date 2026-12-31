// Independent native trace of the same managed planner and driver as the C ABI.
// Read only requests. Comparison with Microsoft output is external.
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using Index = std::uint32_t;

struct Input {
    std::vector<std::uint8_t> storage;
    explicit Input(const char* path) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        const std::streamoff length = f.tellg();
        if (length <= 0 || length > UINT32_MAX) throw std::runtime_error("input size");
        storage.resize(static_cast<std::size_t>(length));
        f.seekg(0);
        if (!f.read(reinterpret_cast<char*>(storage.data()), length)) throw std::runtime_error("read failed");
    }
    Bytes bytes() const { return {storage.data(), static_cast<Index>(storage.size())}; }
};

struct Event { Index method, pc, il; };
using Counts = std::map<std::pair<Index, unsigned>, std::uint64_t>;

struct History {
    std::array<Event, 4096> events;
    Index count = 0;

    static void observe(void* user, Index method, Index pc, Index il) noexcept {
        auto& self = *static_cast<History*>(user);
        if (self.count < self.events.size()) self.events[self.count] = {method, pc, il};
        ++self.count;
    }

    void save(const runtime::CallProgram& program, const types::BindingScope& scope, Index request,
              std::ostream& trace, Counts& counts) const {
        if (count > events.size()) throw std::runtime_error("trace overflow");
        std::map<Index, Bytes> bodies;
        for (Index i = 0; i < count; ++i) {
            const auto& event = events[i];
            const auto& method = program.method(event.method);
            if (!bodies.count(event.method)) {
                bodies.emplace(event.method, scope.image(method.image).body(method.token).il);
            }
            const auto body = bodies.at(event.method);
            if (event.il >= body.size || event.pc >= method.code.il_offsets.size() ||
                method.code.il_offsets[event.pc] != event.il) throw std::runtime_error("trace position");
            Index cil = body.data[event.il];
            if (cil == 0xfe) {
                if (event.il + 1 >= body.size) throw std::runtime_error("short extended opcode");
                cil = 0xfe00u | body.data[event.il + 1];
            }
            const auto op = static_cast<unsigned>(interp::decode(method.code, event.pc).op);
            ++counts[{cil, op}];
            trace << request << ',' << i << ',' << method.image << ',' << std::hex << method.token
                  << ',' << event.il << ',' << cil << ',' << std::dec << event.pc << ','
                  << op << '\n';
        }
    }
};

int run(const char* path, const char* type) {
    using loader::FrameworkInput;
    const metadata::CliImage dll(Input(path).bytes());
    const FrameworkInput core(Input("System.Private.CoreLib.dll").bytes(), "win-x64");
    const FrameworkInput runtime_pack(Input("System.Runtime.dll").bytes(), "win-x64");
    const FrameworkInput collections(Input("System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&dll, &core.image(), &runtime_pack.image(), &collections.image()},
                                    {&core, &runtime_pack, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    std::map<Index, runtime::CallProgram> programs;
    std::ifstream requests("requests.txt");
    std::ofstream trace("instructions.csv");
    std::ofstream events("events.csv");
    events << "request,handlers,cleanups,steps\n";
    Counts counts;
    trace << "request,step,image,token_hex,il_hex,cil_hex,pc,op\n";
    Index number = 0, rejected = 0;
    std::string name, input, last_failure;
    while (requests >> name >> input) {
        ++number;
        const bool no_args = input == "-";
        const std::int32_t value = no_args ? 0 : std::stoi(input);
        const char* stage = "resolve";
        try {
            const auto token = dll.resolve_i32(type, name, no_args ? "i32()" : "i32(i32)");
            stage = "prepare";
            if (!programs.count(token)) {
                const auto plan = prepare::plan_managed(table, table.entry({0, token}));
                stage = "compile";
                programs.emplace(token, runtime::compile_calls(plan, statics));
            }
            const auto& program = programs.at(token);
            stage = "execute";
            interp::Execution execution{1000000};
            History history;
            execution.method_trace = History::observe;
            execution.user = &history;
            runtime::CallStatus report;
            std::int32_t result = 0;
            try {
                result = runtime::invoke_calls(program, statics, no_args ? nullptr : &value, no_args ? 0u : 1u,
                                                execution, {}, &report, &services);
            } catch (...) {
                history.save(program, scope, number, trace, counts);
                throw;
            }
            if (!history.count || history.count != execution.executed || report.faulted ||
                !report.interpreted_entries || report.compiled_entries) throw std::runtime_error("unconfirmed route");
            history.save(program, scope, number, trace, counts);
            events << number << ',' << report.handlers << ',' << report.cleanups << ','
                   << execution.executed << '\n';
            std::cout << name << ',' << input << ',' << result << '\n';
        } catch (const Failure& f) {
            if (last_failure != name) {
                last_failure = name;
                std::cerr << name << '(' << input << ") stage=" << stage << " image=" << f.image_index
                          << " token=" << std::hex << f.token << " il=" << f.il_offset << std::dec
                          << " steps=" << f.steps << " reason=" << f.reason << '\n';
            }
            ++rejected;
            std::cout << name << ',' << input << ",rejected\n";
            if (std::string_view(stage) == "execute") break;
        }
    }
    trace.close();
    events.close();
    std::ofstream summary("coverage.csv");
    summary << "cil_hex,op,executed\n";
    for (const auto& row : counts) {
        summary << std::hex << row.first.first << ',' << std::dec << row.first.second << ','
                << row.second << '\n';
    }
    summary.close();
    if (!number || requests.bad() || !trace || !summary || !events) throw std::runtime_error("invalid trace I/O");
    return rejected ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        return run(argv[1], argv[2]);
    } catch (const novaclr::Failure& f) {
        std::cerr << "setup: " << f.reason << '\n';
    } catch (const std::exception& e) {
        std::cerr << "trace: " << e.what() << '\n';
    }
    return 2;
}
