#include "prepare/managed_plan.h"

#include "bcl/net10/service_catalog.h"
#include "bcl/net10/string_constructor.h"
#include "il/decode.h"
#include "loader/framework_input.h"
#include "prepare/field_facts.h"
#include "prepare/write_analysis.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace novaclr;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    check(length > 0 && length <= UINT32_MAX, "unreadable image");
    std::vector<std::uint8_t> buffer(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(buffer.data()), length);
    check(file.good(), "image read failed");
    return buffer;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<std::uint32_t>(data.size())};
}

void test_field_budget(types::InstantiationTable& table) {
    prepare::FieldFacts first(table);
    const auto initial = first.remaining();
    check(initial.work == (1u << 22) && initial.transfer == (1u << 20), "changed field limits");
    check(initial.casts == 64, "changed cast search limit");
    check(initial.results == (1u << 19), "changed result analysis limit");
    first.restrict_budget({7, 3, 5, 9});
    prepare::FieldFacts retry(table);
    retry.restrict_budget(first.remaining());
    check(retry.remaining().work == 7 && retry.remaining().transfer == 3, "lost field budget");
    check(retry.remaining().casts == 5, "lost cast search budget");
    check(retry.remaining().results == 9, "lost result budget");
    retry.restrict_budget({0, 8, 1, 2});
    retry.restrict_budget(initial);
    check(!retry.remaining().work && retry.remaining().transfer == 3, "restored field work");
    check(retry.remaining().casts == 1, "restored cast budget");
    check(retry.remaining().results == 2, "restored result budget");
    retry.restrict_budget({4, 0, 0, 0});
    retry.restrict_budget(initial);
    check(!retry.remaining().casts, "restored exhausted cast budget");
    check(!retry.remaining().results, "restored exhausted result budget");
    check(!retry.remaining().work && !retry.remaining().transfer, "restored field transfers");
}

// Tokens in this fixture locate original .NET 10.0.14 IL. The writer
// proof is computed on the closed target, independently of plan facts.
void framework_writes(const types::BindingScope& scope) {
    using Index = std::uint32_t;
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    prepare::detail::WriteAnalysis writes;
    Index remaining = 1000000;
    const auto at = [&](types::MethodId caller, Index offset, Index expected) {
        const auto source = table.method(caller).definition;
        for (const auto& ins : il::decode(scope.image(source.image).body(source.token).il)) {
            if (ins.il_offset != offset) continue;
            check(ins.code == il::Code::Call || ins.code == il::Code::Callvirt, "missing writer call");
            const auto target = table.bind_method(caller, ins.operand);
            check(table.method(target).definition == types::Definition{1, expected}, "wrong writer overload");
            return target;
        }
        throw std::runtime_error("missing framework call site");
    };
    const auto verify = [&](types::MethodId caller, Index offset, Index token, Index slot) {
        const auto target = at(caller, offset, token);
        const auto* summary = writes.query(table, layouts, caller, target, offset, remaining);
        check(summary && summary->permits(slot), "incomplete framework output");
        check(summary->arguments.size() == slot + 1 && !summary->permits(slot + 1), "writer arity");
        for (Index i = 0; i < slot; ++i) check(!summary->permits(i), "write leaked to another input");
        check(table.byref(summary->arguments[slot].referent) == table.method(target).parameters.back(),
              "write lost its closed target type");
    };
    // Exercise char and byte sources as well as different result widths.
    for (const auto token : {0x06001668u, 0x060016deu, 0x06000d86u, 0x060016fau}) {
        const auto parse = at(table.entry({1, token}), 0x0e, 0x06001b46);
        verify(parse, 5, 0x06001b47, 3);
    }
    const auto init = table.entry({1, 0x06002cb8});
    verify(init, 7, 0x06000c0e, 1);
    verify(table.entry({1, 0x06000c0e}), 0x29, 0x0600a33b, 2);
    const auto get = table.entry({1, 0x06002ce6});
    verify(get, 0x3e, 0x0600a33b, 2);
    verify(get, 0x91, 0x06002ce7, 3);
    verify(table.entry({1, 0x06002ce7}), 0x13, 0x06002cae, 2);

    // A previously cached summary must still pay for the new query.
    remaining = 0;
    try {
        verify(init, 7, 0x06000c0e, 1);
        check(false, "cached writer bypassed the work budget");
    } catch (const Failure& failure) {
        check(failure.code == Error::LimitExceeded, "wrong write budget failure");
    }
}

