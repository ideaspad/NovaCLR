// Link with the same novaclr library as the two hosts used by native_integer_clamp.py.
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

struct Case {
    const char* entry;
    const char* type;
    uint8_t tag;
    int32_t plain;
    int32_t altered;
};

constexpr Case cases[] = {
    {"Signed8", "System.SByte", 4, 0, -17}, {"Unsigned8", "System.Byte", 5, 71, 0},
    {"Signed16", "System.Int16", 6, 0, -841}, {"Unsigned16", "System.UInt16", 7, 903, 0},
    {"Signed32", "System.Int32", 8, 0, -39001}, {"Unsigned32", "System.UInt32", 9, 74002, 0},
    {"Signed64", "System.Int64", 10, 0, 339}, {"Unsigned64", "System.UInt64", 11, 393285933, 0},
    {"SignedPointer", "System.IntPtr", 24, 0, 718}, {"UnsignedPointer", "System.UIntPtr", 25, 1111, 0},
};

void reject(const LinkedFunction& root, const LinkedFunction& other, uint8_t tag) {
    for (int i = 0; i < 14; ++i) {
        auto copy = root;
        auto& edges = copy.edges;
        auto& cmp = edges.at(2);
        auto& helper = edges.at(17);
        auto& upper = edges.at(24);
        auto& lower = edges.at(36);
        auto nested = *upper.target;
        auto fail = *helper.target;
        auto op = *cmp.target;
        cmp.target = &op;
        upper.target = &nested;
        helper.target = &fail;
        if (i == 0) cmp.target = other.edges.at(2).target;
        if (i == 1) copy.arguments.declaring[0] = tag;
        if (i == 2) copy.slots.parameters[2] = tag;
        if (i == 3) op.slots.parameters[1] = tag;
        if (i == 4) copy.arguments.method.swap(copy.arguments.declaring);
        if (i == 5) helper.target = other.edges.at(17).target;
        if (i == 6) fail.slots.parameters[0] = tag;
        if (i == 7) upper.target = other.edges.at(24).target;
        if (i == 8) lower.target = other.edges.at(36).target;
        if (i == 9) nested.arguments.method.swap(nested.arguments.declaring);
        if (i == 10) std::swap(upper, lower);
        if (i == 11) nested.slots.result = tag;
        if (i == 12) fail.arguments.declaring.push_back(tag);
        if (i == 13) helper.service = fail.function.method;
        try {
            verify_linked(copy);
            CHECK(false);
        } catch (const ir::Error& e) {
            CHECK(e.status == 3 && e.token == root.function.method->token);
        }
    }
}

void compare(ModuleIndex& index, const Context& ctx, const Case& item, const Case& opposite) {
    const auto plan = ctx.compile(index, item.entry);
    const auto second = ctx.compile(index, opposite.entry);
    CHECK(plan.linked_calls.size() == 1 && second.linked_calls.size() == 1);
    const auto pos = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& kv) {
        return kv.second.method->name == "Range";
    });
    CHECK(pos != plan.methods.end());
    Module module(*plan.image);
    verify(module, plan, pos->second);
    const auto& root = plan.linked_calls.begin()->second->root();
    const auto& alt = second.linked_calls.begin()->second->root();
    CHECK(root.arguments.declaring == Bytes{item.tag} && root.arguments.method.empty());
    CHECK(root.slots.parameters == Bytes(3, item.tag) && root.slots.result == item.tag);
    CHECK(root.function.method->name == "ClampNative" && root.edges.size() == 4);
    const auto& op = *root.edges.at(2).target;
    const auto& fail = *root.edges.at(17).target;
    const auto& high = *root.edges.at(24).target;
    const auto& low = *root.edges.at(36).target;
    CHECK(op.function.method->type == item.type && op.slots.result == 2 && op.arguments.empty());
    CHECK(fail.function.method->name == "ThrowMinMaxException" && fail.slots.result == 1);
    CHECK(high.function.method->name == "MaxNative" && low.function.method->name == "MinNative");
    CHECK(high.arguments == root.arguments && low.arguments == root.arguments);
    CHECK(high.edges.at(2).target == &op && low.edges.at(2).target->function.method->type == item.type);
    CHECK(low.edges.at(2).target->function.method != op.function.method);
    for (auto child : {&op, &fail, &high, &low, low.edges.at(2).target}) {
        CHECK(child->function.origin == root.function.origin && child->slots.parameters == Bytes(2, item.tag));
        verify_linked(*child);
    }
    verify_linked(root);
    reject(root, alt, opposite.tag);
    auto copy = plan;
    copy.linked_calls.begin()->second = second.linked_calls.begin()->second;
    try {
        verify(module, copy, copy.methods.at(pos->first));
        CHECK(false);
    } catch (const ir::Error& e) {
        CHECK(e.status == 3 && e.token == pos->second.method->token);
    }
    ctx.run(ctx.method(item.entry), 0, 0, item.plain);
}

