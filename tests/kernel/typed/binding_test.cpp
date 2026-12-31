#include "il/decode.h"
#include "loader/framework_input.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using loader::FrameworkInput;
using metadata::CliImage;
using Buffer = std::vector<std::uint8_t>;
using Id = std::uint32_t;

void check(bool valid) {
    if (!valid) throw std::runtime_error("Typed reference or vararg binding mismatch");
}

template<class F>
void reject(Error code, F action) {
    try {
        action();
    } catch (const Failure& error) {
        if (error.code == code) return;
        throw;
    }
    throw std::runtime_error("Invalid signature accepted");
}

Buffer read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good());
    return Buffer(std::istreambuf_iterator<char>(file), {});
}

Bytes view(const Buffer& data) {
    check(!data.empty() && data.size() <= UINT32_MAX);
    return {data.data(), static_cast<Id>(data.size())};
}

Id call(const CliImage& image, Id method) {
    for (const auto& instruction : il::decode(image.body(method).il)) {
        if (instruction.code == il::Code::Call) return instruction.operand;
    }
    throw std::runtime_error("Missing vararg call");
}

void run(const Buffer& input, const FrameworkInput& core, const FrameworkInput& facade) {
    const CliImage image(view(input));
    const BindingScope scope({&image, &core.image(), &facade.image()}, {&facade, &core});
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    const auto typed = table.primitive(0x16);
    check(typed == table.core_type("TypedReference") && table.is_value_type(typed) &&
          is_byref_like(table, typed));
    const auto& stack = layouts.stack(typed);
    check(stack.borrow_offsets == std::vector<Id>{0} && stack.layout.reference_offsets().empty() &&
          stack.layout.size_bytes() == 16 && stack.layout.field_offsets() == std::vector<Id>{0, 8});
    reject(Error::Unsupported, [&] { layouts.storage(typed); });
    reject(Error::BadImage, [&] { table.szarray(typed); });
    const auto method = [&](const char* name) {
        return image.resolve_i32("Kernel.Typed.Entry", name, "i32(i32)");
    };
    const auto pass = method("Pass");
    const auto receiver = table.bind_method(table.entry({0, pass}), call(image, pass));
    check(table.method(receiver).parameters == std::vector<Id>{typed});
    const auto varargs = method("Varargs");
    const auto empty = method("Empty");
    const auto caller = table.entry({0, varargs});
    const auto zero = table.entry({0, empty});
    const auto token = call(image, varargs);
    const auto target = table.bind_method(caller, token);
    const auto fixed = call(image, empty);
    check(target == table.bind_method(zero, fixed) && table.method(target).vararg &&
          table.method(target).parameters == std::vector<Id>{table.primitive(8)} &&
          table.vararg_count(caller, token, target) == 2 && table.vararg_count(zero, fixed, target) == 0);
    check(table.symbolic_call({0, varargs}, token).definition == table.method(target).definition);
    const auto& tables = image.tables();
    const auto blob = tables.column(token, 2);
    const auto offset = tables.blob_file_offset(blob);
    const Buffer expected{5, 3, 8, 8, 0x41, 8, 8};
    check(tables.blob(blob).size == expected.size() &&
          std::equal(expected.begin(), expected.end(), tables.blob(blob).data));
    const auto changed = [&](const Buffer& data, Error error) {
        const CliImage other(view(data));
        const BindingScope altered({&other, &core.image(), &facade.image()}, {&facade, &core});
        InstantiationTable test(altered);
        const auto entry = test.entry({0, varargs});
        reject(error, [&] { test.bind_method(entry, token); });
        check(test.method(test.bind_method(test.entry({0, empty}), fixed)).vararg);
    };
    auto data = input;
    std::swap(data[offset + 3], data[offset + 4]); // Sentinel before the fixed parameter.
    changed(data, Error::BadImage);
    data = input;
    data[offset + 6] = 9; // Valid CLI UInt32, outside the reviewed frame representation.
    changed(data, Error::Unsupported);
    data = input;
    data[offset + 5] = 0x41; // A second sentinel fails at load.
    reject(Error::BadImage, [&] { CliImage bad(view(data)); });
    const Buffer field{6, 0x16};
    reject(Error::BadImage, [&] { metadata::parse_signature(view(field), metadata::SignatureKind::Field); });
    check(table.vararg_count(caller, token, target) == 2);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3);
        const std::filesystem::path fx(argv[2]);
        const FrameworkInput core(view(read(fx / "System.Private.CoreLib.dll")), "win-x64");
        const FrameworkInput facade(view(read(fx / "System.Runtime.dll")), "win-x64");
        run(read(argv[1]), core, facade);
        std::puts("TypedReference layout, vararg call shape, malformed signatures and retry OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s at %08x\n", failure.reason, failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
