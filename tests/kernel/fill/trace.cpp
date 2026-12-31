#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using Id = std::uint32_t;
using bcl::net10::Service;

void require(bool test, const char* message) {
    if (!test) {
        throw std::runtime_error(message);
    }
}

struct File {
    std::vector<std::uint8_t> contents;
    explicit File(const char* name) {
        std::ifstream input(name, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(input.tellg());
        require(size > 0 && size <= UINT32_MAX, "invalid image length");
        contents.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(contents.data()), size);
        require(input.good(), "short read");
    }
    Bytes bytes() const { return {contents.data(), static_cast<Id>(contents.size())}; }
};

struct Event { Id method, pc, il; };

struct Trace {
    std::vector<Event> events;
    std::size_t count = 0;
    Trace() : events(100000) {}

    static void observe(void* user, Id method, Id pc, Id il) noexcept {
        auto& self = *static_cast<Trace*>(user);
        if (self.count < self.events.size()) {
            self.events[self.count++] = {method, pc, il};
        }
    }
};

// These method tokens and IL offsets describe the pinned win-x64 10.0.14 CoreLib only.
void inspect(const runtime::CallProgram& program, const Trace& trace,
             const types::BindingScope& scope, std::string_view name,
             const runtime::CallStatus& report) {
    const auto core = scope.core_library();
    require(core.has_value(), "missing authenticated core library");
    unsigned calls = 0, spans = 0, helpers = 0, user = 0, stores = 0, attempts = 0;
    unsigned start = 0, count = 0, data = 0, add = 0, catches = 0;
    for (std::size_t i = 0; i != trace.count; ++i) {
        const auto e = trace.events[i];
        const auto& method = program.method(e.method);
        const auto& code = method.code;
        const auto token = method.token;
        const bool framework = method.image == *core;
        require(code.il_offsets.at(e.pc) == e.il, "trace position mismatch");
        if (!e.pc) {
            std::fprintf(stderr, "enter image=%u method=%08x id=%u\n", method.image, token, e.method);
            if (framework) {
                calls += token == 0x060002bf;
                spans += token == 0x06001e85;
                helpers += token == 0x06001ebc;
            } else if (scope.image(method.image).method(token).name == "Fill") {
                ++user;
                require(bcl::net10::classify_service(scope, {method.image, token}) == Service::Managed,
                        "framework privilege granted to a user method");
            }
        }
        if (e.method == program.entry().id) {
            for (const auto& clause : method.exceptions.clauses) {
                if (clause.kind == vm::ClauseKind::Catch && clause.handler_offset == e.il) {
                    ++catches;
                }
            }
        }
        const auto ins = interp::decode(code, e.pc);
        if (ins.op != ir::Op::Managed) {
            continue;
        }
        const auto& site = code.sites.at(ins.y);
        const auto service = static_cast<Service>(site.binding.service);
        if (name == "Shadow") {
            require(service == Service::Managed, "privileged operation in ordinary user code");
        }
        if (!framework || (token != 0x060002bf && token != 0x06001e85 && token != 0x06001ebc)) {
            continue;
        }
        std::fprintf(stderr, "site token=%08x IL=%04x op=%u service=%u\n", token, e.il,
                     static_cast<Id>(site.op), site.binding.service);
        if (token == 0x060002bf) {
            start += e.il == 0x0f && service == Service::Managed;
            count += e.il == 0x1c && service == Service::Managed;
            data += e.il == 0x61 && service == Service::ArrayData;
            add += e.il == 0x68 && service == Service::AddNativeInt;
            attempts += e.il == 0x50 && site.op == ir::ManagedOp::StoreElement;
        }
        if (token == 0x06001ebc && site.op == ir::ManagedOp::StoreIndirect) {
            ++stores;
        }
    }
    std::fprintf(stderr, "calls=%u spans=%u helpers=%u user=%u stobj=%u stelem=%u "
                 "badStart=%u badCount=%u steps=%zu handlers=%llu stress=%llu\n",
                 calls, spans, helpers, user, stores, attempts, start, count, trace.count,
                 static_cast<unsigned long long>(report.handlers),
                 static_cast<unsigned long long>(report.stress_collections));
    const bool shadow = name == "Shadow";
    const unsigned expected = shadow ? 0u : name == "Zero" ? 2u : 1u;
    require(user == static_cast<unsigned>(shadow) && calls == expected, "wrong Fill identity or call count");
    require(start == unsigned(name == "BadStart") && count == unsigned(name == "BadCount"), "wrong range edge");
    const bool caught = start || count || name == "Mismatch";
    require(catches == static_cast<unsigned>(caught) && report.handlers >= catches,
            "wrong entry exception handler count");
    const unsigned path = name == "Nested" || name == "AtEnd" || name == "Empty" || name == "Zero" || name == "Exact"
                        ? expected : 0u;
    require(spans == path && helpers == path && data == path && add == path, "wrong span or primitive path");
    require(stores == (name == "Nested" ? 3u : name == "Exact" ? 2u : 0u), "wrong span store count");
    require(attempts == (name == "Covariant" ? 2u : name == "Mismatch" ? 1u : 0u),
            "wrong checked array store count");
}

void run(std::string_view name, bool stress, int argc, char** argv) {
    const metadata::CliImage cases(File("FillCases.dll").bytes());
    const loader::FrameworkInput core(File("System.Private.CoreLib.dll").bytes(), "win-x64");
    const loader::FrameworkInput rt(File("System.Runtime.dll").bytes(), "win-x64");
    const loader::FrameworkInput cols(File("System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&cases, &core.image(), &rt.image(), &cols.image()}, {&core, &rt, &cols});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto token = cases.resolve_i32("K09.Inputs", name, "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    const auto program = runtime::compile_calls(plan, state);
    std::puts("method,input,result");
    for (int i = 3; i < argc; ++i) {
        std::int32_t x = 0;
        const std::string_view text(argv[i]);
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), x);
        require(parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size(), "invalid argument");
        std::fprintf(stderr, "begin %s(%d) stress=%u\n", argv[1], x, static_cast<unsigned>(stress));
        Trace trace;
        interp::Execution execution{trace.events.size()};
        execution.user = &trace;
        execution.method_trace = Trace::observe;
        runtime::CallStatus report;
        const auto value = runtime::invoke_calls(program, state, &x, 1, execution, {}, &report, &services);
        require(!report.faulted && execution.executed == trace.count, "faulted or incomplete trace");
        require((report.stress_collections != 0) == stress, "missing or unexpected stress collection");
        inspect(program, trace, scope, name, report);
        std::printf("%s,%d,%d\n", argv[1], x, value);
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc >= 4, "trace METHOD normal|stress INPUT...");
        const std::string_view mode(argv[2]);
        require(mode == "normal" || mode == "stress", "invalid collection mode");
        run(argv[1], mode == "stress", argc, argv);
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "%s (token %08x IL %04x)\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
