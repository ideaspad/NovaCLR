// Link against the same library as integer_create_values.py.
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
    const auto alternate = ctx.compile(index, other);
    CHECK(plan.linked_calls.size() == 1 && alternate.linked_calls.size() == 1);
    const auto pos = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& pair) {
        return pair.second.method->name == "Checked";
    });
    CHECK(pos != plan.methods.end());
    Module module(*plan.image);
    const auto& caller = pos->second;
    CHECK(caller.method_arguments.size() == 2 && caller.method_arguments[1].kind == kind);
    const auto slot = caller.method_arguments[1];
    CHECK(slot.token >> 24 == 1 && named_numeric_argument(module, slot.token) == slot);
    const auto& edge = *plan.linked_calls.begin();
    const auto& graph = *edge.second;
    CHECK(graph.conversion() && graph.conversion_constraint() >> 24 == 27 && graph.scoped());
    const auto& root = graph.root();
    CHECK(root.function.signature.result == Type{kind} && root.slots.result == 0x11 &&
          root.function.method->name == "CreateChecked" && root.function.origin != plan.image);
    verify(module, plan, caller);
    for (int mutation = 0; mutation < 5; ++mutation) {
        auto copy = plan;
        auto& fn = copy.methods.at(pos->first);
        auto site = std::find_if(fn.code.begin(), fn.code.end(), [&](const auto& ins) {
            return ins.op == 0x28 && ins.operand == edge.first;
        });
        CHECK(site != fn.code.end());
        if (mutation == 0) copy.linked_calls.at(edge.first) = alternate.linked_calls.begin()->second;
        if (mutation == 1) fn.method_arguments[1].token = 0;
        if (mutation == 2) std::swap(fn.method_arguments.front(), fn.method_arguments.back());
        if (mutation == 3) ++site->constraint;
        if (mutation == 4) ++site->il;
        try {
            verify(module, copy, fn);
            CHECK(false);
        } catch (const ir::Error& e) {
            CHECK(e.status == 3 && e.token == caller.method->token);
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
    const auto ctor = [&](const char* name) {
        const auto it = std::find_if(image.methods.begin(), image.methods.end(), [&](const auto& m) {
            return m.type == name && m.name == ".ctor" && m.il_size == 15 && m.signature_size == 5 &&
                core.at(m.signature_offset + 3) == 11 && core.at(m.signature_offset + 4) == 11;
        });
        CHECK(it != image.methods.end() && core.at(it->il_offset + 1) == 4 && core.at(it->il_offset + 2) == 0x7d);
        return it->il_offset;
    };
    const auto signed_ctor = ctor("System.Int128");
    const auto unsigned_ctor = ctor("System.UInt128");
    {
        // This private constructor now stores the high word twice. The
        // constrained and direct calls must both consume its new lower word.
        auto copy = core;
        copy.at(signed_ctor + 1) = 3;
        Context ctx(app);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("OwnerInt"), 37, 0, 0);
        ctx.run(ctx.method("Direct"), 37, 0, 0);
        ctx.run(ctx.method("Saturated"), 37, 0, 37);
    }
    {
        // Identical width and layout cannot confer access to a foreign field.
        auto copy = core;
        std::copy_n(core.data() + unsigned_ctor + 3, 4, copy.data() + signed_ctor + 3);
        Context ctx(app);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("OwnerInt"), 37, 3, 0);
        ctx.run(ctx.method("Saturated"), 37, 0, 37);
    }
    {
        const auto caller = metadata::parse_image(app.data(), app.size());
        const auto prefix = [&](const char* name) {
            const auto it = std::find_if(caller.methods.begin(), caller.methods.end(), [&](const auto& m) {
                return m.type == "Entry" && m.name == name;
            });
            CHECK(it != caller.methods.end() && app.at(it->il_offset + 1) == 0xfe && app.at(it->il_offset + 2) == 0x16);
            return it->il_offset + 3;
        };
        // Replace !!1 with !!0 while keeping the original constructed MemberRef.
        auto copy = app;
        std::copy_n(app.data() + prefix("Saturating"), 4, copy.data() + prefix("Checked"));
        Context ctx(copy);
        ctx.load(facade);
        ctx.load(core);
        ctx.run(ctx.method("UInt128CheckedInt32"), 37, 5, 0);
        ctx.run(ctx.method("Saturated"), 37, 0, 37);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto app = read(argv[1]), facade = read(argv[2]), core = read(argv[3]);
    mutations(app, facade, core);
    Context ctx(app);
    const auto method = ctx.method("OwnerInt");
    ctx.run(method, 37, 5, 0);
    ctx.load(core);
    ctx.run(method, 37, 5, 0);
    ctx.load(facade);
    ctx.run(method, 37, 0, 37);
    ModuleIndex index;
    binding(ctx, index, "Int128CheckedInt32", "UInt128CheckedInt32", Kind::Int128Bits);
    binding(ctx, index, "UInt128CheckedInt32", "DecimalCheckedInt32", Kind::UInt128Bits);
    binding(ctx, index, "DecimalCheckedInt32", "DecimalCheckedUInt32", Kind::Decimal);
    limits(ctx, "Int128CheckedInt32", 1, 1);
    limits(ctx, "UInt128CheckedInt32", -1, 2146233065);
    limits(ctx, "DecimalCheckedInt32", 1, 1);
    ctx.load(facade);
    ctx.run(method, 37, 5, 0);
    std::puts("PASS 15 rejected plans, private IL, wrong owner, wrong self, late and duplicate facade");
    return 0;
}
