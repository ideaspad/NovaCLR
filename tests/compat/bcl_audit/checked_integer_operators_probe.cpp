// Link with the same novaclr library as the two hosts used by checked_integer_operators.py.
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
    int32_t expected;
};

constexpr Case cases[] = {
    {"Signed8", "System.SByte", 4, 8}, {"Unsigned8", "System.Byte", 5, 8},
    {"Signed16", "System.Int16", 6, 2267}, {"Unsigned16", "System.UInt16", 7, 2267},
    {"Signed32", "System.Int32", 8, -97}, {"Unsigned32", "System.UInt32", 9, 128},
    {"Signed64", "System.Int64", 10, -1431655764}, {"Unsigned64", "System.UInt64", 11, -1431655761},
    {"SignedPointer", "System.IntPtr", 24, 3574}, {"UnsignedPointer", "System.UIntPtr", 25, 3574},
};

void reject(const LinkedFunction& root, const LinkedFunction& other, uint8_t tag) {
    for (int i = 0; i < 11; ++i) {
        auto copy = root;
        auto& edge = copy.edges.at(2);
        auto child = *edge.target;
        edge.target = &child;
        if (i == 0) edge.target = other.edges.at(2).target;
        if (i >= 1 && i <= 3) copy.arguments.declaring[i - 1] = tag;
        if (i == 4) copy.arguments.method.swap(copy.arguments.declaring);
        if (i == 5) copy.slots.result = tag;
        if (i == 6) child.slots.parameters[1] = tag;
        if (i == 7) child.slots.result = tag;
        if (i == 8) child.arguments.declaring.push_back(tag);
        if (i == 9) edge.service = child.function.method;
        if (i == 10) child.scope.entry = root.function.method->token;
        try {
            verify_linked(copy);
            CHECK(false);
        } catch (const ir::Error& error) {
            CHECK(error.status == 3 && error.token == root.function.method->token);
        }
    }
}

void compare(ModuleIndex& index, const Context& ctx, const Case& item, const Case& opposite) {
    const auto plan = ctx.compile(index, item.entry);
    const auto alt = ctx.compile(index, opposite.entry);
    CHECK(plan.linked_calls.size() == 4 && alt.linked_calls.size() == 4);
    const auto entry = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& kv) {
        return kv.second.method->name == "Evaluate";
    });
    CHECK(entry != plan.methods.end());
    Module module(*plan.image);
    verify(module, plan, entry->second);
    size_t defaults = 0;
    for (const auto& pair : plan.linked_calls) {
        const auto member = plan.calls.at(pair.first).method;
        const auto& root = pair.second->root();
        const auto other = std::find_if(alt.linked_calls.begin(), alt.linked_calls.end(), [&](const auto& kv) {
            return alt.calls.at(kv.first).method == member;
        });
        CHECK(other != alt.linked_calls.end());
        CHECK(root.slots.parameters == Bytes(2, item.tag) && root.slots.result == item.tag);
        if (member == 0x0a000010u) {
            ++defaults;
            CHECK(root.function.method->name == "op_CheckedDivision");
            CHECK(root.arguments.declaring == Bytes(3, item.tag) && root.arguments.method.empty());
            CHECK(root.edges.size() == 1 && root.edges.at(2).target);
            const auto& child = *root.edges.at(2).target;
            CHECK(child.function.method->type == item.type && child.function.origin == root.function.origin);
            CHECK(child.slots.parameters == Bytes(2, item.tag) && child.slots.result == item.tag);
            CHECK(child.arguments.empty() && child.edges.empty());
            verify_linked(child);
            reject(root, other->second->root(), opposite.tag);
        } else {
            CHECK(root.function.method->type == item.type && root.arguments.empty() && root.edges.empty());
        }
        verify_linked(root);
        for (bool wrong_site : {false, true}) {
            auto copy = plan;
            const auto& wrong = std::find_if(plan.linked_calls.begin(), plan.linked_calls.end(),
                [&](const auto& kv) { return kv.first != pair.first; })->second;
            copy.linked_calls.at(pair.first) = wrong_site ? wrong : other->second;
            try {
                verify(module, copy, copy.methods.at(entry->first));
                CHECK(false);
            } catch (const ir::Error& error) {
                CHECK(error.status == 3 && error.token == entry->second.method->token);
            }
        }
    }
    CHECK(defaults == 1);
    ctx.run(ctx.method(item.entry), 0, 0, item.expected);
}

