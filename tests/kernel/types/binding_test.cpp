#include "types/binding.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using novaclr::Bytes;
using novaclr::Error;
using novaclr::Failure;
using novaclr::metadata::CliImage;
using novaclr::metadata::PeMode;
using novaclr::types::BindingScope;
using novaclr::types::Definition;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

template<class Action>
Failure reject(Error expected, const char* reason, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.reason == std::string_view(reason) &&
            failure.file_offset != novaclr::unknown_offset && failure.token) {
            std::cout << "Expected rejection " << static_cast<int>(failure.code)
                      << " token=" << std::hex << failure.token << std::dec
                      << " offset=" << failure.file_offset << " " << failure.reason << '\n';
            return failure;
        }
        throw;
    }
    throw std::runtime_error("invalid request unexpectedly succeeded");
}

CliImage load(const std::filesystem::path& path, PeMode mode = PeMode::Ordinary) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    check(size > 0 && size <= UINT32_MAX, "cannot read binding fixture");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(input.good(), "incomplete fixture read");
    return CliImage(Bytes{data.data(), static_cast<std::uint32_t>(data.size())}, mode);
}

std::uint32_t named(const CliImage& image, std::uint32_t table, std::string_view name) {
    const auto& tables = image.tables();
    for (std::uint32_t row = 1; row <= tables.rows(table); ++row) {
        const auto token = (table << 24) | row;
        if (tables.string(tables.column(token, 1)) == name) {
            return token;
        }
    }
    throw std::runtime_error("fixture row not found");
}

void test_real_modules(const CliImage& cases, const CliImage& probe) {
    const BindingScope scope({&cases, &probe});
    const auto first = scope.method(0, 0x06000001);
    const auto second = scope.method(1, 0x06000001);
    check(first != second && first.token == second.token, "module identity was lost");
    check(cases.method(first.token).parameter_count == 1 &&
          probe.method(second.token).parameter_count == 2, "wrong same-token overload");
    check(scope.type(0, 0x02000002) != scope.type(1, 0x02000002), "type token collision");
    const auto owner = scope.find_type(0, "Nova.Tests", "KernelCases");
    const auto missing = scope.validate_static_bases(owner);
    check(missing && missing->image == 0 && missing->type_ref == named(cases, 1, "Object"),
          "static lookup did not preserve missing base identity");
    reject(Error::ResolutionFailed, "Assembly identity not found", [&] { scope.validate_bases(owner); });
    reject(Error::ResolutionFailed, "Duplicate assembly identity", [&] {
        const BindingScope duplicate({&cases, &cases});
    });
}

CliImage change_small_index(const CliImage& image, std::uint32_t token, std::uint32_t column,
                            std::uint32_t coded) {
    const auto& tables = image.tables();
    const auto offset = tables.file_offset(token, column);
    const auto bytes = image.file();
    std::vector<std::uint8_t> changed(bytes.data, bytes.data + bytes.size);
    // TypeRef.Namespace is the final column, with the same string index width as Name.
    const bool narrow = (token >> 24) == 1 && column == 2
        ? tables.file_offset(token, 1) + 2 == offset
        : tables.file_offset(token, column + 1) == offset + 2;
    check(coded <= UINT16_MAX && narrow, "unexpected fixture shape");
    changed.at(offset) = static_cast<std::uint8_t>(coded);
    changed.at(offset + 1) = static_cast<std::uint8_t>(coded >> 8);
    return CliImage(Bytes{changed.data(), bytes.size});
}