// Substitute only the nested call operand in a private copy. The default
// must consume the return of that new target for each integer type.
void alternatives(const Bytes& client, const Bytes& facade, const Bytes& core) {
    const auto image = metadata::parse_image(core.data(), core.size());
    const auto& method = image.methods.at(0x326f - 1);
    CHECK(method.name == "ClampNative" && method.il_size == 48);
    const auto at = method.il_offset;
    CHECK(core.at(at + 30) == 0x28 && core.at(at + 42) == 0x28);
    {
        auto altered = core;
        std::copy_n(core.data() + at + 43, 4, altered.data() + at + 31);
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        for (const auto& item : cases) ctx.run(ctx.method(item.entry), 0, 0, item.altered);
        ctx.run(ctx.method("FloatControl"), 0, 0, 11);
        ctx.run(ctx.method("DirectFloat"), 0, 0, 11);
    }
    // Reversing the actual branch changes both normal and exceptional execution.
    {
        auto altered = core;
        CHECK(altered.at(at + 13) == 0x2c);
        altered[at + 13] = 0x2d;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        ctx.run(ctx.method("Signed32"), 0, 6, 0);
        ctx.run(ctx.method("Fault"), 0, 0, -2);
    }
    // A literal ThrowMinMaxException<double> cannot replace the open !0,
    // even when bounds are valid and the helper would not be executed.
    {
        auto altered = core;
        const auto& direct = image.methods.at(0x1288 - 1);
        CHECK(direct.name == "ClampNative" && direct.type == "System.Double" &&
              core.at(direct.il_offset + 6) == 0x28 && core.at(at + 17) == 0x28);
        std::copy_n(core.data() + direct.il_offset + 7, 4, altered.data() + at + 18);
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        ctx.run(ctx.method("Signed64"), 0, 5, 0);
    }
    std::puts("PASS nested return substitutions x10, reversed branch, wrong MethodSpec, floating controls");
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto client = read(argv[1]), facade = read(argv[2]), core = read(argv[3]);
    alternatives(client, facade, core);
    Context ctx(client);
    ctx.load(core);
    ctx.load(facade);
    ModuleIndex index;
    for (size_t i = 0; i < std::size(cases); ++i) compare(index, ctx, cases[i], cases[i ^ 1]);
    // On x64 a native integer and an Int64 can carry identical bits.
    compare(index, ctx, cases[8], cases[6]);
    compare(index, ctx, cases[9], cases[7]);
    compare(index, ctx, cases[6], cases[8]);
    compare(index, ctx, cases[7], cases[9]);
    std::puts("PASS 14 closure pairs, 14 rejected outer and 196 rejected inner plans");
    ctx.run(ctx.method("Fault"), 0, 6, 0);
    std::puts(diagnostic().c_str());
    ctx.run(ctx.method("UnsignedPointer"), 0, 0, 1111);
    return 0;
}