void test(const char* path, const std::filesystem::path& framework) {
    using loader::FrameworkInput;
    using loader::FrameworkRole;
    const metadata::CliImage cases(view(read(path)));
    const FrameworkInput core(view(read(framework / "System.Private.CoreLib.dll")),
                              "win-x64", FrameworkRole::CoreLib);
    const FrameworkInput runtime(view(read(framework / "System.Runtime.dll")),
                                 "win-x64", FrameworkRole::Runtime);
    const FrameworkInput collections(view(read(framework / "System.Collections.dll")),
                                     "win-x64", FrameworkRole::Collections);
    const types::BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                    {&core, &runtime, &collections});
    framework_writes(scope);
    types::InstantiationTable table(scope);
    test_field_budget(table);
    const auto string = table.core_type("String");
    const auto declaration = table.declared_method(string, 0x060009ae);
    const auto factory = bcl::net10::string_factory(table, declaration);
    const auto allocator = table.bind_method(factory, 0x06000966);
    const auto first = table.bind_field(factory, 0x04000383);
    const auto copy = table.declared_method(string, 0x060009b9);
    for (unsigned n = 2; n <= 5; ++n) {
        const auto concat = table.declared_method(string, 0x060009f0 + n);
        const auto offset = 0x1b + 8 * (n - 2);
        check(bcl::net10::concat_allocator(table, concat, offset) &&
              !bcl::net10::concat_allocator(table, concat, offset + 1) &&
              bcl::net10::is_string_fill(table, concat, first, offset + 7) &&
              !bcl::net10::is_string_fill(table, concat, first, offset + 8),
              "concat window must consume the exact fresh allocation");
    }
    const auto throwing_copy = table.declared_method(string, 0x060009b8);
    const auto raw = table.declared_method(string, 0x060009bf);
    check(bcl::net10::returns_string_view(table, raw) &&
          !bcl::net10::returns_string_view(table, copy) &&
          !bcl::net10::is_string_fill(table, raw, first, 1),
          "read-only string view acquired the wrong permission");
    check(bcl::net10::is_string_copy_source(table, throwing_copy, first, 23) &&
          !bcl::net10::is_string_copy_source(table, throwing_copy, first, 25) &&
          !bcl::net10::is_string_copy_source(table, table.declared_method(string, 0x060009b7), first, 23),
          "copy grant crossed overloads or IL sites");
    check(bcl::net10::is_string_copy_source(table, copy, first, 25) &&
          !bcl::net10::is_string_copy_source(table, copy, first, 24) &&
          !bcl::net10::is_string_fill(table, copy, first, 25),
          "read-only copy grant leaked");
    check(table.method(factory).definition == types::Definition{1, 0x060009af} &&
          bcl::net10::is_string_fill(table, factory, first, 0x1d) &&
          !bcl::net10::is_string_fill(table, declaration, first, 0x1d) &&
          !bcl::net10::is_string_fill(table, factory, first, 0x1c), "string write grant leaked");
    const auto allocation = bcl::net10::project_string_allocator(table, allocator);
    check(allocation && allocation->instructions.size() == 7 && allocation->sites.size() == 3 &&
          allocation->sites[1].il_offset == 14 && allocation->sites[1].count == 1 &&
          allocation->sites[1].binding.service ==
              static_cast<unsigned>(bcl::net10::Service::FastAllocateString) &&
          !bcl::net10::project_string_allocator(table, factory),
          "string allocation lost its exact FCall or instruction count");
    for (const auto helper : {factory, allocator, raw}) {
        try {
            (void)prepare::plan_managed(table, helper);
            check(false, "private string helper admitted without caller proof");
        } catch (const Failure& err) {
            check(err.code == Error::Unsupported && err.steps == 0, "wrong private helper failure");
        }
    }
    try {
        (void)bcl::net10::string_factory(table, table.declared_method(string, 0x0600099d));
        check(false, "char[] constructor accepted by span proof");
    } catch (const Failure& err) {
        check(err.code == Error::Unsupported, "wrong overloaded constructor failure");
    }
    const auto entry = [&](const char* name) {
        const auto token = cases.resolve_i32("Nova.Tests.KernelCases", name, "i32(i32)");
        return table.entry({0, token});
    };
    const auto interior = entry("Interior");
    try {
        (void)prepare::plan_managed(table, interior, {1});
        check(false, "single-method quota admitted calls");
    } catch (const Failure& err) {
        if (err.code != Error::LimitExceeded) {
            throw;
        }
    }
    const auto plan = prepare::plan_managed(table, interior);
    check(plan.entry == interior && plan.missing_bases.empty(), "incomplete closure");
    unsigned constructors = 0;
    unsigned collection_bodies = 0;
    unsigned services = 0;
    unsigned interiors = 0;
    for (const auto& method : plan.methods) {
        const auto def = method.definition;
        const auto name = scope.image(def.image).method(def.token).name;
        if (name == ".ctor") {
            ++constructors;
        }
        if (def.image == 1 && (name == "Collect" || name == "_Collect")) {
            ++collection_bodies;
        }
        for (const auto& site : method.checked.sites) {
            if (site.binding.service) {
                const auto service = static_cast<bcl::net10::Service>(site.binding.service);
                check(name == "_Collect" && service == bcl::net10::Service::Collect &&
                      table.method(site.binding.symbol).definition.image == 1,
                      "unexpected collection route");
                ++services;
            }
            if (method.id == interior && site.op == ir::ManagedOp::FieldAddress) {
                check(site.result.kind == ir::Kind::ByRef &&
                      site.result.type == table.field(site.binding.symbol).value,
                      "field address lost its referent");
                ++interiors;
            }
        }
    }
    check(constructors == 2 && collection_bodies == 2 && services == 1 && interiors == 1,
          "missing ordinary IL or terminal service");
    const auto unwind = prepare::plan_managed(table, entry("Unwind"));
    check(unwind.methods.size() == 2 && unwind.fields.size() == 1,
          "wrong cross-frame exception closure");
    const auto& checked = unwind.methods.front().checked;
    bool filter = false;
    bool cleanup = false;
    bool exception = false;
    for (const auto& region : checked.regions) {
        filter |= region.flags == 1 && region.type_or_filter == 0x0f;
        cleanup |= region.flags == 2 && region.handler_offset == 0x2f;
    }
    for (const auto& site : checked.sites) {
        if (site.op == ir::ManagedOp::IsInstance && site.il_offset == 0x0f) {
            exception = site.binding.symbol == table.core_type("OverflowException");
        }
    }
    check(filter && cleanup && exception, "EH binding lost filter or cleanup location");
    const auto fill = prepare::plan_managed(table, entry("Fill"));
    bool array_fill = false;
    bool span_fill = false;
    bool trusted_array = false;
    for (const auto& method : fill.methods) {
        const auto def = method.definition;
        if (def.image == 1 && scope.image(1).method(def.token).name == "Fill") {
            const auto owner = table.type(method.owner).definition;
            const auto& rows = scope.image(1).tables();
            const auto name = rows.string(rows.column(owner.token, 1));
            array_fill |= name == "Array";
            span_fill |= name == "SpanHelpers";
        }
        for (const auto& site : method.checked.sites) {
            if (site.op == ir::ManagedOp::Call && site.binding.symbol &&
                !site.binding.service && !site.input_facts.empty() &&
                site.input_facts.front().kind == ir::FactKind::Array &&
                site.input_facts.front().element_type != 0) {
                trusted_array = true;
            }
        }
    }
    check(fill.instances == &table && array_fill && span_fill && trusted_array,
          "lost the original generic array path or its element proof");
    const auto iteration = prepare::plan_managed(table, entry("Dispatch"));
    bool stable = false;
    for (const auto& method : iteration.methods) {
        if (method.definition != types::Definition{1, 0x0600a48f}) {
            continue;
        }
        unsigned reads = 0;
        for (const auto& site : method.checked.sites) {
            if (site.op == ir::ManagedOp::LoadField && (site.il_offset == 8 || site.il_offset == 19)) {
                ++reads;
            }
        }
        for (const auto& proof : method.checked.proofs) {
            if (proof.il_offset == 0x18 && proof.op == ir::Op::Beq && proof.taken &&
                proof.left == ir::Fact{ir::FactKind::I32, 1} && proof.left == proof.right) {
                stable = reads == 2;
            }
        }
    }
    check(stable, "lost version reads or their closed equality proof");
    // A different request must start with an independent logical budget,
    // even after successful publication of the same entry.
    try {
        (void)prepare::plan_managed(table, interior, {1});
        check(false, "cached descriptors bypassed a method limit");
    } catch (const Failure& err) {
        check(err.code == Error::LimitExceeded && err.image_index == 0 &&
              err.token == table.method(interior).definition.token && err.steps == 0,
              "lost caller identity on verification failure");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected KernelCases.dll and runtime directory");
        test(argv[1], argv[2]);
        std::puts("managed plan OK");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "token %08x il %08x: %s\n", failure.token, failure.il_offset, failure.reason);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "test failed: %s\n", failure.what());
    }
    return 1;
}

