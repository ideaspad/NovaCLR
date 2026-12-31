#include "bcl/net10/type_queries.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/array_view.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "prepare/managed_plan.h"
#include "loader/framework_input.h"
#include "types/layout_table.h"

#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using types::InstantiationTable;
using ir::Kind;
using ir::ValueType;
using Id = std::uint32_t;

void check(bool valid, const char* detail) {
    if (!valid) {
        throw std::runtime_error(detail);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid fixture");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

using ir::Fact;
using ir::FactKind;
using ir::ManagedOp;

template <class Test> void reject(Test action) {
    try {
        action();
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported, "wrong projection rejection");
        return;
    }
    throw std::runtime_error("invalid projection accepted");
}

void check_fact(InstantiationTable& table, types::LayoutTable& layouts, const ir::ManagedBinding& binding) {
    const Id i32 = table.primitive(8), object = table.core_type("Object");
    Fact args[] = {{FactKind::Array, 0, i32}, {FactKind::Array, 4, i32}};
    const auto fold = [&](Id count) { return fold_call(table, binding, args, count, &layouts); };
    const Fact yes{FactKind::I32, 1}, no{FactKind::I32, 0};
    switch (static_cast<Service>(binding.service)) {
    case Service::ArrayTypeView: case Service::ArrayRawView:
        check(fold(1) == args[0], "lost array identity");
        break;
    case Service::ArrayIsVector:
        check(fold(1) == yes, "wrong vector kind");
        break;
    case Service::ArrayMultiDimensionalRank:
        check(fold(1) == no, "wrong private vector rank");
        break;
    case Service::ArrayContainsReferences:
        check(fold(1) == no, "wrong scalar layout");
        args[0] = {FactKind::NonNull, 0, object};
        check(fold(1) == yes, "wrong reference layout");
        check(fold_call(table, binding, args, 1) == Fact{}, "unproven reference layout");
        break;
    case Service::ArrayDifferentType:
        check(fold(2) == no, "inequality compared vector lengths");
        args[1].element_type = object;
        check(fold(2) == yes, "inequality lost element identity");
        args[1].element_type = 0;
        check(fold(2) == Fact{}, "inequality used imprecise element identity");
        break;
    case Service::ArraySameType:
        check(fold(2) == yes, "length affects array type");
        args[1].element_type = object;
        check(fold(2) == no, "different array types merged");
        args[1].element_type = 0;
        check(fold(2) == Fact{}, "imprecise type used");
        break;
    default: throw std::runtime_error("unexpected array view");
    }
    args[0].element_type = 0;
    check(fold(1) == Fact{}, "static type used as allocation evidence");
}

void length_uses(const ArrayViewProof& proof, const std::vector<il::Decoded>& code,
                 ir::CheckedMethod checked) {
    // Restore the verified field in the actual plan to exercise the
    // pre-lowering validation, including the physical stack and roots.
    std::size_t index = checked.sites.size();
    for (const auto& ins : code) {
        if (ins.code != il::Code::Ldfld) continue;
        const auto binding = proof.binding(ManagedOp::LoadField, ins.operand, ins.il_offset);
        check(binding && binding->service == static_cast<Id>(Service::ArrayLength), "missing length binding");
        for (std::size_t i = 0; i < checked.sites.size(); ++i) {
            auto& site = checked.sites[i];
            if (site.il_offset != ins.il_offset) continue;
            check(site.op == ManagedOp::Call && site.binding.service == binding->service &&
                  site.binding.symbol == binding->symbol, "lost length field identity");
            site.op = ManagedOp::LoadField;
            site.binding = *binding;
            index = i;
        }
    }
    check(index > 0 && index < checked.sites.size(), "missing unique length consumer");
    auto bad = checked;
    bad.sites[index].roots.clear();
    reject([&] { proof.lower(bad); });
    bad = checked;
    bad.sites[index - 1].roots.clear();
    reject([&] { proof.lower(bad); });
    bad = checked;
    bad.sites[index].op = ManagedOp::FieldAddress;
    reject([&] { proof.lower(bad); });
    bad = checked;
    bad.sites[index].binding.symbol = 0;
    reject([&] { proof.lower(bad); });
    bad = checked;
    bad.sites.push_back(checked.sites[index]);
    reject([&] { proof.lower(bad); });
    bad = checked;
    bad.sites.erase(bad.sites.begin() + index);
    reject([&] { proof.lower(bad); });
    bad = checked;
    for (auto& step : bad.instructions) {
        if (step.il_offset == checked.sites[index].il_offset) step.op = ir::Op::Br;
    }
    reject([&] { proof.lower(bad); });
    bad = checked;
    bad.instructions.pop_back();
    reject([&] { proof.lower(bad); });
    bad = checked;
    ++bad.sites[index].source;
    reject([&] { proof.lower(bad); });
    proof.lower(checked);
    reject([&] { proof.lower(checked); });
}

void run(const types::BindingScope& scope) {
    InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto& image = scope.image(0);
    auto array = scope.find_type(0, "System", "Array");
    auto helpers = scope.find_type(0, "System.Runtime.CompilerServices", "RuntimeHelpers");
    auto buffer = scope.find_type(0, "System", "Buffer");
    Id copies = 0, long_copies = 0, lengths = 0, ranks = 0, slow = 0, dimensions = 0;
    Id elem_sizes = 0, buf_copies = 0, buf_bytes = 0;
    for (Id i = 1; i <= image.tables().rows(6); ++i) {
        const auto token = 0x06000000u | i;
        const auto method = image.method(token);
        if (method.owner == array.token && (method.name == "get_Rank" || method.name == "GetLowerBound")) {
            ir::ManagedBinding b;
            b.owner = {Kind::Ref, table.core_type("Array")};
            b.symbol = table.entry({0, token});
            b.value = {Kind::I32, table.primitive(8)};
            const bool lower = method.name == "GetLowerBound";
            if (lower) {
                b.parameters = {b.value};
            }
            Fact args[] = {{}, {FactKind::I32, 0}};
            check(fold_call(table, b, args, lower ? 2 : 1) == Fact{FactKind::I32, lower ? 0u : 1u},
                  "wrong public SZ dimensions");
            args[1].bits = 1;
            check(fold_call(table, b, args, 2) == Fact{}, "inferred invalid dimension");
            args[0].kind = FactKind::Null;
            args[1].bits = 0;
            check(fold_call(table, b, args, lower ? 2 : 1) == Fact{}, "null array dimensions");
            ++dimensions;
            continue;
        }
        if (!((method.owner == array.token && (method.name == "Copy" || method.name == "CopyImpl" ||
                                            method.name == "get_Length" || method.name == "get_NativeLength")) ||
              (method.owner == helpers.token &&
               (method.name == "GetMultiDimensionalArrayRank" || method.name == "GetElementSize")) ||
              (method.owner == buffer.token &&
               (method.name == "BlockCopy" || method.name == "GetByte" || method.name == "SetByte")))) {
            continue;
        }
        const auto caller = table.entry({0, token});
        auto locals = table.locals(caller);
        const auto proof = prove_array_views(table, caller, locals);
        const auto code = il::decode(image.body(token).il);
        const bool copy = method.name == "Copy";
        const bool long_copy = copy && table.method(caller).parameters.back() == table.primitive(10);
        Id uses = 0;
        for (const auto& ins : code) {
            const auto op = ins.code == il::Code::Callvirt ? ManagedOp::CallVirt :
                            ins.code == il::Code::Ldfld ? ManagedOp::LoadField :
                            ins.code == il::Code::Ldflda ? ManagedOp::FieldAddress : ManagedOp::Call;
            const auto binding = proof.binding(op, ins.operand, ins.il_offset);
            if (!binding) {
                continue;
            }
            ++uses;
            reject([&] { proof.binding(op, ins.operand + 1, ins.il_offset); });
            reject([&] { proof.binding(ManagedOp::StoreField, ins.operand, ins.il_offset); });
            if (op == ManagedOp::CallVirt) {
                check_fact(table, layouts, *binding);
            }
            if (binding->service == static_cast<Id>(Service::ArrayPayload) && op == ManagedOp::Call) {
                check(binding->value == ValueType{Kind::ByRef, table.primitive(5)}, "invalid byte view");
                continue;
            }
            if (op == ManagedOp::Call) {
                check_fact(table, layouts, *binding);
            } else {
                if (op == ManagedOp::LoadField) {
                    const Fact arg{FactKind::Array, 11, table.primitive(8)};
                    const bool length = binding->service == static_cast<Id>(Service::ArrayLength);
                    check(fold_call(table, *binding, &arg, 1, &layouts) ==
                              Fact{FactKind::I32, length ? 11u : 4u}, "incorrect field value");
                    const Fact unknown{FactKind::NonNull};
                    check(fold_call(table, *binding, &unknown, 1, &layouts) == Fact{}, "missing allocation evidence");
                }
                ir::CheckedMethod checked;
                ir::ManagedSite site{};
                site.il_offset = ins.il_offset;
                site.binding = *binding;
                site.count = 1;
                site.op = op;
                site.result = op == ManagedOp::FieldAddress
                    ? ValueType{Kind::ByRef, binding->value.type} : binding->value;
                checked.sites.push_back(site);
                checked.sites.front().result = {};
                reject([&] { proof.lower(checked); });
                checked.sites.front() = site;
                if (binding->service == static_cast<Id>(Service::ArrayLength)) {
                    reject([&] { proof.lower(checked); });
                    continue;
                }
                proof.lower(checked);
                const auto& lowered = checked.sites.front();
                check(lowered.op == ManagedOp::Call && lowered.binding.value == site.result &&
                      lowered.binding.service == binding->service && lowered.il_offset == ins.il_offset &&
                      lowered.binding.parameters == std::vector<ValueType>{binding->owner}, "bad field view");
                reject([&] { proof.lower(checked); });
            }
        }
        if (long_copy) {
            check(!uses && !proof.local(0), "long overload gained projection");
            ++long_copies;
            continue;
        }
        locals.push_back(table.primitive(8));
        reject([&] { prove_array_views(table, caller, locals); });
        if (method.name == "CopyImpl") {
            check(uses == 11 && !proof.local(0), "missing private view in copy fallback");
            ++slow;
            continue;
        }
        if (method.owner == buffer.token) {
            const Id expected_uses = method.name == "BlockCopy" ? 2u : 1u;
            check(uses == expected_uses && !proof.local(0), "unexpected buffer payload view count");
            if (method.name == "BlockCopy") {
                ++buf_copies;
            } else {
                ++buf_bytes;
            }
            continue;
        }
        check(uses == (copy ? 10u : 2u), "unexpected array view count");
        if (!copy) {
            const auto plan = prepare::plan_managed(table, caller);
            check(!plan.methods.empty() && plan.methods.front().id == caller, "omitted original array body");
            const auto& steps = plan.methods.front().checked.instructions;
            if (method.name == "get_NativeLength" || method.name == "get_Length") {
                length_uses(proof, code, plan.methods.front().checked);
            }
            check(steps.size() == code.size(), "changed IL step count");
            for (std::size_t pos = 0; pos < code.size(); ++pos) {
                check(steps[pos].il_offset == code[pos].il_offset, "lost IL location");
            }
        }
        if (copy) {
            check(proof.local(0) == ValueType{Kind::Ref, table.core_type("Array")} && !proof.local(1),
                  "wrong restricted pointer local");
            ++copies;
        } else if (method.name == "GetElementSize") {
            check(!proof.local(0), "GetElementSize must not project locals");
            ++elem_sizes;
        } else if (method.name == "get_NativeLength" || method.name == "get_Length") {
            const bool native = method.name == "get_NativeLength";
            ir::ManagedBinding b;
            b.owner = {Kind::Ref, table.core_type("Array")};
            b.value = {native ? Kind::NativeInt : Kind::I32, table.method(caller).result};
            b.symbol = caller;
            const Fact a{FactKind::Array, 41};
            const auto kind = native ? FactKind::NativeUInt32 : FactKind::I32;
            check(fold_call(table, b, &a, 1) == Fact{kind, 41}, "bad array length");
            const Fact overflow{FactKind::Array, UINT32_MAX};
            const auto large = native ? Fact{kind, UINT32_MAX} : Fact{};
            check(fold_call(table, b, &overflow, 1) == large, "elided checked conversion");
            const Fact empty{FactKind::Null};
            check(fold_call(table, b, &empty, 1) == Fact{}, "elided null check");
            b.value = native ? ValueType{Kind::I32, table.primitive(8)} :
                               ValueType{Kind::NativeInt, table.primitive(0x19)};
            check(fold_call(table, b, &a, 1) == Fact{}, "wrong length return type accepted");
            ++lengths;
        } else {
            ir::ManagedBinding b;
            b.parameters = {{Kind::Ref, table.core_type("Array")}};
            b.value = {Kind::I32, table.primitive(8)};
            b.symbol = caller;
            const Fact input{}, null{FactKind::Null};
            check(fold_call(table, b, &input, 1) == Fact{FactKind::I32, 0}, "wrong private rank");
            check(fold_call(table, b, &null, 1) == Fact{}, "elided null check");
            ++ranks;
        }
    }
    check(copies == 2 && long_copies == 2 && lengths == 2 && ranks == 1 && slow == 1 &&
          dimensions == 2 && elem_sizes == 1 && buf_copies == 1 && buf_bytes == 2,
          "missing array methods");
}

struct Trace {
    struct Step {
        Id method, pc, offset;
    };
    std::array<Step, 1024> steps{};
    std::size_t count = 0;
    static void record(void* ptr, Id method, Id pc, Id offset) noexcept {
        auto& trace = *static_cast<Trace*>(ptr);
        if (trace.count < trace.steps.size()) {
            trace.steps[trace.count++] = {method, pc, offset};
        }
    }
};

enum class Path { Copy, Length, Count, Native, NullCheck, Shadow };

void exercise(const types::BindingScope& scope, const char* method, Path path) {
    InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    const auto token = scope.image(2).resolve_i32("Independent.Probe", method, "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({2, token}));
    const auto program = runtime::compile_calls(plan, statics);
    for (const auto arg : {41, -123}) {
        const bool stress = arg < 0;
        runtime::ManagedServices services{table, layouts, heap, stress};
        Trace trace;
        interp::Execution execution{trace.steps.size()};
        execution.user = &trace;
        execution.method_trace = Trace::record;
        runtime::CallStatus status;
        const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &status, &services);
        const bool null = path == Path::NullCheck && arg < 0;
        const auto expected = path == Path::Copy ? arg : path == Path::Shadow ? arg + 100 :
                              null ? -1 : (arg & 7);
        check(!status.faulted && result == expected && execution.executed == trace.count, "array result");
        check((status.stress_collections != 0) == stress, "stress collector missed");
        Id lengths = 0, views = 0, payloads = 0, copies = 0, queries = 0;
        Id casts = 0, checks = 0, natives = 0;
        bool count = false;
        for (std::size_t i = 0; i < trace.count; ++i) {
            const auto event = trace.steps[i];
            const auto& frame = program.method(event.method);
            const auto& code = frame.code;
            check(code.il_offsets.at(event.pc) == event.offset, "bad original location");
            const auto ins = interp::decode(code, event.pc);
            if (frame.image != scope.core_library()) continue;
            const auto name = scope.image(frame.image).method(frame.token).name;
            if (name == "System.Collections.ICollection.get_Count") count = true;
            if (name == "get_NativeLength" && ins.op == ir::Op::ConvU) ++natives;
            if (ins.op != ir::Op::Managed) continue;
            const auto& site = code.sites.at(ins.y);
            if (name == "get_Length" && site.op == ManagedOp::Numeric &&
                site.binding.numeric == ir::Numeric::ConvOvfI4Un) ++checks;
            switch (static_cast<Service>(site.binding.service)) {
            case Service::ArrayLength: ++lengths; break;
            case Service::ArrayRawView: ++casts; break;
            case Service::ArrayTypeView: ++views; break;
            case Service::ArrayPayload: ++payloads; break;
            case Service::ArrayComponentSize:
            case Service::ArrayContainsReferences:
            case Service::ArraySameType:
            case Service::ArrayIsVector:
                ++queries;
                break;
            case Service::MoveReferences: ++copies; break;
            default: break;
            }
        }
        if (path == Path::Copy) {
            check(lengths == 2 && views == 2 && payloads == 2 && queries == 4 && copies == 1,
                  "missing original array checks or barrier move");
        } else {
            const bool accessor = !null && path != Path::Shadow;
            check(count == (accessor && (path == Path::Count || path == Path::NullCheck)), "interface slot");
            check(lengths == Id(accessor) && casts == lengths, "raw view or length consumer mismatch");
            check(checks == Id(accessor && path != Path::Native) && natives == Id(path == Path::Native),
                  "missing signed check or native conversion");
        }
        std::printf("%s(%d) = %d, %zu steps, %llu stress collections\n", method, arg, result,
                    trace.count, static_cast<unsigned long long>(status.stress_collections));
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3 || argc == 4, "usage: array_view_test CoreLib.dll System.Runtime.dll [ArrayProbe.dll]");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        run(types::BindingScope({&core.image(), &runtime.image()}, {&core, &runtime}));
        std::puts("Array view identity, use scope, layout, length and consumer checks OK");
        if (argc == 4) {
            const metadata::CliImage fixture(view(read_file(argv[3])));
            const types::BindingScope scope({&core.image(), &runtime.image(), &fixture}, {&core, &runtime});
            exercise(scope, "Transfer", Path::Copy);
            exercise(scope, "Offset", Path::Copy);
            exercise(scope, "Overlap", Path::Copy);
            exercise(scope, "ReadCount", Path::Count);
            exercise(scope, "ReadLength", Path::Length);
            exercise(scope, "NativeConversion", Path::Native);
            exercise(scope, "NullReceiver", Path::NullCheck);
            exercise(scope, "Shadow", Path::Shadow);
        }
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
