#include "loader/framework_input.h"
#include "types/layout_table.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;

void check(bool value) {
    if (!value) throw std::runtime_error("Unexpected intrinsic vector layout");
}

template<class F>
void reject(F action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported) return;
        throw;
    }
    throw std::runtime_error("Unproven vector accepted");
}

using Buffer = std::vector<std::uint8_t>;

Buffer read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good());
    return Buffer(std::istreambuf_iterator<char>(file), {});
}

Bytes view(const Buffer& data) {
    check(!data.empty() && data.size() <= UINT32_MAX);
    return {data.data(), static_cast<std::uint32_t>(data.size())};
}

void verify(const ManagedLayout& layout, std::uint32_t size, std::uint32_t alignment,
            const std::vector<std::uint32_t>& offsets) {
    check(layout.size_bytes() == size && layout.alignment_bytes() == alignment &&
          layout.rule() == LayoutRule::Sequential && layout.field_offsets() == offsets &&
          layout.reference_offsets().empty());
}

void run(const std::filesystem::path& test, const std::filesystem::path& fx) {
    const metadata::CliImage user(view(read(test)));
    const loader::FrameworkInput core(view(read(fx / "System.Private.CoreLib.dll")), "win-x64");
    const loader::FrameworkInput runtime(view(read(fx / "System.Runtime.dll")), "win-x64");
    const loader::FrameworkInput facade(view(read(fx / "System.Runtime.Intrinsics.dll")), "win-x64");
    const BindingScope scope({&user, &facade.image(), &runtime.image(), &core.image()},
                             {&runtime, &core, &facade});
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    const auto samples = scope.find_type(0, "", "Samples");
    const auto fields = types.instance_fields(types.bind_type_in(types.module_type(0), samples.token));
    check(fields.size() == 7);
    const auto storage = [&](std::size_t i) -> const ManagedLayout& {
        return layouts.storage(types.field(fields[i]).value);
    };
    verify(storage(0), 8, 8, {0});
    const auto& vector = storage(1);
    verify(vector, 16, 16, {0, 8});
    verify(storage(2), 48, 16, {0, 16, 32});
    verify(storage(3), 32, 8, {0, 8, 24});
    reject([&] { storage(4); });
    const auto& wide = storage(5);
    verify(wide, 32, 32, {0, 16});
    verify(ManagedLayout::fixed_vector({8, 8}, {&wide, &wide}, 64), 64, 64, {0, 32});
    reject([&] { storage(6); });
    reject([&] { ManagedLayout::aggregate({8, 8}, {&vector}, LayoutRule::Auto); });
    reject([&] { ManagedLayout::explicit_value({8, 8}, {&vector}, {0}, 0, 16); });
    const auto ref = ManagedLayout::primitive({8, 8}, StorageKind::Reference);
    reject([&] { ManagedLayout::fixed_vector({8, 8}, {&ref, &ref}, 16); });
    verify(storage(2), 48, 16, {0, 16, 32});
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3);
        run(argv[1], argv[2]);
        std::puts("Authenticated Vector64/128/256/512 layout, packing and exclusions passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token %08x\n", failure.reason, failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
