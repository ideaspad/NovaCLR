#include "bcl/net10/alignment_projection.h"
#include "bcl/net10/managed_services.h"
#include "il/decode.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Index = std::uint32_t;
using Facts = std::vector<ir::Fact>;

void check(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

template<class Action>
void reject(Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported) {
            return;
        }
        throw;
    }
    throw std::runtime_error("missing rejection");
}

types::MethodId resolve(types::InstantiationTable& table, types::MethodId caller, Index offset) {
    const auto def = table.method(caller).definition;
    for (const auto& op : il::decode(table.scope().image(def.image).body(def.token).il)) {
        if (op.il_offset == offset && op.code == il::Code::Call) {
            return table.bind_method(caller, op.operand);
        }
    }
    throw std::runtime_error("missing call");
}

struct Context {
    types::InstantiationTable& table;
    types::MethodId caller;
    Facts arguments;
};

// Isolate this closed helper from the rest of SpanHelpers.Memmove. Exercise
// the original mask and subtraction with the production verifier and slots.
interp::SlotCode verify(Context& context) {
    auto& table = context.table;
    const auto def = table.method(context.caller).definition;
    const auto body = table.scope().image(def.image).body(def.token);
    il::ManagedInput input;
    input.result = {ir::Kind::NativeInt, table.primitive(0x19)};
    input.arguments = {{ir::Kind::ByRef, table.primitive(5)}, input.result};
    input.argument_facts = context.arguments;
    input.bind = [](void* data, ir::ManagedOp op, Index token, Index offset) {
        auto& ctx = *static_cast<Context*>(data);
        auto target = ctx.table.bind_method(ctx.caller, token);
        check(op == ir::ManagedOp::Call &&
              alignment_projection(ctx.table, ctx.caller, target, offset, ctx.arguments),
              "unauthorized pointer binding");
        return ir::ManagedBinding{target, {}, {ir::Kind::NativeInt, ctx.table.primitive(0x19)},
                                  {{ir::Kind::ByRef, ctx.table.primitive(5)}},
                                  static_cast<Index>(Service::AddressAlignment)};
    };
    auto checked = il::verify({body.il, 2, 0, body.max_stack, body.init_locals,
                               true, &context, nullptr, &input});
    check(checked.instructions.size() == 8, "instruction count");
    auto code = interp::encode(checked);
    interp::verify_encoding(checked, code);
    return code;
}

void run_width(Context& ctx, Index width) {
    ctx.arguments[1].bits = width;
    const auto code = verify(ctx);
    auto& table = ctx.table;
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    const auto array = heap.allocate(table.szarray(table.primitive(5)), 64);
    vm::CallStack stack(1, code.slot_count);
    const vm::Slot args[] = {0, width};
    auto& frame = stack.enter({ctx.caller, table.method(ctx.caller).definition.token,
                               code.slot_count, 2}, args, 2);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    for (Index i = 0; i < 64; ++i) {
        const auto access = vm::ManagedAccess::elements(heap.heap(), array, i, 1);
        const auto raw = heap.heap().data(array).data + access.offset_bytes();
        const auto bits = reinterpret_cast<std::uintptr_t>(raw);
        values.set_address(0, access);
        interp::Execution budget{8};
        Index pc = 0;
        const auto resume = [&] { return interp::resume(code, frame.slots, pc, budget); };
        const auto load_argument = [&](Index slot) {
            const auto load = resume();
            check(load.op == ir::Op::Managed, "ldarg");
            const auto& copy = code.sites.at(load.y);
            check(copy.op == ir::ManagedOp::Copy && copy.source == slot, "argument copy");
            values.copy(copy.destination, copy.source);
            pc = load.next;
        };
        load_argument(0);
        const auto call = resume();
        check(call.op == ir::Op::Managed, "service stop");
        const auto& site = code.sites.at(call.y);
        check(site.il_offset == 1 && site.op == ir::ManagedOp::Call, "call position");
        const auto invoke = [&] { execute_service(site, values, heap, layouts); };
        values.set_bits(1, 128);
        reject(invoke);
        values.set_bits(1, width);
        invoke();
        check(values.load_bits(site.destination) == (bits & 63), "unexpected address bits");
        pc = call.next;
        load_argument(1);
        const auto ret = resume();
        check(ret.op == ir::Op::Managed && budget.executed == 8 && budget.il_offset == 11, "return ledger");
        const auto& result = code.sites.at(ret.y);
        check(result.op == ir::ManagedOp::Return, "managed return");
        check(values.load_bits(result.source) == (bits & (width - 1)), "wrong masked alignment");
        check(values.address(0).owner().address == array.address, "lost owner");
    }
}

void run(const char* path) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    const auto size = static_cast<std::streamoff>(file.tellg());
    check(size > 0 && size <= UINT32_MAX, "CoreLib size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), size);
    check(file.good(), "CoreLib read");
    const loader::FrameworkInput core({bytes.data(), static_cast<Index>(bytes.size())},
                                      "win-x64", loader::FrameworkRole::CoreLib);
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);
    // 10.0.14 win-x64 SpanHelpers.Memmove calls the closed byte helper.
    const auto move = table.entry({0, 0x06001eab});
    const auto helper = resolve(table, move, 0x141);
    const auto target = resolve(table, helper, 1);
    Context ctx{table, helper, {{}, {ir::FactKind::NativeUInt32, 64}}};
    reject([&] { classify_service_at(scope, table.method(helper).definition,
                                    table.method(target).definition); });
    check(!alignment_projection(table, helper, target, 2, ctx.arguments), "wrong offset");
    check(!alignment_projection(table, move, target, 1, ctx.arguments), "wrong consumer");
    check(!alignment_projection(table, helper, helper, 1, ctx.arguments), "wrong producer");
    check(!alignment_projection(table, helper, target, 1, {}), "no input facts");
    check(!alignment_projection(table, helper, target, 1, {{}, {}}), "unknown width");
    check(!alignment_projection(table, helper, target, 1, {{}, {ir::FactKind::I32, 64}}),
          "wrong operand type");
    for (Index width : {0u, 3u, 8u, 128u, UINT32_MAX}) {
        ctx.arguments[1].bits = width;
        check(!alignment_projection(table, helper, target, 1, ctx.arguments), "unsafe width");
    }
    for (Index width : {16u, 32u, 64u}) {
        run_width(ctx, width);
    }
    // A caller supplying the same declaration but replacing AND with OR
    // must never reach this projection through the framework adapter.
    const auto body = core.image().body(table.method(helper).definition.token);
    auto& mask = bytes.at(body.file_offset + 10);
    check(mask == 0x5f, "expected IL and");
    mask = 0x60;
    reject([&] {
        loader::FrameworkInput changed({bytes.data(), static_cast<Index>(bytes.size())},
                                        "win-x64", loader::FrameworkRole::CoreLib);
    });
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected System.Private.CoreLib.dll");
        run(argv[1]);
        std::puts("Alignment proof and eight IL operations passed for 3 widths x 64 offsets");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x il=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
