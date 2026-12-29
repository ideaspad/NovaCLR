// Link with the same novaclr library as the two hosts used by constrained_order.py.
// Additional private images are in-memory copies. No framework file is changed.
#include "host/context.h"
#include "host/invoke.h"
#include "metadata/tables.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/registry.h"
#include "vm/typed/linked_scalar.h"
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

void scopes(const Context& ctx) {
    ModuleIndex index, foreign;
    const auto plan = ctx.compile(index, "Max");
    const auto other = ctx.compile(index, "Min");
    const auto repeated = ctx.compile(index, "Repeated");
    CHECK(plan.external.size() == 1 && plan.linked_calls.empty());
    CHECK(other.external.size() == 1 && repeated.external.size() == 1);
    const auto key = plan.external.begin()->first;
    const auto& graph = plan.external.at(key)->program();
    CHECK(graph.functions.size() == 2 && graph.functions[0].image == graph.functions[1].image);
    CHECK(graph.functions[0].image->assembly_name == "System.Private.CoreLib");
    CHECK(graph.functions[0].method->type == "System.Int32" && graph.functions[0].method->name == "Max");
    CHECK(graph.functions[1].method->type == "System.Math" && graph.functions[1].method->name == "Max");
    CHECK(plan.calls.at(key).builtin == Builtin::None && plan.calls.at(key).method >> 24 == 10);
    const auto find = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& pair) {
        return pair.second.method->name == "Greater";
    });
    CHECK(find != plan.methods.end());
    const auto fn_key = find->first;
    const auto& fn = find->second;
    const auto site = std::find_if(fn.code.begin(), fn.code.end(), [&](const Instruction& ins) {
        return ins.constraint && ins.op == 0x28 && ins.operand == key;
    });
    CHECK(site != fn.code.end());
    const auto pos = static_cast<size_t>(site - fn.code.begin());
    Module module(*plan.image);
    verify(module, plan, fn);
    unsigned rejected = 0;
    const auto reject = [&](auto mutate) {
        auto copy = plan;
        auto& function = copy.methods.at(fn_key);
        mutate(copy, function);
        try {
            verify(module, copy, function);
        } catch (const ir::Error& err) {
            CHECK(err.status == 3 && err.token == fn.method->token);
            ++rejected;
            return;
        }
        CHECK(false);
    };
    reject([&](Plan& p, Function&) { p.external.at(key).reset(); });
    reject([&](Plan& p, Function&) { p.external.at(key) = other.external.begin()->second; });
    // Same generic MemberRef and physical method, another caller.
    CHECK(repeated.calls.at(repeated.external.begin()->first).method == plan.calls.at(key).method);
    reject([&](Plan& p, Function&) { p.external.at(key) = repeated.external.begin()->second; });
    reject([&](Plan& p, Function&) { p.dependencies = ctx.compile(foreign, "Max").dependencies; });
    reject([&](Plan& p, Function&) { p.calls.at(key).builtin = Builtin::GenericNumber; });
    reject([&](Plan& p, Function&) { p.calls.at(key).method = other.calls.at(other.external.begin()->first).method; });
    reject([&](Plan&, Function& f) { ++f.code.at(pos).constraint; });
    reject([&](Plan&, Function& f) { ++f.code.at(pos).il; });
    reject([&](Plan&, Function& f) { f.method_arguments.at(0) = Type{Kind::F64}; });
    reject([&](Plan&, Function& f) { f.method_arguments.at(0) = Type{Kind::I32, 9}; });
    reject([&](Plan& p, Function&) { p.external.erase(key); });
    CHECK(rejected == 11);
    std::printf("PASS verified caller, scope, duplicate-site reuse, linked graph rejected=%u\n", rejected);
}

