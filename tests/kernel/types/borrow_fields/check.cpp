#include "types/layout_table.h"
#include "loader/framework_input.h"
#include "vm/managed_values.h"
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
        throw std::runtime_error("Borrow map mismatch");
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
    throw std::runtime_error("Unexpected borrow layout permission");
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

void return_check(const StackLayout& layout) {
    const auto integer = ManagedLayout::primitive({8,8}, StorageKind::Int32);
    gc::PreciseHeap heap(65536, 128);
    vm::CallStack stack(5, 128);
    vm::ManagedValues values(stack, heap);
    stack.enter({1, 0x06000001, 12, 0}, nullptr, 0);
    values.push();
    values.set_value(4, layout);
    for (unsigned i = 0; i != 4; ++i) {
        values.set_bits(i, 10 + i);
        values.borrow(4, i * 8, 8).store_address(values.local(i, integer));
    }
    for (const bool read_only : {false, true}) {
        stack.call({2, 0x06000002, 4, 1}, 4, 1, 5);
        values.enter(4, 1);
        values.returned(0, 5, read_only);
        stack.ret(0);
        for (unsigned i = 0; i != 4; ++i) {
            const auto view = values.borrow(5, i * 8, 8).load_address();
            check(view.are_same(values.local(i, integer)));
            if (read_only) {
                reject([&]{ view.store_bits(0); });
            } else {
                view.store_bits(100 + i);
            }
            check(values.local(i, integer).load_bits() == 100 + i);
        }
    }
    for (unsigned i = 0; i != 4; ++i) {
        stack.call({3, 0x06000003, 4, 1}, 4, 2, 5);
        values.enter(4, 1);
        values.set_bits(1, 73);
        values.borrow(0, i * 8, 8).store_address(values.local(1, integer));
        reject([&]{ values.returned(0, 5); });
        reject([&]{ values.returned(0, 5, true); });
        values.discard();
        stack.discard();
        check(values.borrow(5, i * 8, 8).load_address().load_bits() == 100 + i);
    }
}

void test(const BindingScope& scope) {
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    const auto module = types.module_type(0);
    const auto id = [&](const char* name) {
        return types.bind_type_in(module, scope.find_type(0, "Slots", name).token);
    };
    const auto bundle = id("Bundle");
    reject([&] { layouts.storage(bundle); });
    const auto& first = layouts.stack(bundle);
    check(first.layout.size_bytes() == 32 && first.layout.reference_offsets().empty());
    check(first.layout.field_offsets() == Offsets{0, 8, 16, 24});
    check(first.borrow_offsets == first.layout.field_offsets());
    return_check(first);
    const auto nested = id("Nested");
    const auto& outer = layouts.stack(nested);
    check(outer.layout.size_bytes() == 48 && outer.layout.reference_offsets() == Offsets{0});
    check(outer.borrow_offsets == Offsets{16, 24, 32, 40});
    reject([&] { layouts.storage(nested); });
    reject([&] { layouts.stack(id("Mixed")); });
    reject([&] { layouts.stack(id("Packed")); });
    reject([&] { layouts.storage(bundle); });
    check(&first == &layouts.stack(bundle));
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
        std::puts("Four independent borrow positions, nested root and negative controls passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%08x %s\n", failure.token, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
