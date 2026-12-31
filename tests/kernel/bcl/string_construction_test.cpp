#include "bcl/net10/string_constructor.h"
#include "bcl/net10/string_borrow.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/readonly_bytes.h"
#include "interp/slot_machine.h"
#include "il/decode.h"
#include "il/facts.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using Index = std::uint32_t;
#define CHECK(condition) do { if (!(condition)) throw __LINE__; } while (false)

std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input.good());
    return {std::istreambuf_iterator<char>(input), {}};
}

Bytes view(const std::vector<std::uint8_t>& bytes) {
    CHECK(bytes.size() < UINT32_MAX);
    return {bytes.data(), static_cast<Index>(bytes.size())};
}

void negative_cases(const types::InstantiationTable& table, prepare::CallPlan& plan) {
    using namespace bcl::net10;
    std::vector<StringMethod> methods;
    types::MethodId allocator = 0;
    for (auto& method : plan.methods) {
        methods.push_back({method.id, &method.checked});
        for (const auto& site : method.checked.sites) {
            if (site.binding.service == static_cast<Index>(Service::FastAllocateString)) allocator = method.id;
        }
    }
    CHECK(allocator);
    auto reject = [&] {
        try {
            validate_string_construction(table, methods);
        } catch (const Failure& failure) {
            CHECK(failure.code == Error::Unsupported && !failure.steps);
            return;
        }
        CHECK(false);
    };
    for (auto& method : plan.methods) {
        auto& body = method.checked;
        for (Index pc = 0; pc < body.instructions.size(); ++pc) {
            auto& ins = body.instructions[pc];
            if (ins.op != ir::Op::Managed) continue;
            auto& site = body.sites.at(ins.y);
            if (site.op != ir::ManagedOp::Call || site.binding.symbol != allocator) continue;
            site.op = ir::ManagedOp::LoadFunction;
            reject();
            site.op = ir::ManagedOp::Call;
            site.binding.transfer = ir::CallTransfer::Tail;
            reject();
            site.binding.transfer = ir::CallTransfer::Normal;
            auto& next = body.instructions.at(pc + 1);
            const auto saved = next;
            next.op = ir::Op::Br;
            next.z = pc;
            reject();
            next = saved;
            CHECK(next.op == ir::Op::Managed);
            auto& copy = body.sites.at(next.y);
            CHECK(copy.op == ir::ManagedOp::Copy);
            copy.op = ir::ManagedOp::StoreStatic;
            reject();
            copy.op = ir::ManagedOp::Copy;
            copy.binding.host_callback = true;
            reject();
            copy.binding.host_callback = false;
            // Exercise only the ownership fixed point on this modified
            // graph. The executable program below uses the original graph.
            const auto original = body.instructions;
            auto branch = saved;
            branch.op = ir::Op::Brtrue;
            branch.x = site.destination;
            branch.z = pc + 1;
            body.instructions.insert(body.instructions.begin() + pc + 1, branch);
            validate_string_construction(table, methods);
            // Looping after dup would add another owner alias at the header.
            body.instructions.at(pc + 3) = branch;
            reject();
            body.instructions = original;
            validate_string_construction(table, methods);
            return;
        }
    }
    CHECK(false);
}

template<class Action>
void denied(Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        CHECK(failure.code == Error::Unsupported);
        return;
    }
    CHECK(false);
}

