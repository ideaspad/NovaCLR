// Link against the same library as integer_ranges.py.
// Additional private images are in-memory copies. No framework file is changed.
#include "host/context.h"
#include "host/invoke.h"
#include "metadata/tables.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/registry.h"
#include "vm/typed/module_index.h"
#include "vm/typed/linked_scalar.h"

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

void reject_cross_bindings(ModuleIndex& index, const Context& ctx, const char* entry, const char* other) {
    const auto plan = ctx.compile(index, entry);
    const auto alternate = ctx.compile(index, other);
    CHECK(plan.linked_calls.size() == 2 && alternate.linked_calls.size() == 2);
    const auto it = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& pair) {
        return pair.second.method->name == "Range";
    });
    CHECK(it != plan.methods.end());
    Module module(*plan.image);
    verify(module, plan, it->second);
    for (const auto& pair : plan.linked_calls) {
        const auto member = plan.calls.at(pair.first).method;
        const auto match = std::find_if(alternate.linked_calls.begin(), alternate.linked_calls.end(),
            [&](const auto& kv) { return alternate.calls.at(kv.first).method == member; });
        CHECK(match != alternate.linked_calls.end());
        const auto& root = pair.second->root();
        CHECK(root.arguments.empty() && root.slots.parameters == Bytes(2, root.slots.result));
        CHECK(root.function.method != match->second->root().function.method);
        CHECK(root.edges.size() == 1 && root.edges.at(2).target->function.method->type == root.function.method->type);
        verify_linked(root);
        const auto wrong_member = std::find_if(plan.linked_calls.begin(), plan.linked_calls.end(),
            [&](const auto& kv) { return kv.first != pair.first; });
        for (const auto& wrong : {match->second, wrong_member->second}) {
            auto copy = plan;
            copy.linked_calls.at(pair.first) = wrong;
            try {
                verify(module, copy, copy.methods.at(it->first));
                CHECK(false);
            } catch (const ir::Error& e) {
                CHECK(e.status == 3 && e.token == it->second.method->token);
            }
        }
    }
}

void budgets(const Context& ctx, const char* name, uint32_t depth) {
    const auto method = ctx.method(name);
    const int32_t input = 0;
    const auto invoke = [&](uint32_t max_depth, uint64_t budget) {
        int32_t result = guard;
        interp::Options options;
        options.max_depth = max_depth;
        options.budget = budget;
        const auto status = host::invoke(ctx.id, method, &input, 1, &result, options);
        CHECK(status == 7 || !status);
        CHECK(result == (status ? guard : 13));
        return status;
    };
    CHECK(invoke(depth - 1, 256) == 7 && !invoke(depth, 256));
    uint64_t fuel = 1;
    while (fuel < 256 && invoke(depth, fuel) == 7) ++fuel;
    CHECK(fuel > 1 && fuel < 256 && invoke(depth, fuel - 1) == 7 && !invoke(depth, fuel));
    std::printf("PASS %s depth=%u steps=%llu\n", name, depth, static_cast<unsigned long long>(fuel));
}

void mutations(const Bytes& client, const Bytes& facade, const Bytes& core) {
    const auto image = metadata::parse_image(core.data(), core.size());
    {
        // Substitute a nested Min call only inside UInt32's explicit MaxNumber.
        // A generic adapter or an interface default would hide this change.
        const auto& upper = image.methods.at(0x282e - 1);
        const auto& lower = image.methods.at(0x2830 - 1);
        CHECK(upper.type == "System.UInt32" && lower.type == upper.type &&
              upper.il_size == 8 && lower.il_size == 8);
        auto copy = core;
        CHECK(copy.at(upper.il_offset + 2) == 0x28 && copy.at(lower.il_offset + 2) == 0x28);
        std::copy_n(core.data() + lower.il_offset + 3, 4, copy.data() + upper.il_offset + 3);
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("RangeUInt32"), 0, 0, 0);
        ctx.run(ctx.method("LimitUInt32"), 0, 0, 13);
    }
    {
        // Public Int32 and private UInt32 implementations both consume IL.
        auto copy = core;
        for (auto rid : {0x16a5u, 0x282cu}) {
            const auto& method = image.methods.at(rid - 1);
            CHECK(copy.at(method.il_offset) == 0x02);
            copy[method.il_offset] = 0x03;
        }
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("LimitInt32"), 42, 0, -37);
        ctx.run(ctx.method("SignedUInt32"), 123, 0, 0);
    }
    {
        // SpecialName is not valid on the INumber.Clamp declaration.
        const metadata::PeView pe(core);
        const metadata::Tables tables(pe);
        const auto flags = tables.offset(6, 0x326e, 2);
        auto copy = core;
        CHECK(image.methods.at(0x326e - 1).name == "Clamp" && !(copy.at(flags + 1) & 8u));
        copy.at(flags + 1) |= 8u;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("LimitInt32"), 0, 5, 0);
        ctx.run(ctx.method("RangeUInt32"), 0, 0, 13);
    }
    {
        // Swapping a UInt32 formal with Int32 retains its evaluation-stack width.
        const auto& method = image.methods.at(0x282b - 1);
        CHECK(method.type == "System.UInt32" && method.name == "Clamp" && method.signature_size == 6);
        auto copy = core;
        const auto at = method.signature_offset + 5;
        CHECK(copy.at(at) == 9);
        copy.at(at) = 8;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("LimitUInt32"), 0, 5, 0);
        ctx.run(ctx.method("RangeUInt32"), 0, 0, 13);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto client = read(argv[1]), facade = read(argv[2]), core = read(argv[3]);
    mutations(client, facade, core);
    Context ctx(client);
    ctx.load(core);
    ModuleIndex index;
    const auto limit = ctx.method("LimitUInt32");
    ctx.run(limit, 0, 5, 0);
    ctx.run(ctx.method("LimitInt32"), 42, 0, 42);
    ctx.load(facade);
    ctx.run(limit, 0, 0, 13);
    ctx.run(ctx.method("SignedUInt32"), 123, 0, 123);
    ctx.run(ctx.method("LimitInt32"), 42, 0, 42);
    CHECK(ctx.compile(index, "RangeInt32").external.size() == 2);
    CHECK(ctx.compile(index, "OwnerInt").linked_calls.size() == 3);
    CHECK(ctx.compile(index, "OwnerOrder").linked_calls.size() == 3);
    budgets(ctx, "LimitUInt32", 4);
    budgets(ctx, "RangeUInt32", 5);
    reject_cross_bindings(index, ctx, "RangeSByte", "RangeByte");
    reject_cross_bindings(index, ctx, "RangeUInt16", "RangeInt16");
    reject_cross_bindings(index, ctx, "RangeUInt32", "RangeUInt16");
    reject_cross_bindings(index, ctx, "RangeInt64", "RangeUInt64");
    reject_cross_bindings(index, ctx, "RangeIntPtr", "RangeInt64");
    reject_cross_bindings(index, ctx, "RangeUIntPtr", "RangeUInt64");
    std::puts("PASS 24 rejected plans, three IL substitutions, invalid flags and type, late facade and recovery");
    return 0;
}
