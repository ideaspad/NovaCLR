// Link against the same library as decimal_statics.py.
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

void private_scope(const Context& ctx) {
    vm::Registry* registry = nullptr;
    CHECK(!host::get_registry(ctx.id, registry));
    const auto images = registry->loaded_images();
    ModuleIndex private_index;
    auto calls = private_index.managed(images);
    calls->restrict_to_private_scope();
    try {
        (void)ctx.compile(private_index, "Zero");
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 5);
    }
    // Merely constructing a Decimal in the private call uses no shared
    // static value. Only the host's registered owner may publish the table.
    CHECK(ctx.compile(private_index, "Max").linked_calls.size() == 1);
    vm::ManagedCalls host_images(images);
    ModuleIndex registered;
    registered.managed(images)->restrict_to_private_scope(nullptr, &host_images);
    CHECK(ctx.compile(registered, "Zero").linked_calls.size() == 1);
    std::puts("PASS private registration boundary");
}

void graph(const Context& ctx) {
    ModuleIndex index;
    const auto plan = ctx.compile(index, "Zero");
    CHECK(plan.linked_calls.size() == 1);
    const auto& root = plan.linked_calls.begin()->second->root();
    verify_linked(root);
    CHECK(root.function.method->token == 0x0600041f && root.edges.size() == 1);
    const auto& load = root.edges.begin()->second;
    CHECK(load.field == LinkedField::DecimalStatic && load.target);
    const auto& init = *load.target;
    verify_linked(init);
    CHECK(init.function.origin == root.function.origin && init.function.owner == root.function.owner);
    CHECK(init.function.method->name == ".cctor" && init.function.method->token == 0x06000451);
    CHECK(init.function.signature.result == Type{} && !init.function.signature.instance);
    size_t stores = 0, parts = 0, integers = 0;
    for (const auto& pair : init.edges) {
        const auto& edge = pair.second;
        if (edge.kind == LinkedKind::StoreField) {
            CHECK(edge.field == LinkedField::DecimalStatic && !edge.target);
            ++stores;
        } else {
            CHECK(edge.kind == LinkedKind::ValueCtor && edge.target);
            const auto& ctor = *edge.target;
            verify_linked(ctor);
            if (ctor.function.method->token == 0x06000388) ++integers;
            else {
                CHECK(ctor.function.method->token == 0x06000395);
                ++parts;
            }
        }
    }
    CHECK(stores == 8 && parts == 2 && integers == 6);
    for (int mutation = 0; mutation < 7; ++mutation) {
        auto copy = mutation < 4 ? root : init;
        const auto field = std::find_if(copy.edges.begin(), copy.edges.end(), [](const auto& item) {
            return item.second.field == LinkedField::DecimalStatic;
        });
        CHECK(field != copy.edges.end());
        auto& edge = field->second;
        if (mutation == 0) edge.target = nullptr;
        if (mutation == 1) edge.target = &root;
        if (mutation == 2) edge.signature.result = {Kind::Int128Bits};
        if (mutation == 3) ++copy.function.code.front().operand;
        if (mutation == 4) edge.target = &root;
        if (mutation == 5) edge.signature.parameters.front() = {Kind::Int128Bits};
        if (mutation == 6) edge.field = LinkedField::DecimalFlags;
        try {
            verify_linked(copy);
            CHECK(false);
        } catch (const ir::Error& e) {
            CHECK(e.status == 3);
        }
    }
    std::puts("PASS full .cctor graph and 7 rejected plans");
}

void limits(const Context& ctx) {
    const auto method = ctx.method("One");
    const int32_t input = 0;
    const auto run = [&](uint32_t depth, uint64_t budget, int32_t expected_status) {
        int32_t output = guard;
        interp::Options options;
        options.max_depth = depth;
        options.budget = budget;
        const auto status = host::invoke(ctx.id, method, &input, 1, &output, options);
        if (status != expected_status) std::fprintf(stderr, "depth=%u budget=%llu status=%d\n", depth, budget, status);
        CHECK(status == expected_status && output == (status ? guard : 1));
    };
    run(5, 4096, 7); // Parts constructor needs the guard and the IComparable<Int32> call.
    run(64, 64, 7);  // Fuel fails after early writes.
    run(64, 64, 7);  // No partial publication, initialization is retried.
    run(64, 4096, 0);
    run(5, 64, 0);   // The same limit suffices when the defining context is warm.
    ctx.run(ctx.method("Negative"), INT32_MIN, 0, INT32_MIN);
    std::puts("PASS depth, fuel, retry and warm access");
}