void limits(const Context& ctx) {
    const auto method = ctx.method("Max");
    const int32_t x = 1;
    const auto invoke = [&](uint32_t depth, uint64_t budget) {
        int32_t value = guard;
        interp::Options options;
        options.budget = budget;
        options.max_depth = depth;
        const auto status = host::invoke(ctx.id, method, &x, 1, &value, options);
        CHECK(status == 7 || !status);
        CHECK(value == (status ? guard : 14));
        return status;
    };
    CHECK(invoke(3, 128) == 7);
    CHECK(diagnostic().find("System.Private.CoreLib.dll!System.Int32.Max") != std::string::npos);
    CHECK(!invoke(4, 128));
    uint64_t budget = 1;
    while (budget < 128 && invoke(4, budget) == 7) ++budget;
    CHECK(budget == 21 && invoke(4, budget - 1) == 7 && !invoke(4, budget));

    const auto fault = ctx.method("Fault");
    ctx.run(fault, 1, 6, 0);
    CHECK(diagnostic().find("System.OverflowException") != std::string::npos);
    const int32_t inputs[]{0, 1, -1};
    int32_t results[]{guard, guard, guard};
    CHECK(novaclr_invoke_i32_batch(ctx.id, fault, inputs, 1, 3, results) == 6);
    CHECK(results[0] == guard && results[1] == guard && results[2] == guard);
    CHECK(diagnostic().find("row=1") != std::string::npos);
    ctx.run(fault, -1, 0, INT32_MAX - 1);
    ctx.run(ctx.method("Caught"), 1, 0, 6);
    std::printf("PASS depth=4 steps=%llu callback overflow, batch rollback and reuse\n",
                static_cast<unsigned long long>(budget));
}

void recovery(const Bytes& client, const Bytes& facade, const Bytes& core) {
    for (int order = 0; order < 2; ++order) {
        Context ctx(client);
        const auto handle = ctx.method("Max");
        ctx.run(handle, 1, 0, 14);
        const auto& first = order ? facade : core;
        const auto& second = order ? core : facade;
        ctx.load(first);
        ctx.run(handle, 1, order ? 5 : 0, 14);
        ctx.load(second);
        ctx.run(handle, 1, 0, 14);
        CHECK(handle == ctx.method("Max"));
        if (!order) {
            scopes(ctx);
            limits(ctx);
        }
        ctx.load(first);
        ctx.run(handle, 1, 5, 0);
        ctx.run(ctx.method("Legacy"), 1, 0, 1);
        CHECK(handle == ctx.method("Max"));
    }
    std::puts("PASS both load orders, same handles, partial/duplicate loads and legacy alias");
}

const metadata::Method& physical(const metadata::Image& image, const char* name, const char* signature) {
    const metadata::Method* method = nullptr;
    CHECK(!metadata::resolve_method(image, "System.Int32", name, signature, method) && method);
    return *method;
}

void physical_changes(const Bytes& client, const Bytes& facade, const Bytes& original) {
    const auto image = metadata::parse_image(original.data(), original.size());
    const auto& max = physical(image, "Max", "i32(i32,i32)");
    const auto& min = physical(image, "Min", "i32(i32,i32)");
    const auto& sign = physical(image, "Sign", "i32(i32)");
    CHECK(original[max.il_offset + 2] == 0x28 && original[min.il_offset + 2] == 0x28);
    CHECK(original[sign.il_offset] == 0x02 && original[sign.il_offset + 1] == 0x28);
    Bytes copy = original;
    // Int32 now calls the opposite real Math helper. The caller's generic
    // slot, MethodImpl, public method and original operands did not change.
    for (size_t i = 3; i < 7; ++i) std::swap(copy[max.il_offset + i], copy[min.il_offset + i]);
    {
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Max"), 1, 0, 8);
        ctx.run(ctx.method("Min"), -1, 0, -2);
    }
    copy = original;
    copy[sign.il_offset] = 0x17; // ldc.i4.1 in the physical Sign
    {
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Sign"), -1, 0, 54);
        ctx.run(ctx.method("Callback"), -1, 0, 20);
        ctx.run(ctx.method("Caught"), -1, 0, 4);
        ctx.run(ctx.method("Fault"), -1, 6, 0);
    }
    copy = original;
    copy[max.il_offset] = 0x14; // ldnull is outside this stateless scalar body
    {
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Max"), 1, 5, 0);
        ctx.run(ctx.method("Min"), -1, 0, -12);
    }
    std::puts("PASS alternate IL consumed by caller, callback and EH, bad body refused without fallback");
}

