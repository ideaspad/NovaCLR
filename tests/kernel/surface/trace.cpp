// Test-only observer. Link the exact installed library, never a rebuilt VM.
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include <novaclr/api.h>
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <memory>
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
            if (service) {
                const auto kind = static_cast<bcl::net10::Service>(service);
                if (kind == bcl::net10::Service::FieldSpanData ||
                    kind == bcl::net10::Service::InitializeArrayData) {
                    check(program.field_owner(symbol) == table.field(symbol).owner,
                          "service field identity mismatch");
                } else {
                    check(symbol == id, "service identity mismatch");
                }
            }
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

NCR_Status code(Error error) {
    switch (error) {
        case Error::BadArgument: return NCR_BAD_ARGUMENT;
        case Error::StaleHandle: return NCR_STALE_HANDLE;
        case Error::WrongState: return NCR_WRONG_STATE;
        case Error::BadImage: return NCR_BAD_IMAGE;
        case Error::ResolutionFailed: return NCR_RESOLUTION_FAILED;
        case Error::Unsupported: return NCR_UNSUPPORTED;
        case Error::LimitExceeded: return NCR_LIMIT_EXCEEDED;
        case Error::OutOfMemory: return NCR_OUT_OF_MEMORY;
        case Error::ManagedException: return NCR_MANAGED_EXCEPTION;
        case Error::InternalError: return NCR_INTERNAL_ERROR;
    }
    throw std::runtime_error("unknown error");
}

struct Session {
    types::InstantiationTable table;
    types::LayoutTable layouts;
    vm::StaticState statics;
    vm::ManagedHeap heap;
    runtime::ManagedServices services;
    std::map<Id, runtime::CallProgram> programs;

    explicit Session(const types::BindingScope& scope)
        : table(scope), layouts(table), heap(table, layouts), services{table, layouts, heap} {}

    // Execution uses the same 1M-step budget and one program per successful
    // preparation. Observe after returning, with no hooks into the C host.
    bool exercise(const metadata::CliImage& app, const std::string& name, std::int32_t arg, Trace& trace) {
        constexpr Id limit = 1000000;
        trace.events.clear();
        trace.status = {};
        interp::Execution execution{limit};
        execution.user = &trace;
        execution.method_trace = Trace::capture;
        Id token = 0;
        std::int32_t result = 0;
        const runtime::CallProgram* program = nullptr;
        try {
            token = app.resolve_i32("Surface.Batch", name, "i32(i32)");
            auto found = programs.find(token);
            if (found == programs.end()) {
                const auto plan = prepare::plan_managed(table, table.entry({0, token}));
                found = programs.emplace(token, runtime::compile_calls(plan, statics)).first;
            }
            program = &found->second;
            result = runtime::invoke_calls(*program, statics, &arg, 1, execution, {}, &trace.status, &services);
        } catch (const Failure& failure) {
            // No rejected row supplies evidence of a successfully executed call.
            std::cout << "@\t" << name << '\t' << arg << '\t' << code(failure.code) << "\t0\t"
                      << token << '\t' << execution.executed << '\t' << failure.reason << '\n';
            return !trace.status.faulted && failure.code != Error::InternalError;
        }
        const auto& status = trace.status;
        check(!status.faulted && execution.executed == trace.events.size(), "trace not complete");
        emit(*program, table, trace);
        std::cout << "@\t" << name << '\t' << arg << "\t0\t" << result << '\t' << token << '\t'
                  << execution.executed << '\t' << status.interpreted_entries << '\t'
                  << status.compiled_entries << '\t' << status.filters << '\t'
                  << status.collection_calls << '\t' << status.gc_polls << '\n';
        return true;
    }
};

void batch(const char* input, const std::vector<std::string>& extra_fx) {
    const metadata::CliImage app(Image("Surface.dll").bytes());
    std::vector<std::string> names = {
        "System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"
    };
    names.insert(names.end(), extra_fx.begin(), extra_fx.end());
    std::vector<std::unique_ptr<loader::FrameworkInput>> owned;
    std::vector<const metadata::CliImage*> images = {&app};
    std::vector<const loader::FrameworkInput*> frameworks;
    owned.reserve(names.size());
    for (const auto& name : names) {
        owned.push_back(std::make_unique<loader::FrameworkInput>(Image(name).bytes(), "win-x64"));
        images.push_back(&owned.back()->image());
        frameworks.push_back(owned.back().get());
    }
    const types::BindingScope scope(images, frameworks);
    Trace trace(1000000);
    std::unique_ptr<Session> session;
    std::ifstream requests(input);
    check(requests.good(), "open requests");
    std::string name;
    std::int32_t arg;
    while (requests >> name >> arg) {
        if (!session) {
            session = std::make_unique<Session>(scope);
            std::cout << "open\n";
        }
        if (!session->exercise(app, name, arg, trace)) session.reset();
        std::cout.flush();
        check(std::cout.good(), "write trace");
    }
    check(requests.eof(), "read requests");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        std::ios::sync_with_stdio(false);
        check(argc >= 2 && argc <= 10, "supply request file");
        std::vector<std::string> extra_fx;
        for (int i = 2; i < argc; ++i) extra_fx.emplace_back(argv[i]);
        batch(argv[1], extra_fx);
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::cerr << "observer error " << failure.reason << " token=" << failure.token << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
