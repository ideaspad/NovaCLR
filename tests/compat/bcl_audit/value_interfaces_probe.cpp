// Link against the same library as value_interfaces.py.
// Additional private images are in-memory copies. No framework file is changed.
#include "host/context.h"
#include "host/invoke.h"
#include "metadata/tables.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/registry.h"
#include "vm/typed/generic.h"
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

void binding(const Context& ctx, ModuleIndex& index, const char* name, const char* other, Kind kind) {
    const auto plan = ctx.compile(index, name);
    const auto second = ctx.compile(index, other);
    CHECK(plan.linked_calls.size() == 1 && second.linked_calls.size() == 1);
    const auto& edge = *plan.linked_calls.begin();
    const auto& graph = *edge.second;
    CHECK(!graph.conversion() && graph.conversion_constraint() >> 24 == 27 && graph.scoped());
    const auto pos = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& pair) {
        return pair.second.method->name == "LessOf";
    });
    CHECK(pos != plan.methods.end());
    const auto& caller = pos->second;
    CHECK(caller.method_arguments.size() == 1 && caller.method_arguments[0].kind == kind);
    const auto slot = caller.method_arguments[0];
    Module module(*plan.image);
    CHECK(slot.token >> 24 == 1 && named_numeric_argument(module, slot.token) == slot);
    const auto& root = graph.root();
    CHECK(root.function.method->name == "op_LessThan" && root.function.origin != plan.image);
    CHECK(root.slots.result == 2 && root.slots.parameters == std::vector<uint8_t>(2, 0x11));
    CHECK(root.function.signature.parameters == std::vector<Type>(2, Type{kind}));
    verify(module, plan, caller);
    verify_linked(root);
    for (int mutation = 0; mutation < 4; ++mutation) {
        auto copy = plan;
        auto& fn = copy.methods.at(pos->first);
        auto site = std::find_if(fn.code.begin(), fn.code.end(), [&](const auto& ins) {
            return ins.op == 0x28 && ins.operand == edge.first;
        });
        CHECK(site != fn.code.end());
        if (mutation == 0) copy.linked_calls.at(edge.first) = second.linked_calls.begin()->second;
        if (mutation == 1) fn.method_arguments.front().token = 0;
        if (mutation == 2) ++site->constraint;
        if (mutation == 3) ++site->il;
        try {
            verify(module, copy, fn);
            CHECK(false);
        } catch (const ir::Error& e) {
            CHECK(e.status == 3 && e.token == caller.method->token);
        }
    }
    if (kind == Kind::Decimal) return;
    const auto field = std::find_if(root.edges.begin(), root.edges.end(), [](const auto& pair) {
        return pair.second.field == LinkedField::WideUpper;
    });
    CHECK(field != root.edges.end());
    for (int mutation = 0; mutation < 3; ++mutation) {
        auto copy = root;
        auto& load = copy.edges.at(field->first);
        if (mutation == 0) load.field = LinkedField::WideLower;
        if (mutation == 1) load.signature.parameters.front() = {Kind::Decimal};
        if (mutation == 2) copy.slots.parameters.front() = 11;
        try {
            verify_linked(copy);
            CHECK(false);
        } catch (const ir::Error& e) {
            CHECK(e.status == 3);
        }
    }
}

void limits(const Context& ctx, const char* name, int32_t input, int32_t expected) {
    const auto method = ctx.method(name);
    const auto run = [&](uint32_t depth, uint64_t budget) {
        int32_t result = guard;
        interp::Options options;
        options.max_depth = depth;
        options.budget = budget;
        const auto status = host::invoke(ctx.id, method, &input, 1, &result, options);
        CHECK(status == 7 || !status);
        CHECK(result == (status ? guard : expected));
        return status;
    };
    uint32_t depth = 1;
    while (depth < 20 && run(depth, 4096)) ++depth;
    CHECK(depth > 3 && depth < 20 && run(depth - 1, 4096) == 7);
    uint32_t lo = 0, hi = 4096;
    while (hi - lo > 1) {
        const auto mid = lo + (hi - lo) / 2;
        if (run(depth, mid)) lo = mid;
        else hi = mid;
    }
    CHECK(lo > 1 && run(depth, lo) == 7 && !run(depth, hi));
    std::printf("PASS %s input=%d depth=%u steps=%u\n", name, input, depth, hi);
}