void mutations(const Bytes& app, const Bytes& facade, const Bytes& core) {
    const auto image = metadata::parse_image(core.data(), core.size());
    const auto& init = image.methods.at(0x451 - 1);
    const auto& maximum = image.methods.at(0x414 - 1);
    const auto& getter = image.methods.at(0x41f - 1);
    CHECK(init.name == ".cctor" && init.type == "System.Decimal" && maximum.type == init.type &&
          getter.type == init.type && core.at(init.il_offset) == 0x16 && core.at(getter.il_offset) == 0x7e);
    {
        // Change the initialized value and the field read, independently.
        auto copy = core;
        copy[init.il_offset] = 0x1d; // ldc.i4.7
        CHECK(copy.at(getter.il_offset + 1) == 0x24);
        copy[getter.il_offset + 1] = 0x26; // MinusOne
        Context ctx(app);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Zero"), INT32_MIN, 0, INT32_MIN);
        ctx.run(ctx.method("Additive"), 0, 0, 7);
        ctx.run(ctx.method("IsZero"), 0, 0, -1);
        ctx.run(ctx.method("One"), 0, 0, 1);
    }
    {
        // Only the five-argument constructor in the initializer receives the
        // invalid scale. Min and Max construct their own values, independently
        // of the BeforeFieldInit failure, including after that failure.
        auto copy = core;
        CHECK(copy.at(init.il_offset + 37) == 0x16 && copy.at(init.il_offset + 38) == 0x73);
        copy[init.il_offset + 37] = 0x15; // scale = 255
        Context ctx(app);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Max"), 0, 0, -1);
        ctx.run(ctx.method("CatchInitialization"), 0, 0, 17);
        ctx.run(ctx.method("One"), 0, 6, 0);
        CHECK(diagnostic().find("TypeInitializationException") != std::string::npos);
        ctx.run(ctx.method("CatchInitialization"), 0, 0, 17);
        ctx.run(ctx.method("Min"), INT32_MIN, 0, INT32_MIN);
    }
    {
        // Identical failure outside .cctor must keep its original type.
        auto copy = core;
        CHECK(copy.at(maximum.il_offset + 4) == 0x16 && copy.at(maximum.il_offset + 5) == 0x73);
        copy[maximum.il_offset + 4] = 0x15;
        Context ctx(app);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("CatchGuard"), 0, 0, 23);
        ctx.run(ctx.method("Zero"), 0, 0, 0);
    }
    for (int mutation = 0; mutation < 3; ++mutation) {
        auto copy = core;
        if (mutation == 0) {
            // A readonly instance field is not static storage.
            copy[getter.il_offset + 1] = 0x2c;
        } else if (mutation == 1) {
            // Duplicating a write cannot compensate for an omitted field.
            CHECK(copy.at(init.il_offset + 7) == 0x24);
            copy[init.il_offset + 7] = 0x25;
        } else {
            const metadata::PeView pe(core);
            const metadata::Tables tables(pe);
            const auto offset = tables.offset(4, 0x224, 0);
            CHECK(copy.at(offset) == 0x36);
            copy[offset] = 0x16; // remove InitOnly
        }
        Context ctx(app);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Zero"), 0, 5, 0);
        ctx.run(ctx.method("Max"), 0, 0, -1);
    }
    std::puts("PASS private IL, malformed storage and initializer exception boundaries");
}
}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    const auto app = read(argv[1]), facade = read(argv[2]), core = read(argv[3]);
    {
        Context ctx(app);
        ctx.run(ctx.method("Zero"), 0, 5, 0);
        ctx.load(facade);
        ctx.run(ctx.method("Zero"), 0, 5, 0);
        ctx.load(core);
        private_scope(ctx);
        graph(ctx);
        limits(ctx);
        ctx.run(ctx.method("Zero"), 0, 0, 0);
        ctx.load(facade);
        ctx.run(ctx.method("Zero"), 0, 5, 0);
    }
    mutations(app, facade, core);
    Context fresh(app);
    fresh.load(facade);
    fresh.load(core);
    limits(fresh);
    fresh.run(fresh.method("Zero"), 0, 0, 0);
    std::puts("PASS cold context and duplicate facade rejection");
}
