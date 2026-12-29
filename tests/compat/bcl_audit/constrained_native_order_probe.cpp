// Link with the same novaclr library as the two hosts used by constrained_native_order.py.
// Additional private images are in-memory copies. No framework file is changed.
#include "host/context.h"
#include "host/invoke.h"
#include "metadata/tables.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/registry.h"
#include "vm/typed/module_index.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/static_interface_target.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;
#include "constrained_order_context.inc"

void plans(const Context& ctx) {
    ModuleIndex index, other;
    const auto plan = ctx.compile(index, "Max");
    const auto min = ctx.compile(index, "Min");
    const auto foreign = ctx.compile(other, "Max");
    CHECK(plan.external.empty() && plan.linked_calls.size() == 1);
    CHECK(min.linked_calls.size() == 1 && foreign.linked_calls.size() == 1);
    CHECK(ctx.compile(index, "Nested").linked_calls.size() == 2);
    CHECK(ctx.compile(index, "Repeated").linked_calls.size() == 1);
    CHECK(ctx.compile(index, "Scope").linked_calls.size() == 1);
    CHECK(ctx.compile(index, "Mixed").linked_calls.size() == 1);
    CHECK(ctx.compile(index, "Floating").linked_calls.empty());
    const auto& entry = *plan.linked_calls.begin();
    const auto key = entry.first;
    const auto& root = entry.second->root();
    const auto& alt = min.linked_calls.begin()->second->root();
    const auto& second = foreign.linked_calls.begin()->second->root();
    CHECK(root.function.origin && root.function.origin->assembly_name == "System.Private.CoreLib");
    CHECK(root.function.method->type == "System.Numerics.INumber`1" && root.function.method->name == "MaxNative");
    CHECK(root.function.method->token == 0x06003272 && alt.function.method->token == 0x06003275);
    CHECK(root.slots.result == 8 && root.slots.parameters == Bytes({8, 8}));
    CHECK(root.arguments.declaring == Bytes{8} && root.arguments.method.empty() && root.arguments.enum_types.empty());
    CHECK(root.edges.size() == 1 && alt.edges.size() == 1 && second.edges.size() == 1);
    const auto at = root.edges.begin()->first;
    const auto& edge = root.edges.at(at);
    CHECK(edge.kind == LinkedKind::Call && !edge.service && edge.target);
    const auto& child = *edge.target;
    CHECK(child.module == root.module && child.function.origin == root.function.origin);
    CHECK(child.function.method->type == "System.Int32" && child.function.method->token == 0x06001696);
    CHECK(alt.edges.begin()->second.target->function.method->token == 0x06001694);
    CHECK(child.slots.result == 2 && child.slots.parameters == Bytes({8, 8}));
    CHECK(child.arguments.empty() && child.edges.empty());
    verify_linked(root);
    verify_linked(child);
    const auto caller = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& kv) {
        return kv.second.method->name == "High";
    });
    CHECK(caller != plan.methods.end());
    const auto& fn = caller->second;
    const auto site = std::find_if(fn.code.begin(), fn.code.end(), [=](const Instruction& ins) {
        return ins.op == 0x28 && ins.operand == key;
    });
    CHECK(site != fn.code.end() && site->constraint && site->constraint == entry.second->conversion_constraint());
    Module module(*plan.image);
    verify(module, plan, fn);
    for (int change = 0; change < 8; ++change) {
        auto copy = plan;
        auto& function = copy.methods.at(caller->first);
        auto& ins = function.code.at(static_cast<size_t>(site - fn.code.begin()));
        if (change == 0) copy.linked_calls.at(key) = min.linked_calls.begin()->second;
        if (change == 1) copy.linked_calls.at(key) = foreign.linked_calls.begin()->second;
        if (change == 2) copy.calls.at(key).builtin = Builtin::GenericNumber;
        if (change == 3) ++ins.constraint;
        if (change == 4) ++ins.il;
        if (change == 5) function.method_arguments.at(0) = Type{Kind::F64};
        if (change == 6) ins.constraint = 0;
        if (change == 7) copy.linked_calls.erase(key);
        try {
            verify(module, copy, function);
            CHECK(false);
        } catch (const ir::Error& error) {
            CHECK(error.status == 3 && error.token == fn.method->token);
        }
    }
    const auto nested = std::find_if(root.function.code.begin(), root.function.code.end(),
                                    [=](const Instruction& ins) { return ins.il == at; });
    CHECK(nested != root.function.code.end() && nested->constraint && nested->op == 0x28);
    for (int change = 0; change < 24; ++change) {
        auto copy = root;
        auto target = child;
        auto& binding = copy.edges.at(at);
        auto& ins = copy.function.code.at(static_cast<size_t>(nested - root.function.code.begin()));
        binding.target = &target;
        if (change == 0) binding.target = nullptr;
        if (change == 1) binding.target = alt.edges.begin()->second.target;
        if (change == 2) binding.target = second.edges.begin()->second.target;
        if (change == 3) ++ins.operand;
        if (change == 4) ++ins.il;
        if (change == 5) ++ins.constraint;
        if (change == 6) ins.constraint = 0;
        if (change == 7) copy.arguments.declaring[0] = 9;
        if (change == 8) copy.arguments.method.swap(copy.arguments.declaring);
        if (change == 9) target.slots.result = 8;
        if (change == 10) target.slots.parameters[0] = 9;
        if (change == 11) target.function.origin = plan.image;
        if (change == 12) target.bindings = nullptr;
        if (change == 13) target.arguments.declaring = {8};
        if (change == 14) binding.service = target.function.method;
        if (change == 15) binding.kind = LinkedKind::Capability;
        if (change == 16) binding.element = 8;
        if (change == 17) ins.tail = true;
        if (change == 18) copy.edges.clear();
        if (change == 19) ++target.function.owner;
        if (change == 20) target.scope.image = plan.image;
        if (change == 21) ++target.scope.entry;
        if (change == 22) binding.signature.result = target.function.signature.result =
            target.slots.signature.result = Type{Kind::F64};
        if (change == 23) copy.arguments.enum_types.push_back({plan.image, 0x02000001});
        try {
            verify_linked(copy);
            std::fprintf(stderr, "accepted altered binding %d\n", change);
            CHECK(false);
        } catch (const ir::Error& error) {
            CHECK(error.status == 3 && error.token == root.function.method->token);
        }
    }
    std::puts("PASS two original frames, 8 invalid outer plans and 24 invalid constrained comparison plans");
}