void mutations(const Bytes& app, const Bytes& facade, const Bytes& core) {
    const auto image = metadata::parse_image(core.data(), core.size());
    const auto& less = image.methods.at(0x17d8 - 1);
    const auto& other = image.methods.at(0x2961 - 1);
    const auto& maximum = image.methods.at(0x418 - 1);
    const auto& negative = image.methods.at(0x298a - 1);
    CHECK(less.name == "op_LessThan" && less.type == "System.Int128" &&
          other.name == less.name && other.type == "System.UInt128" &&
          maximum.name == "Max" && maximum.type == "System.Decimal" &&
          negative.type == "System.UInt128" && negative.il_size == 2);
    {
        // Use unsigned comparison on the high half, invert the Decimal
        // selection and change one explicit interface body in a private image.
        auto copy = core;
        CHECK(copy.at(less.il_offset + 12) == 0x32 && copy.at(maximum.il_offset + 10) == 0x2f &&
              copy.at(negative.il_offset) == 0x16);
        copy[less.il_offset + 12] = 0x37;
        copy[maximum.il_offset + 10] = 0x31;
        copy[negative.il_offset] = 0x17;
        Context ctx(app);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Int128Less"), INT32_MIN, 0, -1);
        ctx.run(ctx.method("UInt128Less"), INT32_MIN, 0, -1);
        ctx.run(ctx.method("DecimalMax"), -1, 0, -2146041155);
        ctx.run(ctx.method("Direct"), -1, 0, -2146041155);
        ctx.run(ctx.method("UInt128IsNegative"), 0, 0, 1);
    }
    {
        // The two structs have the same size but different field owners.
        auto copy = core;
        CHECK(copy.at(less.il_offset + 1) == 0x7b && copy.at(other.il_offset + 1) == 0x7b);
        std::copy_n(core.data() + other.il_offset + 2, 4, copy.data() + less.il_offset + 2);
        Context ctx(app);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Int128Less"), INT32_MIN, 5, 0);
        ctx.run(ctx.method("UInt128Less"), INT32_MIN, 0, -1);
    }
    {
        // Select closes both parameters as Int128. Even then, its constrained
        // operand cannot change from !!1 to !!0 on the original MemberRef.
        const auto caller = metadata::parse_image(app.data(), app.size());
        const auto prefix = [&](const char* name) {
            const auto it = std::find_if(caller.methods.begin(), caller.methods.end(), [&](const auto& m) {
                return m.type == "Entry" && m.name == name;
            });
            CHECK(it != caller.methods.end() && app.at(it->il_offset + 2) == 0xfe && app.at(it->il_offset + 3) == 0x16);
            return it->il_offset + 4;
        };
        auto copy = app;
        std::copy_n(app.data() + prefix("MaxOf"), 4, copy.data() + prefix("Select"));
        Context ctx(copy);
        ctx.load(facade);
        ctx.load(core);
        ctx.run(ctx.method("Choose"), 1, 5, 0);
        ctx.run(ctx.method("Int128MaxNumber"), 1, 0, -2147483109);
    }
}
}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto app = read(argv[1]), facade = read(argv[2]), core = read(argv[3]);
    mutations(app, facade, core);
    Context ctx(app);
    const auto method = ctx.method("Int128Less");
    ctx.run(method, INT32_MIN, 5, 0);
    ctx.load(core);
    ctx.run(method, INT32_MIN, 5, 0);
    ctx.load(facade);
    ctx.run(method, INT32_MIN, 0, 1);
    ctx.run(ctx.method("Choose"), 1, 0, -2147483109);
    ctx.run(ctx.method("MissingStatic"), 0, 0, 1);
    ModuleIndex index;
    binding(ctx, index, "Int128Less", "UInt128Less", Kind::Int128Bits);
    binding(ctx, index, "UInt128Less", "DecimalLess", Kind::UInt128Bits);
    binding(ctx, index, "DecimalLess", "Int128Less", Kind::Decimal);
    limits(ctx, "Int128MaxNumber", 1, -2147483109);
    limits(ctx, "Invalid", 1, -2147024810);
    limits(ctx, "CheckedInt", -1, -2146233066);
    ctx.load(facade);
    ctx.run(method, 1, 5, 0);
    std::puts("PASS 18 rejected plans, private IL, wrong owner, wrong self, late and duplicate facade");
    return 0;
}