void test_forwarders(const std::filesystem::path& work) {
    const auto client = load(work / "Client.dll");
    const auto facade = load(work / "Facade.dll");
    const auto destination = load(work / "Destination.dll");
    const auto cycle = load(work / "cycle/Destination.dll");
    const auto changed = load(work / "changed/Destination.dll");
    const auto contract = load(work / "contract/Facade.dll");
    const auto outer_ref = named(client, 1, "Owner");
    const auto inner_ref = named(client, 1, "Inner");
    const auto pick = named(client, 10, "Pick");
    const auto echo = named(client, 10, "Echo");
    const auto stored = named(client, 10, "Stored");
    const BindingScope direct({&client, &contract});
    check(direct.type(0, outer_ref).image == 1, "wrong direct reference");
    const BindingScope scope({&client, &facade, &destination});
    const Definition owner{2, named(destination, 2, "Owner")};
    const Definition inner{2, named(destination, 2, "Inner")};
    check(scope.type(0, outer_ref) == owner, "forwarding lost defining image");
    check(scope.type(0, inner_ref) == inner, "nested owner was not forwarded");
    check(scope.enclosing(inner) == owner.token && !scope.enclosing(owner), "wrong declaring type");
    check(scope.find_declaration(0, stored, owner, true) == named(destination, 4, "Stored"),
          "forwarded field declaration not resolved");
    reject(Error::BadImage, "MemberRef kind mismatch", [&] { scope.method(0, stored); });
    const auto selected = scope.method(0, pick);
    const auto picked = destination.method(selected.token);
    check(selected.image == 2 && picked.name == "Pick" && picked.owner == owner.token &&
          picked.signature.size == 4 && picked.signature.data[0] == 0 &&
          picked.signature.data[1] == 1 && picked.signature.data[2] == 8 && picked.signature.data[3] == 8,
          "signed and unsigned overloads confused");
    const auto resolved = scope.method(0, echo);
    check(resolved.image == 2 && destination.method(resolved.token).name == "Echo",
          "module-relative signature comparison failed");
    reject(Error::ResolutionFailed, "Assembly identity not found", [&] {
        BindingScope({&client, &destination}).type(0, outer_ref);
    });
    reject(Error::ResolutionFailed, "Assembly identity not found", [&] {
        BindingScope({&client, &facade, &changed}).type(0, outer_ref);
    });
    reject(Error::BadImage, "Type forwarding cycle", [&] {
        BindingScope({&client, &facade, &cycle}).type(0, inner_ref);
    });
    // ECMA-335 II.22.38. A nil ResolutionScope needs an export in this assembly.
    const auto exported = named(facade, 1, "Owner");
    const auto nested = named(facade, 1, "Inner");
    const auto reference = 0x23000000u | (facade.tables().column(exported, 0) >> 2);
    const auto missing_destination = reject(Error::ResolutionFailed, "Assembly identity not found", [&] {
        BindingScope({&client, &facade}).method(0, pick);
    });
    check(missing_destination.image_index == 1 && missing_destination.token == reference &&
          missing_destination.file_offset == facade.tables().file_offset(reference, 6),
          "missing dependency was charged to the client instead of the forwarding image");
    const auto renamed = change_small_index(destination, owner.token, 1,
        destination.tables().column(inner.token, 1));
    const auto missing_declaration = reject(Error::ResolutionFailed, "Forwarded declaration not found", [&] {
        BindingScope({&renamed, &client, &facade}).type(1, outer_ref);
    });
    check(missing_declaration.image_index == 2 && (missing_declaration.token >> 24) == 39 &&
          missing_declaration.file_offset == facade.tables().file_offset(missing_declaration.token, 4),
          "forwarding failure lost the exporting row");
    const auto local_export = change_small_index(facade, exported, 0, 0);
    const BindingScope via_export({&destination, &local_export});
    check(via_export.type(1, exported) == Definition{0, owner.token} &&
          via_export.method(1, named(local_export, 10, "Pick")) == Definition{0, selected.token},
          "nil scope lost the forwarding image");
    reject(Error::Unsupported, "Nested reference through unscoped export", [&] {
        via_export.type(1, nested);
    });
    reject(Error::ResolutionFailed, "Assembly identity not found", [&] {
        BindingScope({&local_export}).type(0, exported);
    });
    reject(Error::ResolutionFailed, "Assembly identity not found", [&] {
        BindingScope({&local_export, &changed}).type(0, exported);
    });
    reject(Error::BadImage, "Type forwarding cycle", [&] {
        BindingScope({&local_export, &cycle}).type(0, exported);
    });
    const auto no_export = change_small_index(client, outer_ref, 0, 0);
    reject(Error::BadImage, "Missing export for unscoped TypeRef", [&] {
        BindingScope({&no_export, &destination, &facade}).type(0, outer_ref);
    });
    // The same assembly also has a real, local TypeDef. Nil must not act
    // like a Module row just because the local name happens to resolve.
    const auto bridge = named(facade, 2, "Bridge");
    const auto local_name = change_small_index(local_export, exported, 1, facade.tables().column(bridge, 1));
    const auto local = change_small_index(local_name, exported, 2, facade.tables().column(bridge, 2));
    reject(Error::BadImage, "Missing export for unscoped TypeRef", [&] {
        BindingScope({&local}).type(0, exported);
    });
    const auto module = change_small_index(local, exported, 0, 4);
    check(BindingScope({&module}).type(0, exported) == Definition{0, bridge}, "module row lost its local definition");
    // Turn Base into a subclass of Owner without changing the Owner -> Base edge.
    const auto bad_base = change_small_index(destination, named(destination, 2, "Base"), 3,
                                              (owner.token & 0xffffffu) << 2);
    reject(Error::BadImage, "Base type cycle", [&] {
        BindingScope({&bad_base}).validate_bases({0, owner.token});
    });
    reject(Error::BadImage, "Base type cycle", [&] {
        (void)BindingScope({&bad_base}).validate_static_bases({0, owner.token});
    });
    const Definition client_type{0, named(client, 2, "Client")};
    const auto derived = change_small_index(client, client_type.token, 3, ((outer_ref & 0xffffffu) << 2) | 1u);
    const auto missing = BindingScope({&derived}).validate_static_bases(client_type);
    check(missing && missing->type_ref == outer_ref, "missing assembly must be reported");
    reject(Error::ResolutionFailed, "Assembly identity not found", [&] {
        (void)BindingScope({&derived, &facade, &changed}).validate_static_bases(client_type);
    });
    const auto bad_outer = change_small_index(client, outer_ref, 0, ((inner_ref & 0xffffffu) << 2) | 3u);
    reject(Error::BadImage, "Nested reference cycle", [&] {
        BindingScope({&bad_outer}).type(0, inner_ref);
    });
    const auto wrong_owner = change_small_index(client, outer_ref, 1, client.tables().column(inner_ref, 1));
    reject(Error::ResolutionFailed, "Top-level declaration not found", [&] {
        BindingScope({&wrong_owner, &facade, &destination}).type(0, outer_ref);
    });
    check(scope.type(0, inner_ref) == inner && scope.method(0, echo) == resolved,
          "failed request affected subsequent resolution");
}

