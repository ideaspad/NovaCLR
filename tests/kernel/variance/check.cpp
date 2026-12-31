
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "types/assignability.h"
#include "types/dispatch_map.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;

struct File {
    std::vector<std::uint8_t> data;
    explicit File(const char* path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) throw std::runtime_error(path);
        data.assign(std::istreambuf_iterator<char>{in}, {});
    }
    Bytes view() const { return {data.data(), static_cast<std::uint32_t>(data.size())}; }
};

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

MethodId find(InstantiationTable& table, TypeId type, const char* name) {
    const auto def = table.type(type).definition;
    const auto& image = table.scope().image(def.image);
    const auto& rows = image.tables();
    const auto end = (def.token & 0xffffff) == rows.rows(2) ? rows.rows(6)+1 : rows.column(def.token+1,5);
    for (auto r = rows.column(def.token,5); r < end; ++r) {
        const auto token = 0x06000000u | r;
        if (image.method(token).name == name) return table.declared_method(type, token);
    }
    throw std::runtime_error("Missing method");
}

void slots(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto& image = scope.image(0);
    MethodId signature = 0;
    for (std::uint32_t i = 1; i <= image.tables().rows(6); ++i) {
        const auto token = 0x06000000u | i;
        if (image.method(token).name == "SlotTypes") signature = table.entry({0, token});
    }
    const auto& p = table.method(signature).parameters;
    require(p.size() == 15, "Missing explicit signature");
    const auto actual = find(table,p[2],"GetEnumerator");
    const auto requested = find(table,p[1],"GetEnumerator");
    const auto target = resolve_virtual(table,requested,p[0]);
    const auto direct = resolve_virtual(table,actual,p[0]);
    require(requested != actual && direct.method == target.method && target.explicit_implementation &&
            target.receiver == ReceiverAction::Object && table.method(target.method).owner == p[0] &&
            table.method(target.method).result == p[3] &&
            compatible(table,p[3],table.method(requested).result), "Incorrect List<T> interface target");
    std::printf("List<string> exact and variant share MethodDef %08x\n", table.method(target.method).definition.token);
    const auto deny = [&](TypeId receiver, TypeId iface, const char* name) {
        require(!can_cast(table,receiver,iface),"Invalid cast accepted");
        const auto declaration = find(table,iface,name);
        try {
            resolve_virtual(table,declaration,receiver);
        } catch (const Failure& f) {
            if (f.code == Error::ResolutionFailed) return;
            throw;
        }
        throw std::runtime_error("Invalid dispatch accepted");
    };
    deny(p[0],p[4],"Add");
    deny(p[6],p[5],"Read");
    deny(p[8],p[7],"Read");
    deny(p[10],p[9],"Read");
    deny(p[12],p[11],"Read");
    deny(p[14],p[13],"Write");
    std::puts("Six invalid interfaces rejected by casts and dispatch");
}

int run(const BindingScope& scope, const std::string& name, std::int32_t input, int expected, std::ostream& out) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus report{};
    interp::Execution ledger{1000000};
    const auto token = scope.image(0).resolve_i32("VariantCalls.Entry", name, "i32(i32)");
    bool started = false;
    out << name << '\t' << input << '\t' << expected << '\t';
    try {
        const auto plan = prepare::plan_managed(table, table.entry({0,token}));
        const auto program = runtime::compile_calls(plan,statics);
        started = true;
        const auto actual = runtime::invoke_calls(program,statics,&input,1,ledger,{},&report,&services);
        const bool ok = !report.faulted && actual == expected && report.stress_collections && ledger.executed;
        out << (ok ? "match" : "mismatch") << '\t' << actual << '\t' << ledger.executed << '\t'
            << report.stress_collections << std::endl;
        return ok ? 0 : 1;
    } catch (const Failure& f) {
        const bool unsupported = !started && !ledger.executed && f.code == Error::Unsupported &&
                                 name == "List" && f.image_index == 1 && f.token == 0x060039e8 &&
                                 f.il_offset == 0;
        out << (unsupported ? "unsupported" : "failure") << "\t-\t" << ledger.executed << "\t-\t"
            << std::hex << f.token << '\t' << f.il_offset << std::dec << '\t' << f.reason << std::endl;
        return unsupported ? 3 : 1;
    }
}
} // namespace

int main() {
    try {
        const metadata::CliImage user(File("Cases.dll").view());
        const loader::FrameworkInput core(File("System.Private.CoreLib.dll").view(), "win-x64");
        const loader::FrameworkInput runtime(File("System.Runtime.dll").view(), "win-x64");
        const loader::FrameworkInput collections(File("System.Collections.dll").view(), "win-x64");
        const BindingScope scope({&user, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});
        slots(scope);
        std::ifstream expected("expected.tsv");
        std::ofstream out("results.tsv");
        out << "method\tinput\texpected\tstatus\tactual\tsteps\tstress\ttoken\til\treason\n";
        std::string name;
        int input, answer;
        unsigned passed = 0, failed = 0, unsupported = 0;
        while (expected >> name >> input >> answer) {
            const auto result = run(scope,name,input,answer,out);
            passed += result == 0;
            failed += result == 1;
            unsupported += result == 3;
        }
        std::printf("passed=%u unsupported=%u failed=%u\n", passed, unsupported, failed);
        if (!out || !expected.eof() || failed || passed + unsupported != 22) return 1;
        return unsupported ? 3 : 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s %08x IL_%04x\n", f.reason, f.token, f.il_offset);
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "%s\n", ex.what());
    }
    return 1;
}
