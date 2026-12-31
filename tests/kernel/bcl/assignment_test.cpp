#include "bcl/net10/array_assignment.h"
#include "bcl/net10/managed_services.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/field_facts.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace bcl::net10;
using Id = std::uint32_t;
using ir::Fact;
using ir::FactKind;
using ir::ManagedOp;

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class F>
void reject(F action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Missing rejection");
}

std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    check(size > 0 && size <= UINT32_MAX, "Invalid input size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(input.good(), "Incomplete file");
    return data;
}

Bytes bytes(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

void check_guards(types::InstantiationTable& table, Id user) {
    prepare::FieldFacts facts(table);
    const auto copy = table.declared_method(table.core_type("Array"), 0x06000280);
    const auto negative = table.bind_method(copy, 0x2b000032);
    const auto less = table.bind_method(copy, 0x2b000034);
    const auto i32 = table.primitive(8);
    const Fact low{FactKind::I32, 0x80000000u}, high{FactKind::I32, 0x7fffffffu};
    const Fact yes{FactKind::I32, 1}, no{FactKind::I32, 0};
    const Fact nonnegative{FactKind::I32AtLeast, 0}, mixed{FactKind::I32AtLeast, UINT32_MAX};
    const Fact unknown{};
    ir::ManagedBinding binding;
    binding.constrained_type = i32;
    binding.symbol = table.declared_method(i32, 0x060016bb);
    binding.value = {ir::Kind::I32, table.primitive(2)};
    check(facts.fold_call(negative, {low, {}}, binding, &low, 1) == yes &&
          facts.fold_call(negative, {high, {}}, binding, &high, 1) == no &&
          facts.fold_call(user, {low, {}}, binding, &low, 1) == yes &&
          facts.fold_call(user, {high, {}}, binding, &high, 1) == no &&
          facts.fold_call(negative, {low, {}}, binding, &unknown, 1) == Fact{},
          "Invalid Int32.IsNegative fact");
    check(facts.fold_call(negative, {nonnegative, {}}, binding, &nonnegative, 1) == no &&
          facts.fold_call(negative, {mixed, {}}, binding, &mixed, 1) == Fact{},
          "Sign of an interval was overstated");
    binding.symbol = table.bind_method(less, 0x0a00013c);
    binding.value.type = i32;
    const auto compare = [&](Fact a, Fact b) {
        const Fact args[] = {{}, b};
        return facts.fold_call(less, {a, b, {}}, binding, args, 2);
    };
    check(compare(low, high) == Fact{FactKind::I32, UINT32_MAX} &&
          compare(high, low) == yes && compare(high, high) == no &&
          compare({}, low) == Fact{} && compare(low, {}) == Fact{}, "Invalid Int32.CompareTo fact");
    check(compare(nonnegative, no) == nonnegative && compare(nonnegative, low) == yes &&
          compare(mixed, no) == Fact{} && compare(nonnegative, high) == Fact{} &&
          compare({FactKind::I32AtLeast, high.bits}, high) == no, "Invalid signed lower-bound comparison");
    binding.constrained_type = table.primitive(9);
    check(compare(low, high) == Fact{}, "Unsigned target received a signed ordering fact");
}

// Isolate the privileged projection. The executable Transfer fixtures
// independently test the original Copy and CopyImpl call path.
void run(types::InstantiationTable& table, Id user) {
    check_guards(table, user);
    const auto array = table.core_type("Array");
    const auto object = table.primitive(0x1c);
    const auto text = table.primitive(0x0e);
    const auto other = table.core_type("Exception");
    const auto number = table.primitive(8);
    const auto classify = table.declared_method(array, 0x06000265);
    const auto cast = table.declared_method(array, 0x06000284);
    const Fact broad{FactKind::Array, 3, object}, narrow{FactKind::Array, 3, text};
    const auto locals = table.locals(classify);
    const auto proof = prove_assignment(table, classify, locals, {broad, narrow});
    check(proof.local(3) && !proof.local(4), "Unexpected TypeHandle extent");
    check(prove_assignment(table, classify, locals, {broad, {}}).local(3).has_value(),
          "Generalized 0x06000265 accepts unknown Array");
    check(prove_assignment(table, classify, locals, {broad, {FactKind::Array, 3, number}}).local(3).has_value(),
          "Generalized 0x06000265 accepts mixed ref/value pair");
    reject([&] { prove_assignment(table, classify, {}, {broad, narrow}); });
    reject([&] { proof.binding(ManagedOp::Call, 0x06008157, 1); });
    reject([&] { proof.binding(ManagedOp::CallVirt, 0x0600811b, 1); });
    check(!prove_assignment(table, user, {}, {}).binding(ManagedOp::Call, 0x0600811b, 1),
          "User method received a private projection");
    const auto loop = prove_assignment(table, cast, table.locals(cast), {broad, {}, narrow, {}, {}});
    check(loop.local(0) && !loop.local(1), "Unexpected cast local");
    ir::ManagedBinding call;
    call.symbol = classify;
    call.value = {ir::Kind::I32, table.method(classify).result};
    call.parameters.assign(2, {ir::Kind::Ref, array});
    const auto predict = [&](Fact a, Fact b) {
        const Fact args[] = {a, b};
        return fold_assignment(table, call, args, 2);
    };
    check(predict(broad, narrow) == Fact{FactKind::I32, 2} &&
          predict(narrow, broad) == Fact{FactKind::I32, 0} &&
          predict(narrow, {FactKind::Array, 0, other}) == Fact{FactKind::I32, 1} &&
          !predict(broad, {}), "Unsound assignment classification");

    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(1, 8);
    vm::ManagedValues values(stack, heap.heap());
    stack.enter({classify, 0x06000265, 8, 0}, nullptr, 0);
    values.push();
    const auto objects = heap.allocate(table.szarray(object), 3);
    const auto strings = heap.allocate(table.szarray(text), 3);
    const auto invoke = [&](const ArrayAssignmentProof& source, Id token, Id offset) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.binding = source.binding(site.op, token, offset).value();
        site.result = site.binding.value;
        site.count = static_cast<Id>(site.binding.parameters.size());
        site.il_offset = offset;
        execute_service(site, values, heap, layouts);
    };
    values.set_reference(0, heap.allocate(object));
    reject([&] { invoke(proof, 0x0600811b, 1); });
    values.set_reference(0, objects);
    invoke(proof, 0x0600811b, 1);
    invoke(proof, 0x06008157, 6);
    values.set_reference(1, strings);
    invoke(proof, 0x06008171, 0x1a);
    check(values.load_bits(0) == 0, "Element identities collapsed");
    values.set_reference(2, strings);
    values.set_address(0, values.local(2, layouts.storage(array)));
    values.set_reference(1, objects);
    invoke(proof, 0x06008173, 0xdf);
    check(values.load_bits(0) == 1, "Covariant input rejected");
    values.set_reference(0, strings);
    values.set_reference(1, {});
    invoke(loop, 0x06008096, 0x43);
    check(!values.reference(0).address, "Null cast failed");
    const auto instance = heap.empty_string();
    values.set_reference(0, strings);
    values.set_reference(1, instance);
    invoke(loop, 0x06008096, 0x43);
    check(values.reference(0).address == instance.address, "Reference identity changed");
    values.set_reference(0, strings);
    values.set_reference(1, heap.allocate(object));
    try {
        invoke(loop, 0x06008096, 0x43);
    } catch (const vm::ObjectFault& e) {
        check(e.kind == vm::FaultKind::InvalidCast && values.reference(0).address == strings.address,
              "Incorrect cast fault or partial publication");
        return;
    }
    throw std::runtime_error("Bad cast accepted");
}