// Only pass the independently verified .NET 10 implementation package here.
void test_framework(const std::filesystem::path& package) {
    const auto core = load(package / "System.Private.CoreLib.dll", PeMode::FrameworkIL);
    const auto runtime = load(package / "System.Runtime.dll", PeMode::FrameworkIL);
    const BindingScope scope({&runtime, &core});
    const auto int32 = scope.find_type(1, "System", "Int32");
    scope.validate_bases(int32);
    check(!scope.validate_static_bases(int32), "complete nominal chain reported a missing base");
    reject(Error::Unsupported, "Public key token mapping required", [&] {
        scope.find_type(0, "System", "Int32");
    });
    check(scope.find_type(1, "System", "Int32") == int32, "failed lookup changed CoreLib identity");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4 || argc == 5, "expected KernelCases.dll Probe.dll forwarders-dir [trusted-framework-dir]");
        test_real_modules(load(argv[1]), load(argv[2]));
        test_forwarders(argv[3]);
        if (argc == 5) {
            test_framework(argv[4]);
        }
        std::cout << "Binding scope: module identity, overloads, forwarding, nesting and cycles OK\n";
        return 0;
    } catch (const Failure& failure) {
        std::cerr << failure.reason << " offset=" << failure.file_offset << " token=" << failure.token << '\n';
    } catch (const std::exception& failure) {
        std::cerr << failure.what() << '\n';
    }
    return 1;
}