void interface_map(const Bytes& client, const Bytes& facade, const Bytes& original) {
    const auto image = metadata::parse_image(original.data(), original.size());
    const auto& max = physical(image, "Max", "i32(i32,i32)");
    const auto& min = physical(image, "Min", "i32(i32,i32)");
    const auto& sign = physical(image, "Sign", "i32(i32)");
    const metadata::PeView pe(original);
    const metadata::Tables table(pe);
    const auto mapping = [&](uint32_t token) {
        uint32_t found = 0;
        for (uint32_t row = 1; row <= table.count(25); ++row) {
            if (table.get(25, row, 1) != ((token & 0xffffffu) << 1)) continue;
            CHECK(!found && (table.get(25, row, 2) & 1u));
            found = row;
        }
        CHECK(found);
        return found;
    };
    const auto max_row = mapping(max.token);
    const auto min_row = mapping(min.token);
    const auto sign_row = mapping(sign.token);
    CHECK(table.get(25, max_row, 0) == table.get(25, min_row, 0));
    CHECK(table.get(25, max_row, 0) == table.get(25, sign_row, 0));
    const auto width = table.offset(25, max_row, 2) - table.offset(25, max_row, 1);
    CHECK(width == 2 || width == 4);
    {
        // Swap two compatible bodies, preserving all method names and IL.
        // The mapping itself must determine the executed method.
        auto copy = original;
        const auto max_at = table.offset(25, max_row, 1);
        const auto min_at = table.offset(25, min_row, 1);
        for (size_t i = 0; i < width; ++i) std::swap(copy[max_at + i], copy[min_at + i]);
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Max"), 1, 0, 8);
        ctx.run(ctx.method("Min"), -1, 0, -2);
    }
    for (uint32_t column : {1u, 2u}) {
        // Substitute a unary body for a binary slot, then supply two distinct
        // MethodImpl rows for the very same closed interface declaration.
        const auto destination = table.offset(25, column == 1 ? max_row : min_row, column);
        const auto source = table.offset(25, column == 1 ? sign_row : max_row, column);
        auto copy = original;
        std::copy_n(original.data() + source, width, copy.data() + destination);
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Max"), 1, 3, 0);
        ctx.run(ctx.method("Legacy"), 1, 0, 1);
    }
    std::puts("PASS swapped implementation selected, incompatible and duplicate interface mappings rejected");
}

void bad_identity(const Bytes& client, const Bytes& facade, const Bytes& core) {
    Bytes copy = facade;
    metadata::PeView pe(copy);
    metadata::Tables tables(pe);
    unsigned changed = 0;
    for (uint32_t row = 1; row <= tables.count(35); ++row) {
        if (tables.string(tables.get(35, row, 6)) != "System.Private.CoreLib") continue;
        CHECK(tables.get(35, row, 0) == 10);
        copy.at(tables.offset(35, row, 0)) = 9;
        ++changed;
    }
    CHECK(changed == 1);
    Context ctx(client);
    ctx.load(core);
    ctx.load(copy);
    ctx.run(ctx.method("Sign"), -1, 5, 0);
    std::puts("PASS mismatched forwarding identity rejected");
}
#include "constrained_wide_order_probe.inc"
}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4 || (argc == 5 && std::string(argv[4]) == "--wide"));
    const auto client = read(argv[1]);
    const auto facade = read(argv[2]);
    const auto core = read(argv[3]);
    if (argc == 5) {
        wide_order(client, facade, core);
        return 0;
    }
    recovery(client, facade, core);
    physical_changes(client, facade, core);
    interface_map(client, facade, core);
    bad_identity(client, facade, core);
    return 0;
}