void execution(const Context& ctx) {
    const auto method = ctx.method("Max");
    const int32_t input = 1;
    const auto invoke = [&](uint32_t depth, uint64_t budget) {
        int32_t value = guard;
        interp::Options options;
        options.max_depth = depth;
        options.budget = budget;
        const auto status = host::invoke(ctx.id, method, &input, 1, &value, options);
        CHECK(status == 7 || !status);
        CHECK(value == (status ? guard : 7));
        return status;
    };
    CHECK(invoke(3, 128) == 7 && !invoke(4, 128));
    uint64_t budget = 1;
    while (budget < 128 && invoke(4, budget) == 7) ++budget;
    CHECK(budget == 18 && invoke(4, budget - 1) == 7 && !invoke(4, budget));
    const auto fault = ctx.method("Fault");
    ctx.run(fault, 0, 6, 0);
    CHECK(diagnostic().find("System.OverflowException") != std::string::npos);
    const int32_t args[]{0, 1};
    int32_t results[]{guard, guard};
    CHECK(novaclr_invoke_i32_batch(ctx.id, fault, args, 1, 2, results) == 6);
    CHECK(results[0] == guard && results[1] == guard && diagnostic().find("row=0") != std::string::npos);
    ctx.run(ctx.method("Callback"), 1, 0, 171);
    ctx.run(ctx.method("Caught"), 1, 0, 14);
    std::printf("PASS depth=4 steps=%llu exception, guarded outputs, callback and recovery\n",
                static_cast<unsigned long long>(budget));
}

