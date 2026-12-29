// Link with the same novaclr library as the two hosts used by native_integer_order.py.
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
    for (int i = 0; i < 5; ++i) {
        auto copy = root;
        auto& edge = copy.edges.begin()->second;
        auto child = *edge.target;
        edge.target = &child;
        if (i == 0) edge.target = other.edges.begin()->second.target;
        if (i == 1) copy.arguments.declaring[0] = tag;
        if (i == 2) copy.slots.result = tag;
        if (i == 3) child.slots.parameters[1] = tag;
        if (i == 4) copy.arguments.method.swap(copy.arguments.declaring);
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
    CHECK(plan.linked_calls.size() == 2 && second.linked_calls.size() == 2);
    const auto pos = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& kv) {
        return kv.second.method->name == "Range";
    });
    CHECK(pos != plan.methods.end());
    Module module(*plan.image);
    verify(module, plan, pos->second);
    for (const auto& record : plan.linked_calls) {
        const auto& root = record.second->root();
        const auto candidate = std::find_if(second.linked_calls.begin(), second.linked_calls.end(), [&](const auto& kv) {
            return kv.second->root().function.method == root.function.method;
        });
        CHECK(candidate != second.linked_calls.end());
        const auto& alt = candidate->second->root();
        CHECK(root.arguments.declaring == Bytes{item.tag} && root.arguments.method.empty());
        CHECK(root.slots.parameters == Bytes(2, item.tag) && root.slots.result == item.tag);
        CHECK(root.edges.size() == 1 && alt.edges.size() == 1);
        const auto& child = *root.edges.begin()->second.target;
        CHECK(child.function.method->type == item.type && child.function.origin == root.function.origin);
        CHECK(child.slots.parameters == Bytes(2, item.tag) && child.slots.result == 2);
        verify_linked(root);
        verify_linked(child);
        reject(root, alt, opposite.tag);
        auto copy = plan;
        copy.linked_calls.at(record.first) = candidate->second;
        try {
            verify(module, copy, copy.methods.at(pos->first));
            CHECK(false);
        } catch (const ir::Error& e) {
            CHECK(e.status == 3 && e.token == pos->second.method->token);
        }
    }
    ctx.run(ctx.method(item.entry), 0, 0, item.plain);
}

void alternatives(const Bytes& client, const Bytes& facade, const Bytes& core) {
    auto altered = core;
    const auto image = metadata::parse_image(core.data(), core.size());
    for (const auto& item : cases) {
        const metadata::Method* gt = nullptr;
        const metadata::Method* lt = nullptr;
        for (const auto& method : image.methods) {
            if (method.type != item.type || method.name.find("System.Numerics.IComparisonOperators<") != 0) continue;
            const auto op = method.name.substr(method.name.rfind('.') + 1);
            if (op == "op_GreaterThan") {
                CHECK(!gt);
                gt = &method;
            }
            if (op == "op_LessThan") {
                CHECK(!lt);
                lt = &method;
            }
        }
        CHECK(gt && lt && gt->il_size == lt->il_size && gt->il_size == 5);
        std::copy_n(core.data() + lt->il_offset, lt->il_size, altered.data() + gt->il_offset);
    }
    Context ctx(client);
    ctx.load(facade);
    ctx.load(altered);
    for (const auto& item : cases) ctx.run(ctx.method(item.entry), 0, 0, item.altered);
    ctx.run(ctx.method("FloatControl"), 0, 0, 11);
    std::puts("PASS 10 private comparison IL substitutions consumed, floating control unchanged");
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
    std::puts("PASS 14 closure pairs, 28 rejected outer substitutions and 140 rejected inner plans");
    ctx.run(ctx.method("UnsignedPointer"), 0, 0, 1111);
    return 0;
}
