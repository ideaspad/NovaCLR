#include "prepare/vector_returns.h"
#include "loader/framework_input.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using Index = std::uint32_t;
using ir::Fact;
using ir::FactKind;
using prepare::detail::VectorReturns;

void check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

struct File {
    std::vector<std::uint8_t> contents;
    explicit File(const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(input.tellg());
        check(size > 0 && size <= UINT32_MAX, "fixture size");
        contents.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(contents.data()), size);
        check(input.good(), "fixture read");
    }
    Bytes bytes() const { return {contents.data(), static_cast<Index>(contents.size())}; }
};

void run(const std::filesystem::path& dll, const std::filesystem::path& fx) {
    const metadata::CliImage user(File(dll).bytes());
    const loader::FrameworkInput core(File(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const loader::FrameworkInput runtime(File(fx / "System.Runtime.dll").bytes(), "win-x64");
    const types::BindingScope scope({&user, &core.image(), &runtime.image()}, {&core, &runtime});
    types::InstantiationTable table(scope);
    const auto binding = [&](const char* method) {
        const auto token = user.resolve_i32("TransferOrder.FactoryProbes", method, "i32(i32)");
        const auto caller = table.entry({0, token});
        for (const auto& ins : il::decode(user.body(token).il)) {
            if (ins.code != il::Code::Call) continue;
            ir::ManagedBinding call{};
            call.symbol = table.bind_method(caller, ins.operand);
            call.value = {ir::Kind::Ref, table.method(call.symbol).result};
            return call;
        }
        throw std::runtime_error("missing ordinary factory call");
    };
    const auto leaf = binding("ClosedA");
    const auto object = binding("ClosedB");
    const auto leaf_type = table.type(leaf.value.type).arguments.at(0);
    const auto object_type = table.type(object.value.type).arguments.at(0);
    check(leaf_type && object_type && leaf_type != object_type, "generic substitution");
    check(table.method(leaf.symbol).definition.token == table.method(object.symbol).definition.token &&
          leaf.symbol != object.symbol, "two concrete instances of one method");
    const auto exact = Fact{FactKind::Array, 3, leaf_type};
    const auto other = Fact{FactKind::Array, 3, object_type};
    const auto varying = Fact{FactKind::NonNull, 0, leaf_type};
    const auto maybe = Fact{FactKind::MaybeArray, 0, leaf_type};
    Index work = 1u << 24;
    for (bool reverse : {false, true}) {
        VectorReturns proof(table);
        check(proof.query(reverse ? object : leaf, work) == (reverse ? other : exact), "closed first");
        check(proof.query(reverse ? leaf : object, work) == (reverse ? exact : other), "closed second");
        check(proof.query(binding("Same"), work) == exact, "fixed length");
        check(proof.query(binding("Lengths"), work) == varying, "length conflict");
        check(proof.query(binding("Nulls"), work) == maybe, "nullable return");
        check(proof.query(binding("Parameter"), work) == varying, "variable length");
        for (const auto* name : {"Covariant", "Loop", "Switch", "Address", "Cleanup", "Incoming", "NoReturn"}) {
            check(proof.query(binding(name), work) == Fact{}, name);
        }
        auto service = leaf;
        service.service = 1;
        check(proof.query(service, work) == Fact{}, "service");
        auto callback = leaf;
        callback.host_callback = true;
        check(proof.query(callback, work) == Fact{}, "callback");
        auto wrong = leaf;
        wrong.value = object.value;
        check(proof.query(wrong, work) == Fact{}, "conflicting result");
        auto member = leaf;
        member.owner = leaf.value;
        check(proof.query(member, work) == Fact{}, "instance receiver");
    }
    VectorReturns probe(table);
    const auto before = work;
    check(probe.query(leaf, work) == exact && before > work + 1, "query work");
    const auto cost = before - work;
    const auto limit = [&](VectorReturns& analysis, Index remaining) {
        try {
            analysis.query(leaf, remaining);
        } catch (const Failure& failure) {
            const auto expected = table.method(leaf.symbol).definition;
            check(failure.code == Error::LimitExceeded && failure.token == expected.token &&
                  failure.image_index == expected.image && !failure.steps, "limit attribution");
            return;
        }
        throw std::runtime_error("work limit was ignored");
    };
    limit(probe, 0);
    Index hit = 1;
    check(probe.query(leaf, hit) == exact && !hit, "cache work");
    VectorReturns retry(table);
    limit(retry, cost - 1);
    Index budget = cost;
    check(retry.query(leaf, budget) == exact && !budget, "partial failure must not publish");
    std::printf("13 array factories, both cache orders, guards and exact work threshold %u passed\n", cost);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected probe DLL and shared framework directory");
        run(argv[1], argv[2]);
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x il=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
