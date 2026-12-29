// Link against the same library as integer_operator_projection.py.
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

// The source has one repeated MemberRef for each operation, across distinct
// closed methods. Verify both the closure and the slot are part of identity.
void compare(ModuleIndex& index, const Context& ctx, const char* first, const char* second) {
    const auto plan = ctx.compile(index, first);
    const auto alternate = ctx.compile(index, second);
    CHECK(plan.linked_calls.size() == 16 && alternate.linked_calls.size() == 16);
    const auto entry = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& pair) {
        return pair.second.method->name == "Mix";
    });
    CHECK(entry != plan.methods.end());
    Module module(*plan.image);
    verify(module, plan, entry->second);
    for (const auto& pair : plan.linked_calls) {
        const auto member = plan.calls.at(pair.first).method;
        const auto& root = pair.second->root();
        CHECK(root.arguments.empty() && root.edges.empty() && root.function.method->il_size);
        verify_linked(root);
        const auto other = std::find_if(alternate.linked_calls.begin(), alternate.linked_calls.end(),
            [&](const auto& kv) { return alternate.calls.at(kv.first).method == member; });
        CHECK(other != alternate.linked_calls.end());
        CHECK(other->second->root().function.method != root.function.method);
        const auto wrong = std::find_if(plan.linked_calls.begin(), plan.linked_calls.end(),
            [&](const auto& kv) { return kv.first != pair.first; });
        for (const auto& substitute : {other->second, wrong->second}) {
            auto copy = plan;
            copy.linked_calls.at(pair.first) = substitute;
            try {
                verify(module, copy, copy.methods.at(entry->first));
                CHECK(false);
            } catch (const ir::Error& error) {
                CHECK(error.status == 3 && error.token == entry->second.method->token);
            }
        }
    }
}

void substitutions(const Bytes& client, const Bytes& facade, const Bytes& core) {
    const auto image = metadata::parse_image(core.data(), core.size());
    const auto& body = image.methods.at(0x167e - 1);
    CHECK(body.type == "System.Int32" && body.il_size == 4);
    // Only replace the Int32 implementation's add with sub in a private copy.
    // An adapter or a wrong closed binding would keep returning the old result.
    {
        auto altered = core;
        CHECK(altered.at(body.il_offset + 2) == 0x58);
        altered[body.il_offset + 2] = 0x59;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        ctx.run(ctx.method("Addition"), 17, 0, 8);
        ctx.run(ctx.method("UnsignedAddition"), 17, 0, 26);
    }
    // Remove conv.i8 from Int64.Increment. A genuine I8 followed by I4
    // cannot borrow the mixed-width rule of a native integer on x64.
    {
        auto altered = core;
        const auto& wide = image.methods.at(0x172f - 1);
        CHECK(wide.type == "System.Int64" && wide.il_size == 8);
        CHECK(altered.at(wide.il_offset + 2) == 0x6a);
        altered[wide.il_offset + 2] = 0x00;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        ctx.run(ctx.method("Signed64"), 0, 3, 0);
        ctx.run(ctx.method("SignedPointer"), 0, 0, 22);
    }
    {
        const metadata::PeView pe(client);
        const metadata::Tables tables(pe);
        CHECK(tables.string(tables.get(10, 13, 1)) == "op_Addition");
        const auto blob = tables.blob(tables.get(10, 13, 2));
        auto altered = client;
        CHECK(blob.size == 8 && altered.at(blob.offset + 7) == 1);
        altered[blob.offset + 7] = 0;
        Context ctx(altered);
        ctx.load(facade);
        ctx.load(core);
        ctx.run(ctx.method("Addition"), 17, 5, 0);
    }
    // !0 and !1 project to the same CLI tag but must remain distinct in
    // the declaration. This mutation must not be masked by an old binding.
    {
        const auto& slot = image.methods.at(0x31f7 - 1);
        CHECK(slot.name == "op_Addition" && slot.signature_size == 8);
        auto altered = core;
        CHECK(altered.at(slot.signature_offset + 7) == 1);
        altered[slot.signature_offset + 7] = 0;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(altered);
        ctx.run(ctx.method("Addition"), 17, 5, 0);
        ctx.run(ctx.method("FloatControl"), 0, 0, 0);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto client = read(argv[1]), facade = read(argv[2]), core = read(argv[3]);
    substitutions(client, facade, core);
    {
        Context legacy(client);
        legacy.load(core);
        ModuleIndex index;
        CHECK(legacy.compile(index, "Signed32").linked_calls.empty());
        legacy.run(legacy.method("Signed32"), 0, 0, 12);
        legacy.run(legacy.method("Unsigned32"), 0, 5, 0);
    }
    Context ctx(client);
    ctx.load(core);
    ctx.load(facade);
    ModuleIndex index;
    compare(index, ctx, "Signed8", "Unsigned8");
    compare(index, ctx, "Signed16", "Unsigned16");
    compare(index, ctx, "Signed32", "Unsigned32");
    compare(index, ctx, "Signed64", "Unsigned64");
    compare(index, ctx, "SignedPointer", "UnsignedPointer");
    compare(index, ctx, "Signed64", "SignedPointer");
    compare(index, ctx, "Unsigned64", "UnsignedPointer");
    std::puts("PASS 224 rejected operator and closure substitutions, private IL mutation, legacy controls");
    ctx.run(ctx.method("Fault"), 1, 6, 0);
    std::puts(diagnostic().c_str());
    ctx.run(ctx.method("Overflow"), 0, 6, 0);
    std::puts(diagnostic().c_str());
    ctx.run(ctx.method("Predicates"), 0, 7, 0);
    std::puts(diagnostic().c_str());
    ctx.run(ctx.method("Addition"), 17, 0, 26);
    std::puts("PASS intact failure output and recovery");
    return 0;
}
