#include "prepare/managed_calli.h"

#include "il/decode.h"
#include "loader/framework_input.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using namespace novaclr::prepare;
using Index = std::uint32_t;

void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    check(length > 0 && length <= UINT32_MAX, "unreadable image");
    std::vector<std::uint8_t> result(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(result.data()), length);
    check(file.good(), "image read failed");
    return result;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Index>(data.size())};
}

template<class F>
void expect(const char* name, Error expected, F action) {
    try {
        action();
    } catch (const Failure& reason) {
        std::printf("reject %s: %s offset=%u\n", name, reason.reason,
                    static_cast<unsigned>(reason.il_offset));
        if (reason.code == expected) return;
        throw;
    }
    throw std::runtime_error(name);
}

void run(const char* path, const std::filesystem::path& framework) {
    using loader::FrameworkInput;
    const metadata::CliImage image(view(read(path)));
    const FrameworkInput core(view(read(framework / "System.Private.CoreLib.dll")), "win-x64");
    const FrameworkInput runtime(view(read(framework / "System.Runtime.dll")), "win-x64");
    const BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
    InstantiationTable table(scope);
    const auto entry = [&](std::string_view name) -> MethodId {
        for (Index i = 1; i <= image.tables().rows(6); ++i) {
            const auto token = 0x06000000u | i;
            if (image.method(token).name == name) return table.entry({0, token});
        }
        throw std::runtime_error("method not found");
    };
    const auto code = [&](MethodId id) {
        return il::decode(image.body(table.method(id).definition.token).il);
    };
    const auto one = [&](MethodId id, il::Code operation) {
        for (auto instruction : code(id)) {
            if (instruction.code == operation) return instruction;
        }
        throw std::runtime_error("instruction not found");
    };
    const auto managed = entry("Managed");
    const auto twice = entry("Twice");
    const auto call = one(managed, il::Code::Calli);
    auto sites = managed_function_sites(table, managed);
    check(sites.functions.size() == 1 && sites.functions[0] == twice && sites.locals[0] == 0,
          "local is not an exact function");
    check(sites.target(table, managed, call.operand, call.il_offset) == twice, "wrong indirect target");
    const auto verify = [&](MethodId caller, MethodId expected, unsigned count) {
        auto prepared = managed_function_sites(table, caller);
        unsigned found = 0;
        for (const auto& instruction : code(caller)) {
            if (instruction.code != il::Code::Calli) continue;
            check(prepared.target(table, caller, instruction.operand, instruction.il_offset) == expected,
                  "wrong call site");
            ++found;
        }
        check(found == count, "wrong site count");
    };
    verify(entry("Local"), twice, 2);
    verify(entry("Empty"), entry("Unit"), 1);
    const auto closed = entry("Closed");
    const auto identity = table.bind_method(closed, one(closed, il::Code::Ldftn).operand);
    verify(closed, identity, 1);
    const auto invoke = entry("UseGeneric");
    const auto generic = table.bind_method(invoke, one(invoke, il::Code::Call).operand);
    verify(generic, identity, 1);
    for (const auto* name : {"Unsigned", "Distinct", "BadReturn", "Plus", "Unit"}) {
        expect(name, Error::BadImage, [&] { validate_managed_calli(table, managed, call.operand, entry(name)); });
    }
    for (const auto* name : {"UnmanagedTarget", "Instance"}) {
        expect(name, Error::Unsupported, [&] { validate_managed_calli(table, managed, call.operand, entry(name)); });
    }
    for (const auto* name : {"Native", "Naked", "Branch"}) {
        expect(name, Error::Unsupported, [&] { (void)managed_function_sites(table, entry(name)); });
    }
    for (const auto* name : {"Raw", "Erased"}) {
        expect(name, Error::BadImage, [&] { (void)managed_function_sites(table, entry(name)); });
    }
    const auto local = image.body(table.method(managed).definition.token).local_signature;
    for (const auto token : {0x11000000u, 0x11ffffffu, 0x06000001u, local}) {
        expect("token", Error::BadImage, [&] { validate_managed_calli(table, managed, token, twice); });
    }
    const auto native = one(entry("Native"), il::Code::Calli);
    expect("standalone unmanaged", Error::Unsupported, [&] {
        validate_managed_calli(table, managed, native.operand, twice);
    });
    expect("zero target", Error::BadImage, [&] { validate_managed_calli(table, managed, call.operand, 0); });
    expect("site offset", Error::BadImage, [&] { sites.target(table, managed, call.operand, call.il_offset + 1); });
    expect("site signature", Error::BadImage, [&] { sites.target(table, managed, native.operand, call.il_offset); });
    expect("caller", Error::BadArgument, [&] { sites.target(table, twice, call.operand, call.il_offset); });
    InstantiationTable other(scope);
    expect("cross table", Error::BadArgument, [&] { sites.target(other, managed, call.operand, call.il_offset); });
    validate_managed_calli(table, managed, call.operand, twice);

    // First-class 0x1b signature interning, target validation, and executable locals.
    const auto i32 = table.primitive(0x08);
    const auto u32 = table.primitive(0x09);
    const auto void_id = table.primitive(0x01);
    const auto sig_i32_i32 = validate_managed_calli_signature(table, managed, call.operand);
    check(table.type(sig_i32_i32).element == 0x1b &&
          table.type(sig_i32_i32).arguments == std::vector<TypeId>({i32, i32}),
          "expected interned 0x1b int(int) signature");
    check(table.function_pointer(i32, {i32}) == sig_i32_i32, "function_pointer interning mismatch");
    check(validate_managed_function_target(table, twice, call.operand) == sig_i32_i32, "Twice signature");
    check(validate_managed_function_target(table, entry("Triple"), call.operand) == sig_i32_i32, "Triple signature");
    check(validate_managed_function_target(table, managed, call.operand) == sig_i32_i32, "Managed signature");
    check(validate_managed_function_target(table, identity, call.operand) == sig_i32_i32, "Identity<int> signature");
    const auto sig_u32_u32 = validate_managed_function_target(table, entry("Unsigned"), call.operand);
    check(sig_u32_u32 != sig_i32_i32 && table.type(sig_u32_u32).element == 0x1b &&
          table.type(sig_u32_u32).arguments == std::vector<TypeId>({u32, u32}),
          "distinct uint(uint) signature");
    const auto sig_unit = validate_managed_function_target(table, entry("Unit"), call.operand);
    check(sig_unit != sig_i32_i32 && table.type(sig_unit).arguments == std::vector<TypeId>({i32}),
          "zero-arg function signature");
    const auto apply = entry("Apply");
    check(table.method(apply).parameters.size() == 2 &&
          table.method(apply).parameters[1] == sig_i32_i32, "0x1b parameter type");
    const auto pick = entry("Pick");
    check(table.method(pick).result == sig_i32_i32, "0x1b return type");
    const auto sig_higher = validate_managed_function_target(table, apply, call.operand);
    check(table.type(sig_higher).element == 0x1b &&
          table.type(sig_higher).arguments == std::vector<TypeId>({i32, i32, sig_i32_i32}),
          "higher-order 0x1b signature");

    // 1-arg locals() preserves legacy rejection (pinned_count contract), while
    // executable_locals() returns closed 0x1b TypeIds directly across all shapes.
    const auto branch = entry("Branch");
    expect("legacy locals rejects 0x1b", Error::Unsupported, [&] { (void)table.locals(branch); });
    const auto branch_locals = table.executable_locals(branch);
    check(!branch_locals.empty() &&
          std::all_of(branch_locals.begin(), branch_locals.end(),
                      [&](TypeId id) { return id == sig_i32_i32; }),
          "Branch executable 0x1b locals");
    const auto null_locals = table.executable_locals(entry("NullDefault"));
    check(!null_locals.empty() &&
          std::all_of(null_locals.begin(), null_locals.end(),
                      [&](TypeId id) { return id == sig_i32_i32; }),
          "NullDefault executable 0x1b locals");
    const auto higher_locals = table.executable_locals(entry("HigherOrder"));
    check(!higher_locals.empty() &&
          std::all_of(higher_locals.begin(), higher_locals.end(),
                      [&](TypeId id) { return id == sig_higher; }),
          "HigherOrder nested 0x1b locals");
    const auto arr_use = entry("ArrUse");
    const auto arr_newarr = one(arr_use, il::Code::Newarr);
    check(table.bind_type(arr_use, arr_newarr.operand) == sig_i32_i32,
          "ArrUse newarr TypeSpec(0x1b)");
    const auto arr_sig = table.szarray(sig_i32_i32);
    check(table.type(arr_sig).element == 0x1d &&
          table.type(arr_sig).arguments == std::vector<TypeId>({sig_i32_i32}),
          "SZArray<0x1b> type");
    for (const auto* name : {"ArrUse", "FieldUse", "StaticUse", "StructUse", "Compare", "NullField", "NullArray"}) {
        (void)table.executable_locals(entry(name));
    }

    // Class, struct, and static fields carry exact closed 0x1b TypeId.
    const auto find_type = [&](std::string_view name) -> TypeId {
        const auto& tables = image.tables();
        for (Index i = 1; i <= tables.rows(2); ++i) {
            const auto token = 0x02000000u | i;
            if (tables.string(tables.column(token, 1)) == name) return table.bind_type(managed, token);
        }
        throw std::runtime_error("type not found");
    };
    const auto holder = find_type("Holder");
    const auto cell = find_type("Cell");
    check(table.instance_fields(holder).size() == 1 &&
          table.field(table.instance_fields(holder)[0]).value == sig_i32_i32, "Holder.Fn 0x1b field");
    check(table.instance_fields(cell).size() == 1 &&
          table.field(table.instance_fields(cell)[0]).value == sig_i32_i32, "Cell.Fn 0x1b field");
    const auto cases_type = find_type("Cases");
    const auto static_fields = table.static_fields(cases_type);
    check(static_fields.size() == 1 && table.field(static_fields[0]).value == sig_i32_i32,
          "Cases.s_fn static 0x1b field");

    // Negative controls on first-class 0x1b helpers.
    for (const auto* name : {"UnmanagedTarget", "Instance", "Pointer"}) {
        expect(name, Error::Unsupported, [&] {
            (void)validate_managed_function_target(table, entry(name), call.operand);
        });
    }
    expect("zero target fnptr", Error::BadImage, [&] {
        (void)validate_managed_function_target(table, 0, call.operand);
    });
    expect("native calli sig", Error::Unsupported, [&] {
        (void)validate_managed_calli_signature(table, managed, native.operand);
    });
    const auto naked = one(entry("Naked"), il::Code::Calli);
    expect("naked calli sig", Error::Unsupported, [&] {
        (void)validate_managed_calli_signature(table, entry("Naked"), naked.operand);
    });
    expect("void parameter fnptr", Error::BadImage, [&] {
        (void)table.function_pointer(i32, {void_id});
    });
    expect("this_type rejects 0x1b", Error::BadImage, [&] {
        (void)table.this_type(sig_i32_i32);
    });
    std::puts("managed calli signatures, 0x1b types and local provenance passed");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected CalliCases.dll and Windows framework directory");
        run(argv[1], argv[2]);
        return 0;
    } catch (const novaclr::Failure& error) {
        std::fprintf(stderr, "unexpected %d %s token=%08x offset=%u\n", static_cast<int>(error.code),
                     error.reason, static_cast<unsigned>(error.token), static_cast<unsigned>(error.il_offset));
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
