#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "types/dispatch_map.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;
using Index = std::uint32_t;

void require(bool test, const char* reason) {
    if (!test) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing owner fixture");
    return {std::istreambuf_iterator<char>{file}, {}};
}

Bytes view(const std::vector<std::uint8_t>& value) {
    require(!value.empty() && value.size() <= UINT32_MAX, "invalid owner fixture");
    return {value.data(), static_cast<Index>(value.size())};
}

void verify(const BindingScope& scope, const char* name, const std::vector<Index>& expected) {
    InstantiationTable table(scope);
    const auto entry = scope.image(0).resolve_i32("ClosedSlots.Owners", name, "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, entry}));
    Index tested = 0;
    for (const auto& edge : plan.dispatch.targets()) {
        const auto declaration = std::get<2>(edge.first);
        const auto target = edge.second.method;
        const auto& from = table.method(declaration);
        const auto& to = table.method(target);
        if (from.arguments.empty()) continue;
        require(from.arguments == to.arguments, "method arguments changed");
        Index budget = 65536;
        const auto result = virtual_owner_map(table, declaration, target, budget);
        require(result && *result == expected && budget < 65536, "owner permutation");
        const auto& source = table.type(from.owner).arguments;
        const auto& destination = table.type(to.owner).arguments;
        for (std::size_t i = 0; i < result->size(); ++i) {
            require(destination.at(i) == source.at(result->at(i)), "owner substitution");
        }

        // The proof budget is shared by callers. A partial attempt must
        // remain charged, with no dependence on previous cache entries.
        Index exact = 65536 - budget;
        Index short_budget = exact - 1;
        const auto repeat = virtual_owner_map(table, declaration, target, exact);
        require(result == repeat && !exact, "owner work is not stable");
        try {
            (void)virtual_owner_map(table, declaration, target, short_budget);
            throw std::runtime_error("owner work limit ignored");
        } catch (const Failure& failure) {
            require(failure.code == Error::LimitExceeded && !short_budget, "owner work not charged");
        }
        ++tested;
    }
    require(tested, "missing instance slot");
    std::printf("%s verified %u slot(s) with exact and insufficient budgets\n", name, tested);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "expected user assembly, CoreLib, System.Runtime");
        const auto image = read(argv[1]);
        const auto core_bytes = read(argv[2]);
        const auto runtime_bytes = read(argv[3]);
        const metadata::CliImage user(view(image));
        const loader::FrameworkInput core(view(core_bytes), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(runtime_bytes), "win-x64", loader::FrameworkRole::Runtime);
        const BindingScope scope({&user, &core.image(), &runtime.image()}, {&core, &runtime});
        verify(scope, "Swap", {1, 0});
        verify(scope, "Cycle", {1, 2, 0});
        verify(scope, "Direct", {0, 1});
        verify(scope, "Path", {0, 1});
        verify(scope, "Default", {1, 0});
        verify(scope, "Bounded", {1, 0});
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
