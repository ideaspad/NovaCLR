#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/stack_reference.h"
#include "il/verify.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using U32 = std::uint32_t;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct File {
    std::vector<std::uint8_t> data;
    explicit File(const char* path) {
        std::ifstream in(path, std::ios::binary);
        check(static_cast<bool>(in), path);
        data.assign(std::istreambuf_iterator<char>{in}, {});
    }
    Bytes bytes() const { return {data.data(), static_cast<U32>(data.size())}; }
};


void reject_nonreference(InstantiationTable& table, ir::ValueType left, ir::ValueType right) {
    // ldarg.0; brtrue.s right; ldarg.1; br.s join; right: ldarg.2;
    // join: pop; ldc.i4.0; ret
    const std::uint8_t code[]{0x02, 0x2d, 0x03, 0x03, 0x2b, 0x01, 0x04, 0x26, 0x16, 0x2a};
    il::ManagedInput input;
    const ir::ValueType integer{ir::Kind::I32, table.primitive(8)};
    input.arguments = {integer, left, right};
    input.result = integer;
    input.compatible = [](void*, ir::ValueType a, ir::ValueType b) { return a == b; };
    input.common_reference = [](void*, U32, U32) -> U32 {
        throw std::runtime_error("non-reference reached the reference join");
    };
    try {
        (void)il::verify({{code, sizeof(code)}, 3, 0, 1, false, true, nullptr, nullptr, &input});
    } catch (const Failure& f) {
        if (f.code == Error::BadImage && f.il_offset == 7) return;
        throw;
    }
    throw std::runtime_error("expected incompatible stack kinds");
}

void inspect(InstantiationTable& table) {
    const auto& scope = table.scope();
    const auto& user = scope.image(0);
    const auto seed = table.entry({0, user.resolve_i32("Boxed.Cases", "Left", "i32(i32)")});
    MethodId bound = 0;
    for (U32 i = 1; i <= user.tables().rows(6); ++i) {
        const auto m = user.method(0x06000000u | i);
        if (m.name == "Bound") bound = table.declared_method(table.method(seed).owner, m.token);
    }
    const auto maybe = table.method(bound).parameters.at(0);
    const auto byref_like = table.method(bound).parameters.at(1);
    const auto str = table.primitive(0x0e);
    const auto integer = table.primitive(8);
    const auto numeric = table.primitive(10);
    const auto object = table.primitive(0x1c);
    const auto contract = table.core_type("IFormattable");
    const auto token = table.core_type("DayOfWeek");
    const auto second = table.core_type("DateTimeKind");
    const auto join = [&](TypeId a, TypeId b, TypeId expected) {
        check(common_stack_reference(table, a, b) == expected &&
              common_stack_reference(table, b, a) == expected, "wrong symmetric object join");
        check(!expected || (can_cast(table, a, expected) && can_cast(table, b, expected)),
              "invalid reference upper bound");
    };
    check(!common_reference(table, str, integer) && !common_reference(table, integer, str),
          "ordinary value acquired reference permission");
    join(str, integer, object);
    join(integer, numeric, table.core_type("ValueType"));
    join(token, second, table.core_type("Enum"));
    join(token, integer, table.core_type("ValueType"));
    join(contract, str, 0);
    join(maybe, str, 0);
    join(byref_like, str, 0);
    join(table.byref(integer), str, 0);
    join(table.primitive(0x16), str, 0);
    join(table.primitive(1), str, 0);
    join(0, str, 0);
    const ir::ValueType text{ir::Kind::Ref, str};
    for (auto kind : {ir::Kind::I32, ir::Kind::ByRef, ir::Kind::Value}) {
        const ir::ValueType other{kind, kind == ir::Kind::Value ? maybe : integer};
        reject_nonreference(table, text, other);
        reject_nonreference(table, other, text);
    }
    std::puts("pairs\t11\torders=2\twrong-kinds=6");
}

void run(InstantiationTable& table, LayoutTable& layouts) {
    std::ifstream rows("expected.tsv");
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    std::string name;
    std::int32_t input, expected;
    U32 count = 0;
    while (rows >> name >> input >> expected) {
        const auto& user = table.scope().image(0);
        const auto token = user.resolve_i32("Boxed.Cases", name, "i32(i32)");
        const auto code = il::decode(user.body(token).il);
        check(std::any_of(code.begin(), code.end(), [](const auto& op) { return op.code == il::Code::Box; }),
              "missing actual boxing instruction");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        const auto program = runtime::compile_calls(plan, state);
        interp::Execution execution{100000};
        runtime::CallStatus status{};
        const auto output = runtime::invoke_calls(program, state, &input, 1, execution, {}, &status, &services);
        check(output == expected && status.stress_collections, "wrong output");
        std::printf("match\t%s\t%d\t%d\n", name.c_str(), input, output);
        ++count;
    }
    check(count == 12, "incomplete invocation matrix");
}
}

int main() {
    try {
        const File input("Boxes.dll");
        const metadata::CliImage user(input.bytes());
        const loader::FrameworkInput core(File("System.Private.CoreLib.dll").bytes(), "win-x64");
        const loader::FrameworkInput facade(File("System.Runtime.dll").bytes(), "win-x64");
        const loader::FrameworkInput collections(File("System.Collections.dll").bytes(), "win-x64");
        const BindingScope scope({&user, &core.image(), &facade.image(), &collections.image()},
                                 {&core, &facade, &collections});
        InstantiationTable table(scope);
        LayoutTable layouts(table);
        inspect(table);
        run(table, layouts);
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s %08x IL_%04x\n", f.reason, f.token, f.il_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
