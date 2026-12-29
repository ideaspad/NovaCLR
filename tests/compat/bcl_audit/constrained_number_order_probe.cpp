// Link with the same novaclr library as the two hosts used by constrained_number_order.py.
// Additional private images are in-memory copies. No framework file is changed.
#include "host/context.h"
#include "host/invoke.h"
#include "metadata/tables.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/registry.h"
#include "vm/typed/module_index.h"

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
    ModuleIndex index;
    const auto plan = ctx.compile(index, "Max");
    const auto min = ctx.compile(index, "Min");
    CHECK(plan.external.size() == 1 && min.external.size() == 1);
    CHECK(ctx.compile(index, "Nested").external.size() == 2);
    CHECK(ctx.compile(index, "Repeated").external.size() == 1);
    CHECK(ctx.compile(index, "Scope").external.size() == 1);
    CHECK(ctx.compile(index, "Mixed").external.empty());
    CHECK(ctx.compile(index, "Floating").external.empty());
    const auto defaults = ctx.compile(index, "Defaults");
    CHECK(defaults.external.size() == 1);
    CHECK(defaults.external.begin()->second->program().functions.at(0).method->name == "Min");
    const auto& edge = *plan.external.begin();
    const auto key = edge.first;
    const auto& graph = edge.second->program();
    CHECK(graph.functions.size() == 3);
    const auto& root = graph.functions[0];
    CHECK(root.image->assembly_name == "System.Private.CoreLib" && (root.method->flags & 7u) == 1);
    CHECK(root.method->type == "System.Int32" &&
          root.method->name == "System.Numerics.INumber<System.Int32>.MaxNumber");
    CHECK(graph.functions[1].image == root.image && graph.functions[1].method->type == "System.Int32");
    CHECK(graph.functions[2].image == root.image && graph.functions[2].method->type == "System.Math");
    CHECK(graph.functions[1].method->name == "Max" && graph.functions[2].method->name == "Max");
    const auto caller = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& kv) {
        return kv.second.method->name == "High";
    });
    CHECK(caller != plan.methods.end());
    const auto& fn = caller->second;
    const auto pos = std::find_if(fn.code.begin(), fn.code.end(), [=](const Instruction& ins) {
        return ins.op == 0x28 && ins.constraint && ins.operand == key;
    });
    CHECK(pos != fn.code.end());
    Module module(*plan.image);
    verify(module, plan, fn);
    for (int change = 0; change < 5; ++change) {
        auto copy = plan;
        auto& function = copy.methods.at(caller->first);
        auto& ins = function.code.at(static_cast<size_t>(pos - fn.code.begin()));
        if (change == 0) copy.external.at(key) = min.external.begin()->second;
        if (change == 1) copy.calls.at(key).builtin = Builtin::GenericNumber;
        if (change == 2) ++ins.constraint;
        if (change == 3) ++ins.il;
        if (change == 4) function.method_arguments.at(0) = Type{Kind::F64};
        try {
            verify(module, copy, function);
            CHECK(false);
        } catch (const ir::Error& error) {
            CHECK(error.status == 3 && error.token == fn.method->token);
        }
    }
    std::puts("PASS explicit three-frame program, scoped slots, controls and 5 invalid plans");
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
    CHECK(invoke(4, 128) == 7 && !invoke(5, 128));
    uint64_t budget = 1;
    while (budget < 128 && invoke(5, budget) == 7) ++budget;
    CHECK(budget > 1 && budget < 128 && invoke(5, budget - 1) == 7 && !invoke(5, budget));
    const auto fault = ctx.method("Fault");
    ctx.run(fault, 0, 6, 0);
    CHECK(diagnostic().find("System.OverflowException") != std::string::npos);
    const int32_t args[]{0, 1};
    int32_t results[]{guard, guard};
    CHECK(novaclr_invoke_i32_batch(ctx.id, fault, args, 1, 2, results) == 6);
    CHECK(results[0] == guard && results[1] == guard && diagnostic().find("row=0") != std::string::npos);
    ctx.run(ctx.method("Callback"), 1, 0, 171);
    ctx.run(ctx.method("Caught"), 1, 0, 14);
    std::printf("PASS depth=5 steps=%llu exception, guarded outputs, callback and recovery\n",
                static_cast<unsigned long long>(budget));
}

void mutations(const Bytes& client, const Bytes& facade, const Bytes& original) {
    const auto image = metadata::parse_image(original.data(), original.size());
    const auto find = [&](const char* name) -> const metadata::Method& {
        const metadata::Method* found = nullptr;
        for (const auto& method : image.methods) {
            if (method.type != "System.Int32" || method.name != name) continue;
            CHECK(!found);
            found = &method;
        }
        CHECK(found);
        return *found;
    };
    const auto& high = find("System.Numerics.INumber<System.Int32>.MaxNumber");
    const auto& low = find("System.Numerics.INumber<System.Int32>.MinNumber");
    const auto& max = find("Max");
    const auto& min = find("Min");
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
    const auto a = mapping(high), b = mapping(low), unary = mapping(find("Sign"));
    const auto width = table.offset(25, a, 2) - table.offset(25, a, 1);
    CHECK(width == 2 || width == 4);
    // In separate images, swap MethodImpl rows, explicit forwarder operands
    // and finally the downstream Math operands. All three must be consumed.
    for (int step = 0; step < 3; ++step) {
        auto copy = original;
        if (step == 0) {
            for (size_t i = 0; i < width; ++i)
                std::swap(copy[table.offset(25, a, 1) + i], copy[table.offset(25, b, 1) + i]);
        } else {
            const auto& left = step == 1 ? high : max;
            const auto& right = step == 1 ? low : min;
            CHECK(left.il_size == 8 && right.il_size == 8 && original[left.il_offset + 2] == 0x28 &&
                  original[right.il_offset + 2] == 0x28);
            for (size_t i = 3; i < 7; ++i) std::swap(copy[left.il_offset + i], copy[right.il_offset + i]);
        }
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Max"), 1, 0, 1);
        ctx.run(ctx.method("Min"), 1, 0, 1);
        ctx.run(ctx.method("Callback"), 1, 0, 527);
        ctx.run(ctx.method("Caught"), 1, 0, INT32_MAX - 5);
        ctx.run(ctx.method("Fault"), 0, 0, INT32_MAX);
    }
    for (int step = 0; step < 4; ++step) {
        auto copy = original;
        if (step == 0) copy[high.il_offset] = 0x14;
        if (step == 1) std::copy_n(original.data() + table.offset(25, unary, 1), width,
                                   copy.data() + table.offset(25, a, 1));
        if (step == 2) std::copy_n(original.data() + table.offset(25, a, 2), width,
                                   copy.data() + table.offset(25, b, 2));
        if (step == 3) std::copy_n(original.data() + table.offset(25, b, 2), width,
                                   copy.data() + table.offset(25, a, 2));
        Context ctx(client);
        ctx.load(copy);
        ctx.load(facade);
        ctx.run(ctx.method("Max"), 1, step == 1 || step == 2 ? 3 : 5, 0);
        ctx.run(ctx.method("Floating"), 1, 0, 2);
    }
    std::puts("PASS map and both forwarding levels consumed, bad IL, unary, duplicate and missing maps refused");
}

}  // namespace

int main(int argc, char** argv) {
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