void test_offset(vm::ManagedHeap& heap, const ir::ManagedBinding& call, Index token, Index offset) {
    using namespace bcl::net10;
    ir::ManagedSite site{};
    site.op = ir::ManagedOp::Call;
    site.il_offset = offset;
    site.binding = call;
    site.binding.service = static_cast<Index>(Service::AddNativeInt);
    site.result = call.value;
    site.count = 2;
    vm::CallStack stack(2, 8);
    stack.enter({1, token, 4, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    const std::uint8_t bytes[] = {65, 0, 0, 0xd8};
    const auto string = heap.allocate_string(heap.instances().core_type("String"), {bytes, sizeof(bytes)});
    const auto original = values.view(vm::ManagedAccess::string_units(heap.heap(), string));
    auto advance = [&](std::uint64_t units) {
        values.set_address(0, original);
        values.set_bits(1, units);
        execute_service(site, values, heap, heap.layouts());
        return values.address(0);
    };
    const auto alias = advance(1);
    CHECK(alias.owner() == string && alias.size_bytes() == 2 && alias.slice(0, 2).load_bits() == 0xd800);
    denied([&] { alias.slice(0, 2).store_bits(0); });
    CHECK(!advance(2).size_bytes());
    for (const std::uint64_t delta : {UINT64_MAX, UINT64_C(3)}) {
        try {
            (void)advance(delta);
            CHECK(false);
        } catch (const Failure& failure) {
            CHECK(failure.code == Error::BadArgument && values.address(0).are_same(original));
        }
    }
    denied([&] { (void)advance(UINT64_C(1) << 63); });
    values.discard();
    stack.discard();
}

void string_origins(types::InstantiationTable& table, vm::ManagedHeap& heap) {
    using namespace bcl::net10;
    const auto caller = table.declared_method(table.core_type("MemoryExtensions"), 0x06001951);
    const auto def = table.method(caller).definition;
    const auto body = table.scope().image(def.image).body(def.token);
    const auto character = table.primitive(3);
    const auto native = table.primitive(0x18);
    const auto address = table.byref(character);
    Index proved = 0;
    Index work = il::max_code_bytes;
    for (const auto& ins : il::decode(body.il)) {
        if (ins.code != il::Code::Call && ins.code != il::Code::Callvirt && ins.code != il::Code::Newobj) continue;
        ir::ManagedBinding call{};
        call.symbol = table.bind_method(caller, ins.operand);
        const auto& target = table.method(call.symbol);
        StringBorrow expected = StringBorrow::Unknown;
        if (ins.code == il::Code::Newobj) {
            call.owner = {ir::Kind::Value, target.owner};
            call.value = call.owner;
            call.parameters = {{ir::Kind::ByRef, character}, {ir::Kind::I32, table.primitive(8)}};
            call.constructor = true;
            expected = StringBorrow::ReadonlyAggregate;
        } else if (target.result == address && ins.code == il::Code::Callvirt) {
            call.owner = {ir::Kind::Ref, target.owner};
            call.value = {ir::Kind::ByRef, character};
            expected = StringBorrow::ReadonlyInterior;
        } else if (target.result == address) {
            call.value = {ir::Kind::ByRef, character};
            call.parameters = {call.value, {ir::Kind::NativeInt, native}};
            expected = StringBorrow::Offset;
        } else {
            continue;
        }
        CHECK(string_borrow_operation(table, caller, call, ins.il_offset, work) == expected);
        if (expected == StringBorrow::Offset) test_offset(heap, call, def.token, ins.il_offset);
        CHECK(string_borrow_operation(table, caller, call, ins.il_offset + 1, work) == StringBorrow::Unknown);
        call.host_callback = true;
        CHECK(string_borrow_operation(table, caller, call, ins.il_offset, work) == StringBorrow::Unknown);
        call.host_callback = false;
        Index exhausted = 0;
        try {
            (void)string_borrow_operation(table, caller, call, ins.il_offset, exhausted);
            CHECK(false);
        } catch (const Failure& failure) {
            CHECK(failure.code == Error::LimitExceeded && !failure.steps);
        }
        ++proved;
    }
    CHECK(proved == 3);
}

void byte_view(types::InstantiationTable& table, vm::ManagedHeap& heap) {
    using namespace bcl::net10;
    // Select the actual CoreLib producer, then resolve the generic call
    // through its caller's metadata context. Fixture tokens stay in tests.
    const auto owner = table.core_type("String");
    const auto array_ctor = table.declared_method(owner, 0x0600099d);
    const auto span_ctor = table.declared_method(owner, 0x060009ae);
    const auto array_slice = table.declared_method(owner, 0x0600099f);
    const auto factory = array_string_factory(table, array_ctor);
    CHECK(factory != string_factory(table, span_ctor));
    denied([&] { (void)string_factory(table, array_ctor); });
    denied([&] { (void)array_string_factory(table, span_ctor); });
    denied([&] { (void)array_string_factory(table, array_slice); });
    denied([&] { (void)prepare::plan_managed(table, factory); });
    const auto method = table.declared_method(owner, 0x060009c0);
    const auto def = table.method(method).definition;
    const auto body = table.scope().image(def.image).body(def.token);
    const auto code = il::decode(body.il);
    for (const auto& ins : code) {
        if (ins.code != il::Code::Call) continue;
        ir::ManagedBinding signature{};
        signature.symbol = table.bind_method(method, ins.operand);
        signature.parameters.push_back({ir::Kind::ByRef, table.primitive(3)});
        signature.value = {ir::Kind::ByRef, table.primitive(5)};
        CHECK(is_string_byte_view(table, method, signature, ins.il_offset));
        CHECK(!is_string_byte_view(table, method, signature, ins.il_offset + 1));
        signature.parameters[0].readonly_byref = true;
        CHECK(!is_string_byte_view(table, method, signature, ins.il_offset));
        signature.parameters[0].readonly_byref = false;
        signature.service = static_cast<Index>(Service::ReinterpretByRef);
        CHECK(is_string_byte_view(table, method, signature, ins.il_offset));
        ir::ManagedSite site{};
        site.op = ir::ManagedOp::Call;
        site.binding = signature;
        site.result = signature.value;
        site.count = 1;
        site.il_offset = ins.il_offset;
        CHECK(valid_read_view(table, method, site));
        validate_restricted_site(table, method, site);
        site.il_offset++;
        denied([&] { validate_restricted_site(table, method, site); });
        site.il_offset--;
        vm::CallStack stack(2, 8);
        stack.enter({1, def.token, 4, 0}, nullptr, 0);
        vm::ManagedValues values(stack, heap.heap());
        values.push();
        const std::uint8_t data[] = {65, 0, 0, 0xd8};
        const auto string = heap.allocate_string(owner, {data, sizeof(data)});
        const auto original = values.view(vm::ManagedAccess::string_units(heap.heap(), string));
        values.set_address(0, original);
        execute_service(site, values, heap, heap.layouts());
        const auto alias = values.address(0);
        CHECK(alias.owner() == string && alias.are_same(original) && alias.size_bytes() == sizeof(data));
        denied([&] { original.slice(0, 2).store_bits(1); });
        denied([&] { alias.advance(1).slice(0, 1).store_bits(1); });
        CHECK(alias.slice(0, 4).load_bits() == 0xd8000041u);
        values.discard();
        stack.discard();
        signature.parameters[0].type = table.primitive(5);
        CHECK(!is_string_byte_view(table, method, signature, ins.il_offset));
        signature.parameters[0].type = table.primitive(3);
        signature.service = static_cast<Index>(Service::WriteUnaligned);
        CHECK(!is_string_byte_view(table, method, signature, ins.il_offset));
        return;
    }
    CHECK(false);
}

void bounds() {
    using ir::Fact;
    using ir::FactKind;
    using ir::Op;
    const Fact length{FactKind::BelowUnsigned, max_string_units + 1};
    const Fact zero{FactKind::I32, 0};
    const auto pair = il::fold(Op::Add, length, length);
    CHECK((pair == Fact{FactKind::BelowUnsigned, 2 * max_string_units + 1}));
    CHECK(il::branch_taken(Op::Bge, pair, zero) == true);
    const auto three = il::fold(Op::Add, pair, length);
    CHECK(three.kind == FactKind::BelowUnsigned && !il::branch_taken(Op::Bge, three, zero).has_value());
    CHECK(il::fold(Op::Add, length, zero) == length && il::fold(Op::Add, zero, length) == length);
    CHECK(il::fold(Op::Add, length, {}).kind == FactKind::Unknown);
    CHECK(il::fold(Op::Add, length, {FactKind::BelowUnsigned, 0}).kind == FactKind::Unknown);
    CHECK(il::fold(Op::Add, {FactKind::BelowUnsigned, UINT32_MAX}, {FactKind::I32, 1}).kind ==
          FactKind::Unknown);
    CHECK(il::fold(Op::Add, length, {FactKind::I32, UINT32_MAX}).kind == FactKind::Unknown);
}

void readonly_projection(vm::ManagedHeap& heap, ir::ManagedSite site, Index token) {
    using namespace bcl::net10;
    vm::CallStack stack(2, 8);
    stack.enter({1, token, 4, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    site.source = site.destination = 0;
    const auto original = values.allocate_local(4, 4);
    original.slice(0, 4).store_bits(0xd8000061);
    values.set_address(0, original);
    execute_service(site, values, heap, heap.layouts());
    const auto view = values.address(0);
    CHECK(view.are_same(original) && view.size_bytes() == 4 && view.slice(0, 4).load_bits() == 0xd8000061);
    denied([&] { view.slice(0, 1).store_bits(0); });
    denied([&] { view.advance(2).slice(0, 2).store_bits(0); });
    original.slice(0, 2).store_bits(0x62);
    CHECK(view.slice(0, 2).load_bits() == 0x62);
    values.set_address(0, values.null_address());
    execute_service(site, values, heap, heap.layouts());
    CHECK(values.address(0).is_null());
    values.set_bits(0, 0);
    execute_service(site, values, heap, heap.layouts());
    CHECK(values.is_null(0));
}

void compare_spans(types::InstantiationTable& table, vm::ManagedHeap& heap, vm::StaticState& statics,
                   runtime::ManagedServices& services) {
    using namespace bcl::net10;
    const auto& image = table.scope().image(0);
    struct Example { const char* name; int first; int second; };
    const Example examples[] = {{"MatchingSlices", 1, 1}, {"DifferentSlices", 0, 0},
                                {"EmptySlices", 1, 1}, {"UnequalLengths", 0, 0}, {"ArraySlice", 1, 0}};
    for (const auto& item : examples) {
        const auto token = image.resolve_i32("Nova.Tests.StringConstructionCases", item.name, "i32(i32)");
        auto plan = prepare::plan_managed(table, table.entry({0, token}));
        Index views = 0;
        Index queries = 0;
        for (auto& method : plan.methods) {
            for (auto site : method.checked.sites) {
                const auto op = static_cast<Service>(site.binding.service);
                if (op != Service::BitwiseEquatable && op != Service::ReadonlyBytes) continue;
                validate_restricted_site(table, method.id, site);
                denied([&] { validate_restricted_site(table, plan.entry, site); });
                if (op == Service::ReadonlyBytes) {
                    ++views;
                    readonly_projection(heap, site, method.definition.token);
                    Index limit = 0;
                    try {
                        readonly_bytes::verify(table, method.id, method.checked, &limit);
                        CHECK(false);
                    } catch (const Failure& failure) {
                        CHECK(failure.code == Error::LimitExceeded);
                    }
                    for (auto& use : method.checked.sites) {
                        if (site.il_offset != use.il_offset) continue;
                        use.binding.service = 0;
                        denied([&] { readonly_bytes::verify(table, method.id, method.checked); });
                        denied([&] { (void)runtime::compile_calls(plan, statics); });
                        use.binding.service = static_cast<Index>(op);
                    }
                } else {
                    ++queries;
                }
                site.binding.host_callback = true;
                denied([&] { validate_restricted_site(table, method.id, site); });
                site.binding.host_callback = false;
                site.il_offset++;
                denied([&] { validate_restricted_site(table, method.id, site); });
            }
        }
        CHECK(queries == 1 && views == 2);
        const auto program = runtime::compile_calls(plan, statics);
        for (std::int32_t n : {0, 1}) {
            runtime::CallStatus status{};
            interp::Execution ledger{100000};
            const auto result = runtime::invoke_calls(program, statics, &n, 1, ledger, {}, &status, &services);
            CHECK(result == (n ? item.second : item.first) && status.stress_collections);
        }
        std::printf("checked %s with two readonly views\n", item.name);
    }
}

void run(const types::BindingScope& scope) {
    bounds();
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    byte_view(table, heap);
    string_origins(table, heap);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, true};
    auto test = [&](const char* name, const std::vector<Index>& expected) {
        std::printf("checking %s\n", name);
        const auto token = scope.image(0).resolve_values("Nova.Tests.StringConstructionCases", name, "object()");
        const auto id = table.entry_values({0, token});
        auto plan = prepare::plan_host(table, id, {});
        const bool pair = std::string_view(name) == "Pair";
        if (pair) negative_cases(table, plan);
        const auto program = runtime::compile_calls(plan, statics);
        if (pair) {
            vm::ManagedHeap isolated(table, layouts);
            vm::StaticState fresh;
            runtime::ManagedServices first{table, layouts, isolated, true};
            const auto initial = runtime::compile_calls(plan, fresh);
            interp::Execution interrupt{198};
            runtime::HostCall abandoned{};
            runtime::CallStatus stopped{};
            try {
                runtime::invoke_values(initial, fresh, abandoned, interrupt, {}, &stopped, &first);
                CHECK(false);
            } catch (const Failure& failure) {
                CHECK(failure.code == Error::LimitExceeded && interrupt.executed == 198);
                std::printf("interrupted %08x IL%04x\n", failure.token, failure.il_offset);
                CHECK(!abandoned.result.object.address && !abandoned.exception.address);
            }
        }
        interp::Execution ledger{100000};
        runtime::HostCall call{};
        runtime::CallStatus status{};
        runtime::invoke_values(program, statics, call, ledger, {}, &status, &services);
        CHECK(call.result.kind == 5 && !call.exception.address && status.stress_collections);
        const auto object = call.result.object;
        CHECK(object.address && !heap.heap().building_string(object));
        const auto source = vm::ManagedAccess::string_units(heap.heap(), object);
        CHECK(source.size_bytes() == expected.size() * 2);
        for (Index i = 0; i < expected.size(); ++i) CHECK(source.slice(i * 2, 2).load_bits() == expected[i]);
        std::printf("%s length %zu steps %llu stress %llu\n", name, expected.size(),
                    ledger.executed, status.stress_collections);
        return object;
    };
    test("Pair", {'A', 0, 0xd800, 0x3b1, 0xdfff});
    test("Three", {'x', 0x3b1, 0xd83d, 0xde00});
    test("Four", {'x', 0, 0xd83d, 0xde00});
    test("Nested", {'a', 'b', 0, 0x3b1});
    CHECK(test("Empty", {}) == heap.empty_string());
    const auto left = test("Left", {'r','a','w'});
    CHECK(test("Right", {'r','a','w'}) == left);
    test("Slice", {'a', 0xd800, 0x3b1});
    CHECK(test("EndSlice", {}) == heap.empty_string());
    CHECK(test("NullSlice", {}) == heap.empty_string());
    CHECK(test("NullArray", {}) == heap.empty_string());
    CHECK(test("EmptyArray", {}) == heap.empty_string());
    test("FromArray", {'x', 0, 0xd800, 0x3b1});
    test("Mixed", {0, 'a', 'b', 'a'});
    test("UserLoop", {'a', '0', '1', '2'});
    test("UserFinally", {'p'});
    Index reads = 0;
    for (const auto* name : {"Short", "Two", "Odd", "FourUnits", "Long"}) {
        std::printf("checking %s\n", name);
        const auto token = scope.image(0).resolve_i32("Nova.Tests.StringConstructionCases", name, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        for (const auto& method : plan.methods) {
            for (auto site : method.checked.sites) {
                using namespace bcl::net10;
                if (site.binding.service != static_cast<Index>(Service::ReadUnaligned)) continue;
                CHECK(valid_read_view(table, method.id, site));
                validate_restricted_site(table, method.id, site);
                site.binding.host_callback = true;
                denied([&] { validate_restricted_site(table, method.id, site); });
                site.binding.host_callback = false;
                site.il_offset++;
                denied([&] { validate_restricted_site(table, method.id, site); });
                ++reads;
            }
        }
        const auto program = runtime::compile_calls(plan, statics);
        for (std::int32_t n : {0, 1}) {
            runtime::CallStatus status{};
            interp::Execution ledger{100000};
            const auto result = runtime::invoke_calls(program, statics, &n, 1, ledger, {}, &status, &services);
            CHECK(result == 1 - n && status.stress_collections);
        }
    }
    CHECK(reads);
    std::printf("validated %u read sites\n", reads);
    compare_spans(table, heap, statics, services);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3);
        const auto framework = std::filesystem::path(argv[2]);
        const metadata::CliImage user(view(read(argv[1])));
        const loader::FrameworkInput core(view(read(framework / "System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput facade(view(read(framework / "System.Runtime.dll")), "win-x64");
        const loader::FrameworkInput memory(view(read(framework / "System.Memory.dll")), "win-x64");
        run(types::BindingScope({&user, &core.image(), &facade.image(), &memory.image()},
                                {&core, &facade, &memory}));
        std::puts("String construction OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x il=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (int line) {
        std::fprintf(stderr, "String construction assertion at %d\n", line);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