void mutations(const Bytes& client, const Bytes& facade, const Bytes& original) {
    const auto image = metadata::parse_image(original.data(), original.size());
    const auto find = [&](const char* owner, const char* name) -> const metadata::Method& {
        const metadata::Method* found = nullptr;
        for (const auto& method : image.methods) {
            if (method.type != owner || method.name != name) continue;
            CHECK(!found);
            found = &method;
        }
        CHECK(found);
        return *found;
    };
    constexpr auto number = "System.Numerics.INumber`1";
    constexpr auto scalar = "System.Int32";
    const auto& high = find(number, "MaxNative");
    const auto& low = find(number, "MinNative");
    const auto& gt = find(scalar,
        "System.Numerics.IComparisonOperators<System.Int32,System.Int32,System.Boolean>.op_GreaterThan");
    const auto& lt = find(scalar,
        "System.Numerics.IComparisonOperators<System.Int32,System.Int32,System.Boolean>.op_LessThan");
    const auto& other = find("System.UInt32",
        "System.Numerics.IComparisonOperators<System.UInt32,System.UInt32,System.Boolean>.op_GreaterThan");
    const metadata::PeView pe(original);
    const metadata::Tables table(pe);
    const auto mapping = [&](const metadata::Method& target) {
        uint32_t found = 0;
        for (uint32_t row = 1; row <= table.count(25); ++row) {
            if (table.get(25, row, 1) != ((target.token & 0xffffffu) << 1)) continue;
            CHECK(!found && (table.get(25, row, 2) & 1u));
            found = row;
        }
        CHECK(found);
        return found;
    };
    const auto a = mapping(gt), b = mapping(lt), max = mapping(find(scalar, "Max"));
    const auto width = table.offset(25, a, 2) - table.offset(25, a, 1);
    CHECK(width == 2 || width == 4);
    CHECK(high.il_size == 19 && low.il_size == high.il_size && gt.il_size == lt.il_size);
    CHECK(original[high.il_offset + 2] == 0xfe && original[high.il_offset + 3] == 0x16 &&
          original[high.il_offset + 8] == 0x28 && original[high.il_offset + 13] == 0x2d);
    const auto swap = [](Bytes& bytes, size_t x, size_t y, size_t n) {
        for (size_t i = 0; i < n; ++i) std::swap(bytes[x + i], bytes[y + i]);
    };
    for (int step = 0; step < 4; ++step) {
        auto copy = original;
        if (step == 0) swap(copy, table.offset(25, a, 1), table.offset(25, b, 1), width);
        if (step == 1) swap(copy, high.il_offset + 9, low.il_offset + 9, 4);
        if (step == 2) swap(copy, gt.il_offset, lt.il_offset, gt.il_size);
        if (step == 3) copy[high.il_offset + 13] = copy[low.il_offset + 13] = 0x2c;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Max"), 1, 0, 1);
        ctx.run(ctx.method("Min"), 1, 0, 1);
        ctx.run(ctx.method("Callback"), 1, 0, 527);
        ctx.run(ctx.method("Caught"), 1, 0, INT32_MAX - 5);
        ctx.run(ctx.method("Fault"), 0, 0, INT32_MAX);
    }
    std::puts("PASS swapped MethodImpl, operand, child IL and default branch consumed in normal, callback and EH paths");
    constexpr uint32_t ref = 0x0f80;
    CHECK(table.string(table.get(10, ref, 1)) == "op_GreaterThan");
    const auto owner = table.get(10, ref, 0);
    CHECK((owner & 7u) == 4);
    const auto type = table.blob(table.get(27, owner >> 3, 0));
    CHECK(type.size > 6 && original[type.offset + type.size - 1] == 2);
    const auto name_size = table.offset(10, ref, 2) - table.offset(10, ref, 1);
    CHECK(name_size == table.offset(6, 1, 4) - table.offset(6, 1, 3));
    const auto mapped = [&](uint32_t row) { return table.get(25, row, 2) >> 1; };
    for (int step = 0; step < 10; ++step) {
        auto copy = original;
        const auto replace = [&](size_t to, size_t from, size_t n) {
            std::copy_n(original.data() + from, n, copy.data() + to);
        };
        if (step == 0) std::fill_n(copy.data() + high.il_offset + 2, 6, uint8_t{0});
        if (step == 1) copy[type.offset + type.size - 1] = 8; // I4 cannot stand in for Boolean.
        if (step == 2) replace(table.offset(25, a, 1), table.offset(25, max, 1), width);
        if (step == 3) replace(table.offset(25, b, 2), table.offset(25, a, 2), width);
        if (step == 4) replace(table.offset(25, a, 2), table.offset(25, b, 2), width);
        if (step == 5) replace(table.offset(25, a, 1), table.offset(25, mapping(other), 1), width);
        if (step == 6) replace(table.offset(10, mapped(max), 1), table.offset(6, high.token & 0xffffffu, 3), name_size);
        if (step == 7) replace(table.offset(10, mapped(b), 1), table.offset(6, high.token & 0xffffffu, 3), name_size);
        if (step == 8) copy[high.il_offset] = 0x14;
        if (step == 9) copy[gt.il_offset] = 0x14;
        Context ctx(client);
        ctx.load(copy);
        ctx.load(facade);
        const auto handle = ctx.method("Max");
        int32_t result = guard;
        const int32_t input = 1;
        const auto status = novaclr_invoke_i32(ctx.id, handle, &input, 1, &result);
        std::printf("change=%d status=%d %s\n", step, status, diagnostic().c_str());
        constexpr int expected[] = {5, 5, 5, 3, 5, 3, 5, 5, 3, 3};
        const auto caller = step == 8 ? "0x06003272" : step == 9 ? "0x06001696" : "0x06000001";
        CHECK(status == expected[step] && result == guard);
        CHECK(diagnostic().find(std::string(caller) + " IL_0002") != std::string::npos);
        ctx.run(ctx.method("Floating"), 1, 0, 2);
    }
    std::puts("PASS 10 invalid image projections refused with guarded result and control recovery");
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    CHECK(argc == 4);
    const auto client = read(argv[1]);
    const auto facade = read(argv[2]);
    const auto core = read(argv[3]);
    for (bool reverse : {false, true}) {
        Context ctx(client);
        const auto handle = ctx.method("Max");
        ctx.run(handle, 1, 0, 7);
        ctx.load(reverse ? core : facade);
        ctx.run(handle, 1, reverse ? 0 : 5, 7);
        ctx.load(reverse ? facade : core);
        ctx.run(handle, 1, 0, 7);
        CHECK(ctx.method("Max") == handle);
        if (!reverse) {
            plans(ctx);
            execution(ctx);
        }
        ctx.load(reverse ? core : facade);
        ctx.run(handle, 1, 5, 0);
    }
    std::puts("PASS same handle under missing, partial, complete and duplicate dependencies");
    mutations(client, facade, core);
    return 0;
}
