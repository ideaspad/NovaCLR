#include "types/layout_table.h"
#include "loader/framework_input.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using Offsets = std::vector<std::uint32_t>;

void check(bool ok) {
    if (!ok) {
        throw std::runtime_error("Empty value shape mismatch");
    }
}

template <class Action>
void reject(Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Unexpected declared size");
}

struct Input {
    std::vector<std::uint8_t> bytes;

    explicit Input(const char* path) {
        std::ifstream file(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        check(!bytes.empty() && bytes.size() <= UINT32_MAX);
    }
    Bytes view() const { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }
};

void test(const BindingScope& scope) {
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    const auto owner = types.bind_type_in(types.module_type(0), scope.find_type(0, "EmptyHierarchy", "Catalog").token);
    const auto fields = types.instance_fields(owner);
    check(fields.size() == 5);
    const auto type = [&](std::size_t i) { return types.field(fields.at(i)).value; };
    check(type(0) != type(1) && type(1) != type(2) && type(0) != type(2));
    for (std::size_t i = 0; i < 3; ++i) {
        const auto& shape = layouts.storage(type(i));
        check(shape.size_bytes() == 1 && shape.alignment_bytes() == 1 && shape.array_bytes(3, 3) == 3);
        check(shape.field_offsets().empty() && shape.reference_offsets().empty());
        check(types.instance_fields(type(i)).empty() && layouts.stack(type(i)).borrow_offsets.empty());
    }
    reject([&] { layouts.storage(type(3)); });
    const auto& container = layouts.storage(type(4));
    check(container.size_bytes() == 3 && container.field_offsets() == Offsets{0, 1, 2});
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4);
        const Input app(argv[1]), lib(argv[2]), facade(argv[3]);
        const metadata::CliImage image(app.view());
        const loader::FrameworkInput core(lib.view(), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(facade.view(), "win-x64", loader::FrameworkRole::Runtime);
        test({{&image, &core.image(), &runtime.image()}, {&core, &runtime}});
        std::puts("Closed empty layouts, distinct identities and size controls passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%08x %s\n", failure.token, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
