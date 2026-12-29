// Link against the same library as integer_bit_contracts.py.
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
    CHECK(plan.linked_calls.size() == 4 && alternate.linked_calls.size() == 4);
    const auto function = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& pair) {
        return pair.second.method->name == "Bits";
    });
    CHECK(function != plan.methods.end());
    Module module(*plan.image);
    verify(module, plan, function->second);
    for (const auto& pair : plan.linked_calls) {
        const auto member = plan.calls.at(pair.first).method;
        const auto match = std::find_if(alternate.linked_calls.begin(), alternate.linked_calls.end(),
            [&](const auto& kv) { return alternate.calls.at(kv.first).method == member; });
        CHECK(match != alternate.linked_calls.end());
        const auto& root = pair.second->root();
        CHECK(root.arguments.empty() && root.function.method != match->second->root().function.method);
        verify_linked(root);
        const auto different = std::find_if(plan.linked_calls.begin(), plan.linked_calls.end(),
            [&](const auto& kv) { return kv.first != pair.first; });
        for (const auto& wrong : {match->second, different->second}) {
            auto copy = plan;
            copy.linked_calls.at(pair.first) = wrong;
            try {
                verify(module, copy, copy.methods.at(function->first));
                CHECK(false);
            } catch (const ir::Error& error) {
                CHECK(error.status == 3 && error.token == function->second.method->token);
            }
        }
    }
}

void mutated_images(const Bytes& client, const Bytes& facade, const Bytes& core) {
    const auto image = metadata::parse_image(core.data(), core.size());
    {
        // Flip only the low bit of the constant inside Char's actual getter.
        // An adapter, integer-width alias or the interface default would hide it.
        const auto& getter = image.methods.at(0x0e88 - 1);
        CHECK(getter.type == "System.Char" && getter.il_size == 6);
        auto copy = core;
        CHECK(copy.at(getter.il_offset) == 0x20 && copy.at(getter.il_offset + 1) == 0xff);
        copy[getter.il_offset + 1] ^= 1;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("BitsChar"), 0, 0, 65534);
        ctx.run(ctx.method("BitsUInt16"), 0, 0, 65535);
    }
    {
        // The shift count is a literal I4. Changing it to U4 must fail even
        // when the underlying evaluation-stack representation is unchanged.
        const auto& slot = image.methods.at(0x3204 - 1);
        CHECK(slot.name == "RotateRight" && slot.signature_size == 7);
        auto copy = core;
        const auto at = slot.signature_offset + slot.signature_size - 1;
        CHECK(copy.at(at) == 8);
        copy[at] = 9;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("BitsInt32"), 0, 5, 0);
        ctx.run(ctx.method("PowerInt32"), 1, 0, 1);
    }
    {
        // A plain method with the same spelling cannot replace the interface
        // property getter, even if its MethodImpl and result stay unchanged.
        const metadata::PeView pe(core);
        const metadata::Tables tables(pe);
        const auto flags = tables.offset(6, 0x3212, 2);
        auto copy = core;
        CHECK(copy.at(flags + 1) & 0x08);
        copy[flags + 1] ^= 0x08;
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("BitsInt32"), 0, 5, 0);
        ctx.run(ctx.method("PowerInt32"), 1, 0, 1);
    }
    {
        // The caller cannot rewrite the literal shift count either.
        const metadata::PeView pe(client);
        const metadata::Tables tables(pe);
        CHECK(tables.string(tables.get(10, 13, 1)) == "RotateLeft");
        const auto blob = tables.blob(tables.get(10, 13, 2));
        auto copy = client;
        CHECK(blob.size == 7 && copy.at(blob.offset + 6) == 8);
        copy[blob.offset + 6] = 9;
        Context ctx(copy);
        ctx.load(facade);
        ctx.load(core);
        ctx.run(ctx.method("BitsInt32"), 0, 5, 0);
        ctx.run(ctx.method("PowerInt32"), 1, 0, 1);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto client = read(argv[1]), facade = read(argv[2]), core = read(argv[3]);
    mutated_images(client, facade, core);
    Context ctx(client);
    ctx.load(core);
    ModuleIndex index;
    const auto bits = ctx.method("BitsChar");
    CHECK(ctx.compile(index, "BitsInt32").linked_calls.empty());
    ctx.run(ctx.method("BitsInt32"), 0, 0, -1);
    ctx.run(bits, 0, 5, 0);
    ctx.load(facade);
    ctx.run(bits, 0, 0, 65535);
    reject_cross_bindings(index, ctx, "BitsChar", "BitsUInt16");
    reject_cross_bindings(index, ctx, "BitsUInt16", "BitsInt16");
    reject_cross_bindings(index, ctx, "BitsInt32", "BitsUInt32");
    reject_cross_bindings(index, ctx, "BitsInt64", "BitsIntPtr");
    reject_cross_bindings(index, ctx, "BitsUInt64", "BitsUIntPtr");
    std::puts("PASS 40 rejected plans, private IL, two wrong counts, invalid getter, late facade and recovery");
    return 0;
}