struct Trace {
    struct Event { Id method, pc, offset; };
    std::vector<Event> events;

    static void record(void* context, Id method, Id pc, Id offset) noexcept {
        auto& trace = *static_cast<Trace*>(context);
        if (trace.events.size() < trace.events.capacity()) {
            trace.events.push_back({method, pc, offset});
        }
    }
};

void check_execution(const types::BindingScope& scope) {
    struct Sample { const char* name; int delta; Id checked, committed; Id resize_batches = 0; };
    for (const auto sample : {Sample{"Up", 3, 0, 0}, Sample{"Down", 0, 2, 2}, Sample{"DownAligned", 9, 2, 2},
                              Sample{"Partial", 4, 2, 1}, Sample{"InterfaceCast", 0, 2, 1},
                              Sample{"ResizeReference", 23, 0, 0, 1}, Sample{"ResizeNested", 29, 0, 0, 2}}) {
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        runtime::ManagedServices services{table, layouts, heap};
        const auto token = scope.image(0).resolve_i32("Unrelated.Transfer", sample.name, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        const auto program = runtime::compile_calls(plan, statics);
        for (const auto arg : {37, -5}) {
            Trace trace;
            trace.events.reserve(8192);
            interp::Execution execution{8192};
            execution.user = &trace;
            execution.method_trace = Trace::record;
            services.collect_at_stops = arg < 0;
            runtime::CallStatus report;
            const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &report, &services);
            check(result == arg + sample.delta && !report.faulted && report.wrote_heap &&
                  report.handlers == (sample.checked != sample.committed ? 1u : 0u) &&
                  report.collection_calls == 1 && !!report.stress_collections == services.collect_at_stops,
                  "Unexpected array copy result or fault");
            Id copy = 0, impl = 0, classifier = 0, slow = 0, loop = 0, casts = 0, stores = 0;
            Id resize = 0, moves = 0;
            check(trace.events.size() == execution.executed, "Missing call trace event");
            for (const auto& event : trace.events) {
                const auto& method = program.method(event.method);
                if (method.image != 1) {
                    continue;
                }
                check(method.code.il_offsets.at(event.pc) == event.offset, "Invalid IL trace position");
                if (!event.pc) {
                    copy += method.token == 0x0600027e || method.token == 0x0600027f;
                    impl += method.token == 0x06000280;
                    classifier += method.token == 0x06000265;
                    slow += method.token == 0x06000281;
                    loop += method.token == 0x06000284;
                    resize += method.token == 0x06000271;
                }
                const auto op = interp::decode(method.code, event.pc);
                if (op.op == ir::Op::Managed &&
                    method.code.sites.at(op.y).binding.service == static_cast<Id>(Service::MoveReferences)) {
                    ++moves;
                }
                if (method.token == 0x06000284) {
                    casts += event.offset == 0x43;
                    stores += event.offset == 0x48;
                }
            }
            const auto copies = sample.resize_batches ? 0u : 1u;
            check(copy == copies && impl == copies && classifier == copies && slow == (sample.checked ? 1u : 0u) &&
                  loop == slow && casts == sample.checked && stores == sample.committed,
                  "Missing original assignment checks or wrong committed prefix");
            check(resize == (sample.resize_batches ? 1u : 0u) &&
                  moves == (sample.resize_batches ? sample.resize_batches : sample.checked ? 0u : 1u),
                  "Unexpected array resize or barrier batch count");
            std::printf("%s(%d) = %d, checks=%u, stores=%u, moves=%u, stress collections=%llu\n", sample.name, arg,
                        result, casts, stores, moves, static_cast<unsigned long long>(report.stress_collections));
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3 || argc == 4, "usage: assignment_test cases.dll framework [assignment Transfer.dll]");
        const std::filesystem::path fx = argv[2];
        const metadata::CliImage cases(bytes(read(argv[1])));
        const loader::FrameworkInput core(bytes(read(fx / "System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput runtime(bytes(read(fx / "System.Runtime.dll")), "win-x64");
        const loader::FrameworkInput collections(bytes(read(fx / "System.Collections.dll")), "win-x64");
        const types::BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        types::InstantiationTable table(scope);
        const auto user = cases.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
        run(table, table.entry({0, user}));
        if (argc == 4) {
            const metadata::CliImage assignment(bytes(read(argv[3])));
            const types::BindingScope second({&assignment, &core.image(), &runtime.image(), &collections.image()},
                                             {&core, &runtime, &collections});
            check_execution(second);
        }
        std::puts("Array projection checks passed: authorization, identity, variance, cast and rejection");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token %08x IL %04x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
