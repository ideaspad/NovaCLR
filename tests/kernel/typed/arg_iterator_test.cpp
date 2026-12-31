#include "bcl/net10/arg_iterator.h"
#include "bcl/net10/argument_frames.h"
#include "bcl/net10/service_catalog.h"
#include "loader/framework_input.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using namespace novaclr::types;
using ir::Kind;
using ir::ManagedOp;
using ir::FactKind;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void refused(Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported) {
            return;
        }
        throw;
    }
    throw std::runtime_error("unauthorized iterator service");
}

struct Case {
    std::uint32_t caller;
    std::uint32_t address;
    std::uint32_t call;
    Service service;
};

void exercise(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto owner = table.core_type("ArgIterator");
    const auto fields = arg_iterator_fields(table);
    require(table.field(fields.cookie).definition.token == 0x04000205 &&
            table.field(fields.pointer).definition.token == 0x04000207 &&
            table.field(fields.remaining).definition.token == 0x04000208, "wrong iterator fields");
    const auto core = *scope.core_library();
    const Case cases[] = {{0x06000251, 0x17, 0x1d, Service::ArgIteratorInit},
                          {0x06000255, 0x29, 0x31, Service::ArgIteratorNext},
                          {0x0600025b, 1, 6, Service::ArgIteratorNextType}};
    for (const auto& test : cases) {
        const Definition def{core, test.caller};
        const auto caller = table.entry(def);
        const auto token = test.caller + 1;
        const auto proof = prove_arg_iterator(table, caller);
        const auto original = scope.image(core).body(def.token).il;
        const auto actual = proof.il();
        require(actual.size == original.size, "iterator projection changed IL offsets");
        for (std::uint32_t i = 0; i < original.size; ++i) {
            const bool hidden = (i >= test.address && i < test.address + 5) ||
                (test.service == Service::ArgIteratorNext && i == 0x30) ||
                (test.service == Service::ArgIteratorNextType && i >= 11 && i < 16);
            require(actual.data[i] == (hidden ? 0 : original.data[i]), "changed managed instruction");
            const auto match = proof.binding(ManagedOp::Call, token, i);
            require(match.has_value() == (i == test.call), "permission granted at another offset");
        }
        require(!proof.binding(ManagedOp::CallVirt, token, test.call) &&
                !proof.binding(ManagedOp::NewObject, token, test.call) &&
                !proof.binding(ManagedOp::Call, token + 2, test.call) &&
                !proof.binding(ManagedOp::Call, token, unknown_offset), "wrong consumer accepted");
        const auto binding = *proof.binding(ManagedOp::Call, token, test.call);
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.il_offset = test.call;
        site.binding = binding;
        site.count = static_cast<std::uint32_t>(binding.parameters.size());
        site.result = binding.value;
        require(valid_arg_iterator_site(table, caller, site), "authorized site was rejected");
        site.il_offset++;
        require(!valid_arg_iterator_site(table, caller, site), "relocated service was accepted");
        site.il_offset--;
        site.binding.parameters[0].type = table.primitive(0x18);
        require(!valid_arg_iterator_site(table, caller, site), "wrong byref target was accepted");
        site.binding = binding;
        site.binding.argument_frame = false;
        require(!valid_arg_iterator_site(table, caller, site), "argument frame grant was dropped");
        require(binding.service == static_cast<std::uint32_t>(test.service) &&
                binding.symbol == table.bind_method(caller, token) && binding.argument_frame &&
                binding.owner.kind == Kind::Void && !binding.parameters.empty() &&
                binding.parameters[0] == ir::ValueType{Kind::ByRef, owner}, "wrong service receiver");
        if (test.service == Service::ArgIteratorNextType) {
            require(binding.parameters.size() == 1 &&
                    binding.value == ir::ValueType{Kind::Value, table.core_type("RuntimeTypeHandle")},
                    "native handle escaped");
        } else {
            const bool typed = test.service == Service::ArgIteratorNext;
            require(binding.value.kind == Kind::Void && binding.parameters.size() == 2 &&
                    binding.parameters[1] == ir::ValueType{typed ? Kind::ByRef : Kind::NativeInt,
                        table.primitive(typed ? 0x16 : 0x18)} && binding.writes_last_argument == typed,
                    "wrong iterator service arguments");
        }
        require(returns_typed_reference(scope, def) == (test.service == Service::ArgIteratorNext),
                "unverified typed reference return");
        refused([&] { classify_service(scope, {core, token}); });
        refused([&] { classify_service(scope, {core, token}, {test.service}); });
        refused([&] { classify_service_at(scope, {core, 0x06000259}, {core, token}); });
    }
    for (auto other : {0x06000253u, 0x06000257u, 0x06000259u, 0x0600025au}) {
        require(!prove_arg_iterator(table, table.entry({core, other})).il().size &&
                !returns_typed_reference(scope, {core, other}), "unrelated method was projected");
    }
    const auto ctor = table.entry({core, 0x06000251});
    const auto next = table.entry({core, 0x06000255});
    const auto count = table.entry({core, 0x0600025a});
    const std::vector<ir::Fact> handle{{}, {FactKind::ActiveArgumentHandle}};
    const std::vector<ir::Fact> active{{FactKind::ActiveIterator}};
    const std::vector<ir::Fact> nonempty{{FactKind::NonEmptyIterator}};
    require(argument_nonzero(table, ctor, handle, ManagedOp::Call, 0x060006f4, 2) &&
            !argument_nonzero(table, ctor, handle, ManagedOp::Call, 0x060006f4, 3) &&
            !argument_nonzero(table, ctor, {}, ManagedOp::Call, 0x060006f4, 2),
            "unproven argument handle");
    for (const auto method : {next, count}) {
        require(argument_nonzero(table, method, active, ManagedOp::LoadField, 0x04000205, 1) &&
                !argument_nonzero(table, method, {}, ManagedOp::LoadField, 0x04000205, 1) &&
                !argument_nonzero(table, method, active, ManagedOp::LoadField, 0x04000208, 14) &&
                !argument_nonzero(table, method, active, ManagedOp::LoadField, 0x04000205, 14),
                "active iterator overstated remaining arguments");
    }
    require(argument_nonzero(table, next, nonempty, ManagedOp::LoadField, 0x04000208, 14) &&
            !argument_nonzero(table, count, nonempty, ManagedOp::LoadField, 0x04000208, 14),
            "nonempty proof escaped its single consumer");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "expected CoreLib path");
        std::ifstream file(argv[1], std::ios::binary);
        require(file.good(), "missing CoreLib");
        const std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
        require(bytes.size() <= UINT32_MAX, "oversized image");
        const loader::FrameworkInput core({bytes.data(), static_cast<std::uint32_t>(bytes.size())},
                                           "win-x64", loader::FrameworkRole::CoreLib);
        const BindingScope ordinary({&core.image()});
        require(!returns_typed_reference(ordinary, {0, 0x06000255}), "absent grant accepted");
        exercise(BindingScope({&core.image()}, {&core}));
        std::puts("ArgIterator projection OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "iterator failure %08x IL_%04x: %s\n",
                     failure.token, failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
