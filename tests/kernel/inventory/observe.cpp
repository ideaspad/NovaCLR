// Test-only observer. Link the exact installed library, never a rebuilt VM.
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#ifdef NCR_TEST_STATIC
#include "runtime/static_binding.h"
#endif
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using Id = std::uint32_t;
using Count = std::uint64_t;
using Code = il::Code;

void check(bool ok, const char* detail) {
    if (!ok) throw std::runtime_error(detail);
}

struct Image {
    std::vector<std::uint8_t> data;

    explicit Image(const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(input.tellg());
        check(size > 0 && size <= UINT32_MAX, "invalid image size");
        data.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(data.data()), size);
        check(input.good(), "short read");
    }

    Bytes bytes() const { return {data.data(), static_cast<Id>(data.size())}; }
};

struct Event {
    Id method, pc, il;
    Count interpreted, compiled, filters, collections, polls;
};

struct Trace {
    runtime::CallStatus status;
    std::vector<Event> events;
    explicit Trace(std::size_t limit) { events.reserve(limit); }

    static void capture(void* user, Id method, Id pc, Id il) noexcept {
        auto& self = *static_cast<Trace*>(user);
        const auto& s = self.status;
        if (self.events.size() < self.events.capacity()) {
            self.events.push_back({method, pc, il, s.interpreted_entries, s.compiled_entries,
                                   s.filters, s.collection_calls, s.gc_polls});
        }
    }
};

bool is_call(Code op) {
    return op == Code::Call || op == Code::Callvirt || op == Code::Newobj;
}

// Retain closed shapes in the raw evidence. IDs alone have no meaning outside
// one preparation. Physical image indices are resolved to pinned hashes offline.
std::string type_key(const types::InstantiationTable& table, Id id) {
    const auto& type = table.type(id);
    std::string key = std::to_string(type.definition.image) + ":" + std::to_string(type.definition.token)
                    + ":" + std::to_string(type.element) + "[";
    for (auto arg : type.arguments) key += type_key(table, arg) + ";";
    return key + "]";
}

std::string method_key(const types::InstantiationTable& table, Id id) {
    const auto& method = table.method(id);
    std::string key = type_key(table, method.owner) + "<";
    for (auto arg : method.arguments) key += type_key(table, arg) + ";";
    return key + ">";
}

void emit(const runtime::CallProgram& program, types::InstantiationTable& table, const Trace& trace) {
    std::map<Id, std::map<Id, il::Decoded>> bodies;
    std::cout << "step,id,image,token,pc,il,entry,backend,cil,operand,op,next,symbol,service,"
                 "target_image,target_token,closed,target_closed,icount,ccount,filters,collections,polls\n";
    Count entries = 0;
    for (std::size_t i = 0; i < trace.events.size(); ++i) {
        const auto& e = trace.events[i];
        const auto& method = program.method(e.method);
        check(method.code.il_offsets.at(e.pc) == e.il, "reverse IL mismatch");
        const auto& def = table.method(e.method).definition;
        check(def.image == method.image && def.token == method.token, "wrong closed method");
        auto& body = bodies[e.method];
        if (body.empty()) {
            const auto source = table.scope().image(method.image).body(method.token);
            for (const auto& ins : il::decode(source.il)) body.emplace(ins.il_offset, ins);
        }
        const auto& raw = body.at(e.il);
        const auto ins = interp::decode(method.code, e.pc);
        const auto count = e.interpreted + e.compiled;
        check(count == entries || count == entries + 1, "missing frame event");
        const bool entry = count != entries;
        entries = count;
        Id service = 0, symbol = 0;
        types::Definition target{};
        std::string closure = "-";
        const char* op = "slot";
        if (ins.op == ir::Op::Managed) {
            const auto& site = method.code.sites.at(ins.y);
            check(site.il_offset == e.il, "site mismatch");
            service = site.binding.service;
            symbol = site.binding.symbol;
            op = "managed";
        } else if (ins.op == ir::Op::Nop) {
            op = "nop";
        } else if (ins.op == ir::Op::ConstI32) {
            op = "const";
        }
        // Resolve the original use after execution. Projections can carry a
        // FieldId, and type-query folding can remove a call site altogether.
        if (is_call(raw.code)) {
            const auto id = table.bind_method(e.method, raw.operand);
            target = table.method(id).definition;
            closure = method_key(table, id);
            if (service) check(symbol == id, "service identity mismatch");
        } else if (service && (raw.code == Code::Ldfld || raw.code == Code::Ldflda)) {
            const auto id = table.bind_field(e.method, raw.operand);
            check(symbol == id, "projection identity mismatch");
            target = table.field(id).definition;
            closure = type_key(table, table.field(id).owner);
        }
        std::cout << i + 1 << ',' << e.method << ',' << method.image << ',' << method.token << ','
                  << e.pc << ',' << e.il << ',' << entry << ',' << (method.compiled ? "aot" : "interp")
                  << ',' << static_cast<Id>(raw.code) << ',' << raw.operand << ',' << op << ',' << ins.next
                  << ',' << symbol << ',' << service << ',' << target.image << ',' << target.token
                  << ',' << method_key(table, e.method) << ',' << closure << ',' << e.interpreted
                  << ',' << e.compiled << ',' << e.filters << ',' << e.collections << ',' << e.polls << '\n';
    }
    check(entries == trace.status.interpreted_entries + trace.status.compiled_entries, "frame count mismatch");
}

void run(const std::filesystem::path& path, const std::filesystem::path& fx,
         const char* type, const char* name, std::int32_t arg) {
    const metadata::CliImage app(Image(path).bytes());
    const loader::FrameworkInput core(Image(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const loader::FrameworkInput runtime(Image(fx / "System.Runtime.dll").bytes(), "win-x64");
    const loader::FrameworkInput collections(Image(fx / "System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&app, &core.image(), &runtime.image(), &collections.image()},
                                     {&core, &runtime, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto token = app.resolve_i32(type, name, "i32(i32)");
#ifdef NCR_TEST_STATIC
    const auto program = runtime::bind_static(table, statics, 1);
    check(program.entry().image == 0 && program.entry().token == token, "mixed root mismatch");
#else
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    const auto program = runtime::compile_calls(plan, statics);
#endif
    constexpr Id limit = 262144;
    Trace trace(limit);
    interp::Execution execution{limit};
    execution.user = &trace;
    execution.method_trace = Trace::capture;
    const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &trace.status, &services);
    const auto& s = trace.status;
    check(!s.faulted && execution.executed == trace.events.size(), "incomplete trace");
    emit(program, table, trace);
    std::cerr << result << ',' << token << ',' << execution.executed << ',' << s.interpreted_entries
              << ',' << s.compiled_entries << ',' << s.filters << ',' << s.collection_calls
              << ',' << s.gc_polls << '\n';
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 6, "observe application.dll framework type method int32");
        const std::string arg(argv[5]);
        std::int32_t value{};
        const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), value);
        check(parsed.ec == std::errc{} && parsed.ptr == arg.data() + arg.size(), "bad argument");
        run(argv[1], argv[2], argv[3], argv[4], value);
        return 0;
    } catch (const novaclr::Failure& f) {
        std::cerr << "rejected," << static_cast<unsigned>(f.code) << ',' << f.image_index << ','
                  << f.token << ',' << f.il_offset << ',' << f.steps << ',' << f.reason << '\n';
        return 3;
    } catch (const std::exception& f) {
        std::cerr << f.what() << '\n';
        return 1;
    }
}