void alternatives(const Bytes& client, const Bytes& facade, const Bytes& core) {
    const auto image = metadata::parse_image(core.data(), core.size());
    const auto& division = image.methods.at(0x3220 - 1);
    const auto& addition = image.methods.at(0x167f - 1);
    CHECK(division.name == "op_CheckedDivision" && division.il_size == 14);
    CHECK(addition.type == "System.Int32" && addition.il_size == 4);
    const auto at = division.il_offset;
    {
        // Reverse the default's actual arguments. This also changes the observable fault.
        auto altered = core;
        CHECK(altered.at(at) == 2 && altered.at(at + 1) == 3);
        std::swap(altered[at], altered[at + 1]);
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        for (const auto& item : cases) ctx.run(ctx.method(item.entry), 0, 0, 0);
        ctx.run(ctx.method("Fault"), 1, 0, 0);
        ctx.run(ctx.method("FloatControl"), 0, 0, 1);
    }
    {
        // Change only the selected Int32 MethodImpl, leaving its interface default alone.
        auto altered = core;
        CHECK(altered.at(addition.il_offset + 2) == 0xd6);
        altered[addition.il_offset + 2] = 0xda;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        ctx.run(ctx.method("Signed32"), 0, 0, 132);
        ctx.run(ctx.method("Unsigned32"), 0, 0, 128);
    }
    {
        // A same-shaped addition cannot act as the nested division contract.
        auto altered = core;
        CHECK(altered.at(at + 9) == 0x57);
        altered[at + 9] = 0x44;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        ctx.run(ctx.method("Signed32"), 0, 5, 0);
    }
    {
        // !2 and !0 project to the same stack kind. Their open positions still matter.
        const metadata::PeView pe(core);
        const metadata::Tables tables(pe);
        const auto parent = tables.get(10, 0x1057, 0);
        CHECK((parent & 7u) == 4);
        const auto spec = tables.blob(tables.get(27, parent >> 3, 0));
        auto altered = core;
        const auto end = spec.offset + spec.size;
        CHECK(spec.size > 6 && altered.at(end - 2) == 0x13 && altered.at(end - 1) == 2);
        altered[end - 1] = 0;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        ctx.run(ctx.method("Signed32"), 0, 5, 0);
    }
    std::puts("PASS 10 reversed default returns, direct MethodImpl substitution, wrong operator and open position");
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto client = read(argv[1]), facade = read(argv[2]), core = read(argv[3]);
    alternatives(client, facade, core);
    {
        Context legacy(client);
        legacy.load(core);
        ModuleIndex index;
        CHECK(legacy.compile(index, "Signed32").linked_calls.empty());
        legacy.run(legacy.method("Signed32"), 0, 0, -97);
        legacy.run(legacy.method("Unsigned32"), 0, 5, 0);
    }
    Context ctx(client);
    ctx.load(core);
    ctx.load(facade);
    ModuleIndex index;
    for (size_t i = 0; i < std::size(cases); ++i) compare(index, ctx, cases[i], cases[i ^ 1]);
    compare(index, ctx, cases[8], cases[6]);
    compare(index, ctx, cases[9], cases[7]);
    compare(index, ctx, cases[6], cases[8]);
    compare(index, ctx, cases[7], cases[9]);
    std::puts("PASS legacy controls, 14 closure pairs, 112 rejected outer and 154 rejected inner plans");
    ctx.run(ctx.method("Fault"), 0, 6, 0);
    std::puts(diagnostic().c_str());
    ctx.run(ctx.method("Overflow"), 0, 6, 0);
    std::puts(diagnostic().c_str());
    ctx.run(ctx.method("Signed32"), 0, 0, -97);
    return 0;
}
